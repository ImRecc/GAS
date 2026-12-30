#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "AbilitySystemInterface.h"
#include "GameplayEffectTypes.h"
#include "Kismet/KismetMathLibrary.h"
#include "DoomBaseCharacter.generated.h"

class UAbilitySystemComponent;
class UBotTacticalProfile;
class UCameraComponent;
class UCameraShakeBase;
class UDoomAttributeSet;
class UGameplayAbility;
class UNavigationQueryFilter;
class UNiagaraComponent;
class UStaticMeshComponent;
class URainNightProfileData;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCharacterDiedSignature, AActor*, DeadActor, AActor*, KillerActor);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnPlayerHealthChangedSignature, float, CurrentHealth, float, MaxHealth, float, DeltaHealth);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnPlayerDashChangedSignature, int32, CurrentDash, int32, MaxDash, float, RechargePercent);

/**
 * 具有 GAS 架构与 Doom 风格机动核心的角色基类
 */
UCLASS()
class GAS_API ADoomBaseCharacter : public ACharacter, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	ADoomBaseCharacter();

	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;

	/** 默认攻击卡带技能（进入游戏时自动赋予 ASC） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Grunt")
	TSubclassOf<UGameplayAbility> DefaultAttackAbility;


	/** 死亡花瓣状散落掉落物配置列表 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Grunt")
	TArray<TSubclassOf<AActor>> LootDrops;

	/** 角色是否已经处于死亡状态（用于死怪核心保龄球碰撞连杀与逻辑门锁） */
	UPROPERTY(VisibleAnywhere, BlueprintReadWrite, Category = "Combat|Grunt")
	bool bIsDead = false;

	// =========================================================================
	// Phase 3 战术角色配置与射后缩掩体窗口
	// =========================================================================

	/** 数据驱动战术角色配置资产（替代硬编码 "DA_Moveset_Turret" / "DA_Moveset_Sniper"） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI|Tactical")
	TObjectPtr<UBotTacticalProfile> TacticalProfile = nullptr;

	/** 是否为母体召唤的无人机（D5-A：独立计数、不掉落、不计入波次、母体死自爆） */
	UPROPERTY(Transient, BlueprintReadWrite, Category = "AI|Tactical")
	bool bIsSummonedMinion = false;

	UFUNCTION(BlueprintPure, Category = "AI|Tactical")
	UBotTacticalProfile* GetTacticalProfile() const { return TacticalProfile; }

	UFUNCTION(BlueprintPure, Category = "AI|Tactical")
	bool IsSummonedMinion() const { return bIsSummonedMinion; }

	/** 开启狙击手射后强制缩掩体窗口（挂载 State.Enemy.PostShotCover 定时松散标签） */
	UFUNCTION(BlueprintCallable, Category = "AI|Tactical")
	void StartPostShotCoverWindow(float DurationSeconds);

	/** 立即结束射后缩掩体窗口并移除标签 */
	UFUNCTION(BlueprintCallable, Category = "AI|Tactical")
	void ClearPostShotCoverWindow();

	/** 查询当前是否处于射后缩掩体窗口内 */
	UFUNCTION(BlueprintPure, Category = "AI|Tactical")
	bool IsInPostShotCoverWindow() const;

	// =========================================================================
	// 累计躯干伤害打断蓄力（韧性/打断阈值暴露给蓝图按兵种配置）
	// =========================================================================

	/** 蓄力/受保护招式期间，累计多少非弱点躯干伤害强制触发打断与硬直（<=0 禁用） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Poise", meta = (ClampMin = "0.0"))
	float ChargeInterruptDamageThreshold = 45.0f;

	/** 累计打断伤害的滑窗时长（秒）；超过此间隔未再受击则清零累计 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Poise", meta = (ClampMin = "0.1"))
	float ChargeInterruptDamageWindowSec = 2.5f;

	/** 可被累计伤害打断的技能标签（留空且 !bChargeInterruptAnyAttackAbility 时默认匹配 Ability.Enemy.Attack.ChargeBeam） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Poise")
	FGameplayTagContainer ChargeInterruptAbilityTags;

	/** 是否对任意带有 State.Enemy.Attacking 的进攻招式生效（默认 false：仅对蓄力招式生效） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Poise")
	bool bChargeInterruptAnyAttackAbility = false;

	/** 当前是否正在执行可被累计躯干伤害打断的蓄力技能 */
	UFUNCTION(BlueprintPure, Category = "Combat|Poise")
	bool IsRunningChargeInterruptibleAbility() const;

	/** 累计非弱点躯干伤害；达到阈值时自动清零并返回 true（供伤害管线派发 Event.Hit.Weakspot 打断蓄力） */
	UFUNCTION(BlueprintCallable, Category = "Combat|Poise")
	bool AccumulateChargeInterruptDamage(float DamageAmount, AActor* InstigatorActor = nullptr);

	/** 手动清零蓄力累计打断伤害（硬直/死亡/蓄力结束时调用） */
	UFUNCTION(BlueprintCallable, Category = "Combat|Poise")
	void ResetChargeInterruptDamage();

	/** 读取当前蓄力累计打断伤害（供调试与 HUD/GameplayDebugger 观测） */
	UFUNCTION(BlueprintPure, Category = "Combat|Poise")
	float GetAccumulatedChargeInterruptDamage() const { return AccumulatedChargeInterruptDamage; }

	/** 获取当前冲刺充能进度百分比（0.0 ~ 1.0），冲刺槽满时返回 1.0 */
	UFUNCTION(BlueprintPure, Category = "GAS|Dash")
	float GetDashRechargePercent() const;

	/** 手动重置/恢复冲刺充能计时器（例如吃电池时调用，可选） */
	UFUNCTION(BlueprintCallable, Category = "GAS|Dash")
	void ResetDashRechargeTimer();

	/** 执行无空中摩擦的抛物线起跳（用于 AI 跨高低差跳跃或 3D 跳砸，落地或超时自动恢复原移动参数） */
	UFUNCTION(BlueprintCallable, Category = "GAS|Movement")
	void ExecuteBallisticArcLaunch(FVector LaunchVelocity, float ExpectedDurationSeconds = 0.8f);

	/** 在闭式抛物线求解前临时覆写重力倍率（如 1.6g 干脆跳帮弧线），结束后由 RestoreBallisticMovementParams 统一复原 */
	UFUNCTION(BlueprintCallable, Category = "GAS|Movement")
	void BeginBallisticGravityOverride(float NewGravityScale);

	/** 恢复抛物线起跳前保存的空中阻尼、摩擦与重力参数 */
	UFUNCTION(BlueprintCallable, Category = "GAS|Movement")
	void RestoreBallisticMovementParams();

	/** 查询最近一次着陆的世界时间戳（秒），用于避免 SmartNavLink 与 Landed() 重复播落地音 */
	UFUNCTION(BlueprintPure, Category = "GAS|Movement")
	double GetLastLandedWorldTime() const { return LastLandedWorldTime; }

	/** 查询当前是否正处于无摩擦抛物线跃迁中（供 AI 禁空开火锁校验） */
	UFUNCTION(BlueprintPure, Category = "GAS|Movement")
	bool IsInBallisticArc() const { return bIsInBallisticArc; }

	// =========================================================================
	// AI 寻路过滤器与动量助跑配置（Ground Bots）
	// =========================================================================

	/** 该兵种默认的寻路代价过滤器（Possess / BeginPlay 时自动写入 AIController::DefaultNavigationFilterClass） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI|Navigation")
	TSubclassOf<UNavigationQueryFilter> BotNavFilterClass;

	/** 是否为地面 Bot 开启加速度寻路与收窄末段制动距离，支撑全速冲过 SmartNavLink 助跑起跳 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI|Navigation")
	bool bEnableRunningLeapNavigation = true;

	/** 开启加速度寻路时的固定末段制动距离（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AI|Navigation", meta = (ClampMin = "20.0", EditCondition = "bEnableRunningLeapNavigation"))
	float RunningLeapFixedBrakingDistCm = 85.0f;

	/** 将 BotNavFilterClass 与 Running Leap 移动参数应用到当前 AIController / CMC */
	UFUNCTION(BlueprintCallable, Category = "AI|Navigation")
	void ApplyBotNavigationSettings(AController* TargetController = nullptr);

	/** 单格冲刺充能所需时长（秒），默认 1.4s（对齐 Doom Eternal 节奏） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GAS|Dash", meta = (ClampMin = "0.1", UIMin = "0.1"))
	float DashRechargeInterval = 1.4f;

	/** 是否开启按地面移动距离自动触发脚步声（与滑铲/贴墙滑行自动互斥） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GAS|Audio|Footstep")
	bool bEnableAutoFootsteps = true;

	/** 是否仅对玩家控制角色启用自动距离脚步声（默认 false：地面人形 Bot 同样播放脚步，无人机与蜘蛛各自关闭） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GAS|Audio|Footstep")
	bool bAutoFootstepsPlayerOnly = false;

	/** 非玩家 Bot 脚步音量倍率 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GAS|Audio|Footstep", meta = (ClampMin = "0.0", ClampMax = "2.5"))
	float BotFootstepVolumeScale = 0.95f;

	/** 非玩家 Bot 脚步音高倍率（重装 GRIM 可压低至 0.72 突出沉重感） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GAS|Audio|Footstep", meta = (ClampMin = "0.4", ClampMax = "2.0"))
	float BotFootstepPitchScale = 1.0f;

	/** 非玩家 Bot 自动脚步距玩家的最大触发距离（cm，超距跳过省性能与并发槽位） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GAS|Audio|Footstep", meta = (ClampMin = "300.0"))
	float BotFootstepMaxAudibleDistCm = 2200.0f;

	/** 每一步之间的地面移动步幅（厘米）；值越小步频越密 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GAS|Audio|Footstep", meta = (ClampMin = "40.0", UIMin = "80.0", UIMax = "500.0"))
	float FootstepStrideDistanceCm = 240.0f;

	/** 触发自动脚步声的最小水平速度阈值（厘米/秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GAS|Audio|Footstep", meta = (ClampMin = "10.0", UIMin = "40.0", UIMax = "400.0"))
	float MinFootstepSpeedCmPerSec = 110.0f;

	/** 落地后短暂静音脚步声时长（秒），避免与 Land 重落地音叠响 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GAS|Audio|Footstep", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float PostLandFootstepMuteSeconds = 0.40f;

	/** 冲刺充能完成一格时的蓝图回调事件（可用于播放音效或轻微 UI 脉冲） */
	UFUNCTION(BlueprintImplementableEvent, Category = "GAS|Dash")
	void OnDashChargeRecharged(float NewDashCount);

	/**
	 * 当角色生命值归零死亡时的统一广播事件（带杀手 Instigator 引用）
	 * 任何子蓝图（玩家或敌人）直接在事件图表中搜索 "OnCharacterDeath" 即可使用！
	 */
	UFUNCTION(BlueprintImplementableEvent, Category = "GAS|Combat", meta = (DisplayName = "OnCharacterDeath"))
	void OnCharacterDeath(AActor* KillerActor);

	/** 供关卡波次管理器/外部系统绑定的角色死亡多播委托 */
	UPROPERTY(BlueprintAssignable, Category = "GAS|Combat")
	FOnCharacterDiedSignature OnCharacterDied;

	/** 玩家血量/最大血量变化多播委托（供 HUD 与受击屏效订阅） */
	UPROPERTY(BlueprintAssignable, Category = "GAS|UI")
	FOnPlayerHealthChangedSignature OnPlayerHealthChanged;

	/** 玩家冲刺次数/上限变化多播委托（供 HUD 订阅） */
	UPROPERTY(BlueprintAssignable, Category = "GAS|UI")
	FOnPlayerDashChangedSignature OnPlayerDashChanged;

	/** 清理玩家软重生时的瞬态镜头/受击倾斜/FOV定时器/重力与弹道参数 */
	UFUNCTION(BlueprintCallable, Category = "GAS|Combat")
	void ResetTransientPlayerFeedback();

	/** 主动向 HUD 广播一次当前血量与冲刺属性（用于控制器延迟初始化同步） */
	UFUNCTION(BlueprintCallable, Category = "GAS|UI")
	void BroadcastCurrentHUDAttributes();

	// =========================================================================
	// 雨夜氛围特效（受光浮尘小方块 + 纯材质同心相机雨幕，仅玩家控制角色生效）
	// =========================================================================

	/** 是否启用赛博霓虹浮尘粒子（基类默认关闭，BP_PlayerCharacter 默认开启） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX|RainNight")
	bool bEnableCyberMotes = false;

	/** 是否启用方案 R1 GPU 空间细雨丝（基类默认关闭，BP_PlayerCharacter 默认开启） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX|RainNight")
	bool bEnableRainStreaks = false;

	/** 是否启用旧版双层同心相机雨幕圆柱（已默认停用止血） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX|RainNight")
	bool bEnableRainCurtain = false;

	/** 集中雨夜配置资产（可像 Material Instance 一样快捷调参） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX|RainNight")
	TObjectPtr<URainNightProfileData> RainNightProfile = nullptr;

	/** 内层雨幕半径 (cm) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX|RainNight|RainCurtain", meta = (ClampMin = "60.0", UIMin = "100.0", UIMax = "400.0"))
	float RainCurtainInnerRadiusCm = 180.0f;

	/** 外层雨幕半径 (cm) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX|RainNight|RainCurtain", meta = (ClampMin = "120.0", UIMin = "200.0", UIMax = "800.0"))
	float RainCurtainOuterRadiusCm = 420.0f;

	/** 雨幕圆柱总高度 (cm) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX|RainNight|RainCurtain", meta = (ClampMin = "200.0", UIMin = "400.0", UIMax = "1500.0"))
	float RainCurtainHeightCm = 750.0f;

	/** 立即同步浮尘开关与双层雨幕显示/尺寸（支持编辑器与运行时动态开关） */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "VFX|RainNight")
	void RefreshAtmosphereVFX();

	// =========================================================================
	// 钩爪程序化第一人称手感桥接（零手 K 动画：手臂弹簧 + 镜头 Roll + FOV 联动）
	// =========================================================================

	UFUNCTION(BlueprintCallable, Category = "GAS|Feedback")
	void TriggerProceduralGrappleImpulse(FVector LocalArmsOffsetImpulseCm, FRotator LocalArmsRotImpulseDeg, float CameraRollImpulseDeg, float ReturnTimeSec = 0.24f);

	UFUNCTION(BlueprintCallable, Category = "GAS|Feedback")
	void SetProceduralCameraRollTarget(float TargetRollDeg, float InterpSpeed = 10.0f);

	UFUNCTION(BlueprintCallable, Category = "GAS|Feedback")
	void RequestTargetFOV(float NewTargetFOV, float InterpSpeed = 10.0f);

	/** 开火/爆发瞬时 FOV 微脉冲（自动尊重霰弹副模式/钩爪 FOV 状态） */
	UFUNCTION(BlueprintCallable, Category = "GAS|Feedback")
	void TriggerFOVPulse(float DeltaFOVDeg = 2.0f, float HoldTimeSec = 0.045f, float ReturnInterpSpeed = 16.0f);

	/** 受击方向性镜头倾斜 + CS_PlayerHurt 震屏 */
	UFUNCTION(BlueprintCallable, Category = "GAS|Feedback")
	void TriggerDirectionalHurtKick(AActor* DamageCauser, float KickRollDeg = 3.6f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GAS|Feedback|Camera")
	bool bEnableStrafeCameraRoll = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GAS|Feedback|Camera", meta = (ClampMin = "0.0", ClampMax = "6.0"))
	float MaxStrafeRollDeg = 2.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GAS|Feedback|Camera", meta = (ClampMin = "1.0", ClampMax = "3.0"))
	float DashRollMultiplier = 1.9f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GAS|Feedback|Camera", meta = (ClampMin = "1.0"))
	float StrafeRollInterpSpeed = 9.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GAS|Feedback|Camera")
	TSubclassOf<UCameraShakeBase> PlayerHurtCameraShakeClass;

	UFUNCTION(BlueprintPure, Category = "GAS|Feedback")
	UCameraComponent* GetFirstPersonCameraComponent() const;

	UFUNCTION(BlueprintPure, Category = "GAS|Feedback")
	USkeletalMeshComponent* GetFirstPersonArmsMeshComponent() const;

protected:
	virtual void PossessedBy(AController* NewController) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaTime) override;
	virtual void Landed(const FHitResult& Hit) override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VFX|RainNight")
	TObjectPtr<UNiagaraComponent> CyberMotesVFX;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VFX|RainNight")
	TObjectPtr<UNiagaraComponent> RainStreaksVFX;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VFX|RainNight")
	TObjectPtr<UStaticMeshComponent> RainCurtainInnerMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VFX|RainNight")
	TObjectPtr<UStaticMeshComponent> RainCurtainOuterMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "GAS")
	UAbilitySystemComponent* AbilitySystemComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "GAS")
	UDoomAttributeSet* Attributes;

	/** 冲刺序列充能定时器句柄 */
	FTimerHandle DashRechargeTimerHandle;

	/** 幂等绑定 ASC 属性变化委托（供冲刺充能与 HUD 事件推送共用） */
	void BindHUDAttributeDelegates();

	/** 监听 Health / MaxHealth 属性变化的内部回调 */
	void OnHealthChanged(const FOnAttributeChangeData& Data);
	void OnMaxHealthChanged(const FOnAttributeChangeData& Data);

	/** 监听 DashCount / MaxDashCount 属性变化的内部回调 */
	void OnDashCountChanged(const FOnAttributeChangeData& Data);
	void OnMaxDashCountChanged(const FOnAttributeChangeData& Data);

	/** 充能周期到达的处理函数 */
	void HandleDashRechargeTick();

	/** 抛物线起跳期间暂存原始空中制动与重力参数，防止 AI 空中无输入时减速跌落 */
	bool bIsInBallisticArc = false;
	float SavedBrakingDecelFalling = 0.0f;
	float SavedFallingLateralFriction = 0.0f;
	float SavedGravityScale = 1.0f;
	bool bHasSavedGravityScale = false;
	FTimerHandle BallisticArcRestoreTimerHandle;

	/** 自动脚步累计移动距离（厘米） */
	float AccumulatedFootstepDistanceCm = 0.0f;
	double LastLandedWorldTime = -10.0;

	/** 蓄力累计躯干打断伤害与最近一次受击时间戳 */
	float AccumulatedChargeInterruptDamage = 0.0f;
	double LastChargeInterruptDamageTime = -100.0;

	/** 射后强制缩掩体定时器句柄（Phase 3 狙击 4 拍节奏） */
	FTimerHandle PostShotCoverTimerHandle;

	/** 钩爪程序化第一人称手臂/镜头弹簧状态 */
	void EnsureProceduralFPCaches();

	mutable TWeakObjectPtr<UCameraComponent> CachedFPCamera;
	mutable TWeakObjectPtr<USkeletalMeshComponent> CachedFPArmsMesh;
	bool bHasCachedArmsBaseTransform = false;
	FVector CachedArmsBaseRelLoc = FVector::ZeroVector;
	FRotator CachedArmsBaseRelRot = FRotator::ZeroRotator;
	bool bHasCachedCameraBaseRoll = false;
	float CachedCameraBaseRelRoll = 0.0f;

	bool bGrappleProceduralActive = false;
	FVector GrappleArmsOffsetLoc = FVector::ZeroVector;
	FVector GrappleArmsOffsetRotVec = FVector::ZeroVector; // X=Pitch, Y=Yaw, Z=Roll
	FVectorSpringState GrappleArmsLocSpring;
	FVectorSpringState GrappleArmsRotSpring;
	float GrappleArmsReturnTimeSec = 0.24f;
	float CurrentProceduralCameraRollDeg = 0.0f;
	float TargetProceduralCameraRollDeg = 0.0f;
	float CameraRollInterpSpeed = 10.0f;
	float CurrentStrafeRollDeg = 0.0f;
	float CurrentHurtRollDeg = 0.0f;
	float SavedBaseFOVForPulse = 90.0f;
	FTimerHandle FOVPulseRestoreTimerHandle;
};
