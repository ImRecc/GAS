// Copyright Epic Games, Inc. All Rights Reserved.

#include "GrappleAnchorSubsystem.h"

#include "CollisionQueryParams.h"
#include "Engine/World.h"
#include "GASAudioSubsystem.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

bool UGrappleAnchorSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld();
}

TStatId UGrappleAnchorSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UGrappleAnchorSubsystem, STATGROUP_Tickables);
}

void UGrappleAnchorSubsystem::RegisterAnchor(AGrappleAnchorBase* Anchor)
{
	if (!IsValid(Anchor))
	{
		return;
	}
	RegisteredAnchors.AddUnique(Anchor);
}

void UGrappleAnchorSubsystem::UnregisterAnchor(AGrappleAnchorBase* Anchor)
{
	RegisteredAnchors.Remove(Anchor);
	if (LockedAnchor.Get() == Anchor)
	{
		LockedAnchor.Reset();
	}
	if (ActiveGrapplingAnchor.Get() == Anchor)
	{
		ActiveGrapplingAnchor.Reset();
	}
}

void UGrappleAnchorSubsystem::SetActiveGrapplingAnchor(AGrappleAnchorBase* InAnchor)
{
	AGrappleAnchorBase* Prev = ActiveGrapplingAnchor.Get();
	if (Prev && Prev != InAnchor)
	{
		Prev->SetBeaconLockState(EGrappleAnchorLockState::Idle);
	}
	ActiveGrapplingAnchor = InAnchor;
	if (InAnchor)
	{
		InAnchor->SetBeaconLockState(EGrappleAnchorLockState::Grappling);
	}
}

void UGrappleAnchorSubsystem::Tick(float DeltaTime)
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld() || RegisteredAnchors.Num() == 0)
	{
		if (VisibleCandidates.Num() > 0)
		{
			VisibleCandidates.Reset();
		}
		LockedAnchor.Reset();
		return;
	}

	ScanAccumulator += DeltaTime;
	if (ScanAccumulator < FMath::Max(0.01f, ScanIntervalSec))
	{
		return;
	}
	ScanAccumulator = 0.0f;

	PerformCandidateScan(World);
}

bool UGrappleAnchorSubsystem::HasLineOfSightToAnchor(
	UWorld* World,
	const FVector& ViewLoc,
	const AActor* PlayerPawn,
	const AGrappleAnchorBase* Anchor) const
{
	if (!World || !Anchor)
	{
		return false;
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(GrappleAnchorLOS), false);
	if (PlayerPawn)
	{
		Params.AddIgnoredActor(PlayerPawn);
	}
	Params.AddIgnoredActor(Anchor);

	FHitResult Hit;
	const FVector TargetLoc = Anchor->GetAttachWorldLocation();
	const bool bHit = World->LineTraceSingleByChannel(Hit, ViewLoc, TargetLoc, ECC_Visibility, Params);
	if (!bHit)
	{
		return true;
	}

	AActor* HitActor = Hit.GetActor();
	if (!HitActor || HitActor == Anchor || HitActor->IsA<APawn>())
	{
		return true;
	}

	return false;
}

