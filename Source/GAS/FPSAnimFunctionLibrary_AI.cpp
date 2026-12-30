// Copyright Epic Games, Inc. All Rights Reserved.

#include "FPSAnimFunctionLibrary.h"
#include "CollisionQueryParams.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/HitResult.h"
#include "DrawDebugHelpers.h"
#include "AbilitySystemInterface.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "DoomAttributeSet.h"
#include "DoomBaseCharacter.h"
#include "DroneFlightComponent.h"
#include "EnemyAnimBase.h"
#include "SpiderSwarmMovementComponent.h"
#include "EnemyCombatDirector.h"
#include "GASDevDebugSubsystem.h"
#include "BotEQSContexts.h"
#include "BotTacticalProfile.h"
#include "GASCoreAssetSettings.h"
#include "GA_Bot_ToggleDeployStance.h"
#include "EnvironmentQuery/EnvQuery.h"
#include "AIController.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationSystem.h"
#include "NavFilters/NavigationQueryFilter.h"
#include "EngineUtils.h"
#include "VisualLogger/VisualLogger.h"

// ----------------------------------------------------------------------------
// 单节点视线遮挡与前向夹角对准检测 (CFLF_CheckAimAndLineOfSight)
// ----------------------------------------------------------------------------
void UFPSAnimFunctionLibrary::CFLF_CheckAimAndLineOfSight(
	AActor* SourceActor,
	AActor* TargetActor,
	float MaxAngleDegrees,
	bool& bHasLineOfSight,
	bool& bIsAimAligned)
{
	bHasLineOfSight = false;
	bIsAimAligned = false;

	if (!SourceActor || !TargetActor)
	{
		return;
	}

	UWorld* World = SourceActor->GetWorld();
	if (!World)
	{
		return;
	}

	// 1. 计算视线起点（眼睛高度）与终点（目标胸部高度）
	FVector StartLoc = SourceActor->GetActorLocation();
	if (const APawn* SourcePawn = Cast<APawn>(SourceActor))
	{
		const float EyeHeight = SourcePawn->BaseEyeHeight > 0.0f ? SourcePawn->BaseEyeHeight : 50.0f;
		StartLoc.Z += EyeHeight;
	}
	else
	{
		StartLoc.Z += 50.0f;
	}

	FVector TargetLoc = TargetActor->GetActorLocation();
	if (const APawn* TargetPawn = Cast<APawn>(TargetActor))
	{
		const float TargetEye = TargetPawn->BaseEyeHeight > 0.0f ? TargetPawn->BaseEyeHeight * 0.7f : 35.0f;
		TargetLoc.Z += TargetEye;
	}
	else
	{
		TargetLoc.Z += 35.0f;
	}

	// 2. 射线遮挡检测 (ECC_Visibility)
	FHitResult HitResult;
	FCollisionQueryParams TraceParams(TEXT("CheckLineOfSight"), false, SourceActor);
	TraceParams.AddIgnoredActor(SourceActor);

	const bool bHit = World->LineTraceSingleByChannel(
		HitResult,
		StartLoc,
		TargetLoc,
		ECC_Visibility,
		TraceParams
	);

	if (!bHit || HitResult.GetActor() == TargetActor)
	{
		bHasLineOfSight = true;
	}

	// 3. 计算前向对准水平夹角 (仅在水平 XY 平面计算，防止高低差误判朝向)
	const FVector ToTarget2D = (TargetLoc - StartLoc).GetSafeNormal2D();
	const FVector Forward2D = SourceActor->GetActorForwardVector().GetSafeNormal2D();

	const float Dot = FVector::DotProduct(Forward2D, ToTarget2D);
	const float Threshold = FMath::Cos(FMath::DegreesToRadians(MaxAngleDegrees));

	bIsAimAligned = (Dot >= Threshold);
}

// ----------------------------------------------------------------------------
// 战斗姿态两态迟滞防抖计算 (CFLF_EvaluateCombatStance)
// ----------------------------------------------------------------------------
void UFPSAnimFunctionLibrary::CFLF_EvaluateCombatStance(
	const AActor* SourceActor,
	const AActor* TargetActor,
	float EngageRange,
	float DisengageRange,
	bool bCurrentStance,
	bool bHasLineOfSight,
	bool& bNewStance,
	float& OutDistance2D)
{
	bNewStance = bCurrentStance;
	OutDistance2D = 0.0f;

	if (!SourceActor || !TargetActor)
	{
		bNewStance = false;
		return;
	}

	// 1. 计算忽略 Z 轴的纯水平 2D 距离（防止玩家跳跃或高低差误判）
	const FVector SLoc = SourceActor->GetActorLocation();
	const FVector TLoc = TargetActor->GetActorLocation();
	OutDistance2D = FVector2D::Distance(FVector2D(SLoc.X, SLoc.Y), FVector2D(TLoc.X, TLoc.Y));

	// 2. 迟滞缓冲区安全保护（若策划手抖把 Disengage 填得比 Engage 还小，自动取最大值形成防抖带）
	const float SafeDisengageRange = FMath::Max(DisengageRange, EngageRange);

	// 3. 两态迟滞状态机
	if (!bCurrentStance)
	{
		// 当前正在追击 (Approach) -> 只有当进入射程且具有视线时，才切换为站定输出
		if (OutDistance2D <= EngageRange && bHasLineOfSight)
		{
			bNewStance = true;
		}
	}
	else
	{
		// 当前正在站定输出 (Combat Stance) -> 只有当彻底脱离缓冲射程，或者完全丢失视线时，才切回追击
		if (OutDistance2D > SafeDisengageRange || !bHasLineOfSight)
		{
			bNewStance = false;
		}
	}
}

// ----------------------------------------------------------------------------
// 单节点采集敌人战斗态势聚合快照 (CFLF_GetEnemyCombatInfo)
// ----------------------------------------------------------------------------
FEnemyCombatInfo UFPSAnimFunctionLibrary::CFLF_GetEnemyCombatInfo(
	const AActor* EnemyActor,
	const AActor* TargetActor,
	float PlayerViewHalfAngleDeg)
{
	FEnemyCombatInfo OutInfo;

	if (!EnemyActor || !TargetActor)
	{
		return OutInfo;
	}

	UWorld* World = EnemyActor->GetWorld();
	if (!World)
	{
		return OutInfo;
	}

	const FVector EnemyLoc = EnemyActor->GetActorLocation();
	const FVector TargetLoc = TargetActor->GetActorLocation();

	// 1. 水平 2D 距离（忽略 Z 轴高低差）
	OutInfo.Distance2D = FVector2D::Distance(FVector2D(EnemyLoc.X, EnemyLoc.Y), FVector2D(TargetLoc.X, TargetLoc.Y));

	// 2. 高低差 (目标 Z - 自身 Z)
	OutInfo.HeightDiff = TargetLoc.Z - EnemyLoc.Z;

	// 3. 怪物正前方与目标方向的水平夹角（0° ~ 180°）
	const FVector Forward2D = EnemyActor->GetActorForwardVector().GetSafeNormal2D();
	const FVector ToTarget2D = (TargetLoc - EnemyLoc).GetSafeNormal2D();
	const float Dot = FMath::Clamp(FVector::DotProduct(Forward2D, ToTarget2D), -1.0f, 1.0f);
	OutInfo.AngleToTarget = FMath::RadiansToDegrees(FMath::Acos(Dot));

	// 4. 视线遮挡检测 (ECC_Visibility，眼睛到目标胸部)
	FVector StartLoc = EnemyLoc;
	if (const APawn* EnemyPawn = Cast<APawn>(EnemyActor))
	{
		const float EyeHeight = EnemyPawn->BaseEyeHeight > 0.0f ? EnemyPawn->BaseEyeHeight : 50.0f;
		StartLoc.Z += EyeHeight;
	}
	else
	{
		StartLoc.Z += 50.0f;
	}

	FVector TraceEndLoc = TargetLoc;
	if (const APawn* TargetPawn = Cast<APawn>(TargetActor))
	{
		const float TargetEye = TargetPawn->BaseEyeHeight > 0.0f ? TargetPawn->BaseEyeHeight * 0.7f : 35.0f;
		TraceEndLoc.Z += TargetEye;
	}
	else
	{
		TraceEndLoc.Z += 35.0f;
	}

	FHitResult HitResult;
	FCollisionQueryParams TraceParams(TEXT("CombatInfo_LOS"), false, EnemyActor);
	TraceParams.AddIgnoredActor(EnemyActor);

	const bool bHit = World->LineTraceSingleByChannel(
		HitResult,
		StartLoc,
		TraceEndLoc,
		ECC_Visibility,
		TraceParams
	);

	OutInfo.bHasLineOfSight = (!bHit || HitResult.GetActor() == TargetActor);

	// 4b. 头顶抛物线净空检测（两段射线：起跳肩高 -> 弧顶 -> 目标上方），解决低矮管道/屋檐卡视线不出招
	if (OutInfo.bHasLineOfSight)
	{
		OutInfo.bHasArcClearance = true;
	}
	else
	{
		FVector ApexLoc = (EnemyLoc + TargetLoc) * 0.5f;
		ApexLoc.Z = FMath::Max(EnemyLoc.Z, TargetLoc.Z) + FMath::Max(165.0f, 100.0f + 0.12f * OutInfo.Distance2D);

		FCollisionQueryParams ArcTraceParams(TEXT("CombatInfo_ArcClearance"), false, EnemyActor);
		ArcTraceParams.AddIgnoredActor(EnemyActor);
		ArcTraceParams.AddIgnoredActor(TargetActor);

		FHitResult ArcHit1;
		FHitResult ArcHit2;
		const bool bHit1 = World->LineTraceSingleByChannel(ArcHit1, EnemyLoc + FVector(0.0f, 0.0f, 60.0f), ApexLoc, ECC_Visibility, ArcTraceParams);
		const bool bHit2 = !bHit1 && World->LineTraceSingleByChannel(ArcHit2, ApexLoc, TargetLoc + FVector(0.0f, 0.0f, 50.0f), ECC_Visibility, ArcTraceParams);
		OutInfo.bHasArcClearance = (!bHit1 && !bHit2);
	}

	// 5. 自身是否处于玩家摄像机前方半角视野内 (bInPlayerView)
	FVector CamLoc = TargetLoc;
	FVector CamForward = TargetActor->GetActorForwardVector();

	if (const APawn* TargetPawn = Cast<APawn>(TargetActor))
	{
		if (const APlayerController* PC = Cast<APlayerController>(TargetPawn->GetController()))
		{
			if (PC->PlayerCameraManager)
			{
				CamLoc = PC->PlayerCameraManager->GetCameraLocation();
				CamForward = PC->PlayerCameraManager->GetCameraRotation().Vector();
			}
		}
	}

	const FVector DirToEnemy = (EnemyLoc - CamLoc).GetSafeNormal();
	const float CamDot = FVector::DotProduct(CamForward, DirToEnemy);
	const float CamThreshold = FMath::Cos(FMath::DegreesToRadians(PlayerViewHalfAngleDeg));
	OutInfo.bInPlayerView = (CamDot >= CamThreshold);

	// 6. 安全读取自身生命值百分比 (Health / MaxHealth)
	float HealthPercent = 1.0f;
	if (const IAbilitySystemInterface* ASI = Cast<IAbilitySystemInterface>(EnemyActor))
	{
		if (UAbilitySystemComponent* ASC = ASI->GetAbilitySystemComponent())
		{
			if (const UDoomAttributeSet* AttrSet = ASC->GetSet<UDoomAttributeSet>())
			{
				const float MaxHP = AttrSet->GetMaxHealth();
				if (MaxHP > 0.0f)
				{
					HealthPercent = FMath::Clamp(AttrSet->GetHealth() / MaxHP, 0.0f, 1.0f);
				}
			}
		}
	}
	OutInfo.SelfHealthPercent = HealthPercent;

	return OutInfo;
}

