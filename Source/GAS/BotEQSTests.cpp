// Copyright Epic Games, Inc. All Rights Reserved.

#include "BotEQSTests.h"

#include "AIController.h"
#include "BotEQSContexts.h"
#include "EnemyCombatDirector.h"
#include "Engine/World.h"
#include "EnvironmentQuery/Contexts/EnvQueryContext_Querier.h"
#include "EnvironmentQuery/EnvQuery.h"
#include "EnvironmentQuery/EnvQueryOption.h"
#include "EnvironmentQuery/Generators/EnvQueryGenerator_Donut.h"
#include "EnvironmentQuery/Items/EnvQueryItemType_VectorBase.h"
#include "EnvironmentQuery/Tests/EnvQueryTest_Distance.h"
#include "EnvironmentQuery/Tests/EnvQueryTest_Trace.h"
#include "GameFramework/Pawn.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "UObject/Package.h"
#endif

// ============================================================================
// UEnvQueryTest_HeightAdvantage
// ============================================================================

UEnvQueryTest_HeightAdvantage::UEnvQueryTest_HeightAdvantage(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Context = UBotEQSContext_Target::StaticClass();
	Cost = EEnvTestCost::Low;
	ValidItemType = UEnvQueryItemType_VectorBase::StaticClass();
	SetWorkOnFloatValues(true);
	TestPurpose = EEnvTestPurpose::Score;
	ClampMinType = EEnvQueryTestClamping::SpecifiedValue;
	ClampMaxType = EEnvQueryTestClamping::SpecifiedValue;
	ScoreClampMin.DefaultValue = -100.0f;
	ScoreClampMax.DefaultValue = 500.0f;
}

void UEnvQueryTest_HeightAdvantage::RunTest(FEnvQueryInstance& QueryInstance) const
{
	UObject* QueryOwner = QueryInstance.Owner.Get();
	if (!QueryOwner)
	{
		return;
	}

	FloatValueMin.BindData(QueryOwner, QueryInstance.QueryID);
	const float MinThresholdValue = FloatValueMin.GetValue();

	FloatValueMax.BindData(QueryOwner, QueryInstance.QueryID);
	const float MaxThresholdValue = FloatValueMax.GetValue();

	TArray<FVector> ContextLocations;
	if (!QueryInstance.PrepareContext(Context, ContextLocations) || ContextLocations.Num() == 0)
	{
		return;
	}

	for (FEnvQueryInstance::ItemIterator It(this, QueryInstance); It; ++It)
	{
		const FVector ItemLocation = GetItemLocation(QueryInstance, It.GetIndex());
		for (int32 ContextIndex = 0; ContextIndex < ContextLocations.Num(); ++ContextIndex)
		{
			const float HeightDelta = static_cast<float>(ItemLocation.Z - ContextLocations[ContextIndex].Z);
			It.SetScore(TestPurpose, FilterType, HeightDelta, MinThresholdValue, MaxThresholdValue);
		}
	}
}

FText UEnvQueryTest_HeightAdvantage::GetDescriptionTitle() const
{
	return FText::FromString(TEXT("Bot Height Advantage (Item.Z - Target.Z)"));
}

FText UEnvQueryTest_HeightAdvantage::GetDescriptionDetails() const
{
	return DescribeFloatTestParams();
}

// ============================================================================
// UEnvQueryTest_DirectorReservationPenalty
// ============================================================================

UEnvQueryTest_DirectorReservationPenalty::UEnvQueryTest_DirectorReservationPenalty(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Cost = EEnvTestCost::Low;
	ValidItemType = UEnvQueryItemType_VectorBase::StaticClass();
	SetWorkOnFloatValues(true);
	TestPurpose = EEnvTestPurpose::Score;
	ClampMinType = EEnvQueryTestClamping::SpecifiedValue;
	ClampMaxType = EEnvQueryTestClamping::SpecifiedValue;
	ScoreClampMin.DefaultValue = 0.0f;
	ScoreClampMax.DefaultValue = 1.0f;
	ReservationRadiusCm.DefaultValue = 500.0f;
}

