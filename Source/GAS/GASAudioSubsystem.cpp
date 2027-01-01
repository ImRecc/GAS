// Copyright Epic Games, Inc. All Rights Reserved.

#include "GASAudioSubsystem.h"
#include "CombatEventBusSubsystem.h"
#include "DoomBaseCharacter.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundConcurrency.h"
#include "TimerManager.h"

namespace
{
	constexpr float MinActiveAudioVolume = 0.001f;
	int32 GRuntimeFeedbackStubOverride = -1; // -1 = defer to UGASAudioSettings::bLogMissingFeedbackStubs
	int32 GRuntimeAudioTraceEnabled = 0;

	void TraceAudioEvent(const FString& Message, const FColor Color = FColor::Silver)
	{
		if (GRuntimeAudioTraceEnabled <= 0)
		{
			return;
		}
		UE_LOG(LogTemp, Display, TEXT("[GASAudioTrace] %s"), *Message);
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 3.0f, Color, FString::Printf(TEXT("[Trace] %s"), *Message));
		}
	}

	const TCHAR* EventToShortName(const EGASFeedbackEvent EventType)
	{
		const UEnum* EventEnum = StaticEnum<EGASFeedbackEvent>();
		return EventEnum ? *EventEnum->GetNameStringByValue(static_cast<int64>(EventType)) : TEXT("UnknownEvent");
	}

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
		case EGASFeedbackEvent::WeaponFire_ShotgunAlt:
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
}

// ----------------------------------------------------------------------------
// UGASAudioSettings 默认配置预设
// ----------------------------------------------------------------------------
UGASAudioSettings::UGASAudioSettings()
{
	CategoryName = TEXT("Game");
	SectionName = TEXT("GAS Audio Director");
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
}

void UGASAudioSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	if (!InWorld.IsGameWorld())
	{
		return;
	}

	if (UCombatEventBusSubsystem* EventBus = InWorld.GetSubsystem<UCombatEventBusSubsystem>())
	{
		EventBus->OnCombatBarkRequested.AddUniqueDynamic(this, &UGASAudioSubsystem::HandleCombatBarkRequested);
		EventBus->OnActorDied.AddUniqueDynamic(this, &UGASAudioSubsystem::HandleBusActorDied);
		EventBus->OnCombatHitOccurred.AddUniqueDynamic(this, &UGASAudioSubsystem::HandleBusCombatHitOccurred);
		EventBus->OnGameplaySFXRequested.AddUniqueDynamic(this, &UGASAudioSubsystem::HandleBusGameplaySFXRequested);
		EventBus->OnSurfaceFeedbackRequested.AddUniqueDynamic(this, &UGASAudioSubsystem::HandleBusSurfaceFeedbackRequested);
		EventBus->OnManagedLoopRequested.AddUniqueDynamic(this, &UGASAudioSubsystem::HandleBusManagedLoopRequested);
		EventBus->OnManagedLoopModulationRequested.AddUniqueDynamic(this, &UGASAudioSubsystem::HandleBusManagedLoopModulationRequested);
		EventBus->OnThreatPriorityDuckRequested.AddUniqueDynamic(this, &UGASAudioSubsystem::HandleBusThreatPriorityDuckRequested);
	}
}

void UGASAudioSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ThreatDuckReleaseTimerHandle);
		if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
		{
			EventBus->OnCombatBarkRequested.RemoveDynamic(this, &UGASAudioSubsystem::HandleCombatBarkRequested);
			EventBus->OnActorDied.RemoveDynamic(this, &UGASAudioSubsystem::HandleBusActorDied);
			EventBus->OnCombatHitOccurred.RemoveDynamic(this, &UGASAudioSubsystem::HandleBusCombatHitOccurred);
			EventBus->OnGameplaySFXRequested.RemoveDynamic(this, &UGASAudioSubsystem::HandleBusGameplaySFXRequested);
			EventBus->OnSurfaceFeedbackRequested.RemoveDynamic(this, &UGASAudioSubsystem::HandleBusSurfaceFeedbackRequested);
			EventBus->OnManagedLoopRequested.RemoveDynamic(this, &UGASAudioSubsystem::HandleBusManagedLoopRequested);
			EventBus->OnManagedLoopModulationRequested.RemoveDynamic(this, &UGASAudioSubsystem::HandleBusManagedLoopModulationRequested);
			EventBus->OnThreatPriorityDuckRequested.RemoveDynamic(this, &UGASAudioSubsystem::HandleBusThreatPriorityDuckRequested);
		}
	}
	bIsThreatDuckActive = false;
	ActiveThreatPlayerSFXScale = 1.0f;

	for (FGASManagedLoopInstance& LoopInst : ActiveManagedLoops)
	{
		if (AActor* Owner = LoopInst.OwnerActor.Get())
		{
			Owner->OnDestroyed.RemoveDynamic(this, &UGASAudioSubsystem::HandleLoopOwnerDestroyed);
		}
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

	Super::Deinitialize();
}

