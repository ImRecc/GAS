// Copyright Epic Games, Inc. All Rights Reserved.

#include "GASMusicDirectorSubsystem.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "CombatEventBusSubsystem.h"
#include "Components/AudioComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameplayTagContainer.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundWave.h"

namespace
{
	constexpr float MinMusicDeckActiveVolume = 0.001f;
	constexpr float MaxMusicRealDeltaSec = 0.1f;
	constexpr float DefaultMusicCrossfadeSec = 2.0f;
	constexpr float DefaultAmbienceCrossfadeSec = 3.0f;
	constexpr float DefaultAmbienceCombatVolumeScale = 0.6f;
	constexpr float AmbienceCombatFadeDownSec = 1.2f;
	constexpr float AmbienceCombatFadeUpSec = 2.0f;
	constexpr float AmbienceDebugScaleInterpSpeed = 3.0f;
	constexpr float DefaultMusicCombatDecaySec = 10.0f;
	constexpr float MusicMuffleTargetHz = 650.0f;
	constexpr float MusicUnmuffledTargetHz = 20000.0f;
	constexpr float MusicMuffleDisableThresholdHz = 19500.0f;
	constexpr float MusicMuffleTransitionSec = 0.2f;
	constexpr float MusicDuckAttackSec = 0.05f;
	constexpr float MusicDuckReleaseSec = 0.6f;
	constexpr float MusicClimaxFallbackBoost = 1.18f;
	constexpr float MusicMoodBoostInterpSpeed = 1.5f;
	constexpr float MusicRandomEntryMaxRatio = 0.55f;
	constexpr float MusicInfiniteLoopDurationThresholdSec = 9000.0f;

	const FName MusicMuffleReasonLowHealth(TEXT("LowHealth"));
	const FName MusicMuffleReasonDebugTest(TEXT("DebugTest"));

	bool IsMusicPlayerRelatedActor(const AActor* Actor)
	{
		if (!Actor)
		{
			return false;
		}
		if (const APawn* Pawn = Cast<APawn>(Actor))
		{
			return Pawn->IsPlayerControlled();
		}
		if (const APawn* InstPawn = Actor->GetInstigator())
		{
			if (InstPawn->IsPlayerControlled())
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

	bool IsMusicEnemyActor(const AActor* Actor)
	{
		if (!Actor || IsMusicPlayerRelatedActor(Actor))
		{
			return false;
		}
		if (const UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(const_cast<AActor*>(Actor)))
		{
			static const FGameplayTag PlayerTag = FGameplayTag::RequestGameplayTag(FName("Team.Player"), false);
			static const FGameplayTag EnemyTag = FGameplayTag::RequestGameplayTag(FName("Team.Enemy"), false);
			if (PlayerTag.IsValid() && ASC->HasMatchingGameplayTag(PlayerTag))
			{
				return false;
			}
			if (EnemyTag.IsValid() && ASC->HasMatchingGameplayTag(EnemyTag))
			{
				return true;
			}
		}
		return Cast<APawn>(Actor) != nullptr;
	}

	float ResolveRawTrackDurationSec(const USoundBase* Sound)
	{
		if (!Sound)
		{
			return 0.0f;
		}
		// USoundWave 勾选 bLooping 时 GetDuration() 会返回 INDEFINITELY_LOOPING_DURATION(10000s)，优先读原始 Duration 字段防曲尾接力失效
		if (const USoundWave* Wave = Cast<USoundWave>(Sound))
		{
			if (Wave->Duration > 0.1f && Wave->Duration < MusicInfiniteLoopDurationThresholdSec)
			{
				return Wave->Duration;
			}
		}
		const float Dur = Sound->GetDuration();
		return (Dur > 0.1f && Dur < MusicInfiniteLoopDurationThresholdSec) ? Dur : 0.0f;
	}

	const TCHAR* MoodToString(const EGASMusicMood Mood)
	{
		switch (Mood)
		{
		case EGASMusicMood::Stopped:         return TEXT("Stopped");
		case EGASMusicMood::Explore:         return TEXT("Explore");
		case EGASMusicMood::Combat:          return TEXT("Combat");
		case EGASMusicMood::Climax:          return TEXT("Climax");
		case EGASMusicMood::PostCombatQuiet: return TEXT("Quiet");
		default:                             return TEXT("Unknown");
		}
	}

	void PrintMusicConsole(const FString& Message, const FColor Color = FColor::Cyan)
	{
		UE_LOG(LogTemp, Display, TEXT("[GASMusic] %s"), *Message);
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 5.0f, Color, Message);
		}
	}

	UGASMusicDirectorSubsystem* GetMusicDirectorForConsole(UWorld* InWorld)
	{
		if (!InWorld || !InWorld->IsGameWorld())
		{
			PrintMusicConsole(TEXT("[GASMusic] Please enter PIE first."), FColor::Yellow);
			return nullptr;
		}
		return InWorld->GetSubsystem<UGASMusicDirectorSubsystem>();
	}
}

bool UGASMusicDirectorSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld();
}

void UGASMusicDirectorSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	if (!InWorld.IsGameWorld())
	{
		return;
	}

	LastTickRealTime = FPlatformTime::Seconds();

	if (UCombatEventBusSubsystem* EventBus = InWorld.GetSubsystem<UCombatEventBusSubsystem>())
	{
		EventBus->OnEncounterMusicStateChanged.AddUniqueDynamic(this, &UGASMusicDirectorSubsystem::HandleBusEncounterMusicStateChanged);
		EventBus->OnMusicDuckRequested.AddUniqueDynamic(this, &UGASMusicDirectorSubsystem::HandleBusMusicDuckRequested);
		EventBus->OnMusicMuffleChanged.AddUniqueDynamic(this, &UGASMusicDirectorSubsystem::HandleBusMusicMuffleChanged);
		EventBus->OnMusicSuppressionClearRequested.AddUniqueDynamic(this, &UGASMusicDirectorSubsystem::HandleBusMusicSuppressionClearRequested);
		EventBus->OnCombatHitOccurred.AddUniqueDynamic(this, &UGASMusicDirectorSubsystem::HandleBusCombatHitOccurred);
		EventBus->OnActorDied.AddUniqueDynamic(this, &UGASMusicDirectorSubsystem::HandleBusActorDied);
		EventBus->OnPlayerLowHealthChanged.AddUniqueDynamic(this, &UGASMusicDirectorSubsystem::HandleBusPlayerLowHealthChanged);
		EventBus->OnThreatPriorityDuckRequested.AddUniqueDynamic(this, &UGASMusicDirectorSubsystem::HandleBusThreatPriorityDuckRequested);
	}
}

void UGASMusicDirectorSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
		{
			EventBus->OnEncounterMusicStateChanged.RemoveDynamic(this, &UGASMusicDirectorSubsystem::HandleBusEncounterMusicStateChanged);
			EventBus->OnMusicDuckRequested.RemoveDynamic(this, &UGASMusicDirectorSubsystem::HandleBusMusicDuckRequested);
			EventBus->OnMusicMuffleChanged.RemoveDynamic(this, &UGASMusicDirectorSubsystem::HandleBusMusicMuffleChanged);
			EventBus->OnMusicSuppressionClearRequested.RemoveDynamic(this, &UGASMusicDirectorSubsystem::HandleBusMusicSuppressionClearRequested);
			EventBus->OnCombatHitOccurred.RemoveDynamic(this, &UGASMusicDirectorSubsystem::HandleBusCombatHitOccurred);
			EventBus->OnActorDied.RemoveDynamic(this, &UGASMusicDirectorSubsystem::HandleBusActorDied);
			EventBus->OnPlayerLowHealthChanged.RemoveDynamic(this, &UGASMusicDirectorSubsystem::HandleBusPlayerLowHealthChanged);
			EventBus->OnThreatPriorityDuckRequested.RemoveDynamic(this, &UGASMusicDirectorSubsystem::HandleBusThreatPriorityDuckRequested);
		}
	}

	for (auto& Pair : ActiveLoadHandles)
	{
		if (Pair.Value.IsValid())
		{
			Pair.Value->CancelHandle();
		}
	}
	ActiveLoadHandles.Empty();

	DestroyDeckImmediate(Decks[0]);
	DestroyDeckImmediate(Decks[1]);
	DestroyAmbienceDeckImmediate(AmbienceDecks[0]);
	DestroyAmbienceDeckImmediate(AmbienceDecks[1]);

	for (TWeakObjectPtr<UAudioComponent>& StingerWeak : ActiveStingerComps)
	{
		if (UAudioComponent* Comp = StingerWeak.Get())
		{
			if (IsValid(Comp))
			{
				Comp->Stop();
				Comp->DestroyComponent();
			}
		}
	}
	ActiveStingerComps.Empty();

	ThemeStack.Empty();
	ActiveTheme = nullptr;
	PreloadedThemeSounds.Empty();
	TrackShuffleMap.Empty();

	ActiveDeckIndex = 0;
	ActiveAmbienceDeckIndex = 0;
	NextPushOrder = 1;
	LastTickRealTime = -1.0;
	CurrentMood = EGASMusicMood::Stopped;
	bEncounterLocked = false;
	bEncounterIsClimax = false;
	bPendingStartAfterPreload = false;
	bPendingStingerAfterPreload = false;
	bPendingAmbienceAfterPreload = false;
	CombatDecayRemainingSec = 0.0f;
	PostCombatQuietRemainingSec = 0.0f;
	CurrentMoodVolumeBoost = 1.0f;
	CurrentAmbienceCombatScale = 1.0f;
	AmbienceDebugVolumeScale = 1.0f;
	CurrentAmbienceDebugScale = 1.0f;

	ActiveMuffleReasons.Empty();
	CurrentMuffleCutoffHz = MusicUnmuffledTargetHz;
	bMuffleSettled = true;

	DuckTargetMultiplier = 1.0f;
	DuckHoldRemainingSec = 0.0f;
	CurrentDuckMultiplier = 1.0f;

	Super::Deinitialize();
}

