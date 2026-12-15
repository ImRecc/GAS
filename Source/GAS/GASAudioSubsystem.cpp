// Copyright Epic Games, Inc. All Rights Reserved.

#include "GASAudioSubsystem.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundConcurrency.h"
#include "Sound/SoundWave.h"
#include "TimerManager.h"

namespace
{
	constexpr float MinActiveAudioVolume = 0.001f;
	int32 GRuntimeFeedbackStubOverride = -1; // -1 = defer to UGASAudioSettings::bLogMissingFeedbackStubs

	bool IsPlayerOwnedActor(const AActor* Actor)
	{
		if (!Actor)
		{
			return false;
		}
		if (const APawn* Pawn = Cast<APawn>(Actor))
		{
			return Pawn->IsPlayerControlled();
		}
		if (const APawn* InstigatorPawn = Actor->GetInstigator())
		{
			if (InstigatorPawn->IsPlayerControlled())
			{
				return true;
			}
		}
		if (const APawn* OwnerPawn = Cast<APawn>(Actor->GetOwner()))
		{
			return OwnerPawn->IsPlayerControlled();
		}
		return false;
	}

	bool IsPlayerWeaponAudioEvent(const EGASFeedbackEvent EventType)
	{
		switch (EventType)
		{
		case EGASFeedbackEvent::WeaponFire_Light:
		case EGASFeedbackEvent::WeaponFire_Med:
		case EGASFeedbackEvent::WeaponFire_Heavy:
		case EGASFeedbackEvent::WeaponFire_Shotgun:
		case EGASFeedbackEvent::WeaponFire_Rocket:
		case EGASFeedbackEvent::WeaponCharge:
		case EGASFeedbackEvent::WeaponReload:
		case EGASFeedbackEvent::WeaponDryFire:
			return true;
		default:
			return false;
		}
	}

	void ResolveFactionFlags(const AActor* Actor, bool& bOutIsPlayer, bool& bOutIsEnemy)
	{
		bOutIsPlayer = false;
		bOutIsEnemy = false;
		if (!Actor)
		{
			return;
		}

		const AActor* TeamActor = Actor;
		UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(const_cast<AActor*>(TeamActor));
		if (!ASC && Actor->GetInstigator())
		{
			TeamActor = Actor->GetInstigator();
			ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(const_cast<AActor*>(TeamActor));
		}

		if (ASC)
		{
			const FGameplayTag PlayerTag = FGameplayTag::RequestGameplayTag(FName("Team.Player"), false);
			const FGameplayTag EnemyTag = FGameplayTag::RequestGameplayTag(FName("Team.Enemy"), false);
			if (PlayerTag.IsValid())
			{
				bOutIsPlayer = ASC->HasMatchingGameplayTag(PlayerTag);
			}
			if (EnemyTag.IsValid())
			{
				bOutIsEnemy = ASC->HasMatchingGameplayTag(EnemyTag);
			}
		}

		if (!bOutIsPlayer && !bOutIsEnemy)
		{
			bOutIsPlayer = IsPlayerOwnedActor(Actor);
			bOutIsEnemy = !bOutIsPlayer && (Cast<APawn>(TeamActor) != nullptr);
		}
	}

	bool AreActorsHostile(const AActor* InstigatorActor, const AActor* TargetActor)
	{
		if (!InstigatorActor || !TargetActor || InstigatorActor == TargetActor)
		{
			return false;
		}

		bool bInstIsPlayer = false;
		bool bInstIsEnemy = false;
		ResolveFactionFlags(InstigatorActor, bInstIsPlayer, bInstIsEnemy);

		bool bTargetIsPlayer = false;
		bool bTargetIsEnemy = false;
		ResolveFactionFlags(TargetActor, bTargetIsPlayer, bTargetIsEnemy);

		return (bInstIsPlayer && bTargetIsEnemy) || (bInstIsEnemy && bTargetIsPlayer);
	}

	const TCHAR* SurfaceToShortName(const EPhysicalSurface Surface)
	{
		switch (Surface)
		{
		case EPhysicalSurface::SurfaceType_Default: return TEXT("Default");
		case EPhysicalSurface::SurfaceType1:       return TEXT("Concrete");
		case EPhysicalSurface::SurfaceType2:       return TEXT("Metal");
		case EPhysicalSurface::SurfaceType3:       return TEXT("Water");
		case EPhysicalSurface::SurfaceType4:       return TEXT("EnemyArmor");
		default:                                    return TEXT("OtherSurface");
		}
	}

	bool ParseSurfaceToken(const FString& Token, EPhysicalSurface& OutSurface)
	{
		if (Token.IsEmpty() || Token.Equals(TEXT("Default"), ESearchCase::IgnoreCase) || Token.Equals(TEXT("0")))
		{
			OutSurface = EPhysicalSurface::SurfaceType_Default;
			return true;
		}
		if (Token.Equals(TEXT("Concrete"), ESearchCase::IgnoreCase) || Token.Equals(TEXT("1")))
		{
			OutSurface = EPhysicalSurface::SurfaceType1;
			return true;
		}
		if (Token.Equals(TEXT("Metal"), ESearchCase::IgnoreCase) || Token.Equals(TEXT("2")))
		{
			OutSurface = EPhysicalSurface::SurfaceType2;
			return true;
		}
		if (Token.Equals(TEXT("Water"), ESearchCase::IgnoreCase) || Token.Equals(TEXT("3")))
		{
			OutSurface = EPhysicalSurface::SurfaceType3;
			return true;
		}
		if (Token.Equals(TEXT("EnemyArmor"), ESearchCase::IgnoreCase) || Token.Equals(TEXT("Armor"), ESearchCase::IgnoreCase) || Token.Equals(TEXT("4")))
		{
			OutSurface = EPhysicalSurface::SurfaceType4;
			return true;
		}
		return false;
	}

	void AssignOptionalWaveStem(UAudioComponent* AudioComp, const FName ParamName, const TSoftObjectPtr<USoundWave>& WaveAsset)
	{
		if (!AudioComp || WaveAsset.IsNull())
		{
			return;
		}

		if (USoundWave* LoadedWave = WaveAsset.LoadSynchronous())
		{
			AudioComp->SetWaveParameter(ParamName, LoadedWave);
		}
	}

	const TCHAR* LexToString(const EGASMusicState State)
	{
		switch (State)
		{
		case EGASMusicState::Stopped: return TEXT("Stopped");
		case EGASMusicState::Explore: return TEXT("Explore");
		case EGASMusicState::Combat:  return TEXT("Combat");
		case EGASMusicState::Elite:   return TEXT("Elite");
		case EGASMusicState::Victory: return TEXT("Victory");
		default:                      return TEXT("Unknown");
		}
	}
}

// ----------------------------------------------------------------------------
// UGASAudioSettings 默认配置预设
// ----------------------------------------------------------------------------
UGASAudioSettings::UGASAudioSettings()
{
	CategoryName = TEXT("Game");
	SectionName = TEXT("GAS Audio Director");

	ExploreMix.BassGain = 0.65f;
	ExploreMix.DrumsGain = 0.0f;
	ExploreMix.OtherGain = 0.55f;
	ExploreMix.LeadGain = 0.0f;
	ExploreMix.LowPassCutoffHz = 1500.0f;
	ExploreMix.MasterVolume = 0.85f;
	ExploreMix.TransitionTimeSec = 2.0f;

	CombatMix.BassGain = 1.0f;
	CombatMix.DrumsGain = 1.0f;
	CombatMix.OtherGain = 1.0f;
	CombatMix.LeadGain = 0.0f;
	CombatMix.LowPassCutoffHz = 20000.0f;
	CombatMix.MasterVolume = 1.0f;
	CombatMix.TransitionTimeSec = 1.2f;

	EliteMix.BassGain = 1.0f;
	EliteMix.DrumsGain = 1.0f;
	EliteMix.OtherGain = 1.0f;
	EliteMix.LeadGain = 0.85f;
	EliteMix.LowPassCutoffHz = 20000.0f;
	EliteMix.MasterVolume = 1.05f;
	EliteMix.TransitionTimeSec = 1.0f;

	VictoryMix.BassGain = 0.45f;
	VictoryMix.DrumsGain = 0.0f;
	VictoryMix.OtherGain = 0.65f;
	VictoryMix.LeadGain = 0.0f;
	VictoryMix.LowPassCutoffHz = 3800.0f;
	VictoryMix.MasterVolume = 0.80f;
	VictoryMix.TransitionTimeSec = 2.5f;
}

