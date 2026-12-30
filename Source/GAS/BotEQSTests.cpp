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
#include "Actor/AeonixBoundingVolume.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Conditions/StateTreeCommonConditions.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "StateTree.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeEditingSubsystem.h"
#include "StateTreeEditorData.h"
#include "StateTreeState.h"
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

// ============================================================================
// Phase 3: UEnvQueryTest_CrossfireFlankAngle
// ============================================================================

UEnvQueryTest_CrossfireFlankAngle::UEnvQueryTest_CrossfireFlankAngle(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	TargetContext = UBotEQSContext_Target::StaticClass();
	Cost = EEnvTestCost::Low;
	ValidItemType = UEnvQueryItemType_VectorBase::StaticClass();
	SetWorkOnFloatValues(true);
	TestPurpose = EEnvTestPurpose::Score;
	ClampMinType = EEnvQueryTestClamping::SpecifiedValue;
	ClampMaxType = EEnvQueryTestClamping::SpecifiedValue;
	ScoreClampMin.DefaultValue = 0.0f;
	ScoreClampMax.DefaultValue = 1.0f;
}

void UEnvQueryTest_CrossfireFlankAngle::RunTest(FEnvQueryInstance& QueryInstance) const
{
	UObject* QueryOwner = QueryInstance.Owner.Get();
	if (!QueryOwner)
	{
		return;
	}

	UWorld* World = QueryOwner->GetWorld();
	const UEnemyCombatDirector* Director = World ? World->GetSubsystem<UEnemyCombatDirector>() : nullptr;

	const AActor* QueryBot = Cast<AActor>(QueryOwner);
	if (const AAIController* AIC = Cast<AAIController>(QueryOwner))
	{
		if (APawn* ControlledPawn = AIC->GetPawn())
		{
			QueryBot = ControlledPawn;
		}
	}

	TArray<AActor*> TargetActors;
	if (!QueryInstance.PrepareContext(TargetContext, TargetActors) || TargetActors.Num() == 0 || !IsValid(TargetActors[0]))
	{
		return;
	}

	const AActor* TargetActor = TargetActors[0];
	const FVector TargetLoc = TargetActor->GetActorLocation();
	FVector RefAxis2D = TargetActor->GetActorForwardVector().GetSafeNormal2D();

	EBotSquadRole Role = EBotSquadRole::Auto;
	if (Director && QueryBot)
	{
		Role = Director->GetAssignedSquadRole(QueryBot);
		if (const AActor* Anchor = Director->GetCurrentAnchorBot(); Anchor && Anchor != QueryBot)
		{
			const FVector ToAnchor = (Anchor->GetActorLocation() - TargetLoc).GetSafeNormal2D();
			if (!ToAnchor.IsNearlyZero())
			{
				RefAxis2D = ToAnchor;
			}
		}
	}
	if (RefAxis2D.IsNearlyZero())
	{
		RefAxis2D = FVector::ForwardVector;
	}

	FloatValueMin.BindData(QueryOwner, QueryInstance.QueryID);
	const float MinThresholdValue = FloatValueMin.GetValue();
	FloatValueMax.BindData(QueryOwner, QueryInstance.QueryID);
	const float MaxThresholdValue = FloatValueMax.GetValue();

	for (FEnvQueryInstance::ItemIterator It(this, QueryInstance); It; ++It)
	{
		const FVector ItemLoc = GetItemLocation(QueryInstance, It.GetIndex());
		const FVector ToItem2D = (ItemLoc - TargetLoc).GetSafeNormal2D();
		if (ToItem2D.IsNearlyZero())
		{
			It.SetScore(TestPurpose, FilterType, 0.5f, MinThresholdValue, MaxThresholdValue);
			continue;
		}

		const float AngleDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(RefAxis2D, ToItem2D), -1.0f, 1.0f)));
		float Score = 0.5f;
		if (Role == EBotSquadRole::Flanker)
		{
			// 45°~135° 为最佳交叉火力侧翼区
			if (AngleDeg >= 45.0f && AngleDeg <= 135.0f)
			{
				Score = 1.0f;
			}
			else
			{
				const float DistFromBand = AngleDeg < 45.0f ? (45.0f - AngleDeg) : (AngleDeg - 135.0f);
				Score = FMath::Clamp(1.0f - (DistFromBand / 45.0f) * 0.8f, 0.2f, 1.0f);
			}
		}
		else if (Role == EBotSquadRole::Anchor)
		{
			// 火力锚点偏向正面压制线 (0°~45°)
			Score = (AngleDeg <= 45.0f)
				? 1.0f
				: FMath::Clamp(1.0f - ((AngleDeg - 45.0f) / 90.0f) * 0.65f, 0.35f, 1.0f);
		}
		It.SetScore(TestPurpose, FilterType, Score, MinThresholdValue, MaxThresholdValue);
	}
}