void UGASAudioSubsystem::HandleCombatBarkRequested(AActor* SpeakerActor, EGASFeedbackEvent BarkEvent, float VolumeScale)
{
	if (!IsValid(SpeakerActor) || BarkEvent == EGASFeedbackEvent::None)
	{
		return;
	}

	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(SpeakerActor))
	{
		if (DoomChar->bIsDead)
		{
			return;
		}
	}

	PlayGameplaySFX(
		BarkEvent,
		SpeakerActor->GetActorLocation() + FVector(0.0f, 0.0f, 75.0f),
		SpeakerActor,
		VolumeScale,
		FMath::FRandRange(0.95f, 1.05f)
	);
}

void UGASAudioSubsystem::HandleBusActorDied(AActor* DeadActor, AActor* KillerActor)
{
	if (!DeadActor)
	{
		return;
	}
	NotifyCombatKill(KillerActor, DeadActor);
	StopAllManagedLoopsForActor(DeadActor, 0.08f);
}

void UGASAudioSubsystem::HandleBusCombatHitOccurred(
	AActor* InstigatorActor,
	AActor* VictimActor,
	bool bIsWeakspot,
	float EffectiveDamage,
	bool bVictimDiedNow,
	FVector HitLocation,
	FVector HitNormal,
	EPhysicalSurface VictimSurface)
{
	NotifyCombatHit(InstigatorActor, VictimActor, bIsWeakspot, HitLocation, HitNormal, VictimSurface);
}

void UGASAudioSubsystem::HandleBusGameplaySFXRequested(
	EGASFeedbackEvent EventType,
	FVector Location,
	AActor* ContextActor,
	float VolumeScale,
	float PitchScale)
{
	PlayGameplaySFX(EventType, Location, ContextActor, VolumeScale, PitchScale);
}

void UGASAudioSubsystem::HandleBusSurfaceFeedbackRequested(
	EGASFeedbackEvent EventType,
	EPhysicalSurface SurfaceType,
	FVector Location,
	FVector Normal,
	AActor* ContextActor,
	float VolumeScale,
	float PitchScale,
	USceneComponent* AttachedTo)
{
	PlaySurfaceFeedback(EventType, SurfaceType, Location, Normal, ContextActor, VolumeScale, PitchScale, AttachedTo);
}

void UGASAudioSubsystem::HandleBusManagedLoopRequested(
	AActor* OwnerActor,
	bool bStart,
	EGASFeedbackEvent EventType,
	FName LoopKey,
	bool bAutoDetectSurface,
	EPhysicalSurface OverrideSurface,
	float FadeSeconds,
	float VolumeScale)
{
	if (!OwnerActor)
	{
		return;
	}
	if (bStart)
	{
		StartManagedLoop(OwnerActor, EventType, LoopKey, bAutoDetectSurface, OverrideSurface, FadeSeconds, VolumeScale);
	}
	else if (LoopKey.IsNone())
	{
		StopAllManagedLoopsForActor(OwnerActor, FadeSeconds);
	}
	else
	{
		StopManagedLoop(OwnerActor, LoopKey, FadeSeconds);
	}
}

void UGASAudioSubsystem::HandleBusManagedLoopModulationRequested(
	AActor* OwnerActor,
	FName LoopKey,
	FName FloatParamName,
	float FloatParamValue,
	float PitchMultiplier,
	float VolumeMultiplier,
	float LowPassCutoffHz)
{
	if (!OwnerActor || LoopKey.IsNone())
	{
		return;
	}
	if (!FloatParamName.IsNone() && IsManagedLoopMetaSound(OwnerActor, LoopKey))
	{
		SetManagedLoopFloatParameter(OwnerActor, LoopKey, FloatParamName, FloatParamValue);
		return;
	}
	if (PitchMultiplier > 0.0f)
	{
		SetManagedLoopPitchAndVolume(OwnerActor, LoopKey, PitchMultiplier, VolumeMultiplier, 0.08f);
	}
	if (LowPassCutoffHz > 0.0f)
	{
		SetManagedLoopLowPassFilter(OwnerActor, LoopKey, LowPassCutoffHz);
	}
}

