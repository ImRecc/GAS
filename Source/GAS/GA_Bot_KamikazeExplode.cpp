// Copyright Epic Games, Inc. All Rights Reserved.

#include "GA_Bot_KamikazeExplode.h"

#include "AIController.h"
#include "Camera/CameraShakeBase.h"
#include "Components/CapsuleComponent.h"
#include "Components/MeshComponent.h"
#include "DoomBaseCharacter.h"
#include "CombatJuiceSubsystem.h"
#include "DroneFlightComponent.h"
#include "Engine/World.h"
#include "FPSAnimFunctionLibrary.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GASAudioSubsystem.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "TimerManager.h"

namespace KamikazeInternal
{
	static const FName ParamStrengthSpaced(TEXT("Emissive Strenght"));
	static const FName ParamStrengthCamel(TEXT("EmissiveStrength"));
	static const FName ParamTintSpaced(TEXT("Emissive Tint"));
	static const FName DiveRampLoopKey(TEXT("DroneDiveRamp"));
}

UGA_Bot_KamikazeExplode::UGA_Bot_KamikazeExplode()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;

	FGameplayTagContainer DefaultAssetTags;
	const FGameplayTag KamikazeTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.Kamikaze"), false);
	if (KamikazeTag.IsValid())
	{
		DefaultAssetTags.AddTag(KamikazeTag);
	}
	SetAssetTags(DefaultAssetTags);

	const FGameplayTag AttackingTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Attacking"), false);
	if (AttackingTag.IsValid())
	{
		ActivationOwnedTags.AddTag(AttackingTag);
		ActivationBlockedTags.AddTag(AttackingTag);
	}

	const FGameplayTag DeadTag = FGameplayTag::RequestGameplayTag(FName("State.Dead"), false);
	if (DeadTag.IsValid())
	{
		ActivationBlockedTags.AddTag(DeadTag);
	}
}

AActor* UGA_Bot_KamikazeExplode::ResolveHostileTarget(AActor* Avatar) const
{
	if (!Avatar)
	{
		return nullptr;
	}

	if (const APawn* Pawn = Cast<APawn>(Avatar))
	{
		if (const AAIController* AIC = Cast<AAIController>(Pawn->GetController()))
		{
			AActor* Focus = AIC->GetFocusActor();
			if (IsValid(Focus) && Focus != Avatar)
			{
				return Focus;
			}
		}
	}

	return UFPSAnimFunctionLibrary::CFLF_FindNearestHostileTarget(Avatar, 3500.0f, false);
}

void UGA_Bot_KamikazeExplode::SetupWarningVisuals(AActor* Avatar)
{
	CachedMIDs.Reset();
	ScaledVisualComp.Reset();
	CachedMeshRelScale = FVector::OneVector;
	if (!Avatar)
	{
		return;
	}

	if (const ACharacter* Char = Cast<ACharacter>(Avatar))
	{
		if (USkeletalMeshComponent* SkelMesh = Char->GetMesh(); SkelMesh && SkelMesh->IsVisible())
		{
			ScaledVisualComp = SkelMesh;
			CachedMeshRelScale = SkelMesh->GetRelativeScale3D();
		}
	}

	TArray<UMeshComponent*> MeshComps;
	Avatar->GetComponents<UMeshComponent>(MeshComps);
	for (UMeshComponent* Mesh : MeshComps)
	{
		if (!Mesh || !Mesh->IsVisible())
		{
			continue;
		}
		if (!ScaledVisualComp.IsValid())
		{
			ScaledVisualComp = Mesh;
			CachedMeshRelScale = Mesh->GetRelativeScale3D();
		}

		const int32 NumMats = Mesh->GetNumMaterials();
		for (int32 SlotIdx = 0; SlotIdx < NumMats; ++SlotIdx)
		{
			UMaterialInstanceDynamic* MID = Mesh->CreateDynamicMaterialInstance(SlotIdx);
			if (!MID)
			{
				continue;
			}
			FCachedMIDState State;
			State.MID = MID;
			MID->GetScalarParameterValue(FMaterialParameterInfo(KamikazeInternal::ParamStrengthSpaced), State.OrigStrengthA);
			MID->GetScalarParameterValue(FMaterialParameterInfo(KamikazeInternal::ParamStrengthCamel), State.OrigStrengthB);
			MID->GetVectorParameterValue(FMaterialParameterInfo(KamikazeInternal::ParamTintSpaced), State.OrigTint);
			CachedMIDs.Add(State);
		}
	}
}

