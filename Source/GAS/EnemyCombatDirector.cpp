// Copyright Epic Games, Inc. All Rights Reserved.

#include "EnemyCombatDirector.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "BotTacticalProfile.h"
#include "CombatEventBusSubsystem.h"
#include "DoomBaseCharacter.h"
#include "DroneFlightComponent.h"
#include "FPSAnimFunctionLibrary.h"
#include "GASCoreAssetSettings.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "SpiderSwarmMovementComponent.h"
#include "VisualLogger/VisualLogger.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "CollisionQueryParams.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Subsystem/AeonixSubsystem.h"
#include "Interface/AeonixNavVolumeInterface.h"
#include "Util/AeonixMediator.h"
#include "Data/AeonixLink.h"
#include "Data/AeonixData.h"
#include "Misc/ScopeRWLock.h"

DEFINE_LOG_CATEGORY(LogGASAI);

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
		FlushGrenadeGlobalCooldownSec = Settings->FlushGrenadeGlobalCooldownSec;
		SquadNoLOSGrenadeThresholdSec = Settings->SquadNoLOSGrenadeThresholdSec;
		MaxSummonedDronesPerMother = Settings->MaxSummonedDronesPerMother;
		MaxSummonedDronesGlobal = Settings->MaxSummonedDronesGlobal;
		bSelfDestructSummonedDronesOnMotherDeath = Settings->bSelfDestructSummonedDronesOnMotherDeath;
	}

	ActiveTokens.Empty();
	EQSLastQueryTimeMap.Empty();
	BotNoLOSStartTimeMap.Empty();
	ActiveDroneSlots.Empty();
	ActiveTacticalReservations.Empty();
	SpottedNotifiedBots.Empty();
	BotLastLOSTimeMap.Empty();
	BotCombatEnterTimeMap.Empty();
	AssignedSquadRoles.Empty();
	CurrentAnchorBot.Reset();
	LastSeenTargetActor.Reset();
	LastKnownPlayerPos = FVector::ZeroVector;
	LastKnownPlayerForward = FVector::ForwardVector;
	LastPlayerSightingTimeSec = -100.0;
	SquadNoLOSStartTimeSec = -1.0;
	LastRoleRefreshTimeSec = -10.0;
	LastLKPVLogTimeSec = -10.0;
	LastFlushGrenadeTimeSec = -100.0;
	PendingGrenadeClaimTimeSec = -100.0;
	LastGrenadeThrower.Reset();
	SummonedDrones.Empty();
	LastSwarmLeapGrantTime = -10.0;
	LastGlobalBarkTimeSec = -10.0;
	LastDroneFlushFrame = 0;
}

