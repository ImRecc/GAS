// Copyright Epic Games, Inc. All Rights Reserved.

#include "EnemyCombatDirector.h"
#include "DoomBaseCharacter.h"
#include "GASAudioSubsystem.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "CollisionQueryParams.h"
#include "Engine/World.h"
#include "EngineUtils.h"

// ----------------------------------------------------------------------------
// UEnemyCombatSettings 默认构造与分类
// ----------------------------------------------------------------------------
UEnemyCombatSettings::UEnemyCombatSettings()
{
	CategoryName = TEXT("Game");
	SectionName = TEXT("Enemy Combat Director");
}

// ----------------------------------------------------------------------------
// UEnemyCombatDirector 生命周期初始化
// ----------------------------------------------------------------------------
void UEnemyCombatDirector::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// 从项目设置 (DefaultGame.ini) 载入初始配置
	if (const UEnemyCombatSettings* Settings = GetDefault<UEnemyCombatSettings>())
	{
		MaxMeleeTokens = Settings->MaxMeleeTokens;
		MaxRangedTokens = Settings->MaxRangedTokens;
		MaxSwarmLeapTokens = Settings->MaxSwarmLeapTokens;
		SwarmLeapStaggerSeconds = Settings->SwarmLeapStaggerSeconds;
		bEnableTokenTimeout = Settings->bEnableTokenTimeout;
		TokenTimeoutDuration = Settings->TokenTimeoutDuration;
		PreemptionStrategy = Settings->PreemptionStrategy;
		PlayerViewHalfAngleDeg = Settings->PlayerViewHalfAngleDeg;
		BarkGlobalCooldownSeconds = Settings->BarkGlobalCooldownSeconds;
		TacticalSpotReservationRadiusCm = Settings->TacticalSpotReservationRadiusCm;
		TacticalSpotReservationDurationSec = Settings->TacticalSpotReservationDurationSec;
	}

	ActiveTokens.Empty();
	EQSLastQueryTimeMap.Empty();
	ActiveDroneSlots.Empty();
	ActiveTacticalReservations.Empty();
	SpottedNotifiedBots.Empty();
	LastSwarmLeapGrantTime = -10.0;
	LastGlobalBarkTimeSec = -10.0;
}

void UEnemyCombatDirector::Deinitialize()
{
	ActiveTokens.Empty();
	EQSLastQueryTimeMap.Empty();
	ActiveDroneSlots.Empty();
	ActiveTacticalReservations.Empty();
	SpottedNotifiedBots.Empty();
	Super::Deinitialize();
}

// ----------------------------------------------------------------------------
// 清理失效与超时的令牌
// ----------------------------------------------------------------------------
void UEnemyCombatDirector::CleanStaleTokens()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		ActiveTokens.Empty();
		return;
	}

	const float CurrentTime = World->GetTimeSeconds();

	for (int32 i = ActiveTokens.Num() - 1; i >= 0; --i)
	{
		const FEnemyTokenRecord& Record = ActiveTokens[i];

		// 1. Actor 已被销毁或未有效挂载
		if (!Record.EnemyActor.IsValid())
		{
			ActiveTokens.RemoveAt(i);
			continue;
		}

		// 2. 超时防死锁强制回收
		if (bEnableTokenTimeout && TokenTimeoutDuration > 0.0f)
		{
			if (CurrentTime - Record.AcquireTimeSeconds > TokenTimeoutDuration)
			{
				AActor* ExpiredActor = Record.EnemyActor.Get();
				ActiveTokens.RemoveAt(i);

				// 广播剥夺通知，告知蓝图该怪已被超时收回
				if (ExpiredActor && OnTokenRevoked.IsBound())
				{
					OnTokenRevoked.Broadcast(ExpiredActor);
				}
			}
		}
	}
}