void UGA_Bot_KamikazeExplode::RestoreWarningVisuals(AActor* Avatar)
{
	if (USceneComponent* Comp = ScaledVisualComp.Get())
	{
		Comp->SetRelativeScale3D(CachedMeshRelScale);
	}
	for (const FCachedMIDState& State : CachedMIDs)
	{
		if (UMaterialInstanceDynamic* MID = State.MID.Get())
		{
			MID->SetScalarParameterValue(KamikazeInternal::ParamStrengthSpaced, State.OrigStrengthA);
			MID->SetScalarParameterValue(KamikazeInternal::ParamStrengthCamel, State.OrigStrengthB);
			MID->SetVectorParameterValue(KamikazeInternal::ParamTintSpaced, State.OrigTint);
		}
	}
	if (Avatar)
	{
		if (UCombatJuiceSubsystem* JuiceSub = Avatar->GetWorld() ? Avatar->GetWorld()->GetSubsystem<UCombatJuiceSubsystem>() : nullptr)
		{
			JuiceSub->SetWarningPulseCPD(Avatar, 0.0f);
		}
	}
	CachedMIDs.Reset();
	ScaledVisualComp.Reset();
}

void UGA_Bot_KamikazeExplode::TickWarningVisuals()
{
	if (bHasDetonated || !IsActive())
	{
		return;
	}

	WarningElapsedSeconds += 0.03f;
	const float FlashAlpha = 0.5f + 0.5f * FMath::Sin(WarningElapsedSeconds * 28.0f);
	const float EmissiveVal = FMath::Lerp(1.5f, WarningPulseMaxStrength, FlashAlpha);

	if (AActor* Avatar = GetAvatarActorFromActorInfo())
	{
		if (UCombatJuiceSubsystem* JuiceSub = Avatar->GetWorld() ? Avatar->GetWorld()->GetSubsystem<UCombatJuiceSubsystem>() : nullptr)
		{
			JuiceSub->SetWarningPulseCPD(Avatar, FlashAlpha);
		}
	}

	for (const FCachedMIDState& State : CachedMIDs)
	{
		if (UMaterialInstanceDynamic* MID = State.MID.Get())
		{
			MID->SetScalarParameterValue(KamikazeInternal::ParamStrengthSpaced, EmissiveVal);
			MID->SetScalarParameterValue(KamikazeInternal::ParamStrengthCamel, EmissiveVal);
			MID->SetVectorParameterValue(KamikazeInternal::ParamTintSpaced, WarningPulseColor);
		}
	}

	if (USceneComponent* Comp = ScaledVisualComp.Get())
	{
		const float ScaleWave = 1.0f + 0.08f * FMath::Sin(WarningElapsedSeconds * 34.0f);
		Comp->SetRelativeScale3D(CachedMeshRelScale * ScaleWave);
	}
}

