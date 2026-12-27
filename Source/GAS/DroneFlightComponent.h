// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "DroneFlightComponent.generated.h"

class ACharacter;
class UCharacterMovementComponent;
class USceneComponent;

UENUM(BlueprintType)
enum class EDroneFlightMode : uint8
{
	Idle		UMETA(DisplayName = "悬停待命 / Idle"),
	MoveToGoal	UMETA(DisplayName = "飞向目标点 / MoveToGoal"),
	ChaseTarget	UMETA(DisplayName = "追踪目标 / ChaseTarget"),
	OrbitTarget	UMETA(DisplayName = "环绕兜底 / OrbitTarget")
};

/**
 * 无人机 3D 战术飞行接管组件 (UDroneFlightComponent)
 *
 * 为游走无人机 (BP_enemy_Drone_Harasser) 与自爆无人机 (BP_enemy_Drone_Kamikaze) 提供：
 * - MOVE_Flying 无地面重力 3D 移动 + 自动禁用自动脚步声
 * - 5 射线触须避障 + 地面安全高度钳制
 * - 开火后坐力脉冲与受击/踩怪击退衰减
 * - 视觉模型悬停上下起伏 + 速度方向 Pitch/Roll 倾斜
 * - EQS 无有效地面点时自动切环绕兜底，绝不空中罚站
 */
UCLASS(ClassGroup = (AI), meta = (BlueprintSpawnableComponent))
class GAS_API UDroneFlightComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDroneFlightComponent();

	// --- 飞行动力 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Flight", meta = (ClampMin = "100.0"))
	float CruiseSpeed = 560.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Flight", meta = (ClampMin = "100.0"))
	float MaxAcceleration = 1400.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Flight", meta = (ClampMin = "1.0"))
	float TurnInterpSpeed = 6.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Flight")
	float MinHoverHeightAboveFloor = 200.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Flight")
	float DesiredHoverHeightAboveFloor = 340.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Flight")
	float MaxHoverHeightAboveFloor = 650.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Flight", meta = (ClampMin = "20.0"))
	float ArrivalRadius = 110.0f;

	// --- 5 射线触须避障 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Avoidance", meta = (ClampMin = "50.0"))
	float WhiskerLength = 220.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Avoidance", meta = (ClampMin = "0.0"))
	float WhiskerAvoidStrength = 1.6f;

	// --- 视觉悬停与速度倾斜 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Visual")
	float HoverBobAmplitudeCm = 14.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Visual")
	float HoverBobFrequencyHz = 0.85f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Visual")
	float MaxPitchBankDeg = 18.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Visual")
	float MaxRollBankDeg = 22.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Visual")
	float VisualTiltInterpSpeed = 8.0f;

	// --- 环绕兜底与出生升空 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Orbit")
	float FallbackOrbitRadius = 750.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Orbit")
	float FallbackOrbitAngularSpeedDeg = 42.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Spawn")
	bool bAutoLiftOnBeginPlay = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Spawn")
	float InitialLiftHeightCm = 240.0f;

	// --- 无人机 3D 音效调制 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio")
	bool bEnableDroneAudio = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "0.5", ClampMax = "2.0"))
	float HoverPitchMin = 0.88f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "0.5", ClampMax = "2.0"))
	float HoverPitchMax = 1.24f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float HoverVolumeMin = 0.65f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float HoverVolumeMax = 1.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "100.0"))
	float FlybyMinSpeed = 520.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "100.0"))
	float FlybyMaxDistanceCm = 750.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "0.5"))
	float FlybyCooldownSec = 3.5f;

	// --- 对外控制接口 ---
	UFUNCTION(BlueprintCallable, Category = "Drone|Flight")
	void SetFlightGoalLocation(FVector WorldLocation, float OptionalAcceptanceRadius = -1.0f);

	UFUNCTION(BlueprintCallable, Category = "Drone|Flight")
	void SetChaseTarget(AActor* TargetActor, float DesiredStandOffDistance = 320.0f);

	UFUNCTION(BlueprintCallable, Category = "Drone|Flight")
	void BeginFallbackOrbit(AActor* OrbitCenterActor = nullptr);

	UFUNCTION(BlueprintCallable, Category = "Drone|Flight")
	void StopFlightMovement();

	UFUNCTION(BlueprintCallable, Category = "Drone|Feedback")
	void AddRecoilKick(FVector WorldImpulseDir, float Strength = 220.0f);

	UFUNCTION(BlueprintCallable, Category = "Drone|Feedback")
	void AddHitKnockback(FVector WorldImpulseVelocity);

	UFUNCTION(BlueprintCallable, Category = "Drone|Visual")
	void SetVisualTiltComponent(USceneComponent* InVisualComp);

	UFUNCTION(BlueprintPure, Category = "Drone|Flight")
	EDroneFlightMode GetCurrentFlightMode() const { return CurrentMode; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	FVector ComputeAvoidanceVector(const UWorld* World, const FVector& Origin, const FVector& DesiredDir) const;
	void ApplyAltitudeClamp(const UWorld* World, const FVector& Origin, FVector& InOutDesiredVelocity) const;
	void UpdateVisualBobAndTilt(float DeltaTime, const FVector& CurrentVelocity);

	UPROPERTY(Transient)
	TWeakObjectPtr<ACharacter> OwnerCharacter;

	UPROPERTY(Transient)
	TWeakObjectPtr<UCharacterMovementComponent> OwnerCMC;

	UPROPERTY(Transient)
	TWeakObjectPtr<USceneComponent> VisualTiltComp;

	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> ChaseOrOrbitTarget;

	EDroneFlightMode CurrentMode = EDroneFlightMode::Idle;
	FVector GoalLocation = FVector::ZeroVector;
	float ActiveAcceptanceRadius = 110.0f;
	float ChaseStandOffDistance = 320.0f;
	float OrbitAngleRad = 0.0f;
	float HoverPhaseTime = 0.0f;
	FVector CachedVisualBaseRelLoc = FVector::ZeroVector;
	FRotator CachedVisualBaseRelRot = FRotator::ZeroRotator;
	bool bHasCachedVisualBase = false;

	FVector ExternalImpulseVelocity = FVector::ZeroVector;
	float AudioModulationAccumSec = 0.0f;
	double LastFlybyWorldTime = -10.0;
};
