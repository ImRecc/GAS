// Copyright Epic Games, Inc. All Rights Reserved.

#include "DroneFlightComponent.h"

#include "AIController.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "CollisionQueryParams.h"
#include "DoomBaseCharacter.h"
#include "GASAudioSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameplayTagContainer.h"
#include "Kismet/GameplayStatics.h"

namespace DroneAudioConstants
{
	const FName HoverLoopKey(TEXT("DroneHover"));
}

UDroneFlightComponent::UDroneFlightComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
}

void UDroneFlightComponent::BeginPlay()
{
	Super::BeginPlay();

	AActor* Owner = GetOwner();
	OwnerCharacter = Cast<ACharacter>(Owner);
	if (ACharacter* Char = OwnerCharacter.Get())
	{
		OwnerCMC = Char->GetCharacterMovement();
		if (UCharacterMovementComponent* CMC = OwnerCMC.Get())
		{
			CMC->SetMovementMode(MOVE_Flying);
			CMC->MaxFlySpeed = CruiseSpeed;
			CMC->BrakingDecelerationFlying = 900.0f;
			CMC->bUseControllerDesiredRotation = false;
			CMC->bOrientRotationToMovement = false;
		}
		if (!VisualTiltComp.IsValid())
		{
			SetVisualTiltComponent(Char->GetMesh());
		}
	}

	if (ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Owner))
	{
		DoomChar->bEnableAutoFootsteps = false;
	}

	// 随机相位偏移防止多架无人机同步上下晃动
	HoverPhaseTime = FMath::FRandRange(0.0f, 2.0f * PI);
	OrbitAngleRad = FMath::FRandRange(0.0f, 2.0f * PI);

	if (bAutoLiftOnBeginPlay && Owner)
	{
		GoalLocation = Owner->GetActorLocation() + FVector(0.0f, 0.0f, InitialLiftHeightCm);
		ActiveAcceptanceRadius = 60.0f;
		CurrentMode = EDroneFlightMode::MoveToGoal;
	}

	if (bEnableDroneAudio && Owner)
	{
		if (UGASAudioSubsystem* AudioSub = GetWorld() ? GetWorld()->GetSubsystem<UGASAudioSubsystem>() : nullptr)
		{
			AudioSub->PlayGameplaySFX(EGASFeedbackEvent::DroneStart, Owner->GetActorLocation(), Owner, 0.90f, FMath::FRandRange(0.95f, 1.06f));
			AudioSub->StartManagedLoop(Owner, EGASFeedbackEvent::DroneHoverLoop, DroneAudioConstants::HoverLoopKey, false, EPhysicalSurface::SurfaceType_Default, 0.25f, 1.0f);
		}
	}
}

void UDroneFlightComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (AActor* Owner = GetOwner())
	{
		if (UGASAudioSubsystem* AudioSub = GetWorld() ? GetWorld()->GetSubsystem<UGASAudioSubsystem>() : nullptr)
		{
			AudioSub->StopManagedLoop(Owner, DroneAudioConstants::HoverLoopKey, 0.12f);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void UDroneFlightComponent::SetVisualTiltComponent(USceneComponent* InVisualComp)
{
	VisualTiltComp = InVisualComp;
	if (InVisualComp)
	{
		CachedVisualBaseRelLoc = InVisualComp->GetRelativeLocation();
		CachedVisualBaseRelRot = InVisualComp->GetRelativeRotation();
		bHasCachedVisualBase = true;
	}
	else
	{
		bHasCachedVisualBase = false;
	}
}

void UDroneFlightComponent::SetFlightGoalLocation(FVector WorldLocation, float OptionalAcceptanceRadius)
{
	GoalLocation = WorldLocation;
	ActiveAcceptanceRadius = (OptionalAcceptanceRadius > 0.0f) ? OptionalAcceptanceRadius : ArrivalRadius;
	CurrentMode = EDroneFlightMode::MoveToGoal;
}

void UDroneFlightComponent::SetChaseTarget(AActor* TargetActor, float DesiredStandOffDistance)
{
	ChaseOrOrbitTarget = TargetActor;
	ChaseStandOffDistance = FMath::Max(60.0f, DesiredStandOffDistance);
	CurrentMode = IsValid(TargetActor) ? EDroneFlightMode::ChaseTarget : EDroneFlightMode::Idle;
}

void UDroneFlightComponent::BeginFallbackOrbit(AActor* OrbitCenterActor)
{
	if (IsValid(OrbitCenterActor))
	{
		ChaseOrOrbitTarget = OrbitCenterActor;
	}
	else if (ACharacter* Char = OwnerCharacter.Get())
	{
		if (const AAIController* AIC = Cast<AAIController>(Char->GetController()))
		{
			ChaseOrOrbitTarget = AIC->GetFocusActor();
		}
	}
	CurrentMode = ChaseOrOrbitTarget.IsValid() ? EDroneFlightMode::OrbitTarget : EDroneFlightMode::Idle;
}

void UDroneFlightComponent::StopFlightMovement()
{
	CurrentMode = EDroneFlightMode::Idle;
	if (UCharacterMovementComponent* CMC = OwnerCMC.Get())
	{
		CMC->StopMovementImmediately();
	}
}

void UDroneFlightComponent::AddRecoilKick(FVector WorldImpulseDir, float Strength)
{
	const FVector Dir = WorldImpulseDir.GetSafeNormal();
	if (!Dir.IsNearlyZero())
	{
		ExternalImpulseVelocity += Dir * Strength;
	}
}

void UDroneFlightComponent::AddHitKnockback(FVector WorldImpulseVelocity)
{
	ExternalImpulseVelocity += WorldImpulseVelocity;
	ExternalImpulseVelocity = ExternalImpulseVelocity.GetClampedToMaxSize(1400.0f);
}

void UDroneFlightComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	UCharacterMovementComponent* CMC = OwnerCMC.Get();
	if (!Owner || !World || !CMC)
	{
		return;
	}

	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Owner))
	{
		if (DoomChar->bIsDead)
		{
			return;
		}
	}

	bool bIsStaggered = false;
	if (UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Owner))
	{
		static const FGameplayTag DeadTag = FGameplayTag::RequestGameplayTag(FName("State.Dead"), false);
		static const FGameplayTag StaggerTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Staggered"), false);
		if (DeadTag.IsValid() && ASC->HasMatchingGameplayTag(DeadTag))
		{
			return;
		}
		bIsStaggered = StaggerTag.IsValid() && ASC->HasMatchingGameplayTag(StaggerTag);
	}

	// 外部击退/后坐力脉冲阻尼衰减
	ExternalImpulseVelocity = FMath::VInterpTo(ExternalImpulseVelocity, FVector::ZeroVector, DeltaTime, 6.5f);

	const FVector Origin = Owner->GetActorLocation();
	FVector DesiredVelocity = FVector::ZeroVector;
	FVector LookTargetLoc = FVector::ZeroVector;
	bool bHasLookTarget = false;

	if (const ACharacter* Char = OwnerCharacter.Get())
	{
		if (const AAIController* AIC = Cast<AAIController>(Char->GetController()))
		{
			if (const AActor* Focus = AIC->GetFocusActor())
			{
				LookTargetLoc = Focus->GetActorLocation();
				bHasLookTarget = true;
			}
		}
	}

	if (!bIsStaggered)
	{
		switch (CurrentMode)
		{
		case EDroneFlightMode::MoveToGoal:
		{
			const FVector Delta = GoalLocation - Origin;
			const float Dist = Delta.Size();
			if (Dist > ActiveAcceptanceRadius)
			{
				const float SpeedScale = FMath::Clamp(Dist / 260.0f, 0.35f, 1.0f);
				DesiredVelocity = (Delta / Dist) * (CruiseSpeed * SpeedScale);
			}
			else
			{
				CurrentMode = EDroneFlightMode::Idle;
			}
			break;
		}
		case EDroneFlightMode::ChaseTarget:
		{
			AActor* Target = ChaseOrOrbitTarget.Get();
			if (!IsValid(Target))
			{
				CurrentMode = EDroneFlightMode::Idle;
				break;
			}
			const FVector TargetHoverPos = Target->GetActorLocation() + FVector(0.0f, 0.0f, DesiredHoverHeightAboveFloor * 0.65f);
			const FVector Delta = TargetHoverPos - Origin;
			const float Dist = Delta.Size();
			if (Dist > ChaseStandOffDistance)
			{
				DesiredVelocity = (Delta / Dist) * CruiseSpeed;
			}
			LookTargetLoc = Target->GetActorLocation();
			bHasLookTarget = true;
			break;
		}
		case EDroneFlightMode::OrbitTarget:
		{
			AActor* Target = ChaseOrOrbitTarget.Get();
			if (!IsValid(Target))
			{
				CurrentMode = EDroneFlightMode::Idle;
				break;
			}
			OrbitAngleRad += FMath::DegreesToRadians(FallbackOrbitAngularSpeedDeg) * DeltaTime;
			const FVector OrbitOffset(
				FMath::Cos(OrbitAngleRad) * FallbackOrbitRadius,
				FMath::Sin(OrbitAngleRad) * FallbackOrbitRadius,
				DesiredHoverHeightAboveFloor * 0.85f);
			const FVector OrbitPoint = Target->GetActorLocation() + OrbitOffset;
			const FVector Delta = OrbitPoint - Origin;
			const float Dist = Delta.Size();
			if (Dist > 30.0f)
			{
				DesiredVelocity = (Delta / Dist) * FMath::Min(CruiseSpeed, Dist * 2.2f);
			}
			LookTargetLoc = Target->GetActorLocation();
			bHasLookTarget = true;
			break;
		}
		default:
			break;
		}

		if (!DesiredVelocity.IsNearlyZero(10.0f))
		{
			const FVector Avoid = ComputeAvoidanceVector(World, Origin, DesiredVelocity.GetSafeNormal());
			if (!Avoid.IsNearlyZero())
			{
				DesiredVelocity = (DesiredVelocity.GetSafeNormal() + Avoid * WhiskerAvoidStrength).GetSafeNormal() * CruiseSpeed;
			}
		}

		ApplyAltitudeClamp(World, Origin, DesiredVelocity);
	}

	const FVector TargetVel = (bIsStaggered ? FVector::ZeroVector : DesiredVelocity) + ExternalImpulseVelocity;
	CMC->Velocity = FMath::VInterpTo(CMC->Velocity, TargetVel, DeltaTime, FMath::Max(1.0f, MaxAcceleration / FMath::Max(100.0f, CruiseSpeed)));

	// 平滑水平转向：优先面向 Focus 目标，否则朝速度方向
	FVector FaceDir = bHasLookTarget ? (LookTargetLoc - Origin) : CMC->Velocity;
	FaceDir.Z = 0.0f;
	if (!FaceDir.IsNearlyZero(20.0f))
	{
		const FRotator DesiredRot(0.0f, FaceDir.Rotation().Yaw, 0.0f);
		Owner->SetActorRotation(FMath::RInterpTo(Owner->GetActorRotation(), DesiredRot, DeltaTime, TurnInterpSpeed));
	}

	UpdateVisualBobAndTilt(DeltaTime, CMC->Velocity);

	if (bEnableDroneAudio)
	{
		AudioModulationAccumSec += DeltaTime;
		if (AudioModulationAccumSec >= 0.10f)
		{
			AudioModulationAccumSec = 0.0f;
			if (UGASAudioSubsystem* AudioSub = World->GetSubsystem<UGASAudioSubsystem>())
			{
				const float Speed = CMC->Velocity.Size();
				const float SpeedAlpha = FMath::Clamp(Speed / FMath::Max(100.0f, CruiseSpeed), 0.0f, 1.35f);
				const float TargetPitch = FMath::Lerp(HoverPitchMin, HoverPitchMax, FMath::Clamp(SpeedAlpha, 0.0f, 1.0f));
				const float TargetVol = FMath::Lerp(HoverVolumeMin, HoverVolumeMax, FMath::Clamp(SpeedAlpha, 0.0f, 1.0f));
				AudioSub->SetManagedLoopPitchAndVolume(Owner, DroneAudioConstants::HoverLoopKey, TargetPitch, TargetVol, 0.08f);

				const double Now = World->GetTimeSeconds();
				if (Speed >= FlybyMinSpeed && (Now - LastFlybyWorldTime) >= static_cast<double>(FlybyCooldownSec))
				{
					if (const APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0))
					{
						if (FVector::Dist(Origin, PlayerPawn->GetActorLocation()) <= FlybyMaxDistanceCm)
						{
							LastFlybyWorldTime = Now;
							AudioSub->PlayGameplaySFX(EGASFeedbackEvent::DroneFlyby, Origin, Owner, 0.90f, FMath::FRandRange(0.95f, 1.08f));
						}
					}
				}
			}
		}
	}
}