// ----------------------------------------------------------------------------
// UGASAudioSubsystem 生命周期
// ----------------------------------------------------------------------------
bool UGASAudioSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}

	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld();
}

void UGASAudioSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	ActiveMusicComp = nullptr;
	FadingOutMusicComp.Reset();
	AmbienceComp = nullptr;
	CurrentMusicState = EGASMusicState::Stopped;
	CurrentTrackId = NAME_None;
	CurrentTrackVolumeMultiplier = 1.0f;
	bCurrentTrackHasLeadStem = false;
	ActiveMuffleReasons.Empty();
}

void UGASAudioSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	if (!InWorld.IsGameWorld())
	{
		return;
	}

	const UGASAudioSettings* Settings = GetDefault<UGASAudioSettings>();
	if (!Settings)
	{
		return;
	}

	if (Settings->bAutoPlayAmbienceOnBeginPlay && !Settings->DefaultAmbienceBed.IsNull())
	{
		if (USoundBase* AmbienceSound = Settings->DefaultAmbienceBed.LoadSynchronous())
		{
			PlayAmbienceBed(AmbienceSound, 2.0f, Settings->DefaultAmbienceVolume);
		}
	}

	if (Settings->bAutoPlayDefaultMusicOnBeginPlay && Settings->MusicTracks.IsValidIndex(Settings->DefaultTrackIndex))
	{
		PlayMusicTrackByIndex(Settings->DefaultTrackIndex, Settings->InitialMusicState, Settings->DefaultCrossfadeSeconds);
	}
}

void UGASAudioSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(MusicDuckReleaseTimerHandle);
	}

	DestroyAudioComponentImmediate(ActiveMusicComp);
	ActiveMusicComp = nullptr;

	if (UAudioComponent* FadingComp = FadingOutMusicComp.Get())
	{
		DestroyAudioComponentImmediate(FadingComp);
	}
	FadingOutMusicComp.Reset();

	DestroyAudioComponentImmediate(AmbienceComp);
	AmbienceComp = nullptr;

	for (FGASManagedLoopInstance& LoopInst : ActiveManagedLoops)
	{
		DestroyAudioComponentImmediate(LoopInst.AudioComp);
		LoopInst.AudioComp = nullptr;
		if (IsValid(LoopInst.VFXComp))
		{
			LoopInst.VFXComp->DeactivateImmediate();
			LoopInst.VFXComp = nullptr;
		}
	}
	ActiveManagedLoops.Empty();

	CachedFeedbackLibrary.Reset();
	LastPlayedVariantMap.Empty();
	bIsMusicDucked = false;
	CurrentDuckMultiplier = 1.0f;

	ActiveMuffleReasons.Empty();
	CurrentMusicState = EGASMusicState::Stopped;
	CurrentTrackId = NAME_None;

	Super::Deinitialize();
}

// ----------------------------------------------------------------------------
// 曲目播放与双轨交叉淡变切换
// ----------------------------------------------------------------------------
bool UGASAudioSubsystem::PlayMusicTrackById(const FName TrackId, const EGASMusicState InitialState, const float CrossfadeSeconds)
{
	const UGASAudioSettings* Settings = GetDefault<UGASAudioSettings>();
	if (!Settings || TrackId.IsNone())
	{
		return false;
	}

	for (const FGASMusicTrackEntry& Entry : Settings->MusicTracks)
	{
		if (Entry.TrackId == TrackId)
		{
			return StartTrackInternal(Entry, InitialState, CrossfadeSeconds);
		}
	}

	UE_LOG(LogTemp, Warning, TEXT("[GASAudioSubsystem] TrackId '%s' not found in UGASAudioSettings::MusicTracks."), *TrackId.ToString());
	return false;
}

bool UGASAudioSubsystem::PlayMusicTrackByIndex(const int32 TrackIndex, const EGASMusicState InitialState, const float CrossfadeSeconds)
{
	const UGASAudioSettings* Settings = GetDefault<UGASAudioSettings>();
	if (!Settings || !Settings->MusicTracks.IsValidIndex(TrackIndex))
	{
		UE_LOG(LogTemp, Warning, TEXT("[GASAudioSubsystem] Invalid TrackIndex %d in PlayMusicTrackByIndex."), TrackIndex);
		return false;
	}

	return StartTrackInternal(Settings->MusicTracks[TrackIndex], InitialState, CrossfadeSeconds);
}

bool UGASAudioSubsystem::PlayCustomMusicSound(USoundBase* MusicSound, const EGASMusicState InitialState, const float CrossfadeSeconds, const float VolumeMultiplier, const bool bTrackHasLeadStem)
{
	if (!MusicSound)
	{
		return false;
	}

	FGASMusicTrackEntry CustomEntry;
	CustomEntry.TrackId = MusicSound->GetFName();
	CustomEntry.MusicSound = MusicSound;
	CustomEntry.TrackVolumeMultiplier = VolumeMultiplier;
	CustomEntry.bHasLeadStem = bTrackHasLeadStem;
	return StartTrackInternal(CustomEntry, InitialState, CrossfadeSeconds);
}

bool UGASAudioSubsystem::StartTrackInternal(const FGASMusicTrackEntry& Entry, const EGASMusicState InitialState, const float CrossfadeSeconds)
{
	UWorld* World = GetWorld();
	const UGASAudioSettings* Settings = GetDefault<UGASAudioSettings>();
	if (!World || !World->IsGameWorld() || !Settings)
	{
		return false;
	}

	if (InitialState == EGASMusicState::Stopped)
	{
		StopMusic(CrossfadeSeconds >= 0.0f ? CrossfadeSeconds : Settings->DefaultCrossfadeSeconds);
		return true;
	}

	// 若同一首曲目已在播放，仅切换垂直分层状态，避免重头打断节拍
	if (IsValid(ActiveMusicComp) && ActiveMusicComp->IsPlaying() && !Entry.TrackId.IsNone() && Entry.TrackId == CurrentTrackId)
	{
		SetMusicState(InitialState, -1.0f);
		return true;
	}

	USoundBase* SoundToPlay = nullptr;
	if (!Entry.MusicSound.IsNull())
	{
		SoundToPlay = Entry.MusicSound.LoadSynchronous();
	}
	else if (!Settings->DefaultMusicTemplate.IsNull())
	{
		SoundToPlay = Settings->DefaultMusicTemplate.LoadSynchronous();
	}

	if (!SoundToPlay)
	{
		UE_LOG(LogTemp, Warning, TEXT("[GASAudioSubsystem] No MusicSound or DefaultMusicTemplate configured for Track '%s'."), *Entry.TrackId.ToString());
		return false;
	}

	const float EffectiveCrossfade = CrossfadeSeconds >= 0.0f ? CrossfadeSeconds : Settings->DefaultCrossfadeSeconds;

	// 清理上一轮仍在淡出的旧组件，确保最多同时存在新旧双轨交叉淡变
	if (UAudioComponent* PrevFading = FadingOutMusicComp.Get())
	{
		DestroyAudioComponentImmediate(PrevFading);
		FadingOutMusicComp.Reset();
	}

	if (IsValid(ActiveMusicComp))
	{
		FadeOutAndRetireMusicComp(ActiveMusicComp, EffectiveCrossfade);
		ActiveMusicComp = nullptr;
	}

	UAudioComponent* NewComp = UGameplayStatics::CreateSound2D(
		World,
		SoundToPlay,
		1.0f,
		1.0f,
		0.0f,
		nullptr,
		false,
		false
	);

	if (!NewComp)
	{
		return false;
	}

	NewComp->bAllowSpatialization = false;
	NewComp->SetUISound(Settings->bMusicPlaysWhenPaused);

	// 仅在填入有效分轨资源时覆写 MetaSound 输入，未填时保留 MetaSound 资产自身默认值
	AssignOptionalWaveStem(NewComp, GASAudioParamNames::Wave_Bass, Entry.BassWave);
	AssignOptionalWaveStem(NewComp, GASAudioParamNames::Wave_Drums, Entry.DrumsWave);
	AssignOptionalWaveStem(NewComp, GASAudioParamNames::Wave_Other, Entry.OtherWave);
	if (Entry.bHasLeadStem)
	{
		AssignOptionalWaveStem(NewComp, GASAudioParamNames::Wave_Lead, Entry.LeadWave);
	}

	ActiveMusicComp = NewComp;
	CurrentTrackId = Entry.TrackId;
	CurrentTrackVolumeMultiplier = FMath::Max(0.0f, Entry.TrackVolumeMultiplier);
	bCurrentTrackHasLeadStem = Entry.bHasLeadStem;
	CurrentMusicState = InitialState;

	// 起播前先以极短平滑时间预设目标混音参数，避免首帧突兀爆出全轨鼓点
	const FGASMusicStateMix InitialMix = GetMixForState(InitialState);
	ApplyMixToComponent(NewComp, InitialMix, 0.05f, false);

	const float DuckMult = bIsMusicDucked ? CurrentDuckMultiplier : 1.0f;
	const float TargetStartVolume = FMath::Max(MinActiveAudioVolume, CurrentTrackVolumeMultiplier * InitialMix.MasterVolume * DuckMult);
	if (EffectiveCrossfade > KINDA_SMALL_NUMBER)
	{
		NewComp->FadeIn(EffectiveCrossfade, TargetStartVolume);
	}
	else
	{
		NewComp->SetVolumeMultiplier(TargetStartVolume);
		NewComp->Play();
	}

	OnMusicStateChanged.Broadcast(CurrentMusicState);
	return true;
}