void UGASAudioSubsystem::HandleBusThreatPriorityDuckRequested(float HoldSeconds, float MusicDuckMult, float PlayerSFXScale)
{
	TriggerThreatPriorityDuck(HoldSeconds, MusicDuckMult, PlayerSFXScale);
}

// ----------------------------------------------------------------------------
// 内部组件销毁与调试摘要工具
// ----------------------------------------------------------------------------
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
		TEXT("ThreatSFXScale: %.2f (Active=%d) | Loops: %d | FeedbackLib: %s"),
		ActiveThreatPlayerSFXScale,
		bIsThreatDuckActive ? 1 : 0,
		ActiveManagedLoops.Num(),
		GetFeedbackLibrary() ? TEXT("Loaded") : TEXT("Missing")
	);
}

FString UGASAudioSubsystem::GetManagedLoopsDebugString() const
{
	if (ActiveManagedLoops.IsEmpty())
	{
		return TEXT("ActiveManagedLoops: 0");
	}

	const UEnum* EventEnum = StaticEnum<EGASFeedbackEvent>();
	FString Result = FString::Printf(TEXT("ActiveManagedLoops: %d"), ActiveManagedLoops.Num());
	for (int32 i = 0; i < ActiveManagedLoops.Num(); ++i)
	{
		const FGASManagedLoopInstance& Inst = ActiveManagedLoops[i];
		const FString OwnerName = Inst.OwnerActor.IsValid() ? Inst.OwnerActor->GetName() : TEXT("<Destroyed>");
		const FString EventName = EventEnum ? EventEnum->GetNameStringByValue(static_cast<int64>(Inst.EventType)) : TEXT("Unknown");
		const bool bPlaying = IsValid(Inst.AudioComp) && Inst.AudioComp->IsPlaying();
		const FString SoundName = (IsValid(Inst.AudioComp) && Inst.AudioComp->GetSound()) ? Inst.AudioComp->GetSound()->GetName() : TEXT("None");
		Result += FString::Printf(
			TEXT("\n  [%d] Owner=%s | Key=%s | Event=%s | Surf=%s | Sound=%s | Playing=%d | Spatial=%d"),
			i,
			*OwnerName,
			*Inst.LoopKey.ToString(),
			*EventName,
			SurfaceToShortName(Inst.SurfaceType.GetValue()),
			*SoundName,
			bPlaying ? 1 : 0,
			(IsValid(Inst.AudioComp) && Inst.AudioComp->bAllowSpatialization) ? 1 : 0
		);
	}
	return Result;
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

	// 单帧并发预算上限（防霰弹/三连发密集撞墙导致音频与粒子尖峰）
	if (EventType == EGASFeedbackEvent::Impact || EventType == EGASFeedbackEvent::Footstep)
	{
		if (GFrameCounter != LastFeedbackBudgetFrame)
		{
			LastFeedbackBudgetFrame = GFrameCounter;
			ImpactFeedbackCountThisFrame = 0;
		}
		const UGASAudioSettings* BudgetSettings = GetDefault<UGASAudioSettings>();
		const int32 MaxPerFrame = BudgetSettings ? FMath::Max(1, BudgetSettings->MaxImpactFeedbackPerFrame) : 4;
		if (ImpactFeedbackCountThisFrame >= MaxPerFrame)
		{
			TraceAudioEvent(
				FString::Printf(TEXT("[DROPPED_BUDGET] %s [%s] frame=%llu limit=%d"),
					EventToShortName(EventType), SurfaceToShortName(SurfaceType), static_cast<unsigned long long>(GFrameCounter), MaxPerFrame),
				FColor::Orange
			);
			return false;
		}
		++ImpactFeedbackCountThisFrame;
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

	const FVector EffectiveLocation = (!AttachedTo && EventType == EGASFeedbackEvent::Impact)
		? (Location + Normal * 5.0f)
		: Location;

	bool bTriggeredAny = false;
	if (USoundBase* ChosenSound = SelectVariationNonRepeating(EventType, Row->SurfaceType.GetValue(), Entry))
	{
		float ThreatAtten = 1.0f;
		if (bIsThreatDuckActive
			&& (IsPlayerWeaponAudioEvent(EventType) || EventType == EGASFeedbackEvent::Impact || EventType == EGASFeedbackEvent::Footstep))
		{
			ThreatAtten = ActiveThreatPlayerSFXScale;
		}
		const float Vol = FMath::Clamp(Entry.VolumeMultiplier * VolumeScale * ThreatAtten, 0.0f, 4.0f);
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
				true,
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
				EffectiveLocation,
				Vol,
				Pitch,
				0.0f,
				Entry.AttenuationOverride,
				Entry.ConcurrencyOverride
			);
		}
		TraceAudioEvent(
			FString::Printf(TEXT("Play %s [%s] | %s | %s | Vol=%.2f Pitch=%.2f | Ctx=%s"),
				EventToShortName(EventType),
				SurfaceToShortName(Row->SurfaceType.GetValue()),
				*ChosenSound->GetName(),
				bPlayAs2D ? TEXT("2D") : (AttachedTo ? TEXT("3D-Attach") : TEXT("3D-Loc")),
				Vol,
				Pitch,
				ContextActor ? *ContextActor->GetName() : TEXT("None")),
			bPlayAs2D ? FColor::Green : FColor::Cyan
		);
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
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Entry.VFX, EffectiveLocation, VFXRot);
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

