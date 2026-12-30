// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EnvironmentQuery/EnvQueryTest.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "BotEQSTests.generated.h"

class UEnvQueryContext;

/**
 * 狙击高台高度优势评分测试 (UEnvQueryTest_HeightAdvantage)
 * 评分 raw value = ItemLoc.Z - ContextLoc.Z（高于目标为正分，低于目标为负分）。
 */
UCLASS(meta = (DisplayName = "Bot Height Advantage"))
class GAS_API UEnvQueryTest_HeightAdvantage : public UEnvQueryTest
{
	GENERATED_BODY()

public:
	UEnvQueryTest_HeightAdvantage(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(EditDefaultsOnly, Category = "Height")
	TSubclassOf<UEnvQueryContext> Context;

	virtual void RunTest(FEnvQueryInstance& QueryInstance) const override;
	virtual FText GetDescriptionTitle() const override;
	virtual FText GetDescriptionDetails() const override;
};

/**
 * 战斗导演战术点预订防扎堆惩罚测试 (UEnvQueryTest_DirectorReservationPenalty)
 * 查询同伙已预订战术点的最近 2D 距离，若在 ReservationRadiusCm 内线性大幅扣分。
 */
UCLASS(meta = (DisplayName = "Bot Director Reservation Penalty"))
class GAS_API UEnvQueryTest_DirectorReservationPenalty : public UEnvQueryTest
{
	GENERATED_BODY()

public:
	UEnvQueryTest_DirectorReservationPenalty(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(EditDefaultsOnly, Category = "Reservation")
	FAIDataProviderFloatValue ReservationRadiusCm;

	virtual void RunTest(FEnvQueryInstance& QueryInstance) const override;
	virtual FText GetDescriptionTitle() const override;
	virtual FText GetDescriptionDetails() const override;
};

/**
 * 小队交叉火力侧翼夹角评分测试 (UEnvQueryTest_CrossfireFlankAngle — Phase 3)
 * Flanker 偏好相对 Anchor->Target 连线 45°~135° 侧翼扇区，Anchor 偏好正面压制线。
 */
UCLASS(meta = (DisplayName = "Bot Crossfire Flank Angle"))
class GAS_API UEnvQueryTest_CrossfireFlankAngle : public UEnvQueryTest
{
	GENERATED_BODY()

public:
	UEnvQueryTest_CrossfireFlankAngle(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(EditDefaultsOnly, Category = "Crossfire")
	TSubclassOf<UEnvQueryContext> TargetContext;

	virtual void RunTest(FEnvQueryInstance& QueryInstance) const override;
	virtual FText GetDescriptionTitle() const override;
	virtual FText GetDescriptionDetails() const override;
};

/**
 * Stage 4 / Phase 3 编辑器 EQS 与 StateTree 资产一键构建工具库
 */
UCLASS()
class GAS_API UBotEQSTestSetupLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "GAS|Editor|AI")
	static bool BuildStage4EQSAssets();

	/** Phase 3: 升级 EQS_Bot_Flank，幂等加入交叉火力扇区评分测试 */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "GAS|Editor|AI")
	static bool BuildPhase3EQSAssets();

	/** Phase 3: 幂等给 ST_Enemy_Arena 的 state:Attack 与 Positioning->Attack 挂载 bCanAttemptAttack 门控（严守 UE-384337） */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "GAS|Editor|AI")
	static bool UpgradePhase3StateTreeArena();

	/** Phase 4: 重新计算并烘焙当前关卡内所有 AAeonixBoundingVolume 的 3D 体素八叉树 */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "GAS|Editor|AI")
	static int32 BakeAeonixVolumesInCurrentLevel();
};
