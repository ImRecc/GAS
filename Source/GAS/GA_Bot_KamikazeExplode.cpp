// Copyright Epic Games, Inc. All Rights Reserved.

#include "GA_Bot_KamikazeExplode.h"

#include "AIController.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Camera/CameraShakeBase.h"
#include "Components/CapsuleComponent.h"
#include "Components/MeshComponent.h"
#include "DoomBaseCharacter.h"
#include "CombatEventBusSubsystem.h"
#include "DroneFlightComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FPSAnimFunctionLibrary.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "GASCoreAssetSettings.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "SpiderSwarmMovementComponent.h"
#include "TimerManager.h"

namespace KamikazeInternal
{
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

	const FGameplayTag StaggerTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Staggered"), false);
	if (StaggerTag.IsValid())
	{
		ActivationBlockedTags.AddTag(StaggerTag);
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
	if (!ScaledVisualComp.IsValid())
	{
		TArray<UMeshComponent*> MeshComps;
		Avatar->GetComponents<UMeshComponent>(MeshComps);
		for (UMeshComponent* Mesh : MeshComps)
		{
			if (Mesh && Mesh->IsVisible())
			{
				ScaledVisualComp = Mesh;
				CachedMeshRelScale = Mesh->GetRelativeScale3D();
				break;
			}
		}
	}
}

void UGA_Bot_KamikazeExplode::RestoreWarningVisuals(AActor* Avatar)
{
	if (USceneComponent* Comp = ScaledVisualComp.Get())
	{
		Comp->SetRelativeScale3D(CachedMeshRelScale);
	}
	if (Avatar)
	{
		if (UCombatEventBusSubsystem* EventBus = Avatar->GetWorld() ? Avatar->GetWorld()->GetSubsystem<UCombatEventBusSubsystem>() : nullptr)
		{
			EventBus->BroadcastWarningPulse(Avatar, 0.0f);
		}
	}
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

	if (AActor* Avatar = GetAvatarActorFromActorInfo())
	{
		if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Avatar); DoomChar && DoomChar->bIsDead)
		{
			K2_EndAbility();
			return;
		}
		if (UCombatEventBusSubsystem* EventBus = Avatar->GetWorld() ? Avatar->GetWorld()->GetSubsystem<UCombatEventBusSubsystem>() : nullptr)
		{
			EventBus->BroadcastWarningPulse(Avatar, FlashAlpha);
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

	AActor* Avatar = GetAvatarActorFromActorInfo();
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	if (!Avatar || !World)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Avatar); DoomChar && DoomChar->bIsDead)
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

	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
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
		if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
		{
			EventBus->BroadcastGameplaySFX(EGASFeedbackEvent::DroneDiveLock, Avatar->GetActorLocation(), Avatar, 1.25f, 1.0f);
			EventBus->BroadcastThreatPriorityDuck(DiveClimbDurationSeconds + DiveApexHangSeconds + MaxAttackSeconds, 0.45f, 0.65f);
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
	else
	{
		ActiveSpiderVariant = ESpiderKamikazeVariant::Standard;
		if (const USpiderSwarmMovementComponent* SpiderComp = Avatar->FindComponentByClass<USpiderSwarmMovementComponent>())
		{
			ActiveSpiderVariant = SpiderComp->GetSpiderVariant();
		}
		if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
		{
			const float AlarmPitch = (ActiveSpiderVariant == ESpiderKamikazeVariant::InstantProximity)
				? 1.38f
				: (ActiveSpiderVariant == ESpiderKamikazeVariant::InstantLeap ? 1.22f : FMath::FRandRange(0.96f, 1.06f));
			EventBus->BroadcastGameplaySFX(EGASFeedbackEvent::SpiderLeapAlarm, Avatar->GetActorLocation(), Avatar, 1.15f, AlarmPitch);
		}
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
		float EffectiveWarningSec = WarningSeconds;
		if (ActiveSpiderVariant == ESpiderKamikazeVariant::InstantLeap)
		{
			EffectiveWarningSec = InstantLeapWarningSeconds;
		}
		else if (ActiveSpiderVariant == ESpiderKamikazeVariant::InstantProximity)
		{
			EffectiveWarningSec = InstantProximityWarningSeconds;
		}
		World->GetTimerManager().SetTimer(
			WarningTimerHandle,
			this,
			&UGA_Bot_KamikazeExplode::OnWarningFinished,
			FMath::Max(0.05f, EffectiveWarningSec),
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
	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Avatar); DoomChar && DoomChar->bIsDead)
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
	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Avatar); DoomChar && DoomChar->bIsDead)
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
			ActiveMaxAttackSeconds = FMath::Max(MaxAttackSeconds, (DiveStartDistCm / 1550.0f) + 0.35f);
			DiveBeepAccumSec = 0.0f;
			if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
			{
				EventBus->BroadcastManagedLoop(Avatar, true, EGASFeedbackEvent::DroneDiveRampLoop, KamikazeInternal::DiveRampLoopKey, false, EPhysicalSurface::SurfaceType_Default, 0.03f, 1.0f);
				EventBus->BroadcastManagedLoopModulation(Avatar, KamikazeInternal::DiveRampLoopKey, NAME_None, 0.0f, DiveRampPitchStart, 0.95f, 20000.0f);
			}
		}
		else if (ActiveSpiderVariant == ESpiderKamikazeVariant::InstantProximity)
		{
			if (IsValid(Target) && FVector::Dist(AvatarLoc, TargetLoc) <= InstantProximityDirectDetonateDistCm)
			{
				DetonateAndSelfDestruct();
				return;
			}
			FVector Dir2D(TargetLoc.X - AvatarLoc.X, TargetLoc.Y - AvatarLoc.Y, 0.0f);
			Dir2D = Dir2D.GetSafeNormal2D();
			if (Dir2D.IsNearlyZero())
			{
				Dir2D = Avatar->GetActorForwardVector().GetSafeNormal2D();
			}
			Avatar->SetActorRotation(FRotator(0.0f, Dir2D.Rotation().Yaw, 0.0f));
			Char->LaunchCharacter(Dir2D * (GroundLungeSpeed * 1.15f) + FVector(0.0f, 0.0f, GroundLungeZ * 0.7f), true, true);
			ActiveMaxAttackSeconds = 0.28f;
		}
		else if (bUseBallisticLeap)
		{
			if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
			{
				EventBus->BroadcastGameplaySFX(EGASFeedbackEvent::SpiderJump, AvatarLoc, Avatar, 1.15f, FMath::FRandRange(0.95f, 1.08f));
			}
			const float Dist2D = FVector::Dist2D(AvatarLoc, TargetLoc);
			if (Dist2D >= BallisticPointBlankDistCm)
			{
				const float VariantTimeMult = (ActiveSpiderVariant == ESpiderKamikazeVariant::InstantLeap) ? 0.80f : 1.0f;
				const float T = FMath::Max(ActiveSpiderVariant == ESpiderKamikazeVariant::InstantLeap ? 0.45f : 0.30f, BallisticFlightTimeSeconds * VariantTimeMult);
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
			if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
			{
				EventBus->BroadcastGameplaySFX(EGASFeedbackEvent::SpiderJump, AvatarLoc, Avatar, 1.10f, FMath::FRandRange(0.95f, 1.08f));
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

				// 三段式第 2 段：末端加速攀升音高飙升 + 急促蜂鸣 pulse
				if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
				{
					const float RampPitch = FMath::Lerp(DiveRampPitchStart, DiveRampPitchEnd, Progress);
					const float RampVol = FMath::Lerp(1.0f, 1.45f, Progress);
					EventBus->BroadcastManagedLoopModulation(Avatar, KamikazeInternal::DiveRampLoopKey, NAME_None, 0.0f, RampPitch, RampVol, 20000.0f);

					DiveBeepAccumSec += StepDt;
					const float BeepInterval = FMath::Lerp(DiveBeepIntervalStart, DiveBeepIntervalEnd, Progress);
					if (DiveBeepAccumSec >= BeepInterval)
					{
						DiveBeepAccumSec = 0.0f;
						const float BeepPitch = FMath::Lerp(1.0f, 1.58f, Progress);
						EventBus->BroadcastGameplaySFX(EGASFeedbackEvent::DroneDiveBeep, AvatarLoc, Avatar, 1.15f, BeepPitch);
					}
				}

				// 前向 40cm 球形碰撞预判：忽略友军 Pawn 与弹丸，仅撞墙/世界几何体或敌对 Pawn 引爆
				TArray<FHitResult> Hits;
				FCollisionQueryParams Params(TEXT("KamikazeDiveSweep"), false, Avatar);
				Params.AddIgnoredActor(Avatar);
				static const FGameplayTag PlayerTeamTag = FGameplayTag::RequestGameplayTag(FName("Team.Player"), false);
				for (TActorIterator<APawn> It(World); It; ++It)
				{
					APawn* CandidatePawn = *It;
					if (!CandidatePawn || CandidatePawn == Avatar)
					{
						continue;
					}
					bool bIsPlayerPawn = CandidatePawn->IsPlayerControlled();
					if (!bIsPlayerPawn && PlayerTeamTag.IsValid())
					{
						if (const UAbilitySystemComponent* CandASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(CandidatePawn))
						{
							bIsPlayerPawn = CandASC->HasMatchingGameplayTag(PlayerTeamTag);
						}
					}
					if (!bIsPlayerPawn)
					{
						Params.AddIgnoredActor(CandidatePawn);
					}
				}
				const bool bSwept = World->SweepMultiByChannel(
					Hits,
					AvatarLoc,
					AvatarLoc + CurDir * 40.0f,
					FQuat::Identity,
					ECC_Visibility,
					FCollisionShape::MakeSphere(45.0f),
					Params
				);
				if (bSwept)
				{
					for (const FHitResult& Hit : Hits)
					{
						if (!Hit.bBlockingHit)
						{
							continue;
						}
						AActor* HitActor = Hit.GetActor();
						if (HitActor && HitActor->FindComponentByClass<UProjectileMovementComponent>())
						{
							continue;
						}
						DetonateAndSelfDestruct();
						return;
					}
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
		if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
		{
			EventBus->BroadcastManagedLoop(Avatar, false, EGASFeedbackEvent::None, KamikazeInternal::DiveRampLoopKey, false, EPhysicalSurface::SurfaceType_Default, 0.0f, 1.0f);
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
		if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
		{
			EventBus->BroadcastManagedLoop(Avatar, false, EGASFeedbackEvent::None, KamikazeInternal::DiveRampLoopKey, false, EPhysicalSurface::SurfaceType_Default, 0.0f, 1.0f);
			if (bIs3DDive)
			{
				EventBus->BroadcastGameplaySFX(EGASFeedbackEvent::DroneDeathExplode, Center, Avatar, 1.35f, FMath::FRandRange(0.95f, 1.05f));
			}
		}
		UNiagaraSystem* VFX = ExplosionVFX.Get();
		if (!VFX)
		{
			if (const UGASCoreAssetSettings* CoreAssets = UGASCoreAssetSettings::Get())
			{
				VFX = CoreAssets->DefaultImpactSparksVFX.LoadSynchronous();
			}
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
			if (const UGASCoreAssetSettings* CoreAssets = UGASCoreAssetSettings::Get())
			{
				ShakeClass = CoreAssets->DefaultExplosionCameraShakeClass.LoadSynchronous();
			}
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
		if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
		{
			EventBus->BroadcastManagedLoop(Avatar, false, EGASFeedbackEvent::None, KamikazeInternal::DiveRampLoopKey, false, EPhysicalSurface::SurfaceType_Default, 0.02f, 1.0f);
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
