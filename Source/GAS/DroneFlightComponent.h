// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Data/AeonixTypes.h"
#include "EnemyMovesetData.h"
#include "Pathfinding/AeonixNavigationPath.h"
#include "DroneFlightComponent.generated.h"

class ACharacter;
class UAeonixNavAgentComponent;
class UCameraShakeBase;
class UCharacterMovementComponent;
class UNiagaraSystem;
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
 * 无人机 3D 战术飞行接管组件 (UDroneFlightComponent) — Option B (Aeonix SVO + 动态非匀速飞行)
 *
 * - 接入 AeonixNavigation 稀疏体素八叉树 (SVO) 异步 3D 寻路（若当前关卡无 Volume 自动优雅回退直飞 + Context Steering）；
 * - 距离自适应飞行包线：远距高飞加速 (1380 cm/s / 880cm)，近距压低可控 (720 cm/s / 320cm)，相对目标高度封顶 <= 950cm 防超 Moveset 门槛；
 * - 同步写入 CMC->MaxFlySpeed 与 Velocity（根治 PhysFlying 钳速锁死）；
 * - 切弯降速 + 起步/出掩体爆发加速 + 半正弦急变向 + 14 向 3D Context Steering 局部避障 + 友军分离排斥；
 * - 在途槽位承诺锁（防 StateTree 1.2s 刷槽折返抽搐）；
 * - 外部接管锁 SetExternalFlightOverride（供自爆无人机三拍 50°–65° 跃升与 700->2250 cm/s 加速俯冲无冲突接管）。
 */
