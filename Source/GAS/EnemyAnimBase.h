// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Components/ActorComponent.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "EnemyAnimBase.generated.h"

class UAimOffsetBlendSpace;
class UAnimMontage;
class UAnimSequence;
class UAnimSequenceBase;
class UBlendSpace;
class UIKRetargeter;
class UMaterialBillboardComponent;
class UMaterialInterface;
class USkeletalMesh;
class USkeletalMeshComponent;
class USphereComponent;

/**
 * 通用敌人动画配置表 (UEnemyAnimProfileData)
 *
 * 将「动作素材」与「具体骨骼/模型」解耦：
 * - Track 1（主力 — 原生直驱）：Paragon Wraith / Murdock / GRIM.exe 等自带全套动作的角色，
 *   通过 ABPT_Enemy_Unified 子类 + 1 份 DataAsset 直接原生驱动；
 * - Track 2（兜底 — Manny 重定向）：无原生动作的模型通过隐藏 SKM_Manny_Driver + Retarget Pose From Mesh 自动重定向。
 */
UCLASS(BlueprintType)
class GAS_API UEnemyAnimProfileData : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	// --- 移动循环与瞄准偏移 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Locomotion")
	TObjectPtr<UBlendSpace> LocomotionBS = nullptr;

	/** 可选：持枪攻击/横移开火时自动切换的移动混合空间（如 ToiletMech 四向 Walk_*_Shoot） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Locomotion")
	TObjectPtr<UBlendSpace> AttackingLocomotionBS = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Locomotion")
	TObjectPtr<UAnimSequence> IdleAnim = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Locomotion")
	TObjectPtr<UAnimSequence> CombatIdleAnim = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Locomotion")
	TObjectPtr<UAnimSequence> JumpStartAnim = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Locomotion")
	TObjectPtr<UAnimSequence> FallLoopAnim = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Locomotion")
	TObjectPtr<UAnimSequence> LandAnim = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Locomotion")
	TObjectPtr<UAnimSequence> StunLoopAnim = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|AimOffset")
	TObjectPtr<UAimOffsetBlendSpace> AimOffsetBS = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|AimOffset")
	bool bEnableAimOffset = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|AimOffset", meta = (ClampMin = "1.0"))
	float AimOffsetBlendSpeed = 10.0f;

	// --- 双态架设姿态热切换资产（如 GRIM.exe 移动态 vs 重炮架设态） ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Stance")
	TObjectPtr<UAnimSequence> DeployedIdleAnim = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Stance")
	TObjectPtr<UAimOffsetBlendSpace> DeployedAimOffsetBS = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Locomotion", meta = (ClampMin = "0.0"))
	float MoveSpeedThreshold = 10.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Locomotion", meta = (ClampMin = "50.0"))
	float ReferenceWalkSpeed = 500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Locomotion", meta = (ClampMin = "0.1"))
	float LocomotionPlayRateScale = 1.0f;

	// --- 战斗蒙太奇与动态序列回退 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Combat")
	TMap<FGameplayTag, TObjectPtr<UAnimMontage>> ActionMontages;

	/** 无 AnimNotify 的常规攻击动作可直接放裸 AnimSequence，经 PlaySlotAnimationAsDynamicMontage 播放 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Combat")
	TMap<FGameplayTag, TObjectPtr<UAnimSequence>> ActionSequenceFallbacks;

	// --- 全姿态重硬直蒙太奇（DefaultSlot，严禁放 Additive 序列！） ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Combat|HitReact")
	TObjectPtr<UAnimMontage> HitReactFront = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Combat|HitReact")
	TObjectPtr<UAnimMontage> HitReactBack = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Combat|HitReact")
	TObjectPtr<UAnimMontage> HitReactLeft = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Combat|HitReact")
	TObjectPtr<UAnimMontage> HitReactRight = nullptr;

	// --- 轻受击 Additive 序列（HitReactAdditive Slot，兼容 LocalSpace 与 MeshSpace） ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Combat|LightHitReact")
	TObjectPtr<UAnimSequence> LightHitReactFront = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Combat|LightHitReact")
	TObjectPtr<UAnimSequence> LightHitReactBack = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Combat|LightHitReact")
	TObjectPtr<UAnimSequence> LightHitReactLeft = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Combat|LightHitReact")
	TObjectPtr<UAnimSequence> LightHitReactRight = nullptr;

	// --- 死亡蒙太奇（必须禁用 EnableAutoBlendOut） ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Combat|Death")
	TArray<TObjectPtr<UAnimMontage>> DeathMontages;

	// --- Model-Agnostic Manny 驱动重定向配置 (Track 2) ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|RetargetDriver")
	TSoftObjectPtr<USkeletalMesh> DriverMannyMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|RetargetDriver")
	TSoftClassPtr<UAnimInstance> DriverMasterAnimClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|RetargetDriver")
	TSoftObjectPtr<UIKRetargeter> RetargetAsset;

	// --- 插槽、分层混合骨与优化策略 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Slots")
	FName UpperBodySlotName = FName(TEXT("UpperBody"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Slots")
	FName FullBodySlotName = FName(TEXT("DefaultSlot"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Slots")
	FName HitReactAdditiveSlotName = FName(TEXT("HitReactAdditive"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Slots")
	FName UpperBodyBlendBone = FName(TEXT("spine_01"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Optimization")
	bool bDisableLegIK = true;

	/** false -> OnlyTickMontagesWhenNotRendered；true（狙击/炮台）-> OnlyTickMontagesAndRefreshBonesWhenPlayingMontages */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Optimization")
	bool bRefreshBonesOffscreenForMontages = false;

	// --- 标准 Socket、缩放与弱点碰撞 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Sockets")
	FName MuzzleSocketName = FName(TEXT("Socket_Muzzle"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Sockets")
	FName WeakspotSocketName = FName(TEXT("Socket_Weakspot"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Sockets")
	FName CoreVFXSocketName = FName(TEXT("Socket_CoreVFX"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Sockets", meta = (ClampMin = "0.2"))
	float SuggestedMeshScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Sockets", meta = (ClampMin = "6.0"))
	float WeakspotRadiusCm = 24.0f;

	// --- 死亡溶解覆写材质与默认零 MID 换色方案 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Visual")
	TSoftObjectPtr<UMaterialInterface> DeathDissolveMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Visual")
	FLinearColor DefaultArmorTintColor = FLinearColor(1.0f, 1.0f, 1.0f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Visual", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float DefaultArmorTintStrength = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Visual")
	FLinearColor DefaultAccentEmissiveColor = FLinearColor(0.0f, 0.85f, 1.0f, 1.0f);

	UFUNCTION(BlueprintPure, Category = "Anim|Lookup")
	UAnimMontage* GetActionMontage(FGameplayTag ActionTag) const;

	UFUNCTION(BlueprintPure, Category = "Anim|Lookup")
	UAnimSequence* GetActionSequenceFallback(FGameplayTag ActionTag) const;

	UFUNCTION(BlueprintPure, Category = "Anim|Lookup")
	UAnimMontage* GetDirectionalHitReact(FGameplayTag StaggerDirTag) const;

	UFUNCTION(BlueprintPure, Category = "Anim|Lookup")
	UAnimSequence* GetDirectionalLightHitReact(FGameplayTag StaggerDirTag) const;

	UFUNCTION(BlueprintPure, Category = "Anim|Lookup")
	UAnimMontage* GetRandomDeathMontage() const;
};

/**
 * 通用线程安全敌人主动画实例 (UEnemyMasterAnimInstance)
 *
 * 供 ABP_Enemy_Master / ABPT_Enemy_Unified 及其子蓝图继承：
 * - 修复原模板要求 Acceleration != 0 导致 AI 滑步的 Bug（纯 GroundSpeed > MoveSpeedThreshold）；
 * - NativeInitializeAnimation 自动从宿主 UEnemyRigDriverComponent 拉取 AnimProfile；
 * - 全部标量计算置于 NativeThreadSafeUpdateAnimation（Worker Thread，0 蓝图 GameThread Tick）。
 */
UCLASS(Blueprintable)
class GAS_API UEnemyMasterAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Anim|Profile")
	TObjectPtr<UEnemyAnimProfileData> AnimProfile = nullptr;

	// --- 供 ABPT_Enemy_Unified 动态绑定的当前活跃动作资产 ---
	UPROPERTY(BlueprintReadOnly, Category = "Anim|Assets")
	TObjectPtr<UBlendSpace> ActiveLocomotionBS = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "Anim|Assets")
	TObjectPtr<UAnimSequenceBase> ActiveIdleAnim = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "Anim|Assets")
	TObjectPtr<UAnimSequenceBase> ActiveFallLoopAnim = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "Anim|Assets")
	TObjectPtr<UAnimSequenceBase> ActiveLandAnim = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "Anim|Assets")
	TObjectPtr<UAimOffsetBlendSpace> ActiveAimOffsetBS = nullptr;

	// --- 线程安全移动快照 ---
	UPROPERTY(BlueprintReadOnly, Category = "Anim|Locomotion")
	FVector Velocity = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Anim|Locomotion")
	float GroundSpeed = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Anim|Locomotion")
	float VerticalSpeed = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Anim|Locomotion")
	float DirectionAngleDeg = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Anim|Locomotion")
	float StopDirectionDeg = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Anim|Locomotion")
	float LocomotionPlayRate = 1.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Anim|Locomotion")
	bool bShouldMove = false;

	UPROPERTY(BlueprintReadOnly, Category = "Anim|Locomotion")
	bool bIsAirborne = false;

	UPROPERTY(BlueprintReadOnly, Category = "Anim|Locomotion")
	bool bIsMovingBackward = false;

	UPROPERTY(BlueprintReadOnly, Category = "Anim|Locomotion")
	float LeanAngleDeg = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Anim|Locomotion")
	float YawDeltaRate = 0.0f;

	// --- 战斗与瞄准快照 ---
	UPROPERTY(BlueprintReadOnly, Category = "Anim|Combat")
	bool bIsCombatStance = false;

	UPROPERTY(BlueprintReadOnly, Category = "Anim|Combat")
	bool bIsDeployedStance = false;

	UPROPERTY(BlueprintReadOnly, Category = "Anim|Combat")
	bool bIsFullBodyMontage = false;

	UPROPERTY(BlueprintReadOnly, Category = "Anim|Combat")
	bool bIsAttacking = false;

	UPROPERTY(BlueprintReadOnly, Category = "Anim|Combat")
	bool bIsStaggered = false;

	UPROPERTY(BlueprintReadOnly, Category = "Anim|Combat")
	bool bIsDead = false;

	UPROPERTY(BlueprintReadOnly, Category = "Anim|Combat")
	float AimYaw = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Anim|Combat")
	float AimPitch = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Anim|Combat")
	bool bHasAimOffset = false;

	UPROPERTY(BlueprintReadOnly, Category = "Anim|Combat")
	float AimOffsetAlpha = 0.0f;

protected:
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual void NativeThreadSafeUpdateAnimation(float DeltaSeconds) override;

private:
	void PullProfileAssets(bool bCombatStance, bool bDeployedStance = false, bool bAttacking = false);

	FVector CachedVelocity = FVector::ZeroVector;
	FRotator CachedActorRotation = FRotator::ZeroRotator;
	bool bCachedAirborne = false;
	bool bCachedAttacking = false;
	bool bCachedStaggered = false;
	bool bCachedDead = false;
	bool bCachedCombatStance = false;
	bool bCachedDeployedStance = false;
	bool bCachedFullBodyCurve = false;
	bool bCachedAllowAimOffset = false;
	float CachedAimYaw = 0.0f;
	float CachedAimPitch = 0.0f;
	float PrevYawDeg = 0.0f;
	float LastMoveDirectionDeg = 0.0f;
	float CachedMoveThreshold = 10.0f;
	float CachedReferenceWalkSpeed = 500.0f;
	float CachedLocomotionPlayRateScale = 1.0f;
	float CachedAimOffsetBlendSpeed = 10.0f;
};