// ----------------------------------------------------------------------------
// 状态切换、停播与压闷滤波
// ----------------------------------------------------------------------------
void UGASAudioSubsystem::SetMusicState(const EGASMusicState NewState, const float OverrideTransitionSeconds)
{
	const UGASAudioSettings* Settings = GetDefault<UGASAudioSettings>();

	if (NewState == EGASMusicState::Stopped)
	{
		const float FadeTime = OverrideTransitionSeconds >= 0.0f
			? OverrideTransitionSeconds
			: (Settings ? Settings->DefaultCrossfadeSeconds : 1.5f);
		StopMusic(FadeTime);
		return;
	}

	// 若尚未起播任何曲目且配置了默认曲目，按目标状态直接拉起播放
	if (!IsValid(ActiveMusicComp) || !ActiveMusicComp->IsPlaying())
	{
		if (Settings && Settings->MusicTracks.IsValidIndex(Settings->DefaultTrackIndex))
		{
			PlayMusicTrackByIndex(Settings->DefaultTrackIndex, NewState, OverrideTransitionSeconds);
			return;
		}
	}

	const bool bStateChanged = (CurrentMusicState != NewState);
	CurrentMusicState = NewState;
	ApplyCurrentMixToActiveMusic(OverrideTransitionSeconds);

	if (bStateChanged)
	{
		OnMusicStateChanged.Broadcast(CurrentMusicState);
	}
}

void UGASAudioSubsystem::StopMusic(const float FadeOutSeconds)
{
	if (UAudioComponent* PrevFading = FadingOutMusicComp.Get())
	{
		DestroyAudioComponentImmediate(PrevFading);
		FadingOutMusicComp.Reset();
	}

	if (IsValid(ActiveMusicComp))
	{
		FadeOutAndRetireMusicComp(ActiveMusicComp, FMath::Max(0.0f, FadeOutSeconds));
		ActiveMusicComp = nullptr;
	}

	const bool bStateChanged = (CurrentMusicState != EGASMusicState::Stopped);
	CurrentMusicState = EGASMusicState::Stopped;
	CurrentTrackId = NAME_None;

	if (bStateChanged)
	{
		OnMusicStateChanged.Broadcast(CurrentMusicState);
	}
}

void UGASAudioSubsystem::SetMusicMuffled(const bool bMuffled, FName Reason)
{
	if (Reason.IsNone())
	{
		Reason = FName(TEXT("Default"));
	}

	const bool bWasMuffled = IsMusicMuffled();
	if (bMuffled)
	{
		ActiveMuffleReasons.Add(Reason);
	}
	else
	{
		ActiveMuffleReasons.Remove(Reason);
	}

	const bool bIsMuffledNow = IsMusicMuffled();
	if (bWasMuffled != bIsMuffledNow && IsValid(ActiveMusicComp) && CurrentMusicState != EGASMusicState::Stopped)
	{
		const UGASAudioSettings* Settings = GetDefault<UGASAudioSettings>();
		const float TransitionSec = Settings ? Settings->MuffleTransitionSeconds : 0.2f;
		ApplyCurrentMixToActiveMusic(TransitionSec);
	}
}

void UGASAudioSubsystem::ClearAllMusicMuffles()
{
	const bool bWasMuffled = IsMusicMuffled();
	ActiveMuffleReasons.Empty();

	if (bWasMuffled && IsValid(ActiveMusicComp) && CurrentMusicState != EGASMusicState::Stopped)
	{
		const UGASAudioSettings* Settings = GetDefault<UGASAudioSettings>();
		const float TransitionSec = Settings ? Settings->MuffleTransitionSeconds : 0.2f;
		ApplyCurrentMixToActiveMusic(TransitionSec);
	}
}

// ----------------------------------------------------------------------------
// 2D 全局环境底床
// ----------------------------------------------------------------------------
bool UGASAudioSubsystem::PlayAmbienceBed(USoundBase* AmbienceSound, const float FadeInSeconds, const float VolumeMultiplier)
{
	UWorld* World = GetWorld();
	const UGASAudioSettings* Settings = GetDefault<UGASAudioSettings>();
	if (!World || !World->IsGameWorld() || !AmbienceSound)
	{
		return false;
	}

	const float TargetVol = VolumeMultiplier >= 0.0f
		? VolumeMultiplier
		: (Settings ? Settings->DefaultAmbienceVolume : 0.45f);
	const float EffectiveFade = FMath::Max(0.0f, FadeInSeconds);

	// 同一环境音已在播时仅平滑调音量，不重新从头起播
	if (IsValid(AmbienceComp) && AmbienceComp->IsPlaying() && AmbienceComp->GetSound() == AmbienceSound)
	{
		AmbienceComp->AdjustVolume(EffectiveFade, FMath::Max(MinActiveAudioVolume, TargetVol));
		return true;
	}

	if (IsValid(AmbienceComp))
	{
		AmbienceComp->bAutoDestroy = true;
		if (EffectiveFade > KINDA_SMALL_NUMBER)
		{
			AmbienceComp->FadeOut(EffectiveFade, 0.0f);
		}
		else
		{
			DestroyAudioComponentImmediate(AmbienceComp);
		}
		AmbienceComp = nullptr;
	}

	UAudioComponent* NewAmbience = UGameplayStatics::CreateSound2D(
		World,
		AmbienceSound,
		1.0f,
		1.0f,
		0.0f,
		nullptr,
		false,
		false
	);

	if (!NewAmbience)
	{
		return false;
	}

	NewAmbience->bAllowSpatialization = false;
	AmbienceComp = NewAmbience;

	if (EffectiveFade > KINDA_SMALL_NUMBER)
	{
		NewAmbience->FadeIn(EffectiveFade, FMath::Max(MinActiveAudioVolume, TargetVol));
	}
	else
	{
		NewAmbience->SetVolumeMultiplier(FMath::Max(MinActiveAudioVolume, TargetVol));
		NewAmbience->Play();
	}

	return true;
}

void UGASAudioSubsystem::StopAmbienceBed(const float FadeOutSeconds)
{
	if (!IsValid(AmbienceComp))
	{
		AmbienceComp = nullptr;
		return;
	}

	const float EffectiveFade = FMath::Max(0.0f, FadeOutSeconds);
	if (EffectiveFade > KINDA_SMALL_NUMBER && AmbienceComp->IsPlaying())
	{
		AmbienceComp->bAutoDestroy = true;
		AmbienceComp->FadeOut(EffectiveFade, 0.0f);
	}
	else
	{
		DestroyAudioComponentImmediate(AmbienceComp);
	}
	AmbienceComp = nullptr;
}