// ----------------------------------------------------------------------------
// 招式配置表加权筛选与决策 (CFLF_PickBestEnemyMove)
// ----------------------------------------------------------------------------
bool UFPSAnimFunctionLibrary::CFLF_PickBestEnemyMove(
	const UEnemyMovesetData* MovesetData,
	const FEnemyCombatInfo& CombatInfo,
	const UAbilitySystemComponent* EnemyASC,
	const TMap<FGameplayTag, float>& LastUsedTimeMap,
	float CurrentWorldTime,
	FEnemyMoveRule& OutSelectedMove)
{
	OutSelectedMove = FEnemyMoveRule();

	if (!MovesetData || MovesetData->Moves.Num() == 0)
	{
		return false;
	}

	// 禁空开火锁：地面 Bot 处于 Falling 或抛物线跃迁中时禁止抽招（飞行无人机 MOVE_Flying 不受影响）
	if (EnemyASC)
	{
		if (const AActor* Avatar = EnemyASC->GetAvatarActor())
		{
			if (CFLF_IsBotAirborneOrLaunching(Avatar))
			{
				return false;
			}
		}
	}

	struct FMoveCandidate
	{
		int32 Index;
		float Weight;
	};

	TArray<FMoveCandidate> Candidates;
	float TotalWeight = 0.0f;
	static const FGameplayTag KamikazeMoveTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.Kamikaze"), false);
	const AActor* SelfAvatar = EnemyASC ? EnemyASC->GetAvatarActor() : nullptr;
	const UDroneFlightComponent* SelfDrone = SelfAvatar ? SelfAvatar->FindComponentByClass<UDroneFlightComponent>() : nullptr;
	const USpiderSwarmMovementComponent* SelfSpider = SelfAvatar ? SelfAvatar->FindComponentByClass<USpiderSwarmMovementComponent>() : nullptr;

	for (int32 i = 0; i < MovesetData->Moves.Num(); ++i)
	{
		const FEnemyMoveRule& Rule = MovesetData->Moves[i];

		// 1. 2D 距离区间校验
		if (CombatInfo.Distance2D < Rule.MinDistance || CombatInfo.Distance2D > Rule.MaxDistance)
		{
			continue;
		}

		// 2. 水平夹角区间校验 (0°~180°)
		if (CombatInfo.AngleToTarget < Rule.MinFrontAngle || CombatInfo.AngleToTarget > Rule.MaxFrontAngle)
		{
			continue;
		}

		// 2b. 高低差区间校验 (Target.Z - Self.Z)
		if (CombatInfo.HeightDiff < Rule.MinHeightDiff || CombatInfo.HeightDiff > Rule.MaxHeightDiff)
		{
			continue;
		}

		// 2c. 视线或抛物线越障净空校验
		if (Rule.bRequireLineOfSight)
		{
			const bool bClearSight = CombatInfo.bHasLineOfSight || (Rule.bAllowArcObstacleBypass && CombatInfo.bHasArcClearance);
			if (!bClearSight)
			{
				continue;
			}
		}

		// 3. 自身血量比例阶段校验
		if (CombatInfo.SelfHealthPercent < Rule.MinHealthPercent || CombatInfo.SelfHealthPercent > Rule.MaxHealthPercent)
		{
			continue;
		}

		// 4. 单招独立冷却校验 (CurrentWorldTime - LastUsedTime >= CooldownSeconds)
		if (Rule.CooldownSeconds > 0.0f && Rule.MoveTag.IsValid())
		{
			if (const float* LastUsedTime = LastUsedTimeMap.Find(Rule.MoveTag))
			{
				if (CurrentWorldTime - *LastUsedTime < Rule.CooldownSeconds)
				{
					continue; // 尚在冷却中
				}
			}
		}

		// 5. 白名单标签匹配 (RequiredTags: 怪物 ASC 必须全包含)
		if (Rule.RequiredTags.Num() > 0)
		{
			if (!EnemyASC || !EnemyASC->HasAllMatchingGameplayTags(Rule.RequiredTags))
			{
				continue;
			}
		}

		// 6. 黑名单标签匹配 (BlockedTags: 怪物 ASC 拥有任一则禁用)
		if (Rule.BlockedTags.Num() > 0)
		{
			if (EnemyASC && EnemyASC->HasAnyMatchingGameplayTags(Rule.BlockedTags))
			{
				continue;
			}
		}

		// 6b. Phase 2 变体/前置距离门控（Kamikaze 无人机 3 原型 & 蜘蛛短引信贴脸变体）
		if (KamikazeMoveTag.IsValid() && Rule.MoveTag == KamikazeMoveTag)
		{
			if (SelfDrone && SelfDrone->bIsKamikazeDrone && !SelfDrone->IsReadyToTriggerKamikazeDiveAtDistance(CombatInfo.Distance2D))
			{
				continue;
			}
			if (SelfSpider && SelfSpider->GetSpiderVariant() == ESpiderKamikazeVariant::InstantProximity && Rule.MinDistance >= 200.0f)
			{
				continue;
			}
		}

		// 7. 合法候选入池
		const float MoveWeight = FMath::Max(0.001f, Rule.Weight);
		Candidates.Add({ i, MoveWeight });
		TotalWeight += MoveWeight;
	}

	if (Candidates.Num() == 0)
	{
		return false;
	}

	// 加权随机抽选
	const float RandomVal = FMath::FRandRange(0.0f, TotalWeight);
	float CurrentWeightSum = 0.0f;

	for (const FMoveCandidate& Candidate : Candidates)
	{
		CurrentWeightSum += Candidate.Weight;
		if (RandomVal <= CurrentWeightSum)
		{
			OutSelectedMove = MovesetData->Moves[Candidate.Index];
			return true;
		}
	}

	// 浮点累加兜底：选择最后一个合法候选
	OutSelectedMove = MovesetData->Moves[Candidates.Last().Index];
	return true;
}