TStatId UGASMusicDirectorSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UGASMusicDirectorSubsystem, STATGROUP_Tickables);
}

void UGASMusicDirectorSubsystem::Tick(float DeltaTime)
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld() || World->bIsTearingDown)
	{
		return;
	}

	const double NowReal = FPlatformTime::Seconds();
	const float RealDeltaTime = (LastTickRealTime > 0.0)
		? FMath::Clamp(static_cast<float>(NowReal - LastTickRealTime), 0.0f, MaxMusicRealDeltaSec)
		: 0.0f;
	LastTickRealTime = NowReal;

	if (RealDeltaTime <= 0.0f)
	{
		return;
	}

	if (ThemeStack.Num() > 0)
	{
		bool bHasInvalidSource = false;
		for (const FGASMusicStackEntry& Entry : ThemeStack)
		{
			if (!Entry.Source.IsValid() || !IsValid(Entry.Theme))
			{
				bHasInvalidSource = true;
				break;
			}
		}
		if (bHasInvalidSource)
		{
			PruneInvalidStackAndCache();
			RefreshActiveThemeIfChanged();
		}
	}

	// 自由交火脱战与战后留白统一用真实壁钟时间推进，遭遇战锁定期间暂停自动脱战
	if (!bEncounterLocked && (CurrentMood == EGASMusicMood::Combat || CurrentMood == EGASMusicMood::Climax))
	{
		CombatDecayRemainingSec = FMath::Max(0.0f, CombatDecayRemainingSec - RealDeltaTime);
		if (CombatDecayRemainingSec <= 0.0f)
		{
			const float QuietSec = ActiveTheme ? FMath::Max(0.0f, ActiveTheme->PostCombatQuietSec) : 0.0f;
			if (QuietSec > KINDA_SMALL_NUMBER)
			{
				PostCombatQuietRemainingSec = QuietSec;
				TransitionToMood(EGASMusicMood::PostCombatQuiet, false);
			}
			else
			{
				TransitionToMood(EGASMusicMood::Explore, false);
			}
		}
	}
	else if (CurrentMood == EGASMusicMood::PostCombatQuiet)
	{
		PostCombatQuietRemainingSec = FMath::Max(0.0f, PostCombatQuietRemainingSec - RealDeltaTime);
		if (PostCombatQuietRemainingSec <= 0.0f)
		{
			TransitionToMood(EGASMusicMood::Explore, false);
		}
	}

	TickAudioDecks(RealDeltaTime);
	TickAmbienceDecks(RealDeltaTime);
}

void UGASMusicDirectorSubsystem::PushMusicTheme(UObject* Source, UDA_MusicTheme* Theme, int32 Priority)
{
	if (!IsValid(Source) || !IsValid(Theme))
	{
		return;
	}

	RequestAsyncPreloadForTheme(Theme);

	bool bUpdated = false;
	for (FGASMusicStackEntry& Entry : ThemeStack)
	{
		if (Entry.Source.Get() == Source)
		{
			Entry.Theme = Theme;
			Entry.Priority = Priority;
			Entry.PushOrder = NextPushOrder++;
			bUpdated = true;
			break;
		}
	}

	if (!bUpdated)
	{
		FGASMusicStackEntry NewEntry;
		NewEntry.Source = Source;
		NewEntry.Theme = Theme;
		NewEntry.Priority = Priority;
		NewEntry.PushOrder = NextPushOrder++;
		ThemeStack.Add(NewEntry);
	}

	PruneInvalidStackAndCache();
	RefreshActiveThemeIfChanged();
}

void UGASMusicDirectorSubsystem::PopMusicTheme(UObject* Source)
{
	if (!Source)
	{
		return;
	}

	for (int32 i = ThemeStack.Num() - 1; i >= 0; --i)
	{
		if (!ThemeStack[i].Source.IsValid() || ThemeStack[i].Source.Get() == Source)
		{
			ThemeStack.RemoveAtSwap(i);
		}
	}

	PruneInvalidStackAndCache();
	RefreshActiveThemeIfChanged();
}

void UGASMusicDirectorSubsystem::HandleBusEncounterMusicStateChanged(const bool bActive, const bool bIsClimax)
{
	if (bActive)
	{
		bEncounterLocked = true;
		bEncounterIsClimax = bIsClimax;
		const bool bEnteringCombat = (CurrentMood != EGASMusicMood::Combat && CurrentMood != EGASMusicMood::Climax);
		TransitionToMood(bIsClimax ? EGASMusicMood::Climax : EGASMusicMood::Combat, bEnteringCombat);
	}
	else
	{
		bEncounterLocked = false;
		bEncounterIsClimax = false;
		CombatDecayRemainingSec = 0.0f;

		const float QuietSec = ActiveTheme ? FMath::Max(0.0f, ActiveTheme->PostCombatQuietSec) : 0.0f;
		if (QuietSec > KINDA_SMALL_NUMBER)
		{
			PostCombatQuietRemainingSec = QuietSec;
			TransitionToMood(EGASMusicMood::PostCombatQuiet, false);
		}
		else
		{
			TransitionToMood(EGASMusicMood::Explore, false);
		}
	}
}

void UGASMusicDirectorSubsystem::HandleBusMusicDuckRequested(const float HoldSeconds, const float DuckMultiplier)
{
	RequestMusicDuckInternal(HoldSeconds, DuckMultiplier);
}

void UGASMusicDirectorSubsystem::HandleBusMusicMuffleChanged(const FName Reason, const bool bEnable)
{
	SetMusicMuffledInternal(Reason, bEnable);
}

void UGASMusicDirectorSubsystem::HandleBusMusicSuppressionClearRequested()
{
	ClearAllMusicSuppressions();
}

void UGASMusicDirectorSubsystem::HandleBusCombatHitOccurred(
	AActor* InstigatorActor,
	AActor* VictimActor,
	bool bIsWeakspot,
	float EffectiveDamage,
	bool bVictimDiedNow,
	FVector HitLocation,
	FVector HitNormal,
	EPhysicalSurface VictimSurface)
{
	// 仅在造成有效伤害且玩家受伤或玩家命中敌怪时切入交火，防止打墙/静态物体或零伤事件误触战斗配乐
	const bool bVictimIsPlayer = IsMusicPlayerRelatedActor(VictimActor);
	const bool bPlayerHitEnemy = IsMusicPlayerRelatedActor(InstigatorActor) && IsMusicEnemyActor(VictimActor);
	if (!VictimActor || InstigatorActor == VictimActor || EffectiveDamage <= 0.0f || (!bVictimIsPlayer && !bPlayerHitEnemy))
	{
		return;
	}

	const float DecaySec = ActiveTheme ? FMath::Max(1.0f, ActiveTheme->CombatDecaySec) : DefaultMusicCombatDecaySec;
	CombatDecayRemainingSec = DecaySec;

	if (!bEncounterLocked && CurrentMood != EGASMusicMood::Combat && CurrentMood != EGASMusicMood::Climax)
	{
		TransitionToMood(EGASMusicMood::Combat, true);
	}
}

void UGASMusicDirectorSubsystem::HandleBusActorDied(AActor* DeadActor, AActor* KillerActor)
{
	if (!DeadActor)
	{
		return;
	}

	// Boss 等事件源死亡时自动弹出其绑定的高优先级主题
	bool bWasStackSource = false;
	for (const FGASMusicStackEntry& Entry : ThemeStack)
	{
		if (Entry.Source.Get() == DeadActor)
		{
			bWasStackSource = true;
			break;
		}
	}
	if (bWasStackSource)
	{
		PopMusicTheme(DeadActor);
	}

	// 玩家死亡时仅强制清空全部 Muffle 与 Duck 防残留，背景曲按当前真实战况维持不强切探索
	if (const APawn* DeadPawn = Cast<APawn>(DeadActor); DeadPawn && DeadPawn->IsPlayerControlled())
	{
		ClearAllMusicSuppressions();
	}
}

void UGASMusicDirectorSubsystem::HandleBusPlayerLowHealthChanged(const bool bIsLowHealth)
{
	SetMusicMuffledInternal(MusicMuffleReasonLowHealth, bIsLowHealth);
}

void UGASMusicDirectorSubsystem::HandleBusThreatPriorityDuckRequested(const float HoldSeconds, const float MusicDuckMult, const float PlayerSFXScale)
{
	RequestMusicDuckInternal(HoldSeconds, MusicDuckMult);
}