// ----------------------------------------------------------------------------
// 判断 Actor 是否在玩家视野内
// ----------------------------------------------------------------------------
bool UEnemyCombatDirector::IsActorInPlayerView(const AActor* TargetActor, const APlayerCameraManager* CamMgr) const
{
	if (!TargetActor || !CamMgr)
	{
		return false;
	}

	const FVector CamLoc = CamMgr->GetCameraLocation();
	const FVector CamForward = CamMgr->GetCameraRotation().Vector();
	const FVector DirToEnemy = (TargetActor->GetActorLocation() - CamLoc).GetSafeNormal();

	const float Dot = FVector::DotProduct(CamForward, DirToEnemy);
	const float CosThreshold = FMath::Cos(FMath::DegreesToRadians(PlayerViewHalfAngleDeg));

	return Dot >= CosThreshold;
}

// ----------------------------------------------------------------------------
// 统计指定类型的当前有效持有数
// ----------------------------------------------------------------------------
int32 UEnemyCombatDirector::CountActiveTokensOfType(EEnemyTokenType TokenType) const
{
	int32 Count = 0;
	for (const FEnemyTokenRecord& Record : ActiveTokens)
	{
		if (Record.TokenType == TokenType && Record.EnemyActor.IsValid())
		{
			++Count;
		}
	}
	return Count;
}