// ----------------------------------------------------------------------------
// 单节点查找指定范围内的最近活体敌对目标 (CFLF_FindNearestHostileTarget)
// ----------------------------------------------------------------------------
AActor* UFPSAnimFunctionLibrary::CFLF_FindNearestHostileTarget(
	AActor* SelfBot,
	float MaxSearchRadius,
	bool bRequireLineOfSight)
{
	if (!SelfBot)
	{
		return nullptr;
	}

	UWorld* World = SelfBot->GetWorld();
	if (!World)
	{
		return nullptr;
	}

	const FVector SelfLoc = SelfBot->GetActorLocation();

	// 1. 获取搜索发起者自身的阵营信息
	UAbilitySystemComponent* SelfASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(SelfBot);
	const FGameplayTag PlayerTag = FGameplayTag::RequestGameplayTag(FName("Team.Player"), false);
	const FGameplayTag EnemyTag = FGameplayTag::RequestGameplayTag(FName("Team.Enemy"), false);

	bool bSelfIsPlayer = false;
	bool bSelfIsEnemy = false;
	if (SelfASC)
	{
		bSelfIsPlayer = SelfASC->HasMatchingGameplayTag(PlayerTag);
		bSelfIsEnemy = SelfASC->HasMatchingGameplayTag(EnemyTag);
	}
	else if (const APawn* SelfPawn = Cast<APawn>(SelfBot))
	{
		bSelfIsPlayer = SelfPawn->IsPlayerControlled();
		bSelfIsEnemy = !bSelfIsPlayer;
	}

	AActor* BestTarget = nullptr;
	float BestDistSq = MaxSearchRadius > 0.0f ? FMath::Square(MaxSearchRadius) : FLT_MAX;

	const FGameplayTag DeadTag = FGameplayTag::RequestGameplayTag(FName("State.Dead"), false);

	// 2. 遍历世界中所有活体 Pawn
	for (TActorIterator<APawn> It(World); It; ++It)
	{
		APawn* Candidate = *It;
		if (!Candidate || Candidate == SelfBot)
		{
			continue;
		}

		// 3. 过滤已死亡目标 (bIsDead 标记 / State.Dead 标签 / Health <= 0)
		if (const ADoomBaseCharacter* BaseChar = Cast<ADoomBaseCharacter>(Candidate))
		{
			if (BaseChar->bIsDead)
			{
				continue;
			}
		}

		UAbilitySystemComponent* TargetASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Candidate);
		if (TargetASC)
		{
			if (DeadTag.IsValid() && TargetASC->HasMatchingGameplayTag(DeadTag))
			{
				continue;
			}

			if (const UDoomAttributeSet* AttrSet = TargetASC->GetSet<UDoomAttributeSet>())
			{
				if (AttrSet->GetHealth() <= 0.0f)
				{
					continue;
				}
			}
		}

		// 4. 判定是否为敌对目标 (Team.Player vs Team.Enemy)
		bool bCandidateIsPlayer = false;
		bool bCandidateIsEnemy = false;
		if (TargetASC)
		{
			bCandidateIsPlayer = TargetASC->HasMatchingGameplayTag(PlayerTag);
			bCandidateIsEnemy = TargetASC->HasMatchingGameplayTag(EnemyTag);
		}
		else
		{
			bCandidateIsPlayer = Candidate->IsPlayerControlled();
			bCandidateIsEnemy = !bCandidateIsPlayer;
		}

		// 敌对关系判定：双方阵营互斥
		bool bIsHostile = false;
		if (bSelfIsPlayer && bCandidateIsEnemy)
		{
			bIsHostile = true;
		}
		else if (bSelfIsEnemy && bCandidateIsPlayer)
		{
			bIsHostile = true;
		}

		if (!bIsHostile)
		{
			continue;
		}

		// 5. 纯水平 2D 距离过滤
		const FVector CandLoc = Candidate->GetActorLocation();
		const float DistSq2D = FVector2D::DistSquared(FVector2D(SelfLoc.X, SelfLoc.Y), FVector2D(CandLoc.X, CandLoc.Y));
		if (DistSq2D > BestDistSq)
		{
			continue;
		}

		// 6. 可选的视线检测 (ECC_Visibility，眼睛到胸部)
		if (bRequireLineOfSight)
		{
			FVector StartLoc = SelfLoc;
			StartLoc.Z += (Cast<APawn>(SelfBot) && Cast<APawn>(SelfBot)->BaseEyeHeight > 0.0f) ? Cast<APawn>(SelfBot)->BaseEyeHeight : 50.0f;

			FVector EndLoc = CandLoc;
			EndLoc.Z += (Candidate->BaseEyeHeight > 0.0f) ? Candidate->BaseEyeHeight * 0.7f : 35.0f;

			FHitResult HitResult;
			FCollisionQueryParams TraceParams(TEXT("FindHostile_LOS"), false, SelfBot);
			TraceParams.AddIgnoredActor(SelfBot);

			const bool bHit = World->LineTraceSingleByChannel(HitResult, StartLoc, EndLoc, ECC_Visibility, TraceParams);
			if (bHit && HitResult.GetActor() != Candidate)
			{
				continue; // 视线被阻挡
			}
		}

		BestDistSq = DistSq2D;
		BestTarget = Candidate;
	}

	return BestTarget;
}

// ----------------------------------------------------------------------------
// 闭式物理抛物线跃迁速度解算 (CFLF_CalculateArcLaunchVelocity)
// ----------------------------------------------------------------------------
bool UFPSAnimFunctionLibrary::CFLF_CalculateArcLaunchVelocity(
	const ACharacter* Character,
	FVector StartLocation,
	FVector TargetLocation,
	float MinApexClearanceCm,
	float MaxLaunchSpeed,
	FVector& OutLaunchVelocity,
	float& OutFlightTimeSeconds)
{
	OutLaunchVelocity = FVector::ZeroVector;
	OutFlightTimeSeconds = 0.0f;

	if (StartLocation.IsNearlyZero())
	{
		if (!Character)
		{
			return false;
		}
		StartLocation = Character->GetActorLocation();
	}

	if (TargetLocation.IsNearlyZero())
	{
		return false;
	}

	float GravityMag = 980.0f;
	if (Character && Character->GetCharacterMovement())
	{
		GravityMag = FMath::Max(200.0f, -Character->GetCharacterMovement()->GetGravityZ());
	}

	const FVector Delta = TargetLocation - StartLocation;
	const FVector DeltaXY(Delta.X, Delta.Y, 0.0f);
	const float Dist2D = DeltaXY.Size();

	// 上跳或跨断口需要足够的顶点裕量以越过边缘；下跳只需小幅起跳避免挂边
	float ApexZ = FMath::Max(StartLocation.Z, TargetLocation.Z);
	if (TargetLocation.Z >= StartLocation.Z - 40.0f)
	{
		const float DynamicClearance = FMath::Max(MinApexClearanceCm, 75.0f + 0.10f * Dist2D);
		ApexZ += DynamicClearance;
	}
	else
	{
		ApexZ += FMath::Max(55.0f, MinApexClearanceCm * 0.45f);
	}

	const float RiseHeight = FMath::Max(10.0f, ApexZ - StartLocation.Z);
	const float FallHeight = FMath::Max(10.0f, ApexZ - TargetLocation.Z);

	const float Vz = FMath::Sqrt(2.0f * GravityMag * RiseHeight);
	const float TimeUp = Vz / GravityMag;
	const float TimeDown = FMath::Sqrt((2.0f * FallHeight) / GravityMag);

	OutFlightTimeSeconds = FMath::Max(0.15f, TimeUp + TimeDown);
	const FVector VelXY = DeltaXY / OutFlightTimeSeconds;
	OutLaunchVelocity = FVector(VelXY.X, VelXY.Y, Vz);

	if (MaxLaunchSpeed > 0.0f && OutLaunchVelocity.Size() > MaxLaunchSpeed)
	{
		OutLaunchVelocity = OutLaunchVelocity.GetSafeNormal() * MaxLaunchSpeed;
		return false;
	}

	return true;
}