FVector UDroneFlightComponent::ComputeAvoidanceVector(const UWorld* World, const FVector& Origin, const FVector& DesiredDir) const
{
	if (!World || DesiredDir.IsNearlyZero())
	{
		return FVector::ZeroVector;
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(DroneWhiskers), false, GetOwner());
	const FVector Right = FVector::CrossProduct(FVector::UpVector, DesiredDir).GetSafeNormal();
	const FVector Whiskers[5] = {
		DesiredDir,
		(DesiredDir * 0.82f + Right * 0.57f).GetSafeNormal(),
		(DesiredDir * 0.82f - Right * 0.57f).GetSafeNormal(),
		(DesiredDir * 0.70f + FVector::UpVector * 0.70f).GetSafeNormal(),
		(DesiredDir * 0.70f - FVector::UpVector * 0.70f).GetSafeNormal()
	};

	FVector Push = FVector::ZeroVector;
	for (const FVector& RayDir : Whiskers)
	{
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, Origin, Origin + RayDir * WhiskerLength, ECC_WorldStatic, Params))
		{
			const float Weight = 1.0f - FMath::Clamp(Hit.Distance / WhiskerLength, 0.0f, 1.0f);
			Push += Hit.ImpactNormal * Weight;
		}
	}
	return Push.GetClampedToMaxSize(1.5f);
}