void UGA_Bot_KamikazeExplode::ActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	bHasDetonated = false;
	bFinalDetonationExecuted = false;
	WarningElapsedSeconds = 0.0f;
	ClimbElapsedSeconds = 0.0f;
	AttackElapsedSeconds = 0.0f;
	DiveBeepAccumSec = 0.0f;

	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	AActor* Avatar = GetAvatarActorFromActorInfo();
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	if (!Avatar || !World)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	AActor* Target = ResolveHostileTarget(Avatar);
	if (!Target)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	LockedTarget = Target;

	const FVector Delta2D(
		Target->GetActorLocation().X - Avatar->GetActorLocation().X,
		Target->GetActorLocation().Y - Avatar->GetActorLocation().Y,
		0.0f);
	if (!Delta2D.IsNearlyZero(1.0f))
	{
		Avatar->SetActorRotation(FRotator(0.0f, Delta2D.Rotation().Yaw, 0.0f));
	}

	if (bIs3DDive)
	{
		if (UDroneFlightComponent* FlightComp = Avatar->FindComponentByClass<UDroneFlightComponent>())
		{
			FlightComp->SetExternalFlightOverride(true, FMath::Max(DiveEndSpeed, DiveClimbSpeed) + 250.0f);
			FlightComp->SetHoverAudioSuppressedForDive(true, false);
		}
		if (UGASAudioSubsystem* AudioSub = World->GetSubsystem<UGASAudioSubsystem>())
		{
			AudioSub->PlayGameplaySFX(EGASFeedbackEvent::DroneDiveLock, Avatar->GetActorLocation(), Avatar, 1.25f, 1.0f);
			AudioSub->TriggerThreatPriorityDuck(DiveClimbDurationSeconds + DiveApexHangSeconds + MaxAttackSeconds, 0.45f, 0.65f);
		}

		// 审计修正 #3：以玩家为基准反推 50°–65° 伏击制高点（无论 6m 还是 14m 触发，均落在玩家抬头可控扇区）
		const FVector AvatarLoc = Avatar->GetActorLocation();
		const FVector TargetChest = Target->GetActorLocation() + FVector(0.0f, 0.0f, 45.0f);
		const float Dist2D = FVector::Dist2D(AvatarLoc, TargetChest);
		FVector ToTarget2D = (TargetChest - AvatarLoc).GetSafeNormal2D();
		if (ToTarget2D.IsNearlyZero())
		{
			ToTarget2D = Avatar->GetActorForwardVector().GetSafeNormal2D();
		}

		const float MinDeg = FMath::Clamp(FMath::Min(DiveApexElevationMinDeg, DiveApexElevationMaxDeg), 20.0f, 75.0f);
		const float MaxDeg = FMath::Clamp(FMath::Max(DiveApexElevationMinDeg, DiveApexElevationMaxDeg), 20.0f, 75.0f);
		const float ElevDeg = FMath::FRandRange(MinDeg, MaxDeg);
		const float MinApexR = FMath::Min(DiveApexMinRadiusCm, DiveApexMaxRadiusCm);
		const float MaxApexR = FMath::Max(DiveApexMinRadiusCm, DiveApexMaxRadiusCm);
		const float MinApexH = FMath::Min(DiveMinApexHeightOffsetCm, DiveMaxApexHeightOffsetCm);
		const float MaxApexH = FMath::Max(DiveMinApexHeightOffsetCm, DiveMaxApexHeightOffsetCm);
		const float ApexRadius = FMath::Clamp(Dist2D * DiveApexDistanceRatio, MinApexR, MaxApexR);
		const float DeltaZ = FMath::Clamp(ApexRadius * FMath::Tan(FMath::DegreesToRadians(ElevDeg)), MinApexH, MaxApexH);

		DiveApexLocation = TargetChest - ToTarget2D * ApexRadius + FVector(0.0f, 0.0f, DeltaZ);

		FCollisionQueryParams Params(SCENE_QUERY_STAT(KamikazeApexTrace), false, Avatar);
		Params.AddIgnoredActor(Target);
		FHitResult WallHit;
		if (World->LineTraceSingleByChannel(WallHit, AvatarLoc, DiveApexLocation, ECC_WorldStatic, Params))
		{
			DiveApexLocation = WallHit.ImpactPoint + WallHit.ImpactNormal * 95.0f;
		}
		FHitResult CeilHit;
		if (World->LineTraceSingleByChannel(CeilHit, DiveApexLocation, DiveApexLocation + FVector(0.0f, 0.0f, DiveApexCeilingClearanceCm), ECC_WorldStatic, Params))
		{
			DiveApexLocation.Z = FMath::Min(DiveApexLocation.Z, CeilHit.ImpactPoint.Z - DiveApexCeilingClearanceCm);
		}
		FHitResult LosApexHit;
		if (World->LineTraceSingleByChannel(LosApexHit, TargetChest, DiveApexLocation, ECC_WorldStatic, Params))
		{
			DiveApexLocation = LosApexHit.ImpactPoint + LosApexHit.ImpactNormal * 80.0f;
		}
	}
	else if (UGASAudioSubsystem* AudioSub = World->GetSubsystem<UGASAudioSubsystem>())
	{
		AudioSub->PlayGameplaySFX(EGASFeedbackEvent::SpiderLeapAlarm, Avatar->GetActorLocation(), Avatar, 1.15f, FMath::FRandRange(0.96f, 1.06f));
	}

	SetupWarningVisuals(Avatar);

	World->GetTimerManager().SetTimer(
		WarningVisualTimerHandle,
		this,
		&UGA_Bot_KamikazeExplode::TickWarningVisuals,
		0.03f,
		true
	);

	if (bIs3DDive)
	{
		World->GetTimerManager().SetTimer(
			ClimbTimerHandle,
			this,
			&UGA_Bot_KamikazeExplode::TickClimbToApex,
			0.03f,
			true
		);
	}
	else
	{
		World->GetTimerManager().SetTimer(
			WarningTimerHandle,
			this,
			&UGA_Bot_KamikazeExplode::OnWarningFinished,
			FMath::Max(0.05f, WarningSeconds),
			false
		);
	}
}

