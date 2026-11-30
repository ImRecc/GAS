#include "PlaytestTelemetryRecorder.h"

#include "AIController.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Components/TextRenderComponent.h"
#include "DoomAttributeSet.h"
#include "DoomBaseCharacter.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameplayTagContainer.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Navigation/PathFollowingComponent.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "TimerManager.h"

namespace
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

		// 必须具备 AIController（排除纯静态靶子等无 AI 的摆件）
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
}

APlaytestTelemetryRecorder::APlaytestTelemetryRecorder()
{
	PrimaryActorTick.bCanEverTick = false;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	EditorMarkerText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("EditorMarkerText"));
	EditorMarkerText->SetupAttachment(Root);
	EditorMarkerText->SetRelativeLocation(FVector(0.0f, 0.0f, 60.0f));
	EditorMarkerText->SetText(FText::FromString(TEXT("PIE Telemetry Recorder\nSaved/PlaytestLogs/latest_run.json")));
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

	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld())
	{
		return;
	}

	if (bRecordOnlyInPIE && World->WorldType != EWorldType::PIE)
	{
		return;
	}

	PlayerPath.Empty();
	StallEvents.Empty();
	BotStuckEvents.Empty();
	BotTrackStates.Empty();
	bHasPrevPlayerSample = false;
	LastStallRecordedTimeSec = -100.0f;

	SessionStartTimeSec = World->GetTimeSeconds();
	RecordedMapName = UGameplayStatics::GetCurrentLevelName(this, true);

	const float SafeInterval = FMath::Max(0.05f, SampleIntervalSec);
	World->GetTimerManager().SetTimer(
		SampleTimerHandle,
		this,
		&APlaytestTelemetryRecorder::SampleTelemetryTick,
		SafeInterval,
		true,
		SafeInterval
	);
}

void APlaytestTelemetryRecorder::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(SampleTimerHandle);
		if (World->IsGameWorld() && PlayerPath.Num() > 0)
		{
			WriteTelemetryJson();
		}
	}

	Super::EndPlay(EndPlayReason);
}

void APlaytestTelemetryRecorder::SampleTelemetryTick()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const float CurrentTime = World->GetTimeSeconds();
	const float ElapsedSec = CurrentTime - SessionStartTimeSec;

	const FGameplayTag DashTag = FGameplayTag::RequestGameplayTag(FName("State.Dashing"), false);
	const FGameplayTag OverdriveTag = FGameplayTag::RequestGameplayTag(FName("State.Weapon.OverdriveMode"), false);
	const FGameplayTag EnemyTag = FGameplayTag::RequestGameplayTag(FName("Team.Enemy"), false);
	const FGameplayTag DeadTag = FGameplayTag::RequestGameplayTag(FName("State.Dead"), false);
	const FGameplayTag StaggerTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Staggered"), false);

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
			const bool bCooldownReady = (CurrentTime - LastStallRecordedTimeSec) >= StallCooldownSec;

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
				LastStallRecordedTimeSec = CurrentTime;
			}
		}

		PrevPlayerLoc = CurrentPlayerLoc;
		PrevPlayerSpeed2D = Speed2D;
		bPrevWasDashing = bIsDashing;
		bPrevWasOverdrive = bIsOverdrive;
		bHasPrevPlayerSample = true;
	}

	// 采集周围存活敌方 Bot 的卡死事件
	TSet<FObjectKey> AliveBotKeys;
	for (TActorIterator<APawn> It(World); It; ++It)
	{
		APawn* Candidate = *It;
		if (!IsAliveEnemyBot(Candidate, EnemyTag, DeadTag))
		{
			continue;
		}

		const FString ClassName = Candidate->GetClass()->GetName();
		if (bIgnoreTurretsForStuck && ClassName.Contains(TEXT("Turret")))
		{
			continue;
		}

		const FObjectKey BotKey(Candidate);
		AliveBotKeys.Add(BotKey);

		const FVector BotLoc = Candidate->GetActorLocation();
		FBotTrackState& Track = BotTrackStates.FindOrAdd(BotKey);
		if (Track.WindowAnchorLoc.IsZero() && Track.AccumulatedIdleSec <= 0.0f)
		{
			Track.WindowAnchorLoc = BotLoc;
			continue;
		}

		// 若处于硬直受击状态则不计入卡死累加
		if (UAbilitySystemComponent* BotASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Candidate))
		{
			if (StaggerTag.IsValid() && BotASC->HasMatchingGameplayTag(StaggerTag))
			{
				Track.WindowAnchorLoc = BotLoc;
				Track.AccumulatedIdleSec = 0.0f;
				continue;
			}
		}

		const float MovedDist = FVector::Dist(BotLoc, Track.WindowAnchorLoc);
		if (MovedDist >= BotStuckMoveThresholdCm)
		{
			Track.WindowAnchorLoc = BotLoc;
			Track.AccumulatedIdleSec = 0.0f;
			Track.bReportedCurrentSpot = false;
		}
		else
		{
			Track.AccumulatedIdleSec += SampleIntervalSec;
			if (Track.AccumulatedIdleSec >= BotStuckWindowSec && !Track.bReportedCurrentSpot)
			{
				FString MoveStatusStr = TEXT("Unknown");
				if (const AAIController* AIC = Cast<AAIController>(Candidate->GetController()))
				{
					const EPathFollowingStatus::Type Status = AIC->GetMoveStatus();
					if (Status == EPathFollowingStatus::Idle) MoveStatusStr = TEXT("Idle");
					else if (Status == EPathFollowingStatus::Waiting) MoveStatusStr = TEXT("Waiting");
					else if (Status == EPathFollowingStatus::Paused) MoveStatusStr = TEXT("Paused");
					else if (Status == EPathFollowingStatus::Moving) MoveStatusStr = TEXT("Moving");
				}

				FBotStuckEvent Stuck;
				Stuck.TimeSec = ElapsedSec;
				Stuck.BotName = Candidate->GetActorNameOrLabel();
				Stuck.BotClass = ClassName;
				Stuck.Location = BotLoc;
				Stuck.MoveStatus = MoveStatusStr;
				Stuck.DistToPlayerCm = bHavePlayerLoc ? FVector::Dist(BotLoc, CurrentPlayerLoc) : -1.0f;
				BotStuckEvents.Add(Stuck);

				Track.bReportedCurrentSpot = true;
			}
		}
	}

	// 清理已死亡或销毁的 Bot 缓存
	for (auto MapIt = BotTrackStates.CreateIterator(); MapIt; ++MapIt)
	{
		if (!AliveBotKeys.Contains(MapIt.Key()))
		{
			MapIt.RemoveCurrent();
		}
	}
}