// ----------------------------------------------------------------------------
// 无空中摩擦抛物线跃迁发射执行器 (CFLF_LaunchCharacterArcToLocation)
// ----------------------------------------------------------------------------
bool UFPSAnimFunctionLibrary::CFLF_LaunchCharacterArcToLocation(
	ACharacter* Character,
	FVector TargetLocation,
	float MinApexClearanceCm,
	float MaxLaunchSpeed,
	bool bFaceTargetYaw,
	bool bDrawDebugArc,
	FVector& OutLaunchVelocity,
	float& OutFlightTimeSeconds)
{
	OutLaunchVelocity = FVector::ZeroVector;
	OutFlightTimeSeconds = 0.0f;

	if (!Character)
	{
		return false;
	}

	const FVector StartLocation = Character->GetActorLocation();
	const bool bWithinLimit = CFLF_CalculateArcLaunchVelocity(
		Character,
		StartLocation,
		TargetLocation,
		MinApexClearanceCm,
		MaxLaunchSpeed,
		OutLaunchVelocity,
		OutFlightTimeSeconds
	);

	if (OutLaunchVelocity.IsNearlyZero())
	{
		return false;
	}

	if (bFaceTargetYaw)
	{
		const FVector Delta2D = FVector(TargetLocation.X - StartLocation.X, TargetLocation.Y - StartLocation.Y, 0.0f);
		if (!Delta2D.IsNearlyZero(1.0f))
		{
			Character->SetActorRotation(FRotator(0.0f, Delta2D.Rotation().Yaw, 0.0f));
		}
	}

	if (ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Character))
	{
		DoomChar->ExecuteBallisticArcLaunch(OutLaunchVelocity, OutFlightTimeSeconds);
	}
	else
	{
		Character->LaunchCharacter(OutLaunchVelocity, true, true);
	}

	if (bDrawDebugArc)
	{
		if (UWorld* World = Character->GetWorld())
		{
			float GravityMag = 980.0f;
			if (const UCharacterMovementComponent* CMC = Character->GetCharacterMovement())
			{
				GravityMag = FMath::Max(200.0f, -CMC->GetGravityZ());
			}

			constexpr int32 Segments = 12;
			FVector PrevPt = StartLocation;
			for (int32 i = 1; i <= Segments; ++i)
			{
				const float T = OutFlightTimeSeconds * (static_cast<float>(i) / static_cast<float>(Segments));
				const FVector NextPt = StartLocation + OutLaunchVelocity * T + FVector(0.0f, 0.0f, -0.5f * GravityMag * T * T);
				DrawDebugLine(World, PrevPt, NextPt, FColor::Cyan, false, 1.4f, 0, 3.0f);
				PrevPt = NextPt;
			}
			DrawDebugSphere(World, TargetLocation, 28.0f, 8, FColor::Cyan, false, 1.4f, 0, 2.0f);
		}
	}

	return bWithinLimit;
}

void UFPSAnimFunctionLibrary::CFLF_MoveBotToTargetOrFlight(
	AAIController* AIController,
	AActor* TargetActor,
	float AcceptanceRadius)
{
	if (!AIController || !IsValid(TargetActor))
	{
		return;
	}
	if (const ADoomBaseCharacter* TargetDoom = Cast<ADoomBaseCharacter>(TargetActor); TargetDoom && TargetDoom->bIsDead)
	{
		return;
	}
	if (const UAbilitySystemComponent* TargetASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(TargetActor))
	{
		static const FGameplayTag DeadTag = FGameplayTag::RequestGameplayTag(FName("State.Dead"), false);
		if (DeadTag.IsValid() && TargetASC->HasMatchingGameplayTag(DeadTag))
		{
			return;
		}
	}

	if (APawn* Pawn = AIController->GetPawn())
	{
		if (UDroneFlightComponent* FlightComp = Pawn->FindComponentByClass<UDroneFlightComponent>())
		{
			FlightComp->SetChaseTarget(TargetActor, AcceptanceRadius);
			return;
		}
	}

	TSubclassOf<UNavigationQueryFilter> FilterClass = AIController->GetDefaultNavigationFilterClass();
	if (!FilterClass)
	{
		if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(AIController->GetPawn()))
		{
			FilterClass = DoomChar->BotNavFilterClass;
		}
	}
	AIController->MoveToActor(TargetActor, AcceptanceRadius, true, true, true, FilterClass, true);
}

bool UFPSAnimFunctionLibrary::CFLF_IsBotAirborneOrLaunching(const AActor* BotActor)
{
	if (!BotActor)
	{
		return false;
	}

	if (const UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(const_cast<AActor*>(BotActor)))
	{
		static const FGameplayTag TraversingTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.TraversingLink"), false);
		if (TraversingTag.IsValid() && ASC->HasMatchingGameplayTag(TraversingTag))
		{
			return true;
		}
	}

	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(BotActor))
	{
		if (DoomChar->IsInBallisticArc())
		{
			return true;
		}
	}

	if (const ACharacter* Char = Cast<ACharacter>(BotActor))
	{
		if (const UCharacterMovementComponent* CMC = Char->GetCharacterMovement())
		{
			if (CMC->IsFalling())
			{
				return true;
			}
		}
	}

	return false;
}

bool UFPSAnimFunctionLibrary::CFLF_StepTokenGuardStrafe(
	AAIController* AIController,
	AActor* TargetActor,
	float StrafeDistanceCm,
	float CooldownSeconds,
	bool bAllowWhileAttacking)
{
	if (!AIController || !IsValid(TargetActor))
	{
		return false;
	}

	APawn* BotPawn = AIController->GetPawn();
	if (!BotPawn || BotPawn->FindComponentByClass<UDroneFlightComponent>() != nullptr)
	{
		return false;
	}

	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(BotPawn))
	{
		if (DoomChar->bIsDead)
		{
			return false;
		}
	}

	if (CFLF_IsBotAirborneOrLaunching(BotPawn))
	{
		return false;
	}

	// 读取 Bot MoveStyle：绝不让远程/狙击/炮台在缺令牌时被强制冲进 1.2m 近战！
	EEnemyMoveStyle MoveStyle = EEnemyMoveStyle::Skirmish;
	if (const FProperty* MoveStyleProp = FindFProperty<FProperty>(BotPawn->GetClass(), TEXT("MoveStyle")))
	{
		const void* ValPtr = MoveStyleProp->ContainerPtrToValuePtr<void>(BotPawn);
		if (const FEnumProperty* EnumProp = CastField<FEnumProperty>(MoveStyleProp))
		{
			if (const FNumericProperty* Under = EnumProp->GetUnderlyingProperty())
			{
				MoveStyle = static_cast<EEnemyMoveStyle>(Under->GetUnsignedIntPropertyValue(ValPtr));
			}
		}
		else if (const FByteProperty* ByteProp = CastField<FByteProperty>(MoveStyleProp))
		{
			MoveStyle = static_cast<EEnemyMoveStyle>(ByteProp->GetPropertyValue(ValPtr));
		}
	}
	if (MoveStyle == EEnemyMoveStyle::Stationary)
	{
		AIController->SetFocus(TargetActor);
		return false;
	}

	if (const UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(BotPawn))
	{
		static const FGameplayTag AttackingTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Attacking"), false);
		static const FGameplayTag StaggeredTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Staggered"), false);
		static const FGameplayTag DeployedTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Stance.Deployed"), false);
		if ((!bAllowWhileAttacking && AttackingTag.IsValid() && ASC->HasMatchingGameplayTag(AttackingTag))
			|| (StaggeredTag.IsValid() && ASC->HasMatchingGameplayTag(StaggeredTag))
			|| (DeployedTag.IsValid() && ASC->HasMatchingGameplayTag(DeployedTag)))
		{
			return false;
		}
	}

	if (AIController->GetMoveStatus() != EPathFollowingStatus::Idle)
	{
		return false;
	}

	UWorld* World = BotPawn->GetWorld();
	if (!World)
	{
		return false;
	}

	UEnemyCombatDirector* Director = World->GetSubsystem<UEnemyCombatDirector>();
	if (Director)
	{
		if (!Director->TryConsumeEQSCooldown(BotPawn, FMath::Max(0.4f, CooldownSeconds)))
		{
			return false;
		}
	}

	const FVector BotLoc = BotPawn->GetActorLocation();
	const FVector TargetLoc = TargetActor->GetActorLocation();
	const float AbsHeightDiff = FMath::Abs(TargetLoc.Z - BotLoc.Z);
	const float Dist2D = FVector::Dist2D(BotLoc, TargetLoc);

	// 关键修复：仅 Chase 怪（如小蜘蛛/近战）允许远距或高差重新贴脸追击；远程/狙击只做侧移或拉开！
	if (MoveStyle == EEnemyMoveStyle::Chase && (AbsHeightDiff > 110.0f || Dist2D > 360.0f))
	{
		TSubclassOf<UNavigationQueryFilter> FilterClass = AIController->GetDefaultNavigationFilterClass();
		if (!FilterClass)
		{
			if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(BotPawn))
			{
				FilterClass = DoomChar->BotNavFilterClass;
			}
		}
		AIController->SetFocus(TargetActor);
		AIController->MoveToActor(TargetActor, 120.0f, true, true, true, FilterClass, true);
		return true;
	}

	const FVector ToTarget2D = (TargetLoc - BotLoc).GetSafeNormal2D();
	if (ToTarget2D.IsNearlyZero())
	{
		if (Director)
		{
			Director->RefundEQSCooldown(BotPawn);
		}
		return false;
	}

	const FVector RightDir(-ToTarget2D.Y, ToTarget2D.X, 0.0f);
	const float SideSign = FMath::RandBool() ? 1.0f : -1.0f;
	float ForwardBias = 0.0f;
	if (Dist2D < 480.0f)
	{
		ForwardBias = -0.35f;
	}
	else if (Dist2D > 1250.0f)
	{
		ForwardBias = 0.35f;
	}

	const FVector DesiredOffset = (RightDir * SideSign + ToTarget2D * ForwardBias).GetSafeNormal2D() * FMath::Clamp(StrafeDistanceCm, 100.0f, 450.0f);
	const FVector CandidateLoc = BotLoc + DesiredOffset;

	FVector FinalLoc = CandidateLoc;
	if (UNavigationSystemV1* NavSys = UNavigationSystemV1::GetCurrent(World))
	{
		FNavLocation Projected;
		if (!NavSys->ProjectPointToNavigation(CandidateLoc, Projected, FVector(120.0f, 120.0f, 160.0f)))
		{
			const FVector AltLoc = BotLoc - (RightDir * SideSign) * FMath::Clamp(StrafeDistanceCm, 100.0f, 450.0f);
			if (!NavSys->ProjectPointToNavigation(AltLoc, Projected, FVector(120.0f, 120.0f, 160.0f)))
			{
				if (Director)
				{
					Director->RefundEQSCooldown(BotPawn);
				}
				return false;
			}
		}
		FinalLoc = Projected.Location;
	}

	AIController->SetFocus(TargetActor);
	TSubclassOf<UNavigationQueryFilter> FilterClass = AIController->GetDefaultNavigationFilterClass();
	if (!FilterClass)
	{
		if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(BotPawn))
		{
			FilterClass = DoomChar->BotNavFilterClass;
		}
	}
	AIController->MoveToLocation(FinalLoc, 45.0f, true, true, true, true, FilterClass, true);
	return true;
}