void UGA_Bot_KamikazeExplode::TickClimbToApex()
{
	if (!IsActive() || bHasDetonated)
	{
		return;
	}

	AActor* Avatar = GetAvatarActorFromActorInfo();
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	if (!Avatar || !World)
	{
		K2_EndAbility();
		return;
	}

	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Avatar); DoomChar && DoomChar->bIsDead)
	{
		K2_EndAbility();
		return;
	}

	constexpr float StepDt = 0.03f;
	ClimbElapsedSeconds += StepDt;

	const FVector AvatarLoc = Avatar->GetActorLocation();
	const FVector Delta = DiveApexLocation - AvatarLoc;
	const float Dist = Delta.Size();

	if (ACharacter* Char = Cast<ACharacter>(Avatar))
	{
		if (UCharacterMovementComponent* MoveComp = Char->GetCharacterMovement())
		{
			MoveComp->SetMovementMode(MOVE_Flying);
			const float RemainingTime = FMath::Max(0.08f, DiveClimbDurationSeconds - ClimbElapsedSeconds);
			const float MinClimbSpd = FMath::Min(900.0f, DiveClimbSpeed);
			const float DesiredSpd = FMath::Clamp(Dist / RemainingTime, MinClimbSpd, DiveClimbSpeed);
			const FVector DesiredVel = (Dist > 10.0f) ? ((Delta / Dist) * DesiredSpd) : FVector::ZeroVector;
			MoveComp->Velocity = FMath::VInterpTo(MoveComp->Velocity, DesiredVel, StepDt, DiveClimbAccelInterpSpeed);
		}
	}

	if (AActor* Target = LockedTarget.Get(); IsValid(Target))
	{
		const FVector Face2D = (Target->GetActorLocation() - AvatarLoc).GetSafeNormal2D();
		if (!Face2D.IsNearlyZero())
		{
			Avatar->SetActorRotation(FRotator(0.0f, Face2D.Rotation().Yaw, 0.0f));
		}
	}

	if (Dist <= DiveClimbArrivalRadiusCm || ClimbElapsedSeconds >= FMath::Max(0.15f, DiveClimbDurationSeconds))
	{
		World->GetTimerManager().ClearTimer(ClimbTimerHandle);
		EnterApexHang();
	}
}

void UGA_Bot_KamikazeExplode::EnterApexHang()
{
	if (!IsActive() || bHasDetonated)
	{
		return;
	}
	AActor* Avatar = GetAvatarActorFromActorInfo();
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	if (!Avatar || !World)
	{
		K2_EndAbility();
		return;
	}

	if (ACharacter* Char = Cast<ACharacter>(Avatar))
	{
		if (UCharacterMovementComponent* MoveComp = Char->GetCharacterMovement())
		{
			MoveComp->Velocity *= 0.15f;
		}
	}

	if (DiveApexHangSeconds <= 0.01f)
	{
		OnWarningFinished();
		return;
	}

	World->GetTimerManager().SetTimer(
		ApexHangTimerHandle,
		this,
		&UGA_Bot_KamikazeExplode::OnWarningFinished,
		DiveApexHangSeconds,
		false
	);
}