void UEnvQueryTest_DirectorReservationPenalty::RunTest(FEnvQueryInstance& QueryInstance) const
{
	UObject* QueryOwner = QueryInstance.Owner.Get();
	if (!QueryOwner)
	{
		return;
	}

	UWorld* World = QueryOwner->GetWorld();
	UEnemyCombatDirector* Director = World ? World->GetSubsystem<UEnemyCombatDirector>() : nullptr;
	if (!Director)
	{
		return;
	}

	const AActor* QueryBot = Cast<AActor>(QueryOwner);
	if (const AAIController* AIC = Cast<AAIController>(QueryOwner))
	{
		if (APawn* ControlledPawn = AIC->GetPawn())
		{
			QueryBot = ControlledPawn;
		}
	}

	ReservationRadiusCm.BindData(QueryOwner, QueryInstance.QueryID);
	const float SafeRadius = FMath::Max(100.0f, ReservationRadiusCm.GetValue());

	FloatValueMin.BindData(QueryOwner, QueryInstance.QueryID);
	const float MinThresholdValue = FloatValueMin.GetValue();

	FloatValueMax.BindData(QueryOwner, QueryInstance.QueryID);
	const float MaxThresholdValue = FloatValueMax.GetValue();

	for (FEnvQueryInstance::ItemIterator It(this, QueryInstance); It; ++It)
	{
		const FVector ItemLocation = GetItemLocation(QueryInstance, It.GetIndex());
		const float NearestDist = Director->GetNearestAllyReservedSpotDistance(QueryBot, ItemLocation);
		const float ClearanceScore = FMath::Clamp(NearestDist / SafeRadius, 0.0f, 1.0f);
		It.SetScore(TestPurpose, FilterType, ClearanceScore, MinThresholdValue, MaxThresholdValue);
	}
}

FText UEnvQueryTest_DirectorReservationPenalty::GetDescriptionTitle() const
{
	return FText::FromString(TEXT("Bot Director Reservation Penalty"));
}

FText UEnvQueryTest_DirectorReservationPenalty::GetDescriptionDetails() const
{
	return DescribeFloatTestParams();
}

// ============================================================================
// UBotEQSTestSetupLibrary
// ============================================================================

namespace BotEQSSetupInternal
{
#if WITH_EDITOR
	static bool HasReservationPenaltyTest(const UEnvQueryOption* Option)
	{
		if (!Option)
		{
			return false;
		}
		for (const UEnvQueryTest* Test : Option->Tests)
		{
			if (Test && Test->IsA<UEnvQueryTest_DirectorReservationPenalty>())
			{
				return true;
			}
		}
		return false;
	}

	static UEnvQuery* FindOrCreateQuery(const FString& PackagePath, const FName AssetName, bool& bOutCreated)
	{
		bOutCreated = false;
		const FString ObjectPath = FString::Printf(TEXT("%s.%s"), *PackagePath, *AssetName.ToString());
		if (UEnvQuery* Existing = LoadObject<UEnvQuery>(nullptr, *ObjectPath))
		{
			return Existing;
		}

		UPackage* Pkg = CreatePackage(*PackagePath);
		if (!Pkg)
		{
			return nullptr;
		}

		UEnvQuery* NewQuery = NewObject<UEnvQuery>(Pkg, UEnvQuery::StaticClass(), AssetName, RF_Public | RF_Standalone | RF_Transactional);
		if (NewQuery)
		{
			bOutCreated = true;
			FAssetRegistryModule::AssetCreated(NewQuery);
		}
		return NewQuery;
	}
#endif
}