void UGASMusicDirectorSubsystem::RequestAsyncPreloadForTheme(UDA_MusicTheme* Theme)
{
	if (!IsValid(Theme))
	{
		return;
	}

	TArray<FSoftObjectPath> AssetPaths;
	Theme->CollectSoftAssetPaths(AssetPaths);
	if (AssetPaths.IsEmpty())
	{
		return;
	}

	const TObjectKey<UDA_MusicTheme> ThemeKey(Theme);
	if (const TSharedPtr<FStreamableHandle>* ExistingHandle = ActiveLoadHandles.Find(ThemeKey))
	{
		if (ExistingHandle->IsValid() && ((*ExistingHandle)->IsLoadingInProgress() || (*ExistingHandle)->HasLoadCompleted()))
		{
			return;
		}
	}

	TWeakObjectPtr<UGASMusicDirectorSubsystem> WeakThis(this);
	TWeakObjectPtr<UDA_MusicTheme> WeakTheme(Theme);
	TSharedPtr<FStreamableHandle> Handle = StreamableManager.RequestAsyncLoad(
		AssetPaths,
		FStreamableDelegate::CreateLambda([WeakThis, WeakTheme]()
		{
			UGASMusicDirectorSubsystem* Self = WeakThis.Get();
			UDA_MusicTheme* LoadedTheme = WeakTheme.Get();
			if (!Self || !IsValid(LoadedTheme))
			{
				return;
			}

			FGASPreloadedThemeSounds& Cache = Self->PreloadedThemeSounds.FindOrAdd(LoadedTheme);
			Cache.Sounds.Reset();

			auto GatherLoaded = [&Cache](const TArray<FGASMusicTrackItem>& List)
			{
				for (const FGASMusicTrackItem& Item : List)
				{
					if (USoundBase* Snd = Item.Sound.Get())
					{
						Cache.Sounds.AddUnique(Snd);
					}
				}
			};
			GatherLoaded(LoadedTheme->ExploreTracks);
			GatherLoaded(LoadedTheme->CombatTracks);
			GatherLoaded(LoadedTheme->ClimaxTracks);
			for (const TSoftObjectPtr<USoundBase>& Stinger : LoadedTheme->CombatEnterStingers)
			{
				if (USoundBase* Snd = Stinger.Get())
				{
					Cache.Sounds.AddUnique(Snd);
				}
			}
			if (USoundBase* AmbSnd = LoadedTheme->AmbienceSound.Get())
			{
				Cache.Sounds.AddUnique(AmbSnd);
			}

			if (Self->ActiveTheme == LoadedTheme && Self->bPendingStartAfterPreload)
			{
				const bool bPlayStinger = Self->bPendingStingerAfterPreload;
				Self->bPendingStartAfterPreload = false;
				Self->bPendingStingerAfterPreload = false;
				Self->AdvanceOrSwitchTrack(true, bPlayStinger);
			}
			if (Self->ActiveTheme == LoadedTheme && Self->bPendingAmbienceAfterPreload)
			{
				Self->bPendingAmbienceAfterPreload = false;
				Self->RefreshAmbienceForActiveTheme();
			}
		}),
		FStreamableManager::AsyncLoadHighPriority
	);

	if (Handle.IsValid())
	{
		ActiveLoadHandles.Add(ThemeKey, Handle);
	}
}

void UGASMusicDirectorSubsystem::PruneInvalidStackAndCache()
{
	for (int32 i = ThemeStack.Num() - 1; i >= 0; --i)
	{
		if (!ThemeStack[i].Source.IsValid() || !IsValid(ThemeStack[i].Theme))
		{
			ThemeStack.RemoveAtSwap(i);
		}
	}

	auto IsThemeStillReferenced = [this](const UDA_MusicTheme* Theme) -> bool
	{
		if (!Theme)
		{
			return false;
		}
		if (ActiveTheme == Theme)
		{
			return true;
		}
		for (const FGASMusicStackEntry& Entry : ThemeStack)
		{
			if (Entry.Theme == Theme)
			{
				return true;
			}
		}
		for (int32 Idx = 0; Idx < 2; ++Idx)
		{
			if (Decks[Idx].bIsPlayingTrack && Decks[Idx].SourceTheme.Get() == Theme)
			{
				return true;
			}
			if (AmbienceDecks[Idx].bIsPlaying && AmbienceDecks[Idx].SourceTheme.Get() == Theme)
			{
				return true;
			}
		}
		return false;
	};

	for (auto It = PreloadedThemeSounds.CreateIterator(); It; ++It)
	{
		if (!IsValid(It.Key()) || !IsThemeStillReferenced(It.Key()))
		{
			It.RemoveCurrent();
		}
	}

	for (auto It = ActiveLoadHandles.CreateIterator(); It; ++It)
	{
		UDA_MusicTheme* ResolvedTheme = It.Key().ResolveObjectPtr();
		if (!IsValid(ResolvedTheme) || !IsThemeStillReferenced(ResolvedTheme))
		{
			if (It.Value().IsValid())
			{
				It.Value()->CancelHandle();
			}
			It.RemoveCurrent();
		}
	}
}

UDA_MusicTheme* UGASMusicDirectorSubsystem::ResolveTopTheme() const
{
	const FGASMusicStackEntry* BestEntry = nullptr;
	for (const FGASMusicStackEntry& Entry : ThemeStack)
	{
		if (!Entry.Source.IsValid() || !IsValid(Entry.Theme))
		{
			continue;
		}
		if (!BestEntry
			|| Entry.Priority > BestEntry->Priority
			|| (Entry.Priority == BestEntry->Priority && Entry.PushOrder > BestEntry->PushOrder))
		{
			BestEntry = &Entry;
		}
	}
	return BestEntry ? BestEntry->Theme.Get() : nullptr;
}

void UGASMusicDirectorSubsystem::RefreshActiveThemeIfChanged()
{
	UDA_MusicTheme* NewTop = ResolveTopTheme();
	if (NewTop == ActiveTheme)
	{
		return;
	}

	UDA_MusicTheme* PreviousTheme = ActiveTheme;
	ActiveTheme = NewTop;
	bPendingStartAfterPreload = false;
	bPendingStingerAfterPreload = false;
	bPendingAmbienceAfterPreload = false;

	// 环境音层必须先于 PostCombatQuiet 提前返回分支刷新，防止战后留白期内跨区漏切环境底噪
	RefreshAmbienceForActiveTheme(PreviousTheme);

	if (!ActiveTheme)
	{
		FadeOutAllDecks(DefaultMusicCrossfadeSec);
		return;
	}

	if (CurrentMood == EGASMusicMood::Stopped)
	{
		CurrentMood = bEncounterLocked
			? (bEncounterIsClimax ? EGASMusicMood::Climax : EGASMusicMood::Combat)
			: EGASMusicMood::Explore;
	}

	if (CurrentMood == EGASMusicMood::PostCombatQuiet)
	{
		FadeOutAllDecks(GetCurrentCrossfadeSec());
		return;
	}

	AdvanceOrSwitchTrack(true, false);
}

void UGASMusicDirectorSubsystem::RefreshAmbienceForActiveTheme(UDA_MusicTheme* PreviousTheme, const float OverrideFadeSec)
{
	const float FadeSec = (OverrideFadeSec >= 0.0f)
		? OverrideFadeSec
		: GetCurrentAmbienceCrossfadeSec(PreviousTheme);

	if (!ActiveTheme || ActiveTheme->AmbienceSound.IsNull() || AmbienceDebugVolumeScale <= 0.0f)
	{
		bPendingAmbienceAfterPreload = false;
		FadeOutAllAmbienceDecks(FadeSec);
		return;
	}

	USoundBase* LoadedSound = ActiveTheme->AmbienceSound.Get();
	if (!LoadedSound)
	{
		bPendingAmbienceAfterPreload = true;
		RequestAsyncPreloadForTheme(ActiveTheme);
		return;
	}

	// 同资产跨区切换时原地保活并平滑过渡音量，杜绝同一环境风声双碟叠加造成相位干涉
	int32 ExistingDeckIdx = INDEX_NONE;
	for (int32 Offset = 0; Offset < 2; ++Offset)
	{
		const int32 CandidateIdx = (ActiveAmbienceDeckIndex + Offset) % 2;
		const FGASAmbienceDeckState& Cand = AmbienceDecks[CandidateIdx];
		if (Cand.bIsPlaying && Cand.CurrentSound == LoadedSound && IsValid(Cand.AudioComp) && Cand.AudioComp->IsPlaying())
		{
			ExistingDeckIdx = CandidateIdx;
			break;
		}
	}

	if (ExistingDeckIdx != INDEX_NONE)
	{
		const int32 OtherIdx = 1 - ExistingDeckIdx;
		if (AmbienceDecks[OtherIdx].bIsPlaying)
		{
			AmbienceDecks[OtherIdx].bIsFadingOut = true;
			AmbienceDecks[OtherIdx].FadeSpeed = (FadeSec > KINDA_SMALL_NUMBER) ? (-1.0f / FadeSec) : -1000.0f;
		}

		FGASAmbienceDeckState& KeepDeck = AmbienceDecks[ExistingDeckIdx];
		KeepDeck.SourceTheme = ActiveTheme;
		KeepDeck.bIsFadingOut = false;
		KeepDeck.FadeSpeed = (KeepDeck.FadeAlpha < 1.0f)
			? ((FadeSec > KINDA_SMALL_NUMBER) ? (1.0f / FadeSec) : 1000.0f)
			: 0.0f;

		const float NewTargetVol = FMath::Max(0.0f, ActiveTheme->AmbienceVolumeMultiplier);
		KeepDeck.TargetBaseVolume = NewTargetVol;
		KeepDeck.BaseVolumeInterpSpeed = (FadeSec > KINDA_SMALL_NUMBER)
			? FMath::Max(0.05f, FMath::Abs(NewTargetVol - KeepDeck.CurrentBaseVolume) / FadeSec)
			: 1000.0f;
		ActiveAmbienceDeckIndex = ExistingDeckIdx;
		return;
	}

	const int32 NextDeckIdx = 1 - ActiveAmbienceDeckIndex;
	FGASAmbienceDeckState& OldDeck = AmbienceDecks[ActiveAmbienceDeckIndex];
	if (OldDeck.bIsPlaying)
	{
		OldDeck.bIsFadingOut = true;
		OldDeck.FadeSpeed = (FadeSec > KINDA_SMALL_NUMBER) ? (-1.0f / FadeSec) : -1000.0f;
	}

	StartAmbienceOnDeck(NextDeckIdx, ActiveTheme, LoadedSound, FadeSec);
	ActiveAmbienceDeckIndex = NextDeckIdx;
}

