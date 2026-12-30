// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#if WITH_GAMEPLAY_DEBUGGER

#include "CoreMinimal.h"
#include "GameplayDebuggerCategory.h"

class AActor;
class APlayerController;

/**
 * UE 原生 GameplayDebugger 分类（按 `'` 键 -> GASAI）
 * 实时展示准星/选中 Bot 的 StateTree / Utility Intent / Token / NoLOS / ASC Tags / GA / Montage / DroneFlight 状态。
 */
class FGameplayDebuggerCategory_GASAI : public FGameplayDebuggerCategory
{
public:
	FGameplayDebuggerCategory_GASAI();

	static TSharedRef<FGameplayDebuggerCategory> MakeInstance();

	virtual void CollectData(APlayerController* OwnerPC, AActor* DebugActor) override;
	virtual void DrawData(APlayerController* OwnerPC, FGameplayDebuggerCanvasContext& CanvasContext) override;

private:
	struct FDebugSnapshot
	{
		bool bHasBot = false;
		FString BotName;
		FString BotClass;
		FVector BotLocation = FVector::ZeroVector;
		float Health = 0.0f;
		float MaxHealth = 0.0f;
		bool bIsDead = false;
		FString MoveStyle;
		FString MoveStatus;
		float Speed2D = 0.0f;
		float MaxWalkSpeed = 0.0f;
		float NoLOSDuration = 0.0f;
		bool bHasAttackToken = false;
		FString DirectorSummary;
		FString ActiveTags;
		FString ActiveAbilities;
		FString PlayingMontage;
		bool bHasDroneFlight = false;
		FString DroneMode;
		bool bAeonixPending = false;
		FVector DroneGoal = FVector::ZeroVector;
		float ChargePoiseCur = 0.0f;
		float ChargePoiseMax = 0.0f;
		FString Phase2Summary;
		FString SquadRole;
		FString TacticalProfileName;
		float SquadNoLOS = 0.0f;
		float GrenadeCD = 0.0f;
		bool bPostShotCover = false;
		int32 SummonedCount = 0;
		bool bHasValidLKP = false;
		FVector LKPLocation = FVector::ZeroVector;

		void Serialize(FArchive& Ar);
	};

	FDebugSnapshot DataPack;
};

#endif // WITH_GAMEPLAY_DEBUGGER