bool UGASAudioSubsystem::TriggerActorFootstep(AActor* StepActor, const float VolumeScale, const float PitchScale)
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
		VolumeScale,
		PitchScale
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

void UGASAudioSubsystem::TriggerThreatPriorityDuck(const float HoldSeconds, const float MusicDuckMult, const float PlayerSFXVolumeScale)
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld())
	{
		return;
	}

	bIsThreatDuckActive = true;
	ActiveThreatPlayerSFXScale = FMath::Clamp(PlayerSFXVolumeScale, 0.15f, 1.0f);

	TraceAudioEvent(
		FString::Printf(TEXT("ThreatPriorityDuck(Hold=%.2fs, PlayerSFX=%.2f)"),
			HoldSeconds, ActiveThreatPlayerSFXScale),
		FColor::Red
	);

	World->GetTimerManager().ClearTimer(ThreatDuckReleaseTimerHandle);
	World->GetTimerManager().SetTimer(
		ThreatDuckReleaseTimerHandle,
		this,
		&UGASAudioSubsystem::HandleThreatDuckRelease,
		FMath::Max(0.05f, HoldSeconds),
		false
	);
}

void UGASAudioSubsystem::HandleThreatDuckRelease()
{
	bIsThreatDuckActive = false;
	ActiveThreatPlayerSFXScale = 1.0f;
}

