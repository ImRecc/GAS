#include "PlaytestTelemetryRecorder.h"

#include "AIController.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "DoomAttributeSet.h"
#include "DoomBaseCharacter.h"
#include "DroneFlightComponent.h"
#include "EnemyCombatDirector.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameplayTagContainer.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Navigation/PathFollowingComponent.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "TimerManager.h"

namespace TelemetryInternal
{
	TSharedPtr<FJsonObject> MakeVectorJson(const FVector& Vec)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetNumberField(TEXT("x"), FMath::RoundToFloat(Vec.X * 100.0f) / 100.0f);
		Obj->SetNumberField(TEXT("y"), FMath::RoundToFloat(Vec.Y * 100.0f) / 100.0f);
		Obj->SetNumberField(TEXT("z"), FMath::RoundToFloat(Vec.Z * 100.0f) / 100.0f);
		return Obj;
	}

	bool IsAliveEnemyBot(APawn* Candidate, const FGameplayTag& EnemyTag, const FGameplayTag& DeadTag)
	{
		if (!Candidate || Candidate->IsPlayerControlled())
		{
			return false;
		}
		if (const ADoomBaseCharacter* BaseChar = Cast<ADoomBaseCharacter>(Candidate))
		{
			if (BaseChar->bIsDead)
			{
				return false;
			}
		}
		if (!Cast<AAIController>(Candidate->GetController()))
		{
			return false;
		}
		if (UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Candidate))
		{
			if (DeadTag.IsValid() && ASC->HasMatchingGameplayTag(DeadTag))
			{
				return false;
			}
			if (EnemyTag.IsValid() && !ASC->HasMatchingGameplayTag(EnemyTag))
			{
				return false;
			}
			if (const UDoomAttributeSet* AttrSet = ASC->GetSet<UDoomAttributeSet>())
			{
				if (AttrSet->GetHealth() <= 0.0f)
				{
					return false;
				}
			}
		}
		return true;
	}

	FString MoveStatusToStr(EPathFollowingStatus::Type Status)
	{
		switch (Status)
		{
		case EPathFollowingStatus::Idle:    return TEXT("Idle");
		case EPathFollowingStatus::Waiting: return TEXT("Waiting");
		case EPathFollowingStatus::Paused:  return TEXT("Paused");
		case EPathFollowingStatus::Moving:  return TEXT("Moving");
		default:                            return TEXT("Unknown");
		}
	}
}

bool UPlaytestTelemetrySubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (const UWorld* World = Cast<UWorld>(Outer))
	{
		return World->IsGameWorld();
	}
	return false;
}

void UPlaytestTelemetrySubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	PlayerPath.Empty();
	StallEvents.Empty();
	BotStuckEvents.Empty();
	ManualBookmarks.Empty();
	BotTrackStates.Empty();
	bHasPrevPlayerSample = false;
	LastStallRecordedRealTime = -100.0;

	SessionStartRealTimeSec = FPlatformTime::Seconds();
	LastSampleRealTimeSec = SessionStartRealTimeSec;
	RecordedMapName = UGameplayStatics::GetCurrentLevelName(&InWorld, true);
	RunTimestampSuffix = FDateTime::UtcNow().ToString(TEXT("%Y%m%d_%H%M%S"));

	const float SafeInterval = FMath::Max(0.05f, SampleIntervalSec);
	InWorld.GetTimerManager().SetTimer(
		SampleTimerHandle,
		this,
		&UPlaytestTelemetrySubsystem::SampleTelemetryTick,
		SafeInterval,
		true,
		SafeInterval
	);
}

void UPlaytestTelemetrySubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(SampleTimerHandle);
		if (World->IsGameWorld() && (PlayerPath.Num() > 0 || BotStuckEvents.Num() > 0 || ManualBookmarks.Num() > 0))
		{
			WriteTelemetryJson();
		}
	}
	Super::Deinitialize();
}

void UPlaytestTelemetrySubsystem::ApplyConfigOverride(float InSampleIntervalSec, float InBotStuckWindowSec, float InBotStuckBoxSpanCm, const FString& InOutputRelativePath)
{
	SampleIntervalSec = FMath::Max(0.05f, InSampleIntervalSec);
	BotStuckWindowSec = FMath::Max(0.5f, InBotStuckWindowSec);
	BotStuckBoxSpanCm = FMath::Max(10.0f, InBotStuckBoxSpanCm);
	if (!InOutputRelativePath.IsEmpty())
	{
		OutputRelativePath = InOutputRelativePath;
	}
}

