// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "BotFlushGrenade.generated.h"

class UCameraShakeBase;
class UNiagaraSystem;
class UProjectileMovementComponent;
class USphereComponent;
class UStaticMeshComponent;

/**
 * 反掩体驱赶手雷实体 (ABotFlushGrenade — D4-A)
 * @Purpose 单抛物线抛至玩家掩体侧后方（无复杂墙体反弹 bank-shot），落地后显示零 MID 红色警示圈
 *          并播放递增蜂鸣 1.1–1.35s 引信后引爆，迫使蹲掩体玩家离开原位。
 */
UCLASS(Blueprintable)
class GAS_API ABotFlushGrenade : public AActor
{
	GENERATED_BODY()

public:
	ABotFlushGrenade();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Grenade|Components")
	TObjectPtr<USphereComponent> CollisionSphere;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Grenade|Components")
	TObjectPtr<UProjectileMovementComponent> ProjectileMovement;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Grenade|Components")
	TObjectPtr<UStaticMeshComponent> BodyMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Grenade|Components")
	TObjectPtr<UStaticMeshComponent> WarningRingMesh;

	/** 落地/首次触碰后引信时长（秒，高机动 FPS 锁定 1.10–1.35s） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grenade|Timing", meta = (ClampMin = "0.5"))
	float GroundFuseDurationSec = 1.25f;

	/** 防止异常一直下落不引爆的绝对寿命上限（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grenade|Timing", meta = (ClampMin = "1.0"))
	float MaxTotalLifetimeSec = 2.8f;

	/** 爆炸伤害半径 (cm) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grenade|Damage", meta = (ClampMin = "80.0"))
	float ExplosionRadiusCm = 340.0f;

	/** 爆炸中心基础伤害 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grenade|Damage", meta = (ClampMin = "1.0"))
	float BaseDamage = 32.0f;

	/** 爆炸边缘最低伤害倍率 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grenade|Damage", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MinDamageFraction = 0.35f;

	/** 爆炸物理冲量 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grenade|Damage", meta = (ClampMin = "0.0"))
	float ImpulseStrength = 1200.0f;

	/** 递增警示蜂鸣起始/末端间隔（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grenade|Feedback", meta = (ClampMin = "0.04"))
	float BeepIntervalStartSec = 0.24f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grenade|Feedback", meta = (ClampMin = "0.03"))
	float BeepIntervalEndSec = 0.065f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grenade|Feedback")
	TObjectPtr<UNiagaraSystem> ExplosionVFX = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grenade|Feedback")
	TSubclassOf<UCameraShakeBase> ExplosionCameraShakeClass;

	/** 初始化抛射速度与可选覆写参数 */
	UFUNCTION(BlueprintCallable, Category = "Grenade")
	void InitGrenadeLaunch(AActor* InInstigator, const FVector& LaunchVelocity, float InExplosionRadius = 340.0f, float InGroundFuseSec = 1.25f);

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;

private:
	UFUNCTION()
	void HandleProjectileBounce(const FHitResult& ImpactResult, const FVector& ImpactVelocity);

	UFUNCTION()
	void HandleProjectileStop(const FHitResult& ImpactResult);

	void ArmGrenade(const FVector& HintFloorPoint);
	void UpdateWarningRingVisual(float ProgressAlpha);
	void Detonate();

	TWeakObjectPtr<AActor> ThrowerActor;
	bool bIsArmed = false;
	bool bHasDetonated = false;
	float TotalElapsedSec = 0.0f;
	float ArmedElapsedSec = 0.0f;
	float BeepAccumSec = 0.0f;
};
