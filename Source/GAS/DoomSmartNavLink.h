// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Navigation/NavLinkProxy.h"
#include "GameFramework/Actor.h"
#include "DoomSmartNavLink.generated.h"

class ACharacter;
class UBoxComponent;
class UGameplayAbility;

/**
 * 可视化智能跳跃/翻越导航桥 (ADoomSmartNavLink)
 *
 * 特点：
 * 1. 继承自 ANavLinkProxy，在编辑器视口按 P 即可直观看到起始点、终点与连接弧线；
 * 2. 支持拖拽 LinkStartRelative / LinkEndRelative 3D 菱形手柄，随时手动微调/删除某条跳点；
 * 3. 运行时 AI 走到端点自动分流：
 *    - 矮障（50~MaxVaultHeightCm）：优先复用触发玩家的 GA_vault 技能翻越；
 *    - 高差/断口/兜底：调用 CFLF_LaunchCharacterArcToLocation 无空中摩擦抛物线精准跃迁，落地恢复寻路。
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

	/** 允许通过方向（BothWays = 双向爬跳；LeftToRight = 仅从起点单向跳下到终点） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smart Jump Link")
	TEnumAsByte<ENavLinkDirection::Type> LinkDirection = ENavLinkDirection::BothWays;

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

	/** 允许的最大抛物线合速度（cm/s） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smart Jump Link|Ballistic", meta = (ClampMin = "500.0", UIMin = "800.0"))
	float MaxLaunchSpeed = 2600.0f;

	/** 运行时是否绘制青色抛物线调试轨迹 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smart Jump Link|Debug")
	bool bDrawDebugRuntime = false;

	/** 同步 LinkStartRelative / LinkEndRelative 到引擎底层 SmartLinkComp 并刷新导航网格 */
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
	};

	TMap<TWeakObjectPtr<ACharacter>, FActiveBotTraversal> ActiveTraversals;
};

/**
 * 全图高低差智能跳跃链自动扫描生成器 (ADoomNavLinkAutoBuilder)
 *
 * 放置在关卡任意位置，Details 面板点一下 AutoScanAndBuildLinks：
 * 自动扫描包围盒内的屋顶边缘、上下高台与 330cm 冲刺断口，批量生成 ADoomSmartNavLink 到 AutoNavLinks 文件夹。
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

	/** 相邻跳跃桥最小间距（cm，防止同一条屋檐生成一排过密连线） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Auto NavLink Builder", meta = (ClampMin = "120.0"))
	float MinLinkSpacingCm = 280.0f;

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