FVector UFPSAnimFunctionLibrary::CFLF_ComputeLeadAimLocation(
	FVector MuzzleLoc,
	const AActor* TargetActor,
	float ProjectileSpeed,
	float LeadFactor,
	float MaxLeadTimeSec)
{
	if (!IsValid(TargetActor))
	{
		return MuzzleLoc;
	}

	const FVector TargetCenter = TargetActor->GetActorLocation() + FVector(0.0f, 0.0f, 35.0f);
	const float Dist = FVector::Dist(MuzzleLoc, TargetCenter);
	const float SafeSpeed = FMath::Max(300.0f, ProjectileSpeed);
	const float FlightTime = FMath::Clamp((Dist / SafeSpeed) * FMath::Clamp(LeadFactor, 0.0f, 1.0f), 0.0f, FMath::Max(0.0f, MaxLeadTimeSec));

	const FVector Vel = TargetActor->GetVelocity();
	const FVector Vel2D(Vel.X, Vel.Y, 0.0f);
	return TargetCenter + Vel2D * FlightTime;
}

// ============================================================================
// Stage 4: C++ Utility AI 战术意图评分与执行桥接（Option A — 零 UE-384337）
// ============================================================================

namespace BotTacticalUtilityInternal
{
	/** 从 Character CDO 读取无污染的基准 WalkSpeed（根治进程级 static TMap 泄漏与漂移） */
	static void UpdateSniperKiteSpeed(AActor* BotActor, bool bKitingActive)
	{
		ACharacter* Char = Cast<ACharacter>(BotActor);
		UCharacterMovementComponent* CMC = Char ? Char->GetCharacterMovement() : nullptr;
		if (!CMC)
		{
			return;
		}

		float BaseSpeed = 600.0f;
		if (const ACharacter* CDOChar = Cast<ACharacter>(Char->GetClass()->GetDefaultObject()))
		{
			if (const UCharacterMovementComponent* CDOCMC = CDOChar->GetCharacterMovement())
			{
				if (CDOCMC->MaxWalkSpeed >= 150.0f)
				{
					BaseSpeed = CDOCMC->MaxWalkSpeed;
				}
			}
		}

		CMC->MaxWalkSpeed = bKitingActive ? FMath::Max(180.0f, BaseSpeed * 1.15f) : BaseSpeed;
	}

	static void CancelChargeBeamAndGlint(AActor* BotActor)
	{
		if (!BotActor)
		{
			return;
		}
		if (UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(BotActor))
		{
			static const FGameplayTag ChargeBeamTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.ChargeBeam"), false);
			if (ChargeBeamTag.IsValid())
			{
				FGameplayTagContainer CancelTags;
				CancelTags.AddTag(ChargeBeamTag);
				ASC->CancelAbilities(&CancelTags);
			}
		}
		if (UEnemyRigDriverComponent* Rig = BotActor->FindComponentByClass<UEnemyRigDriverComponent>())
		{
			Rig->StopSniperGlint();
		}
	}
}