FText UEnvQueryTest_CrossfireFlankAngle::GetDescriptionTitle() const
{
	return FText::FromString(TEXT("Bot Crossfire Flank Angle (45-135 deg)"));
}

FText UEnvQueryTest_CrossfireFlankAngle::GetDescriptionDetails() const
{
	return DescribeFloatTestParams();
}

bool UBotEQSTestSetupLibrary::BuildPhase3EQSAssets()
{
#if WITH_EDITOR
	bool bOk = BuildStage4EQSAssets();
	if (UEnvQuery* FlankQuery = LoadObject<UEnvQuery>(nullptr, TEXT("/Game/bps/botAI/EQS/EQS_Bot_Flank.EQS_Bot_Flank")))
	{
		FlankQuery->Modify();
		for (UEnvQueryOption* Opt : FlankQuery->GetOptionsMutable())
		{
			if (!Opt)
			{
				continue;
			}
			bool bHasCrossfire = false;
			for (const UEnvQueryTest* T : Opt->Tests)
			{
				if (T && T->IsA<UEnvQueryTest_CrossfireFlankAngle>())
				{
					bHasCrossfire = true;
					break;
				}
			}
			if (!bHasCrossfire)
			{
				UEnvQueryTest_CrossfireFlankAngle* CFTest = NewObject<UEnvQueryTest_CrossfireFlankAngle>(
					Opt, UEnvQueryTest_CrossfireFlankAngle::StaticClass(), NAME_None, RF_Transactional);
				CFTest->TestOrder = Opt->Tests.Num();
				CFTest->TestPurpose = EEnvTestPurpose::Score;
				CFTest->ScoringFactor.DefaultValue = 1.8f;
				Opt->Tests.Add(CFTest);
			}
		}
		FlankQuery->MarkPackageDirty();
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[Phase3EQS] Missing /Game/bps/botAI/EQS/EQS_Bot_Flank"));
		bOk = false;
	}
	return bOk;
#else
	return false;
#endif
}

