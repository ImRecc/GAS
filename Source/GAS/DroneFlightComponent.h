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
 * 无人机 3D 战术飞行接管组件 (UDroneFlightComponent) — Stage 2 升级版
 *
 * - MOVE_Flying 无地面重力 3D 高机动飞行（默认 780 cm/s）
 * - 14 向 3D Context Steering（6 主轴 + 8 对角）Interest - Danger 避障 + 友军空中分离排斥
 * - 8 扇区头顶方位槽调度（彻底摆脱地面 EQS_Bot_Flank）
 * - 半正弦急变向 + 滚转压弯（MaxRollBankDeg = 36°）+ 变向主动伺服脉冲音
 * - 动态悬停音频（高存在感音量/LPF/Pitch 曲线 + 威胁近距 Ducking）
 */
UCLASS(ClassGroup = (AI), meta = (BlueprintSpawnableComponent))
class GAS_API UDroneFlightComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDroneFlightComponent();

	// --- 飞行动力 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Flight", meta = (ClampMin = "100.0"))
	float CruiseSpeed = 780.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Flight", meta = (ClampMin = "100.0"))
	float MaxAcceleration = 2200.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Flight", meta = (ClampMin = "1.0"))
	float TurnInterpSpeed = 7.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Flight")
	float MinHoverHeightAboveFloor = 220.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Flight")
	float DesiredHoverHeightAboveFloor = 380.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Flight")
	float MaxHoverHeightAboveFloor = 720.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Flight", meta = (ClampMin = "20.0"))
	float ArrivalRadius = 110.0f;

	// --- 14 向 3D Context Steering & 友军分离 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Avoidance", meta = (ClampMin = "80.0"))
	float ContextProbeLength = 340.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Avoidance", meta = (ClampMin = "0.02"))
	float ContextEvalIntervalSec = 0.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Avoidance", meta = (ClampMin = "80.0"))
	float AllySeparationRadiusCm = 380.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Avoidance", meta = (ClampMin = "0.0"))
	float AllySeparationWeight = 1.35f;

	// --- 头顶方位槽 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|OverheadSlot", meta = (ClampMin = "250.0"))
	float OverheadSlotMinRadius = 680.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|OverheadSlot", meta = (ClampMin = "300.0"))
	float OverheadSlotMaxRadius = 1550.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|OverheadSlot")
	float OverheadSlotMinHeight = 320.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|OverheadSlot")
	float OverheadSlotMaxHeight = 620.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|OverheadSlot", meta = (ClampMin = "0.8"))
	float OverheadSlotRepickIntervalSec = 3.2f;

	// --- 半正弦急变向 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Juke")
	bool bEnableHalfSineJuke = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Juke", meta = (ClampMin = "0.4"))
	float JukeIntervalMin = 1.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Juke", meta = (ClampMin = "0.4"))
	float JukeIntervalMax = 2.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Juke", meta = (ClampMin = "0.15"))
	float JukeDurationMin = 0.48f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Juke", meta = (ClampMin = "0.15"))
	float JukeDurationMax = 0.72f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Juke", meta = (ClampMin = "0.0"))
	float JukePeakLateralSpeed = 420.0f;

	// --- 视觉悬停与速度倾斜 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Visual")
	float HoverBobAmplitudeCm = 14.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Visual")
	float HoverBobFrequencyHz = 0.85f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Visual")
	float MaxPitchBankDeg = 22.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Visual")
	float MaxRollBankDeg = 36.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Visual")
	float VisualTiltInterpSpeed = 11.0f;

	// --- 环绕兜底与出生升空 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Orbit")
	float FallbackOrbitRadius = 780.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Orbit")
	float FallbackOrbitAngularSpeedDeg = 48.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Spawn")
	bool bAutoLiftOnBeginPlay = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Spawn")
	float InitialLiftHeightCm = 280.0f;

	// --- 无人机 3D 音效调制（Stage 2 高存在感） ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio")
	bool bEnableDroneAudio = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "0.5", ClampMax = "2.0"))
	float HoverPitchMin = 0.85f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "0.5", ClampMax = "2.0"))
	float HoverPitchMax = 1.42f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "0.0", ClampMax = "2.5"))
	float HoverVolumeMin = 1.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "0.0", ClampMax = "2.5"))
	float HoverVolumeMax = 1.55f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "200.0", ClampMax = "20000.0"))
	float HoverLowPassMinHz = 1800.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "200.0", ClampMax = "20000.0"))
	float HoverLowPassMaxHz = 18500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "20.0"))
	float ServoYawRateThresholdDeg = 95.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "80.0"))
	float ServoAccelJerkThreshold = 340.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "0.2"))
	float ServoPulseCooldownSec = 0.55f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio")
	bool bTriggerThreatDuckOnCloseApproach = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "200.0"))
	float ThreatDuckApproachDistCm = 1450.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "100.0"))
	float FlybyMinSpeed = 520.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "100.0"))
	float FlybyMaxDistanceCm = 950.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "0.5"))
	float FlybyCooldownSec = 3.0f;

	// --- 对外控制接口 ---
	UFUNCTION(BlueprintCallable, Category = "Drone|Flight")
	void SetFlightGoalLocation(FVector WorldLocation, float OptionalAcceptanceRadius = -1.0f);

	UFUNCTION(BlueprintCallable, Category = "Drone|Flight")
	void SetChaseTarget(AActor* TargetActor, float DesiredStandOffDistance = 320.0f);

	UFUNCTION(BlueprintCallable, Category = "Drone|Flight")
	bool RequestNewOverheadSlot(AActor* TargetActor);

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
	FVector ComputeContextSteerDirection(const UWorld* World, const FVector& Origin, const FVector& DesiredDir, const FVector& CurrentVel);
	void ApplyAltitudeClamp(const UWorld* World, const FVector& Origin, FVector& InOutDesiredVelocity) const;
	void UpdateVisualBobAndTilt(float DeltaTime, const FVector& CurrentVelocity);
	void TriggerServoPulseSFX(UWorld* World, const FVector& Origin);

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

	FVector CachedContextSteerDir = FVector::ForwardVector;
	float ContextEvalAccumSec = 0.0f;
	float SlotRepickCountdown = 1.8f;

	float NextJukeCountdown = 2.0f;
	float ActiveJukeElapsed = 0.0f;
	float ActiveJukeDuration = 0.58f;
	float ActiveJukeSign = 1.0f;
	bool bIsJuking = false;

	FVector ExternalImpulseVelocity = FVector::ZeroVector;
	float AudioModulationAccumSec = 0.0f;
	double LastFlybyWorldTime = -10.0;
	FVector PrevAudioVelocity = FVector::ZeroVector;
	float PrevAudioYawDeg = 0.0f;
	double LastServoPulseWorldTime = -10.0;
	double LastThreatDuckWorldTime = -10.0;
};