bool UBotEQSTestSetupLibrary::BuildStage4EQSAssets()
{
#if WITH_EDITOR
	bool bAllOk = true;

	// 1. 升级 EQS_Bot_Flank (1200–2000cm + 防扎堆预订扣分)
	UEnvQuery* FlankQuery = LoadObject<UEnvQuery>(nullptr, TEXT("/Game/bps/botAI/EQS/EQS_Bot_Flank.EQS_Bot_Flank"));
	UEnvQueryTest_Trace* FlankTraceTemplate = nullptr;
	if (FlankQuery && FlankQuery->GetOptionsMutable().Num() > 0)
	{
		FlankQuery->Modify();
		for (UEnvQueryOption* Opt : FlankQuery->GetOptionsMutable())
		{
			if (!Opt)
			{
				continue;
			}
			if (UEnvQueryGenerator_Donut* Donut = Cast<UEnvQueryGenerator_Donut>(Opt->Generator))
			{
				Donut->Modify();
				Donut->InnerRadius.DefaultValue = 1200.0f;
				Donut->OuterRadius.DefaultValue = 2000.0f;
			}
			for (UEnvQueryTest* ExistingTest : Opt->Tests)
			{
				if (!FlankTraceTemplate)
				{
					if (UEnvQueryTest_Trace* TraceTest = Cast<UEnvQueryTest_Trace>(ExistingTest))
					{
						FlankTraceTemplate = TraceTest;
					}
				}
			}
			if (!BotEQSSetupInternal::HasReservationPenaltyTest(Opt))
			{
				UEnvQueryTest_DirectorReservationPenalty* ResTest = NewObject<UEnvQueryTest_DirectorReservationPenalty>(
					Opt, UEnvQueryTest_DirectorReservationPenalty::StaticClass(), NAME_None, RF_Transactional);
				ResTest->TestOrder = Opt->Tests.Num();
				ResTest->TestPurpose = EEnvTestPurpose::Score;
				ResTest->ScoringFactor.DefaultValue = 2.0f;
				ResTest->ReservationRadiusCm.DefaultValue = 500.0f;
				Opt->Tests.Add(ResTest);
			}
		}
		FlankQuery->MarkPackageDirty();
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[Stage4EQS] Missing /Game/bps/botAI/EQS/EQS_Bot_Flank"));
		bAllOk = false;
	}

	// 2. 升级 EQS_Bot_Cover (+ 防扎堆预订扣分)
	if (UEnvQuery* CoverQuery = LoadObject<UEnvQuery>(nullptr, TEXT("/Game/bps/botAI/EQS/EQS_Bot_Cover.EQS_Bot_Cover")))
	{
		CoverQuery->Modify();
		for (UEnvQueryOption* Opt : CoverQuery->GetOptionsMutable())
		{
			if (!Opt)
			{
				continue;
			}
			if (!BotEQSSetupInternal::HasReservationPenaltyTest(Opt))
			{
				UEnvQueryTest_DirectorReservationPenalty* ResTest = NewObject<UEnvQueryTest_DirectorReservationPenalty>(
					Opt, UEnvQueryTest_DirectorReservationPenalty::StaticClass(), NAME_None, RF_Transactional);
				ResTest->TestOrder = Opt->Tests.Num();
				ResTest->TestPurpose = EEnvTestPurpose::Score;
				ResTest->ScoringFactor.DefaultValue = 2.5f;
				ResTest->ReservationRadiusCm.DefaultValue = 500.0f;
				Opt->Tests.Add(ResTest);
			}
		}
		CoverQuery->MarkPackageDirty();
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[Stage4EQS] Missing /Game/bps/botAI/EQS/EQS_Bot_Cover"));
		bAllOk = false;
	}

	// 3. 创建/重建 EQS_Bot_SniperPerch (1400–3400cm Donut + LOS + 高度优势 + 防扎堆)
	{
		bool bCreated = false;
		UEnvQuery* PerchQuery = BotEQSSetupInternal::FindOrCreateQuery(
			TEXT("/Game/bps/botAI/EQS/EQS_Bot_SniperPerch"), FName("EQS_Bot_SniperPerch"), bCreated);
		if (PerchQuery)
		{
			PerchQuery->Modify();
			PerchQuery->GetOptionsMutable().Empty();

			UEnvQueryOption* Opt = NewObject<UEnvQueryOption>(PerchQuery, UEnvQueryOption::StaticClass(), NAME_None, RF_Transactional);
			UEnvQueryGenerator_Donut* Donut = NewObject<UEnvQueryGenerator_Donut>(Opt, UEnvQueryGenerator_Donut::StaticClass(), NAME_None, RF_Transactional);
			Donut->Center = UBotEQSContext_Target::StaticClass();
			Donut->InnerRadius.DefaultValue = 1400.0f;
			Donut->OuterRadius.DefaultValue = 3400.0f;
			Donut->NumberOfRings.DefaultValue = 4;
			Donut->PointOnRingSpacingMethod = EEnvQueryPointSpacingMethod::ByNumberOfPoints;
			Donut->PointsPerRing.DefaultValue = 12;
			Donut->bUseSpiralPattern = true;
			Opt->Generator = Donut;

			// Test 0: LOS 视线过滤（优先复制现有 FlankQuery 的 TraceTest 配置以确保与项目完全一致）
			UEnvQueryTest_Trace* TraceTest = FlankTraceTemplate
				? DuplicateObject<UEnvQueryTest_Trace>(FlankTraceTemplate, Opt)
				: NewObject<UEnvQueryTest_Trace>(Opt, UEnvQueryTest_Trace::StaticClass(), NAME_None, RF_Transactional);
			TraceTest->TestOrder = 0;
			TraceTest->TestPurpose = EEnvTestPurpose::Filter;
			TraceTest->Context = UBotEQSContext_Target::StaticClass();
			if (!FlankTraceTemplate)
			{
				TraceTest->TraceData.TraceChannel = ETraceTypeQuery::TraceTypeQuery1;
				TraceTest->TraceData.TraceShape = EEnvTraceShape::Line;
				TraceTest->TraceFromContext.DefaultValue = false;
				TraceTest->ItemHeightOffset.DefaultValue = 80.0f;
				TraceTest->ContextHeightOffset.DefaultValue = 60.0f;
				TraceTest->BoolValue.DefaultValue = false;
			}
			Opt->Tests.Add(TraceTest);

			// Test 1: 高度优势加分
			UEnvQueryTest_HeightAdvantage* HeightTest = NewObject<UEnvQueryTest_HeightAdvantage>(
				Opt, UEnvQueryTest_HeightAdvantage::StaticClass(), NAME_None, RF_Transactional);
			HeightTest->TestOrder = 1;
			HeightTest->TestPurpose = EEnvTestPurpose::Score;
			HeightTest->Context = UBotEQSContext_Target::StaticClass();
			HeightTest->ScoringFactor.DefaultValue = 2.8f;
			Opt->Tests.Add(HeightTest);

			// Test 2: 防扎堆预订扣分
			UEnvQueryTest_DirectorReservationPenalty* ResTest = NewObject<UEnvQueryTest_DirectorReservationPenalty>(
				Opt, UEnvQueryTest_DirectorReservationPenalty::StaticClass(), NAME_None, RF_Transactional);
			ResTest->TestOrder = 2;
			ResTest->TestPurpose = EEnvTestPurpose::Score;
			ResTest->ReservationRadiusCm.DefaultValue = 500.0f;
			ResTest->ScoringFactor.DefaultValue = 2.2f;
			Opt->Tests.Add(ResTest);

			// Test 3: 轻微偏好就近换台防满场乱跑
			UEnvQueryTest_Distance* DistSelf = NewObject<UEnvQueryTest_Distance>(
				Opt, UEnvQueryTest_Distance::StaticClass(), NAME_None, RF_Transactional);
			DistSelf->TestOrder = 3;
			DistSelf->TestPurpose = EEnvTestPurpose::Score;
			DistSelf->TestMode = EEnvTestDistance::Distance2D;
			DistSelf->DistanceTo = UEnvQueryContext_Querier::StaticClass();
			DistSelf->ScoringFactor.DefaultValue = -0.35f;
			Opt->Tests.Add(DistSelf);

			PerchQuery->GetOptionsMutable().Add(Opt);
			PerchQuery->MarkPackageDirty();
		}
		else
		{
			bAllOk = false;
		}
	}

	// 4. 创建/重建 EQS_Bot_SniperRetreat (风筝拉距 450–1100cm Donut，远离目标 >=1200cm)
	{
		bool bCreated = false;
		UEnvQuery* RetreatQuery = BotEQSSetupInternal::FindOrCreateQuery(
			TEXT("/Game/bps/botAI/EQS/EQS_Bot_SniperRetreat"), FName("EQS_Bot_SniperRetreat"), bCreated);
		if (RetreatQuery)
		{
			RetreatQuery->Modify();
			RetreatQuery->GetOptionsMutable().Empty();

			UEnvQueryOption* Opt = NewObject<UEnvQueryOption>(RetreatQuery, UEnvQueryOption::StaticClass(), NAME_None, RF_Transactional);
			UEnvQueryGenerator_Donut* Donut = NewObject<UEnvQueryGenerator_Donut>(Opt, UEnvQueryGenerator_Donut::StaticClass(), NAME_None, RF_Transactional);
			Donut->Center = UEnvQueryContext_Querier::StaticClass();
			Donut->InnerRadius.DefaultValue = 450.0f;
			Donut->OuterRadius.DefaultValue = 1100.0f;
			Donut->NumberOfRings.DefaultValue = 3;
			Donut->PointOnRingSpacingMethod = EEnvQueryPointSpacingMethod::ByNumberOfPoints;
			Donut->PointsPerRing.DefaultValue = 12;
			Donut->bUseSpiralPattern = true;
			Opt->Generator = Donut;

			// Test 0: 越远离玩家分越高，过滤 >=1200cm
			UEnvQueryTest_Distance* DistTarget = NewObject<UEnvQueryTest_Distance>(
				Opt, UEnvQueryTest_Distance::StaticClass(), NAME_None, RF_Transactional);
			DistTarget->TestOrder = 0;
			DistTarget->TestPurpose = EEnvTestPurpose::FilterAndScore;
			DistTarget->TestMode = EEnvTestDistance::Distance2D;
			DistTarget->DistanceTo = UBotEQSContext_Target::StaticClass();
			DistTarget->FilterType = EEnvTestFilterType::Minimum;
			DistTarget->FloatValueMin.DefaultValue = 1200.0f;
			DistTarget->ScoringFactor.DefaultValue = 2.5f;
			Opt->Tests.Add(DistTarget);

			// Test 1: 顺便偏好高台退路
			UEnvQueryTest_HeightAdvantage* HeightTest = NewObject<UEnvQueryTest_HeightAdvantage>(
				Opt, UEnvQueryTest_HeightAdvantage::StaticClass(), NAME_None, RF_Transactional);
			HeightTest->TestOrder = 1;
			HeightTest->TestPurpose = EEnvTestPurpose::Score;
			HeightTest->Context = UBotEQSContext_Target::StaticClass();
			HeightTest->ScoringFactor.DefaultValue = 1.2f;
			Opt->Tests.Add(HeightTest);

			// Test 2: 防扎堆预订扣分
			UEnvQueryTest_DirectorReservationPenalty* ResTest = NewObject<UEnvQueryTest_DirectorReservationPenalty>(
				Opt, UEnvQueryTest_DirectorReservationPenalty::StaticClass(), NAME_None, RF_Transactional);
			ResTest->TestOrder = 2;
			ResTest->TestPurpose = EEnvTestPurpose::Score;
			ResTest->ReservationRadiusCm.DefaultValue = 500.0f;
			ResTest->ScoringFactor.DefaultValue = 1.5f;
			Opt->Tests.Add(ResTest);

			RetreatQuery->GetOptionsMutable().Add(Opt);
			RetreatQuery->MarkPackageDirty();
		}
		else
		{
			bAllOk = false;
		}
	}

	UE_LOG(LogTemp, Display, TEXT("[Stage4EQS] BuildStage4EQSAssets finished: %s"), bAllOk ? TEXT("OK") : TEXT("PARTIAL"));
	return bAllOk;
#else
	return false;
#endif
}