void UDroneFlightComponent::ApplyAltitudeClamp(const UWorld* World, const FVector& Origin, FVector& InOutDesiredVelocity) const
{
	if (!World)
	{
		return;
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(DroneAltitude), false, GetOwner());
	FHitResult FloorHit;
	const float ProbeDist = MaxHoverHeightAboveFloor + 400.0f;
	if (!World->LineTraceSingleByChannel(FloorHit, Origin, Origin - FVector(0.0f, 0.0f, ProbeDist), ECC_WorldStatic, Params))
	{
		return;
	}

	const float Height = FloorHit.Distance;
	if (Height < MinHoverHeightAboveFloor)
	{
		const float Urgency = FMath::Clamp((MinHoverHeightAboveFloor - Height) / 150.0f, 0.2f, 1.0f);
		InOutDesiredVelocity.Z = FMath::Max(InOutDesiredVelocity.Z, CruiseSpeed * 0.75f * Urgency);
	}
	else if (Height > MaxHoverHeightAboveFloor)
	{
		const float Urgency = FMath::Clamp((Height - MaxHoverHeightAboveFloor) / 200.0f, 0.15f, 0.8f);
		InOutDesiredVelocity.Z = FMath::Min(InOutDesiredVelocity.Z, -CruiseSpeed * 0.55f * Urgency);
	}
}

void UDroneFlightComponent::UpdateVisualBobAndTilt(float DeltaTime, const FVector& CurrentVelocity)
{
	USceneComponent* Visual = VisualTiltComp.Get();
	AActor* Owner = GetOwner();
	if (!Visual || !Owner || !bHasCachedVisualBase)
	{
		return;
	}

	HoverPhaseTime += DeltaTime * HoverBobFrequencyHz * 2.0f * PI;
	const float BobZ = FMath::Sin(HoverPhaseTime) * HoverBobAmplitudeCm;
	Visual->SetRelativeLocation(CachedVisualBaseRelLoc + FVector(0.0f, 0.0f, BobZ));

	const FVector LocalVel = Owner->GetActorTransform().InverseTransformVectorNoScale(CurrentVelocity);
	const float SafeSpeed = FMath::Max(100.0f, CruiseSpeed);
	const float TargetPitch = FMath::Clamp(-LocalVel.X / SafeSpeed, -1.0f, 1.0f) * MaxPitchBankDeg;
	const float TargetRoll = FMath::Clamp(LocalVel.Y / SafeSpeed, -1.0f, 1.0f) * MaxRollBankDeg;

	const FRotator TargetRelRot = CachedVisualBaseRelRot + FRotator(TargetPitch, 0.0f, TargetRoll);
	Visual->SetRelativeRotation(FMath::RInterpTo(Visual->GetRelativeRotation(), TargetRelRot, DeltaTime, VisualTiltInterpSpeed));
}