void UGA_Bot_KamikazeExplode::OnWarningFinished()
{
	if (!IsActive() || bHasDetonated)
	{
		return;
	}

	AActor* Avatar = GetAvatarActorFromActorInfo();
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	if (!Avatar || !World)
	{
		K2_EndAbility();
		return;
	}

	AActor* Target = LockedTarget.Get();
	if (!IsValid(Target))
	{
		Target = ResolveHostileTarget(Avatar);
		LockedTarget = Target;
	}

	ActiveMaxAttackSeconds = FMath::Max(0.1f, MaxAttackSeconds);

	if (ACharacter* Char = Cast<ACharacter>(Avatar))
	{
		const FVector AvatarLoc = Avatar->GetActorLocation();
		const FVector TargetLoc = IsValid(Target)
			? (Target->GetActorLocation() + FVector(0.0f, 0.0f, 45.0f))
			: (AvatarLoc + Avatar->GetActorForwardVector() * 400.0f);

		if (bIs3DDive)
		{
			FVector Dir3D = (TargetLoc - AvatarLoc).GetSafeNormal();
			if (Dir3D.IsNearlyZero())
			{
				Dir3D = Avatar->GetActorForwardVector().GetSafeNormal();
			}
			if (UCharacterMovementComponent* MoveComp = Char->GetCharacterMovement())
			{
				MoveComp->SetMovementMode(MOVE_Flying);
				MoveComp->MaxFlySpeed = FMath::Max(DiveEndSpeed, DiveClimbSpeed) + 250.0f;
				MoveComp->BrakingDecelerationFlying = 0.0f;
				MoveComp->Velocity = Dir3D * DiveStartSpeed;
			}
			Avatar->SetActorRotation(FRotator(0.0f, Dir3D.Rotation().Yaw, 0.0f));
			DiveStartDistCm = FMath::Max(250.0f, FVector::Dist(AvatarLoc, TargetLoc));
			DiveBeepAccumSec = 0.0f;
			if (UGASAudioSubsystem* AudioSub = World->GetSubsystem<UGASAudioSubsystem>())
			{
				AudioSub->StartManagedLoop(Avatar, EGASFeedbackEvent::DroneDiveRampLoop, KamikazeInternal::DiveRampLoopKey, false, EPhysicalSurface::SurfaceType_Default, 0.03f, 1.15f);
				AudioSub->SetManagedLoopPitchAndVolume(Avatar, KamikazeInternal::DiveRampLoopKey, DiveRampPitchStart, 1.0f, 0.02f);
				AudioSub->SetManagedLoopLowPassFilter(Avatar, KamikazeInternal::DiveRampLoopKey, 20000.0f);
			}
		}
		else if (bUseBallisticLeap)
		{
			if (UGASAudioSubsystem* AudioSub = World->GetSubsystem<UGASAudioSubsystem>())
			{
				AudioSub->PlayGameplaySFX(EGASFeedbackEvent::SpiderJump, AvatarLoc, Avatar, 1.15f, FMath::FRandRange(0.95f, 1.08f));
			}
			const float Dist2D = FVector::Dist2D(AvatarLoc, TargetLoc);
			if (Dist2D >= BallisticPointBlankDistCm)
			{
				const float T = FMath::Max(0.30f, BallisticFlightTimeSeconds);
				float GravityMag = 980.0f;
				if (const UCharacterMovementComponent* CMC = Char->GetCharacterMovement())
				{
					GravityMag = FMath::Max(200.0f, -CMC->GetGravityZ());
				}

				FVector LeadOffset = FVector::ZeroVector;
				if (IsValid(Target))
				{
					const FVector TVel = Target->GetVelocity();
					LeadOffset = FVector(TVel.X, TVel.Y, 0.0f) * (T * FMath::Clamp(BallisticLeadFactor, 0.0f, 1.0f));
					LeadOffset = LeadOffset.GetClampedToMaxSize(180.0f);
				}

				const FVector Dest = TargetLoc + LeadOffset;
				const FVector DeltaXY(Dest.X - AvatarLoc.X, Dest.Y - AvatarLoc.Y, 0.0f);
				const FVector VelXY = (DeltaXY / T).GetClampedToMaxSize(BallisticMaxHorizSpeed);
				const float Vz = FMath::Clamp(((Dest.Z - AvatarLoc.Z) + 0.5f * GravityMag * T * T) / T, 260.0f, 920.0f);
				const FVector LaunchVel(VelXY.X, VelXY.Y, Vz);

				if (!DeltaXY.IsNearlyZero(1.0f))
				{
					Avatar->SetActorRotation(FRotator(0.0f, DeltaXY.Rotation().Yaw, 0.0f));
				}

				if (ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Char))
				{
					DoomChar->ExecuteBallisticArcLaunch(LaunchVel, T);
				}
				else
				{
					Char->LaunchCharacter(LaunchVel, true, true);
				}
				ActiveMaxAttackSeconds = T + 0.25f;
			}
			else
			{
				FVector Dir2D(TargetLoc.X - AvatarLoc.X, TargetLoc.Y - AvatarLoc.Y, 0.0f);
				Dir2D = Dir2D.GetSafeNormal2D();
				if (Dir2D.IsNearlyZero())
				{
					Dir2D = Avatar->GetActorForwardVector().GetSafeNormal2D();
				}
				Avatar->SetActorRotation(FRotator(0.0f, Dir2D.Rotation().Yaw, 0.0f));
				Char->LaunchCharacter(Dir2D * GroundLungeSpeed + FVector(0.0f, 0.0f, GroundLungeZ), true, true);
				ActiveMaxAttackSeconds = 0.45f;
			}
		}
		else
		{
			if (UGASAudioSubsystem* AudioSub = World->GetSubsystem<UGASAudioSubsystem>())
			{
				AudioSub->PlayGameplaySFX(EGASFeedbackEvent::SpiderJump, AvatarLoc, Avatar, 1.10f, FMath::FRandRange(0.95f, 1.08f));
			}
			FVector Dir2D(TargetLoc.X - AvatarLoc.X, TargetLoc.Y - AvatarLoc.Y, 0.0f);
			Dir2D = Dir2D.GetSafeNormal2D();
			if (Dir2D.IsNearlyZero())
			{
				Dir2D = Avatar->GetActorForwardVector().GetSafeNormal2D();
			}
			Avatar->SetActorRotation(FRotator(0.0f, Dir2D.Rotation().Yaw, 0.0f));
			const FVector LaunchVel = Dir2D * GroundLungeSpeed + FVector(0.0f, 0.0f, GroundLungeZ);
			Char->LaunchCharacter(LaunchVel, true, true);
		}
	}

	AttackElapsedSeconds = 0.0f;
	World->GetTimerManager().SetTimer(
		AttackTickTimerHandle,
		this,
		&UGA_Bot_KamikazeExplode::TickDiveAndProximity,
		0.03f,
		true
	);
}