void UGASAudioSubsystem::ClearThreatPriorityDuck()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ThreatDuckReleaseTimerHandle);
	}
	bIsThreatDuckActive = false;
	ActiveThreatPlayerSFXScale = 1.0f;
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
		float ThreatAtten = 1.0f;
		if (bIsThreatDuckActive
			&& (IsPlayerWeaponAudioEvent(EventType) || EventType == EGASFeedbackEvent::Impact || EventType == EGASFeedbackEvent::Footstep))
		{
			ThreatAtten = ActiveThreatPlayerSFXScale;
		}
		const float Vol = FMath::Clamp(Entry.VolumeMultiplier * VolumeScale * ThreatAtten, 0.0f, 4.0f);
		const float MinP = FMath::Min(Entry.PitchMin, Entry.PitchMax);
		const float MaxP = FMath::Max(Entry.PitchMin, Entry.PitchMax);
		const float Pitch = FMath::Clamp(FMath::FRandRange(MinP, MaxP), 0.2f, 3.0f);

		// 关键修复：SpawnSound 的 VolumeMultiplier 始终保持 1.0f，且 bAutoDestroy=false，
		// 统一由 AdjustVolume 控制动态增益（彻底根除旧代码传 InitialVol=0.01f 导致的永久 -40dB 乘法锁死！）
		if (Entry.bIs2D || !AttachTarget)
		{
			SpawnedAudio = UGameplayStatics::SpawnSound2D(
				World,
				ChosenSound,
				1.0f,
				Pitch,
				0.0f,
				Entry.ConcurrencyOverride,
				false,
				false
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
				1.0f,
				Pitch,
				0.0f,
				Entry.AttenuationOverride,
				Entry.ConcurrencyOverride,
				false
			);
		}

		if (SpawnedAudio)
		{
			if (FadeInSeconds > KINDA_SMALL_NUMBER)
			{
				SpawnedAudio->AdjustVolume(0.0f, MinActiveAudioVolume);
				SpawnedAudio->AdjustVolume(FadeInSeconds, FMath::Max(MinActiveAudioVolume, Vol));
			}
			else
			{
				SpawnedAudio->AdjustVolume(0.0f, FMath::Max(MinActiveAudioVolume, Vol));
			}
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
	NewInstance.BaseVolume = FMath::Clamp(Entry.VolumeMultiplier * VolumeScale, 0.0f, 4.0f);
	OwnerActor->OnDestroyed.AddUniqueDynamic(this, &UGASAudioSubsystem::HandleLoopOwnerDestroyed);
	ActiveManagedLoops.Add(MoveTemp(NewInstance));
	TraceAudioEvent(
		FString::Printf(TEXT("LoopSTART Owner=%s Key=%s Event=%s Surf=%s Sound=%s"),
			*OwnerActor->GetName(),
			*LoopKey.ToString(),
			EventToShortName(EventType),
			SurfaceToShortName(TargetSurface),
			(SpawnedAudio && SpawnedAudio->GetSound()) ? *SpawnedAudio->GetSound()->GetName() : TEXT("None")),
		FColor::Emerald
	);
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
			TraceAudioEvent(
				FString::Printf(TEXT("LoopSTOP Owner=%s Key=%s Fade=%.2fs"), *OwnerActor->GetName(), *LoopKey.ToString(), FadeOutSeconds),
				FColor::Silver
			);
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
	const bool bStopAll = (OwnerActor == nullptr);
	int32 StoppedCount = 0;
	for (int32 i = ActiveManagedLoops.Num() - 1; i >= 0; --i)
	{
		FGASManagedLoopInstance& Inst = ActiveManagedLoops[i];
		if (bStopAll || !Inst.OwnerActor.IsValid() || Inst.OwnerActor.Get() == OwnerActor)
		{
			RetireLoopInstance(Inst, Inst.OwnerActor.IsValid() ? FadeOutSeconds : 0.0f);
			ActiveManagedLoops.RemoveAtSwap(i);
			++StoppedCount;
		}
	}
	if (StoppedCount > 0)
	{
		TraceAudioEvent(FString::Printf(TEXT("LoopSTOPALL Owner=%s Count=%d Fade=%.2fs"),
			OwnerActor ? *OwnerActor->GetName() : TEXT("<ALL>"), StoppedCount, FadeOutSeconds), FColor::Yellow);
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

bool UGASAudioSubsystem::SetManagedLoopPitchAndVolume(
	AActor* OwnerActor,
	FName LoopKey,
	const float PitchMultiplier,
	const float VolumeMultiplier,
	const float VolumeFadeSeconds)
{
	if (!OwnerActor)
	{
		return false;
	}

	if (LoopKey.IsNone())
	{
		LoopKey = FName(TEXT("DefaultLoop"));
	}

	const float ClampedPitch = FMath::Clamp(PitchMultiplier, 0.2f, 3.0f);
	for (FGASManagedLoopInstance& Inst : ActiveManagedLoops)
	{
		if (Inst.OwnerActor.Get() != OwnerActor || Inst.LoopKey != LoopKey)
		{
			continue;
		}
		if (!IsValid(Inst.AudioComp) || !Inst.AudioComp->IsPlaying())
		{
			return false;
		}
		Inst.AudioComp->SetPitchMultiplier(ClampedPitch);
		const float TargetVol = FMath::Clamp(Inst.BaseVolume * VolumeMultiplier, 0.0f, 4.0f);
		// 统一走 AdjustVolume（VolumeMultiplier 保持 1.0f 基准）
		Inst.AudioComp->AdjustVolume(FMath::Max(0.0f, VolumeFadeSeconds), FMath::Max(MinActiveAudioVolume, TargetVol));
		return true;
	}
	return false;
}

bool UGASAudioSubsystem::SetManagedLoopLowPassFilter(AActor* OwnerActor, FName LoopKey, const float CutoffHz)
{
	if (!OwnerActor)
	{
		return false;
	}

	if (LoopKey.IsNone())
	{
		LoopKey = FName(TEXT("DefaultLoop"));
	}

	const float ClampedHz = FMath::Clamp(CutoffHz, 200.0f, 20000.0f);
	const bool bEnableLPF = (ClampedHz < 19500.0f);
	for (FGASManagedLoopInstance& Inst : ActiveManagedLoops)
	{
		if (Inst.OwnerActor.Get() != OwnerActor || Inst.LoopKey != LoopKey)
		{
			continue;
		}
		if (!IsValid(Inst.AudioComp) || !Inst.AudioComp->IsPlaying())
		{
			return false;
		}
		Inst.AudioComp->SetLowPassFilterEnabled(bEnableLPF);
		if (bEnableLPF)
		{
			Inst.AudioComp->SetLowPassFilterFrequency(ClampedHz);
		}
		return true;
	}
	return false;
}

bool UGASAudioSubsystem::SetManagedLoopFloatParameter(
	AActor* OwnerActor,
	FName LoopKey,
	FName ParamName,
	const float Value)
{
	if (!OwnerActor || ParamName.IsNone())
	{
		return false;
	}

	if (LoopKey.IsNone())
	{
		LoopKey = FName(TEXT("DefaultLoop"));
	}

	for (FGASManagedLoopInstance& Inst : ActiveManagedLoops)
	{
		if (Inst.OwnerActor.Get() != OwnerActor || Inst.LoopKey != LoopKey)
		{
			continue;
		}
		if (!IsValid(Inst.AudioComp) || !Inst.AudioComp->IsPlaying())
		{
			return false;
		}
		Inst.AudioComp->SetFloatParameter(ParamName, Value);
		return true;
	}
	return false;
}

bool UGASAudioSubsystem::IsManagedLoopMetaSound(AActor* OwnerActor, FName LoopKey) const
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
		if (Inst.OwnerActor.Get() != OwnerActor || Inst.LoopKey != LoopKey)
		{
			continue;
		}
		if (!IsValid(Inst.AudioComp) || !Inst.AudioComp->IsPlaying())
		{
			return false;
		}
		if (const USoundBase* Snd = Inst.AudioComp->GetSound())
		{
			return Snd->GetClass() && Snd->GetClass()->GetFName() == FName(TEXT("MetaSoundSource"));
		}
		return false;
	}
	return false;
}