void UPlaytestTelemetrySubsystem::RecordManualBookmark(const FString& Label)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const double ElapsedSec = FPlatformTime::Seconds() - SessionStartRealTimeSec;
	const FGameplayTag EnemyTag = FGameplayTag::RequestGameplayTag(FName("Team.Enemy"), false);
	const FGameplayTag DeadTag = FGameplayTag::RequestGameplayTag(FName("State.Dead"), false);

	APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0);
	const bool bHavePlayerLoc = (PlayerPawn != nullptr);
	const FVector PlayerLoc = bHavePlayerLoc ? PlayerPawn->GetActorLocation() : FVector::ZeroVector;

	for (TActorIterator<APawn> It(World); It; ++It)
	{
		APawn* Candidate = *It;
		if (!TelemetryInternal::IsAliveEnemyBot(Candidate, EnemyTag, DeadTag))
		{
			continue;
		}
		float StuckDur = 0.0f;
		if (const FBotTrackState* Track = BotTrackStates.Find(FObjectKey(Candidate)))
		{
			if (Track->StuckStartRealTime >= 0.0)
			{
				StuckDur = static_cast<float>(FPlatformTime::Seconds() - Track->StuckStartRealTime);
			}
		}
		ManualBookmarks.Add(CaptureBotSnapshot(World, Candidate, ElapsedSec, PlayerLoc, bHavePlayerLoc, Label, StuckDur));
	}

	WriteTelemetryJson();
}

UPlaytestTelemetrySubsystem::FBotBlackBoxSnapshot UPlaytestTelemetrySubsystem::CaptureBotSnapshot(
	UWorld* World,
	APawn* Bot,
	double ElapsedSec,
	const FVector& PlayerLoc,
	bool bHavePlayerLoc,
	const FString& Label,
	float StuckDurationSec) const
{
	FBotBlackBoxSnapshot Snap;
	Snap.TimeSec = ElapsedSec;
	Snap.Label = Label;
	Snap.BotName = Bot->GetActorNameOrLabel();
	Snap.BotClass = Bot->GetClass()->GetName();
	Snap.Location = Bot->GetActorLocation();
	Snap.Vel2D = Bot->GetVelocity().Size2D();
	Snap.DistToPlayerCm = bHavePlayerLoc ? FVector::Dist(Snap.Location, PlayerLoc) : -1.0f;
	Snap.StuckDurationSec = StuckDurationSec;

	if (const AAIController* AIC = Cast<AAIController>(Bot->GetController()))
	{
		Snap.MoveStatus = TelemetryInternal::MoveStatusToStr(AIC->GetMoveStatus());
	}
	else
	{
		Snap.MoveStatus = TEXT("NoAIController");
	}

	if (const ACharacter* Char = Cast<ACharacter>(Bot))
	{
		if (const UCharacterMovementComponent* CMC = Char->GetCharacterMovement())
		{
			Snap.MaxWalkSpeed = CMC->IsFlying() ? CMC->MaxFlySpeed : CMC->MaxWalkSpeed;
		}
		if (const USkeletalMeshComponent* Mesh = Char->GetMesh())
		{
			if (const UAnimInstance* AnimInst = Mesh->GetAnimInstance())
			{
				if (UAnimMontage* M = AnimInst->GetCurrentActiveMontage())
				{
					Snap.PlayingMontage = M->GetName();
					Snap.MontageSlot = M->SlotAnimTracks.Num() > 0 ? M->SlotAnimTracks[0].SlotName.ToString() : TEXT("None");
				}
			}
		}
	}

	if (UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Bot))
	{
		FGameplayTagContainer OwnedTags;
		ASC->GetOwnedGameplayTags(OwnedTags);
		Snap.ActiveTags = OwnedTags.ToStringSimple();

		TArray<FString> ActiveGAs;
		for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
		{
			if (Spec.IsActive() && Spec.Ability)
			{
				ActiveGAs.Add(Spec.Ability->GetClass()->GetName());
			}
		}
		Snap.ActiveGA = ActiveGAs.Num() > 0 ? FString::Join(ActiveGAs, TEXT(",")) : TEXT("None");
	}

	if (const UDroneFlightComponent* Flight = Bot->FindComponentByClass<UDroneFlightComponent>())
	{
		Snap.DroneMode = UEnum::GetValueAsString(Flight->GetCurrentFlightMode());
		Snap.bAeonixPending = Flight->IsAeonixPathPending();
	}

	if (const UEnemyCombatDirector* Director = World->GetSubsystem<UEnemyCombatDirector>())
	{
		Snap.NoLOSSec = Director->GetBotNoLOSDuration(Bot);
	}

	if (bHavePlayerLoc)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(TelemetryLOS), false, Bot);
		if (APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0))
		{
			Params.AddIgnoredActor(PlayerPawn);
		}
		Snap.bHasLOS = !World->LineTraceTestByChannel(Snap.Location + FVector(0, 0, 50.0f), PlayerLoc + FVector(0, 0, 50.0f), ECC_Visibility, Params);
	}

	return Snap;
}