void UFPSAnimFunctionLibrary::CFLF_EvaluateBotTacticalIntent(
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
	bool& bOutShouldCancelChargeBeam)
{
	OutIntent = EEnemyTacticalIntent::PositionFlank;
	OutBestScore = 0.0f;
	bOutShouldCancelChargeBeam = false;

	if (!IsValid(BotActor) || !IsValid(TargetActor))
	{
		return;
	}

	const UBotTacticalProfile* Profile = CFLF_GetBotTacticalProfile(BotActor);
	const bool bEffTurret = Profile ? Profile->bIsDualStanceTurret : bIsDualStanceTurret;
	const bool bEffSniper = Profile ? Profile->bIsKitingSniper : bIsKitingSniper;
	const float TurretNoLOSLimit = Profile ? Profile->TurretUndeployNoLOSSec : 1.5f;
	const float SniperKiteEnterDist = Profile ? Profile->SniperKiteEnterDistCm : 950.0f;
	const float SniperKiteExitDist = Profile ? Profile->SniperKiteExitDistCm : 1250.0f;
	const float SniperPanicDist = Profile ? Profile->SniperCornerPanicDistCm : 500.0f;

	UWorld* World = BotActor->GetWorld();
	UEnemyCombatDirector* Director = World ? World->GetSubsystem<UEnemyCombatDirector>() : nullptr;
	float PersistentNoLOS = NoLOSDurationSeconds;
	EBotSquadRole SquadRole = EBotSquadRole::Auto;
	if (Director)
	{
		Director->NotifyTargetSpotted(BotActor);
		Director->ReportTargetSighting(BotActor, TargetActor, CombatInfo.bHasLineOfSight);
		SquadRole = Director->GetOrAssignSquadRole(BotActor);
		PersistentNoLOS = FMath::Max(NoLOSDurationSeconds, Director->UpdateAndGetBotNoLOSDuration(BotActor, CombatInfo.bHasLineOfSight, CurrentWorldTime));
	}

	if (World)
	{
		if (const UGASDevDebugSubsystem* DevSub = World->GetSubsystem<UGASDevDebugSubsystem>())
		{
			EEnemyTacticalIntent ForcedIntent;
			if (DevSub->TryGetForcedIntent(BotActor, ForcedIntent))
			{
				OutIntent = ForcedIntent;
				OutBestScore = 999.0f;
				bOutShouldCancelChargeBeam = (ForcedIntent == EEnemyTacticalIntent::SniperKiteRetreat || ForcedIntent == EEnemyTacticalIntent::SniperPanicFire || ForcedIntent == EEnemyTacticalIntent::PostShotCover);
				return;
			}
		}
	}

	UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(BotActor);
	const bool bAirborne = CFLF_IsBotAirborneOrLaunching(BotActor);

	static const FGameplayTag StaggeredTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Staggered"), false);
	static const FGameplayTag DeployedTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Stance.Deployed"), false);
	static const FGameplayTag SniperKitingTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.SniperKiting"), false);
	static const FGameplayTag PostShotCoverTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.PostShotCover"), false);
	static const FGameplayTag SummonDroneTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.SummonDrone"), false);

	const bool bStaggered = ASC && StaggeredTag.IsValid() && ASC->HasMatchingGameplayTag(StaggeredTag);
	const bool bDeployed = ASC && DeployedTag.IsValid() && ASC->HasMatchingGameplayTag(DeployedTag);
	const bool bPostShotCover = ASC && PostShotCoverTag.IsValid() && ASC->HasMatchingGameplayTag(PostShotCoverTag);

	// GRIM 硬直时强制撤架，绝不永久定身
	if (bEffTurret && bStaggered && bDeployed)
	{
		UGA_Bot_ToggleDeployStance::ForceUndeployIfDeployed(BotActor, 480.0f);
		OutIntent = EEnemyTacticalIntent::NoTokenGuard;
		OutBestScore = 100.0f;
		return;
	}

	// 探测当前是否存在冷却就绪的合法招式及可用令牌
	FEnemyMoveRule CandidateMove;
	const bool bHasMove = (MovesetData != nullptr) && CFLF_PickBestEnemyMove(
		MovesetData, CombatInfo, ASC, LastUsedTimeMap, CurrentWorldTime, CandidateMove);
	const bool bCanTakeToken = bHasMove && (!Director || Director->CanRequestAttackToken(BotActor, CandidateMove.TokenType));

	// 1. GRIM.exe 双态重装炮台评分
	if (bEffTurret)
	{
		if (bDeployed)
		{
			if (PersistentNoLOS > TurretNoLOSLimit || CombatInfo.Distance2D < 650.0f || CombatInfo.AngleToTarget > 100.0f)
			{
				OutIntent = EEnemyTacticalIntent::UndeployStance;
				OutBestScore = 100.0f;
				UE_VLOG(BotActor, LogGASAI, Verbose, TEXT("Intent -> UndeployStance (NoLOS=%.2f, Dist=%.0f)"), PersistentNoLOS, CombatInfo.Distance2D);
				return;
			}
			if (bCanTakeToken)
			{
				OutIntent = EEnemyTacticalIntent::Attack;
				OutBestScore = 90.0f;
				return;
			}
			OutIntent = EEnemyTacticalIntent::NoTokenGuard;
			OutBestScore = 50.0f;
			return;
		}
		else
		{
			// D5-A: 若炮台允许召唤无人机且已进战满足延迟，优先补无人机再架枪
			if (Profile && Profile->bCanSummonDrones && !bAirborne && !bStaggered && CombatInfo.Distance2D >= 450.0f
				&& Director && Director->CanSummonDrone(BotActor)
				&& Director->GetBotCombatElapsedSeconds(BotActor) >= Profile->SummonCombatDelaySec)
			{
				const float* LastSummon = SummonDroneTag.IsValid() ? LastUsedTimeMap.Find(SummonDroneTag) : nullptr;
				if (!LastSummon || (CurrentWorldTime - *LastSummon >= Profile->SummonCooldownSec))
				{
					OutIntent = EEnemyTacticalIntent::SummonDrone;
					OutBestScore = 97.0f;
					return;
				}
			}

			const bool bGoodDeployPos = !bAirborne
				&& CombatInfo.Distance2D >= 900.0f
				&& CombatInfo.Distance2D <= 2800.0f
				&& CombatInfo.bHasLineOfSight
				&& CombatInfo.AngleToTarget <= 50.0f;
			if (bGoodDeployPos)
			{
				OutIntent = EEnemyTacticalIntent::DeployStance;
				OutBestScore = 95.0f;
				return;
			}
		}
	}

	// 2. Wraith 远距风筝狙击手评分（4 拍节奏：Perch -> Peek/Charge -> Shoot/PostShotCover -> Kite/Panic）
	if (bEffSniper && ASC && SniperKitingTag.IsValid())
	{
		bool bCurrentlyKiting = ASC->HasMatchingGameplayTag(SniperKitingTag);
		if (CombatInfo.Distance2D < SniperKiteEnterDist)
		{
			if (!bCurrentlyKiting)
			{
				ASC->AddLooseGameplayTag(SniperKitingTag);
				bCurrentlyKiting = true;
			}
			bOutShouldCancelChargeBeam = true;
		}
		else if (bCurrentlyKiting && CombatInfo.Distance2D >= SniperKiteExitDist)
		{
			ASC->RemoveLooseGameplayTag(SniperKitingTag);
			bCurrentlyKiting = false;
			BotTacticalUtilityInternal::UpdateSniperKiteSpeed(BotActor, false);
		}

		if (bCurrentlyKiting)
		{
			// 墙角检测：< SniperPanicDist 且后背 220 cm 内有静态墙体阻挡 -> 紧急腰射自卫
			bool bCornered = false;
			if (CombatInfo.Distance2D < SniperPanicDist && World)
			{
				const FVector Away2D = (BotActor->GetActorLocation() - TargetActor->GetActorLocation()).GetSafeNormal2D();
				if (!Away2D.IsNearlyZero())
				{
					FHitResult BackHit;
					FCollisionQueryParams BackParams(SCENE_QUERY_STAT(SniperCornerCheck), false, BotActor);
					BackParams.AddIgnoredActor(BotActor);
					const FVector Start = BotActor->GetActorLocation() + FVector(0.0f, 0.0f, 40.0f);
					bCornered = World->LineTraceSingleByChannel(BackHit, Start, Start + Away2D * 220.0f, ECC_WorldStatic, BackParams);
				}
			}

			if (bCornered)
			{
				OutIntent = EEnemyTacticalIntent::SniperPanicFire;
				OutBestScore = 110.0f;
			}
			else
			{
				OutIntent = EEnemyTacticalIntent::SniperKiteRetreat;
				OutBestScore = 105.0f;
			}
			return;
		}

		// 开火后强制缩掩体（仅在未处于贴脸风筝态时生效，玩家突脸始终优先风筝/腰射！）
		if (bPostShotCover)
		{
			OutIntent = EEnemyTacticalIntent::PostShotCover;
			OutBestScore = 102.0f;
			UE_VLOG(BotActor, LogGASAI, Verbose, TEXT("Intent -> PostShotCover (Sniper 4-beat)"));
			return;
		}

		if (bCanTakeToken && !bAirborne)
		{
			OutIntent = EEnemyTacticalIntent::Attack;
			OutBestScore = 88.0f + (CombatInfo.bHasLineOfSight ? 10.0f : 0.0f);
		}
		else
		{
			OutIntent = EEnemyTacticalIntent::PositionFlank;
			OutBestScore = 75.0f;
		}
		return;
	}

	// 2b. Phase 3 通用高优先级战术意图：D4-A 反掩体驱赶手雷
	if (Profile && Profile->bCanThrowFlushGrenade && !bAirborne && !bStaggered && !CombatInfo.bHasLineOfSight && Director)
	{
		if (Director->CanClaimFlushGrenade(BotActor, Profile->GrenadeFlushNoLOSSec))
		{
			OutIntent = EEnemyTacticalIntent::FlushGrenade;
			OutBestScore = 98.0f;
			UE_VLOG(BotActor, LogGASAI, Log, TEXT("Intent -> FlushGrenade (SquadNoLOS=%.2fs)"), Director->GetSquadNoLOSSeconds());
			return;
		}
	}

	// 2c. Phase 3 通用高优先级战术意图：D5-A 召唤袭扰无人机（Elite / 母体）
	if (Profile && Profile->bCanSummonDrones && !bAirborne && !bStaggered && !bDeployed && CombatInfo.Distance2D >= 450.0f && Director)
	{
		if (Director->CanSummonDrone(BotActor) && Director->GetBotCombatElapsedSeconds(BotActor) >= Profile->SummonCombatDelaySec)
		{
			const float* LastSummon = SummonDroneTag.IsValid() ? LastUsedTimeMap.Find(SummonDroneTag) : nullptr;
			if (!LastSummon || (CurrentWorldTime - *LastSummon >= Profile->SummonCooldownSec))
			{
				OutIntent = EEnemyTacticalIntent::SummonDrone;
				OutBestScore = 94.0f;
				UE_VLOG(BotActor, LogGASAI, Log, TEXT("Intent -> SummonDrone (Active=%d)"), Director->GetActiveSummonedDroneCount(BotActor));
				return;
			}
		}
	}

	// 2d. 通用射后缩掩体支持（若未来有非狙击兵种配置了 PostShotCoverDuration）
	if (bPostShotCover && !bAirborne && !bStaggered)
	{
		OutIntent = EEnemyTacticalIntent::PostShotCover;
		OutBestScore = 92.0f;
		return;
	}

	// 3. 通用兵种 Utility 评分（Murdock / 远程兵 / 近战 / 蜘蛛 / 无人机）
	const float ScoreAttack = (bCanTakeToken && !bAirborne)
		? (80.0f + (CombatInfo.bHasLineOfSight ? 12.0f : 0.0f) + (CombatInfo.bInPlayerView ? 6.0f : 0.0f))
		: 0.0f;
	const float ScorePosition = (MoveStyle == EEnemyMoveStyle::Stationary) ? 0.0f : (CombatInfo.bHasLineOfSight ? 45.0f : 65.0f);
	const float ScoreNoTokenGuard = (bHasMove && !bCanTakeToken) ? 58.0f : 25.0f;

	if (ScoreAttack >= ScorePosition && ScoreAttack >= ScoreNoTokenGuard && ScoreAttack > 0.0f)
	{
		OutIntent = EEnemyTacticalIntent::Attack;
		OutBestScore = ScoreAttack;
	}
	else if (ScoreNoTokenGuard >= ScorePosition)
	{
		OutIntent = EEnemyTacticalIntent::NoTokenGuard;
		OutBestScore = ScoreNoTokenGuard;
	}
	else
	{
		OutIntent = EEnemyTacticalIntent::PositionFlank;
		OutBestScore = ScorePosition;
		if (Director && !CombatInfo.bHasLineOfSight && PersistentNoLOS > 0.65f)
		{
			if (SquadRole == EBotSquadRole::Flanker)
			{
				Director->TryTriggerSquadBark(BotActor, EGASFeedbackEvent::BotBark_Flanking, 1.15f);
			}
			else if (SquadRole == EBotSquadRole::Anchor)
			{
				Director->TryTriggerSquadBark(BotActor, EGASFeedbackEvent::BotBark_Advancing, 1.10f);
			}
		}
	}
}

