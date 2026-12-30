// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Engine/DeveloperSettings.h"
#include "EnemyMovesetData.h"
#include "GASFeedbackData.h"
#include "EnemyCombatDirector.generated.h"

GAS_API DECLARE_LOG_CATEGORY_EXTERN(LogGASAI, Log, All);

class APlayerCameraManager;

/**
 * 进攻令牌视野外被抢占时的优先级策略
 */
UENUM(BlueprintType)
enum class EEnemyPreemptionStrategy : uint8
{
	LongestHeld = 0       UMETA(DisplayName = "持有最久优先 / Longest Held"),
	FurthestDistance = 1  UMETA(DisplayName = "距离最远优先 / Furthest Distance"),
	Random = 2            UMETA(DisplayName = "随机剥夺 / Random")
};

/**
 * 敌人战斗导演编辑器配置面板 (UEnemyCombatSettings)
 * @Purpose 在 UE 编辑器中直接通过【Edit -> Project Settings -> Game -> Enemy Combat Director】直观微调全场节奏参数
 */
UCLASS(config = Game, defaultconfig, meta = (DisplayName = "Enemy Combat Director / 敌人战斗导演配置"))
class GAS_API UEnemyCombatSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UEnemyCombatSettings();

	/** 全场同屏近战攻击令牌总上限（控制同时扑向玩家的最大近战怪数量） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Token Pool", meta = (ClampMin = "1", UIMin = "1"))
	int32 MaxMeleeTokens = 2;

	/** 全场同屏远程攻击令牌总上限（控制同时向玩家发射弹幕的最大远程怪数量） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Token Pool", meta = (ClampMin = "1", UIMin = "1"))
	int32 MaxRangedTokens = 3;

	/** 虫群飞扑/高抛自爆令牌总上限（独立于近战池，避免小蜘蛛堵死普通近战兵） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Token Pool", meta = (ClampMin = "1", UIMin = "1"))
	int32 MaxSwarmLeapTokens = 3;

	/** 两次 SwarmLeap 令牌发放之间的错峰间隔（秒），防止多只蜘蛛同帧齐跳 */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Token Pool", meta = (ClampMin = "0.0", UIMin = "0.0"))
	float SwarmLeapStaggerSeconds = 0.30f;

	/** 是否启用令牌持有防死锁超时自动回收（防止怪异常卡住霸占令牌导致全场怪发呆） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Timeout & Deadlock")
	bool bEnableTokenTimeout = true;

	/** 令牌单次持有最大超时时间（秒），超过此时间且未主动释放将强制收回重新分发 */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Timeout & Deadlock", meta = (EditCondition = "bEnableTokenTimeout", ClampMin = "1.0", UIMin = "1.0"))
	float TokenTimeoutDuration = 6.0f;

	/** 当视野内怪申请令牌而池已满时，视野外多只持有者被剥夺的优先级策略 */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Preemption")
	EEnemyPreemptionStrategy PreemptionStrategy = EEnemyPreemptionStrategy::LongestHeld;

	/** 判定敌人是否处于玩家摄像机视野内的前向半角（度，默认 45° 对应 90° 视锥范围） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Preemption", meta = (ClampMin = "10.0", ClampMax = "89.0"))
	float PlayerViewHalfAngleDeg = 45.0f;

	/** 小队战斗 Bark 语音全局冷却（秒），防止多只 Bot 吵闹刷屏 */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Squad Coordination", meta = (ClampMin = "0.5", UIMin = "0.5"))
	float BarkGlobalCooldownSeconds = 3.5f;

	/** 掩体/狙击高台战术预订锁防扎堆半径（厘米） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Squad Coordination", meta = (ClampMin = "100.0", UIMin = "100.0"))
	float TacticalSpotReservationRadiusCm = 500.0f;

	/** 战术预订锁默认有效时长（秒） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Squad Coordination", meta = (ClampMin = "0.5", UIMin = "0.5"))
	float TacticalSpotReservationDurationSec = 4.0f;

	/** 反掩体驱赶手雷全局冷却（秒，D4-A） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Squad Coordination|Grenade", meta = (ClampMin = "1.0", UIMin = "1.0"))
	float FlushGrenadeGlobalCooldownSec = 6.0f;

	/** 全小队连续失视野多久后触发驱赶手雷（秒，高机动 FPS 锁定区间 1.3~1.6s） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Squad Coordination|Grenade", meta = (ClampMin = "0.5", UIMin = "0.5"))
	float SquadNoLOSGrenadeThresholdSec = 1.4f;

	/** 单只母体最多同时存活的召唤无人机数（D5-A） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Squad Coordination|Summon", meta = (ClampMin = "1", UIMin = "1"))
	int32 MaxSummonedDronesPerMother = 2;

	/** 全场最多同时存活的召唤无人机总数（D5-A） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Squad Coordination|Summon", meta = (ClampMin = "1", UIMin = "1"))
	int32 MaxSummonedDronesGlobal = 4;

	/** 母体死亡时是否同步引爆其召唤的无人机（默认 false：召唤物保留独立作战，仍受全局上限与零掉落约束） */
	UPROPERTY(config, EditAnywhere, BlueprintReadWrite, Category = "Squad Coordination|Summon")
	bool bSelfDestructSummonedDronesOnMotherDeath = false;
};