void UPlaytestTelemetrySubsystem::SampleTelemetryTick()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const double NowReal = FPlatformTime::Seconds();
	const double ElapsedSec = NowReal - SessionStartRealTimeSec;
	LastSampleRealTimeSec = NowReal;

	static const FGameplayTag DashTag = FGameplayTag::RequestGameplayTag(FName("State.Dashing"), false);
	static const FGameplayTag OverdriveTag = FGameplayTag::RequestGameplayTag(FName("State.Weapon.OverdriveMode"), false);
	static const FGameplayTag EnemyTag = FGameplayTag::RequestGameplayTag(FName("Team.Enemy"), false);
	static const FGameplayTag DeadTag = FGameplayTag::RequestGameplayTag(FName("State.Dead"), false);
	static const FGameplayTag StaggerTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Staggered"), false);
	static const FGameplayTag DeployedTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Stance.Deployed"), false);
	static const FGameplayTag AttackingTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Attacking"), false);

	APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0);
	FVector CurrentPlayerLoc = FVector::ZeroVector;
	bool bHavePlayerLoc = false;

	if (PlayerPawn)
	{
		CurrentPlayerLoc = PlayerPawn->GetActorLocation();
		bHavePlayerLoc = true;

		const ADoomBaseCharacter* PlayerChar = Cast<ADoomBaseCharacter>(PlayerPawn);
		const bool bPlayerDead = PlayerChar ? PlayerChar->bIsDead : false;
		const float Speed2D = PlayerPawn->GetVelocity().Size2D();

		bool bIsDashing = false;
		bool bIsOverdrive = false;
		if (UAbilitySystemComponent* PlayerASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(PlayerPawn))
		{
			bIsDashing = DashTag.IsValid() && PlayerASC->HasMatchingGameplayTag(DashTag);
			bIsOverdrive = OverdriveTag.IsValid() && PlayerASC->HasMatchingGameplayTag(OverdriveTag);
		}

		FPathSample Sample;
		Sample.TimeSec = ElapsedSec;
		Sample.Location = CurrentPlayerLoc;
		Sample.Speed2D = Speed2D;
		Sample.bIsDashing = bIsDashing;
		Sample.bIsOverdrive = bIsOverdrive;
		PlayerPath.Add(Sample);

		if (bHasPrevPlayerSample && !bPlayerDead)
		{
			const bool bSuddenDrop = (PrevPlayerSpeed2D > StallPrevSpeedThreshold) && (Speed2D < StallDropSpeedThreshold);
			const bool bReasonableStep = FVector::Dist2D(CurrentPlayerLoc, PrevPlayerLoc) < 1500.0f;
			const bool bCooldownReady = (NowReal - LastStallRecordedRealTime) >= static_cast<double>(StallCooldownSec);

			if (bSuddenDrop && bReasonableStep && bCooldownReady)
			{
				FStallEvent Ev;
				Ev.TimeSec = ElapsedSec;
				Ev.Location = CurrentPlayerLoc;
				Ev.PrevSpeed2D = PrevPlayerSpeed2D;
				Ev.NewSpeed2D = Speed2D;
				Ev.bWasDashing = bPrevWasDashing;
				Ev.bWasOverdrive = bPrevWasOverdrive;
				StallEvents.Add(Ev);
				LastStallRecordedRealTime = NowReal;
			}
		}

		PrevPlayerLoc = CurrentPlayerLoc;
		PrevPlayerSpeed2D = Speed2D;
		bPrevWasDashing = bIsDashing;
		bPrevWasOverdrive = bIsOverdrive;
		bHasPrevPlayerSample = true;
	}

	// 2D 包围盒直径判据（免受 Z 轴弹跳 / 50cm 撞墙震荡 / 硬直刷新 / GRIM 类名豁免误导）
	TSet<FObjectKey> AliveBotKeys;
	for (TActorIterator<APawn> It(World); It; ++It)
	{
		APawn* Candidate = *It;
		if (!TelemetryInternal::IsAliveEnemyBot(Candidate, EnemyTag, DeadTag))
		{
			continue;
		}

		const FObjectKey BotKey(Candidate);
		AliveBotKeys.Add(BotKey);
		FBotTrackState& Track = BotTrackStates.FindOrAdd(BotKey);

		bool bIsDeployed = false;
		bool bIsStaggered = false;
		bool bIsAttacking = false;
		if (UAbilitySystemComponent* BotASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Candidate))
		{
			bIsDeployed = DeployedTag.IsValid() && BotASC->HasMatchingGameplayTag(DeployedTag);
			bIsStaggered = StaggerTag.IsValid() && BotASC->HasMatchingGameplayTag(StaggerTag);
			bIsAttacking = AttackingTag.IsValid() && BotASC->HasMatchingGameplayTag(AttackingTag);
		}

		// 仅排除真正合法站定的状态（架设炮台 / 受击硬直）
		if (bIsDeployed || bIsStaggered)
		{
			Track.RollingSamples.Reset();
			Track.StuckStartRealTime = -1.0;
			Track.bReportedCurrentStuck = false;
			continue;
		}

		// 判断是否处于“期望移动”状态
		bool bExpectedMoving = false;
		if (const UDroneFlightComponent* Flight = Candidate->FindComponentByClass<UDroneFlightComponent>())
		{
			const EDroneFlightMode Mode = Flight->GetCurrentFlightMode();
			bExpectedMoving = (Mode == EDroneFlightMode::MoveToGoal || Mode == EDroneFlightMode::ChaseTarget || !bIsAttacking);
		}
		else if (const AAIController* AIC = Cast<AAIController>(Candidate->GetController()))
		{
			const float Dist2D = bHavePlayerLoc ? FVector::Dist2D(Candidate->GetActorLocation(), CurrentPlayerLoc) : 9999.0f;
			bExpectedMoving = (AIC->GetMoveStatus() == EPathFollowingStatus::Moving) || (!bIsAttacking && Dist2D > 250.0f);
		}

		if (!bExpectedMoving)
		{
			Track.RollingSamples.Reset();
			Track.StuckStartRealTime = -1.0;
			Track.bReportedCurrentStuck = false;
			continue;
		}

		const FVector BotLoc = Candidate->GetActorLocation();
		Track.RollingSamples.Add({ NowReal, FVector2D(BotLoc.X, BotLoc.Y) });

		const double WindowCutoff = NowReal - static_cast<double>(BotStuckWindowSec) - 0.5;
		while (Track.RollingSamples.Num() > 0 && Track.RollingSamples[0].RealTimeSec < WindowCutoff)
		{
			Track.RollingSamples.RemoveAt(0);
		}

		if (Track.RollingSamples.Num() >= 2 && (NowReal - Track.RollingSamples[0].RealTimeSec) >= static_cast<double>(BotStuckWindowSec))
		{
			float MinX = FLT_MAX, MaxX = -FLT_MAX, MinY = FLT_MAX, MaxY = -FLT_MAX;
			for (const FBotWindowSample& S : Track.RollingSamples)
			{
				MinX = FMath::Min(MinX, S.Pos2D.X);
				MaxX = FMath::Max(MaxX, S.Pos2D.X);
				MinY = FMath::Min(MinY, S.Pos2D.Y);
				MaxY = FMath::Max(MaxY, S.Pos2D.Y);
			}
			const float BoxSpanCm = FMath::Max(MaxX - MinX, MaxY - MinY);
			if (BoxSpanCm < BotStuckBoxSpanCm)
			{
				if (Track.StuckStartRealTime < 0.0)
				{
					Track.StuckStartRealTime = Track.RollingSamples[0].RealTimeSec;
				}
				const float StuckDur = static_cast<float>(NowReal - Track.StuckStartRealTime);
				if (!Track.bReportedCurrentStuck)
				{
					BotStuckEvents.Add(CaptureBotSnapshot(World, Candidate, ElapsedSec, CurrentPlayerLoc, bHavePlayerLoc, TEXT("auto_stuck"), StuckDur));
					Track.bReportedCurrentStuck = true;
				}
			}
			else
			{
				Track.StuckStartRealTime = -1.0;
				Track.bReportedCurrentStuck = false;
			}
		}
	}

	for (auto MapIt = BotTrackStates.CreateIterator(); MapIt; ++MapIt)
	{
		if (!AliveBotKeys.Contains(MapIt.Key()))
		{
			MapIt.RemoveCurrent();
		}
	}
}

