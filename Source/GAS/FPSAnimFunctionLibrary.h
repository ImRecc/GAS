// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Kismet/KismetMathLibrary.h"
#include "GameplayEffectTypes.h"
#include "GameplayAbilitySpecHandle.h"
#include "EnemyMovesetData.h"
#include "FPSAnimFunctionLibrary.generated.h"

class ACharacter;
class UAnimMontage;
class UGameplayEffect;
class UGameplayAbility;
class UAbilitySystemComponent;

/**
 * 道具/武器在 4 格轮盘中的分类枚举 (0:上, 1:右, 2:下, 3:左)
 */
UENUM(BlueprintType)
enum class E_PropCategory : uint8
{
	Weapon = 0       UMETA(DisplayName = "武器 / Weapon"),
	Special = 1      UMETA(DisplayName = "特殊装备 / Special"),
	Gadget = 2       UMETA(DisplayName = "道具 / Gadget"),
	MeleeSidearm = 3 UMETA(DisplayName = "近战副武器 / Melee & Sidearm")
};

/**
 * FPS 第一人称动画、物理计算与战斗辅助函数库
 */
UCLASS()
class GAS_API UFPSAnimFunctionLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
#pragma region Arms & Recoil
	// ============================================================================
	// 1. 手臂与后坐力物理系统 (Arms & Recoil)
	// ============================================================================

	/**
	 * 武器后坐力 2.0 独立物理二阶弹簧解算器 (人话物理参数版)
	 * 采用闭式控制论公式由 ReturnTimeSec 与 Bounciness 自动反算刚度与初速度
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|Recoil|V2", meta = (DisplayName = "CFLF_SolveRecoilSpringV2", Keywords = "Recoil Spring V2 Human CFLF", ReturnTimeSec = "0.18", Bounciness = "0.25"))
	static void CFLF_SolveRecoilSpringV2(
		bool bTriggerRecoil,
		float KickBackCm,
		float KickUpDeg,
		float KickSideDeg,
		float ReturnTimeSec,
		float Bounciness,
		float DeltaTime,
		const FRotator& CurrentRecoilRot,
		const FVector& CurrentRecoilTrans,
		UPARAM(ref) FVectorSpringState& RecoilRotSpringState,
		UPARAM(ref) FVectorSpringState& RecoilTransSpringState,
		FRotator& OutRecoilRot,
		FVector& OutRecoilTrans
	);

	/**
	 * 手部物理摇晃 2.0 独立解算器 (人话物理参数版)
	 * 整合转头滞后、移动惯性、跳跃下落、落地重锤与 8 字形步态，由 FollowTimeSec 与 SwayBounciness 驱动
	 * 落地冲击采用独立的 LandingSpringState 按 LandingReturnTimeSec 解算，最后叠加输出
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|HandSway|V2", meta = (DisplayName = "CFLF_SolveHandSwayV2", Keywords = "HandSway Spring V2 Human CFLF", LookMaxYawDeg = "5.6", LookMaxPitchDeg = "4.4", StrafeTiltDeg = "2.0", LandingDropCm = "4.5", LandingReturnTimeSec = "0.25", BobAmplitudeCm = "0.66", StepsPerSecond = "1.5", FollowTimeSec = "0.85", SwayBounciness = "0.0"))
	static void CFLF_SolveHandSwayV2(
		float LookMaxYawDeg,
		float LookMaxPitchDeg,
		float StrafeTiltDeg,
		float LandingDropCm,
		float LandingReturnTimeSec,
		float BobAmplitudeCm,
		float StepsPerSecond,
		float FollowTimeSec,
		float SwayBounciness,
		const FRotator& CurrentAimRot,
		UPARAM(ref) FRotator& LastAimRot,
		const FVector& CurrentLocalVel,
		UPARAM(ref) FVector& LastLocalVel,
		float InWalkPhase,
		bool bIsFalling,
		float DeltaTime,
		const FRotator& CurrentSwayRot,
		const FVector& CurrentSwayTrans,
		UPARAM(ref) FVectorSpringState& SwayRotSpringState,
		UPARAM(ref) FVectorSpringState& SwayTransSpringState,
		UPARAM(ref) FVectorSpringState& LandingSpringState,
		UPARAM(ref) FVector& CurrentLandOffset,
		float& OutWalkPhase,
		FRotator& OutSwayRot,
		FVector& OutSwayTrans,
		bool& bOutFootstepTrigger
	);

	// --- 1.0 废弃函数保留兼容（供老资产过渡使用，新逻辑切勿调用） ---

	/**
	 * 计算视角转动拖拽手部滞后目标（CFLF_calLookDragTarget）
	 */
	UFUNCTION(BlueprintPure, Category = "FPS|HandSway|Legacy", meta = (DisplayName = "CFLF_calLookDragTarget", Keywords = "HandSway LookDrag Target CFLF", LookSwayStrength = "1.0", MaxAngularSpeed = "720.0", DeprecatedFunction, DeprecationMessage = "1.0 已废弃，请迁移至 2.0 聚合函数 CFLF_SolveHandSwayV2"))
	static void CFLF_calLookDragTarget(
		const FRotator& CurrentAimRot,
		const FRotator& LastAimRot,
		float DeltaTime,
		float LookSwayStrength,
		float MaxAngularSpeed,
		FRotator& OutLookRot,
		FVector& OutLookTrans
	);

	/**
	 * 计算角色移动与起伏冲量目标（CFLF_calMoveImpulseTarget）
	 */
	UFUNCTION(BlueprintPure, Category = "FPS|HandSway|Legacy", meta = (DisplayName = "CFLF_calMoveImpulseTarget", Keywords = "HandSway MoveImpulse Target CFLF", SideSwayStrength = "1.0", DeprecatedFunction, DeprecationMessage = "1.0 已废弃，请迁移至 2.0 聚合函数 CFLF_SolveHandSwayV2"))
	static void CFLF_calMoveImpulseTarget(
		const FVector& CurrentLocalVel,
		const FVector& LastLocalVel,
		float DeltaTime,
		float SideSwayStrength,
		bool bIsFalling,
		FRotator& OutImpulseRot,
		FVector& OutImpulseTrans
	);

	/**
	 * 计算跑动步态呼吸与8字形起伏目标（CFLF_calWalkBobbingTarget）
	 */
	UFUNCTION(BlueprintPure, Category = "FPS|HandSway|Legacy", meta = (DisplayName = "CFLF_calWalkBobbingTarget", Keywords = "HandSway WalkBobbing Target CFLF", MaxWalkSpeed = "600.0", StepFrequency = "9.5", BobStrength = "1.0", DeprecatedFunction, DeprecationMessage = "1.0 已废弃，请迁移至 2.0 聚合函数 CFLF_SolveHandSwayV2"))
	static void CFLF_calWalkBobbingTarget(
		float InWalkPhase,
		const FVector& LocalVelocity,
		float DeltaTime,
		bool bIsMovingOnGround,
		float MaxWalkSpeed,
		float StepFrequency,
		float BobStrength,
		float& OutWalkPhase,
		FRotator& OutBobRot,
		FVector& OutBobTrans,
		bool& bOutFootstepTrigger
	);

	/**
	 * 二阶欠阻尼弹簧解算器（CFLF_solveDualSpringSway）
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|HandSway|Legacy", meta = (DisplayName = "CFLF_solveDualSpringSway", Keywords = "HandSway Solve Spring Dual CFLF", ADSAlpha = "0.0", Stiffness = "165.0", DampingRatio = "0.6", DeprecatedFunction, DeprecationMessage = "1.0 已废弃，请迁移至 2.0 聚合函数 CFLF_SolveHandSwayV2"))
	static void CFLF_solveDualSpringSway(
		const FRotator& LookRot,
		const FVector& LookTrans,
		const FRotator& ImpulseRot,
		const FVector& ImpulseTrans,
		const FRotator& BobRot,
		const FVector& BobTrans,
		float ADSAlpha,
		const FRotator& CurrentRot,
		const FVector& CurrentTrans,
		UPARAM(ref) FVectorSpringState& RotSpringState,
		UPARAM(ref) FVectorSpringState& TransSpringState,
		float Stiffness,
		float DampingRatio,
		float DeltaTime,
		FRotator& OutTotalRot,
		FVector& OutTotalTrans
	);
#pragma endregion

#pragma region Combat & Abilities
	// ============================================================================
	// 2. 战斗与 GAS 技能 (Combat & Abilities)
	// ============================================================================

	/**
	 * 对目标施加统一伤害（自动兼容 GAS ASC 目标与传统 UE 目标）
	 * @param TargetActor 承受伤害的目标
	 * @param DamageAmount 扣减生命值数额
	 * @param InstigatorActor 伤害施加者
	 * @param DamageGEClass 自定义 GE 类（留空则默认加载 GE_Damage）
	 * @param HitEventTag 可选受击事件标签（如 Event.Hit.Weakspot，有效时通过 SendGameplayEventToActor 触发受击硬直）
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|Combat", meta = (DisplayName = "CFLF_ApplyDamageToTarget", Keywords = "Damage Apply GAS Hurt Hit Event CFLF", DamageAmount = "25.0"))
	static bool CFLF_ApplyDamageToTarget(
		AActor* TargetActor,
		float DamageAmount,
		AActor* InstigatorActor = nullptr,
		TSubclassOf<UGameplayEffect> DamageGEClass = nullptr,
		FGameplayTag HitEventTag = FGameplayTag()
	);

	/**
	 * 动态向目标 Actor 的 ASC 赋予指定的 GAS 技能（卡带热插拔，若已存在则直接返回句柄）
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|Combat", meta = (DisplayName = "CFLF_GiveAbilityToActor", Keywords = "Give Ability GAS Card Grant CFLF"))
	static FGameplayAbilitySpecHandle CFLF_GiveAbilityToActor(
		AActor* TargetActor,
		TSubclassOf<UGameplayAbility> AbilityClass,
		int32 AbilityLevel = 1
	);

	/**
	 * 单节点前方/周围球形范围伤害检测：自动比对 Team.Player 与 Team.Enemy 过滤敌对目标并结算伤害
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|Combat", meta = (DisplayName = "CFLF_SphereDamageHostiles", Keywords = "Sphere Damage Hostile Faction Hurt CFLF", Radius = "110.0", Damage = "15.0", bDrawDebug = "false"))
	static int32 CFLF_SphereDamageHostiles(
		AActor* InstigatorActor,
		FVector SphereCenter,
		float Radius = 110.0f,
		float Damage = 15.0f,
		bool bDrawDebug = false
	);

	/**
	 * 投射物与环境范围爆炸结算（带距离线性衰减、敌对阵营过滤、物理气浪与死怪刚体冲量炸飞）
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|Combat", meta = (DisplayName = "CFLF_ExplodeRadialDamage", Keywords = "Explode Radial Splash Damage Bomb CFLF", Radius = "350.0", BaseDamage = "50.0", MinDamageFraction = "0.3", ImpulseStrength = "1500.0", bDrawDebug = "false"))
	static int32 CFLF_ExplodeRadialDamage(
		AActor* DamageCauser,
		AActor* InstigatorActor,
		FVector ExplodeCenter,
		float Radius = 350.0f,
		float BaseDamage = 50.0f,
		float MinDamageFraction = 0.3f,
		float ImpulseStrength = 1500.0f,
		bool bDrawDebug = false
	);

	/**
	 * 解算玩家逻辑开火起点、摄像机逻辑方向与枪口世界坐标（根治中近距右下视差 + 40cm 短扫掠防穿墙）
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|Combat", meta = (DisplayName = "CFLF_ResolvePlayerFireAimSolution", Keywords = "Aim Fire Logical Origin Muzzle Parallax AntiWall CFLF", MuzzleSocketName = "muzzlePoint", ForwardOffsetCm = "40.0", WallBackoffCm = "5.0", SweepRadiusCm = "6.0"))
	static void CFLF_ResolvePlayerFireAimSolution(
		AActor* PlayerActor,
		USceneComponent* WeaponMesh,
		FName MuzzleSocketName,
		float ForwardOffsetCm,
		float WallBackoffCm,
		float SweepRadiusCm,
		FVector& OutLogicalOrigin,
		FVector& OutLogicalDir,
		FVector& OutMuzzleLocation
	);

	/**
	 * 为弹丸挂接/触发枪口 80ms 视觉收敛组件（不改变碰撞体逻辑轨迹）
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|Combat", meta = (DisplayName = "CFLF_InitProjectileVisualConvergence", Keywords = "Projectile Visual Convergence Muzzle Offset Parallax CFLF", ConvergeDuration = "0.08"))
	static void CFLF_InitProjectileVisualConvergence(
		AActor* ProjectileActor,
		FVector MuzzleWorldLocation,
		float ConvergeDuration = 0.08f
	);

	/**
	 * 控制器后坐力单帧步进解算（带自动回正与玩家压枪防对抗保护）
	 * - 开火时：外部向 TargetRecoilOffset 累加 (RandomYaw, KickPitch)，再由本函数每帧平滑施加上抬与回正。
	 * - 防抢鼠标：当玩家主动下拉鼠标（PlayerLookPitchInput > 0）时，自动抵消等量待回正角。
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|Recoil", meta = (DisplayName = "CFLF_StepSpringRecoil", Keywords = "Recoil Controller Spring Recovery AntiFight CFLF"))
	static void CFLF_StepSpringRecoil(
		UPARAM(ref) FVector2D& CurrentRecoilOffset,
		UPARAM(ref) FVector2D& TargetRecoilOffset,
		float PlayerLookPitchInput,
		float DeltaTime,
		float KickInterpSpeed,
		float RecoverySpeed,
		float& OutDeltaYawInput,
		float& OutDeltaPitchInput
	);
#pragma endregion

#pragma region AI Perception & Stance
	// ============================================================================
	// 3. AI 感知与交战姿态 (AI Perception & Stance)
	// ============================================================================

	/**
	 * 单节点检测视线遮挡与水平对准夹角（用于 AI 射程防抖与精准开火判定）
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|Combat", meta = (DisplayName = "CFLF_CheckAimAndLineOfSight", Keywords = "AI Sight Aim Angle LOS Hysteresis CFLF", MaxAngleDegrees = "15.0"))
	static void CFLF_CheckAimAndLineOfSight(
		AActor* SourceActor,
		AActor* TargetActor,
		float MaxAngleDegrees,
		bool& bHasLineOfSight,
		bool& bIsAimAligned
	);

	/**
	 * 单节点评估敌人战斗姿态迟滞防抖（计算 2D 距离并根据视线与迟滞带判定是保持输出还是迈步追击）
	 */
	UFUNCTION(BlueprintPure, Category = "FPS|Combat|AI", meta = (DisplayName = "CFLF_EvaluateCombatStance", Keywords = "AI Stance Hysteresis Range Distance CFLF"))
	static void CFLF_EvaluateCombatStance(
		const AActor* SourceActor,
		const AActor* TargetActor,
		float EngageRange,
		float DisengageRange,
		bool bCurrentStance,
		bool bHasLineOfSight,
		bool& bNewStance,
		float& OutDistance2D
	);

	/**
	 * 单节点采集敌人对目标的实时战斗态势聚合快照 (CFLF_GetEnemyCombatInfo)
	 * @Purpose 高性能无状态纯函数：聚合 2D 距离、高低差、相对正前方水平夹角、视线遮挡、是否在玩家视野内以及自身血量百分比
	 * @param EnemyActor 怪物自身 Actor
	 * @param TargetActor 攻击目标（通常为玩家）
	 * @param PlayerViewHalfAngleDeg 判定在玩家视野内的视锥半角（度，默认 45°）
	 * @return 战斗态势结构体快照
	 */
	UFUNCTION(BlueprintPure, Category = "FPS|Combat|AI", meta = (DisplayName = "CFLF_GetEnemyCombatInfo", Keywords = "AI Enemy Combat Info Angle Distance LOS View Health CFLF", PlayerViewHalfAngleDeg = "45.0"))
	static FEnemyCombatInfo CFLF_GetEnemyCombatInfo(
		const AActor* EnemyActor,
		const AActor* TargetActor,
		float PlayerViewHalfAngleDeg = 45.0f
	);

	/**
	 * 基于招式配置表与当前战斗态势决策最佳攻击技能 (CFLF_PickBestEnemyMove)
	 * @Purpose 现代敌人战斗底座核心抽签算法：遍历招式配置表，校验距离、夹角、血量比、独立冷却与 ASC 标签状态，按权重加权随机抽选
	 * @param MovesetData 怪物持有的招式配置表资产 (UEnemyMovesetData)
	 * @param CombatInfo 当前帧的战斗态势快照
	 * @param EnemyASC 怪物的 ASC（用于白名单/黑名单标签匹配，可为 nullptr）
	 * @param LastUsedTimeMap 各招式的上次施放时间字典（Key: MoveTag, Value: TimeSeconds）
	 * @param CurrentWorldTime 当前世界时间（秒）
	 * @param OutSelectedMove 输出抽中的招式规则
	 * @return 是否成功匹配到合法招式
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|Combat|AI", meta = (DisplayName = "CFLF_PickBestEnemyMove", Keywords = "AI Pick Best Move Moveset Rule Weight Cooldown Tag CFLF"))
	static bool CFLF_PickBestEnemyMove(
		const UEnemyMovesetData* MovesetData,
		const FEnemyCombatInfo& CombatInfo,
		const UAbilitySystemComponent* EnemyASC,
		const TMap<FGameplayTag, float>& LastUsedTimeMap,
		float CurrentWorldTime,
		FEnemyMoveRule& OutSelectedMove
	);

	/**
	 * 单节点查找指定范围内的最近活体敌对目标 (CFLF_FindNearestHostileTarget)
	 * @Purpose 解锁 Bot vs Bot (BvB) 与多目标动态索敌：遍历活体 Pawn，基于阵营标签比对过滤敌对目标，排除死怪与自身
	 * @param SelfBot 搜索发起者自身 Actor
	 * @param MaxSearchRadius 最大水平搜索半径（厘米，默认 5000cm / 50米）
	 * @param bRequireLineOfSight 是否要求视线畅通（为 true 时进行 ECC_Visibility 射线检测）
	 * @return 最近的活体敌对目标 Actor（未找到返回 nullptr）
	 */
	UFUNCTION(BlueprintPure, Category = "FPS|Combat|AI", meta = (DisplayName = "CFLF_FindNearestHostileTarget", Keywords = "AI Find Nearest Hostile Target Faction Search BvB CFLF", MaxSearchRadius = "5000.0"))
	static AActor* CFLF_FindNearestHostileTarget(
		AActor* SelfBot,
		float MaxSearchRadius = 5000.0f,
		bool bRequireLineOfSight = false
	);

	/**
	 * 闭式物理运动学求解器：计算从起点抛物线跃迁到目标落点所需的初速度与飞行时长
	 * @param Character 角色指针（用于读取重力与保底起点）
	 * @param StartLocation 起跳点（若近乎零向量则自动回退到 Character 当前坐标）
	 * @param TargetLocation 目标落点（若近乎零向量则直接返回 false）
	 * @param MinApexClearanceCm 抛物线最高点至少高出起/终点较大值的净空裕量（默认 135cm）
	 * @param MaxLaunchSpeed 允许的最大合速度上限（<=0 表示不限速；超限时返回 false 并输出限幅速度）
	 * @param OutLaunchVelocity 输出推荐起跳初速度
	 * @param OutFlightTimeSeconds 输出预计滞空时长（秒）
	 * @return 是否成功解算出不超速的抛物线
	 */
	UFUNCTION(BlueprintPure, Category = "FPS|Combat|AI", meta = (DisplayName = "CFLF_CalculateArcLaunchVelocity", Keywords = "AI Jump Arc Trajectory Velocity Ballistic Launch CFLF", MinApexClearanceCm = "135.0", MaxLaunchSpeed = "2600.0"))
	static bool CFLF_CalculateArcLaunchVelocity(
		const ACharacter* Character,
		FVector StartLocation,
		FVector TargetLocation,
		float MinApexClearanceCm,
		float MaxLaunchSpeed,
		FVector& OutLaunchVelocity,
		float& OutFlightTimeSeconds
	);

	/**
	 * 立即驱动角色按抛物线无空中摩擦跃迁至指定目标位置（供 NavLink 跳跃与精英跨层跳砸共用）
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|Combat|AI", meta = (DisplayName = "CFLF_LaunchCharacterArcToLocation", Keywords = "AI Jump Arc Launch Character Ballistic CFLF", MinApexClearanceCm = "135.0", MaxLaunchSpeed = "2600.0", bFaceTargetYaw = "true", bDrawDebugArc = "false"))
	static bool CFLF_LaunchCharacterArcToLocation(
		ACharacter* Character,
		FVector TargetLocation,
		float MinApexClearanceCm,
		float MaxLaunchSpeed,
		bool bFaceTargetYaw,
		bool bDrawDebugArc,
		FVector& OutLaunchVelocity,
		float& OutFlightTimeSeconds
	);

	/**
	 * 统一追击分流：若 Pawn 挂载 UDroneFlightComponent 则走 3D 飞行追击，否则走地面 AI MoveToActor
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|Combat|AI", meta = (DisplayName = "CFLF_MoveBotToTargetOrFlight", Keywords = "AI Chase MoveTo Drone Flight CFLF"))
	static void CFLF_MoveBotToTargetOrFlight(
		class AAIController* AIController,
		AActor* TargetActor,
		float AcceptanceRadius = 150.0f
	);

	/**
	 * 查询 Bot 是否处于滞空下落或抛物线跃迁状态（飞行无人机 MOVE_Flying 不受影响）
	 */
	UFUNCTION(BlueprintPure, Category = "FPS|Combat|AI", meta = (DisplayName = "CFLF_IsBotAirborneOrLaunching", Keywords = "AI Airborne Falling Ballistic Arc Lock CFLF"))
	static bool CFLF_IsBotAirborneOrLaunching(const AActor* BotActor);

	/**
	 * 无令牌警戒期轻量侧移走位：保持朝向目标，在 NavMesh 上做小幅左右横移避免原地发呆
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|Combat|AI", meta = (DisplayName = "CFLF_StepTokenGuardStrafe", Keywords = "AI Token Guard Strafe Idle Move CFLF", StrafeDistanceCm = "220.0", CooldownSeconds = "1.4"))
	static bool CFLF_StepTokenGuardStrafe(
		class AAIController* AIController,
		AActor* TargetActor,
		float StrafeDistanceCm = 220.0f,
		float CooldownSeconds = 1.4f,
		bool bAllowWhileAttacking = false
	);

	/**
	 * 高速弹丸水平提前量瞄准解算（忽略玩家起跳剧烈 Z 速度，避免子弹射向天空）
	 */
	UFUNCTION(BlueprintPure, Category = "FPS|Combat|AI", meta = (DisplayName = "CFLF_ComputeLeadAimLocation", Keywords = "AI Lead Aim Prediction Projectile Speed CFLF", ProjectileSpeed = "3400.0", LeadFactor = "0.72", MaxLeadTimeSec = "0.45"))
	static FVector CFLF_ComputeLeadAimLocation(
		FVector MuzzleLoc,
		const AActor* TargetActor,
		float ProjectileSpeed = 3400.0f,
		float LeadFactor = 0.72f,
		float MaxLeadTimeSec = 0.45f
	);

	/**
	 * 空中踩怪弹反击退：安全区分地面 Character (LaunchCharacter) 与浮空单位 (阻尼速度脉冲)，跳过已死亡目标
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|Combat|AI", meta = (DisplayName = "CFLF_ApplyKickBounceKnockback", Keywords = "Kick Bounce Knockback Stagger CFLF", HorizontalSpeed = "480.0", VerticalZ = "160.0"))
	static bool CFLF_ApplyKickBounceKnockback(
		AActor* VictimActor,
		AActor* InstigatorActor,
		float HorizontalSpeed = 480.0f,
		float VerticalZ = 160.0f
	);

	/**
	 * 玩家击杀触发死亡连锁殉爆：仅当 KillerActor != DeadBotActor 且为玩家阵营时引爆，使爆炸归属玩家从而炸伤周围敌怪
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|Combat|AI", meta = (DisplayName = "CFLF_TriggerPlayerKillChainExplosion", Keywords = "Spider Kill Chain Explosion Kamikaze CFLF", Radius = "280.0", BaseDamage = "35.0", ImpulseStrength = "1100.0"))
	static int32 CFLF_TriggerPlayerKillChainExplosion(
		AActor* DeadBotActor,
		AActor* KillerActor,
		float Radius = 280.0f,
		float BaseDamage = 35.0f,
		float ImpulseStrength = 1100.0f
	);

	/** 定向停止指定技能蒙太奇（优先走 EnemyRigDriver，兼容普通 Character Mesh，绝不无参停播误杀死亡/硬直） */
	UFUNCTION(BlueprintCallable, Category = "FPS|Combat|AI", meta = (DisplayName = "CFLF_StopMontageIfPlaying"))
	static void CFLF_StopMontageIfPlaying(AActor* BotActor, UAnimMontage* Montage, float BlendOutTime = 0.15f);

	/**
	 * 平滑将模型局部姿态对齐到当前地面法线坡度（仅倾斜 Mesh 组件，保持胶囊体垂直）
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|Combat|AI", meta = (DisplayName = "CFLF_AlignMeshToFloorSlope", Keywords = "Spider Slope Align Mesh Floor Normal CFLF", InterpSpeed = "10.0", MaxTiltDeg = "35.0", BaseYawOffset = "-90.0"))
	static void CFLF_AlignMeshToFloorSlope(
		ACharacter* Character,
		USceneComponent* MeshToTilt,
		float DeltaTime,
		float InterpSpeed = 10.0f,
		float MaxTiltDeg = 35.0f,
		float BaseYawOffset = -90.0f
	);

	/**
	 * Stage 4 通用 C++ Utility AI 战术意图评分器（避开 UE-384337 与实验性 Consideration）
	 * 支持：GRIM 双态架设/撤架、Wraith 狙击风筝迟滞（<950 / >=1250 cm）、墙角腰射与通用兵种评分。
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|Combat|AI", meta = (DisplayName = "CFLF_EvaluateBotTacticalIntent", Keywords = "AI Utility Intent Score GRIM Wraith Tactical CFLF"))
	static void CFLF_EvaluateBotTacticalIntent(
		AActor* BotActor,
		AActor* TargetActor,
		const FEnemyCombatInfo& CombatInfo,
		const UEnemyMovesetData* MovesetData,
		EEnemyMoveStyle MoveStyle,
		const TMap<FGameplayTag, float>& LastUsedTimeMap,
		float CurrentWorldTime,
		float NoLOSDurationSeconds,
		bool bIsDualStanceTurret,
		bool bIsKitingSniper,
		EEnemyTacticalIntent& OutIntent,
		float& OutBestScore,
		bool& bOutShouldCancelChargeBeam
	);

	/**
	 * Stage 4 战术意图执行桥接（返回 true 表示已接管执行，false 时由调用方走常规 MoveStyle）
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|Combat|AI", meta = (DisplayName = "CFLF_ExecuteBotTacticalIntent", Keywords = "AI Utility Intent Execute GRIM Wraith Kite Retreat CFLF"))
	static bool CFLF_ExecuteBotTacticalIntent(
		class AAIController* AIController,
		AActor* TargetActor,
		EEnemyTacticalIntent Intent,
		class UEnvQuery* SniperPerchQuery = nullptr,
		class UEnvQuery* SniperRetreatQuery = nullptr,
		bool bIsKitingSniper = false
	);

	/** Phase 3: 读取 Bot 的 UBotTacticalProfile DataAsset（无则返回 nullptr） */
	UFUNCTION(BlueprintPure, Category = "FPS|Combat|AI", meta = (DisplayName = "CFLF_GetBotTacticalProfile", Keywords = "AI Tactical Profile DataAsset CFLF"))
	static class UBotTacticalProfile* CFLF_GetBotTacticalProfile(const AActor* BotActor);

	/** Phase 3: 狙击手等开火后触发强制缩回掩体窗口（读取 Profile 的 PostShotCoverDurationMin/Max） */
	UFUNCTION(BlueprintCallable, Category = "FPS|Combat|AI", meta = (DisplayName = "CFLF_NotifyBotPostShotCover", Keywords = "AI Sniper PostShot Cover Retreat CFLF"))
	static void CFLF_NotifyBotPostShotCover(AActor* BotActor);

	/** Phase 3: 门控 ST_Enemy_Arena Positioning -> Attack 过渡条件（避免必选掩体/撤退/投雷/召唤被 0.85s 强行拽走） */
	UFUNCTION(BlueprintPure, Category = "FPS|Combat|AI", meta = (DisplayName = "CFLF_CanBotAttemptAttack", Keywords = "AI Can Attempt Attack Gate StateTree CFLF"))
	static bool CFLF_CanBotAttemptAttack(
		AActor* BotActor,
		AActor* TargetActor,
		const FEnemyCombatInfo& CombatInfo,
		const UEnemyMovesetData* MovesetData,
		const TMap<FGameplayTag, float>& LastUsedTimeMap,
		float CurrentWorldTime
	);

	/** Phase 3: STE_EnemyCombatContext 单节点刷新入口（上报 LKP、分配角色、狙击风筝急停并计算 bOutCanAttemptAttack） */
	UFUNCTION(BlueprintCallable, Category = "FPS|Combat|AI", meta = (DisplayName = "CFLF_UpdateBotEvaluatorContext", Keywords = "AI Evaluator Context Update LKP Role AttackGate CFLF"))
	static void CFLF_UpdateBotEvaluatorContext(
		class AAIController* AIController,
		AActor* BotActor,
		AActor* TargetActor,
		const UEnemyMovesetData* MovesetData,
		EEnemyMoveStyle MoveStyle,
		const TMap<FGameplayTag, float>& LastUsedTimeMap,
		float CurrentWorldTime,
		FEnemyCombatInfo& OutCombatInfo,
		bool& bOutCanAttemptAttack
	);
