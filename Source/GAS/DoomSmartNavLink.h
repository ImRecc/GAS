// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Navigation/NavLinkProxy.h"
#include "GameFramework/Actor.h"
#include "DoomSmartNavLink.generated.h"

class ACharacter;
class UBoxComponent;
class UGameplayAbility;
class UNavArea;
class UNiagaraSystem;

/**
 * 可视化智能跳跃/翻越导航桥 (ADoomSmartNavLink)
 *
 * Stage 3 升级特性：
 * 1. 支持按单向 JumpUp / DropDown 与双向 GapLeap 分别挂载 UNavArea 代价区域；
 * 2. 触发起跳时切换至 UNavArea_LinkCooldown（Cost=2200）并向 650cm 内队友广播重算路径，
 *    自动分流包抄且保证独木桥不断路；
 * 3. 起跳前先切换 1.6g 重力再闭式求解抛物线弧线，挂起 State.Enemy.TraversingLink（禁空开火 + 暂停蜘蛛微跳），
 *    并附带轻量池化尘环 VFX 与按物理材质分流的起跳/落地音效。
 */
UCLASS(Blueprintable, ClassGroup = (AI))
class GAS_API ADoomSmartNavLink : public ANavLinkProxy
{
	GENERATED_BODY()

public:
	ADoomSmartNavLink();

	/** 链接起点（相对本 Actor 原点，可在视口直接拖拽 3D 手柄） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smart Jump Link", meta = (MakeEditWidget = true))
	FVector LinkStartRelative = FVector(-110.0f, 0.0f, 0.0f);

	/** 链接终点（相对本 Actor 原点，可在视口直接拖拽 3D 手柄） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smart Jump Link", meta = (MakeEditWidget = true))
	FVector LinkEndRelative = FVector(110.0f, 0.0f, 195.0f);

	/** 允许通过方向（BothWays = 双向爬跳；LeftToRight = 仅从起点单向前往终点） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smart Jump Link")
	TEnumAsByte<ENavLinkDirection::Type> LinkDirection = ENavLinkDirection::BothWays;

	/** 该链路启用时的寻路代价区域（默认 UNavArea_JumpUp） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smart Jump Link|Cost & Cooldown")
	TSubclassOf<UNavArea> LinkEnabledAreaClass = nullptr;

	/** 链路占用冷却期间切换的高代价区域（默认 UNavArea_LinkCooldown = 2200，分流且不断路） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smart Jump Link|Cost & Cooldown")
	TSubclassOf<UNavArea> LinkCooldownAreaClass = nullptr;

	/** 是否启用链路占用冷却与周边重算广播 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smart Jump Link|Cost & Cooldown")
	bool bEnableOccupancyCooldown = true;

	/** 链路占用冷却时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smart Jump Link|Cost & Cooldown", meta = (ClampMin = "0.0", EditCondition = "bEnableOccupancyCooldown"))
	float OccupancyCooldownSeconds = 2.0f;

	/** 进入冷却时向周围 Bot 广播重算路径的半径（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smart Jump Link|Cost & Cooldown", meta = (ClampMin = "0.0", EditCondition = "bEnableOccupancyCooldown"))
	float CooldownBroadcastRadiusCm = 650.0f;

	/** 遇到矮掩体/矮台时是否优先复用 GA_vault 翻越技能 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smart Jump Link|Vault Reuse")
	bool bTryReuseVaultOnLowObstacles = true;

	/** 允许触发 GA_vault 翻越的最大高度差（cm，高于此值自动走抛物线大跳） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smart Jump Link|Vault Reuse", meta = (ClampMin = "50.0", UIMin = "60.0"))
	float MaxVaultHeightCm = 140.0f;

	/** 要复用的翻越技能类（在 BP_SmartNavLink CDO 上配置为 GA_vault，留空则在开启复用时按标准路径兜底加载） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smart Jump Link|Vault Reuse")
	TSubclassOf<UGameplayAbility> VaultAbilityClass = nullptr;

	/** 抛物线跳跃时弧顶高出起/终点较大值的最小净空（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smart Jump Link|Ballistic", meta = (ClampMin = "40.0", UIMin = "60.0"))
	float MinArcClearanceCm = 125.0f;

	/** 上跳 / 跨断口时的临时重力倍率（压出干脆有力的 60°–68° 弧线） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smart Jump Link|Ballistic", meta = (ClampMin = "0.5", ClampMax = "3.5"))
	float LeapGravityScale = 1.6f;

	/** 下跃时的临时重力倍率 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smart Jump Link|Ballistic", meta = (ClampMin = "0.5", ClampMax = "3.5"))
	float DropGravityScale = 1.25f;

	/** 允许的最大抛物线合速度（cm/s，1.6g 上跳 380cm 高台需留足裕量） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smart Jump Link|Ballistic", meta = (ClampMin = "500.0", UIMin = "800.0"))
	float MaxLaunchSpeed = 3000.0f;

	/** 是否启用起跳/落地尘环 VFX 与物理表面音效 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smart Jump Link|Feedback")
	bool bEnableTraversalFeedback = true;

	/** 尘环 Niagara 特效（留空时运行时回退 /Game/NiagaraExamples/FX_Footstep/NS_Footstep_Gravel） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smart Jump Link|Feedback")
	TObjectPtr<UNiagaraSystem> TraversalDustVFX = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smart Jump Link|Feedback")
	FVector TakeoffDustScale = FVector(1.25f, 1.25f, 1.25f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smart Jump Link|Feedback")
	FVector LandingDustScale = FVector(1.55f, 1.55f, 1.55f);

	/** 运行时是否绘制青色抛物线调试轨迹 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smart Jump Link|Debug")
	bool bDrawDebugRuntime = false;

	/** 同步 LinkStartRelative / LinkEndRelative 与代价区域到底层 SmartLinkComp 并刷新导航网格 */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Smart Jump Link")
	void SyncSmartLink();

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void PostLoad() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

private:
	UFUNCTION()
	void HandleSmartLinkReached(AActor* MovingActor, const FVector& DestinationPoint);