static TSharedPtr<FJsonObject> MakeSnapshotJson(const auto& Ev)
{
	TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetNumberField(TEXT("t"), FMath::RoundToFloat(static_cast<float>(Ev.TimeSec) * 100.0f) / 100.0f);
	Obj->SetStringField(TEXT("label"), Ev.Label);
	Obj->SetStringField(TEXT("bot_name"), Ev.BotName);
	Obj->SetStringField(TEXT("bot_class"), Ev.BotClass);
	Obj->SetObjectField(TEXT("location"), TelemetryInternal::MakeVectorJson(Ev.Location));
	Obj->SetNumberField(TEXT("vel_2d"), FMath::RoundToFloat(Ev.Vel2D * 10.0f) / 10.0f);
	Obj->SetNumberField(TEXT("max_walk_speed"), FMath::RoundToFloat(Ev.MaxWalkSpeed * 10.0f) / 10.0f);
	Obj->SetStringField(TEXT("move_status"), Ev.MoveStatus);
	Obj->SetStringField(TEXT("active_tags"), Ev.ActiveTags);
	Obj->SetStringField(TEXT("active_ga"), Ev.ActiveGA);
	Obj->SetStringField(TEXT("playing_montage"), Ev.PlayingMontage);
	Obj->SetStringField(TEXT("montage_slot"), Ev.MontageSlot);
	if (!Ev.DroneMode.IsEmpty())
	{
		Obj->SetStringField(TEXT("drone_mode"), Ev.DroneMode);
		Obj->SetBoolField(TEXT("aeonix_pending"), Ev.bAeonixPending);
	}
	Obj->SetNumberField(TEXT("no_los_sec"), FMath::RoundToFloat(Ev.NoLOSSec * 100.0f) / 100.0f);
	Obj->SetNumberField(TEXT("dist_to_player_cm"), FMath::RoundToFloat(Ev.DistToPlayerCm));
	Obj->SetBoolField(TEXT("has_los"), Ev.bHasLOS);
	Obj->SetNumberField(TEXT("stuck_duration_sec"), FMath::RoundToFloat(Ev.StuckDurationSec * 100.0f) / 100.0f);
	return Obj;
}