void UGASAudioSubsystem::HandleLoopOwnerDestroyed(AActor* DestroyedActor)
{
	if (DestroyedActor)
	{
		StopAllManagedLoopsForActor(DestroyedActor, 0.05f);
	}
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

	EGASFeedbackEvent FindFeedbackEventByName(const FString& Token)
	{
		const UEnum* EventEnum = StaticEnum<EGASFeedbackEvent>();
		if (!EventEnum)
		{
			return EGASFeedbackEvent::None;
		}
		for (int32 i = 0; i < EventEnum->NumEnums() - 1; ++i)
		{
			const FString EnumShort = EventEnum->GetNameStringByIndex(i);
			if (EnumShort.Equals(Token, ESearchCase::IgnoreCase))
			{
				return static_cast<EGASFeedbackEvent>(EventEnum->GetValueByIndex(i));
			}
		}
		return EGASFeedbackEvent::None;
	}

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

			const EGASFeedbackEvent MatchedEvent = FindFeedbackEventByName(Args[0]);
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

	FAutoConsoleCommandWithWorldAndArgs CmdGASSFX3D(
		TEXT("gas.sfx.3d"),
		TEXT("Trigger 3D spatialized feedback in front of camera: gas.sfx.3d <EventName> [DistCm=600] [Surface=Default] [Pitch=1.0]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
		{
			UGASAudioSubsystem* Sub = GetAudioSubsystemForConsole(World);
			if (!Sub)
			{
				return;
			}

			if (Args.Num() == 0)
			{
				PrintAudioConsoleFeedback(TEXT("Usage: gas.sfx.3d <EventName> [DistCm=600] [Surface=Default] [Pitch=1.0]"), FColor::Yellow);
				return;
			}

			const EGASFeedbackEvent MatchedEvent = FindFeedbackEventByName(Args[0]);
			if (MatchedEvent == EGASFeedbackEvent::None)
			{
				PrintAudioConsoleFeedback(FString::Printf(TEXT("Unknown feedback event '%s'."), *Args[0]), FColor::Red);
				return;
			}

			const float DistCm = (Args.Num() >= 2) ? FMath::Max(0.0f, FCString::Atof(*Args[1])) : 600.0f;
			EPhysicalSurface Surface = EPhysicalSurface::SurfaceType_Default;
			if (Args.Num() >= 3 && !ParseSurfaceToken(Args[2], Surface))
			{
				PrintAudioConsoleFeedback(FString::Printf(TEXT("Unknown surface '%s'. Use Default/Concrete/Metal/Water/EnemyArmor."), *Args[2]), FColor::Red);
				return;
			}
			const float PitchScale = (Args.Num() >= 4) ? FMath::Clamp(FCString::Atof(*Args[3]), 0.2f, 3.0f) : 1.0f;

			FVector SpawnLoc = FVector::ZeroVector;
			if (APlayerController* PC = UGameplayStatics::GetPlayerController(World, 0))
			{
				FVector ViewLoc;
				FRotator ViewRot;
				PC->GetPlayerViewPoint(ViewLoc, ViewRot);
				SpawnLoc = ViewLoc + ViewRot.Vector() * DistCm;
			}
			else if (APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0))
			{
				SpawnLoc = PlayerPawn->GetActorLocation() + PlayerPawn->GetActorForwardVector() * DistCm;
			}

			// ContextActor=nullptr 强制保留 3D 空间衰减（即使武器类事件也可测 3D 距离感）
			const bool bPlayed = Sub->PlaySurfaceFeedback(MatchedEvent, Surface, SpawnLoc, FVector::UpVector, nullptr, 1.0f, PitchScale, nullptr);
			PrintAudioConsoleFeedback(
				FString::Printf(TEXT("gas.sfx.3d %s [%s] Dist=%.0fcm Pitch=%.2f -> %s"),
					*Args[0], SurfaceToShortName(Surface), DistCm, PitchScale, bPlayed ? TEXT("Triggered") : TEXT("Stub/NotFound")),
				bPlayed ? FColor::Green : FColor::Yellow
			);
		})
	);

	FAutoConsoleCommandWithWorldAndArgs CmdGASAudioList(
		TEXT("gas.audio.list"),
		TEXT("List rows in DA_Feedback_Master: gas.audio.list [filter]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
		{
			UGASAudioSubsystem* Sub = GetAudioSubsystemForConsole(World);
			if (!Sub)
			{
				return;
			}

			UGASFeedbackLibraryData* Lib = Sub->GetFeedbackLibrary();
			if (!Lib)
			{
				PrintAudioConsoleFeedback(TEXT("FeedbackLibrary is not loaded."), FColor::Red);
				return;
			}

			const FString Filter = (Args.Num() >= 1) ? Args[0] : FString();
			const UEnum* EventEnum = StaticEnum<EGASFeedbackEvent>();
			int32 Shown = 0;
			int32 StubCount = 0;
			for (int32 i = 0; i < Lib->Rows.Num(); ++i)
			{
				const FGASSurfaceFeedbackRow& Row = Lib->Rows[i];
				const FString EventName = EventEnum ? EventEnum->GetNameStringByValue(static_cast<int64>(Row.EventType)) : TEXT("Unknown");
				if (!Filter.IsEmpty() && !Row.RowTitle.Contains(Filter) && !EventName.Contains(Filter))
				{
					continue;
				}
				const bool bHasAsset = Row.Entry.HasAnyAsset();
				if (!bHasAsset)
				{
					++StubCount;
				}
				UE_LOG(LogTemp, Display,
					TEXT("[GASAudioList] [%s] %s | Surf=%s | %s | Var=%d | Vol=%.2f | Pitch=[%.2f,%.2f] | Atten=%s | Conc=%s"),
					bHasAsset ? TEXT("OK") : TEXT("STUB"),
					*EventName,
					SurfaceToShortName(Row.SurfaceType.GetValue()),
					Row.Entry.bIs2D ? TEXT("2D") : TEXT("3D"),
					Row.Entry.SoundVariations.Num(),
					Row.Entry.VolumeMultiplier,
					Row.Entry.PitchMin,
					Row.Entry.PitchMax,
					Row.Entry.AttenuationOverride ? *Row.Entry.AttenuationOverride->GetName() : TEXT("None"),
					Row.Entry.ConcurrencyOverride ? *Row.Entry.ConcurrencyOverride->GetName() : TEXT("None")
				);
				++Shown;
			}
			PrintAudioConsoleFeedback(
				FString::Printf(TEXT("DA_Feedback_Master: %d shown / %d total (stubs=%d). Full table written to Output Log."),
					Shown, Lib->Rows.Num(), StubCount),
				FColor::Cyan
			);
		})
	);

	FAutoConsoleCommandWithWorldAndArgs CmdGASAudioLoops(
		TEXT("gas.audio.loops"),
		TEXT("Dump all active managed audio loops to screen and Output Log"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
		{
			if (UGASAudioSubsystem* Sub = GetAudioSubsystemForConsole(World))
			{
				PrintAudioConsoleFeedback(Sub->GetManagedLoopsDebugString(), FColor::Cyan);
			}
		})
	);

	FAutoConsoleCommandWithWorldAndArgs CmdGASAudioLoopCtrl(
		TEXT("gas.audio.loop"),
		TEXT("Control managed loop on PlayerPawn: gas.audio.loop <start|stop|stopall> [EventName] [LoopKey] [Surface]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
		{
			UGASAudioSubsystem* Sub = GetAudioSubsystemForConsole(World);
			if (!Sub)
			{
				return;
			}

			APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0);
			if (!PlayerPawn)
			{
				PrintAudioConsoleFeedback(TEXT("PlayerPawn not found."), FColor::Red);
				return;
			}

			if (Args.Num() == 0)
			{
				PrintAudioConsoleFeedback(TEXT("Usage: gas.audio.loop <start|stop|stopall> [EventName] [LoopKey] [Surface]"), FColor::Yellow);
				return;
			}

			const FString Action = Args[0].ToLower();
			if (Action == TEXT("stopall"))
			{
				Sub->StopAllManagedLoopsForActor(PlayerPawn, 0.15f);
				PrintAudioConsoleFeedback(Sub->GetManagedLoopsDebugString(), FColor::Green);
				return;
			}
			if (Action == TEXT("stop"))
			{
				const FName LoopKey = (Args.Num() >= 2) ? FName(*Args[1]) : FName(TEXT("DebugLoop"));
				Sub->StopManagedLoop(PlayerPawn, LoopKey, 0.15f);
				PrintAudioConsoleFeedback(Sub->GetManagedLoopsDebugString(), FColor::Green);
				return;
			}
			if (Action == TEXT("start"))
			{
				if (Args.Num() < 2)
				{
					PrintAudioConsoleFeedback(TEXT("Usage: gas.audio.loop start <EventName> [LoopKey] [Surface]"), FColor::Yellow);
					return;
				}
				const EGASFeedbackEvent EventType = FindFeedbackEventByName(Args[1]);
				if (EventType == EGASFeedbackEvent::None)
				{
					PrintAudioConsoleFeedback(FString::Printf(TEXT("Unknown feedback event '%s'."), *Args[1]), FColor::Red);
					return;
				}
				const FName LoopKey = (Args.Num() >= 3) ? FName(*Args[2]) : FName(TEXT("DebugLoop"));
				EPhysicalSurface Surface = EPhysicalSurface::SurfaceType_Default;
				if (Args.Num() >= 4 && !ParseSurfaceToken(Args[3], Surface))
				{
					PrintAudioConsoleFeedback(FString::Printf(TEXT("Unknown surface '%s'."), *Args[3]), FColor::Red);
					return;
				}
				const bool bOk = Sub->StartManagedLoop(PlayerPawn, EventType, LoopKey, false, Surface, 0.08f, 1.0f);
				PrintAudioConsoleFeedback(
					FString::Printf(TEXT("gas.audio.loop start %s key=%s -> %s"), *Args[1], *LoopKey.ToString(), bOk ? TEXT("OK") : TEXT("Failed/Stub")),
					bOk ? FColor::Green : FColor::Yellow
				);
				return;
			}
			PrintAudioConsoleFeedback(TEXT("Unknown action. Use: start | stop | stopall"), FColor::Red);
		})
	);

	FAutoConsoleCommandWithWorldAndArgs CmdGASAudioTrace(
		TEXT("gas.audio.trace"),
		TEXT("Toggle live audio routing/drop trace logs: gas.audio.trace <1|0>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() == 0)
			{
				PrintAudioConsoleFeedback(FString::Printf(TEXT("Usage: gas.audio.trace <1|0> (current=%d)"), GRuntimeAudioTraceEnabled), FColor::Yellow);
				return;
			}
			const bool bEnable = Args[0].Equals(TEXT("1")) || Args[0].Equals(TEXT("true"), ESearchCase::IgnoreCase) || Args[0].Equals(TEXT("on"), ESearchCase::IgnoreCase);
			GRuntimeAudioTraceEnabled = bEnable ? 1 : 0;
			PrintAudioConsoleFeedback(FString::Printf(TEXT("GAS Audio Trace: %s"), bEnable ? TEXT("ON") : TEXT("OFF")), FColor::Green);
		})
	);

	FAutoConsoleCommandWithWorldAndArgs CmdGASAudioHelp(
		TEXT("gas.audio.help"),
		TEXT("List all gas.* audio debug console commands"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
		{
			PrintAudioConsoleFeedback(
				TEXT("gas.sfx | gas.sfx.3d | gas.audio.list [filter] | gas.audio.loops | gas.audio.loop <start|stop|stopall> | gas.audio.trace <1|0> | gas.audio.stubs <1|0> | gas.audio.status | gas.audio.help | (Music/Ambience: gas.music.stack | gas.music.state | gas.music.next | gas.music.testpress | gas.ambience)"),
				FColor::Cyan
			);
		})
	);
}
