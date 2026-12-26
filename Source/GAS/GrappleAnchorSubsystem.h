// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "GrappleAnchorBase.h"
#include "GrappleAnchorSubsystem.generated.h"

/**
 * 供 W_GrappleHUD 绘制的可见锚点候选快照
 */
USTRUCT(BlueprintType)
struct GAS_API FGrappleAnchorCandidate
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Grapple")
	TWeakObjectPtr<AGrappleAnchorBase> Anchor;

	UPROPERTY(BlueprintReadOnly, Category = "Grapple")
	EGrappleAnchorLockState LockState = EGrappleAnchorLockState::Idle;

	UPROPERTY(BlueprintReadOnly, Category = "Grapple")
	float DistanceCm = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Grapple")
	float AngleDeg = 180.0f;
};

/**
 * 钩爪锚点注册与准星锁定子系统 (UGrappleAnchorSubsystem)
 *
 * 低频（25Hz）扫描已注册锚点，计算距离、视角锥角、LOS 可见性与防抖粘滞，
 * 并在新锁定上升沿触发 EGASFeedbackEvent::GrappleLock 清脆机械锁点声。
 */
UCLASS()
class GAS_API UGrappleAnchorSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	UFUNCTION(BlueprintCallable, Category = "Grapple")
	void RegisterAnchor(AGrappleAnchorBase* Anchor);

	UFUNCTION(BlueprintCallable, Category = "Grapple")
	void UnregisterAnchor(AGrappleAnchorBase* Anchor);

	UFUNCTION(BlueprintPure, Category = "Grapple")
	AGrappleAnchorBase* GetLockedAnchor() const { return LockedAnchor.Get(); }

	UFUNCTION(BlueprintPure, Category = "Grapple")
	AGrappleAnchorBase* GetActiveGrapplingAnchor() const { return ActiveGrapplingAnchor.Get(); }

	UFUNCTION(BlueprintCallable, Category = "Grapple")
	void SetActiveGrapplingAnchor(AGrappleAnchorBase* InAnchor);

	const TArray<FGrappleAnchorCandidate>& GetVisibleCandidates() const { return VisibleCandidates; }

	UFUNCTION(BlueprintPure, Category = "Grapple")
	double GetLastLockAcquireTime() const { return LastLockAcquireTime; }

	// --- 可调锁定参数 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Scan")
	float ScanIntervalSec = 0.04f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Scan")
	float DefaultMinRangeCm = 500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Scan")
	float DefaultMaxRangeCm = 2400.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Scan")
	float PeripheralMaxRangeCm = 3500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Scan")
	float LockConeHalfAngleDeg = 20.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Scan")
	float StickyConeBonusDeg = 4.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Scan")
	float PeripheralConeHalfAngleDeg = 40.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Scan")
	float LockAudioDebounceSec = 0.18f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple|Scan")
	int32 MaxVisibleCandidates = 4;

private:
	void PerformCandidateScan(UWorld* World);
	bool HasLineOfSightToAnchor(UWorld* World, const FVector& ViewLoc, const AActor* PlayerPawn, const AGrappleAnchorBase* Anchor) const;

	TArray<TWeakObjectPtr<AGrappleAnchorBase>> RegisteredAnchors;
	TArray<FGrappleAnchorCandidate> VisibleCandidates;

	TWeakObjectPtr<AGrappleAnchorBase> LockedAnchor;
	TWeakObjectPtr<AGrappleAnchorBase> ActiveGrapplingAnchor;

	float ScanAccumulator = 0.0f;
	double LastLockAcquireTime = -10.0;
	double LastLockSoundTime = -10.0;
};