	void TriggerOccupancyCooldown();
	void EndOccupancyCooldown();
	void SpawnTraversalFeedback(ACharacter* BotChar, bool bIsLanding);

	void StartBallisticTraversal(ACharacter* BotChar, const FVector& DestCenter);
	void TickVaultMonitor(TWeakObjectPtr<ACharacter> WeakBot);
	void TickBallisticMonitor(TWeakObjectPtr<ACharacter> WeakBot);
	void FinishBotTraversal(ACharacter* BotChar);

	struct FActiveBotTraversal
	{
		FTimerHandle PollTimerHandle;
		float ElapsedSeconds = 0.0f;
		float MaxWaitSeconds = 1.5f;
		bool bUsingVault = false;
		bool bAddedTraversingTag = false;
	};

	TMap<TWeakObjectPtr<ACharacter>, FActiveBotTraversal> ActiveTraversals;
	FTimerHandle OccupancyCooldownTimerHandle;
};

/**
 * 全图高低差智能跳跃链自动扫描生成器 (ADoomNavLinkAutoBuilder)
 *
 * 放置在关卡任意位置，Details 面板点一下 AutoScanAndBuildLinks：
 * - 高低差台沿拆分为单向 JumpUp（低端后撤 280–360cm 助跑）与单向 DropDown（贴边跳落），各自绑定独立 UNavArea 代价；
 * - 平层断口保持双向 GapLeap（两端对称后撤助跑）。
 */
UCLASS(Blueprintable, ClassGroup = (AI))
class GAS_API ADoomNavLinkAutoBuilder : public AActor
{
	GENERATED_BODY()

public:
	ADoomNavLinkAutoBuilder();

	/** 扫描包围盒半尺寸 (cm)：默认覆盖 56m x 56m x 16m 竞技场 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Auto NavLink Builder")
	FVector ScanExtent = FVector(2800.0f, 2800.0f, 800.0f);

	/** 触发生成跳跃桥的最小高差（cm，低于此值通常靠步高走过去即可） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Auto NavLink Builder", meta = (ClampMin = "45.0"))
	float MinClimbHeightCm = 70.0f;

	/** 允许机器人向上跳跃/爬上的最大高差（cm，超过则仅生成单向跳下） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Auto NavLink Builder", meta = (ClampMin = "100.0"))
	float MaxClimbHeightCm = 380.0f;

	/** 仅允许单向往下跳的最大高差（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Auto NavLink Builder", meta = (ClampMin = "150.0"))
	float MaxDropOnlyHeightCm = 550.0f;

	/** 允许横向跨跳的最大水平断口宽度（cm，默认覆盖 330cm 屋顶冲刺断口） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Auto NavLink Builder", meta = (ClampMin = "160.0"))
	float MaxGapSpanCm = 370.0f;

	/** 网格采样步长（cm，越小越密，建议 120~160cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Auto NavLink Builder", meta = (ClampMin = "80.0", ClampMax = "300.0"))
	float GridStepCm = 140.0f;

	/** 相邻同类型跳跃桥最小间距（cm，防止同一条屋檐生成一排过密连线） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Auto NavLink Builder", meta = (ClampMin = "120.0"))
	float MinLinkSpacingCm = 280.0f;

	// --- Running Leap 动量助跑偏移 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Auto NavLink Builder|Running Leap", meta = (ClampMin = "120.0"))
	float JumpUpPullbackMinCm = 280.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Auto NavLink Builder|Running Leap", meta = (ClampMin = "150.0"))
	float JumpUpPullbackMaxCm = 360.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Auto NavLink Builder|Running Leap", meta = (ClampMin = "80.0"))
	float JumpUpPullbackNarrowFallbackCm = 180.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Auto NavLink Builder|Running Leap", meta = (ClampMin = "30.0"))
	float TopEdgeInsetCm = 75.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Auto NavLink Builder|Running Leap", meta = (ClampMin = "50.0"))
	float DropDownLowOffsetCm = 115.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Auto NavLink Builder|Running Leap", meta = (ClampMin = "60.0"))
	float GapLeapPullbackCm = 190.0f;

	/** 要生成的智能导航桥蓝图类（在 BP_NavLinkAutoBuilder 中设为 BP_SmartNavLink） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Auto NavLink Builder")
	TSubclassOf<ADoomSmartNavLink> LinkClassToSpawn = nullptr;

	/** 一键扫描当前扫描框内的所有高低差边缘与断口，自动铺设智能跳跃桥 */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Auto NavLink Builder")
	void AutoScanAndBuildLinks();

	/** 一键清理本生成器铺设出的所有智能跳跃桥 */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Auto NavLink Builder")
	void ClearGeneratedLinks();

	/** 已生成的导航桥记录，便于一键重扫替换 */
	UPROPERTY(VisibleAnywhere, Category = "Auto NavLink Builder")
	TArray<TSoftObjectPtr<ADoomSmartNavLink>> GeneratedLinks;

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

private:
	UPROPERTY(VisibleAnywhere, Category = "Auto NavLink Builder|Components")
	TObjectPtr<UBoxComponent> ScanBox;

	void SyncScanBox();
};