void APlaytestTelemetryRecorder::WriteTelemetryJson() const
{
	const float DurationSec = PlayerPath.Num() > 0 ? PlayerPath.Last().TimeSec : 0.0f;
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
	RootObj->SetNumberField(TEXT("duration_sec"), FMath::RoundToFloat(DurationSec * 100.0f) / 100.0f);
	RootObj->SetNumberField(TEXT("sample_interval_sec"), SampleIntervalSec);
	RootObj->SetNumberField(TEXT("sample_count"), PlayerPath.Num());
	RootObj->SetNumberField(TEXT("peak_speed_2d"), FMath::RoundToFloat(PeakSpeed * 10.0f) / 10.0f);
	RootObj->SetNumberField(TEXT("total_distance_2d_cm"), FMath::RoundToFloat(TotalDist2D));
	RootObj->SetNumberField(TEXT("stall_count"), StallEvents.Num());
	RootObj->SetNumberField(TEXT("bot_stuck_count"), BotStuckEvents.Num());

	TArray<TSharedPtr<FJsonValue>> StallArr;
	StallArr.Reserve(StallEvents.Num());
	for (const FStallEvent& Ev : StallEvents)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetNumberField(TEXT("t"), FMath::RoundToFloat(Ev.TimeSec * 100.0f) / 100.0f);
		Obj->SetObjectField(TEXT("location"), MakeVectorJson(Ev.Location));
		Obj->SetNumberField(TEXT("prev_speed_2d"), FMath::RoundToFloat(Ev.PrevSpeed2D * 10.0f) / 10.0f);
		Obj->SetNumberField(TEXT("new_speed_2d"), FMath::RoundToFloat(Ev.NewSpeed2D * 10.0f) / 10.0f);
		Obj->SetBoolField(TEXT("was_dashing"), Ev.bWasDashing);
		Obj->SetBoolField(TEXT("was_overdrive"), Ev.bWasOverdrive);
		StallArr.Add(MakeShared<FJsonValueObject>(Obj));
	}
	RootObj->SetArrayField(TEXT("stall_events"), StallArr);

	TArray<TSharedPtr<FJsonValue>> BotStuckArr;
	BotStuckArr.Reserve(BotStuckEvents.Num());
	for (const FBotStuckEvent& Ev : BotStuckEvents)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetNumberField(TEXT("t"), FMath::RoundToFloat(Ev.TimeSec * 100.0f) / 100.0f);
		Obj->SetStringField(TEXT("bot_name"), Ev.BotName);
		Obj->SetStringField(TEXT("bot_class"), Ev.BotClass);
		Obj->SetObjectField(TEXT("location"), MakeVectorJson(Ev.Location));
		Obj->SetStringField(TEXT("move_status"), Ev.MoveStatus);
		Obj->SetNumberField(TEXT("dist_to_player_cm"), FMath::RoundToFloat(Ev.DistToPlayerCm));
		BotStuckArr.Add(MakeShared<FJsonValueObject>(Obj));
	}
	RootObj->SetArrayField(TEXT("bot_stuck_events"), BotStuckArr);

	TArray<TSharedPtr<FJsonValue>> PathArr;
	PathArr.Reserve(PlayerPath.Num());
	for (const FPathSample& S : PlayerPath)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetNumberField(TEXT("t"), FMath::RoundToFloat(S.TimeSec * 100.0f) / 100.0f);
		Obj->SetObjectField(TEXT("location"), MakeVectorJson(S.Location));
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
		const FString FullPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / OutputRelativePath);
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(FullPath), true);
		FFileHelper::SaveStringToFile(JsonStr, *FullPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		UE_LOG(LogTemp, Log, TEXT("[PlaytestTelemetry] Saved run telemetry (%d samples, %d stalls, %d bot_stuck) to %s"),
			PlayerPath.Num(), StallEvents.Num(), BotStuckEvents.Num(), *FullPath);
	}
}