void UGASMusicDirectorSubsystem::StartAmbienceOnDeck(
	const int32 DeckIdx,
	UDA_MusicTheme* Theme,
	USoundBase* LoadedSound,
	const float CrossfadeSec)
{
	UWorld* World = GetWorld();
	if (!World || !LoadedSound || DeckIdx < 0 || DeckIdx > 1)
	{
		return;
	}

	FGASAmbienceDeckState& Deck = AmbienceDecks[DeckIdx];
	if (!IsValid(Deck.AudioComp))
	{
		Deck.AudioComp = UGameplayStatics::CreateSound2D(
			World,
			LoadedSound,
			1.0f,
			1.0f,
			0.0f,
			nullptr,
			false,
			false
		);
		if (!IsValid(Deck.AudioComp))
		{
			return;
		}
		Deck.AudioComp->bAutoDestroy = false;
	}
	else
	{
		Deck.AudioComp->Stop();
		Deck.AudioComp->SetSound(LoadedSound);
	}

	// 与配乐一致显式设 UI 音，防止武器轮盘 0.15x 慢动作导致环境风声掉调，且永不挂低通压闷
	Deck.AudioComp->bIsUISound = true;
	Deck.AudioComp->SetUISound(true);
	Deck.AudioComp->bAllowSpatialization = false;
	Deck.AudioComp->SetPitchMultiplier(1.0f);
	Deck.AudioComp->SetLowPassFilterEnabled(false);

	const float BaseVol = Theme ? FMath::Max(0.0f, Theme->AmbienceVolumeMultiplier) : 0.65f;
	Deck.CurrentSound = LoadedSound;
	Deck.SourceTheme = Theme;
	Deck.CurrentBaseVolume = BaseVol;
	Deck.TargetBaseVolume = BaseVol;
	Deck.BaseVolumeInterpSpeed = 1.0f;
	Deck.RawDurationSec = ResolveRawTrackDurationSec(LoadedSound);
	Deck.PlaybackPosSec = 0.0f;
	Deck.bIsFadingOut = false;
	Deck.bIsPlaying = true;

	if (CrossfadeSec > KINDA_SMALL_NUMBER)
	{
		Deck.FadeAlpha = 0.0f;
		Deck.FadeSpeed = 1.0f / CrossfadeSec;
		Deck.AudioComp->SetVolumeMultiplier(MinMusicDeckActiveVolume);
	}
	else
	{
		Deck.FadeAlpha = 1.0f;
		Deck.FadeSpeed = 0.0f;
		const float InitVol = Deck.CurrentBaseVolume * CurrentAmbienceCombatScale * CurrentAmbienceDebugScale;
		Deck.AudioComp->SetVolumeMultiplier(FMath::Max(MinMusicDeckActiveVolume, InitVol));
	}

	Deck.AudioComp->Play(0.0f);
}

void UGASMusicDirectorSubsystem::FadeOutAllAmbienceDecks(const float FadeSec)
{
	const float Speed = (FadeSec > KINDA_SMALL_NUMBER) ? (-1.0f / FadeSec) : -1000.0f;
	for (int32 i = 0; i < 2; ++i)
	{
		if (AmbienceDecks[i].bIsPlaying)
		{
			AmbienceDecks[i].bIsFadingOut = true;
			AmbienceDecks[i].FadeSpeed = Speed;
		}
	}
}

void UGASMusicDirectorSubsystem::TransitionToMood(const EGASMusicMood NewMood, const bool bPlayStingerOnCombatEnter)
{
	const EGASMusicMood OldMood = CurrentMood;
	CurrentMood = NewMood;

	if (!ActiveTheme)
	{
		if (NewMood == EGASMusicMood::Stopped)
		{
			FadeOutAllDecks(DefaultMusicCrossfadeSec);
		}
		return;
	}

	if (NewMood == EGASMusicMood::Stopped || NewMood == EGASMusicMood::PostCombatQuiet)
	{
		bPendingStartAfterPreload = false;
		bPendingStingerAfterPreload = false;
		const float FadeSec = (NewMood == EGASMusicMood::PostCombatQuiet && ActiveTheme->PostCombatQuietSec > 0.0f)
			? FMath::Min(GetCurrentCrossfadeSec(), ActiveTheme->PostCombatQuietSec)
			: GetCurrentCrossfadeSec();
		FadeOutAllDecks(FadeSec);
		return;
	}

	// ClimaxTracks 留空时自动复用 CombatTracks：若当前已在播战斗曲库则不断拍无缝推满响度与高频
	EGASMusicMood EffectivePoolMood = NewMood;
	const TArray<FGASMusicTrackItem>* TargetPool = ResolveTrackPool(ActiveTheme, NewMood, EffectivePoolMood);
	const FGASMusicDeckState& ActiveDeck = Decks[ActiveDeckIndex];

	if (!TargetPool || TargetPool->IsEmpty())
	{
		bPendingStartAfterPreload = false;
		bPendingStingerAfterPreload = false;
		FadeOutAllDecks(GetCurrentCrossfadeSec());
		return;
	}

	if (ActiveDeck.bIsPlayingTrack
		&& !ActiveDeck.bIsFadingOut
		&& ActiveDeck.SourceTheme.Get() == ActiveTheme
		&& ActiveDeck.SourcePoolMood == EffectivePoolMood
		&& OldMood != EGASMusicMood::Stopped)
	{
		if (bPlayStingerOnCombatEnter)
		{
			PlayCombatEnterStinger(ActiveTheme);
		}
		return;
	}

	AdvanceOrSwitchTrack(true, bPlayStingerOnCombatEnter);
}

const TArray<FGASMusicTrackItem>* UGASMusicDirectorSubsystem::ResolveTrackPool(
	const UDA_MusicTheme* Theme,
	const EGASMusicMood Mood,
	EGASMusicMood& OutEffectivePoolMood) const
{
	OutEffectivePoolMood = Mood;
	if (!Theme)
	{
		return nullptr;
	}

	switch (Mood)
	{
	case EGASMusicMood::Explore:
		return &Theme->ExploreTracks;
	case EGASMusicMood::Combat:
		return &Theme->CombatTracks;
	case EGASMusicMood::Climax:
		if (Theme->ClimaxTracks.Num() > 0)
		{
			return &Theme->ClimaxTracks;
		}
		OutEffectivePoolMood = EGASMusicMood::Combat;
		return &Theme->CombatTracks;
	default:
		return nullptr;
	}
}

int32 UGASMusicDirectorSubsystem::PickNextTrackIndex(const UDA_MusicTheme* Theme, const EGASMusicMood PoolMood, const int32 TrackCount)
{
	if (TrackCount <= 1)
	{
		return (TrackCount == 1) ? 0 : INDEX_NONE;
	}

	const uint32 Key = HashCombine(GetTypeHash(Theme), static_cast<uint32>(PoolMood));
	FShuffleDeckState& Shuffle = TrackShuffleMap.FindOrAdd(Key);

	// 曲库被外部修改时丢弃越界索引
	Shuffle.RemainingIndices.RemoveAll([TrackCount](int32 Idx) { return Idx < 0 || Idx >= TrackCount; });

	if (Shuffle.RemainingIndices.IsEmpty())
	{
		Shuffle.RemainingIndices.Reserve(TrackCount);
		for (int32 i = 0; i < TrackCount; ++i)
		{
			Shuffle.RemainingIndices.Add(i);
		}
		for (int32 i = Shuffle.RemainingIndices.Num() - 1; i > 0; --i)
		{
			const int32 SwapIdx = FMath::RandRange(0, i);
			Shuffle.RemainingIndices.Swap(i, SwapIdx);
		}
		// 避免新一轮洗牌首曲与上一轮末曲连续重复
		if (Shuffle.RemainingIndices.Num() >= 2 && Shuffle.RemainingIndices.Last() == Shuffle.LastPlayedIndex)
		{
			Shuffle.RemainingIndices.Swap(0, Shuffle.RemainingIndices.Num() - 1);
		}
	}

	const int32 Chosen = Shuffle.RemainingIndices.Pop(EAllowShrinking::No);
	Shuffle.LastPlayedIndex = Chosen;
	return Chosen;
}

float UGASMusicDirectorSubsystem::ComputeEntryOffsetSec(
	const FGASMusicTrackItem& Item,
	const float RawDurationSec,
	const float CrossfadeSec,
	const bool bAllowStartOffset) const
{
	if (!bAllowStartOffset)
	{
		return 0.0f;
	}

	const float EffectiveDuration = FMath::Max(0.0f, RawDurationSec - FMath::Max(0.0f, Item.TrimEndSec));
	const float MaxSafeOffset = (EffectiveDuration > 0.5f)
		? FMath::Max(0.0f, EffectiveDuration - FMath::Min(CrossfadeSec + 1.0f, EffectiveDuration * 0.4f))
		: 0.0f;

	if (Item.EntryOffsetsSec.Num() > 0)
	{
		const float ChosenOffset = FMath::Max(0.0f, Item.EntryOffsetsSec[FMath::RandRange(0, Item.EntryOffsetsSec.Num() - 1)]);
		return (MaxSafeOffset > 0.0f) ? FMath::Min(ChosenOffset, MaxSafeOffset) : ChosenOffset;
	}

	if (Item.bRandomizeStartIfNoOffsets && EffectiveDuration > 5.0f)
	{
		const float MaxRand = FMath::Min(EffectiveDuration * MusicRandomEntryMaxRatio, MaxSafeOffset > 0.0f ? MaxSafeOffset : EffectiveDuration * MusicRandomEntryMaxRatio);
		return FMath::FRandRange(0.0f, FMath::Max(0.0f, MaxRand));
	}

	return 0.0f;
}

