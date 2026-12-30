// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "EnemyMovesetData.h"
#include "SpiderSwarmMovementComponent.generated.h"

class ACharacter;
class UCharacterMovementComponent;
class USceneComponent;

/**
 * 自爆蜘蛛虫群机动 + 程序化视觉驱动 + 爬行音频组件 (USpiderSwarmMovementComponent)
 *
 * - 820 cm/s 高速贴地爬行；
 * - 零 NavMesh 中断视觉随机微跳（仅调制 SkeletalMesh RelativeLocation.Z）；
 * - 半正弦急变向（带 120cm 侧向墙体安全探测）；
 * - 统一输出斜坡法线对齐 + 程序化爬行摆动（Roll ±12° / Pitch ±5.5° / 呼吸缩放 ±5%）
 *   + 急变向内侧压倾（±25°）+ 飞扑滞空抬头（+35°）与速度方向俯仰追踪；
 * - 近距递增 3D 爬行托管循环音（SpiderCrawlLoop），滞空/静止/攻击/死亡自动淡出。
 */
UCLASS(ClassGroup = (AI), meta = (BlueprintSpawnableComponent))
class GAS_API USpiderSwarmMovementComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USpiderSwarmMovementComponent();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|Movement", meta = (ClampMin = "150.0"))
	float CrawlSpeed = 820.0f;

	// --- 视觉随机微跳（零 NavMesh 中断） ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|VisualHop")
	bool bEnableVisualMicroHop = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|VisualHop", meta = (ClampMin = "0.1"))
	float HopIntervalMin = 0.85f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|VisualHop", meta = (ClampMin = "0.1"))
	float HopIntervalMax = 1.85f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|VisualHop", meta = (ClampMin = "0.08"))
	float HopDurationMin = 0.22f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|VisualHop", meta = (ClampMin = "0.08"))
	float HopDurationMax = 0.34f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|VisualHop", meta = (ClampMin = "0.0"))
	float HopHeightMinCm = 20.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|VisualHop", meta = (ClampMin = "0.0"))
	float HopHeightMaxCm = 38.0f;

	// --- 半正弦急变向 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|Juke")
	bool bEnableHalfSineJuke = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|Juke", meta = (ClampMin = "0.2"))
	float JukeIntervalMin = 1.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|Juke", meta = (ClampMin = "0.2"))
	float JukeIntervalMax = 2.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|Juke", meta = (ClampMin = "0.15"))
	float JukeDurationMin = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|Juke", meta = (ClampMin = "0.15"))
	float JukeDurationMax = 0.65f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|Juke", meta = (ClampMin = "0.0"))
	float JukePeakLateralSpeed = 400.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|Juke", meta = (ClampMin = "50.0"))
	float MinTargetDistForJukeCm = 300.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|Juke", meta = (ClampMin = "60.0"))
	float JukeLedgeProbeDepthCm = 220.0f;

	// --- 虫群友军分离排斥 (Phase 2) ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|Swarm", meta = (ClampMin = "40.0"))
	float SpiderSeparationRadiusCm = 175.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|Swarm", meta = (ClampMin = "0.0"))
	float SpiderSeparationStrength = 340.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|Swarm", meta = (ClampMin = "0.02"))
	float SeparationEvalIntervalSec = 0.08f;

	// --- 蜘蛛视觉/行为变体 (Phase 2 D1-A：CPD[3..9] 零 MID 换色) ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|Variant")
	ESpiderKamikazeVariant SpiderVariant = ESpiderKamikazeVariant::Standard;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|Variant")
	bool bRandomizeVariantOnBeginPlay = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|Variant", meta = (ClampMin = "0.5"))
	float InstantLeapSpeedScale = 1.12f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|Variant", meta = (ClampMin = "0.5"))
	float InstantProximitySpeedScale = 1.16f;

	UFUNCTION(BlueprintCallable, Category = "Spider|Variant")
	void SetSpiderVariant(ESpiderKamikazeVariant NewVariant);

	UFUNCTION(BlueprintPure, Category = "Spider|Variant")
	ESpiderKamikazeVariant GetSpiderVariant() const { return SpiderVariant; }

	// --- 程序化爬行 / 斜坡对齐 / 滞空姿态 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|ProceduralAnim")
	bool bEnableProceduralAnim = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|ProceduralAnim", meta = (ClampMin = "1.0"))
	float FloorSlopeInterpSpeed = 12.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|ProceduralAnim", meta = (ClampMin = "0.0", ClampMax = "75.0"))
	float MaxFloorSlopeTiltDeg = 35.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|ProceduralAnim", meta = (ClampMin = "0.5"))
	float CrawlWobbleFreqHz = 6.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|ProceduralAnim", meta = (ClampMin = "0.0"))
	float CrawlRollAmpDeg = 12.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|ProceduralAnim", meta = (ClampMin = "0.0"))
	float CrawlPitchAmpDeg = 5.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|ProceduralAnim", meta = (ClampMin = "0.0", ClampMax = "0.25"))
	float CrawlBreathScaleAmp = 0.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|ProceduralAnim", meta = (ClampMin = "0.0"))
	float JukeBankRollDeg = 25.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|ProceduralAnim", meta = (ClampMin = "0.0", ClampMax = "75.0"))
	float AirborneLaunchPitchDeg = 35.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|ProceduralAnim", meta = (ClampMin = "1.0"))
	float VisualRotInterpSpeed = 14.0f;

	// --- 近距爬行托管音频 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|Audio")
	bool bEnableCrawlLoopAudio = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|Audio", meta = (ClampMin = "0.4", ClampMax = "2.5"))
	float CrawlAudioPitchMin = 0.85f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spider|Audio", meta = (ClampMin = "0.4", ClampMax = "2.5"))
	float CrawlAudioPitchMax = 1.38f;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	void RestoreMeshPose(float DeltaTime);
	void UpdateSlopeQuat(const ACharacter* Char, const UCharacterMovementComponent* CMC, float DeltaTime);
	void ApplyMeshRotation(USceneComponent* Mesh, float ActorPitchDeg, float ActorRollDeg, float DeltaTime);
	void UpdateCrawlLoopAudio(UWorld* World, ACharacter* Char, bool bShouldPlay, float GroundSpeed, float DeltaTime);
	void ApplyVariantThemeAndSpeed();
	bool IsJukeSideSafe(const UWorld* World, const ACharacter* Char, const FVector& Origin, const FVector& Right2D, float Sign) const;

	UPROPERTY(Transient)
	TWeakObjectPtr<ACharacter> OwnerCharacter;

	UPROPERTY(Transient)
	TWeakObjectPtr<UCharacterMovementComponent> OwnerCMC;

	UPROPERTY(Transient)
	TWeakObjectPtr<USceneComponent> VisualMesh;

	FVector CachedMeshBaseRelLoc = FVector::ZeroVector;
	FVector CachedMeshBaseRelScale = FVector::OneVector;
	float BaseMeshYawOffsetDeg = -90.0f;
	bool bHasCachedMeshBase = false;

	FQuat CurrentSlopeTiltQuat = FQuat::Identity;
	float CrawlPhaseRad = 0.0f;
	float CrawlAudioModAccumSec = 0.0f;
	double LastCrawlStartFailWorldTime = -10.0;

	float NextHopCountdown = 1.0f;
	float ActiveHopElapsed = 0.0f;
	float ActiveHopDuration = 0.28f;
	float ActiveHopHeight = 28.0f;
	bool bIsHopping = false;

	float NextJukeCountdown = 1.4f;
	float ActiveJukeElapsed = 0.0f;
	float ActiveJukeDuration = 0.55f;
	float ActiveJukeSign = 1.0f;
	bool bIsJuking = false;
	float ActiveJukeBankAlpha = 0.0f;

	FVector CachedSeparationVel2D = FVector::ZeroVector;
	float SeparationEvalAccumSec = 0.0f;
};