// ----------------------------------------------------------------------------
// 内部混音参数同步与组件销毁工具
// ----------------------------------------------------------------------------
void UGASAudioSubsystem::ApplyMixToComponent(UAudioComponent* TargetComp, const FGASMusicStateMix& Mix, const float TransitionSeconds, const bool bApplyVolumeViaAdjust) const
{
	if (!IsValid(TargetComp))
	{
		return;
	}

	const UGASAudioSettings* Settings = GetDefault<UGASAudioSettings>();
	const float EffectiveTransition = FMath::Max(0.02f, TransitionSeconds);
	const float EffectiveLeadGain = bCurrentTrackHasLeadStem ? Mix.LeadGain : 0.0f;

	float EffectiveCutoffHz = Mix.LowPassCutoffHz;
	if (IsMusicMuffled() && Settings)
	{
		EffectiveCutoffHz = FMath::Min(EffectiveCutoffHz, Settings->MuffledLowPassCutoffHz);
	}

	TargetComp->SetFloatParameter(GASAudioParamNames::FadeTimeSec, EffectiveTransition);
	TargetComp->SetFloatParameter(GASAudioParamNames::BassGain, Mix.BassGain);
	TargetComp->SetFloatParameter(GASAudioParamNames::DrumsGain, Mix.DrumsGain);
	TargetComp->SetFloatParameter(GASAudioParamNames::OtherGain, Mix.OtherGain);
	TargetComp->SetFloatParameter(GASAudioParamNames::LeadGain, EffectiveLeadGain);
	TargetComp->SetFloatParameter(GASAudioParamNames::LowPassCutoffHz, EffectiveCutoffHz);

	if (bApplyVolumeViaAdjust)
	{
		const float DuckMult = bIsMusicDucked ? CurrentDuckMultiplier : 1.0f;
		const float TargetVolume = FMath::Max(MinActiveAudioVolume, CurrentTrackVolumeMultiplier * Mix.MasterVolume * DuckMult);
		TargetComp->AdjustVolume(EffectiveTransition, TargetVolume);
	}
}

void UGASAudioSubsystem::ApplyCurrentMixToActiveMusic(const float OverrideTransitionSeconds)
{
	if (!IsValid(ActiveMusicComp) || CurrentMusicState == EGASMusicState::Stopped)
	{
		return;
	}

	const FGASMusicStateMix Mix = GetMixForState(CurrentMusicState);
	const float TransitionSec = OverrideTransitionSeconds >= 0.0f ? OverrideTransitionSeconds : Mix.TransitionTimeSec;
	ApplyMixToComponent(ActiveMusicComp, Mix, TransitionSec, true);
}

FGASMusicStateMix UGASAudioSubsystem::GetMixForState(const EGASMusicState State) const
{
	const UGASAudioSettings* Settings = GetDefault<UGASAudioSettings>();
	if (!Settings)
	{
		return FGASMusicStateMix();
	}

	switch (State)
	{
	case EGASMusicState::Explore: return Settings->ExploreMix;
	case EGASMusicState::Combat:  return Settings->CombatMix;
	case EGASMusicState::Elite:   return Settings->EliteMix;
	case EGASMusicState::Victory: return Settings->VictoryMix;
	default:                      return Settings->ExploreMix;
	}
}

void UGASAudioSubsystem::FadeOutAndRetireMusicComp(UAudioComponent* Comp, const float FadeOutSeconds)
{
	if (!IsValid(Comp))
	{
		return;
	}

	if (FadeOutSeconds > KINDA_SMALL_NUMBER && Comp->IsPlaying())
	{
		Comp->bAutoDestroy = true;
		Comp->FadeOut(FadeOutSeconds, 0.0f);
		FadingOutMusicComp = Comp;
	}
	else
	{
		DestroyAudioComponentImmediate(Comp);
	}
}

void UGASAudioSubsystem::DestroyAudioComponentImmediate(UAudioComponent* Comp)
{
	if (!IsValid(Comp))
	{
		return;
	}

	Comp->Stop();
	Comp->DestroyComponent();
}

FString UGASAudioSubsystem::GetAudioDebugString() const
{
	return FString::Printf(
		TEXT("Track: %s | State: %s | Muffled: %s (%d) | Ducked: %s | Ambience: %s | FeedbackLib: %s"),
		*CurrentTrackId.ToString(),
		LexToString(CurrentMusicState),
		IsMusicMuffled() ? TEXT("Yes") : TEXT("No"),
		ActiveMuffleReasons.Num(),
		bIsMusicDucked ? TEXT("Yes") : TEXT("No"),
		(IsValid(AmbienceComp) && AmbienceComp->IsPlaying()) ? TEXT("Playing") : TEXT("Idle"),
		GetFeedbackLibrary() ? TEXT("Loaded") : TEXT("Missing")
	);
}

// ----------------------------------------------------------------------------
// Stage 2A：数据驱动材质反馈、受击提示、配乐 Ducking 与缺省 Stub 提示
// ----------------------------------------------------------------------------
UGASFeedbackLibraryData* UGASAudioSubsystem::GetFeedbackLibrary() const
{
	if (CachedFeedbackLibrary.IsValid())
	{
		return CachedFeedbackLibrary.Get();
	}

	UGASFeedbackLibraryData* LoadedLib = nullptr;
	const UGASAudioSettings* Settings = GetDefault<UGASAudioSettings>();
	if (Settings && !Settings->DefaultFeedbackLibrary.IsNull())
	{
		LoadedLib = Settings->DefaultFeedbackLibrary.LoadSynchronous();
	}

	if (!LoadedLib)
	{
		// 兜底直接按约定路径加载，避免 HotReload 或 CDO 暂未同步时完全失声
		LoadedLib = LoadObject<UGASFeedbackLibraryData>(nullptr, TEXT("/Game/Core/Audio/DA_Feedback_Master.DA_Feedback_Master"));
	}

	CachedFeedbackLibrary = LoadedLib;
	return LoadedLib;
}

USoundBase* UGASAudioSubsystem::SelectVariationNonRepeating(
	const EGASFeedbackEvent EventType,
	const EPhysicalSurface SurfaceType,
	const FGASFeedbackEntry& Entry)
{
	TArray<USoundBase*> ValidSounds;
	ValidSounds.Reserve(Entry.SoundVariations.Num());
	for (const TObjectPtr<USoundBase>& Snd : Entry.SoundVariations)
	{
		if (Snd != nullptr)
		{
			ValidSounds.Add(Snd.Get());
		}
	}

	if (ValidSounds.IsEmpty())
	{
		return nullptr;
	}

	if (ValidSounds.Num() == 1)
	{
		return ValidSounds[0];
	}

	const uint32 Key = HashCombine(static_cast<uint32>(EventType), static_cast<uint32>(SurfaceType));
	const int32* LastIdxPtr = LastPlayedVariantMap.Find(Key);
	int32 ChosenIdx = FMath::RandRange(0, ValidSounds.Num() - 1);
	if (LastIdxPtr && ChosenIdx == *LastIdxPtr)
	{
		ChosenIdx = (ChosenIdx + FMath::RandRange(1, ValidSounds.Num() - 1)) % ValidSounds.Num();
	}

	LastPlayedVariantMap.Add(Key, ChosenIdx);
	return ValidSounds[ChosenIdx];
}

void UGASAudioSubsystem::LogMissingFeedbackStub(
	const EGASFeedbackEvent EventType,
	const EPhysicalSurface SurfaceType,
	const FString& PendingHint) const
{
	const UGASAudioSettings* Settings = GetDefault<UGASAudioSettings>();
	const bool bShouldLog = (GRuntimeFeedbackStubOverride >= 0)
		? (GRuntimeFeedbackStubOverride > 0)
		: (Settings ? Settings->bLogMissingFeedbackStubs : false);

	if (!bShouldLog)
	{
		return;
	}

	const UEnum* EventEnum = StaticEnum<EGASFeedbackEvent>();
	const FString EventName = EventEnum ? EventEnum->GetNameStringByValue(static_cast<int64>(EventType)) : TEXT("UnknownEvent");
	const TCHAR* SurfaceName = SurfaceToShortName(SurfaceType);

	const FString StubMsg = PendingHint.IsEmpty()
		? FString::Printf(TEXT("[FeedbackStub] %s [%s] (No Sound/VFX assigned yet)"), *EventName, SurfaceName)
		: FString::Printf(TEXT("[FeedbackStub] %s [%s] -> %s"), *EventName, SurfaceName, *PendingHint);

	UE_LOG(LogTemp, Log, TEXT("%s"), *StubMsg);
	if (GEngine)
	{
		const int32 MsgKey = static_cast<int32>(HashCombine(static_cast<uint32>(EventType), static_cast<uint32>(SurfaceType)) & 0x0FFFFFFF) + 7000;
		GEngine->AddOnScreenDebugMessage(MsgKey, 2.5f, FColor::Silver, StubMsg);
	}
}

