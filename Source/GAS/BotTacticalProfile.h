// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "EnemyMovesetData.h"
#include "BotTacticalProfile.generated.h"

/**
 * Bot 战术角色与行为倾向配置表 (UBotTacticalProfile)
 * @Purpose 数据驱动替代蓝图/StateTree 中对 "DA_Moveset_Turret" / "DA_Moveset_Sniper" 的硬编码字符串判断，
 *          并集中驱动 Phase 3 F.E.A.R. 式小队角色分工、狙击射后缩掩体、反掩体手雷 (D4-A) 与无人机召唤 (D5-A)。
 */
UCLASS(BlueprintType)
class GAS_API UBotTacticalProfile : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** 期望的小队角色（Auto 表示由 EnemyCombatDirector 动态分配 Anchor / Flanker） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Role")
	EBotSquadRole PreferredRole = EBotSquadRole::Auto;

	/** 是否为双态重装炮台（替代旧版 "DA_Moveset_Turret" 硬编码） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Archetype")
	bool bIsDualStanceTurret = false;

	/** 是否为远距风筝狙击手（替代旧版 "DA_Moveset_Sniper" 硬编码） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Archetype")
	bool bIsKitingSniper = false;

	/** 担任火力锚点/架枪压制者的倾向权重 (0~1) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Tendency", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float DeployTendency = 0.0f;

	/** 担任侧翼包抄手的倾向权重 (0~1) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Tendency", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float FlankTendency = 0.5f;

	/** 反掩体驱赶手雷使用倾向权重 (0~1) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Tendency", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float FlushGrenadeTendency = 0.0f;

	/** 召唤袭扰无人机的倾向权重 (0~1) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Tendency", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SummonDroneTendency = 0.0f;

	/** 是否允许投掷反掩体驱赶手雷 (D4-A) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Capabilities")
	bool bCanThrowFlushGrenade = false;

	/** 是否允许召唤袭扰无人机 (D5-A) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Capabilities")
	bool bCanSummonDrones = false;

	/** 开火后强制缩回掩体的最小时长（秒；狙击手 1.2s，炮台 0.0s） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Sniper", meta = (ClampMin = "0.0"))
	float PostShotCoverDurationMinSec = 0.0f;

	/** 开火后强制缩回掩体的最大时长（秒；狙击手 1.6s，炮台 0.0s） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Sniper", meta = (ClampMin = "0.0"))
	float PostShotCoverDurationMaxSec = 0.0f;

	/** 炮台失视野多久后收架换位（秒，高机动 FPS 基线 1.5s） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Turret", meta = (ClampMin = "0.2"))
	float TurretUndeployNoLOSSec = 1.5f;

	/** 狙击手进入风筝后撤的水平距离阈值 (cm) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Sniper", meta = (ClampMin = "200.0"))
	float SniperKiteEnterDistCm = 950.0f;

	/** 狙击手退出风筝后撤的水平距离迟滞阈值 (cm) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Sniper", meta = (ClampMin = "300.0"))
	float SniperKiteExitDistCm = 1250.0f;

	/** 狙击手被逼到墙角后触发紧急腰射的距离阈值 (cm) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Sniper", meta = (ClampMin = "150.0"))
	float SniperCornerPanicDistCm = 500.0f;

	/** 小队失视野多久后允许投掷驱赶手雷（秒，高机动 FPS 锁定区间 1.3~1.6s） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Grenade", meta = (ClampMin = "0.5"))
	float GrenadeFlushNoLOSSec = 1.4f;

	/** 进战后至少等待多久才允许第一次召唤无人机（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Summon", meta = (ClampMin = "0.0"))
	float SummonCombatDelaySec = 2.0f;

	/** 单只母体召唤无人机的冷却时间（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tactical|Summon", meta = (ClampMin = "2.0"))
	float SummonCooldownSec = 14.0f;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override
	{
		return FPrimaryAssetId(TEXT("BotTacticalProfile"), GetFName());
	}
};
