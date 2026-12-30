#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/ObjectKey.h"
#include "PlaytestTelemetryRecorder.generated.h"

class UTextRenderComponent;

/**
 * 全局游玩遥测子系统 (UPlaytestTelemetrySubsystem)
 * 自动挂载到所有 GameWorld（无需关卡手动放置 Actor！），按真实壁钟时间采样：
 *   1) 玩家轨迹与骤停失速 (StallEvents)
 *   2) 升级版 2D 包围盒直径判据 Bot 卡死检测 (3.0s 滚动窗口内 max(ΔX, ΔY) < 85cm 且期望移动)
 *   3) gas.telemetry.mark 手动黑匣子打标即时落盘
 * 输出：Saved/PlaytestLogs/run_<YYYYMMDD_HHMMSS>.json + 镜像 latest_run.json
 */
UCLASS()
class GAS_API UPlaytestTelemetrySubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintCallable, Category = "Playtest|Telemetry")
	void RecordManualBookmark(const FString& Label);

	/** 由兼容关卡 Actor (APlaytestTelemetryRecorder) 同步覆盖配置 */
	void ApplyConfigOverride(float InSampleIntervalSec, float InBotStuckWindowSec, float InBotStuckBoxSpanCm, const FString& InOutputRelativePath);

	float SampleIntervalSec = 0.25f;
	float StallPrevSpeedThreshold = 900.0f;
	float StallDropSpeedThreshold = 350.0f;
	float StallCooldownSec = 0.75f;
	float BotStuckWindowSec = 3.0f;
	float BotStuckBoxSpanCm = 85.0f;
	FString OutputRelativePath = TEXT("PlaytestLogs/latest_run.json");

private:
	struct FPathSample
	{
		double TimeSec = 0.0;
		FVector Location = FVector::ZeroVector;
		float Speed2D = 0.0f;
		bool bIsDashing = false;
		bool bIsOverdrive = false;
	};

	struct FStallEvent
	{
		double TimeSec = 0.0;
		FVector Location = FVector::ZeroVector;
		float PrevSpeed2D = 0.0f;
		float NewSpeed2D = 0.0f;
		bool bWasDashing = false;
		bool bWasOverdrive = false;
	};

	struct FBotBlackBoxSnapshot
	{
		double TimeSec = 0.0;
		FString Label;
		FString BotName;
		FString BotClass;
		FVector Location = FVector::ZeroVector;
		float Vel2D = 0.0f;
		float MaxWalkSpeed = 0.0f;
		FString MoveStatus;
		FString ActiveTags;
		FString ActiveGA;
		FString PlayingMontage;
		FString MontageSlot;
		FString DroneMode;
		bool bAeonixPending = false;
		float NoLOSSec = 0.0f;
		float DistToPlayerCm = -1.0f;
		bool bHasLOS = false;
		float StuckDurationSec = 0.0f;
	};

	struct FBotWindowSample
	{
		double RealTimeSec = 0.0;
		FVector2D Pos2D = FVector2D::ZeroVector;
	};

	struct FBotTrackState
	{
		TArray<FBotWindowSample> RollingSamples;
		double StuckStartRealTime = -1.0;
		bool bReportedCurrentStuck = false;
	};

	FTimerHandle SampleTimerHandle;
	double SessionStartRealTimeSec = 0.0;
	double LastSampleRealTimeSec = 0.0;
	FString RecordedMapName;
	FString RunTimestampSuffix;

	bool bHasPrevPlayerSample = false;
	FVector PrevPlayerLoc = FVector::ZeroVector;
	float PrevPlayerSpeed2D = 0.0f;
	bool bPrevWasDashing = false;
	bool bPrevWasOverdrive = false;
	double LastStallRecordedRealTime = -100.0;

	TArray<FPathSample> PlayerPath;
	TArray<FStallEvent> StallEvents;
	TArray<FBotBlackBoxSnapshot> BotStuckEvents;
	TArray<FBotBlackBoxSnapshot> ManualBookmarks;
	TMap<FObjectKey, FBotTrackState> BotTrackStates;

	void SampleTelemetryTick();
	FBotBlackBoxSnapshot CaptureBotSnapshot(UWorld* World, APawn* Bot, double ElapsedSec, const FVector& PlayerLoc, bool bHavePlayerLoc, const FString& Label, float StuckDurationSec) const;
	void WriteTelemetryJson() const;
};

/**
 * 兼容旧关卡摆放的遥测配置 Actor（不再重复采样，仅转发配置至 UPlaytestTelemetrySubsystem）
 */
UCLASS(Blueprintable, ClassGroup = (LevelDesign))
class GAS_API APlaytestTelemetryRecorder : public AActor
{
	GENERATED_BODY()

public:
	APlaytestTelemetryRecorder();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Playtest|Telemetry", meta = (ClampMin = "0.05", UIMin = "0.1"))
	float SampleIntervalSec = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Playtest|Telemetry")
	float StallPrevSpeedThreshold = 900.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Playtest|Telemetry")
	float StallDropSpeedThreshold = 350.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Playtest|Telemetry", meta = (ClampMin = "0.1"))
	float StallCooldownSec = 0.75f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Playtest|Telemetry", meta = (ClampMin = "0.5"))
	float BotStuckWindowSec = 3.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Playtest|Telemetry", meta = (ClampMin = "5.0"))
	float BotStuckMoveThresholdCm = 85.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Playtest|Telemetry")
	bool bIgnoreTurretsForStuck = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Playtest|Telemetry")
	bool bRecordOnlyInPIE = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Playtest|Telemetry")
	FString OutputRelativePath = TEXT("PlaytestLogs/latest_run.json");

protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Playtest|Telemetry")
	TObjectPtr<UTextRenderComponent> EditorMarkerText;
};