bool UGASAudioSubsystem::PlaySurfaceFeedback(
	const EGASFeedbackEvent EventType,
	const EPhysicalSurface SurfaceType,
	FVector Location,
	FVector Normal,
	AActor* ContextActor,
	const float VolumeScale,
	const float PitchScale,
	USceneComponent* AttachedTo)
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld() || EventType == EGASFeedbackEvent::None)
	{
		return false;
	}

	if (Location.IsNearlyZero() && ContextActor)
	{
		Location = ContextActor->GetActorLocation();
	}
	if (Normal.IsNearlyZero())
	{
		Normal = FVector::UpVector;
	}
	else
	{
		Normal = Normal.GetSafeNormal();
	}

	UGASFeedbackLibraryData* Lib = GetFeedbackLibrary();
	if (!Lib)
	{
		LogMissingFeedbackStub(EventType, SurfaceType, TEXT("DefaultFeedbackLibrary not assigned"));
		return false;
	}

	bool bUsedFallback = false;
	const FGASSurfaceFeedbackRow* Row = Lib->FindRow(EventType, SurfaceType, bUsedFallback);
	if (!Row)
	{
		LogMissingFeedbackStub(EventType, SurfaceType, TEXT("Pending Sound/VFX slot"));
		return false;
	}

	const FGASFeedbackEntry& Entry = Row->Entry;
	if (!Entry.HasAnyAsset())
	{
		LogMissingFeedbackStub(EventType, Row->SurfaceType.GetValue(), Row->PendingHint);
		return false;
	}

	bool bTriggeredAny = false;
	if (USoundBase* ChosenSound = SelectVariationNonRepeating(EventType, Row->SurfaceType.GetValue(), Entry))
	{
		const float Vol = FMath::Clamp(Entry.VolumeMultiplier * VolumeScale, 0.0f, 4.0f);
		const float MinP = FMath::Min(Entry.PitchMin, Entry.PitchMax);
		const float MaxP = FMath::Max(Entry.PitchMin, Entry.PitchMax);
		const float Pitch = FMath::Clamp(FMath::FRandRange(MinP, MaxP) * FMath::Max(0.1f, PitchScale), 0.2f, 3.0f);

		const bool bPlayAs2D = Entry.bIs2D
			|| (IsPlayerWeaponAudioEvent(EventType) && IsPlayerOwnedActor(ContextActor));

		if (bPlayAs2D)
		{
			UGameplayStatics::PlaySound2D(World, ChosenSound, Vol, Pitch, 0.0f, Entry.ConcurrencyOverride, nullptr, false);
		}
		else if (AttachedTo)
		{
			UGameplayStatics::SpawnSoundAttached(
				ChosenSound,
				AttachedTo,
				NAME_None,
				FVector::ZeroVector,
				EAttachLocation::KeepRelativeOffset,
				false,
				Vol,
				Pitch,
				0.0f,
				Entry.AttenuationOverride,
				Entry.ConcurrencyOverride,
				true
			);
		}
		else
		{
			UGameplayStatics::PlaySoundAtLocation(
				World,
				ChosenSound,
				Location,
				Vol,
				Pitch,
				0.0f,
				Entry.AttenuationOverride,
				Entry.ConcurrencyOverride
			);
		}
		bTriggeredAny = true;
	}

	if (Entry.VFX)
	{
		if (AttachedTo)
		{
			UNiagaraFunctionLibrary::SpawnSystemAttached(
				Entry.VFX,
				AttachedTo,
				NAME_None,
				FVector::ZeroVector,
				FRotator::ZeroRotator,
				EAttachLocation::KeepRelativeOffset,
				true
			);
		}
		else
		{
			const FRotator VFXRot = FRotationMatrix::MakeFromZ(Normal).Rotator();
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Entry.VFX, Location, VFXRot);
		}
		bTriggeredAny = true;
	}

	return bTriggeredAny;
}

bool UGASAudioSubsystem::PlayGameplaySFX(
	const EGASFeedbackEvent EventType,
	const FVector Location,
	AActor* ContextActor,
	const float VolumeScale,
	const float PitchScale)
{
	return PlaySurfaceFeedback(
		EventType,
		EPhysicalSurface::SurfaceType_Default,
		Location,
		FVector::UpVector,
		ContextActor,
		VolumeScale,
		PitchScale,
		nullptr
	);
}

bool UGASAudioSubsystem::DetectSurfaceBelowActor(const AActor* Actor, FHitResult& OutHit, EPhysicalSurface& OutSurface) const
{
	OutSurface = EPhysicalSurface::SurfaceType_Default;
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld() || !Actor)
	{
		return false;
	}

	float TraceDistance = 140.0f;
	if (const ACharacter* Char = Cast<ACharacter>(Actor))
	{
		if (const UCapsuleComponent* Capsule = Char->GetCapsuleComponent())
		{
			TraceDistance = Capsule->GetScaledCapsuleHalfHeight() + 65.0f;
		}
	}

	const FVector Start = Actor->GetActorLocation();
	const FVector End = Start - FVector::UpVector * TraceDistance;

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(GASGroundSurfaceTrace), false, Actor);
	QueryParams.bReturnPhysicalMaterial = true;

	if (!World->LineTraceSingleByChannel(OutHit, Start, End, ECC_Visibility, QueryParams))
	{
		return false;
	}

	OutSurface = OutHit.PhysMaterial.IsValid()
		? UPhysicalMaterial::DetermineSurfaceType(OutHit.PhysMaterial.Get())
		: EPhysicalSurface::SurfaceType_Default;
	return true;
}

bool UGASAudioSubsystem::TriggerActorFootstep(AActor* StepActor, const float VolumeScale)
{
	FHitResult Hit;
	EPhysicalSurface Surface = EPhysicalSurface::SurfaceType_Default;
	if (!DetectSurfaceBelowActor(StepActor, Hit, Surface))
	{
		return false;
	}

	return PlaySurfaceFeedback(
		EGASFeedbackEvent::Footstep,
		Surface,
		Hit.ImpactPoint,
		Hit.ImpactNormal,
		StepActor,
		VolumeScale
	);
}

void UGASAudioSubsystem::NotifyCombatHit(
	AActor* InstigatorActor,
	AActor* VictimActor,
	const bool bIsWeakspot,
	FVector HitLocation,
	FVector HitNormal,
	EPhysicalSurface VictimSurface)
{
	if (!VictimActor)
	{
		return;
	}

	if (HitLocation.IsNearlyZero())
	{
		HitLocation = VictimActor->GetActorLocation();
	}
	if (HitNormal.IsNearlyZero())
	{
		HitNormal = FVector::UpVector;
	}

	const bool bSelfHit = (InstigatorActor == VictimActor);
	const bool bPlayerAttacker = !bSelfHit && IsPlayerOwnedActor(InstigatorActor);
	const bool bHostile = !InstigatorActor || AreActorsHostile(InstigatorActor, VictimActor);

	if (bPlayerAttacker && bHostile)
	{
		PlayGameplaySFX(
			bIsWeakspot ? EGASFeedbackEvent::HitMarker_Crit : EGASFeedbackEvent::HitMarker_Normal,
			HitLocation,
			InstigatorActor
		);

		const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
		if (bIsWeakspot || (Now - LastHitFeedbackWorldTime) >= 0.035)
		{
			LastHitFeedbackWorldTime = Now;
			OnPlayerCombatHitFeedback.Broadcast(bIsWeakspot, false);
		}
	}

	if (IsPlayerOwnedActor(VictimActor))
	{
		PlayGameplaySFX(EGASFeedbackEvent::PlayerHurt, HitLocation, VictimActor);
	}
	else if (Cast<APawn>(VictimActor) != nullptr && VictimSurface == EPhysicalSurface::SurfaceType_Default)
	{
		VictimSurface = EPhysicalSurface::SurfaceType4; // EnemyArmor
	}

	PlaySurfaceFeedback(
		EGASFeedbackEvent::Impact,
		VictimSurface,
		HitLocation,
		HitNormal,
		VictimActor
	);
}