bool UFPSAnimFunctionLibrary::CFLF_ExecuteBotTacticalIntent(
	AAIController* AIController,
	AActor* TargetActor,
	EEnemyTacticalIntent Intent,
	UEnvQuery* SniperPerchQuery,
	UEnvQuery* SniperRetreatQuery,
	bool bIsKitingSniper)
{
	if (!AIController || !IsValid(TargetActor))
	{
		return false;
	}

	APawn* BotPawn = AIController->GetPawn();
	if (!BotPawn)
	{
		return false;
	}

	UWorld* World = BotPawn->GetWorld();
	UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(BotPawn);
	UEnemyCombatDirector* Director = World ? World->GetSubsystem<UEnemyCombatDirector>() : nullptr;
	const UBotTacticalProfile* Profile = CFLF_GetBotTacticalProfile(BotPawn);
	const bool bEffSniper = Profile ? Profile->bIsKitingSniper : bIsKitingSniper;

	if (bEffSniper && ASC)
	{
		static const FGameplayTag SniperKitingTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.SniperKiting"), false);
		const bool bActiveKite = SniperKitingTag.IsValid() && ASC->HasMatchingGameplayTag(SniperKitingTag);
		BotTacticalUtilityInternal::UpdateSniperKiteSpeed(BotPawn, bActiveKite);
	}

	switch (Intent)
	{
	case EEnemyTacticalIntent::DeployStance:
	case EEnemyTacticalIntent::UndeployStance:
		if (ASC)
		{
			static const FGameplayTag ToggleTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Stance.ToggleDeploy"), false);
			if (ToggleTag.IsValid())
			{
				FGameplayTagContainer ActivateTags;
				ActivateTags.AddTag(ToggleTag);
				return ASC->TryActivateAbilitiesByTag(ActivateTags);
			}
		}
		return false;

	case EEnemyTacticalIntent::PostShotCover:
	{
		UEnvQuery* Primary = UGASCoreAssetSettings::Get()->DefaultCoverEQSQuery.LoadSynchronous();
		UEnvQuery* Fallback = SniperRetreatQuery;
		if (Primary && UBotEQSBlueprintLibrary::CFLF_RunBotTacticalEQS(AIController, Primary, Fallback, 80.0f, 0.65f, false))
		{
			UE_VLOG(BotPawn, LogGASAI, Log, TEXT("Execute PostShotCover -> EQS_Bot_Cover"));
			return true;
		}
		if (Fallback && UBotEQSBlueprintLibrary::CFLF_RunBotTacticalEQS(AIController, Fallback, nullptr, 80.0f, 0.65f, false))
		{
			UE_VLOG(BotPawn, LogGASAI, Log, TEXT("Execute PostShotCover -> SniperRetreatQuery"));
			return true;
		}
		return CFLF_StepTokenGuardStrafe(AIController, TargetActor, 320.0f, 0.55f);
	}

	case EEnemyTacticalIntent::FlushGrenade:
		if (ASC && Director)
		{
			static const FGameplayTag ThrowTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.ThrowGrenade"), false);
			if (ThrowTag.IsValid() && Director->TryClaimFlushGrenade(BotPawn))
			{
				FGameplayTagContainer ActivateTags;
				ActivateTags.AddTag(ThrowTag);
				if (ASC->TryActivateAbilitiesByTag(ActivateTags))
				{
					UE_VLOG(BotPawn, LogGASAI, Log, TEXT("Execute FlushGrenade -> GA_Bot_ThrowGrenade activated"));
					return true;
				}
				Director->RefundFlushGrenadeClaim(BotPawn);
			}
		}
		return false;

	case EEnemyTacticalIntent::SummonDrone:
		if (ASC)
		{
			static const FGameplayTag SummonTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.SummonDrone"), false);
			if (SummonTag.IsValid())
			{
				FGameplayTagContainer ActivateTags;
				ActivateTags.AddTag(SummonTag);
				if (ASC->TryActivateAbilitiesByTag(ActivateTags))
				{
					UE_VLOG(BotPawn, LogGASAI, Log, TEXT("Execute SummonDrone -> GA_Bot_SummonDrone activated"));
					return true;
				}
			}
		}
		return false;

	case EEnemyTacticalIntent::SniperKiteRetreat:
		BotTacticalUtilityInternal::CancelChargeBeamAndGlint(BotPawn);
		BotTacticalUtilityInternal::UpdateSniperKiteSpeed(BotPawn, true);
		AIController->SetFocus(TargetActor);
		if (SniperRetreatQuery && UBotEQSBlueprintLibrary::CFLF_RunBotTacticalEQS(AIController, SniperRetreatQuery, nullptr, 80.0f, 0.85f, false))
		{
			return true;
		}
		if (World && AIController->GetMoveStatus() == EPathFollowingStatus::Idle)
		{
			const FVector Away2D = (BotPawn->GetActorLocation() - TargetActor->GetActorLocation()).GetSafeNormal2D();
			if (!Away2D.IsNearlyZero())
			{
				const FVector RetreatCand = BotPawn->GetActorLocation() + Away2D * 650.0f;
				FVector RetreatGoal = RetreatCand;
				if (UNavigationSystemV1* NavSys = UNavigationSystemV1::GetCurrent(World))
				{
					FNavLocation Projected;
					if (NavSys->ProjectPointToNavigation(RetreatCand, Projected, FVector(220.0f, 220.0f, 200.0f)))
					{
						RetreatGoal = Projected.Location;
					}
					else
					{
						const FVector Right2D(-Away2D.Y, Away2D.X, 0.0f);
						const FVector StrafeCand = BotPawn->GetActorLocation() + Right2D * 420.0f;
						if (NavSys->ProjectPointToNavigation(StrafeCand, Projected, FVector(220.0f, 220.0f, 200.0f)))
						{
							RetreatGoal = Projected.Location;
						}
					}
				}
				AIController->MoveToLocation(RetreatGoal, 60.0f, true, true, true, true, AIController->GetDefaultNavigationFilterClass(), true);
				return true;
			}
		}
		return false;

	case EEnemyTacticalIntent::SniperPanicFire:
		BotTacticalUtilityInternal::CancelChargeBeamAndGlint(BotPawn);
		if (ASC)
		{
			static const FGameplayTag PanicTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.SniperPanicHipfire"), false);
			if (PanicTag.IsValid())
			{
				FGameplayTagContainer ActivateTags;
				ActivateTags.AddTag(PanicTag);
				return ASC->TryActivateAbilitiesByTag(ActivateTags);
			}
		}
		return false;

	case EEnemyTacticalIntent::PositionFlank:
		if (bEffSniper && SniperPerchQuery)
		{
			return UBotEQSBlueprintLibrary::CFLF_RunBotTacticalEQS(AIController, SniperPerchQuery, nullptr, 90.0f, 1.4f, false);
		}
		if (Director && Director->GetAssignedSquadRole(BotPawn) == EBotSquadRole::Anchor)
		{
			bool bValidLKP = false;
			const FVector LKP = Director->GetLastKnownPlayerPos(bValidLKP);
			if (bValidLKP && Director->GetBotNoLOSDuration(BotPawn) > 1.2f && AIController->GetMoveStatus() == EPathFollowingStatus::Idle)
			{
				AIController->MoveToLocation(LKP, 220.0f, true, true, true, true, AIController->GetDefaultNavigationFilterClass(), true);
				UE_VLOG_SEGMENT(BotPawn, LogGASAI, Verbose, BotPawn->GetActorLocation(), LKP, FColor::Yellow, TEXT("Anchor advancing on LKP"));
				return true;
			}
		}
		return false;

	case EEnemyTacticalIntent::NoTokenGuard:
	{
		static const FGameplayTag DeployedTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Stance.Deployed"), false);
		if (ASC && DeployedTag.IsValid() && ASC->HasMatchingGameplayTag(DeployedTag))
		{
			AIController->SetFocus(TargetActor);
			return true;
		}
		return CFLF_StepTokenGuardStrafe(AIController, TargetActor, 220.0f, 1.4f);
	}

	default:
		return false;
	}
}

UBotTacticalProfile* UFPSAnimFunctionLibrary::CFLF_GetBotTacticalProfile(const AActor* BotActor)
{
	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(BotActor))
	{
		return DoomChar->GetTacticalProfile();
	}
	return nullptr;
}