void UEnemyCombatDirector::Deinitialize()
{
	ActiveTokens.Empty();
	EQSLastQueryTimeMap.Empty();
	BotNoLOSStartTimeMap.Empty();
	ActiveDroneSlots.Empty();
	ActiveTacticalReservations.Empty();
	SpottedNotifiedBots.Empty();
	BotLastLOSTimeMap.Empty();
	BotCombatEnterTimeMap.Empty();
	AssignedSquadRoles.Empty();
	CurrentAnchorBot.Reset();
	LastSeenTargetActor.Reset();
	LastGrenadeThrower.Reset();
	SummonedDrones.Empty();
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
	UWorld* World = GetWorld();
	if (!EnemyActor || !World)
	{
		return false;
	}

	const float CurrentTime = World->GetTimeSeconds();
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
	const double CurrentTimeD = World->GetTimeSeconds();
	if (TokenType == EEnemyTokenType::SwarmLeap && SwarmLeapStaggerSeconds > 0.0f)
	{
		if ((CurrentTimeD - LastSwarmLeapGrantTime) < static_cast<double>(SwarmLeapStaggerSeconds))
		{
			return false;
		}
	}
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

void UEnemyCombatDirector::RefundEQSCooldown(AActor* BotActor)
{
	if (!BotActor)
	{
		return;
	}
	EQSLastQueryTimeMap.Remove(TWeakObjectPtr<AActor>(BotActor));
}

float UEnemyCombatDirector::UpdateAndGetBotNoLOSDuration(AActor* BotActor, bool bHasLOS, float CurrentWorldTime)
{
	if (!IsValid(BotActor))
	{
		return 0.0f;
	}

	const TWeakObjectPtr<AActor> Key(BotActor);
	if (bHasLOS)
	{
		BotNoLOSStartTimeMap.Remove(Key);
		return 0.0f;
	}

	if (const float* StartTime = BotNoLOSStartTimeMap.Find(Key))
	{
		return FMath::Max(0.0f, CurrentWorldTime - *StartTime);
	}

	BotNoLOSStartTimeMap.Add(Key, CurrentWorldTime);
	return 0.0f;
}

float UEnemyCombatDirector::GetBotNoLOSDuration(const AActor* BotActor) const
{
	UWorld* World = GetWorld();
	if (!BotActor || !World)
	{
		return 0.0f;
	}
	if (const float* StartTime = BotNoLOSStartTimeMap.Find(TWeakObjectPtr<AActor>(const_cast<AActor*>(BotActor))))
	{
		return FMath::Max(0.0f, World->GetTimeSeconds() - *StartTime);
	}
	return 0.0f;
}

FString UEnemyCombatDirector::GetDetailedDebugString() const
{
	FString Out = GetActiveTokenDebugString();
	TArray<FString> Holders;
	for (const FEnemyTokenRecord& Rec : ActiveTokens)
	{
		if (Rec.EnemyActor.IsValid())
		{
			Holders.Add(FString::Printf(TEXT("%s(%s)"), *Rec.EnemyActor->GetActorNameOrLabel(), *UEnum::GetValueAsString(Rec.TokenType)));
		}
	}
	Out += FString::Printf(TEXT(" | DroneSlots=%d | Reservations=%d | NoLOSTracked=%d"),
		ActiveDroneSlots.Num(), ActiveTacticalReservations.Num(), BotNoLOSStartTimeMap.Num());
	bool bValidLKP = false;
	const FVector LKP = GetLastKnownPlayerPos(bValidLKP);
	const AActor* Anchor = CurrentAnchorBot.Get();
	Out += FString::Printf(TEXT(" | SquadNoLOS=%.1fs | LKP=%s | GrenCD=%.1fs | Summoned=%d/%d | Anchor=%s"),
		GetSquadNoLOSSeconds(),
		bValidLKP ? *LKP.ToCompactString() : TEXT("None"),
		GetFlushGrenadeCooldownRemaining(),
		GetActiveSummonedDroneCount(nullptr),
		MaxSummonedDronesGlobal,
		Anchor ? *Anchor->GetActorNameOrLabel() : TEXT("None"));
	if (Holders.Num() > 0)
	{
		Out += TEXT(" | Holders=[") + FString::Join(Holders, TEXT(", ")) + TEXT("]");
	}
	return Out;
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

bool UEnemyCombatDirector::RequestDroneFlushOrOverheadSlot(
	AActor* DroneActor,
	AActor* TargetActor,
	EDroneHarasserStyle Style,
	bool bAntiCoverFlush,
	float MinRadius,
	float MaxRadius,
	float MinHeightAboveTarget,
	float MaxHeightAboveTarget,
	FVector& OutSlotWorldLocation,
	bool& bOutDeferredByFrameBudget)
{
	OutSlotWorldLocation = FVector::ZeroVector;
	bOutDeferredByFrameBudget = false;

	UWorld* World = GetWorld();
	if (!DroneActor || !IsValid(TargetActor) || !World)
	{
		return false;
	}

	// 帧预算门控：反掩体抢位每帧最多允许 1 只无人机重采样，其余顺延至下一帧
	if (bAntiCoverFlush)
	{
		if (LastDroneFlushFrame == GFrameCounter)
		{
			bOutDeferredByFrameBudget = true;
			return false;
		}
		LastDroneFlushFrame = GFrameCounter;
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

	float NormalMinR = SafeMinR;
	float NormalMaxR = SafeMaxR;
	float NormalMinH = SafeMinH;
	float NormalMaxH = SafeMaxH;
	if (Style == EDroneHarasserStyle::Rusher)
	{
		NormalMinR = 480.0f;
		NormalMaxR = 880.0f;
		NormalMinH = 260.0f;
		NormalMaxH = 520.0f;
	}
	else if (Style == EDroneHarasserStyle::Kiter)
	{
		NormalMinR = 1050.0f;
		NormalMaxR = 1650.0f;
		NormalMinH = 420.0f;
		NormalMaxH = 760.0f;
	}

	constexpr int32 NumSectors = 8;
	constexpr float SectorStepRad = (2.0f * PI) / static_cast<float>(NumSectors);

	struct FSlotCandidate
	{
		FVector Pos = FVector::ZeroVector;
		int32 Sector = 0;
		float Score = 0.0f;
		bool bOverhead = false;
	};

	TArray<FSlotCandidate> Candidates;
	Candidates.Reserve(NumSectors * 2);

	const float MinHighRad = FMath::DegreesToRadians(50.0f);
	const float MaxHighRad = FMath::DegreesToRadians(75.0f);

	for (int32 Sector = 0; Sector < NumSectors; ++Sector)
	{
		const float AngleRad = BaseYawRad + Sector * SectorStepRad;
		const FVector Dir2D(FMath::Cos(AngleRad), FMath::Sin(AngleRad), 0.0f);
		const float ViewDot = FVector::DotProduct(ViewForward2D, Dir2D);

		float SectorPenalty = 0.0f;
		for (const FDroneOverheadSlotRecord& Rec : ActiveDroneSlots)
		{
			if (Rec.DroneActor.Get() == DroneActor)
			{
				continue;
			}
			const int32 DeltaSector = FMath::Min(FMath::Abs(Rec.SectorIndex - Sector), NumSectors - FMath::Abs(Rec.SectorIndex - Sector));
			if (DeltaSector == 0)
			{
				SectorPenalty -= 4.0f;
			}
			else if (DeltaSector == 1)
			{
				SectorPenalty -= 1.5f;
			}
		}
		if (PrevSector == Sector)
		{
			SectorPenalty -= 0.6f;
		}

		// 环 1：常规水平环（按 Rusher / Kiter / Balanced 塑形）
		{
			const float CandR = FMath::FRandRange(NormalMinR, NormalMaxR);
			const float CandH = FMath::FRandRange(NormalMinH, NormalMaxH);
			FSlotCandidate C;
			C.Pos = TargetLoc + Dir2D * CandR + FVector(0.0f, 0.0f, CandH);
			C.Sector = Sector;
			C.bOverhead = false;
			C.Score = SectorPenalty + FMath::FRandRange(-0.25f, 0.25f);
			if (Style == EDroneHarasserStyle::Rusher && ViewDot >= 0.0f)
			{
				C.Score += 1.1f;
			}
			else if (Style == EDroneHarasserStyle::Kiter && FMath::Abs(ViewDot) <= 0.65f)
			{
				C.Score += 1.1f;
			}
			else if (ViewDot >= -0.2f)
			{
				C.Score += 0.8f;
			}
			Candidates.Add(C);
		}

		// 环 2：50°–75° 高顶角反掩体环
		{
			const float HighMinR = (Style == EDroneHarasserStyle::Rusher) ? 240.0f : 280.0f;
			const float HighMaxR = (Style == EDroneHarasserStyle::Rusher) ? 420.0f : 520.0f;
			const float CandR = FMath::FRandRange(HighMinR, HighMaxR);
			const float ElevRad = FMath::FRandRange(MinHighRad, MaxHighRad);
			const float CandH = FMath::Clamp(CandR * FMath::Tan(ElevRad), 550.0f, 920.0f);
			FSlotCandidate C;
			C.Pos = TargetLoc + Dir2D * CandR + FVector(0.0f, 0.0f, FMath::Min(CandH, 940.0f));
			C.Sector = Sector;
			C.bOverhead = true;
			C.Score = SectorPenalty + FMath::FRandRange(-0.25f, 0.25f);
			if (bAntiCoverFlush)
			{
				C.Score += 2.4f;
			}
			if (Style == EDroneHarasserStyle::Rusher)
			{
				C.Score += 0.4f;
			}
			else if (!bAntiCoverFlush && Style == EDroneHarasserStyle::Kiter)
			{
				C.Score -= 0.5f;
			}
			if (ViewDot >= -0.2f)
			{
				C.Score += 0.5f;
			}
			Candidates.Add(C);
		}
	}

	// 第 1 步：零射线内存预筛（优先 Aeonix SVO 体素查询，无 Volume 时回退轻量球体 Overlap）
	TArray<FSlotCandidate> Surviving;
	Surviving.Reserve(Candidates.Num());

	UAeonixSubsystem* AeonixSub = World->GetSubsystem<UAeonixSubsystem>();
	const IAeonixNavVolumeInterface* Volume = AeonixSub ? AeonixSub->GetVolumeForPosition(TargetLoc) : nullptr;
	if (Volume && Volume->IsReadyForNavigation())
	{
		FReadScopeLock OctreeLock(Volume->GetOctreeDataLock());
		const FAeonixData& NavData = Volume->GetNavData();
		const FVector NavTargetChest = Volume->WorldToNav(TargetChest);

		for (FSlotCandidate& Cand : Candidates)
		{
			const FVector NavPos = Volume->WorldToNav(Cand.Pos);
			AeonixLink Link;
			if (!AeonixMediator::GetLinkFromPosition(NavPos, *Volume, Link))
			{
				continue;
			}
			if (NavData.HasLineOfSight(NavPos, NavTargetChest))
			{
				Cand.Score += 2.5f;
			}
			Surviving.Add(Cand);
		}
	}
	else
	{
		FCollisionQueryParams OverlapParams(SCENE_QUERY_STAT(DroneSlotPreCull), false, DroneActor);
		OverlapParams.AddIgnoredActor(TargetActor);
		const FCollisionShape ProbeSphere = FCollisionShape::MakeSphere(55.0f);
		for (FSlotCandidate& Cand : Candidates)
		{
			if (!World->OverlapBlockingTestByChannel(Cand.Pos, FQuat::Identity, ECC_WorldStatic, ProbeSphere, OverlapParams))
			{
				Surviving.Add(Cand);
			}
		}
	}

	if (Surviving.Num() == 0)
	{
		return false;
	}

	Surviving.Sort([](const FSlotCandidate& A, const FSlotCandidate& B)
	{
		return A.Score > B.Score;
	});

	// 第 2 步：仅对 Top-4~5 候选执行天花板净空 + ECC_Visibility LOS 射线，命中首个直视点立刻 Early-Out
	const int32 MaxChecks = FMath::Min(Surviving.Num(), bAntiCoverFlush ? 5 : 4);
	FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(DroneFlushSlotLOS), false, DroneActor);
	TraceParams.AddIgnoredActor(TargetActor);

	bool bFound = false;
	int32 BestSector = Surviving[0].Sector;
	FVector BestPos = Surviving[0].Pos;

	for (int32 i = 0; i < MaxChecks; ++i)
	{
		FVector TestPos = Surviving[i].Pos;
		FHitResult CeilHit;
		if (World->LineTraceSingleByChannel(CeilHit, TestPos, TestPos + FVector(0.0f, 0.0f, 105.0f), ECC_WorldStatic, TraceParams))
		{
			TestPos.Z = CeilHit.ImpactPoint.Z - 95.0f;
			if (TestPos.Z < TargetLoc.Z + 170.0f)
			{
				continue;
			}
		}

		FHitResult LosHit;
		const bool bBlocked = World->LineTraceSingleByChannel(LosHit, TestPos, TargetChest, ECC_Visibility, TraceParams);
		if (!bBlocked || LosHit.GetActor() == TargetActor)
		{
			BestPos = TestPos;
			BestSector = Surviving[i].Sector;
			bFound = true;
			break;
		}
	}

	if (!bFound)
	{
		// 全部 Top-N 仍无直视时，回退至最高分候选（做一次水平防穿墙回退 Trace），确保继续绕掩体飞行
		FHitResult WallHit;
		if (World->LineTraceSingleByChannel(WallHit, TargetChest, BestPos, ECC_WorldStatic, TraceParams))
		{
			BestPos = WallHit.ImpactPoint - (BestPos - TargetChest).GetSafeNormal() * 140.0f;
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

	if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
	{
		EventBus->BroadcastCombatBark(SpeakerActor, BarkEvent, VolumeScale);
	}
	UE_VLOG(SpeakerActor, LogGASAI, Log, TEXT("SquadBark: %s (vol=%.2f)"), *UEnum::GetValueAsString(BarkEvent), VolumeScale);
	LastGlobalBarkTimeSec = NowSec;
	return true;
}

void UEnemyCombatDirector::NotifyTargetSpotted(AActor* BotActor)
{
	if (!IsValid(BotActor))
	{
		return;
	}

	MarkBotEnteredCombat(BotActor);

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
	EQSLastQueryTimeMap.Remove(TWeakObjectPtr<AActor>(DeadBotActor));
	BotNoLOSStartTimeMap.Remove(TWeakObjectPtr<AActor>(DeadBotActor));
	SpottedNotifiedBots.Remove(TWeakObjectPtr<AActor>(DeadBotActor));
	BotLastLOSTimeMap.Remove(TWeakObjectPtr<AActor>(DeadBotActor));
	BotCombatEnterTimeMap.Remove(TWeakObjectPtr<AActor>(DeadBotActor));
	AssignedSquadRoles.Remove(TWeakObjectPtr<AActor>(DeadBotActor));
	if (CurrentAnchorBot.Get() == DeadBotActor)
	{
		CurrentAnchorBot.Reset();
	}
	LastRoleRefreshTimeSec = -10.0;

	// D5-A: 若死去的是召唤无人机，仅移除记录；若死去的是母体，按配置决定是保留独立作战（默认 false）还是同步自爆
	TArray<TWeakObjectPtr<AActor>> DronesToSelfDestruct;
	for (int32 i = SummonedDrones.Num() - 1; i >= 0; --i)
	{
		FSummonedDroneRecord& Rec = SummonedDrones[i];
		if (!Rec.DroneActor.IsValid() || Rec.DroneActor.Get() == DeadBotActor)
		{
			SummonedDrones.RemoveAt(i);
			continue;
		}
		if (Rec.MotherActor.Get() == DeadBotActor)
		{
			if (bSelfDestructSummonedDronesOnMotherDeath)
			{
				DronesToSelfDestruct.Add(Rec.DroneActor);
				SummonedDrones.RemoveAt(i);
			}
			else
			{
				Rec.MotherActor.Reset();
				if (AActor* OrphanDrone = Rec.DroneActor.Get())
				{
					UE_VLOG(OrphanDrone, LogGASAI, Log, TEXT("Mother %s died -> SummonedDrone detached & stays active"), *DeadBotActor->GetActorNameOrLabel());
				}
			}
		}
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>();
	UNiagaraSystem* AirExplodeVFX = nullptr;
	if (DronesToSelfDestruct.Num() > 0)
	{
		if (const UGASCoreAssetSettings* CoreAssets = UGASCoreAssetSettings::Get())
		{
			AirExplodeVFX = CoreAssets->DefaultKamikazeExplodeAirVFX.LoadSynchronous();
		}
	}

	for (const TWeakObjectPtr<AActor>& WeakDrone : DronesToSelfDestruct)
	{
		AActor* Drone = WeakDrone.Get();
		if (!IsValid(Drone))
		{
			continue;
		}
		if (ADoomBaseCharacter* DoomDrone = Cast<ADoomBaseCharacter>(Drone))
		{
			if (DoomDrone->bIsDead)
			{
				continue;
			}
			DoomDrone->LootDrops.Empty();
			DoomDrone->bIsSummonedMinion = true;
		}

		const FVector DroneLoc = Drone->GetActorLocation();
		if (AirExplodeVFX)
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, AirExplodeVFX, DroneLoc, FRotator::ZeroRotator, FVector(0.85f), true, true, ENCPoolMethod::AutoRelease);
		}
		if (EventBus)
		{
			EventBus->BroadcastGameplaySFX(EGASFeedbackEvent::DroneDeathExplode, DroneLoc, Drone, 1.0f, FMath::FRandRange(0.95f, 1.08f));
		}
		UE_VLOG(Drone, LogGASAI, Log, TEXT("Mother %s died -> SummonedDrone self-destructed (Killer=Self)"), *DeadBotActor->GetActorNameOrLabel());
		UFPSAnimFunctionLibrary::CFLF_ApplyDamageToTarget(Drone, 99999.0f, Drone);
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

// ============================================================================
// Phase 3: F.E.A.R. 式小队 LKP、角色分工、手雷协调 (D4-A) 与召唤管控 (D5-A)
// ============================================================================

void UEnemyCombatDirector::MarkBotEnteredCombat(AActor* BotActor)
{
	UWorld* World = GetWorld();
	if (!World || !IsValid(BotActor))
	{
		return;
	}
	const TWeakObjectPtr<AActor> Key(BotActor);
	if (!BotCombatEnterTimeMap.Contains(Key))
	{
		BotCombatEnterTimeMap.Add(Key, World->GetTimeSeconds());
	}
}

float UEnemyCombatDirector::GetBotCombatElapsedSeconds(const AActor* BotActor) const
{
	UWorld* World = GetWorld();
	if (!World || !BotActor)
	{
		return 0.0f;
	}
	if (const float* EnterTime = BotCombatEnterTimeMap.Find(TWeakObjectPtr<AActor>(const_cast<AActor*>(BotActor))))
	{
		return FMath::Max(0.0f, World->GetTimeSeconds() - *EnterTime);
	}
	return 0.0f;
}

void UEnemyCombatDirector::ReportTargetSighting(AActor* BotActor, AActor* TargetActor, bool bHasLOS)
{
	UWorld* World = GetWorld();
	if (!World || !IsValid(BotActor))
	{
		return;
	}

	const double NowSec = World->GetTimeSeconds();
	const TWeakObjectPtr<AActor> Key(BotActor);
	MarkBotEnteredCombat(BotActor);

	if (bHasLOS && IsValid(TargetActor))
	{
		BotLastLOSTimeMap.Add(Key, static_cast<float>(NowSec));
		LastKnownPlayerPos = TargetActor->GetActorLocation();
		const FVector Fwd2D = TargetActor->GetActorForwardVector().GetSafeNormal2D();
		if (!Fwd2D.IsNearlyZero())
		{
			LastKnownPlayerForward = Fwd2D;
		}
		LastPlayerSightingTimeSec = NowSec;
		LastSeenTargetActor = TargetActor;
		SquadNoLOSStartTimeSec = -1.0;

		if ((NowSec - LastLKPVLogTimeSec) >= 0.45)
		{
			LastLKPVLogTimeSec = NowSec;
			UE_VLOG_LOCATION(BotActor, LogGASAI, Verbose, LastKnownPlayerPos, 24.0f, FColor::Yellow, TEXT("Squad LKP"));
		}
		return;
	}

	// 检查是否仍有任意存活队友最近 0.45s 内拥有视线
	bool bAnyAllyHasLOS = false;
	for (auto It = BotLastLOSTimeMap.CreateIterator(); It; ++It)
	{
		AActor* Ally = It.Key().Get();
		if (!IsValid(Ally))
		{
			It.RemoveCurrent();
			continue;
		}
		if (const ADoomBaseCharacter* DoomAlly = Cast<ADoomBaseCharacter>(Ally); DoomAlly && DoomAlly->bIsDead)
		{
			It.RemoveCurrent();
			continue;
		}
		if ((NowSec - static_cast<double>(It.Value())) <= 0.45)
		{
			bAnyAllyHasLOS = true;
		}
	}

	if (!bAnyAllyHasLOS && LastPlayerSightingTimeSec > 0.0 && (NowSec - LastPlayerSightingTimeSec) < 20.0)
	{
		if (SquadNoLOSStartTimeSec < 0.0)
		{
			SquadNoLOSStartTimeSec = NowSec;
		}
	}
}

FVector UEnemyCombatDirector::GetLastKnownPlayerPos(bool& bOutHasValidLKP) const
{
	UWorld* World = GetWorld();
	bOutHasValidLKP = World && LastPlayerSightingTimeSec > 0.0 && ((World->GetTimeSeconds() - LastPlayerSightingTimeSec) < 20.0);
	return bOutHasValidLKP ? LastKnownPlayerPos : FVector::ZeroVector;
}

float UEnemyCombatDirector::GetSquadNoLOSSeconds() const
{
	UWorld* World = GetWorld();
	if (!World || SquadNoLOSStartTimeSec < 0.0)
	{
		return 0.0f;
	}
	return FMath::Max(0.0f, static_cast<float>(World->GetTimeSeconds() - SquadNoLOSStartTimeSec));
}

AActor* UEnemyCombatDirector::GetCurrentAnchorBot() const
{
	if (AActor* Anchor = CurrentAnchorBot.Get())
	{
		if (const ADoomBaseCharacter* DoomAnchor = Cast<ADoomBaseCharacter>(Anchor); !DoomAnchor || !DoomAnchor->bIsDead)
		{
			return Anchor;
		}
	}
	return nullptr;
}

void UEnemyCombatDirector::RefreshSquadRolesIfNeeded()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const double NowSec = World->GetTimeSeconds();
	if ((NowSec - LastRoleRefreshTimeSec) < 0.65 && LastRoleRefreshTimeSec > 0.0)
	{
		return;
	}
	LastRoleRefreshTimeSec = NowSec;

	TMap<TWeakObjectPtr<AActor>, EBotSquadRole> PrevRoles = AssignedSquadRoles;
	AssignedSquadRoles.Empty();
	CurrentAnchorBot.Reset();

	struct FAnchorCandidate
	{
		AActor* Actor = nullptr;
		float Score = -FLT_MAX;
		float FlankTendency = 0.5f;
	};
	TArray<FAnchorCandidate> Pool;

	static const FGameplayTag DeployedTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Stance.Deployed"), false);
	bool bHasValidLKP = false;
	const FVector LKP = GetLastKnownPlayerPos(bHasValidLKP);

	for (TActorIterator<ADoomBaseCharacter> It(World); It; ++It)
	{
		ADoomBaseCharacter* Bot = *It;
		if (!Bot || Bot->bIsDead || Bot->IsPlayerControlled())
		{
			continue;
		}

		if (Bot->FindComponentByClass<UDroneFlightComponent>() != nullptr)
		{
			AssignedSquadRoles.Add(Bot, Bot->TacticalProfile ? Bot->TacticalProfile->PreferredRole : EBotSquadRole::Flanker);
			continue;
		}
		if (Bot->FindComponentByClass<USpiderSwarmMovementComponent>() != nullptr)
		{
			AssignedSquadRoles.Add(Bot, EBotSquadRole::Rusher);
			continue;
		}

		const UBotTacticalProfile* Profile = Bot->GetTacticalProfile();
		if (Profile)
		{
			if (Profile->bIsKitingSniper || Profile->PreferredRole == EBotSquadRole::Sniper)
			{
				AssignedSquadRoles.Add(Bot, EBotSquadRole::Sniper);
				continue;
			}
			if (Profile->PreferredRole == EBotSquadRole::Rusher)
			{
				AssignedSquadRoles.Add(Bot, EBotSquadRole::Rusher);
				continue;
			}
		}

		const float DeployTend = Profile ? Profile->DeployTendency : 0.3f;
		const float FlankTend = Profile ? Profile->FlankTendency : 0.5f;
		bool bDeployed = false;
		if (const UAbilitySystemComponent* ASC = Bot->GetAbilitySystemComponent())
		{
			bDeployed = DeployedTag.IsValid() && ASC->HasMatchingGameplayTag(DeployedTag);
		}
		bool bRecentLOS = false;
		if (const float* LastLOS = BotLastLOSTimeMap.Find(TWeakObjectPtr<AActor>(Bot)))
		{
			bRecentLOS = (NowSec - static_cast<double>(*LastLOS)) <= 0.65;
		}
		const float DistToLKP = bHasValidLKP ? FVector::Dist2D(Bot->GetActorLocation(), LKP) : 1200.0f;

		FAnchorCandidate Cand;
		Cand.Actor = Bot;
		Cand.FlankTendency = FlankTend;
		Cand.Score = DeployTend * 40.0f
			+ (bDeployed ? 35.0f : 0.0f)
			+ (bRecentLOS ? 25.0f : 0.0f)
			+ (Profile && Profile->PreferredRole == EBotSquadRole::Anchor ? 20.0f : 0.0f)
			- DistToLKP * 0.005f;
		Pool.Add(Cand);
	}

	if (Pool.Num() > 0)
	{
		Pool.Sort([](const FAnchorCandidate& A, const FAnchorCandidate& B)
		{
			return A.Score > B.Score;
		});

		AActor* AnchorActor = Pool[0].Actor;
		CurrentAnchorBot = AnchorActor;
		AssignedSquadRoles.Add(AnchorActor, EBotSquadRole::Anchor);

		UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>();
		static const FGameplayTag RoleAssignedTag = FGameplayTag::RequestGameplayTag(FName("Event.Bot.Tactical.RoleAssigned"), false);

		for (int32 i = 1; i < Pool.Num(); ++i)
		{
			AActor* Bot = Pool[i].Actor;
			const EBotSquadRole NewRole = (Pool[i].FlankTendency >= 0.35f) ? EBotSquadRole::Flanker : EBotSquadRole::Skirmisher;
			AssignedSquadRoles.Add(Bot, NewRole);

			const EBotSquadRole* OldRole = PrevRoles.Find(TWeakObjectPtr<AActor>(Bot));
			if (NewRole == EBotSquadRole::Flanker && (!OldRole || *OldRole != EBotSquadRole::Flanker))
			{
				UE_VLOG(Bot, LogGASAI, Log, TEXT("SquadRole -> Flanker (Anchor=%s)"), *AnchorActor->GetActorNameOrLabel());
				if (EventBus && RoleAssignedTag.IsValid())
				{
					EventBus->BroadcastBotTacticalEvent(Bot, RoleAssignedTag, Bot->GetActorLocation());
				}
			}
		}
	}
}

EBotSquadRole UEnemyCombatDirector::GetOrAssignSquadRole(AActor* BotActor)
{
	if (!IsValid(BotActor))
	{
		return EBotSquadRole::Auto;
	}
	RefreshSquadRolesIfNeeded();
	return GetAssignedSquadRole(BotActor);
}

EBotSquadRole UEnemyCombatDirector::GetAssignedSquadRole(const AActor* BotActor) const
{
	if (!BotActor)
	{
		return EBotSquadRole::Auto;
	}
	if (const EBotSquadRole* Found = AssignedSquadRoles.Find(TWeakObjectPtr<AActor>(const_cast<AActor*>(BotActor))))
	{
		return *Found;
	}
	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(BotActor))
	{
		if (DoomChar->TacticalProfile)
		{
			return DoomChar->TacticalProfile->PreferredRole;
		}
	}
	return EBotSquadRole::Auto;
}

bool UEnemyCombatDirector::CanClaimFlushGrenade(const AActor* BotActor, float RequiredNoLOSSec) const
{
	UWorld* World = GetWorld();
	if (!World || !IsValid(BotActor))
	{
		return false;
	}

	bool bValidLKP = false;
	GetLastKnownPlayerPos(bValidLKP);
	if (!bValidLKP)
	{
		return false;
	}

	const double NowSec = World->GetTimeSeconds();
	if ((NowSec - LastPlayerSightingTimeSec) > 12.0)
	{
		return false;
	}

	const float EffThreshold = (RequiredNoLOSSec > 0.0f) ? RequiredNoLOSSec : SquadNoLOSGrenadeThresholdSec;
	if (GetSquadNoLOSSeconds() < EffThreshold)
	{
		return false;
	}

	if ((NowSec - LastFlushGrenadeTimeSec) < static_cast<double>(FlushGrenadeGlobalCooldownSec))
	{
		return false;
	}

	if ((NowSec - PendingGrenadeClaimTimeSec) <= 1.5 && LastGrenadeThrower.IsValid() && LastGrenadeThrower.Get() != BotActor)
	{
		return false;
	}

	return true;
}

bool UEnemyCombatDirector::TryClaimFlushGrenade(AActor* BotActor, float GlobalCooldownSec)
{
	UWorld* World = GetWorld();
	if (!World || !IsValid(BotActor))
	{
		return false;
	}

	const double NowSec = World->GetTimeSeconds();
	const float EffCD = (GlobalCooldownSec > 0.0f) ? GlobalCooldownSec : FlushGrenadeGlobalCooldownSec;
	if ((NowSec - LastFlushGrenadeTimeSec) < static_cast<double>(EffCD))
	{
		return false;
	}

	LastFlushGrenadeTimeSec = NowSec;
	PendingGrenadeClaimTimeSec = NowSec;
	LastGrenadeThrower = BotActor;
	FlushGrenadeGlobalCooldownSec = EffCD;

	UE_VLOG_SEGMENT(BotActor, LogGASAI, Log, BotActor->GetActorLocation(), LastKnownPlayerPos, FColor::Red, TEXT("Claimed FlushGrenade"));
	return true;
}

void UEnemyCombatDirector::RefundFlushGrenadeClaim(AActor* BotActor)
{
	if (BotActor && LastGrenadeThrower.Get() == BotActor)
	{
		LastFlushGrenadeTimeSec = -100.0;
		PendingGrenadeClaimTimeSec = -100.0;
		LastGrenadeThrower.Reset();
	}
}

float UEnemyCombatDirector::GetFlushGrenadeCooldownRemaining() const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return 0.0f;
	}
	const double Elapsed = World->GetTimeSeconds() - LastFlushGrenadeTimeSec;
	return FMath::Max(0.0f, static_cast<float>(static_cast<double>(FlushGrenadeGlobalCooldownSec) - Elapsed));
}

void UEnemyCombatDirector::CleanStaleSummonedDrones() const
{
	for (int32 i = SummonedDrones.Num() - 1; i >= 0; --i)
	{
		AActor* Drone = SummonedDrones[i].DroneActor.Get();
		if (!IsValid(Drone))
		{
			SummonedDrones.RemoveAt(i);
			continue;
		}
		if (const ADoomBaseCharacter* DoomDrone = Cast<ADoomBaseCharacter>(Drone); DoomDrone && DoomDrone->bIsDead)
		{
			SummonedDrones.RemoveAt(i);
		}
	}
}

bool UEnemyCombatDirector::CanSummonDrone(const AActor* MotherActor, int32 MaxPerMother, int32 MaxGlobal) const
{
	if (!IsValid(MotherActor))
	{
		return false;
	}
	CleanStaleSummonedDrones();

	const int32 EffPerMother = (MaxPerMother > 0) ? MaxPerMother : MaxSummonedDronesPerMother;
	const int32 EffGlobal = (MaxGlobal > 0) ? MaxGlobal : MaxSummonedDronesGlobal;

	if (SummonedDrones.Num() >= EffGlobal)
	{
		return false;
	}
	return GetActiveSummonedDroneCount(MotherActor) < EffPerMother;
}

void UEnemyCombatDirector::RegisterSummonedDrone(AActor* MotherActor, AActor* DroneActor)
{
	UWorld* World = GetWorld();
	if (!World || !IsValid(MotherActor) || !IsValid(DroneActor))
	{
		return;
	}
	CleanStaleSummonedDrones();

	FSummonedDroneRecord Rec;
	Rec.MotherActor = MotherActor;
	Rec.DroneActor = DroneActor;
	Rec.SpawnTimeSec = World->GetTimeSeconds();
	SummonedDrones.Add(Rec);

	UE_VLOG_SEGMENT(MotherActor, LogGASAI, Log, MotherActor->GetActorLocation(), DroneActor->GetActorLocation(), FColor::Cyan, TEXT("Registered SummonedDrone"));
}

int32 UEnemyCombatDirector::GetActiveSummonedDroneCount(const AActor* MotherActor) const
{
	CleanStaleSummonedDrones();
	if (!MotherActor)
	{
		return SummonedDrones.Num();
	}
	int32 Count = 0;
	for (const FSummonedDroneRecord& Rec : SummonedDrones)
	{
		if (Rec.MotherActor.Get() == MotherActor)
		{
			++Count;
		}
	}
	return Count;
}