void UGrappleAnchorSubsystem::PerformCandidateScan(UWorld* World)
{
	RegisteredAnchors.RemoveAll([](const TWeakObjectPtr<AGrappleAnchorBase>& Ptr)
	{
		return !Ptr.IsValid();
	});

	VisibleCandidates.Reset();

	APlayerController* PC = World->GetFirstPlayerController();
	APawn* PlayerPawn = PC ? PC->GetPawn() : nullptr;
	if (!PC || !PlayerPawn)
	{
		LockedAnchor.Reset();
		return;
	}

	FVector ViewLoc;
	FRotator ViewRot;
	PC->GetPlayerViewPoint(ViewLoc, ViewRot);
	const FVector ViewForward = ViewRot.Vector().GetSafeNormal();

	AGrappleAnchorBase* PreviousLocked = LockedAnchor.Get();
	AGrappleAnchorBase* GrapplingNow = ActiveGrapplingAnchor.Get();
	AGrappleAnchorBase* BestLocked = nullptr;
	float BestScore = TNumericLimits<float>::Max();

	for (const TWeakObjectPtr<AGrappleAnchorBase>& AnchorPtr : RegisteredAnchors)
	{
		AGrappleAnchorBase* Anchor = AnchorPtr.Get();
		if (!Anchor)
		{
			continue;
		}

		if (Anchor == GrapplingNow)
		{
			FGrappleAnchorCandidate Cand;
			Cand.Anchor = Anchor;
			Cand.LockState = EGrappleAnchorLockState::Grappling;
			Cand.DistanceCm = FVector::Distance(ViewLoc, Anchor->GetAttachWorldLocation());
			Cand.AngleDeg = 0.0f;
			VisibleCandidates.Add(Cand);
			Anchor->SetBeaconLockState(EGrappleAnchorLockState::Grappling);
			continue;
		}

		if (!Anchor->bAnchorEnabled)
		{
			Anchor->SetBeaconLockState(EGrappleAnchorLockState::Idle);
			continue;
		}

		const FVector ToAnchor = Anchor->GetAttachWorldLocation() - ViewLoc;
		const float Dist = ToAnchor.Size();
		if (Dist < KINDA_SMALL_NUMBER || Dist > PeripheralMaxRangeCm)
		{
			Anchor->SetBeaconLockState(EGrappleAnchorLockState::Idle);
			continue;
		}

		const FVector Dir = ToAnchor / Dist;
		const float CosAngle = FMath::Clamp(FVector::DotProduct(ViewForward, Dir), -1.0f, 1.0f);
		const float AngleDeg = FMath::RadiansToDegrees(FMath::Acos(CosAngle));
		if (AngleDeg > PeripheralConeHalfAngleDeg)
		{
			Anchor->SetBeaconLockState(EGrappleAnchorLockState::Idle);
			continue;
		}

		const float MinRange = (Anchor->CustomMinRangeCm > 0.0f) ? Anchor->CustomMinRangeCm : DefaultMinRangeCm;
		const float MaxRange = (Anchor->CustomMaxRangeCm > 0.0f) ? Anchor->CustomMaxRangeCm : DefaultMaxRangeCm;
		const float EffectiveLockCone = LockConeHalfAngleDeg + ((Anchor == PreviousLocked) ? StickyConeBonusDeg : 0.0f);

		const bool bCanConsiderLock =
			Anchor->IsAnchorAvailable() &&
			Dist >= MinRange &&
			Dist <= MaxRange &&
			AngleDeg <= EffectiveLockCone;

		bool bLockedCandidate = false;
		if (bCanConsiderLock && HasLineOfSightToAnchor(World, ViewLoc, PlayerPawn, Anchor))
		{
			bLockedCandidate = true;
			const float Score = AngleDeg * 2.6f + (Dist / FMath::Max(1.0f, MaxRange)) * 8.0f;
			if (Score < BestScore)
			{
				BestScore = Score;
				BestLocked = Anchor;
			}
		}

		FGrappleAnchorCandidate Cand;
		Cand.Anchor = Anchor;
		Cand.LockState = EGrappleAnchorLockState::Peripheral;
		Cand.DistanceCm = Dist;
		Cand.AngleDeg = AngleDeg;
		VisibleCandidates.Add(Cand);

		if (!bLockedCandidate)
		{
			Anchor->SetBeaconLockState(EGrappleAnchorLockState::Peripheral);
		}
	}

	LockedAnchor = BestLocked;

	// 更新所有候选的最终锁定态
	for (FGrappleAnchorCandidate& Cand : VisibleCandidates)
	{
		AGrappleAnchorBase* Anchor = Cand.Anchor.Get();
		if (!Anchor || Anchor == GrapplingNow)
		{
			continue;
		}

		if (Anchor == BestLocked)
		{
			Cand.LockState = EGrappleAnchorLockState::Locked;
			Anchor->SetBeaconLockState(EGrappleAnchorLockState::Locked);
		}
		else
		{
			Cand.LockState = EGrappleAnchorLockState::Peripheral;
			Anchor->SetBeaconLockState(EGrappleAnchorLockState::Peripheral);
		}
	}

	// 新锁定上升沿触发清脆锁点音效与动画时间戳
	const double Now = World->GetTimeSeconds();
	if (BestLocked && BestLocked != PreviousLocked && !GrapplingNow)
	{
		LastLockAcquireTime = Now;
		if (Now - LastLockSoundTime >= static_cast<double>(LockAudioDebounceSec))
		{
			LastLockSoundTime = Now;
			if (UGASAudioSubsystem* AudioSub = World->GetSubsystem<UGASAudioSubsystem>())
			{
				AudioSub->PlayGameplaySFX(EGASFeedbackEvent::GrappleLock, ViewLoc, PlayerPawn);
			}
		}
	}

	// 排序：Grappling > Locked > Peripheral（角度越小越靠前）
	VisibleCandidates.Sort([](const FGrappleAnchorCandidate& A, const FGrappleAnchorCandidate& B)
	{
		const auto Rank = [](EGrappleAnchorLockState S) -> int32
		{
			switch (S)
			{
			case EGrappleAnchorLockState::Grappling:  return 0;
			case EGrappleAnchorLockState::Locked:     return 1;
			case EGrappleAnchorLockState::Peripheral: return 2;
			default:                                  return 3;
			}
		};
		const int32 RankA = Rank(A.LockState);
		const int32 RankB = Rank(B.LockState);
		if (RankA != RankB)
		{
			return RankA < RankB;
		}
		return A.AngleDeg < B.AngleDeg;
	});

	if (MaxVisibleCandidates > 0 && VisibleCandidates.Num() > MaxVisibleCandidates)
	{
		VisibleCandidates.SetNum(MaxVisibleCandidates);
	}
}