bool UBotEQSTestSetupLibrary::UpgradePhase3StateTreeArena()
{
#if WITH_EDITOR
	UStateTree* StateTree = LoadObject<UStateTree>(nullptr, TEXT("/Game/bps/botAI/ST_Enemy_Arena.ST_Enemy_Arena"));
	if (!StateTree)
	{
		UE_LOG(LogTemp, Error, TEXT("[Phase3ST] Failed to load ST_Enemy_Arena"));
		return false;
	}

	UStateTreeEditorData* EditorData = Cast<UStateTreeEditorData>(StateTree->EditorData);
	if (!EditorData || EditorData->Evaluators.Num() == 0 || EditorData->SubTrees.Num() == 0)
	{
		UE_LOG(LogTemp, Error, TEXT("[Phase3ST] Invalid StateTreeEditorData / Evaluators / SubTrees"));
		return false;
	}

	const FStateTreeEditorNode& EvalNode = EditorData->Evaluators[0];
	UStateTreeState* RootState = EditorData->SubTrees[0];
	if (!RootState)
	{
		UE_LOG(LogTemp, Error, TEXT("[Phase3ST] Root state missing"));
		return false;
	}

	// UE 5.8 Bug UE-384337 铁律：严禁在非叶父节点挂 Task！
	if (RootState->Tasks.Num() > 0)
	{
		UE_LOG(LogTemp, Error, TEXT("[Phase3ST] UE-384337 guard FAILED: Root state has %d Tasks!"), RootState->Tasks.Num());
		return false;
	}

	auto HasBindingToProperty = [EditorData](const FGuid& TargetStructID, const FString& TargetPropName) -> bool
	{
		const FStateTreeEditorPropertyBindings* Bindings = EditorData->GetPropertyEditorBindings();
		if (!Bindings)
		{
			return false;
		}
		FPropertyBindingPath TargetPath;
		TargetPath.SetStructID(TargetStructID);
		if (!TargetPath.FromString(TargetPropName))
		{
			return false;
		}
		return Bindings->HasBinding(TargetPath);
	};

	UStateTreeState* AttackState = nullptr;
	UStateTreeState* PositioningState = nullptr;
	for (UStateTreeState* Child : RootState->Children)
	{
		if (!Child)
		{
			continue;
		}
		if (Child->Name == FName("state:Attack"))
		{
			AttackState = Child;
		}
		else if (Child->Name == FName("state:Positioning"))
		{
			PositioningState = Child;
		}
	}

	if (!AttackState || !PositioningState)
	{
		UE_LOG(LogTemp, Error, TEXT("[Phase3ST] Missing state:Attack (%d) or state:Positioning (%d)"), AttackState != nullptr, PositioningState != nullptr);
		return false;
	}

	EditorData->Modify();
	AttackState->Modify();
	PositioningState->Modify();

	// 1. 给 state:Attack 幂等追加 EnterCondition: bCanAttemptAttack == true
	bool bAttackGateBound = false;
	for (const FStateTreeEditorNode& Cond : AttackState->EnterConditions)
	{
		if (HasBindingToProperty(Cond.ID, TEXT("bLeft")) && Cond.Instance.GetPtr<FStateTreeCompareBoolConditionInstanceData>()
			&& Cond.Instance.GetPtr<FStateTreeCompareBoolConditionInstanceData>()->bRight)
		{
			if (const FStateTreeEditorPropertyBindings* Bindings = EditorData->GetPropertyEditorBindings())
			{
				FPropertyBindingPath CheckPath;
				CheckPath.SetStructID(Cond.ID);
				if (CheckPath.FromString(TEXT("bLeft")))
				{
					if (const FPropertyBindingPath* SrcPath = Bindings->GetBindingSource(CheckPath))
					{
						if (SrcPath->ToString().Contains(TEXT("bCanAttemptAttack")))
						{
							bAttackGateBound = true;
							break;
						}
					}
				}
			}
		}
	}

	if (!bAttackGateBound)
	{
		TStateTreeEditorNode<FStateTreeCompareBoolCondition>& CondNode = AttackState->AddEnterCondition<FStateTreeCompareBoolCondition>();
		CondNode.ExpressionOperand = EStateTreeExpressionOperand::And;
		if (FStateTreeCompareBoolConditionInstanceData* Inst = CondNode.Instance.GetMutablePtr<FStateTreeCompareBoolConditionInstanceData>())
		{
			Inst->bRight = true;
		}
		if (!EditorData->AddPropertyBinding(EvalNode, TEXT("bCanAttemptAttack"), CondNode, TEXT("bLeft")))
		{
			UE_LOG(LogTemp, Error, TEXT("[Phase3ST] Failed to bind Eval.bCanAttemptAttack -> state:Attack EnterCondition.bLeft (ensure STE_EnemyCombatContext has bool bCanAttemptAttack!)"));
			return false;
		}
	}

	// 2. 给 state:Positioning 的 OnTick -> state:Attack 过渡加门控 + 延迟收紧为 0.55s
	bool bTransFound = false;
	for (FStateTreeTransition& Trans : PositioningState->Transitions)
	{
		if (Trans.Trigger == EStateTreeTransitionTrigger::OnTick && Trans.State.Name == FName("state:Attack"))
		{
			bTransFound = true;
			Trans.bDelayTransition = true;
			Trans.DelayDuration = 0.55f;

			bool bTransGateBound = false;
			if (const FStateTreeEditorPropertyBindings* Bindings = EditorData->GetPropertyEditorBindings())
			{
				for (const FStateTreeEditorNode& Cond : Trans.Conditions)
				{
					FPropertyBindingPath CheckPath;
					CheckPath.SetStructID(Cond.ID);
					if (CheckPath.FromString(TEXT("bLeft")))
					{
						if (const FPropertyBindingPath* SrcPath = Bindings->GetBindingSource(CheckPath))
						{
							if (SrcPath->ToString().Contains(TEXT("bCanAttemptAttack")))
							{
								bTransGateBound = true;
								break;
							}
						}
					}
				}
			}

			if (!bTransGateBound)
			{
				TStateTreeEditorNode<FStateTreeCompareBoolCondition>& CondNode = Trans.AddConditionWithOuter<FStateTreeCompareBoolCondition>(PositioningState);
				CondNode.ExpressionOperand = EStateTreeExpressionOperand::And;
				if (FStateTreeCompareBoolConditionInstanceData* Inst = CondNode.Instance.GetMutablePtr<FStateTreeCompareBoolConditionInstanceData>())
				{
					Inst->bRight = true;
				}
				if (!EditorData->AddPropertyBinding(EvalNode, TEXT("bCanAttemptAttack"), CondNode, TEXT("bLeft")))
				{
					UE_LOG(LogTemp, Error, TEXT("[Phase3ST] Failed to bind Eval.bCanAttemptAttack -> Positioning->Attack Condition.bLeft"));
					return false;
				}
			}
			break;
		}
	}

	if (!bTransFound)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Phase3ST] OnTick -> state:Attack transition not found on state:Positioning"));
	}

	UStateTreeEditingSubsystem::MarkAsModified(StateTree);
	FStateTreeCompilerLog Log;
	const bool bCompiled = UStateTreeEditingSubsystem::CompileStateTree(StateTree, Log);
	UE_LOG(LogTemp, Display, TEXT("[Phase3ST] CompileStateTree -> %s"), bCompiled ? TEXT("SUCCESS") : TEXT("FAILED"));
	if (!bCompiled)
	{
		Log.DumpToLog(LogTemp);
	}
	StateTree->MarkPackageDirty();
	return bCompiled;
#else
	return false;
#endif
}

int32 UBotEQSTestSetupLibrary::BakeAeonixVolumesInCurrentLevel()
{
#if WITH_EDITOR
	if (!GEditor)
	{
		return 0;
	}

	UWorld* EditorWorld = GEditor->GetEditorWorldContext().World();
	if (!EditorWorld)
	{
		return 0;
	}

	int32 BakedCount = 0;
	for (TActorIterator<AAeonixBoundingVolume> It(EditorWorld); It; ++It)
	{
		AAeonixBoundingVolume* Vol = *It;
		if (!IsValid(Vol))
		{
			continue;
		}
		Vol->Modify();
		Vol->UpdateBounds();
		const bool bOk = Vol->Generate();
		Vol->MarkPackageDirty();
		UE_LOG(LogTemp, Display, TEXT("[Phase4Aeonix] Baked %s -> %s (HasData=%d)"),
			*Vol->GetName(),
			bOk ? TEXT("OK") : TEXT("FAILED"),
			Vol->HasData() ? 1 : 0);
		if (bOk)
		{
			BakedCount++;
		}
	}
	return BakedCount;
#else
	return 0;
#endif
}