void UGASMusicDirectorSubsystem::AdvanceOrSwitchTrack(const bool bAllowStartOffset, const bool bPlayCombatStinger)
{
	if (!ActiveTheme || CurrentMood == EGASMusicMood::Stopped || CurrentMood == EGASMusicMood::PostCombatQuiet)
	{
		FadeOutAllDecks(GetCurrentCrossfadeSec());
		return;
	}

	EGASMusicMood EffectivePoolMood = CurrentMood;
	const TArray<FGASMusicTrackItem>* Pool = ResolveTrackPool(ActiveTheme, CurrentMood, EffectivePoolMood);
	if (!Pool || Pool->IsEmpty())
	{
		FadeOutAllDecks(GetCurrentCrossfadeSec());
		return;
	}

	const int32 PoolIndex = PickNextTrackIndex(ActiveTheme, EffectivePoolMood, Pool->Num());
	if (!Pool->IsValidIndex(PoolIndex))
	{
		return;
	}

	const FGASMusicTrackItem& ChosenItem = (*Pool)[PoolIndex];
	if (ChosenItem.Sound.IsNull())
	{
		FadeOutAllDecks(GetCurrentCrossfadeSec());
		return;
	}

	USoundBase* LoadedSound = ChosenItem.Sound.Get();
	if (!LoadedSound)
	{
		// 尚未完成异步预加载时不阻塞游戏线程，标记待异步回调到位后立即起播
		bPendingStartAfterPreload = true;
		bPendingStingerAfterPreload = bPendingStingerAfterPreload || bPlayCombatStinger;
		RequestAsyncPreloadForTheme(ActiveTheme);
		return;
	}

	const float CrossfadeSec = GetCurrentCrossfadeSec();
	const float RawDuration = ResolveRawTrackDurationSec(LoadedSound);
	const float StartOffsetSec = ComputeEntryOffsetSec(ChosenItem, RawDuration, CrossfadeSec, bAllowStartOffset);

	const int32 NextDeckIdx = 1 - ActiveDeckIndex;
	FGASMusicDeckState& OldDeck = Decks[ActiveDeckIndex];
	if (OldDeck.bIsPlayingTrack)
	{
		OldDeck.bIsFadingOut = true;
		OldDeck.FadeSpeed = (CrossfadeSec > KINDA_SMALL_NUMBER) ? (-1.0f / CrossfadeSec) : -1000.0f;
	}

	StartTrackOnDeck(NextDeckIdx, ActiveTheme, EffectivePoolMood, PoolIndex, ChosenItem, LoadedSound, CrossfadeSec, StartOffsetSec);
	ActiveDeckIndex = NextDeckIdx;

	if (bPlayCombatStinger)
	{
		PlayCombatEnterStinger(ActiveTheme);
	}
}

void UGASMusicDirectorSubsystem::StartTrackOnDeck(
	const int32 DeckIdx,
	UDA_MusicTheme* Theme,
	const EGASMusicMood PoolMood,
	const int32 PoolIndex,
	const FGASMusicTrackItem& Item,
	USoundBase* LoadedSound,
	const float CrossfadeSec,
	const float StartOffsetSec)
{
	UWorld* World = GetWorld();
	if (!World || !LoadedSound || DeckIdx < 0 || DeckIdx > 1)
	{
		return;
	}

	FGASMusicDeckState& Deck = Decks[DeckIdx];
	if (!IsValid(Deck.AudioComp))
	{
		Deck.AudioComp = UGameplayStatics::CreateSound2D(
			World,
			LoadedSound,
			1.0f,
			1.0f,
			0.0f,
			nullptr,
			false,
			false
		);
		if (!IsValid(Deck.AudioComp))
		{
			return;
		}
		Deck.AudioComp->bAutoDestroy = false;
	}
	else
	{
		Deck.AudioComp->Stop();
		Deck.AudioComp->SetSound(LoadedSound);
	}

	// 显式开启 UI 音并禁空间化，确保 0.15x 慢动作或暂停期间背景配乐恒定原速原调
	Deck.AudioComp->bIsUISound = true;
	Deck.AudioComp->SetUISound(true);
	Deck.AudioComp->bAllowSpatialization = false;
	Deck.AudioComp->SetPitchMultiplier(1.0f);

	Deck.CurrentSound = LoadedSound;
	Deck.SourceTheme = Theme;
	Deck.SourcePoolMood = PoolMood;
	Deck.TrackPoolIndex = PoolIndex;
	Deck.TrackVolumeMultiplier = FMath::Max(0.0f, Item.VolumeMultiplier);
	Deck.RawDurationSec = ResolveRawTrackDurationSec(LoadedSound);
	Deck.TrimEndSec = FMath::Max(0.0f, Item.TrimEndSec);
	Deck.PlaybackPosSec = StartOffsetSec;
	Deck.bIsFadingOut = false;
	Deck.bIsPlayingTrack = true;

	if (CrossfadeSec > KINDA_SMALL_NUMBER)
	{
		Deck.FadeAlpha = 0.0f;
		Deck.FadeSpeed = 1.0f / CrossfadeSec;
		Deck.AudioComp->SetVolumeMultiplier(MinMusicDeckActiveVolume);
	}
	else
	{
		Deck.FadeAlpha = 1.0f;
		Deck.FadeSpeed = 0.0f;
		const float ThemeVol = Theme ? FMath::Max(0.0f, Theme->ThemeVolumeMultiplier) : 1.0f;
		const float InitVol = Deck.TrackVolumeMultiplier * ThemeVol * CurrentMoodVolumeBoost * CurrentDuckMultiplier;
		Deck.AudioComp->SetVolumeMultiplier(FMath::Max(MinMusicDeckActiveVolume, InitVol));
	}

	ApplyLowPassToDeck(Deck);
	Deck.AudioComp->Play(StartOffsetSec);
}

void UGASMusicDirectorSubsystem::FadeOutAllDecks(const float FadeSec)
{
	const float Speed = (FadeSec > KINDA_SMALL_NUMBER) ? (-1.0f / FadeSec) : -1000.0f;
	for (int32 i = 0; i < 2; ++i)
	{
		if (Decks[i].bIsPlayingTrack)
		{
			Decks[i].bIsFadingOut = true;
			Decks[i].FadeSpeed = Speed;
		}
	}
}

void UGASMusicDirectorSubsystem::PlayCombatEnterStinger(const UDA_MusicTheme* Theme)
{
	UWorld* World = GetWorld();
	if (!World || !Theme || Theme->CombatEnterStingers.IsEmpty())
	{
		return;
	}

	TArray<USoundBase*> LoadedStingers;
	LoadedStingers.Reserve(Theme->CombatEnterStingers.Num());
	for (const TSoftObjectPtr<USoundBase>& StingerPtr : Theme->CombatEnterStingers)
	{
		if (USoundBase* Snd = StingerPtr.Get())
		{
			LoadedStingers.Add(Snd);
		}
	}
	if (LoadedStingers.IsEmpty())
	{
		return;
	}

	USoundBase* Chosen = LoadedStingers[FMath::RandRange(0, LoadedStingers.Num() - 1)];
	const float StingerVol = FMath::Max(MinMusicDeckActiveVolume, Theme->ThemeVolumeMultiplier * CurrentDuckMultiplier);
	if (UAudioComponent* Comp = UGameplayStatics::SpawnSound2D(World, Chosen, StingerVol, 1.0f, 0.0f, nullptr, false, true))
	{
		Comp->bIsUISound = true;
		Comp->SetUISound(true);
		Comp->bAllowSpatialization = false;
		ActiveStingerComps.RemoveAll([](const TWeakObjectPtr<UAudioComponent>& W) { return !W.IsValid(); });
		ActiveStingerComps.Add(Comp);
	}
}