void UPlaytestTelemetrySubsystem::WriteTelemetryJson() const
{
	const double DurationSec = PlayerPath.Num() > 0 ? PlayerPath.Last().TimeSec : 0.0;
	float PeakSpeed = 0.0f;
	float TotalDist2D = 0.0f;
	for (int32 i = 0; i < PlayerPath.Num(); ++i)
	{
		PeakSpeed = FMath::Max(PeakSpeed, PlayerPath[i].Speed2D);
		if (i > 0)
		{
			TotalDist2D += FVector::Dist2D(PlayerPath[i].Location, PlayerPath[i - 1].Location);
		}
	}

	TSharedPtr<FJsonObject> RootObj = MakeShared<FJsonObject>();
	RootObj->SetStringField(TEXT("map"), RecordedMapName);
	RootObj->SetStringField(TEXT("timestamp_utc"), FDateTime::UtcNow().ToIso8601());
	RootObj->SetNumberField(TEXT("duration_sec"), FMath::RoundToFloat(static_cast<float>(DurationSec) * 100.0f) / 100.0f);
	RootObj->SetNumberField(TEXT("sample_interval_sec"), SampleIntervalSec);
	RootObj->SetNumberField(TEXT("sample_count"), PlayerPath.Num());
	RootObj->SetNumberField(TEXT("peak_speed_2d"), FMath::RoundToFloat(PeakSpeed * 10.0f) / 10.0f);
	RootObj->SetNumberField(TEXT("total_distance_2d_cm"), FMath::RoundToFloat(TotalDist2D));
	RootObj->SetNumberField(TEXT("stall_count"), StallEvents.Num());
	RootObj->SetNumberField(TEXT("bot_stuck_count"), BotStuckEvents.Num());
	RootObj->SetNumberField(TEXT("manual_bookmark_count"), ManualBookmarks.Num());

	TArray<TSharedPtr<FJsonValue>> StallArr;
	for (const FStallEvent& Ev : StallEvents)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetNumberField(TEXT("t"), FMath::RoundToFloat(static_cast<float>(Ev.TimeSec) * 100.0f) / 100.0f);
		Obj->SetObjectField(TEXT("location"), TelemetryInternal::MakeVectorJson(Ev.Location));
		Obj->SetNumberField(TEXT("prev_speed_2d"), FMath::RoundToFloat(Ev.PrevSpeed2D * 10.0f) / 10.0f);
		Obj->SetNumberField(TEXT("new_speed_2d"), FMath::RoundToFloat(Ev.NewSpeed2D * 10.0f) / 10.0f);
		Obj->SetBoolField(TEXT("was_dashing"), Ev.bWasDashing);
		Obj->SetBoolField(TEXT("was_overdrive"), Ev.bWasOverdrive);
		StallArr.Add(MakeShared<FJsonValueObject>(Obj));
	}
	RootObj->SetArrayField(TEXT("stall_events"), StallArr);

	TArray<TSharedPtr<FJsonValue>> BotStuckArr;
	for (const FBotBlackBoxSnapshot& Ev : BotStuckEvents)
	{
		BotStuckArr.Add(MakeShared<FJsonValueObject>(MakeSnapshotJson(Ev)));
	}
	RootObj->SetArrayField(TEXT("bot_stuck_events"), BotStuckArr);

	TArray<TSharedPtr<FJsonValue>> BookmarkArr;
	for (const FBotBlackBoxSnapshot& Ev : ManualBookmarks)
	{
		BookmarkArr.Add(MakeShared<FJsonValueObject>(MakeSnapshotJson(Ev)));
	}
	RootObj->SetArrayField(TEXT("manual_bookmarks"), BookmarkArr);

	TArray<TSharedPtr<FJsonValue>> PathArr;
	for (const FPathSample& S : PlayerPath)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetNumberField(TEXT("t"), FMath::RoundToFloat(static_cast<float>(S.TimeSec) * 100.0f) / 100.0f);
		Obj->SetObjectField(TEXT("location"), TelemetryInternal::MakeVectorJson(S.Location));
		Obj->SetNumberField(TEXT("speed_2d"), FMath::RoundToFloat(S.Speed2D * 10.0f) / 10.0f);
		if (S.bIsDashing) Obj->SetBoolField(TEXT("dashing"), true);
		if (S.bIsOverdrive) Obj->SetBoolField(TEXT("overdrive"), true);
		PathArr.Add(MakeShared<FJsonValueObject>(Obj));
	}
	RootObj->SetArrayField(TEXT("player_path"), PathArr);

	FString JsonStr;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&JsonStr);
	if (FJsonSerializer::Serialize(RootObj.ToSharedRef(), Writer))
	{
		const FString LatestPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / OutputRelativePath);
		const FString RunPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / FString::Printf(TEXT("PlaytestLogs/run_%s.json"), *RunTimestampSuffix));
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(LatestPath), true);
		FFileHelper::SaveStringToFile(JsonStr, *LatestPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		FFileHelper::SaveStringToFile(JsonStr, *RunPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		UE_LOG(LogTemp, Log, TEXT("[PlaytestTelemetry] Saved (%d samples, %d stalls, %d bot_stuck, %d marks) -> %s"),
			PlayerPath.Num(), StallEvents.Num(), BotStuckEvents.Num(), ManualBookmarks.Num(), *RunPath);
	}
}