/**
 * 通用双轨敌人驱动桥接组件 (UEnemyRigDriverComponent)
 *
 * 挂载在 BP_enemyBase 或任意敌怪蓝图上即可：
 * 1. Track 1（bUseMannyRetargetDriver=false）：向主 Mesh 注入 AnimProfile、强制 URO 与 OnlyTickMontagesWhenNotRendered、
 *    自动挂接 EnemyWeakspot 弱点球并确保平滑转向速率；
 * 2. Track 2（bUseMannyRetargetDriver=true）：生成隐藏 SKM_Manny_Driver 供外观网格体重定向驱动；
 * 3. 统一提供动作/受击/死亡/动态序列/标准 Socket 解析与零 MID 随时换色（CPD[3..9]）。
 */
UCLASS(ClassGroup = (Animation), meta = (BlueprintSpawnableComponent))
class GAS_API UEnemyRigDriverComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UEnemyRigDriverComponent();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EnemyRig")
	TObjectPtr<UEnemyAnimProfileData> AnimProfile = nullptr;

	/** true 时在 BeginPlay 自动创建隐藏 SKM_Manny_Driver 供外观网格体重定向驱动 (Track 2) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EnemyRig")
	bool bUseMannyRetargetDriver = false;

	// --- 随时可换色皮肤配置（零 MID，写 CPD[3..9]） ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EnemyRig|Color")
	bool bOverrideBotColorTheme = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EnemyRig|Color", meta = (EditCondition = "bOverrideBotColorTheme"))
	FLinearColor ArmorTintColor = FLinearColor(1.0f, 1.0f, 1.0f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EnemyRig|Color", meta = (EditCondition = "bOverrideBotColorTheme", ClampMin = "0.0", ClampMax = "1.0"))
	float ArmorTintStrength = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EnemyRig|Color", meta = (EditCondition = "bOverrideBotColorTheme"))
	FLinearColor AccentEmissiveColor = FLinearColor(0.0f, 0.85f, 1.0f, 1.0f);

	// --- 修订 5 & 6 防护参数 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EnemyRig|Setup")
	bool bEnforceSmoothRotationRate = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EnemyRig|Setup", meta = (ClampMin = "180.0"))
	float MinSmoothYawRotationRateDeg = 600.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EnemyRig|Setup")
	bool bAutoAttachWeakspotCollider = true;

	/** <=0 时取 AnimProfile->WeakspotRadiusCm */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EnemyRig|Setup")
	float WeakspotRadiusOverrideCm = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EnemyRig|Combat", meta = (ClampMin = "0.05"))
	float LightHitReactCooldownSec = 0.22f;

	UFUNCTION(BlueprintPure, Category = "EnemyRig")
	USkeletalMeshComponent* GetAnimationDriverMesh() const;

	UFUNCTION(BlueprintPure, Category = "EnemyRig")
	UIKRetargeter* GetActiveRetargeter() const;

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "EnemyRig|Color")
	void SetBotColorTheme(FLinearColor NewArmorTint, float NewTintStrength, FLinearColor NewAccentEmissive);

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "EnemyRig|Color")
	void ApplyConfiguredColorTheme();

	UFUNCTION(BlueprintPure, Category = "EnemyRig")
	UAnimMontage* ResolveActionMontage(FGameplayTag ActionTag) const;

	UFUNCTION(BlueprintPure, Category = "EnemyRig")
	UAnimMontage* GetRandomDeathMontage() const;

	UFUNCTION(BlueprintCallable, Category = "EnemyRig")
	float PlayDriverMontage(UAnimMontage* Montage, float PlayRate = 1.0f);

	UFUNCTION(BlueprintCallable, Category = "EnemyRig")
	float PlayDriverActionTag(FGameplayTag ActionTag, float PlayRate = 1.0f);

	/** 优先播 Montage，空则回退 ActionSequenceFallbacks（动态蒙太奇，避免冗余资产） */
	UFUNCTION(BlueprintCallable, Category = "EnemyRig")
	float PlayDriverActionOrSequence(FGameplayTag ActionTag, float PlayRate = 1.0f, FName OverrideSlotName = NAME_None);

	/** 优先播 Montage（若请求 OverrideSlotName 且资产槽位不匹配，则强制提取序列走该槽动态蒙太奇，绝不被 DefaultSlot 静默顶掉下肢），返回实际播放的 Montage 句柄供定向停播 */
	UFUNCTION(BlueprintCallable, Category = "EnemyRig")
	UAnimMontage* PlayDriverActionOrSequenceTracked(FGameplayTag ActionTag, float PlayRate, FName OverrideSlotName, float& OutPlayLength);

	/** 定向停止指定 Montage（绝不无参停播误杀死亡/受击/连段） */
	UFUNCTION(BlueprintCallable, Category = "EnemyRig")
	void StopDriverMontageIfPlaying(UAnimMontage* Montage, float BlendOutTime = 0.15f);

	UFUNCTION(BlueprintPure, Category = "EnemyRig")
	UAnimMontage* GetLastPlayedActionMontage() const { return LastPlayedActionMontage.Get(); }

	/** 普通受击触发 4 向轻抖动 Additive（不打断移动/开火） */
	UFUNCTION(BlueprintCallable, Category = "EnemyRig")
	bool PlayDirectionalLightHitReact(AActor* InstigatorActor, float PlayRate = 1.15f);

	/** 若已绑定 AnimProfile，统一接管死亡：关弱点球、切轻量 Masked 溶解材质、播禁 AutoBlendOut 的死亡蒙太奇 */
	UFUNCTION(BlueprintCallable, Category = "EnemyRig")
	bool PrepareUnifiedDeath(AActor* KillerActor, float& OutDestroyDelaySeconds);

	/** 查询 3 个标准插槽（Socket_Muzzle / Socket_Weakspot / Socket_CoreVFX），自动回退 Paragon 与旧资产插槽名 */
	UFUNCTION(BlueprintPure, Category = "EnemyRig")
	bool GetStandardSocketTransform(FName SocketName, FTransform& OutTransform) const;

	// --- BF4 狙击镜面反光（Scope Glint）Billboard 预警 ---
	UFUNCTION(BlueprintCallable, Category = "EnemyRig|SniperGlint")
	void StartSniperGlint(float InitialSizeCm = 24.0f, float MaxSizeCm = 72.0f, float RampDurationSec = 0.75f);

	UFUNCTION(BlueprintCallable, Category = "EnemyRig|SniperGlint")
	void TriggerSniperGlintFlash(float FlashSizeCm = 115.0f, bool bPlayLockAudio = true);

	UFUNCTION(BlueprintCallable, Category = "EnemyRig|SniperGlint")
	void StopSniperGlint();

	UFUNCTION(BlueprintPure, Category = "EnemyRig|SniperGlint")
	bool IsSniperGlintActive() const { return bSniperGlintActive; }

protected:
	virtual void OnRegister() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void SetupDriverMeshIfNeeded();
	void ConfigureTrack1VisualMesh();
	void AttachWeakspotColliderIfNeeded();
	bool FindFirstExistingSocketName(const USkeletalMeshComponent* VisualMesh, const TArray<FName>& Candidates, FName& OutSocket) const;
	void EnsureSniperGlintComponent();
	void SetSniperGlintBillboardSize(float SizeCm);
	void TickSniperGlint();

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> DriverMeshComp = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<USphereComponent> WeakspotSphereComp = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialBillboardComponent> SniperGlintComp = nullptr;

	UPROPERTY(Transient)
	TWeakObjectPtr<UAnimMontage> LastPlayedActionMontage;

	bool bSniperGlintActive = false;
	float GlintInitialSizeCm = 24.0f;
	float GlintMaxSizeCm = 72.0f;
	float GlintRampDurationSec = 0.75f;
	float GlintElapsedSec = 0.0f;
	FTimerHandle GlintTickTimerHandle;

	double LastLightHitReactWorldTime = -10.0;
};