/**
 * 单个活动令牌持有记录
 */
USTRUCT()
struct FEnemyTokenRecord
{
	GENERATED_BODY()

	UPROPERTY()
	TWeakObjectPtr<AActor> EnemyActor;

	UPROPERTY()
	EEnemyTokenType TokenType = EEnemyTokenType::None;

	UPROPERTY()
	float AcquireTimeSeconds = 0.0f;
};

USTRUCT()
struct FDroneOverheadSlotRecord
{
	GENERATED_BODY()

	UPROPERTY()
	TWeakObjectPtr<AActor> DroneActor;

	UPROPERTY()
	int32 SectorIndex = INDEX_NONE;

	UPROPERTY()
	float AssignTimeSec = 0.0f;
};

USTRUCT()
struct FTacticalSpotReservation
{
	GENERATED_BODY()

	UPROPERTY()
	TWeakObjectPtr<AActor> BotActor;

	UPROPERTY()
	FVector ReservedLocation = FVector::ZeroVector;

	UPROPERTY()
	float ExpireTimeSeconds = 0.0f;
};

USTRUCT()
struct FSummonedDroneRecord
{
	GENERATED_BODY()

	UPROPERTY()
	TWeakObjectPtr<AActor> MotherActor;

	UPROPERTY()
	TWeakObjectPtr<AActor> DroneActor;

	UPROPERTY()
	float SpawnTimeSec = 0.0f;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEnemyTokenRevoked, AActor*, RevokedEnemy);

/**
 * 全场进攻令牌裁判 (UEnemyCombatDirector)
 * @Purpose 现代敌人战斗底座：继承自 UWorldSubsystem，随关卡生命周期全自动挂载，无需手动摆放 Actor
 * @Pipeline
 * 1. 怪物发动攻击前调用 TryRequestAttackToken 申请资格；
 * 2. 裁判维护近战/远程并发攻击配额；
 * 3. 视野优先抢占机制：视野内怪优先攻击，并可抢占视野外怪的攻击权；
 * 4. 攻击完成或被打断时调用 ReleaseAttackToken 释放；
 * 5. 支持 TWeakObjectPtr 死怪自动清理与超时防死锁回收。
 */