#pragma endregion

#pragma region UI, VFX & Pickups
	// ============================================================================
	// 4. UI 轮盘、掉落物与视觉特效 (UI, VFX & Pickups)
	// ============================================================================

	/**
	 * 径向武器轮盘扇区解析算法（纯数学无状态，不依赖 DeltaTime / TimeDilation）
	 * 坐标系约定：输入为屏幕空间虚拟光标向量（+X 向右，+Y 向下）。
	 * 角度约定：12 点钟正上方为 0°，顺时针递增至 360°（与 UMG SetRenderTransformAngle 一致）。
	 *
	 * @param InCursorVector  累加并钳制后的虚拟光标 2D 向量（像素/单位）
	 * @param NumSectors      轮盘扇区总数（默认 8）
	 * @param DeadZone        中心死区半径（向量长度小于此值时不判定扇区，防止微抖误触）
	 * @param OutAngleDegrees 输出规范化顺时针角度 [0, 360)，死区内保持 0.0
	 * @param OutSectorIndex  输出扇区索引 [0, NumSectors - 1]（0 = 12点钟顺时针递增），死区内返回 -1
	 * @param bOutInDeadZone  是否处于中心死区
	 */
	UFUNCTION(BlueprintPure, Category = "FPS|UI", meta = (DisplayName = "CFLF_CalculateRadialSector", Keywords = "Wheel Radial Sector Calculate Angle CFLF", NumSectors = "8", DeadZone = "35.0"))
	static void CFLF_CalculateRadialSector(
		FVector2D InCursorVector,
		int32 NumSectors,
		float DeadZone,
		float& OutAngleDegrees,
		int32& OutSectorIndex,
		bool& bOutInDeadZone
	);

	/**
	 * 获取未受 TimeDilation 缩放的引擎真实绝对时间步长（秒）
	 * 供 UI 在 0.15x 子弹时间下执行平滑插值（InterpTo）
	 */
	UFUNCTION(BlueprintPure, Category = "FPS|Math", meta = (DisplayName = "CFLF_GetUnscaledDeltaTime", Keywords = "Unscaled DeltaTime RealTime App CFLF"))
	static float CFLF_GetUnscaledDeltaTime();

	/**
	 * 向四周抛洒带随机物理旋转和初速度的实体掉落物（Halo 式爆装备 / 防堆叠环形分布）
	 * CenterLocation 改为值传递并提供智能兜底，杜绝世界原点 (0,0,0) 丢失！
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|Combat", meta = (WorldContext = "WorldContextObject", DisplayName = "CFLF_SpawnScatteredPickups", Keywords = "Spawn Drop Pickup Scatter Halo Fodder CFLF", Count = "2", ScatterRadius = "35.0", UpwardImpulse = "350.0", OutwardImpulse = "200.0", RandomAngularImpulse = "180.0"))
	static void CFLF_SpawnScatteredPickups(
		const UObject* WorldContextObject,
		TSubclassOf<AActor> PickupClass,
		FVector CenterLocation,
		int32 Count = 2,
		float ScatterRadius = 35.0f,
		float UpwardImpulse = 350.0f,
		float OutwardImpulse = 200.0f,
		float RandomAngularImpulse = 180.0f
	);

	/**
	 * 向四周等分环形抛洒一组由 Class 数组配置的实体掉落物（花瓣式爆装备 / 数组化多类掉落）
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|Combat", meta = (WorldContext = "WorldContextObject", DisplayName = "CFLF_SpawnScatteredPickupList", Keywords = "Spawn Drop Pickup Scatter Halo List Fodder CFLF", ScatterRadius = "35.0", UpwardImpulse = "350.0", OutwardImpulse = "200.0", RandomAngularImpulse = "180.0"))
	static void CFLF_SpawnScatteredPickupList(
		const UObject* WorldContextObject,
		const TArray<TSubclassOf<AActor>>& PickupClasses,
		FVector CenterLocation,
		float ScatterRadius = 35.0f,
		float UpwardImpulse = 350.0f,
		float OutwardImpulse = 200.0f,
		float RandomAngularImpulse = 180.0f
	);

	/**
	 * 在命中点生成瞬态无阴影爆闪点光源（用于非 Lumen 场景下击中瞬间环境闪光反馈）
	 * 自动在指定寿命内自毁，不产生额外 Actor，性能零负担。
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|Combat", meta = (WorldContext = "WorldContextObject", DisplayName = "CFLF_SpawnImpactFlash", Keywords = "Impact Flash Light Bullet Hit CFLF"))
	static void CFLF_SpawnImpactFlash(
		const UObject* WorldContextObject,
		FVector HitLocation,
		FVector HitNormal,
		FLinearColor LightColor = FLinearColor(0.08f, 0.88f, 1.0f),
		float Intensity = 4500.0f,
		float Radius = 380.0f,
		float LifeTime = 0.08f
	);

	/**
	 * 生成零 MID 瞬态动能光束/红外战术激光圆柱（使用 M_GAS_KineticBeam 与 CPD[0..3]，无阴影无碰撞，自动淡出销毁）
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|VFX", meta = (WorldContext = "WorldContextObject", DisplayName = "CFLF_SpawnTransientBeam", Keywords = "VFX Beam Laser Tracer Kinetic Cylinder CFLF", RadiusCm = "1.0", EmissiveBoost = "16.0", LifeTimeSec = "0.07", bFadeOut = "true"))
	static void CFLF_SpawnTransientBeam(
		const UObject* WorldContextObject,
		FVector StartLocation,
		FVector EndLocation,
		float RadiusCm,
		FLinearColor BeamColor,
		float EmissiveBoost,
		float LifeTimeSec,
		bool bFadeOut
	);

	/**
	 * 在武器枪口挂点播放池化 AutoRelease 火光 Niagara 并生成 50ms 无阴影瞬态点光源（严守 GTX 1660 Super 预算）
	 */
	UFUNCTION(BlueprintCallable, Category = "FPS|VFX", meta = (WorldContext = "WorldContextObject", DisplayName = "CFLF_SpawnMuzzleFlashAndLight", Keywords = "VFX Muzzle Flash PointLight Weapon Fire CFLF", MuzzleSocketName = "muzzlePoint", LightIntensity = "4500.0", LightRadius = "320.0", LightLifeTimeSec = "0.05", VFXScale = "0.55"))
	static void CFLF_SpawnMuzzleFlashAndLight(
		const UObject* WorldContextObject,
		AActor* WeaponActor,
		FName MuzzleSocketName,
		class UNiagaraSystem* MuzzleVFX,
		FLinearColor LightColor,
		float LightIntensity,
		float LightRadius,
		float LightLifeTimeSec,
		float VFXScale
	);

	/**
	 * 重载关卡前的安全清理：恢复时间膨胀 1.0、销毁全部瞬态光束/点光源、停止震屏与托管循环音
	 */
	UFUNCTION(BlueprintCallable, Category = "GAS|Loop", meta = (WorldContext = "WorldContextObject", DisplayName = "CFLF_PrepareSafeLevelRestart", Keywords = "Restart Level Cleanup Crash Safe Transient Loop CFLF"))
	static void CFLF_PrepareSafeLevelRestart(const UObject* WorldContextObject);

	/**
	 * 零卸载原地复活玩家（PIE 零崩溃秒开）：清死亡状态与 State.Dead、回满血与冲刺、停震屏并传送回 PlayerStart
	 */
	UFUNCTION(BlueprintCallable, Category = "GAS|Loop", meta = (DisplayName = "CFLF_SoftRespawnPlayer", Keywords = "Respawn Player Soft Reset No Reload Zero Crash CFLF"))
	static bool CFLF_SoftRespawnPlayer(AActor* PlayerActor);
#pragma endregion
};
