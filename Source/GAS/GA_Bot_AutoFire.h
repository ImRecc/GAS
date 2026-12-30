// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "GA_Bot_AutoFire.generated.h"

class UAnimMontage;

/**
 * 敌怪通用三拍全自动压制射击技能 (UGA_Bot_AutoFire)
 *
 * 节奏：
 * 1. 短预警（0.25s）：锁定目标、降速进入 0.45x 慢速横移、播 UpperBody 举枪动作；
 * 2. 全自动泼水（0.95~1.45s，间隔 0.105s）：前 2 发带左右警告偏移，后续带散布锥 + 提前量；
 * 3. 停火喘息（0.65s）：恢复移速留出反击窗口。可被弱点受击实时打断。
 */
UCLASS(Blueprintable)
class GAS_API UGA_Bot_AutoFire : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UGA_Bot_AutoFire();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AutoFire|Projectile")
	TSubclassOf<AActor> ProjectileClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AutoFire|Timing", meta = (ClampMin = "0.05"))
	float WindupSeconds = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AutoFire|Timing", meta = (ClampMin = "0.2"))
	float MinBurstDuration = 0.95f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AutoFire|Timing", meta = (ClampMin = "0.2"))
	float MaxBurstDuration = 1.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AutoFire|Timing", meta = (ClampMin = "0.05"))
	float FireIntervalSeconds = 0.105f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AutoFire|Timing", meta = (ClampMin = "0.1"))
	float RecoverySeconds = 0.65f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AutoFire|Ballistics", meta = (ClampMin = "500.0"))
	float ProjectileSpeed = 3500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AutoFire|Ballistics", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float LeadFactor = 0.68f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AutoFire|Ballistics", meta = (ClampMin = "0"))
	int32 WarningShotsCount = 2;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AutoFire|Ballistics", meta = (ClampMin = "0.0"))
	float WarningOffsetYawDeg = 4.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AutoFire|Ballistics", meta = (ClampMin = "0.0"))
	float SpreadHalfAngleDeg = 1.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AutoFire|Ballistics", meta = (ClampMin = "0.0"))
	float MaxLeadTimeSec = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AutoFire|Movement", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float StrafeSpeedScale = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AutoFire|Movement")
	bool bEnableStrafeDuringFire = true;

protected:
	virtual void ActivateAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		const FGameplayEventData* TriggerEventData
	) override;

	virtual void EndAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		bool bReplicateEndAbility,
		bool bWasCancelled
	) override;

private:
	void OnWindupFinished();
	void TickAutoFireShot();
	void OnBurstFinished();
	void OnRecoveryFinished();
	void RestoreWalkSpeed(AActor* Avatar);
	AActor* ResolveHostileTarget(AActor* Avatar) const;

	UPROPERTY()
	TWeakObjectPtr<AActor> LockedTarget;

	UPROPERTY(Transient)
	TWeakObjectPtr<UAnimMontage> ActiveAbilityMontage;

	FTimerHandle WindupTimerHandle;
	FTimerHandle FireLoopTimerHandle;
	FTimerHandle RecoveryTimerHandle;

	int32 ShotsFired = 0;
	int32 TotalShotsToFire = 10;
	bool bSavedWalkSpeed = false;
	float OriginalMaxWalkSpeed = 600.0f;
};