UCLASS()
class GAS_API UEnemyCombatDirector : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/**
	 * 申请进攻令牌（BlueprintCallable）
	 * @param EnemyActor 申请攻击的怪
	 * @param TokenType 申请的令牌类型（None / Melee / Ranged）
	 * @return 是否成功获得令牌（若未满或成功抢占返回 true，否则返回 false）
	 */
	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|Tokens")
	bool TryRequestAttackToken(AActor* EnemyActor, EEnemyTokenType TokenType);

	/**
	 * 释放该怪占用的所有进攻令牌（BlueprintCallable，攻击结束/打断时调用）
	 */
	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|Tokens")
	void ReleaseAttackToken(AActor* EnemyActor);

	/**
	 * 查询该怪当前是否持有任意有效攻击令牌（BlueprintCallable / BlueprintPure）
	 */
	UFUNCTION(BlueprintPure, Category = "Enemy Combat Director|Tokens")
	bool HasAttackToken(AActor* EnemyActor) const;

	/**
	 * 只读探测该怪此刻是否有机会拿到指定类型的攻击令牌（不实际占用令牌）
	 * @Purpose 供《光环》豺狼人风格 (CoverSkirmish) 判定是探头找枪线还是缩回掩体，避免“未持牌躲掩体→无视线抢不到牌”的死锁
	 */
	UFUNCTION(BlueprintPure, Category = "Enemy Combat Director|Tokens")
	bool CanRequestAttackToken(AActor* EnemyActor, EEnemyTokenType TokenType) const;

	/**
	 * 检查并消耗该 Bot 的低频 EQS 冷却锁（跨 StateTree 状态重入持久化，防高频查询卡帧）
	 * @param BotActor 发起 EQS 的 Bot
	 * @param CooldownSeconds 冷却时长（默认 1.2 秒）
	 * @return 若已过冷却则记录本次时间戳并返回 true；仍在冷却中返回 false
	 */
	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|EQS")
	bool TryConsumeEQSCooldown(AActor* BotActor, float CooldownSeconds = 1.2f);

	/** 退还失败或空结果 EQS/侧移消耗的冷却锁，防饥饿锁死紧急撤退或换位 */
	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|EQS")
	void RefundEQSCooldown(AActor* BotActor);

	/** 持久化更新并返回 Bot 连续失视野时长（跨 StateTree 状态重入不归零） */
	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|Perception")
	float UpdateAndGetBotNoLOSDuration(AActor* BotActor, bool bHasLOS, float CurrentWorldTime);

	/** 只读查询 Bot 当前连续失视野时长 */
	UFUNCTION(BlueprintPure, Category = "Enemy Combat Director|Perception")
	float GetBotNoLOSDuration(const AActor* BotActor) const;

	/** 输出详细导演调试摘要（供 gas.ai.director status 使用） */
	UFUNCTION(BlueprintPure, Category = "Enemy Combat Director|Debug")
	FString GetDetailedDebugString() const;

	/**
	 * 获取当前令牌分配调试字符串（如 "Melee: 1/2 | Ranged: 2/2"）
	 */
	UFUNCTION(BlueprintPure, Category = "Enemy Combat Director|Debug")
	FString GetActiveTokenDebugString() const;

	/**
	 * 当怪物的令牌因超时或被视野内怪抢占而强制剥夺时的广播委托
	 */
	UPROPERTY(BlueprintAssignable, Category = "Enemy Combat Director|Events")
	FOnEnemyTokenRevoked OnTokenRevoked;

	// ========================================================================
	// 运行时动态调参接口 (Blueprint & C++ 均可随时覆盖配置)
	// ========================================================================

	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|Config")
	void SetMaxMeleeTokens(int32 NewMax);

	UFUNCTION(BlueprintPure, Category = "Enemy Combat Director|Config")
	int32 GetMaxMeleeTokens() const { return MaxMeleeTokens; }

	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|Config")
	void SetMaxRangedTokens(int32 NewMax);

	UFUNCTION(BlueprintPure, Category = "Enemy Combat Director|Config")
	int32 GetMaxRangedTokens() const { return MaxRangedTokens; }

	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|Config")
	void SetMaxSwarmLeapTokens(int32 NewMax);

	UFUNCTION(BlueprintPure, Category = "Enemy Combat Director|Config")
	int32 GetMaxSwarmLeapTokens() const { return MaxSwarmLeapTokens; }

	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|Config")
	void SetSwarmLeapStaggerSeconds(float NewSeconds);

	UFUNCTION(BlueprintPure, Category = "Enemy Combat Director|Config")
	float GetSwarmLeapStaggerSeconds() const { return SwarmLeapStaggerSeconds; }

	/**
	 * 为无人机分配 8 扇区头顶战术方位槽（优先视野前侧/侧翼、防扎堆、带 LOS 校验）
	 */
	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|DroneSlots")
	bool RequestDroneOverheadSlot(
		AActor* DroneActor,
		AActor* TargetActor,
		float MinRadius,
		float MaxRadius,
		float MinHeightAboveTarget,
		float MaxHeightAboveTarget,
		FVector& OutSlotWorldLocation
	);

	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|DroneSlots")
	void ReleaseDroneOverheadSlot(AActor* DroneActor);

	/**
	 * 双环 3D 无人机反掩体抢位采样器（帧预算限流 <= 1 机/帧 + Aeonix 体素 0 射线预筛 + Top-4~5 短路 LOS）
	 */
	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|DroneSlots")
	bool RequestDroneFlushOrOverheadSlot(
		AActor* DroneActor,
		AActor* TargetActor,
		EDroneHarasserStyle Style,
		bool bAntiCoverFlush,
		float MinRadius,
		float MaxRadius,
		float MinHeightAboveTarget,
		float MaxHeightAboveTarget,
		FVector& OutSlotWorldLocation,
		bool& bOutDeferredByFrameBudget
	);

	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|Config")
	void SetTokenTimeoutEnabled(bool bEnabled);

	UFUNCTION(BlueprintPure, Category = "Enemy Combat Director|Config")
	bool IsTokenTimeoutEnabled() const { return bEnableTokenTimeout; }

	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|Config")
	void SetTokenTimeoutDuration(float NewDuration);

	UFUNCTION(BlueprintPure, Category = "Enemy Combat Director|Config")
	float GetTokenTimeoutDuration() const { return TokenTimeoutDuration; }

	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|Config")
	void SetPreemptionStrategy(EEnemyPreemptionStrategy NewStrategy);

	UFUNCTION(BlueprintPure, Category = "Enemy Combat Director|Config")
	EEnemyPreemptionStrategy GetPreemptionStrategy() const { return PreemptionStrategy; }

	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|Config")
	void SetPlayerViewHalfAngle(float NewAngleDeg);

	UFUNCTION(BlueprintPure, Category = "Enemy Combat Director|Config")
	float GetPlayerViewHalfAngle() const { return PlayerViewHalfAngleDeg; }

	// ========================================================================
	// 小队战术点预订锁与战斗 Bark 语音总线 (Stage 4)
	// ========================================================================

	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|Squad")
	void ReserveTacticalSpot(AActor* BotActor, FVector WorldLocation, float DurationSeconds = 4.0f);

	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|Squad")
	void ReleaseTacticalSpot(AActor* BotActor);

	UFUNCTION(BlueprintPure, Category = "Enemy Combat Director|Squad")
	float GetNearestAllyReservedSpotDistance(const AActor* QueryBot, const FVector& TestLocation) const;

	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|Squad")
	bool TryTriggerSquadBark(AActor* SpeakerActor, EGASFeedbackEvent BarkEvent, float VolumeScale = 1.15f);

	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|Squad")
	void NotifyTargetSpotted(AActor* BotActor);

	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|Squad")
	void NotifyAllyDied(AActor* DeadBotActor);

	UFUNCTION(BlueprintPure, Category = "Enemy Combat Director|Config")
	float GetTacticalSpotReservationRadiusCm() const { return TacticalSpotReservationRadiusCm; }

	// ========================================================================
	// Phase 3: F.E.A.R. 式小队 LKP、角色分工、手雷协调 (D4-A) 与召唤管控 (D5-A)
	// ========================================================================

	/** 上报单只 Bot 对目标的视线结果，维护全小队共享 LKP 与 SquadNoLOSSeconds */
	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|Squad")
	void ReportTargetSighting(AActor* BotActor, AActor* TargetActor, bool bHasLOS);

	/** 获取小队最近一次已知玩家位置 (LKP) */
	UFUNCTION(BlueprintPure, Category = "Enemy Combat Director|Squad")
	FVector GetLastKnownPlayerPos(bool& bOutHasValidLKP) const;

	/** 获取全小队共同丢失玩家视线的持续秒数（任一存活队友见玩家即归零） */
	UFUNCTION(BlueprintPure, Category = "Enemy Combat Director|Squad")
	float GetSquadNoLOSSeconds() const;

	/** 获取当前担任火力锚点 (Anchor) 的 Bot */
	UFUNCTION(BlueprintPure, Category = "Enemy Combat Director|Squad")
	AActor* GetCurrentAnchorBot() const;

	/** 获取或按需刷新该 Bot 的小队角色分工（Anchor / Flanker / Sniper / Rusher / Skirmisher） */
	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|Squad")
	EBotSquadRole GetOrAssignSquadRole(AActor* BotActor);

	/** 只读查询该 Bot 当前已分配的小队角色 */
	UFUNCTION(BlueprintPure, Category = "Enemy Combat Director|Squad")
	EBotSquadRole GetAssignedSquadRole(const AActor* BotActor) const;

	/** 记录 Bot 首次进入战斗的世界时间（用于召唤延迟判断） */
	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|Squad")
	void MarkBotEnteredCombat(AActor* BotActor);

	/** 查询 Bot 已处于战斗中的秒数 */
	UFUNCTION(BlueprintPure, Category = "Enemy Combat Director|Squad")
	float GetBotCombatElapsedSeconds(const AActor* BotActor) const;

	/** 只读查询当前是否满足小队反掩体驱赶手雷释放条件（D4-A） */
	UFUNCTION(BlueprintPure, Category = "Enemy Combat Director|Squad")
	bool CanClaimFlushGrenade(const AActor* BotActor, float RequiredNoLOSSec = 1.4f) const;

	/** 原子占用小队反掩体驱赶手雷全局冷却（D4-A） */
	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|Squad")
	bool TryClaimFlushGrenade(AActor* BotActor, float GlobalCooldownSec = -1.0f);

	/** 投雷前摇或顶空检测失败时退还本次手雷冷却占用 */
	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|Squad")
	void RefundFlushGrenadeClaim(AActor* BotActor);

	/** 查询全局驱赶手雷剩余冷却秒数 */
	UFUNCTION(BlueprintPure, Category = "Enemy Combat Director|Squad")
	float GetFlushGrenadeCooldownRemaining() const;

	/** 查询母体是否允许继续召唤无人机（D5-A：独立配额，默认每母体 <=2、全场 <=4） */
	UFUNCTION(BlueprintPure, Category = "Enemy Combat Director|Summon")
	bool CanSummonDrone(const AActor* MotherActor, int32 MaxPerMother = -1, int32 MaxGlobal = -1) const;

	/** 注册母体召唤出来的无人机，供配额统计与母体死亡联动自爆（D5-A） */
	UFUNCTION(BlueprintCallable, Category = "Enemy Combat Director|Summon")
	void RegisterSummonedDrone(AActor* MotherActor, AActor* DroneActor);

	/** 查询活跃召唤无人机数（MotherActor 为空时返回全场总数） */
	UFUNCTION(BlueprintPure, Category = "Enemy Combat Director|Summon")
	int32 GetActiveSummonedDroneCount(const AActor* MotherActor = nullptr) const;

