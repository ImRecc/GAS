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
 * Stage 4 编辑器 EQS 资产一键构建与升级工具库
 */
UCLASS()
class GAS_API UBotEQSTestSetupLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "GAS|Editor|AI")
	static bool BuildStage4EQSAssets();
};