void UGASAudioSubsystem::NotifyCombatKill(AActor* KillerActor, AActor* VictimActor)
{
	if (!KillerActor || KillerActor == VictimActor || !IsPlayerOwnedActor(KillerActor))
	{
		return;
	}

	if (VictimActor && !AreActorsHostile(KillerActor, VictimActor))
	{
		return;
	}

	PlayGameplaySFX(EGASFeedbackEvent::KillConfirm, FVector::ZeroVector, KillerActor);

	if (GetWorld())
	{
		LastHitFeedbackWorldTime = GetWorld()->GetTimeSeconds();
	}
	OnPlayerCombatHitFeedback.Broadcast(false, true);
}

void UGASAudioSubsystem::TriggerMusicDuck(const float HoldSeconds, const float DuckMultiplier)
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld() || !IsValid(ActiveMusicComp) || CurrentMusicState == EGASMusicState::Stopped)
	{
		return;
	}

	const UGASAudioSettings* Settings = GetDefault<UGASAudioSettings>();
	const float AttackSec = Settings ? Settings->MusicDuckAttackSeconds : 0.04f;
	const float TargetMult = FMath::Clamp(
		DuckMultiplier > 0.0f ? DuckMultiplier : (Settings ? Settings->MusicDuckVolumeMultiplier : 0.52f),
		0.1f,
		1.0f
	);

	bIsMusicDucked = true;
	CurrentDuckMultiplier = TargetMult;
	ApplyCurrentMixToActiveMusic(AttackSec);

	World->GetTimerManager().ClearTimer(MusicDuckReleaseTimerHandle);
	World->GetTimerManager().SetTimer(
		MusicDuckReleaseTimerHandle,
		this,
		&UGASAudioSubsystem::HandleMusicDuckRelease,
		FMath::Max(0.02f, HoldSeconds),
		false
	);
}

void UGASAudioSubsystem::HandleMusicDuckRelease()
{
	if (!bIsMusicDucked)
	{
		return;
	}

	bIsMusicDucked = false;
	CurrentDuckMultiplier = 1.0f;

	const UGASAudioSettings* Settings = GetDefault<UGASAudioSettings>();
	const float ReleaseSec = Settings ? Settings->MusicDuckReleaseSeconds : 0.25f;
	ApplyCurrentMixToActiveMusic(ReleaseSec);
}

namespace
{
	void RetireLoopInstance(FGASManagedLoopInstance& Inst, const float FadeOutSeconds)
	{
		if (IsValid(Inst.AudioComp))
		{
			if (FadeOutSeconds > KINDA_SMALL_NUMBER && Inst.AudioComp->IsPlaying())
			{
				Inst.AudioComp->bAutoDestroy = true;
				Inst.AudioComp->FadeOut(FadeOutSeconds, 0.0f);
			}
			else
			{
				Inst.AudioComp->Stop();
				Inst.AudioComp->DestroyComponent();
			}
			Inst.AudioComp = nullptr;
		}

		if (IsValid(Inst.VFXComp))
		{
			Inst.VFXComp->Deactivate();
			Inst.VFXComp = nullptr;
		}
	}
}

bool UGASAudioSubsystem::StartManagedLoop(
	AActor* OwnerActor,
	const EGASFeedbackEvent EventType,
	FName LoopKey,
	const bool bAutoDetectSurfaceBelow,
	const EPhysicalSurface OverrideSurface,
	const float FadeInSeconds,
	const float VolumeScale)
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld() || !OwnerActor || EventType == EGASFeedbackEvent::None)
	{
		return false;
	}

	if (LoopKey.IsNone())
	{
		LoopKey = FName(TEXT("DefaultLoop"));
	}

	EPhysicalSurface TargetSurface = OverrideSurface;
	if (bAutoDetectSurfaceBelow)
	{
		FHitResult GroundHit;
		EPhysicalSurface DetectedSurface = EPhysicalSurface::SurfaceType_Default;
		if (DetectSurfaceBelowActor(OwnerActor, GroundHit, DetectedSurface))
		{
			TargetSurface = DetectedSurface;
		}
	}

	// 检查同 Actor + LoopKey 是否已有同类循环在播（避免重复叠加）
	for (int32 i = ActiveManagedLoops.Num() - 1; i >= 0; --i)
	{
		FGASManagedLoopInstance& Existing = ActiveManagedLoops[i];
		if (!Existing.OwnerActor.IsValid())
		{
			RetireLoopInstance(Existing, 0.0f);
			ActiveManagedLoops.RemoveAtSwap(i);
			continue;
		}

		if (Existing.OwnerActor.Get() == OwnerActor && Existing.LoopKey == LoopKey)
		{
			const bool bAudioAlive = IsValid(Existing.AudioComp) && Existing.AudioComp->IsPlaying();
			if (Existing.EventType == EventType && Existing.SurfaceType == TargetSurface && bAudioAlive)
			{
				return true;
			}

			RetireLoopInstance(Existing, FadeInSeconds > 0.0f ? FadeInSeconds : 0.08f);
			ActiveManagedLoops.RemoveAtSwap(i);
		}
	}

	UGASFeedbackLibraryData* Lib = GetFeedbackLibrary();
	if (!Lib)
	{
		LogMissingFeedbackStub(EventType, TargetSurface, TEXT("DefaultFeedbackLibrary not assigned"));
		return false;
	}

	bool bUsedFallback = false;
	const FGASSurfaceFeedbackRow* Row = Lib->FindRow(EventType, TargetSurface, bUsedFallback);
	if (!Row || !Row->Entry.HasAnyAsset())
	{
		const EPhysicalSurface StubSurf = Row ? Row->SurfaceType.GetValue() : TargetSurface;
		const FString Hint = Row ? Row->PendingHint : TEXT("Pending Loop Sound/VFX slot");
		LogMissingFeedbackStub(EventType, StubSurf, Hint);
		return false;
	}

	const FGASFeedbackEntry& Entry = Row->Entry;
	USceneComponent* AttachTarget = OwnerActor->GetRootComponent();
	UAudioComponent* SpawnedAudio = nullptr;
	UNiagaraComponent* SpawnedVFX = nullptr;

	if (USoundBase* ChosenSound = SelectVariationNonRepeating(EventType, Row->SurfaceType.GetValue(), Entry))
	{
		const float Vol = FMath::Clamp(Entry.VolumeMultiplier * VolumeScale, 0.0f, 4.0f);
		const float MinP = FMath::Min(Entry.PitchMin, Entry.PitchMax);
		const float MaxP = FMath::Max(Entry.PitchMin, Entry.PitchMax);
		const float Pitch = FMath::Clamp(FMath::FRandRange(MinP, MaxP), 0.2f, 3.0f);
		const float InitialVol = (FadeInSeconds > KINDA_SMALL_NUMBER) ? 0.01f : Vol;

		if (Entry.bIs2D || !AttachTarget)
		{
			SpawnedAudio = UGameplayStatics::SpawnSound2D(
				World,
				ChosenSound,
				InitialVol,
				Pitch,
				0.0f,
				Entry.ConcurrencyOverride,
				false,
				true
			);
		}
		else
		{
			SpawnedAudio = UGameplayStatics::SpawnSoundAttached(
				ChosenSound,
				AttachTarget,
				NAME_None,
				FVector::ZeroVector,
				EAttachLocation::KeepRelativeOffset,
				true,
				InitialVol,
				Pitch,
				0.0f,
				Entry.AttenuationOverride,
				Entry.ConcurrencyOverride,
				true
			);
		}

		if (SpawnedAudio && FadeInSeconds > KINDA_SMALL_NUMBER)
		{
			SpawnedAudio->AdjustVolume(FadeInSeconds, Vol);
		}
	}

	if (Entry.VFX && AttachTarget)
	{
		SpawnedVFX = UNiagaraFunctionLibrary::SpawnSystemAttached(
			Entry.VFX,
			AttachTarget,
			NAME_None,
			FVector::ZeroVector,
			FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset,
			true
		);
	}

	if (!SpawnedAudio && !SpawnedVFX)
	{
		return false;
	}

	FGASManagedLoopInstance NewInstance;
	NewInstance.OwnerActor = OwnerActor;
	NewInstance.LoopKey = LoopKey;
	NewInstance.EventType = EventType;
	NewInstance.SurfaceType = TargetSurface;
	NewInstance.AudioComp = SpawnedAudio;
	NewInstance.VFXComp = SpawnedVFX;
	ActiveManagedLoops.Add(MoveTemp(NewInstance));
	return true;
}