UCLASS(ClassGroup = (AI), meta = (BlueprintSpawnableComponent))
class GAS_API UDroneFlightComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDroneFlightComponent();

	// --- Aeonix 3D SVO 寻路 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Aeonix")
	bool bUseAeonixPathfinding = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Aeonix", meta = (ClampMin = "0.15"))
	float AeonixRepathIntervalSec = 0.60f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Aeonix", meta = (ClampMin = "40.0"))
	float WaypointReachRadiusCm = 135.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Aeonix")
	bool bDrawAeonixDebugPath = false;

	// --- 距离自适应动态速度与高度 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|DynamicFlight", meta = (ClampMin = "100.0"))
	float CruiseSpeed = 780.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|DynamicFlight", meta = (ClampMin = "100.0"))
	float NearDistanceCm = 700.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|DynamicFlight", meta = (ClampMin = "200.0"))
	float FarDistanceCm = 2400.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|DynamicFlight", meta = (ClampMin = "100.0"))
	float NearCruiseSpeed = 720.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|DynamicFlight", meta = (ClampMin = "150.0"))
	float FarCruiseSpeed = 1380.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|DynamicFlight")
	float NearDesiredHeightCm = 320.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|DynamicFlight")
	float FarDesiredHeightCm = 880.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|DynamicFlight")
	float MaxHeightAboveTargetCm = 950.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|DynamicFlight", meta = (ClampMin = "1.0"))
	float BurstSpeedMultiplier = 1.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|DynamicFlight", meta = (ClampMin = "0.1"))
	float BurstDurationSec = 0.50f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|DynamicFlight", meta = (ClampMin = "0.2", ClampMax = "1.0"))
	float MinTurnBrakeScale = 0.55f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|DynamicFlight", meta = (ClampMin = "5.0", ClampMax = "90.0"))
	float TurnBrakeStartAngleDeg = 25.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|DynamicFlight", meta = (ClampMin = "0.2"))
	float SlotCommitDurationSec = 2.2f;

	// --- 基础飞行动力 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Flight", meta = (ClampMin = "100.0"))
	float MaxAcceleration = 2600.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Flight", meta = (ClampMin = "1.0"))
	float TurnInterpSpeed = 7.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Flight")
	float MinHoverHeightAboveFloor = 220.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Flight")
	float DesiredHoverHeightAboveFloor = 380.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Flight")
	float MaxHoverHeightAboveFloor = 1250.0f;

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
	float OverheadSlotMaxHeight = 680.0f;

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
	float DiveVisualMaxPitchDeg = 55.0f;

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

	// --- 袭扰风格与反掩体抢位 (Phase 2) ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Style")
	EDroneHarasserStyle HarasserStyle = EDroneHarasserStyle::Balanced;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Style")
	bool bRandomizeHarasserStyleOnBeginPlay = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Style", meta = (ClampMin = "0.10"))
	float AntiCoverFlushNoLOSSec = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Style", meta = (ClampMin = "0.20"))
	float AntiCoverFlushCooldownSec = 0.90f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Style", meta = (ClampMin = "0.80"))
	float RusherSpeedMultiplier = 1.22f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Style", meta = (ClampMin = "0.80"))
	float KiterSpeedMultiplier = 1.12f;

	// --- 自爆无人机前置机动原型 (Phase 2) ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Kamikaze")
	bool bIsKamikazeDrone = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Kamikaze")
	EKamikazeStagingArchetype KamikazeArchetype = EKamikazeStagingArchetype::CloseDash;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Kamikaze")
	bool bRandomizeKamikazeArchetype = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Kamikaze", meta = (ClampMin = "200.0"))
	float CloseDashMinDistCm = 450.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Kamikaze", meta = (ClampMin = "200.0"))
	float CloseDashMaxDistCm = 850.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Kamikaze", meta = (ClampMin = "400.0"))
	float LongDiveMinDistCm = 1100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Kamikaze", meta = (ClampMin = "500.0"))
	float LongDiveMaxDistCm = 1800.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Kamikaze", meta = (ClampMin = "0.2"))
	float OrbitFeintMinSec = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Kamikaze", meta = (ClampMin = "0.2"))
	float OrbitFeintMaxSec = 3.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Kamikaze", meta = (ClampMin = "400.0"))
	float OrbitFeintRadiusCm = 1150.0f;

	// --- 无人机 3D 音效调制 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio")
	bool bEnableDroneAudio = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio")
	FName HoverSpeedParamName = FName(TEXT("SpeedNorm"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "0.5", ClampMax = "2.0"))
	float HoverPitchMin = 0.90f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "0.5", ClampMax = "2.0"))
	float HoverPitchMax = 1.28f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "0.0", ClampMax = "2.5"))
	float HoverVolumeMin = 0.65f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "0.0", ClampMax = "2.5"))
	float HoverVolumeMax = 0.95f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "200.0", ClampMax = "20000.0"))
	float HoverLowPassMinHz = 2800.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "200.0", ClampMax = "20000.0"))
	float HoverLowPassMaxHz = 19500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "20.0", ClampMax = "175.0"))
	float ServoTurnAngleThresholdDeg = 75.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "0.05", ClampMax = "2.0"))
	float ServoPulseVolumeScale = 0.55f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "20.0"))
	float ServoYawRateThresholdDeg = 55.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "60.0"))
	float ServoAccelJerkThreshold = 150.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "40.0"))
	float ServoVerticalDeltaThreshold = 120.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|Audio", meta = (ClampMin = "0.15"))
	float ServoPulseCooldownSec = 1.25f;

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

	// --- 被击落统一爆炸表现（防止双重爆炸：主动自爆由 GA_Bot_KamikazeExplode 负责） ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|DeathExplosion")
	bool bPlayExplosionOnShotDown = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|DeathExplosion")
	TObjectPtr<UNiagaraSystem> ShotDownExplosionVFX = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|DeathExplosion")
	FVector ShotDownExplosionVFXScale = FVector(1.0f, 1.0f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|DeathExplosion")
	TSubclassOf<UCameraShakeBase> ShotDownCameraShakeClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|DeathExplosion", meta = (ClampMin = "0.0"))
	float ShotDownCameraShakeInnerRadius = 220.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|DeathExplosion", meta = (ClampMin = "10.0"))
	float ShotDownCameraShakeOuterRadius = 1050.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|DeathExplosion", meta = (ClampMin = "0.1"))
	float ShotDownCameraShakeFalloff = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|DeathExplosion")
	FLinearColor ShotDownFlashColor = FLinearColor(1.0f, 0.42f, 0.08f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|DeathExplosion", meta = (ClampMin = "0.0"))
	float ShotDownFlashIntensity = 8500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|DeathExplosion", meta = (ClampMin = "50.0"))
	float ShotDownFlashRadius = 600.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Drone|DeathExplosion", meta = (ClampMin = "0.02"))
	float ShotDownFlashLifeTime = 0.12f;

	// --- 对外控制接口 ---
	UFUNCTION(BlueprintCallable, Category = "Drone|DeathExplosion")
	void HandleDroneDeathPresentation(AActor* KillerActor);

	UFUNCTION(BlueprintCallable, Category = "Drone|Flight")
	void SetFlightGoalLocation(FVector WorldLocation, float OptionalAcceptanceRadius = -1.0f);

	UFUNCTION(BlueprintCallable, Category = "Drone|Flight")
	void SetChaseTarget(AActor* TargetActor, float DesiredStandOffDistance = 320.0f);

	UFUNCTION(BlueprintCallable, Category = "Drone|Flight")
	bool RequestNewOverheadSlot(AActor* TargetActor);

	UFUNCTION(BlueprintCallable, Category = "Drone|Flight")
	bool RequestAntiCoverFlushSlot(AActor* TargetActor);

	UFUNCTION(BlueprintCallable, Category = "Drone|Style")
	void SetHarasserStyle(EDroneHarasserStyle NewStyle);

	UFUNCTION(BlueprintPure, Category = "Drone|Style")
	EDroneHarasserStyle GetHarasserStyle() const { return HarasserStyle; }

	UFUNCTION(BlueprintPure, Category = "Drone|Style")
	float GetLocalNoLOSSeconds() const { return LocalNoLOSSeconds; }

	UFUNCTION(BlueprintCallable, Category = "Drone|Kamikaze")
	void SetKamikazeArchetype(EKamikazeStagingArchetype NewArchetype);

	UFUNCTION(BlueprintPure, Category = "Drone|Kamikaze")
	EKamikazeStagingArchetype GetKamikazeArchetype() const { return KamikazeArchetype; }

	UFUNCTION(BlueprintPure, Category = "Drone|Kamikaze")
	float GetOrbitFeintRemainingSec() const { return OrbitFeintRemainingSec; }

	UFUNCTION(BlueprintPure, Category = "Drone|Kamikaze")
	float GetActiveKamikazeTriggerDistCm() const { return ActiveKamikazeTriggerDistCm; }

	UFUNCTION(BlueprintPure, Category = "Drone|Kamikaze")
	bool IsReadyToTriggerKamikazeDiveAtDistance(float Distance2D) const;

	UFUNCTION(BlueprintCallable, Category = "Drone|Flight")
	void BeginFallbackOrbit(AActor* OrbitCenterActor = nullptr);

	UFUNCTION(BlueprintCallable, Category = "Drone|Flight")
	void StopFlightMovement();

	/** 外部技能接管飞行（如自爆无人机 50°–65° 跃升与 700->2250 cm/s 加速俯冲），自动解锁 MaxFlySpeed 并清零飞行制动 */
	UFUNCTION(BlueprintCallable, Category = "Drone|Flight")
	void SetExternalFlightOverride(bool bOverride, float OverrideMaxFlySpeed = 2400.0f);

	UFUNCTION(BlueprintCallable, Category = "Drone|Feedback")
	void AddRecoilKick(FVector WorldImpulseDir, float Strength = 220.0f);

	UFUNCTION(BlueprintCallable, Category = "Drone|Feedback")
	void AddHitKnockback(FVector WorldImpulseVelocity);

	UFUNCTION(BlueprintCallable, Category = "Drone|Visual")
	void SetVisualTiltComponent(USceneComponent* InVisualComp);

	UFUNCTION(BlueprintCallable, Category = "Drone|Audio")
	void SetHoverAudioSuppressedForDive(bool bSuppressed, bool bHardCut = false);

	UFUNCTION(BlueprintPure, Category = "Drone|Flight")
	EDroneFlightMode GetCurrentFlightMode() const { return CurrentMode; }

	UFUNCTION(BlueprintPure, Category = "Drone|Flight")
	bool IsExternalFlightOverrideActive() const { return bExternalFlightOverride; }

	UFUNCTION(BlueprintPure, Category = "Drone|Flight")
	bool IsAeonixPathPending() const { return bAeonixPathPending; }

	UFUNCTION(BlueprintPure, Category = "Drone|Flight")
	FVector GetCurrentGoalLocation() const { return GoalLocation; }

	const TArray<FVector>& GetAeonixWaypoints() const { return AeonixWaypoints; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	UFUNCTION()
	void HandleAeonixPathComplete(EAeonixPathFindStatus PathFindStatus);

	UFUNCTION()
	void HandleOwnerDied(AActor* DeadActor, AActor* KillerActor);

	void RequestAeonixPathTo(UWorld* World, const FVector& Origin, const FVector& Destination);
	FVector GetActiveSteerTarget(const UWorld* World, const FVector& Origin, const FVector& FinalGoal);
	FVector ComputeContextSteerDirection(const UWorld* World, const FVector& Origin, const FVector& DesiredDir, const FVector& CurrentVel, float ProbeLen);
	void ApplyAltitudeClamp(const UWorld* World, const FVector& Origin, const AActor* FocusActor, float DesiredHeightAboveFloor, float MaxSpeedForClamp, FVector& InOutDesiredVelocity) const;
	void UpdateVisualBobAndTilt(float DeltaTime, const FVector& CurrentVelocity, float EffectiveRefSpeed, float ActiveMaxPitchDeg);
	void TriggerServoPulseSFX(UWorld* World, const FVector& Origin);

	UPROPERTY(Transient)
	TWeakObjectPtr<ACharacter> OwnerCharacter;

	UPROPERTY(Transient)
	TWeakObjectPtr<UCharacterMovementComponent> OwnerCMC;

	UPROPERTY(Transient)
	TWeakObjectPtr<USceneComponent> VisualTiltComp;

	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> ChaseOrOrbitTarget;

	UPROPERTY(Transient)
	TObjectPtr<UAeonixNavAgentComponent> AeonixNavAgent = nullptr;

	FAeonixNavigationPath ActiveAeonixPath;
	TArray<FVector> AeonixWaypoints;
	int32 CurrentWaypointIndex = 0;
	FVector LastAeonixGoal = FVector::ZeroVector;
	float AeonixRepathCooldownSec = 0.0f;
	float AeonixPendingElapsedSec = 0.0f;
	bool bAeonixPathPending = false;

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
	float SlotCommitRemainingSec = 0.0f;

	float LosCheckAccumSec = 0.0f;
	float LocalNoLOSSeconds = 0.0f;
	float AntiCoverFlushCooldownRemaining = 0.0f;
	bool bPrevHadTargetLOS = true;
	float BurstRemainingSec = 0.0f;
	float CurrentDynamicSpeed = 780.0f;

	float ActiveKamikazeTriggerDistCm = 1200.0f;
	float OrbitFeintRemainingSec = 0.0f;
	float FeintDirSign = 1.0f;
	float FeintAltWavePhase = 0.0f;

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
	bool bSuppressHoverForDive = false;
	bool bExternalFlightOverride = false;
	bool bDeathPresentationHandled = false;
	float CachedNormalBrakingDecel = 1100.0f;
};
