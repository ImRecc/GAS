// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SpiderSwarmMovementComponent.generated.h"

class ACharacter;
class UCharacterMovementComponent;
class USceneComponent;

/**
 * 自爆蜘蛛虫群机动组件 (USpiderSwarmMovementComponent)
 *
 * - 820 cm/s 高速贴地爬行；
 * - 零 NavMesh 中断视觉随机微跳：仅调制 SkeletalMesh 的 RelativeLocation.Z，不离开地面、不打断 MoveTo，
 *   与 CFLF_AlignMeshToFloorSlope 旋转完全兼容；
 * - 半正弦急变向（Half-Sine Lateral Juke）：带 120cm 侧向墙体探测，防止撞墙抖动。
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

protected:
	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	void RestoreMeshHeight(float DeltaTime);

	UPROPERTY(Transient)
	TWeakObjectPtr<ACharacter> OwnerCharacter;

	UPROPERTY(Transient)
	TWeakObjectPtr<UCharacterMovementComponent> OwnerCMC;

	UPROPERTY(Transient)
	TWeakObjectPtr<USceneComponent> VisualMesh;

	FVector CachedMeshBaseRelLoc = FVector::ZeroVector;
	bool bHasCachedMeshBase = false;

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
};