// ----------------------------------------------------------------------------
// 申请进攻令牌 (TryRequestAttackToken)
// ----------------------------------------------------------------------------
bool UEnemyCombatDirector::TryRequestAttackToken(AActor* EnemyActor, EEnemyTokenType TokenType)
{
	// 1. 无令牌限制招式直接放行
	if (TokenType == EEnemyTokenType::None)
	{
		return true;
	}

	if (!EnemyActor)
	{
		return false;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	// 2. 预先清理死怪和超时令牌
	CleanStaleTokens();

	const float CurrentTime = World->GetTimeSeconds();

	// 3. 若当前怪已经持有同类型令牌，允许续期并直接放行
	for (FEnemyTokenRecord& Record : ActiveTokens)
	{
		if (Record.EnemyActor.Get() == EnemyActor && Record.TokenType == TokenType)
		{
			Record.AcquireTimeSeconds = CurrentTime; // 续期租约
			return true;
		}
	}

	// 4. 检查 SwarmLeap 错峰门控与配额上限
	const double CurrentTimeD = World->GetTimeSeconds();
	if (TokenType == EEnemyTokenType::SwarmLeap && SwarmLeapStaggerSeconds > 0.0f)
	{
		if ((CurrentTimeD - LastSwarmLeapGrantTime) < static_cast<double>(SwarmLeapStaggerSeconds))
		{
			return false;
		}
	}

	const int32 MaxCapacity = (TokenType == EEnemyTokenType::Melee)
		? MaxMeleeTokens
		: (TokenType == EEnemyTokenType::SwarmLeap ? MaxSwarmLeapTokens : MaxRangedTokens);
	const int32 CurrentCount = CountActiveTokensOfType(TokenType);

	if (CurrentCount < MaxCapacity)
	{
		// 池未满，直接分发
		FEnemyTokenRecord NewRecord;
		NewRecord.EnemyActor = EnemyActor;
		NewRecord.TokenType = TokenType;
		NewRecord.AcquireTimeSeconds = CurrentTime;
		ActiveTokens.Add(NewRecord);
		if (TokenType == EEnemyTokenType::SwarmLeap)
		{
			LastSwarmLeapGrantTime = CurrentTimeD;
		}
		return true;
	}

	// 5. 池已满：触发【视野优先抢占机制】
	// 若申请者自身在玩家主摄像机视野内，检查持牌者中是否有“身处视野外”的怪
	APlayerCameraManager* CamMgr = UGameplayStatics::GetPlayerCameraManager(World, 0);
	if (!CamMgr)
	{
		return false; // 无法获取玩家相机，保守拒绝
	}

	const bool bApplicantInView = IsActorInPlayerView(EnemyActor, CamMgr);
	if (!bApplicantInView)
	{
		// 申请者在视野外且池已满，不予发放
		return false;
	}

	// 检索池中身处视野外的持有者候选列表
	TArray<int32> OutOfViewIndices;
	for (int32 i = 0; i < ActiveTokens.Num(); ++i)
	{
		const FEnemyTokenRecord& Record = ActiveTokens[i];
		if (Record.TokenType == TokenType && Record.EnemyActor.IsValid())
		{
			if (!IsActorInPlayerView(Record.EnemyActor.Get(), CamMgr))
			{
				OutOfViewIndices.Add(i);
			}
		}
	}

	if (OutOfViewIndices.Num() == 0)
	{
		// 视野外无可用被抢占怪（所有持牌者皆在视野内与玩家交火）
		return false;
	}

	// 根据抢占策略挑选牺牲者
	int32 VictimCandidateIndex = 0;
	if (PreemptionStrategy == EEnemyPreemptionStrategy::LongestHeld)
	{
		// 优先剥夺持有时间最久（AcquireTimeSeconds 最小）的怪
		float OldestTime = FLT_MAX;
		for (int32 k = 0; k < OutOfViewIndices.Num(); ++k)
		{
			const int32 Index = OutOfViewIndices[k];
			if (ActiveTokens[Index].AcquireTimeSeconds < OldestTime)
			{
				OldestTime = ActiveTokens[Index].AcquireTimeSeconds;
				VictimCandidateIndex = k;
			}
		}
	}
	else if (PreemptionStrategy == EEnemyPreemptionStrategy::FurthestDistance)
	{
		// 优先剥夺离摄像机距离最远的怪
		const FVector CamLoc = CamMgr->GetCameraLocation();
		float MaxDistSq = -1.0f;
		for (int32 k = 0; k < OutOfViewIndices.Num(); ++k)
		{
			const int32 Index = OutOfViewIndices[k];
			if (const AActor* HolderActor = ActiveTokens[Index].EnemyActor.Get())
			{
				const float DistSq = FVector::DistSquared(CamLoc, HolderActor->GetActorLocation());
				if (DistSq > MaxDistSq)
				{
					MaxDistSq = DistSq;
					VictimCandidateIndex = k;
				}
			}
		}
	}
	else // Random
	{
		VictimCandidateIndex = FMath::RandRange(0, OutOfViewIndices.Num() - 1);
	}

	const int32 VictimIndexInActive = OutOfViewIndices[VictimCandidateIndex];
	AActor* VictimActor = ActiveTokens[VictimIndexInActive].EnemyActor.Get();

	// 剥夺牺牲者的令牌
	ActiveTokens.RemoveAt(VictimIndexInActive);

	// 广播通知蓝图被剥夺事件
	if (VictimActor && OnTokenRevoked.IsBound())
	{
		OnTokenRevoked.Broadcast(VictimActor);
	}

	// 将令牌转交授予申请者
	FEnemyTokenRecord NewRecord;
	NewRecord.EnemyActor = EnemyActor;
	NewRecord.TokenType = TokenType;
	NewRecord.AcquireTimeSeconds = CurrentTime;
	ActiveTokens.Add(NewRecord);
	if (TokenType == EEnemyTokenType::SwarmLeap)
	{
		LastSwarmLeapGrantTime = CurrentTimeD;
	}

	return true;
}

// ----------------------------------------------------------------------------
// 释放进攻令牌 (ReleaseAttackToken)
// ----------------------------------------------------------------------------
void UEnemyCombatDirector::ReleaseAttackToken(AActor* EnemyActor)
{
	if (!EnemyActor)
	{
		return;
	}

	for (int32 i = ActiveTokens.Num() - 1; i >= 0; --i)
	{
		if (ActiveTokens[i].EnemyActor.Get() == EnemyActor)
		{
			ActiveTokens.RemoveAt(i);
		}
	}
}

// ----------------------------------------------------------------------------
// 查询是否持有令牌 (HasAttackToken)
// ----------------------------------------------------------------------------
bool UEnemyCombatDirector::HasAttackToken(AActor* EnemyActor) const
{
	if (!EnemyActor)
	{
		return false;
	}

	for (const FEnemyTokenRecord& Record : ActiveTokens)
	{
		if (Record.EnemyActor.Get() == EnemyActor)
		{
			return true;
		}
	}
	return false;
}

// ----------------------------------------------------------------------------
// 只读探测是否可获得指定类型令牌 (CanRequestAttackToken)
// ----------------------------------------------------------------------------
bool UEnemyCombatDirector::CanRequestAttackToken(AActor* EnemyActor, EEnemyTokenType TokenType) const
{
	if (TokenType == EEnemyTokenType::None)
	{
		return true;
	}

	UWorld* World = GetWorld();
	if (!EnemyActor || !World)
	{
		return false;
	}

	const float CurrentTime = World->GetTimeSeconds();
	int32 LiveCount = 0;

	// 1. 统计当前未失效且未超时的同类型令牌数，并检查自身是否已持有
	for (const FEnemyTokenRecord& Record : ActiveTokens)
	{
		if (!Record.EnemyActor.IsValid())
		{
			continue;
		}
		if (bEnableTokenTimeout && TokenTimeoutDuration > 0.0f && (CurrentTime - Record.AcquireTimeSeconds > TokenTimeoutDuration))
		{
			continue;
		}

		if (Record.TokenType == TokenType)
		{
			if (Record.EnemyActor.Get() == EnemyActor)
			{
				return true; // 自身已持有该类型令牌
			}
			++LiveCount;
		}
	}

	// 2. 令牌池有空位，直接允许探头准备抢牌
	const int32 MaxCapacity = (TokenType == EEnemyTokenType::Melee)
		? MaxMeleeTokens
		: (TokenType == EEnemyTokenType::SwarmLeap ? MaxSwarmLeapTokens : MaxRangedTokens);
	if (LiveCount < MaxCapacity)
	{
		return true;
	}

	// 3. 池已满：检查自身是否在玩家视野内且存在视野外的持牌者可供抢占
	APlayerCameraManager* CamMgr = UGameplayStatics::GetPlayerCameraManager(World, 0);
	if (!CamMgr || !IsActorInPlayerView(EnemyActor, CamMgr))
	{
		return false;
	}

	for (const FEnemyTokenRecord& Record : ActiveTokens)
	{
		if (Record.TokenType == TokenType && Record.EnemyActor.IsValid())
		{
			if (bEnableTokenTimeout && TokenTimeoutDuration > 0.0f && (CurrentTime - Record.AcquireTimeSeconds > TokenTimeoutDuration))
			{
				continue;
			}
			if (!IsActorInPlayerView(Record.EnemyActor.Get(), CamMgr))
			{
				return true; // 存在视野外目标可被抢占
			}
		}
	}

	return false;
}

// ----------------------------------------------------------------------------
// 跨状态持久化的低频 EQS 冷却锁 (TryConsumeEQSCooldown)
// ----------------------------------------------------------------------------
bool UEnemyCombatDirector::TryConsumeEQSCooldown(AActor* BotActor, float CooldownSeconds)
{
	UWorld* World = GetWorld();
	if (!BotActor || !World)
	{
		return false;
	}

	// 顺手清理已销毁 Bot 的失效弱指针，防止字典膨胀
	for (auto It = EQSLastQueryTimeMap.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}

	const float CurrentTime = World->GetTimeSeconds();
	const TWeakObjectPtr<AActor> BotKey(BotActor);

	if (const float* LastTime = EQSLastQueryTimeMap.Find(BotKey))
	{
		if (CurrentTime - *LastTime < CooldownSeconds)
		{
			return false; // 仍在冷却锁内，跳过本次 EQS 查询
		}
	}

	EQSLastQueryTimeMap.Add(BotKey, CurrentTime);
	return true;
}

// ----------------------------------------------------------------------------
// 调试信息输出 (GetActiveTokenDebugString)
// ----------------------------------------------------------------------------
FString UEnemyCombatDirector::GetActiveTokenDebugString() const
{
	const int32 MeleeCount = CountActiveTokensOfType(EEnemyTokenType::Melee);
	const int32 RangedCount = CountActiveTokensOfType(EEnemyTokenType::Ranged);
	const int32 SwarmCount = CountActiveTokensOfType(EEnemyTokenType::SwarmLeap);

	return FString::Printf(TEXT("Melee: %d/%d | Ranged: %d/%d | SwarmLeap: %d/%d (Total Active: %d)"),
		MeleeCount, MaxMeleeTokens,
		RangedCount, MaxRangedTokens,
		SwarmCount, MaxSwarmLeapTokens,
		ActiveTokens.Num());
}

// ----------------------------------------------------------------------------
// 运行时配置 Setter / Getter 实现
// ----------------------------------------------------------------------------
void UEnemyCombatDirector::SetMaxMeleeTokens(int32 NewMax)
{
	MaxMeleeTokens = FMath::Max(1, NewMax);
}

void UEnemyCombatDirector::SetMaxRangedTokens(int32 NewMax)
{
	MaxRangedTokens = FMath::Max(1, NewMax);
}

void UEnemyCombatDirector::SetMaxSwarmLeapTokens(int32 NewMax)
{
	MaxSwarmLeapTokens = FMath::Max(1, NewMax);
}

void UEnemyCombatDirector::SetSwarmLeapStaggerSeconds(float NewSeconds)
{
	SwarmLeapStaggerSeconds = FMath::Max(0.0f, NewSeconds);
}

void UEnemyCombatDirector::ReleaseDroneOverheadSlot(AActor* DroneActor)
{
	if (!DroneActor)
	{
		return;
	}
	for (int32 i = ActiveDroneSlots.Num() - 1; i >= 0; --i)
	{
		if (!ActiveDroneSlots[i].DroneActor.IsValid() || ActiveDroneSlots[i].DroneActor.Get() == DroneActor)
		{
			ActiveDroneSlots.RemoveAt(i);
		}
	}
}

bool UEnemyCombatDirector::RequestDroneOverheadSlot(
	AActor* DroneActor,
	AActor* TargetActor,
	float MinRadius,
	float MaxRadius,
	float MinHeightAboveTarget,
	float MaxHeightAboveTarget,
	FVector& OutSlotWorldLocation)
{
	OutSlotWorldLocation = FVector::ZeroVector;
	UWorld* World = GetWorld();
	if (!DroneActor || !IsValid(TargetActor) || !World)
	{
		return false;
	}

	const float NowSec = World->GetTimeSeconds();
	int32 PrevSector = INDEX_NONE;
	for (int32 i = ActiveDroneSlots.Num() - 1; i >= 0; --i)
	{
		const FDroneOverheadSlotRecord& Rec = ActiveDroneSlots[i];
		if (!Rec.DroneActor.IsValid() || (NowSec - Rec.AssignTimeSec) > 12.0f)
		{
			ActiveDroneSlots.RemoveAt(i);
			continue;
		}
		if (Rec.DroneActor.Get() == DroneActor)
		{
			PrevSector = Rec.SectorIndex;
		}
	}

	FVector ViewForward2D = TargetActor->GetActorForwardVector().GetSafeNormal2D();
	if (const APlayerCameraManager* CamMgr = UGameplayStatics::GetPlayerCameraManager(World, 0))
	{
		const FVector CamFwd = CamMgr->GetCameraRotation().Vector().GetSafeNormal2D();
		if (!CamFwd.IsNearlyZero())
		{
			ViewForward2D = CamFwd;
		}
	}
	if (ViewForward2D.IsNearlyZero())
	{
		ViewForward2D = FVector::ForwardVector;
	}
	const float BaseYawRad = FMath::Atan2(ViewForward2D.Y, ViewForward2D.X);
	const FVector TargetLoc = TargetActor->GetActorLocation();
	const FVector TargetChest = TargetLoc + FVector(0.0f, 0.0f, 50.0f);

	const float SafeMinR = FMath::Max(220.0f, FMath::Min(MinRadius, MaxRadius));
	const float SafeMaxR = FMath::Max(SafeMinR, MaxRadius);
	const float SafeMinH = FMath::Min(MinHeightAboveTarget, MaxHeightAboveTarget);
	const float SafeMaxH = FMath::Max(SafeMinH, MaxHeightAboveTarget);

	constexpr int32 NumSectors = 8;
	constexpr float SectorStepRad = (2.0f * PI) / static_cast<float>(NumSectors);

	FCollisionQueryParams Params(SCENE_QUERY_STAT(DroneOverheadSlot), false, DroneActor);
	Params.AddIgnoredActor(TargetActor);

	int32 BestSector = 0;
	float BestScore = -FLT_MAX;
	FVector BestPos = TargetLoc + FVector(0.0f, 0.0f, SafeMinH);

	for (int32 Sector = 0; Sector < NumSectors; ++Sector)
	{
		const float AngleRad = BaseYawRad + Sector * SectorStepRad;
		const FVector Dir2D(FMath::Cos(AngleRad), FMath::Sin(AngleRad), 0.0f);
		const float CandRadius = FMath::FRandRange(SafeMinR, SafeMaxR);
		const float CandHeight = FMath::FRandRange(SafeMinH, SafeMaxH);

		FVector CandPos = TargetLoc + Dir2D * CandRadius + FVector(0.0f, 0.0f, CandHeight);

		// 1. 水平墙体回退：避免把槽位放到厚墙外侧
		const FVector ProbeStart = TargetLoc + FVector(0.0f, 0.0f, CandHeight * 0.7f);
		FHitResult WallHit;
		if (World->LineTraceSingleByChannel(WallHit, ProbeStart, CandPos, ECC_WorldStatic, Params))
		{
			CandPos = WallHit.ImpactPoint - (CandPos - ProbeStart).GetSafeNormal() * 140.0f;
		}

		// 2. 天花板净空限制：防止贴顶穿模
		FHitResult CeilHit;
		if (World->LineTraceSingleByChannel(CeilHit, CandPos, CandPos + FVector(0.0f, 0.0f, 120.0f), ECC_WorldStatic, Params))
		{
			CandPos.Z = FMath::Min(CandPos.Z, CeilHit.ImpactPoint.Z - 95.0f);
		}

		float Score = FMath::FRandRange(-0.25f, 0.25f);

		// 视野前侧/侧翼加分
		if (FVector::DotProduct(ViewForward2D, Dir2D) >= -0.2f)
		{
			Score += 0.8f;
		}

		// 防扎堆与鼓励换位
		for (const FDroneOverheadSlotRecord& Rec : ActiveDroneSlots)
		{
			if (Rec.DroneActor.Get() == DroneActor)
			{
				continue;
			}
			const int32 DeltaSector = FMath::Min(FMath::Abs(Rec.SectorIndex - Sector), NumSectors - FMath::Abs(Rec.SectorIndex - Sector));
			if (DeltaSector == 0)
			{
				Score -= 4.0f;
			}
			else if (DeltaSector == 1)
			{
				Score -= 1.5f;
			}
		}
		if (PrevSector == Sector)
		{
			Score -= 0.6f;
		}

		// 对目标有直通视野加分
		FHitResult LosHit;
		const bool bBlockedLos = World->LineTraceSingleByChannel(LosHit, CandPos, TargetChest, ECC_Visibility, Params);
		if (!bBlockedLos || LosHit.GetActor() == TargetActor)
		{
			Score += 3.0f;
		}

		if (Score > BestScore)
		{
			BestScore = Score;
			BestSector = Sector;
			BestPos = CandPos;
		}
	}

	bool bUpdated = false;
	for (FDroneOverheadSlotRecord& Rec : ActiveDroneSlots)
	{
		if (Rec.DroneActor.Get() == DroneActor)
		{
			Rec.SectorIndex = BestSector;
			Rec.AssignTimeSec = NowSec;
			bUpdated = true;
			break;
		}
	}
	if (!bUpdated)
	{
		FDroneOverheadSlotRecord NewRec;
		NewRec.DroneActor = DroneActor;
		NewRec.SectorIndex = BestSector;
		NewRec.AssignTimeSec = NowSec;
		ActiveDroneSlots.Add(NewRec);
	}

	OutSlotWorldLocation = BestPos;
	return true;
}

void UEnemyCombatDirector::SetTokenTimeoutEnabled(bool bEnabled)
{
	bEnableTokenTimeout = bEnabled;
}

void UEnemyCombatDirector::SetTokenTimeoutDuration(float NewDuration)
{
	TokenTimeoutDuration = FMath::Max(0.5f, NewDuration);
}

void UEnemyCombatDirector::SetPreemptionStrategy(EEnemyPreemptionStrategy NewStrategy)
{
	PreemptionStrategy = NewStrategy;
}

void UEnemyCombatDirector::SetPlayerViewHalfAngle(float NewAngleDeg)
{
	PlayerViewHalfAngleDeg = FMath::Clamp(NewAngleDeg, 10.0f, 89.0f);
}

// ============================================================================
// 小队战术点预订锁与战斗 Bark 语音总线 (Stage 4)
// ============================================================================

void UEnemyCombatDirector::CleanStaleReservations()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		ActiveTacticalReservations.Empty();
		return;
	}

	const float NowSec = World->GetTimeSeconds();
	for (int32 i = ActiveTacticalReservations.Num() - 1; i >= 0; --i)
	{
		const FTacticalSpotReservation& Res = ActiveTacticalReservations[i];
		if (!Res.BotActor.IsValid() || NowSec >= Res.ExpireTimeSeconds)
		{
			ActiveTacticalReservations.RemoveAt(i);
			continue;
		}
		if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Res.BotActor.Get()))
		{
			if (DoomChar->bIsDead)
			{
				ActiveTacticalReservations.RemoveAt(i);
			}
		}
	}
}