void UGA_Bot_KamikazeExplode::TickDiveAndProximity()
{
	if (!IsActive() || bHasDetonated)
	{
		return;
	}

	AActor* Avatar = GetAvatarActorFromActorInfo();
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	if (!Avatar || !World)
	{
		K2_EndAbility();
		return;
	}

	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Avatar))
	{
		if (DoomChar->bIsDead)
		{
			K2_EndAbility();
			return;
		}
	}

	constexpr float StepDt = 0.03f;
	AttackElapsedSeconds += StepDt;

	const FVector AvatarLoc = Avatar->GetActorLocation();
	AActor* Target = LockedTarget.Get();

	if (bIs3DDive)
	{
		if (ACharacter* Char = Cast<ACharacter>(Avatar))
		{
			if (UCharacterMovementComponent* MoveComp = Char->GetCharacterMovement())
			{
				FVector CurDir = MoveComp->Velocity.GetSafeNormal();
				if (CurDir.IsNearlyZero())
				{
					CurDir = Avatar->GetActorForwardVector().GetSafeNormal();
				}

				if (IsValid(Target))
				{
					const FVector TargetChest = Target->GetActorLocation() + FVector(0.0f, 0.0f, 45.0f);
					const FVector DesiredDir = (TargetChest - AvatarLoc).GetSafeNormal();
					if (!DesiredDir.IsNearlyZero())
					{
						const float MaxRad = FMath::DegreesToRadians(DiveTurnRateDeg * StepDt);
						CurDir = FMath::VInterpNormalRotationTo(CurDir, DesiredDir, StepDt, DiveTurnRateDeg);
						(void)MaxRad;
					}
				}

				const float CurDist = IsValid(Target) ? FVector::Dist(AvatarLoc, Target->GetActorLocation() + FVector(0.0f, 0.0f, 45.0f)) : DiveStartDistCm;
				const float TimeAlpha = AttackElapsedSeconds / FMath::Max(0.2f, ActiveMaxAttackSeconds);
				const float DistAlpha = 1.0f - FMath::Clamp(CurDist / FMath::Max(200.0f, DiveStartDistCm), 0.0f, 1.0f);
				const float Progress = FMath::Clamp(FMath::Max(TimeAlpha, DistAlpha), 0.0f, 1.0f);
				const float CurDiveSpeed = FMath::Lerp(DiveStartSpeed, DiveEndSpeed, FMath::Pow(Progress, FMath::Max(0.5f, DiveAccelExponent)));

				MoveComp->MaxFlySpeed = FMath::Max(MoveComp->MaxFlySpeed, CurDiveSpeed + 200.0f);
				MoveComp->Velocity = CurDir * CurDiveSpeed;
				Avatar->SetActorRotation(FRotator(0.0f, CurDir.Rotation().Yaw, 0.0f));

				// 三段式第 2 段：末端加速攀升音高飙升 (1.0->2.05) + 急促蜂鸣 pulse
				if (UGASAudioSubsystem* AudioSub = World->GetSubsystem<UGASAudioSubsystem>())
				{
					const float RampPitch = FMath::Lerp(DiveRampPitchStart, DiveRampPitchEnd, Progress);
					const float RampVol = FMath::Lerp(1.0f, 1.45f, Progress);
					AudioSub->SetManagedLoopPitchAndVolume(Avatar, KamikazeInternal::DiveRampLoopKey, RampPitch, RampVol, 0.02f);
					AudioSub->SetManagedLoopLowPassFilter(Avatar, KamikazeInternal::DiveRampLoopKey, 20000.0f);

					DiveBeepAccumSec += StepDt;
					const float BeepInterval = FMath::Lerp(DiveBeepIntervalStart, DiveBeepIntervalEnd, Progress);
					if (DiveBeepAccumSec >= BeepInterval)
					{
						DiveBeepAccumSec = 0.0f;
						const float BeepPitch = FMath::Lerp(1.0f, 1.58f, Progress);
						AudioSub->PlayGameplaySFX(EGASFeedbackEvent::DroneDiveBeep, AvatarLoc, Avatar, 1.15f, BeepPitch);
					}
				}

				// 前向 40cm 球形碰撞预判，撞墙或撞玩家立刻引爆
				FHitResult Hit;
				FCollisionQueryParams Params(TEXT("KamikazeDiveSweep"), false, Avatar);
				Params.AddIgnoredActor(Avatar);
				const bool bBlocked = World->SweepSingleByChannel(
					Hit,
					AvatarLoc,
					AvatarLoc + CurDir * 40.0f,
					FQuat::Identity,
					ECC_Visibility,
					FCollisionShape::MakeSphere(45.0f),
					Params
				);
				if (bBlocked)
				{
					DetonateAndSelfDestruct();
					return;
				}
			}
		}
	}

	bool bShouldExplode = (AttackElapsedSeconds >= FMath::Max(0.1f, ActiveMaxAttackSeconds));
	if (!bShouldExplode && !bIs3DDive && bUseBallisticLeap && AttackElapsedSeconds >= 0.22f)
	{
		if (const ACharacter* Char = Cast<ACharacter>(Avatar))
		{
			if (const UCharacterMovementComponent* CMC = Char->GetCharacterMovement())
			{
				if (!CMC->IsFalling())
				{
					bShouldExplode = true;
				}
			}
		}
	}
	if (!bShouldExplode && IsValid(Target))
	{
		const float Dist3D = FVector::Dist(AvatarLoc, Target->GetActorLocation() + FVector(0.0f, 0.0f, 35.0f));
		if (Dist3D <= TriggerProximityRadius)
		{
			bShouldExplode = true;
		}
	}

	if (bShouldExplode)
	{
		DetonateAndSelfDestruct();
	}
}