void UGASMusicDirectorSubsystem::TickAudioDecks(const float RealDeltaTime)
{
	// 1. 低通压闷在对数频率空间平滑扫频，抵达目标频率后停止更新滤波参数
	if (!bMuffleSettled)
	{
		const float TargetHz = ActiveMuffleReasons.Num() > 0 ? MusicMuffleTargetHz : MusicUnmuffledTargetHz;
		const float CurLog = FMath::Log2(FMath::Max(100.0f, CurrentMuffleCutoffHz));
		const float DstLog = FMath::Log2(TargetHz);
		const float LogSpan = FMath::Abs(FMath::Log2(MusicUnmuffledTargetHz) - FMath::Log2(MusicMuffleTargetHz));
		const float StepRate = LogSpan / FMath::Max(0.02f, MusicMuffleTransitionSec);
		const float NextLog = FMath::FInterpConstantTo(CurLog, DstLog, RealDeltaTime, StepRate);
		CurrentMuffleCutoffHz = FMath::Pow(2.0f, NextLog);

		if (FMath::IsNearlyEqual(CurrentMuffleCutoffHz, TargetHz, 1.5f))
		{
			CurrentMuffleCutoffHz = TargetHz;
			bMuffleSettled = true;
		}

		for (int32 i = 0; i < 2; ++i)
		{
			if (Decks[i].bIsPlayingTrack)
			{
				ApplyLowPassToDeck(Decks[i]);
			}
		}
	}

	// 2. 闪避包络：快压(0.05s) + 保持 + 慢抬(0.6s)
	if (DuckHoldRemainingSec > 0.0f)
	{
		DuckHoldRemainingSec = FMath::Max(0.0f, DuckHoldRemainingSec - RealDeltaTime);
		CurrentDuckMultiplier = FMath::FInterpConstantTo(
			CurrentDuckMultiplier,
			DuckTargetMultiplier,
			RealDeltaTime,
			1.0f / MusicDuckAttackSec
		);
		if (DuckHoldRemainingSec <= 0.0f)
		{
			DuckTargetMultiplier = 1.0f;
		}
	}
	else if (!FMath::IsNearlyEqual(CurrentDuckMultiplier, 1.0f, 0.001f))
	{
		CurrentDuckMultiplier = FMath::FInterpConstantTo(
			CurrentDuckMultiplier,
			1.0f,
			RealDeltaTime,
			1.0f / MusicDuckReleaseSec
		);
		if (FMath::IsNearlyEqual(CurrentDuckMultiplier, 1.0f, 0.001f))
		{
			CurrentDuckMultiplier = 1.0f;
		}
	}

	// 3. 高潮回退复用战斗曲时的平滑音量推升
	const float TargetBoost = GetTargetMoodVolumeBoost();
	if (!FMath::IsNearlyEqual(CurrentMoodVolumeBoost, TargetBoost, 0.001f))
	{
		CurrentMoodVolumeBoost = FMath::FInterpConstantTo(CurrentMoodVolumeBoost, TargetBoost, RealDeltaTime, MusicMoodBoostInterpSpeed);
	}

	// 4. 推进 A/B 双碟播放进度、等功率交叉淡变增益与曲尾接力检测
	bool bNeedRelaySwitch = false;
	bool bRelayIsSingleTrackLoop = false;

	for (int32 i = 0; i < 2; ++i)
	{
		FGASMusicDeckState& Deck = Decks[i];
		if (!Deck.bIsPlayingTrack)
		{
			continue;
		}

		if (!IsValid(Deck.AudioComp))
		{
			Deck.bIsPlayingTrack = false;
			continue;
		}

		Deck.PlaybackPosSec += RealDeltaTime;

		if (!FMath::IsNearlyZero(Deck.FadeSpeed))
		{
			Deck.FadeAlpha = FMath::Clamp(Deck.FadeAlpha + Deck.FadeSpeed * RealDeltaTime, 0.0f, 1.0f);
			if (!Deck.bIsFadingOut && Deck.FadeAlpha >= 1.0f)
			{
				Deck.FadeAlpha = 1.0f;
				Deck.FadeSpeed = 0.0f;
			}
			else if (Deck.bIsFadingOut && Deck.FadeAlpha <= 0.0f)
			{
				Deck.FadeAlpha = 0.0f;
				Deck.FadeSpeed = 0.0f;
				Deck.bIsFadingOut = false;
				Deck.bIsPlayingTrack = false;
				Deck.AudioComp->Stop();
				continue;
			}
		}

		const float EqualPowerGain = FMath::Sin(Deck.FadeAlpha * HALF_PI);
		const float ThemeVol = Deck.SourceTheme.IsValid() ? FMath::Max(0.0f, Deck.SourceTheme->ThemeVolumeMultiplier) : 1.0f;
		const float MoodBoost = (i == ActiveDeckIndex && !Deck.bIsFadingOut) ? CurrentMoodVolumeBoost : 1.0f;
		const float FinalVol = EqualPowerGain * Deck.TrackVolumeMultiplier * ThemeVol * MoodBoost * CurrentDuckMultiplier;
		Deck.AudioComp->SetVolumeMultiplier(FMath::Max(MinMusicDeckActiveVolume, FinalVol));

		// 仅由当前活跃碟触发曲尾接力，避免淡出碟重复触发切歌
		if (i == ActiveDeckIndex && !Deck.bIsFadingOut && ActiveTheme)
		{
			EGASMusicMood EffectivePoolMood = CurrentMood;
			const TArray<FGASMusicTrackItem>* Pool = ResolveTrackPool(ActiveTheme, CurrentMood, EffectivePoolMood);
			const int32 PoolCount = Pool ? Pool->Num() : 0;
			const float EffectiveEndSec = FMath::Max(0.0f, Deck.RawDurationSec - Deck.TrimEndSec);

			if (PoolCount >= 2)
			{
				const float CrossfadeSec = GetCurrentCrossfadeSec();
				const float RelayTriggerSec = (EffectiveEndSec > 0.5f)
					? FMath::Max(0.25f, EffectiveEndSec - FMath::Min(CrossfadeSec, EffectiveEndSec * 0.45f))
					: 0.0f;
				if ((RelayTriggerSec > 0.0f && Deck.PlaybackPosSec >= RelayTriggerSec) || !Deck.AudioComp->IsPlaying())
				{
					bNeedRelaySwitch = true;
				}
			}
			else if (PoolCount == 1)
			{
				const bool bNativeSeamlessLoop = Deck.CurrentSound && Deck.CurrentSound->IsLooping() && Deck.TrimEndSec <= 0.01f;
				if (bNativeSeamlessLoop && Deck.AudioComp->IsPlaying())
				{
					if (Deck.RawDurationSec > 0.1f && Deck.PlaybackPosSec >= Deck.RawDurationSec)
					{
						Deck.PlaybackPosSec = FMath::Fmod(Deck.PlaybackPosSec, Deck.RawDurationSec);
					}
				}
				else
				{
					const float CrossfadeSec = GetCurrentCrossfadeSec();
					const float RelayTriggerSec = (EffectiveEndSec > 0.5f)
						? FMath::Max(0.25f, EffectiveEndSec - FMath::Min(CrossfadeSec, EffectiveEndSec * 0.25f))
						: 0.0f;
					if ((RelayTriggerSec > 0.0f && Deck.PlaybackPosSec >= RelayTriggerSec) || !Deck.AudioComp->IsPlaying())
					{
						bNeedRelaySwitch = true;
						bRelayIsSingleTrackLoop = true;
					}
				}
			}
		}
	}

	if (bNeedRelaySwitch)
	{
		AdvanceOrSwitchTrack(!bRelayIsSingleTrackLoop, false);
	}
}

void UGASMusicDirectorSubsystem::TickAmbienceDecks(const float RealDeltaTime)
{
	// 1. 仅随战况（Combat/Climax）温和压低环境音，脱战与战后留白平滑回升，不吃 Muffle/Duck
	const float TargetCombatScale = GetTargetAmbienceCombatScale();
	if (!FMath::IsNearlyEqual(CurrentAmbienceCombatScale, TargetCombatScale, 0.001f))
	{
		const float InterpRate = (TargetCombatScale < CurrentAmbienceCombatScale)
			? (1.0f / AmbienceCombatFadeDownSec)
			: (1.0f / AmbienceCombatFadeUpSec);
		CurrentAmbienceCombatScale = FMath::FInterpConstantTo(CurrentAmbienceCombatScale, TargetCombatScale, RealDeltaTime, InterpRate);
		if (FMath::IsNearlyEqual(CurrentAmbienceCombatScale, TargetCombatScale, 0.001f))
		{
			CurrentAmbienceCombatScale = TargetCombatScale;
		}
	}

	// 2. 正向调试倍率平滑插值（静音 0 时由 FadeAlpha 承担完整 1.0s 淡出，不提前压零截断淡出曲线）
	if (AmbienceDebugVolumeScale > 0.0f && !FMath::IsNearlyEqual(CurrentAmbienceDebugScale, AmbienceDebugVolumeScale, 0.001f))
	{
		CurrentAmbienceDebugScale = FMath::FInterpConstantTo(
			CurrentAmbienceDebugScale,
			AmbienceDebugVolumeScale,
			RealDeltaTime,
			AmbienceDebugScaleInterpSpeed
		);
		if (FMath::IsNearlyEqual(CurrentAmbienceDebugScale, AmbienceDebugVolumeScale, 0.001f))
		{
			CurrentAmbienceDebugScale = AmbienceDebugVolumeScale;
		}
	}

	// 3. 推进环境音 A/B 双碟等功率淡变、同资产音量过渡与非循环素材曲尾接力
	bool bNeedNonLoopRelay = false;

	for (int32 i = 0; i < 2; ++i)
	{
		FGASAmbienceDeckState& Deck = AmbienceDecks[i];
		if (!Deck.bIsPlaying)
		{
			continue;
		}

		if (!IsValid(Deck.AudioComp))
		{
			Deck.bIsPlaying = false;
			continue;
		}

		Deck.PlaybackPosSec += RealDeltaTime;

		if (!FMath::IsNearlyEqual(Deck.CurrentBaseVolume, Deck.TargetBaseVolume, 0.001f))
		{
			Deck.CurrentBaseVolume = FMath::FInterpConstantTo(
				Deck.CurrentBaseVolume,
				Deck.TargetBaseVolume,
				RealDeltaTime,
				Deck.BaseVolumeInterpSpeed
			);
			if (FMath::IsNearlyEqual(Deck.CurrentBaseVolume, Deck.TargetBaseVolume, 0.001f))
			{
				Deck.CurrentBaseVolume = Deck.TargetBaseVolume;
			}
		}

		if (!FMath::IsNearlyZero(Deck.FadeSpeed))
		{
			Deck.FadeAlpha = FMath::Clamp(Deck.FadeAlpha + Deck.FadeSpeed * RealDeltaTime, 0.0f, 1.0f);
			if (!Deck.bIsFadingOut && Deck.FadeAlpha >= 1.0f)
			{
				Deck.FadeAlpha = 1.0f;
				Deck.FadeSpeed = 0.0f;
			}
			else if (Deck.bIsFadingOut && Deck.FadeAlpha <= 0.0f)
			{
				Deck.FadeAlpha = 0.0f;
				Deck.FadeSpeed = 0.0f;
				Deck.bIsFadingOut = false;
				Deck.bIsPlaying = false;
				Deck.AudioComp->Stop();
				continue;
			}
		}

		const float EqualPowerGain = FMath::Sin(Deck.FadeAlpha * HALF_PI);
		const float FinalVol = EqualPowerGain * Deck.CurrentBaseVolume * CurrentAmbienceCombatScale * CurrentAmbienceDebugScale;
		// 保持 >= 0.001f 活跃下限防 UE 音频虚拟化提前杀声，直到 FadeAlpha 归零才显式 Stop
		Deck.AudioComp->SetVolumeMultiplier(FMath::Max(MinMusicDeckActiveVolume, FinalVol));

		if (i == ActiveAmbienceDeckIndex && !Deck.bIsFadingOut && Deck.CurrentSound)
		{
			if (Deck.CurrentSound->IsLooping())
			{
				if (Deck.RawDurationSec > 0.1f && Deck.PlaybackPosSec >= Deck.RawDurationSec)
				{
					Deck.PlaybackPosSec = FMath::Fmod(Deck.PlaybackPosSec, Deck.RawDurationSec);
				}
				if (!Deck.AudioComp->IsPlaying())
				{
					Deck.PlaybackPosSec = 0.0f;
					Deck.AudioComp->Play(0.0f);
				}
			}
			else
			{
				const float CrossfadeSec = GetCurrentAmbienceCrossfadeSec();
				const float RelayTriggerSec = (Deck.RawDurationSec > 0.5f)
					? FMath::Max(0.25f, Deck.RawDurationSec - FMath::Min(CrossfadeSec, Deck.RawDurationSec * 0.25f))
					: 0.0f;
				if ((RelayTriggerSec > 0.0f && Deck.PlaybackPosSec >= RelayTriggerSec) || !Deck.AudioComp->IsPlaying())
				{
					bNeedNonLoopRelay = true;
				}
			}
		}
	}

	if (bNeedNonLoopRelay && ActiveTheme && AmbienceDebugVolumeScale > 0.0f)
	{
		FGASAmbienceDeckState& ActiveDeck = AmbienceDecks[ActiveAmbienceDeckIndex];
		if (USoundBase* SoundToRelay = ActiveDeck.CurrentSound.Get())
		{
			const float RelayFadeSec = GetCurrentAmbienceCrossfadeSec();
			const int32 NextDeckIdx = 1 - ActiveAmbienceDeckIndex;
			ActiveDeck.bIsFadingOut = true;
			ActiveDeck.FadeSpeed = (RelayFadeSec > KINDA_SMALL_NUMBER) ? (-1.0f / RelayFadeSec) : -1000.0f;
			StartAmbienceOnDeck(NextDeckIdx, ActiveTheme, SoundToRelay, RelayFadeSec);
			ActiveAmbienceDeckIndex = NextDeckIdx;
		}
	}
}