void UEnemyCombatDirector::ReserveTacticalSpot(AActor* BotActor, FVector WorldLocation, float DurationSeconds)
{
	UWorld* World = GetWorld();
	if (!BotActor || !World)
	{
		return;
	}

	CleanStaleReservations();
	const float EffectiveDuration = DurationSeconds > 0.1f ? DurationSeconds : TacticalSpotReservationDurationSec;
	const float ExpireTime = World->GetTimeSeconds() + EffectiveDuration;

	for (FTacticalSpotReservation& Res : ActiveTacticalReservations)
	{
		if (Res.BotActor.Get() == BotActor)
		{
			Res.ReservedLocation = WorldLocation;
			Res.ExpireTimeSeconds = ExpireTime;
			return;
		}
	}

	FTacticalSpotReservation NewRes;
	NewRes.BotActor = BotActor;
	NewRes.ReservedLocation = WorldLocation;
	NewRes.ExpireTimeSeconds = ExpireTime;
	ActiveTacticalReservations.Add(NewRes);
}

void UEnemyCombatDirector::ReleaseTacticalSpot(AActor* BotActor)
{
	if (!BotActor)
	{
		return;
	}
	for (int32 i = ActiveTacticalReservations.Num() - 1; i >= 0; --i)
	{
		if (ActiveTacticalReservations[i].BotActor.Get() == BotActor)
		{
			ActiveTacticalReservations.RemoveAt(i);
		}
	}
}