void UGASAudioSubsystem::StopManagedLoop(AActor* OwnerActor, FName LoopKey, const float FadeOutSeconds)
{
	if (!OwnerActor)
	{
		return;
	}

	if (LoopKey.IsNone())
	{
		LoopKey = FName(TEXT("DefaultLoop"));
	}

	for (int32 i = ActiveManagedLoops.Num() - 1; i >= 0; --i)
	{
		FGASManagedLoopInstance& Inst = ActiveManagedLoops[i];
		if (!Inst.OwnerActor.IsValid())
		{
			RetireLoopInstance(Inst, 0.0f);
			ActiveManagedLoops.RemoveAtSwap(i);
			continue;
		}

		if (Inst.OwnerActor.Get() == OwnerActor && Inst.LoopKey == LoopKey)
		{
			RetireLoopInstance(Inst, FadeOutSeconds);
			ActiveManagedLoops.RemoveAtSwap(i);
		}
	}
}

bool UGASAudioSubsystem::UpdateManagedLoopSurface(
	AActor* OwnerActor,
	FName LoopKey,
	const float CrossfadeSeconds,
	const float VolumeScale)
{
	if (!OwnerActor)
	{
		return false;
	}

	if (LoopKey.IsNone())
	{
		LoopKey = FName(TEXT("DefaultLoop"));
	}

	for (const FGASManagedLoopInstance& Inst : ActiveManagedLoops)
	{
		if (Inst.OwnerActor.Get() == OwnerActor && Inst.LoopKey == LoopKey)
		{
			FHitResult Hit;
			EPhysicalSurface NewSurface = EPhysicalSurface::SurfaceType_Default;
			if (!DetectSurfaceBelowActor(OwnerActor, Hit, NewSurface))
			{
				return true;
			}

			if (NewSurface == Inst.SurfaceType.GetValue())
			{
				return true;
			}

			const EGASFeedbackEvent SavedEvent = Inst.EventType;
			return StartManagedLoop(OwnerActor, SavedEvent, LoopKey, false, NewSurface, CrossfadeSeconds, VolumeScale);
		}
	}

	return false;
}

void UGASAudioSubsystem::StopAllManagedLoopsForActor(AActor* OwnerActor, const float FadeOutSeconds)
{
	if (!OwnerActor)
	{
		return;
	}

	for (int32 i = ActiveManagedLoops.Num() - 1; i >= 0; --i)
	{
		FGASManagedLoopInstance& Inst = ActiveManagedLoops[i];
		if (!Inst.OwnerActor.IsValid() || Inst.OwnerActor.Get() == OwnerActor)
		{
			RetireLoopInstance(Inst, Inst.OwnerActor.IsValid() ? FadeOutSeconds : 0.0f);
			ActiveManagedLoops.RemoveAtSwap(i);
		}
	}
}

bool UGASAudioSubsystem::IsManagedLoopActive(AActor* OwnerActor, const FName LoopKey) const
{
	if (!OwnerActor)
	{
		return false;
	}

	for (const FGASManagedLoopInstance& Inst : ActiveManagedLoops)
	{
		if (Inst.OwnerActor.Get() != OwnerActor)
		{
			continue;
		}

		if (!LoopKey.IsNone() && Inst.LoopKey != LoopKey)
		{
			continue;
		}

		if (IsValid(Inst.AudioComp) && Inst.AudioComp->IsPlaying())
		{
			return true;
		}
	}

	return false;
}

// ----------------------------------------------------------------------------
// 单节点遭遇战调度接口
// ----------------------------------------------------------------------------
void UGASAudioSubsystem::NotifyEncounterWaveStarted(const int32 WaveIndex, const int32 TotalWaves)
{
	const UGASAudioSettings* Settings = GetDefault<UGASAudioSettings>();
	if (TotalWaves >= 2 && WaveIndex >= TotalWaves - 1)
	{
		if (Settings && !Settings->ClimaxTrackId.IsNone())
		{
			if (PlayMusicTrackById(Settings->ClimaxTrackId, EGASMusicState::Elite, Settings->ClimaxCrossfadeSeconds))
			{
				return;
			}
		}
		SetMusicState(EGASMusicState::Elite);
		return;
	}

	SetMusicState(EGASMusicState::Combat);
}

void UGASAudioSubsystem::NotifyEncounterCleared()
{
	SetMusicState(EGASMusicState::Victory);
}