void UGASMusicDirectorSubsystem::SetMusicMuffledInternal(FName Reason, const bool bEnable)
{
	if (Reason.IsNone())
	{
		Reason = FName(TEXT("Default"));
	}

	const bool bWasMuffled = ActiveMuffleReasons.Num() > 0;
	if (bEnable)
	{
		ActiveMuffleReasons.Add(Reason);
	}
	else
	{
		ActiveMuffleReasons.Remove(Reason);
	}

	const bool bIsMuffledNow = ActiveMuffleReasons.Num() > 0;
	if (bWasMuffled != bIsMuffledNow)
	{
		bMuffleSettled = false;
	}
}

void UGASMusicDirectorSubsystem::RequestMusicDuckInternal(const float HoldSeconds, const float DuckMultiplier)
{
	const float ClampedMult = FMath::Clamp(DuckMultiplier, 0.1f, 1.0f);
	const float ClampedHold = FMath::Clamp(HoldSeconds, 0.02f, 30.0f);

	if (DuckHoldRemainingSec > 0.0f)
	{
		DuckTargetMultiplier = FMath::Min(DuckTargetMultiplier, ClampedMult);
		DuckHoldRemainingSec = FMath::Max(DuckHoldRemainingSec, ClampedHold);
	}
	else
	{
		DuckTargetMultiplier = ClampedMult;
		DuckHoldRemainingSec = ClampedHold;
	}
}

void UGASMusicDirectorSubsystem::ClearAllMusicSuppressions()
{
	ActiveMuffleReasons.Empty();
	CurrentMuffleCutoffHz = MusicUnmuffledTargetHz;
	bMuffleSettled = true;

	DuckTargetMultiplier = 1.0f;
	DuckHoldRemainingSec = 0.0f;
	CurrentDuckMultiplier = 1.0f;

	for (int32 i = 0; i < 2; ++i)
	{
		if (Decks[i].bIsPlayingTrack)
		{
			ApplyLowPassToDeck(Decks[i]);
		}
	}
}

void UGASMusicDirectorSubsystem::ApplyLowPassToDeck(FGASMusicDeckState& Deck) const
{
	if (!IsValid(Deck.AudioComp))
	{
		return;
	}

	const bool bEnableLPF = (CurrentMuffleCutoffHz < MusicMuffleDisableThresholdHz);
	Deck.AudioComp->SetLowPassFilterEnabled(bEnableLPF);
	if (bEnableLPF)
	{
		Deck.AudioComp->SetLowPassFilterFrequency(CurrentMuffleCutoffHz);
	}
}

void UGASMusicDirectorSubsystem::DestroyDeckImmediate(FGASMusicDeckState& Deck)
{
	if (IsValid(Deck.AudioComp))
	{
		Deck.AudioComp->Stop();
		Deck.AudioComp->DestroyComponent();
	}
	Deck = FGASMusicDeckState();
}

void UGASMusicDirectorSubsystem::DestroyAmbienceDeckImmediate(FGASAmbienceDeckState& Deck)
{
	if (IsValid(Deck.AudioComp))
	{
		Deck.AudioComp->Stop();
		Deck.AudioComp->DestroyComponent();
	}
	Deck = FGASAmbienceDeckState();
}

float UGASMusicDirectorSubsystem::GetCurrentCrossfadeSec() const
{
	return ActiveTheme ? FMath::Max(0.0f, ActiveTheme->CrossfadeSec) : DefaultMusicCrossfadeSec;
}

float UGASMusicDirectorSubsystem::GetCurrentAmbienceCrossfadeSec(const UDA_MusicTheme* FallbackTheme) const
{
	if (ActiveTheme)
	{
		return FMath::Max(0.0f, ActiveTheme->AmbienceCrossfadeSec);
	}
	if (FallbackTheme)
	{
		return FMath::Max(0.0f, FallbackTheme->AmbienceCrossfadeSec);
	}
	if (const UDA_MusicTheme* DeckTheme = AmbienceDecks[ActiveAmbienceDeckIndex].SourceTheme.Get())
	{
		return FMath::Max(0.0f, DeckTheme->AmbienceCrossfadeSec);
	}
	return DefaultAmbienceCrossfadeSec;
}

float UGASMusicDirectorSubsystem::GetTargetAmbienceCombatScale() const
{
	if (CurrentMood == EGASMusicMood::Combat || CurrentMood == EGASMusicMood::Climax)
	{
		return ActiveTheme
			? FMath::Clamp(ActiveTheme->AmbienceCombatVolumeScale, 0.0f, 1.0f)
			: DefaultAmbienceCombatVolumeScale;
	}
	return 1.0f;
}

float UGASMusicDirectorSubsystem::GetTargetMoodVolumeBoost() const
{
	if (CurrentMood == EGASMusicMood::Climax && ActiveTheme && ActiveTheme->ClimaxTracks.IsEmpty())
	{
		return MusicClimaxFallbackBoost;
	}
	return 1.0f;
}

FString UGASMusicDirectorSubsystem::GetMusicDebugSummary() const
{
	TArray<FGASMusicStackEntry> SortedEntries;
	for (const FGASMusicStackEntry& Entry : ThemeStack)
	{
		if (Entry.Source.IsValid() && IsValid(Entry.Theme))
		{
			SortedEntries.Add(Entry);
		}
	}
	SortedEntries.Sort([](const FGASMusicStackEntry& A, const FGASMusicStackEntry& B)
	{
		if (A.Priority != B.Priority)
		{
			return A.Priority > B.Priority;
		}
		return A.PushOrder > B.PushOrder;
	});

	TArray<FString> StackParts;
	for (const FGASMusicStackEntry& Entry : SortedEntries)
	{
		StackParts.Add(FString::Printf(TEXT("%s(%d)"), *Entry.Theme->GetName(), Entry.Priority));
	}
	const FString StackStr = StackParts.Num() > 0 ? FString::Join(StackParts, TEXT(">")) : TEXT("Empty");

	auto FormatDeck = [this](const int32 Idx, const TCHAR* Label) -> FString
	{
		const FGASMusicDeckState& D = Decks[Idx];
		if (!D.bIsPlayingTrack || !D.CurrentSound)
		{
			return FString::Printf(TEXT("%s=Idle"), Label);
		}
		const TCHAR* Tag = (Idx == ActiveDeckIndex && !D.bIsFadingOut) ? TEXT("ACT") : TEXT("FADE");
		return FString::Printf(TEXT("%s=%s(%.1f/%.1fs,a=%.2f,%s)"),
			Label, *D.CurrentSound->GetName(), D.PlaybackPosSec, D.RawDurationSec, D.FadeAlpha, Tag);
	};

	TArray<FString> MuffleList;
	for (const FName& Reason : ActiveMuffleReasons)
	{
		MuffleList.Add(Reason.ToString());
	}
	const FString MuffleStr = MuffleList.Num() > 0 ? FString::Join(MuffleList, TEXT("+")) : TEXT("Off");

	FString AmbStr;
	const FGASAmbienceDeckState& ActAmb = AmbienceDecks[ActiveAmbienceDeckIndex];
	const FGASAmbienceDeckState& OthAmb = AmbienceDecks[1 - ActiveAmbienceDeckIndex];
	if (ActAmb.bIsPlaying && ActAmb.CurrentSound && !ActAmb.bIsFadingOut)
	{
		const FString DbgPart = !FMath::IsNearlyEqual(AmbienceDebugVolumeScale, 1.0f, 0.01f)
			? FString::Printf(TEXT(",dbg=%.2f"), CurrentAmbienceDebugScale)
			: FString();
		AmbStr = FString::Printf(TEXT("%s(a=%.2f,v=%.2f,cmb=%.2f%s)"),
			*ActAmb.CurrentSound->GetName(),
			ActAmb.FadeAlpha,
			ActAmb.CurrentBaseVolume,
			CurrentAmbienceCombatScale,
			*DbgPart);
		if (OthAmb.bIsPlaying && OthAmb.CurrentSound)
		{
			AmbStr += FString::Printf(TEXT("<-%s(a=%.2f)"), *OthAmb.CurrentSound->GetName(), OthAmb.FadeAlpha);
		}
	}
	else if (ActAmb.bIsPlaying && ActAmb.CurrentSound)
	{
		AmbStr = FString::Printf(TEXT("FadeOut(%s,a=%.2f)"), *ActAmb.CurrentSound->GetName(), ActAmb.FadeAlpha);
	}
	else if (OthAmb.bIsPlaying && OthAmb.CurrentSound)
	{
		AmbStr = FString::Printf(TEXT("FadeOut(%s,a=%.2f)"), *OthAmb.CurrentSound->GetName(), OthAmb.FadeAlpha);
	}
	else if (bPendingAmbienceAfterPreload)
	{
		AmbStr = TEXT("Loading");
	}
	else if (AmbienceDebugVolumeScale <= 0.0f)
	{
		AmbStr = TEXT("Muted(dbg=0)");
	}
	else
	{
		AmbStr = TEXT("Muted");
	}

	return FString::Printf(
		TEXT("[GASMusic] Stack=[%s] | Mood=%s(EncLock=%d,Decay=%.1fs,Quiet=%.1fs) | %s %s | Muffle=%s(%.0fHz) | Duck=%.2f(Hold=%.2fs) | Amb=%s"),
		*StackStr,
		MoodToString(CurrentMood),
		bEncounterLocked ? 1 : 0,
		CombatDecayRemainingSec,
		PostCombatQuietRemainingSec,
		*FormatDeck(0, TEXT("A")),
		*FormatDeck(1, TEXT("B")),
		*MuffleStr,
		CurrentMuffleCutoffHz,
		CurrentDuckMultiplier,
		DuckHoldRemainingSec,
		*AmbStr
	);
}