float UEnemyCombatDirector::GetNearestAllyReservedSpotDistance(const AActor* QueryBot, const FVector& TestLocation) const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return 100000.0f;
	}

	const float NowSec = World->GetTimeSeconds();
	float MinDist = 100000.0f;
	for (const FTacticalSpotReservation& Res : ActiveTacticalReservations)
	{
		AActor* Owner = Res.BotActor.Get();
		if (!Owner || Owner == QueryBot || NowSec >= Res.ExpireTimeSeconds)
		{
			continue;
		}
		if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Owner))
		{
			if (DoomChar->bIsDead)
			{
				continue;
			}
		}
		const float Dist = FVector::Dist2D(TestLocation, Res.ReservedLocation);
		if (Dist < MinDist)
		{
			MinDist = Dist;
		}
	}
	return MinDist;
}

bool UEnemyCombatDirector::TryTriggerSquadBark(AActor* SpeakerActor, EGASFeedbackEvent BarkEvent, float VolumeScale)
{
	UWorld* World = GetWorld();
	if (!World || !IsValid(SpeakerActor) || BarkEvent == EGASFeedbackEvent::None)
	{
		return false;
	}

	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(SpeakerActor))
	{
		if (DoomChar->bIsDead)
		{
			return false;
		}
	}

	const double NowSec = World->GetTimeSeconds();
	if ((NowSec - LastGlobalBarkTimeSec) < static_cast<double>(BarkGlobalCooldownSeconds))
	{
		return false;
	}

	if (const APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0))
	{
		if (FVector::Dist(PlayerPawn->GetActorLocation(), SpeakerActor->GetActorLocation()) > 3600.0f)
		{
			return false;
		}
	}

	UGASAudioSubsystem* AudioSub = World->GetSubsystem<UGASAudioSubsystem>();
	if (!AudioSub)
	{
		return false;
	}

	AudioSub->PlayGameplaySFX(
		BarkEvent,
		SpeakerActor->GetActorLocation() + FVector(0.0f, 0.0f, 75.0f),
		SpeakerActor,
		VolumeScale,
		FMath::FRandRange(0.95f, 1.05f)
	);
	LastGlobalBarkTimeSec = NowSec;
	return true;
}

