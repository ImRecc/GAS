// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EnemyMovesetData.h"
#include "Subsystems/WorldSubsystem.h"
#include "GASDevDebugSubsystem.generated.h"

/**
 * 开发者 AI 测试与运行时观测子系统 (UGASDevDebugSubsystem)
 *
 * 仅在非 Shipping 构建生效；提供：
 * - gas.bot.{spawn,clear,freeze,forcega,forcestyle,forceintent,stagger,hp,help}
 * - gas.ai.{director,draw}
 * - gas.telemetry.mark
 */
UCLASS()
class GAS_API UGASDevDebugSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** 供 CFLF_EvaluateBotTacticalIntent 查询是否锁定了调试战术意图 */
	bool TryGetForcedIntent(const AActor* BotActor, EEnemyTacticalIntent& OutIntent) const;

	void SetForcedIntent(AActor* BotActor, EEnemyTacticalIntent Intent);
	void ClearForcedIntent(AActor* BotActor);

	void SetBotFrozen(AActor* BotActor, bool bFrozen);
	void SetOverlayEnabled(bool bEnabled, const FString& FilterName);

	/** 解析准星所指或最近的存活敌方 Bot */
	static AActor* FindTargetBotForConsole(UWorld* World);

	/** 供 Console Command 调用的别名生成入口 */
	static bool SpawnBotByAlias(UWorld* World, const FString& Alias, float DistanceCm, int32 Count);

private:
	TMap<TWeakObjectPtr<AActor>, EEnemyTacticalIntent> ForcedIntentMap;
	TSet<TWeakObjectPtr<AActor>> FrozenBots;
	bool bDrawOverlay = false;
	FString DrawFilter = TEXT("all");
	float OverlayAccumSec = 0.0f;
};