void UGASMusicDirectorSubsystem::DebugSetMusicMood(const EGASMusicMood NewMood)
{
	if (NewMood == EGASMusicMood::Stopped)
	{
		bEncounterLocked = false;
		bEncounterIsClimax = false;
		CombatDecayRemainingSec = 0.0f;
		PostCombatQuietRemainingSec = 0.0f;
		TransitionToMood(EGASMusicMood::Stopped, false);
		return;
	}

	if (NewMood == EGASMusicMood::Explore)
	{
		bEncounterLocked = false;
		bEncounterIsClimax = false;
		CombatDecayRemainingSec = 0.0f;
		PostCombatQuietRemainingSec = 0.0f;
		TransitionToMood(EGASMusicMood::Explore, false);
		return;
	}

	const float DecaySec = ActiveTheme ? FMath::Max(1.0f, ActiveTheme->CombatDecaySec) : DefaultMusicCombatDecaySec;
	bEncounterLocked = false;
	bEncounterIsClimax = (NewMood == EGASMusicMood::Climax);
	CombatDecayRemainingSec = DecaySec;
	const bool bPlayStinger = (CurrentMood != EGASMusicMood::Combat && CurrentMood != EGASMusicMood::Climax);
	TransitionToMood(NewMood, bPlayStinger);
}

void UGASMusicDirectorSubsystem::DebugSkipToNextTrack()
{
	if (!ActiveTheme || CurrentMood == EGASMusicMood::Stopped || CurrentMood == EGASMusicMood::PostCombatQuiet)
	{
		return;
	}
	AdvanceOrSwitchTrack(true, false);
}

void UGASMusicDirectorSubsystem::DebugApplySuppressionTest(const FString& Mode)
{
	if (Mode.Equals(TEXT("muffle"), ESearchCase::IgnoreCase))
	{
		const bool bCurrentlyTestMuffled = ActiveMuffleReasons.Contains(MusicMuffleReasonDebugTest);
		SetMusicMuffledInternal(MusicMuffleReasonDebugTest, !bCurrentlyTestMuffled);
	}
	else if (Mode.Equals(TEXT("duck"), ESearchCase::IgnoreCase))
	{
		RequestMusicDuckInternal(1.5f, 0.30f);
	}
	else if (Mode.Equals(TEXT("clear"), ESearchCase::IgnoreCase))
	{
		ClearAllMusicSuppressions();
	}
}

void UGASMusicDirectorSubsystem::DebugSetAmbienceScale(const float VolumeScale)
{
	if (VolumeScale <= 0.0f)
	{
		AmbienceDebugVolumeScale = 0.0f;
		bPendingAmbienceAfterPreload = false;
		FadeOutAllAmbienceDecks(1.0f);
		return;
	}

	const bool bWasMuted = (AmbienceDebugVolumeScale <= 0.0f);
	AmbienceDebugVolumeScale = FMath::Clamp(VolumeScale, 0.0f, 4.0f);
	if (bWasMuted)
	{
		// 从静音恢复时直接对齐调试倍率，由双碟 FadeAlpha 承担 1.0s 平滑淡入
		CurrentAmbienceDebugScale = AmbienceDebugVolumeScale;
		RefreshAmbienceForActiveTheme(nullptr, 1.0f);
	}
}

namespace
{
	FAutoConsoleCommandWithWorldAndArgs CmdGASMusicStack(
		TEXT("gas.music.stack"),
		TEXT("Print one-line music director state: stack, mood/encounter lock, A/B decks, muffle, duck"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
		{
			if (UGASMusicDirectorSubsystem* Director = GetMusicDirectorForConsole(World))
			{
				PrintMusicConsole(Director->GetMusicDebugSummary(), FColor::Cyan);
			}
		})
	);

	FAutoConsoleCommandWithWorldAndArgs CmdGASMusicState(
		TEXT("gas.music.state"),
		TEXT("Force music mood in PIE: gas.music.state <explore|combat|climax|stop>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
		{
			UGASMusicDirectorSubsystem* Director = GetMusicDirectorForConsole(World);
			if (!Director)
			{
				return;
			}
			if (Args.Num() == 0)
			{
				PrintMusicConsole(TEXT("Usage: gas.music.state <explore|combat|climax|stop>"), FColor::Yellow);
				return;
			}

			EGASMusicMood Target = EGASMusicMood::Stopped;
			if (Args[0].Equals(TEXT("explore"), ESearchCase::IgnoreCase))
			{
				Target = EGASMusicMood::Explore;
			}
			else if (Args[0].Equals(TEXT("combat"), ESearchCase::IgnoreCase))
			{
				Target = EGASMusicMood::Combat;
			}
			else if (Args[0].Equals(TEXT("climax"), ESearchCase::IgnoreCase))
			{
				Target = EGASMusicMood::Climax;
			}
			else if (Args[0].Equals(TEXT("stop"), ESearchCase::IgnoreCase))
			{
				Target = EGASMusicMood::Stopped;
			}
			else
			{
				PrintMusicConsole(FString::Printf(TEXT("Unknown state '%s'. Use: explore | combat | climax | stop"), *Args[0]), FColor::Red);
				return;
			}

			Director->DebugSetMusicMood(Target);
			PrintMusicConsole(Director->GetMusicDebugSummary(), FColor::Green);
		})
	);

	FAutoConsoleCommandWithWorldAndArgs CmdGASMusicNext(
		TEXT("gas.music.next"),
		TEXT("Crossfade immediately to the next track in current mood pool"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
		{
			if (UGASMusicDirectorSubsystem* Director = GetMusicDirectorForConsole(World))
			{
				Director->DebugSkipToNextTrack();
				PrintMusicConsole(Director->GetMusicDebugSummary(), FColor::Green);
			}
		})
	);

	FAutoConsoleCommandWithWorldAndArgs CmdGASMusicTestPress(
		TEXT("gas.music.testpress"),
		TEXT("Test music muffle/duck suppression: gas.music.testpress <muffle|duck|clear>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
		{
			UGASMusicDirectorSubsystem* Director = GetMusicDirectorForConsole(World);
			if (!Director)
			{
				return;
			}
			if (Args.Num() == 0
				|| (!Args[0].Equals(TEXT("muffle"), ESearchCase::IgnoreCase)
					&& !Args[0].Equals(TEXT("duck"), ESearchCase::IgnoreCase)
					&& !Args[0].Equals(TEXT("clear"), ESearchCase::IgnoreCase)))
			{
				PrintMusicConsole(TEXT("Usage: gas.music.testpress <muffle|duck|clear>"), FColor::Yellow);
				return;
			}

			Director->DebugApplySuppressionTest(Args[0]);
			PrintMusicConsole(Director->GetMusicDebugSummary(), FColor::Green);
		})
	);

	FAutoConsoleCommandWithWorldAndArgs CmdGASAmbience(
		TEXT("gas.ambience"),
		TEXT("Control persistent 2D ambience layer scale in MusicDirector: gas.ambience <0|scale>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
		{
			UGASMusicDirectorSubsystem* Director = GetMusicDirectorForConsole(World);
			if (!Director)
			{
				return;
			}
			if (Args.Num() == 0)
			{
				PrintMusicConsole(
					FString::Printf(TEXT("Usage: gas.ambience <0|scale> (0=mute, 1.0=theme default; current=%.2f)"),
						Director->GetAmbienceDebugScale()),
					FColor::Yellow
				);
				PrintMusicConsole(Director->GetMusicDebugSummary(), FColor::Cyan);
				return;
			}

			const float Scale = FCString::Atof(*Args[0]);
			Director->DebugSetAmbienceScale(Scale);
			PrintMusicConsole(Director->GetMusicDebugSummary(), FColor::Green);
		})
	);
}