void UEnemyCombatDirector::NotifyTargetSpotted(AActor* BotActor)
{
	if (!IsValid(BotActor))
	{
		return;
	}

	const TWeakObjectPtr<AActor> Key(BotActor);
	if (SpottedNotifiedBots.Contains(Key))
	{
		return;
	}

	SpottedNotifiedBots.Add(Key);
	TryTriggerSquadBark(BotActor, EGASFeedbackEvent::BotBark_SpotPlayer, 1.15f);
}

void UEnemyCombatDirector::NotifyAllyDied(AActor* DeadBotActor)
{
	if (!DeadBotActor)
	{
		return;
	}

	ReleaseAttackToken(DeadBotActor);
	ReleaseDroneOverheadSlot(DeadBotActor);
	ReleaseTacticalSpot(DeadBotActor);
	SpottedNotifiedBots.Remove(TWeakObjectPtr<AActor>(DeadBotActor));

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const FVector DeadLoc = DeadBotActor->GetActorLocation();
	AActor* NearestAlly = nullptr;
	float BestDistSq = FMath::Square(1800.0f);

	for (TActorIterator<ADoomBaseCharacter> It(World); It; ++It)
	{
		ADoomBaseCharacter* Cand = *It;
		if (!Cand || Cand == DeadBotActor || Cand->bIsDead || Cand->IsPlayerControlled())
		{
			continue;
		}
		const float DistSq = FVector::DistSquared(DeadLoc, Cand->GetActorLocation());
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			NearestAlly = Cand;
		}
	}

	if (NearestAlly)
	{
		TryTriggerSquadBark(NearestAlly, EGASFeedbackEvent::BotBark_AllyDown, 1.15f);
	}
}