// ----------------------------------------------------------------------------
// CS 风格运行时音频控制台指令 (PIE 中按 ~ 打开控制台输入 gas.*)
// ----------------------------------------------------------------------------
namespace
{
	void PrintAudioConsoleFeedback(const FString& Message, const FColor Color = FColor::Cyan)
	{
		UE_LOG(LogTemp, Display, TEXT("[GASAudioCmd] %s"), *Message);
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 4.0f, Color, FString::Printf(TEXT("[GAS Audio] %s"), *Message));
		}
	}

	UGASAudioSubsystem* GetAudioSubsystemForConsole(UWorld* InWorld)
	{
		if (!InWorld || !InWorld->IsGameWorld())
		{
			PrintAudioConsoleFeedback(TEXT("Please enter PIE (Play) first before running gas.* audio commands."), FColor::Yellow);
			return nullptr;
		}
		return InWorld->GetSubsystem<UGASAudioSubsystem>();
	}

	bool ParseMusicStateToken(const FString& Token, EGASMusicState& OutState)
	{
		if (Token.Equals(TEXT("explore"), ESearchCase::IgnoreCase) || Token.Equals(TEXT("0")))
		{
			OutState = EGASMusicState::Explore;
			return true;
		}
		if (Token.Equals(TEXT("combat"), ESearchCase::IgnoreCase) || Token.Equals(TEXT("1")))
		{
			OutState = EGASMusicState::Combat;
			return true;
		}
		if (Token.Equals(TEXT("elite"), ESearchCase::IgnoreCase) || Token.Equals(TEXT("2")))
		{
			OutState = EGASMusicState::Elite;
			return true;
		}
		if (Token.Equals(TEXT("victory"), ESearchCase::IgnoreCase) || Token.Equals(TEXT("3")))
		{
			OutState = EGASMusicState::Victory;
			return true;
		}
		if (Token.Equals(TEXT("stop"), ESearchCase::IgnoreCase) || Token.Equals(TEXT("stopped"), ESearchCase::IgnoreCase))
		{
			OutState = EGASMusicState::Stopped;
			return true;
		}
		return false;
	}

	FAutoConsoleCommandWithWorldAndArgs CmdGASMusic(
		TEXT("gas.music"),
		TEXT("Switch adaptive music vertical mix state in PIE: gas.music <explore|combat|elite|victory|stop> [fadeSec]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
		{
			UGASAudioSubsystem* Sub = GetAudioSubsystemForConsole(World);
			if (!Sub)
			{
				return;
			}

			if (Args.Num() == 0)
			{
				PrintAudioConsoleFeedback(TEXT("Usage: gas.music <explore|combat|elite|victory|stop> [fadeSec]"), FColor::Yellow);
				return;
			}

			EGASMusicState TargetState = EGASMusicState::Explore;
			if (!ParseMusicStateToken(Args[0], TargetState))
			{
				PrintAudioConsoleFeedback(FString::Printf(TEXT("Unknown state '%s'. Use: explore, combat, elite, victory, stop."), *Args[0]), FColor::Red);
				return;
			}

			const float OverrideFade = (Args.Num() >= 2) ? FCString::Atof(*Args[1]) : -1.0f;
			Sub->SetMusicState(TargetState, OverrideFade);
			PrintAudioConsoleFeedback(Sub->GetAudioDebugString(), FColor::Green);
		})
	);

	FAutoConsoleCommandWithWorldAndArgs CmdGASTrack(
		TEXT("gas.track"),
		TEXT("Crossfade to track by ID or index: gas.track <TrackId|Index> [explore|combat|elite|victory] [crossfadeSec]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
		{
			UGASAudioSubsystem* Sub = GetAudioSubsystemForConsole(World);
			if (!Sub)
			{
				return;
			}

			if (Args.Num() == 0)
			{
				PrintAudioConsoleFeedback(TEXT("Usage: gas.track <TrackId|Index> [explore|combat|elite|victory] [crossfadeSec]"), FColor::Yellow);
				return;
			}

			EGASMusicState InitialState = Sub->GetCurrentMusicState();
			if (InitialState == EGASMusicState::Stopped)
			{
				InitialState = EGASMusicState::Combat;
			}
			if (Args.Num() >= 2)
			{
				ParseMusicStateToken(Args[1], InitialState);
			}

			const float CrossfadeSec = (Args.Num() >= 3) ? FCString::Atof(*Args[2]) : -1.0f;

			bool bOk = false;
			if (Args[0].IsNumeric())
			{
				bOk = Sub->PlayMusicTrackByIndex(FCString::Atoi(*Args[0]), InitialState, CrossfadeSec);
			}
			else
			{
				bOk = Sub->PlayMusicTrackById(FName(*Args[0]), InitialState, CrossfadeSec);
			}

			PrintAudioConsoleFeedback(
				bOk ? Sub->GetAudioDebugString() : FString::Printf(TEXT("Track '%s' not found."), *Args[0]),
				bOk ? FColor::Green : FColor::Red
			);
		})
	);

	FAutoConsoleCommandWithWorldAndArgs CmdGASMuffle(
		TEXT("gas.muffle"),
		TEXT("Toggle low-pass muffle filter: gas.muffle <1|0> [reason]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
		{
			UGASAudioSubsystem* Sub = GetAudioSubsystemForConsole(World);
			if (!Sub)
			{
				return;
			}

			if (Args.Num() == 0)
			{
				PrintAudioConsoleFeedback(TEXT("Usage: gas.muffle <1|0> [reason]"), FColor::Yellow);
				return;
			}

			const bool bEnable = Args[0].Equals(TEXT("1")) || Args[0].Equals(TEXT("true"), ESearchCase::IgnoreCase) || Args[0].Equals(TEXT("on"), ESearchCase::IgnoreCase);
			const FName Reason = (Args.Num() >= 2) ? FName(*Args[1]) : FName(TEXT("Console"));
			Sub->SetMusicMuffled(bEnable, Reason);
			PrintAudioConsoleFeedback(Sub->GetAudioDebugString(), FColor::Green);
		})
	);

	FAutoConsoleCommandWithWorldAndArgs CmdGASAmbience(
		TEXT("gas.ambience"),
		TEXT("Control 2D wind ambience bed: gas.ambience <0|volume>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
		{
			UGASAudioSubsystem* Sub = GetAudioSubsystemForConsole(World);
			if (!Sub)
			{
				return;
			}

			if (Args.Num() == 0)
			{
				PrintAudioConsoleFeedback(TEXT("Usage: gas.ambience <0|volume> (e.g. 0 to mute, 0.65 to play)"), FColor::Yellow);
				return;
			}

			const float Vol = FCString::Atof(*Args[0]);
			if (Vol <= 0.0f)
			{
				Sub->StopAmbienceBed(1.0f);
			}
			else
			{
				const UGASAudioSettings* Settings = GetDefault<UGASAudioSettings>();
				USoundBase* AmbSound = (Settings && !Settings->DefaultAmbienceBed.IsNull())
					? Settings->DefaultAmbienceBed.LoadSynchronous()
					: nullptr;
				if (!AmbSound)
				{
					PrintAudioConsoleFeedback(TEXT("DefaultAmbienceBed is not configured in GAS Audio Director."), FColor::Red);
					return;
				}
				Sub->PlayAmbienceBed(AmbSound, 1.0f, Vol);
			}
			PrintAudioConsoleFeedback(Sub->GetAudioDebugString(), FColor::Green);
		})
	);

	FAutoConsoleCommandWithWorldAndArgs CmdGASAudioStatus(
		TEXT("gas.audio.status"),
		TEXT("Print current GAS Audio Subsystem state"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
		{
			if (UGASAudioSubsystem* Sub = GetAudioSubsystemForConsole(World))
			{
				PrintAudioConsoleFeedback(Sub->GetAudioDebugString(), FColor::Cyan);
			}
		})
	);

	FAutoConsoleCommandWithWorldAndArgs CmdGASAudioStubs(
		TEXT("gas.audio.stubs"),
		TEXT("Toggle missing feedback stub logs/prints: gas.audio.stubs <1|0>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() == 0)
			{
				PrintAudioConsoleFeedback(FString::Printf(TEXT("Usage: gas.audio.stubs <1|0> (current override=%d)"), GRuntimeFeedbackStubOverride), FColor::Yellow);
				return;
			}
			const bool bEnable = Args[0].Equals(TEXT("1")) || Args[0].Equals(TEXT("true"), ESearchCase::IgnoreCase) || Args[0].Equals(TEXT("on"), ESearchCase::IgnoreCase);
			GRuntimeFeedbackStubOverride = bEnable ? 1 : 0;
			PrintAudioConsoleFeedback(FString::Printf(TEXT("FeedbackStub notifications: %s"), bEnable ? TEXT("ON") : TEXT("OFF")), FColor::Green);
		})
	);

	FAutoConsoleCommandWithWorldAndArgs CmdGASSFX(
		TEXT("gas.sfx"),
		TEXT("Trigger feedback event at player location: gas.sfx <EventName> [Default|Concrete|Metal|Water|EnemyArmor]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
		{
			UGASAudioSubsystem* Sub = GetAudioSubsystemForConsole(World);
			if (!Sub)
			{
				return;
			}

			if (Args.Num() == 0)
			{
				PrintAudioConsoleFeedback(TEXT("Usage: gas.sfx <EventName> [Surface] (e.g. gas.sfx Footstep Concrete | gas.sfx HitMarker_Crit | gas.sfx Explosion)"), FColor::Yellow);
				return;
			}

			const UEnum* EventEnum = StaticEnum<EGASFeedbackEvent>();
			EGASFeedbackEvent MatchedEvent = EGASFeedbackEvent::None;
			if (EventEnum)
			{
				for (int32 i = 0; i < EventEnum->NumEnums() - 1; ++i)
				{
					const FString EnumShort = EventEnum->GetNameStringByIndex(i);
					if (EnumShort.Equals(Args[0], ESearchCase::IgnoreCase))
					{
						MatchedEvent = static_cast<EGASFeedbackEvent>(EventEnum->GetValueByIndex(i));
						break;
					}
				}
			}

			if (MatchedEvent == EGASFeedbackEvent::None)
			{
				PrintAudioConsoleFeedback(FString::Printf(TEXT("Unknown feedback event '%s'."), *Args[0]), FColor::Red);
				return;
			}

			EPhysicalSurface Surface = EPhysicalSurface::SurfaceType_Default;
			if (Args.Num() >= 2 && !ParseSurfaceToken(Args[1], Surface))
			{
				PrintAudioConsoleFeedback(FString::Printf(TEXT("Unknown surface '%s'. Use Default/Concrete/Metal/Water/EnemyArmor."), *Args[1]), FColor::Red);
				return;
			}

			APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0);
			const FVector PlayLoc = PlayerPawn ? PlayerPawn->GetActorLocation() : FVector::ZeroVector;
			const bool bPlayed = Sub->PlaySurfaceFeedback(MatchedEvent, Surface, PlayLoc, FVector::UpVector, PlayerPawn);
			PrintAudioConsoleFeedback(
				FString::Printf(TEXT("gas.sfx %s [%s] -> %s"), *Args[0], SurfaceToShortName(Surface), bPlayed ? TEXT("Triggered") : TEXT("Stub/NotFound")),
				bPlayed ? FColor::Green : FColor::Yellow
			);
		})
	);

	FAutoConsoleCommandWithWorldAndArgs CmdGASAudioHelp(
		TEXT("gas.audio.help"),
		TEXT("List all gas.* audio debug console commands"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
		{
			PrintAudioConsoleFeedback(TEXT("gas.music <explore|combat|elite|victory|stop> | gas.track <Id|Idx> | gas.muffle <1|0> | gas.ambience <0|vol> | gas.sfx <Event> [Surface] | gas.audio.stubs <1|0> | gas.audio.status"), FColor::Cyan);
		})
	);
}