void UGA_Bot_KamikazeExplode::DetonateAndSelfDestruct()
{
	if (bHasDetonated)
	{
		return;
	}
	bHasDetonated = true;

	AActor* Avatar = GetAvatarActorFromActorInfo();
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;

	if (World)
	{
		World->GetTimerManager().ClearTimer(WarningVisualTimerHandle);
		World->GetTimerManager().ClearTimer(WarningTimerHandle);
		World->GetTimerManager().ClearTimer(ClimbTimerHandle);
		World->GetTimerManager().ClearTimer(ApexHangTimerHandle);
		World->GetTimerManager().ClearTimer(AttackTickTimerHandle);
	}

	RestoreWarningVisuals(Avatar);

	// 审计修正 #2：进入 30ms 真空截断瞬间立刻关闭胶囊碰撞，严防挨枪触发 HitReact 吞爆炸/变哑巴怪
	if (bIs3DDive && Avatar && World && PreDetonationCutoutSeconds > 0.005f)
	{
		if (ACharacter* Char = Cast<ACharacter>(Avatar))
		{
			if (UCapsuleComponent* Cap = Char->GetCapsuleComponent())
			{
				Cap->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			}
			if (UCharacterMovementComponent* MoveComp = Char->GetCharacterMovement())
			{
				MoveComp->StopMovementImmediately();
			}
		}
		if (UGASAudioSubsystem* AudioSub = World->GetSubsystem<UGASAudioSubsystem>())
		{
			AudioSub->StopManagedLoop(Avatar, KamikazeInternal::DiveRampLoopKey, 0.0f);
		}
		if (UDroneFlightComponent* FlightComp = Avatar->FindComponentByClass<UDroneFlightComponent>())
		{
			FlightComp->SetHoverAudioSuppressedForDive(true, true);
		}
		World->GetTimerManager().SetTimer(
			DetonationCutoutTimerHandle,
			this,
			&UGA_Bot_KamikazeExplode::ExecuteFinalDetonation,
			PreDetonationCutoutSeconds,
			false
		);
		return;
	}

	ExecuteFinalDetonation();
}