APlaytestTelemetryRecorder::APlaytestTelemetryRecorder()
{
	PrimaryActorTick.bCanEverTick = false;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	EditorMarkerText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("EditorMarkerText"));
	EditorMarkerText->SetupAttachment(Root);
	EditorMarkerText->SetRelativeLocation(FVector(0.0f, 0.0f, 60.0f));
	EditorMarkerText->SetText(FText::FromString(TEXT("PIE Telemetry Config\n(Auto UPlaytestTelemetrySubsystem)")));
	EditorMarkerText->SetHorizontalAlignment(EHTA_Center);
	EditorMarkerText->SetVerticalAlignment(EVRTA_TextCenter);
	EditorMarkerText->SetWorldSize(32.0f);
	EditorMarkerText->SetTextRenderColor(FColor(0, 235, 255));
	EditorMarkerText->SetHiddenInGame(true);
	EditorMarkerText->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	EditorMarkerText->SetCastShadow(false);
}

void APlaytestTelemetryRecorder::BeginPlay()
{
	Super::BeginPlay();
	if (UWorld* World = GetWorld())
	{
		if (UPlaytestTelemetrySubsystem* Sub = World->GetSubsystem<UPlaytestTelemetrySubsystem>())
		{
			Sub->ApplyConfigOverride(SampleIntervalSec, BotStuckWindowSec, BotStuckMoveThresholdCm, OutputRelativePath);
		}
	}
}