void UFPSAnimFunctionLibrary::CFLF_NotifyBotPostShotCover(AActor* BotActor)
{
	ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(BotActor);
	if (!DoomChar || DoomChar->bIsDead)
	{
		return;
	}
	const UBotTacticalProfile* Profile = DoomChar->GetTacticalProfile();
	if (!Profile || Profile->PostShotCoverDurationMaxSec <= 0.01f)
	{
		return;
	}
	const float MinDur = FMath::Max(0.1f, FMath::Min(Profile->PostShotCoverDurationMinSec, Profile->PostShotCoverDurationMaxSec));
	const float MaxDur = FMath::Max(MinDur, Profile->PostShotCoverDurationMaxSec);
	const float Duration = FMath::FRandRange(MinDur, MaxDur);
	DoomChar->StartPostShotCoverWindow(Duration);
	UE_VLOG(BotActor, LogGASAI, Log, TEXT("Entered PostShotCover for %.2fs"), Duration);
}

bool UFPSAnimFunctionLibrary::CFLF_CanBotAttemptAttack(
	AActor* BotActor,
	AActor* TargetActor,
	const FEnemyCombatInfo& CombatInfo,
	const UEnemyMovesetData* MovesetData,
	const TMap<FGameplayTag, float>& LastUsedTimeMap,
	float CurrentWorldTime)
{
	if (!IsValid(BotActor) || !IsValid(TargetActor) || !MovesetData)
	{
		return false;
	}
	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(BotActor); DoomChar && DoomChar->bIsDead)
	{
		return false;
	}
	if (CFLF_IsBotAirborneOrLaunching(BotActor))
	{
		return false;
	}

	UWorld* World = BotActor->GetWorld();
	if (World)
	{
		if (const UGASDevDebugSubsystem* DevSub = World->GetSubsystem<UGASDevDebugSubsystem>())
		{
			EEnemyTacticalIntent ForcedIntent;
			if (DevSub->TryGetForcedIntent(BotActor, ForcedIntent))
			{
				return ForcedIntent == EEnemyTacticalIntent::Attack;
			}
		}
	}

	UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(BotActor);
	static const FGameplayTag DeadTag = FGameplayTag::RequestGameplayTag(FName("State.Dead"), false);
	static const FGameplayTag StaggerTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Staggered"), false);
	static const FGameplayTag AttackingTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Attacking"), false);
	static const FGameplayTag PostShotCoverTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.PostShotCover"), false);
	static const FGameplayTag SniperKitingTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.SniperKiting"), false);
	static const FGameplayTag DeployedTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Stance.Deployed"), false);
	static const FGameplayTag SummonDroneTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.SummonDrone"), false);

	if (ASC)
	{
		if ((DeadTag.IsValid() && ASC->HasMatchingGameplayTag(DeadTag))
			|| (StaggerTag.IsValid() && ASC->HasMatchingGameplayTag(StaggerTag))
			|| (AttackingTag.IsValid() && ASC->HasMatchingGameplayTag(AttackingTag))
			|| (PostShotCoverTag.IsValid() && ASC->HasMatchingGameplayTag(PostShotCoverTag))
			|| (SniperKitingTag.IsValid() && ASC->HasMatchingGameplayTag(SniperKitingTag)))
		{
			return false;
		}
	}

	UEnemyCombatDirector* Director = World ? World->GetSubsystem<UEnemyCombatDirector>() : nullptr;
	const UBotTacticalProfile* Profile = CFLF_GetBotTacticalProfile(BotActor);
	const bool bDeployed = ASC && DeployedTag.IsValid() && ASC->HasMatchingGameplayTag(DeployedTag);

	if (Profile)
	{
		if (Profile->bIsKitingSniper && CombatInfo.Distance2D < Profile->SniperKiteEnterDistCm)
		{
			return false;
		}
		if (Profile->bIsDualStanceTurret)
		{
			const float NoLOS = Director ? Director->GetBotNoLOSDuration(BotActor) : 0.0f;
			if (bDeployed && (NoLOS > Profile->TurretUndeployNoLOSSec || CombatInfo.Distance2D < 650.0f || CombatInfo.AngleToTarget > 100.0f))
			{
				return false;
			}
			if (!bDeployed && CombatInfo.Distance2D >= 900.0f && CombatInfo.Distance2D <= 2800.0f && CombatInfo.bHasLineOfSight && CombatInfo.AngleToTarget <= 50.0f)
			{
				return false;
			}
		}
		if (Profile->bCanThrowFlushGrenade && !CombatInfo.bHasLineOfSight && Director && Director->CanClaimFlushGrenade(BotActor, Profile->GrenadeFlushNoLOSSec))
		{
			return false;
		}
		if (Profile->bCanSummonDrones && !bDeployed && CombatInfo.Distance2D >= 450.0f && Director
			&& Director->CanSummonDrone(BotActor) && Director->GetBotCombatElapsedSeconds(BotActor) >= Profile->SummonCombatDelaySec)
		{
			const float* LastSummon = SummonDroneTag.IsValid() ? LastUsedTimeMap.Find(SummonDroneTag) : nullptr;
			if (!LastSummon || (CurrentWorldTime - *LastSummon >= Profile->SummonCooldownSec))
			{
				return false;
			}
		}
	}

	FEnemyMoveRule CandidateMove;
	if (!CFLF_PickBestEnemyMove(MovesetData, CombatInfo, ASC, LastUsedTimeMap, CurrentWorldTime, CandidateMove))
	{
		return false;
	}
	return !Director || Director->CanRequestAttackToken(BotActor, CandidateMove.TokenType);
}

void UFPSAnimFunctionLibrary::CFLF_UpdateBotEvaluatorContext(
	AAIController* AIController,
	AActor* BotActor,
	AActor* TargetActor,
	const UEnemyMovesetData* MovesetData,
	EEnemyMoveStyle MoveStyle,
	const TMap<FGameplayTag, float>& LastUsedTimeMap,
	float CurrentWorldTime,
	FEnemyCombatInfo& OutCombatInfo,
	bool& bOutCanAttemptAttack)
{
	OutCombatInfo = FEnemyCombatInfo();
	bOutCanAttemptAttack = false;

	if (!IsValid(BotActor) || !IsValid(TargetActor))
	{
		return;
	}

	OutCombatInfo = CFLF_GetEnemyCombatInfo(BotActor, TargetActor);

	if (UWorld* World = BotActor->GetWorld())
	{
		if (UEnemyCombatDirector* Director = World->GetSubsystem<UEnemyCombatDirector>())
		{
			Director->NotifyTargetSpotted(BotActor);
			Director->ReportTargetSighting(BotActor, TargetActor, OutCombatInfo.bHasLineOfSight);
			Director->GetOrAssignSquadRole(BotActor);
		}
	}

	const UBotTacticalProfile* Profile = CFLF_GetBotTacticalProfile(BotActor);
	const bool bIsKitingSniper = Profile
		? Profile->bIsKitingSniper
		: (MovesetData && MovesetData->GetName().Contains(TEXT("Sniper")));

	if (bIsKitingSniper && AIController)
	{
		EEnemyTacticalIntent Intent = EEnemyTacticalIntent::PositionFlank;
		float BestScore = 0.0f;
		bool bCancelCharge = false;
		CFLF_EvaluateBotTacticalIntent(
			BotActor, TargetActor, OutCombatInfo, MovesetData, MoveStyle, LastUsedTimeMap,
			CurrentWorldTime, 0.0f, false, true, Intent, BestScore, bCancelCharge);
		if (bCancelCharge)
		{
			CFLF_ExecuteBotTacticalIntent(AIController, TargetActor, Intent, nullptr, nullptr, true);
		}
	}

	bOutCanAttemptAttack = CFLF_CanBotAttemptAttack(BotActor, TargetActor, OutCombatInfo, MovesetData, LastUsedTimeMap, CurrentWorldTime);
}

void UFPSAnimFunctionLibrary::CFLF_StopMontageIfPlaying(AActor* BotActor, UAnimMontage* Montage, float BlendOutTime)
{
	if (!IsValid(BotActor) || !Montage)
	{
		return;
	}

	if (UEnemyRigDriverComponent* Rig = BotActor->FindComponentByClass<UEnemyRigDriverComponent>())
	{
		Rig->StopDriverMontageIfPlaying(Montage, BlendOutTime);
		return;
	}

	if (const ACharacter* Char = Cast<ACharacter>(BotActor))
	{
		if (USkeletalMeshComponent* Mesh = Char->GetMesh())
		{
			if (UAnimInstance* AnimInst = Mesh->GetAnimInstance())
			{
				if (AnimInst->Montage_IsPlaying(Montage))
				{
					AnimInst->Montage_Stop(FMath::Max(0.0f, BlendOutTime), Montage);
				}
			}
		}
	}
}