void UGA_Bot_KamikazeExplode::ExecuteFinalDetonation()
{
	if (bFinalDetonationExecuted)
	{
		return;
	}
	bFinalDetonationExecuted = true;

	AActor* Avatar = GetAvatarActorFromActorInfo();
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;

	if (Avatar && World)
	{
		const FVector Center = Avatar->GetActorLocation();
		if (UGASAudioSubsystem* AudioSub = World->GetSubsystem<UGASAudioSubsystem>())
		{
			AudioSub->StopManagedLoop(Avatar, KamikazeInternal::DiveRampLoopKey, 0.0f);
			if (bIs3DDive)
			{
				AudioSub->PlayGameplaySFX(EGASFeedbackEvent::DroneDeathExplode, Center, Avatar, 1.35f, FMath::FRandRange(0.95f, 1.05f));
			}
		}
		UNiagaraSystem* VFX = ExplosionVFX.Get();
		if (!VFX)
		{
			VFX = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/Core/VFX/NS_ImpactSparks_Armor.NS_ImpactSparks_Armor"));
		}
		if (VFX)
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(
				World,
				VFX,
				Center,
				FRotator::ZeroRotator,
				ExplosionVFXScale,
				true,
				true,
				ENCPoolMethod::AutoRelease,
				true
			);
		}

		UFPSAnimFunctionLibrary::CFLF_SpawnImpactFlash(
			Avatar,
			Center,
			FVector::UpVector,
			ImpactFlashColor,
			ImpactFlashIntensity,
			ImpactFlashRadius,
			ImpactFlashLifeTime
		);

		TSubclassOf<UCameraShakeBase> ShakeClass = ExplosionCameraShakeClass;
		if (!ShakeClass)
		{
			ShakeClass = LoadClass<UCameraShakeBase>(nullptr, TEXT("/Game/Core/Feedback/cameraShake/CS_Explosion.CS_Explosion_C"));
		}
		if (ShakeClass)
		{
			UGameplayStatics::PlayWorldCameraShake(
				World,
				ShakeClass,
				Center,
				CameraShakeInnerRadius,
				CameraShakeOuterRadius,
				CameraShakeFalloff,
				false
			);
		}

		// 主动自爆：Instigator 传 Avatar（Team.Enemy），按阵营互斥只伤害玩家，避免自爆虫顺便清光己方怪群
		UFPSAnimFunctionLibrary::CFLF_ExplodeRadialDamage(
			Avatar,
			Avatar,
			Center,
			ExplosionRadius,
			ExplosionDamage,
			0.35f,
			ExplosionImpulse,
			false
		);
	}

	K2_EndAbility();

	// 必须走标准 DoomAttributeSet 致命伤害管线，确保广播 OnCharacterDeath / OnCharacterDied 并释放令牌
	if (Avatar)
	{
		UFPSAnimFunctionLibrary::CFLF_ApplyDamageToTarget(Avatar, 99999.0f, Avatar);
	}
}

void UGA_Bot_KamikazeExplode::EndAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicateEndAbility,
	bool bWasCancelled)
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	if (UWorld* World = Avatar ? Avatar->GetWorld() : nullptr)
	{
		World->GetTimerManager().ClearTimer(WarningVisualTimerHandle);
		World->GetTimerManager().ClearTimer(WarningTimerHandle);
		World->GetTimerManager().ClearTimer(ClimbTimerHandle);
		World->GetTimerManager().ClearTimer(ApexHangTimerHandle);
		World->GetTimerManager().ClearTimer(AttackTickTimerHandle);
		World->GetTimerManager().ClearTimer(DetonationCutoutTimerHandle);
		if (UGASAudioSubsystem* AudioSub = World->GetSubsystem<UGASAudioSubsystem>())
		{
			AudioSub->StopManagedLoop(Avatar, KamikazeInternal::DiveRampLoopKey, 0.02f);
		}
	}

	// 兜底：若在 30ms 截断窗口期被意外 Cancel，未死则补触发爆炸避免永久静音哑巴怪
	if (bHasDetonated && !bFinalDetonationExecuted && Avatar)
	{
		const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Avatar);
		if (!DoomChar || !DoomChar->bIsDead)
		{
			ExecuteFinalDetonation();
		}
	}

	if (!bHasDetonated && bIs3DDive && Avatar)
	{
		if (UDroneFlightComponent* FlightComp = Avatar->FindComponentByClass<UDroneFlightComponent>())
		{
			FlightComp->SetExternalFlightOverride(false);
			FlightComp->SetHoverAudioSuppressedForDive(false, false);
		}
	}

	if (ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Avatar))
	{
		DoomChar->RestoreBallisticMovementParams();
	}

	RestoreWarningVisuals(Avatar);
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