protected:
	/** 清理已销毁的 Actor 或持有超时的活动令牌 */
	void CleanStaleTokens();

	/** 清理失效或过期的战术点预订 */
	void CleanStaleReservations();

	/** 清理已销毁/死亡的召唤无人机记录 */
	void CleanStaleSummonedDrones() const;

	/** 按节流周期刷新小队 Anchor / Flanker / Sniper 角色分工 */
	void RefreshSquadRolesIfNeeded();

	/** 判断指定 Actor 是否处于玩家主摄像机视野内 */
	bool IsActorInPlayerView(const AActor* TargetActor, const APlayerCameraManager* CamMgr) const;

	/** 统计指定类型的当前有效持有数 */
	int32 CountActiveTokensOfType(EEnemyTokenType TokenType) const;

private:
	UPROPERTY()
	TArray<FEnemyTokenRecord> ActiveTokens;

	/** 记录每只 Bot 上一次触发低频 EQS 战术查询的世界时间戳（使用弱指针自动防死怪泄漏） */
	TMap<TWeakObjectPtr<AActor>, float> EQSLastQueryTimeMap;

	/** 持久化记录每只 Bot 开始丢失目标视线的时间戳（跨 StateTree 切换不重置） */
	TMap<TWeakObjectPtr<AActor>, float> BotNoLOSStartTimeMap;

	/** 无人机 8 扇区头顶方位槽占用表 */
	UPROPERTY()
	TArray<FDroneOverheadSlotRecord> ActiveDroneSlots;

	/** 反掩体抢位帧预算门控（每帧最多 1 只无人机重采样） */
	uint64 LastDroneFlushFrame = 0;

	/** 地面 Bot 掩体/狙击高台战术点预订表（防扎堆） */
	UPROPERTY()
	TArray<FTacticalSpotReservation> ActiveTacticalReservations;

	/** 已触发过首次发现目标 Bark 的 Bot 集合 */
	TSet<TWeakObjectPtr<AActor>> SpottedNotifiedBots;

	/** Phase 3: 小队共享感知、角色分工、手雷协调与召唤追踪 */
	TMap<TWeakObjectPtr<AActor>, float> BotLastLOSTimeMap;
	TMap<TWeakObjectPtr<AActor>, float> BotCombatEnterTimeMap;
	TMap<TWeakObjectPtr<AActor>, EBotSquadRole> AssignedSquadRoles;
	TWeakObjectPtr<AActor> CurrentAnchorBot;
	TWeakObjectPtr<AActor> LastSeenTargetActor;
	FVector LastKnownPlayerPos = FVector::ZeroVector;
	FVector LastKnownPlayerForward = FVector::ForwardVector;
	double LastPlayerSightingTimeSec = -100.0;
	double SquadNoLOSStartTimeSec = -1.0;
	double LastRoleRefreshTimeSec = -10.0;
	double LastLKPVLogTimeSec = -10.0;

	double LastFlushGrenadeTimeSec = -100.0;
	double PendingGrenadeClaimTimeSec = -100.0;
	TWeakObjectPtr<AActor> LastGrenadeThrower;

	UPROPERTY()
	mutable TArray<FSummonedDroneRecord> SummonedDrones;

	// 运行时配置缓存（初始化时从 UEnemyCombatSettings 读取）
	int32 MaxMeleeTokens = 2;
	int32 MaxRangedTokens = 3;
	int32 MaxSwarmLeapTokens = 3;
	float SwarmLeapStaggerSeconds = 0.30f;
	double LastSwarmLeapGrantTime = -10.0;
	bool bEnableTokenTimeout = true;
	float TokenTimeoutDuration = 6.0f;
	EEnemyPreemptionStrategy PreemptionStrategy = EEnemyPreemptionStrategy::LongestHeld;
	float PlayerViewHalfAngleDeg = 45.0f;
	float BarkGlobalCooldownSeconds = 3.5f;
	float TacticalSpotReservationRadiusCm = 500.0f;
	float TacticalSpotReservationDurationSec = 4.0f;
	float FlushGrenadeGlobalCooldownSec = 6.0f;
	float SquadNoLOSGrenadeThresholdSec = 1.4f;
	int32 MaxSummonedDronesPerMother = 2;
	int32 MaxSummonedDronesGlobal = 4;
	bool bSelfDestructSummonedDronesOnMotherDeath = false;
	double LastGlobalBarkTimeSec = -10.0;
};
