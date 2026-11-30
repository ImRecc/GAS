#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "UObject/ObjectKey.h"
#include "PlaytestTelemetryRecorder.generated.h"

class UTextRenderComponent;

/**
 * PIE / Standalone 阶段 2 白盒压测动线遥测记录器
 * 按 0.25s 定时器极轻量采集：
 *   1) 玩家轨迹点与水平速度 (PlayerPath)
 *   2) 高速撞墙/卡阻骤降事件 (StallEvents: Speed2D 从 >900 骤降至 <350)
 *   3) 存活敌方 Bot 连续卡死事件 (BotStuckEvents: 3s 位移 < 50cm)
 * EndPlay 时自动写入 Saved/PlaytestLogs/latest_run.json
 */
UCLASS(Blueprintable, ClassGroup = (LevelDesign))
class GAS_API APlaytestTelemetryRecorder : public AActor
{
	GENERATED_BODY()

public:
	APlaytestTelemetryRecorder();

	/** 采样周期（秒），默认 0.25s */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Playtest|Telemetry", meta = (ClampMin = "0.05", UIMin = "0.1"))
	float SampleIntervalSec = 0.25f;

	/** 触发撞墙失速判定的前一帧最小水平速度 (cm/s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Playtest|Telemetry")
	float StallPrevSpeedThreshold = 900.0f;

	/** 触发撞墙失速判定的当前帧最大水平速度 (cm/s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Playtest|Telemetry")
	float StallDropSpeedThreshold = 350.0f;

	/** 两次 StallEvent 记录之间的最小防抖间隔（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Playtest|Telemetry", meta = (ClampMin = "0.1"))
	float StallCooldownSec = 0.75f;

	/** 判定敌方 Bot 卡死的连续停留时间阈值（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Playtest|Telemetry", meta = (ClampMin = "0.5"))
	float BotStuckWindowSec = 3.0f;

	/** 判定敌方 Bot 有效位移的最小距离阈值 (cm) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Playtest|Telemetry", meta = (ClampMin = "5.0"))
	float BotStuckMoveThresholdCm = 50.0f;

	/** 默认忽略固定炮塔型敌人 (Turret)，避免原地蓄力射击被误报为卡死 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Playtest|Telemetry")
	bool bIgnoreTurretsForStuck = true;

	/** 仅在编辑器 PIE 会话中记录；关闭时在 Standalone Preview 窗口同样生效 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Playtest|Telemetry")
	bool bRecordOnlyInPIE = false;

	/** 相对 Saved/ 目录的 JSON 输出路径 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Playtest|Telemetry")
	FString OutputRelativePath = TEXT("PlaytestLogs/latest_run.json");

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Playtest|Telemetry")
	TObjectPtr<UTextRenderComponent> EditorMarkerText;

	struct FPathSample
	{
		float TimeSec = 0.0f;
		FVector Location = FVector::ZeroVector;
		float Speed2D = 0.0f;
		bool bIsDashing = false;
		bool bIsOverdrive = false;
	};

	struct FStallEvent
	{
		float TimeSec = 0.0f;
		FVector Location = FVector::ZeroVector;
		float PrevSpeed2D = 0.0f;
		float NewSpeed2D = 0.0f;
		bool bWasDashing = false;
		bool bWasOverdrive = false;
	};

	struct FBotStuckEvent
	{
		float TimeSec = 0.0f;
		FString BotName;
		FString BotClass;
		FVector Location = FVector::ZeroVector;
		FString MoveStatus;
		float DistToPlayerCm = 0.0f;
	};

	struct FBotTrackState
	{
		FVector WindowAnchorLoc = FVector::ZeroVector;
		float AccumulatedIdleSec = 0.0f;
		bool bReportedCurrentSpot = false;
	};

	FTimerHandle SampleTimerHandle;
	float SessionStartTimeSec = 0.0f;
	FString RecordedMapName;

	bool bHasPrevPlayerSample = false;
	FVector PrevPlayerLoc = FVector::ZeroVector;
	float PrevPlayerSpeed2D = 0.0f;
	bool bPrevWasDashing = false;
	bool bPrevWasOverdrive = false;
	float LastStallRecordedTimeSec = -100.0f;

	TArray<FPathSample> PlayerPath;
	TArray<FStallEvent> StallEvents;
	TArray<FBotStuckEvent> BotStuckEvents;
	TMap<FObjectKey, FBotTrackState> BotTrackStates;

	void SampleTelemetryTick();
	void WriteTelemetryJson() const;
};
