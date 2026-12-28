// Copyright Epic Games, Inc. All Rights Reserved.

#include "DroneFlightComponent.h"

#include "AIController.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "CollisionQueryParams.h"
#include "DoomBaseCharacter.h"
#include "EnemyCombatDirector.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GASAudioSubsystem.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameplayTagContainer.h"
#include "Kismet/GameplayStatics.h"

namespace DroneAudioConstants
{
	const FName HoverLoopKey(TEXT("DroneHover"));
}

namespace DroneContextConstants
{
	static const FVector* GetDirections14()
	{
		static const FVector Dirs[14] = {
			FVector( 1.0f,  0.0f,  0.0f),
			FVector(-1.0f,  0.0f,  0.0f),
			FVector( 0.0f,  1.0f,  0.0f),
			FVector( 0.0f, -1.0f,  0.0f),
			FVector( 0.0f,  0.0f,  1.0f),
			FVector( 0.0f,  0.0f, -1.0f),
			FVector( 1.0f,  1.0f,  1.0f).GetSafeNormal(),
			FVector( 1.0f,  1.0f, -1.0f).GetSafeNormal(),
			FVector( 1.0f, -1.0f,  1.0f).GetSafeNormal(),
			FVector( 1.0f, -1.0f, -1.0f).GetSafeNormal(),
			FVector(-1.0f,  1.0f,  1.0f).GetSafeNormal(),
			FVector(-1.0f,  1.0f, -1.0f).GetSafeNormal(),
			FVector(-1.0f, -1.0f,  1.0f).GetSafeNormal(),
			FVector(-1.0f, -1.0f, -1.0f).GetSafeNormal()
		};
		return Dirs;
	}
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
			CMC->BrakingDecelerationFlying = 1100.0f;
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

	HoverPhaseTime = FMath::FRandRange(0.0f, 2.0f * PI);
	OrbitAngleRad = FMath::FRandRange(0.0f, 2.0f * PI);
	NextJukeCountdown = FMath::FRandRange(FMath::Min(JukeIntervalMin, JukeIntervalMax) * 0.5f, FMath::Max(JukeIntervalMin, JukeIntervalMax));
	SlotRepickCountdown = FMath::FRandRange(1.2f, OverheadSlotRepickIntervalSec);
	PrevAudioYawDeg = Owner ? Owner->GetActorRotation().Yaw : 0.0f;
	PrevAudioVelocity = FVector::ZeroVector;
	CachedContextSteerDir = Owner ? Owner->GetActorForwardVector() : FVector::ForwardVector;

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
			AudioSub->PlayGameplaySFX(EGASFeedbackEvent::DroneStart, Owner->GetActorLocation(), Owner, 1.0f, FMath::FRandRange(0.95f, 1.06f));
			AudioSub->StartManagedLoop(Owner, EGASFeedbackEvent::DroneHoverLoop, DroneAudioConstants::HoverLoopKey, false, EPhysicalSurface::SurfaceType_Default, 0.20f, 1.05f);
		}
	}
}

void UDroneFlightComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (AActor* Owner = GetOwner())
	{
		if (UWorld* World = GetWorld())
		{
			if (UEnemyCombatDirector* Director = World->GetSubsystem<UEnemyCombatDirector>())
			{
				Director->ReleaseDroneOverheadSlot(Owner);
			}
			if (UGASAudioSubsystem* AudioSub = World->GetSubsystem<UGASAudioSubsystem>())
			{
				AudioSub->StopManagedLoop(Owner, DroneAudioConstants::HoverLoopKey, 0.12f);
			}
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

bool UDroneFlightComponent::RequestNewOverheadSlot(AActor* TargetActor)
{
	AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	if (!Owner || !World)
	{
		return false;
	}

	if (!IsValid(TargetActor))
	{
		if (const ACharacter* Char = OwnerCharacter.Get())
		{
			if (const AAIController* AIC = Cast<AAIController>(Char->GetController()))
			{
				TargetActor = AIC->GetFocusActor();
			}
		}
	}
	if (!IsValid(TargetActor))
	{
		return false;
	}

	UEnemyCombatDirector* Director = World->GetSubsystem<UEnemyCombatDirector>();
	if (!Director)
	{
		BeginFallbackOrbit(TargetActor);
		return false;
	}

	FVector SlotPos;
	if (Director->RequestDroneOverheadSlot(
		Owner,
		TargetActor,
		OverheadSlotMinRadius,
		OverheadSlotMaxRadius,
		OverheadSlotMinHeight,
		OverheadSlotMaxHeight,
		SlotPos))
	{
		ChaseOrOrbitTarget = TargetActor;
		SetFlightGoalLocation(SlotPos, ArrivalRadius);
		SlotRepickCountdown = FMath::FRandRange(OverheadSlotRepickIntervalSec * 0.75f, OverheadSlotRepickIntervalSec * 1.25f);
		return true;
	}

	BeginFallbackOrbit(TargetActor);
	return false;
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

void UDroneFlightComponent::TriggerServoPulseSFX(UWorld* World, const FVector& Origin)
{
	if (!bEnableDroneAudio || !World)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	if ((Now - LastServoPulseWorldTime) < static_cast<double>(ServoPulseCooldownSec))
	{
		return;
	}
	if (UGASAudioSubsystem* AudioSub = World->GetSubsystem<UGASAudioSubsystem>())
	{
		LastServoPulseWorldTime = Now;
		AudioSub->PlayGameplaySFX(EGASFeedbackEvent::DroneServoPulse, Origin, GetOwner(), 1.15f, FMath::FRandRange(0.92f, 1.12f));
	}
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
			if (UEnemyCombatDirector* Director = World->GetSubsystem<UEnemyCombatDirector>())
			{
				Director->ReleaseDroneOverheadSlot(Owner);
			}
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
			if (UEnemyCombatDirector* Director = World->GetSubsystem<UEnemyCombatDirector>())
			{
				Director->ReleaseDroneOverheadSlot(Owner);
			}
			return;
		}
		bIsStaggered = StaggerTag.IsValid() && ASC->HasMatchingGameplayTag(StaggerTag);
	}

	ExternalImpulseVelocity = FMath::VInterpTo(ExternalImpulseVelocity, FVector::ZeroVector, DeltaTime, 6.5f);

	const FVector Origin = Owner->GetActorLocation();
	FVector DesiredVelocity = FVector::ZeroVector;
	FVector LookTargetLoc = FVector::ZeroVector;
	bool bHasLookTarget = false;
	AActor* FocusActor = nullptr;

	if (const ACharacter* Char = OwnerCharacter.Get())
	{
		if (const AAIController* AIC = Cast<AAIController>(Char->GetController()))
		{
			FocusActor = AIC->GetFocusActor();
			if (IsValid(FocusActor))
			{
				LookTargetLoc = FocusActor->GetActorLocation();
				bHasLookTarget = true;
			}
		}
	}

	if (!bIsStaggered)
	{
		// 在 Idle 悬停且有目标时自动定期重新申请头顶扇区槽，保持立体压迫机动
		if (CurrentMode == EDroneFlightMode::Idle && IsValid(FocusActor))
		{
			SlotRepickCountdown -= DeltaTime;
			if (SlotRepickCountdown <= 0.0f)
			{
				RequestNewOverheadSlot(FocusActor);
			}
		}

		switch (CurrentMode)
		{
		case EDroneFlightMode::MoveToGoal:
		{
			const FVector Delta = GoalLocation - Origin;
			const float Dist = Delta.Size();
			if (Dist > ActiveAcceptanceRadius)
			{
				const float SpeedScale = FMath::Clamp(Dist / 260.0f, 0.40f, 1.0f);
				DesiredVelocity = (Delta / Dist) * (CruiseSpeed * SpeedScale);
			}
			else
			{
				CurrentMode = EDroneFlightMode::Idle;
				SlotRepickCountdown = FMath::FRandRange(1.4f, OverheadSlotRepickIntervalSec);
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
				DesiredVelocity = (Delta / Dist) * FMath::Min(CruiseSpeed, Dist * 2.4f);
			}
			LookTargetLoc = Target->GetActorLocation();
			bHasLookTarget = true;
			break;
		}
		default:
			break;
		}

		// 半正弦急变向叠加（仅在有目标且未俯冲时触发，主动拉响伺服脉冲）
		if (bEnableHalfSineJuke && bHasLookTarget)
		{
			if (bIsJuking)
			{
				ActiveJukeElapsed += DeltaTime;
				const float Alpha = FMath::Clamp(ActiveJukeElapsed / FMath::Max(0.10f, ActiveJukeDuration), 0.0f, 1.0f);
				const FVector ToTarget2D = (LookTargetLoc - Origin).GetSafeNormal2D();
				if (!ToTarget2D.IsNearlyZero())
				{
					const FVector Right2D(-ToTarget2D.Y, ToTarget2D.X, 0.0f);
					const float SideWave = FMath::Sin(PI * Alpha) * JukePeakLateralSpeed * ActiveJukeSign;
					DesiredVelocity += Right2D * SideWave + FVector(0.0f, 0.0f, SideWave * 0.14f);
				}
				if (Alpha >= 1.0f)
				{
					bIsJuking = false;
					NextJukeCountdown = FMath::FRandRange(FMath::Min(JukeIntervalMin, JukeIntervalMax), FMath::Max(JukeIntervalMin, JukeIntervalMax));
				}
			}
			else
			{
				NextJukeCountdown -= DeltaTime;
				if (NextJukeCountdown <= 0.0f)
				{
					bIsJuking = true;
					ActiveJukeElapsed = 0.0f;
					ActiveJukeDuration = FMath::FRandRange(FMath::Min(JukeDurationMin, JukeDurationMax), FMath::Max(JukeDurationMin, JukeDurationMax));
					ActiveJukeSign = FMath::RandBool() ? 1.0f : -1.0f;
					TriggerServoPulseSFX(World, Origin);
				}
			}
		}

		// 14 向 3D Context Steering 避障 + 友军空中分离排斥
		const float DesiredSpeed = DesiredVelocity.Size();
		if (DesiredSpeed > 15.0f)
		{
			ContextEvalAccumSec += DeltaTime;
			if (ContextEvalAccumSec >= ContextEvalIntervalSec)
			{
				ContextEvalAccumSec = 0.0f;
				CachedContextSteerDir = ComputeContextSteerDirection(World, Origin, DesiredVelocity / DesiredSpeed, CMC->Velocity);
			}
			const float ClampedSpeed = FMath::Min(DesiredSpeed, CruiseSpeed * 1.15f);
			DesiredVelocity = CachedContextSteerDir * ClampedSpeed;
		}

		ApplyAltitudeClamp(World, Origin, DesiredVelocity);
	}

	const FVector TargetVel = (bIsStaggered ? FVector::ZeroVector : DesiredVelocity) + ExternalImpulseVelocity;
	CMC->Velocity = FMath::VInterpTo(CMC->Velocity, TargetVel, DeltaTime, FMath::Max(1.0f, MaxAcceleration / FMath::Max(100.0f, CruiseSpeed)));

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
				const float SpeedAlpha = FMath::Clamp(Speed / FMath::Max(100.0f, CruiseSpeed), 0.0f, 1.0f);
				const float TargetPitch = FMath::Lerp(HoverPitchMin, HoverPitchMax, SpeedAlpha);
				const float TargetVol = FMath::Lerp(HoverVolumeMin, HoverVolumeMax, SpeedAlpha);
				const float TargetLPF = FMath::Lerp(HoverLowPassMinHz, HoverLowPassMaxHz, SpeedAlpha);
				AudioSub->SetManagedLoopPitchAndVolume(Owner, DroneAudioConstants::HoverLoopKey, TargetPitch, TargetVol, 0.08f);
				AudioSub->SetManagedLoopLowPassFilter(Owner, DroneAudioConstants::HoverLoopKey, TargetLPF);

				const double Now = World->GetTimeSeconds();
				const float CurYawDeg = Owner->GetActorRotation().Yaw;
				const float YawRateDeg = FMath::Abs(FMath::FindDeltaAngleDegrees(PrevAudioYawDeg, CurYawDeg)) / 0.10f;
				const float VelDelta = (CMC->Velocity - PrevAudioVelocity).Size();
				PrevAudioYawDeg = CurYawDeg;
				PrevAudioVelocity = CMC->Velocity;

				if (YawRateDeg >= ServoYawRateThresholdDeg || VelDelta >= ServoAccelJerkThreshold)
				{
					TriggerServoPulseSFX(World, Origin);
				}

				if (const APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0))
				{
					const float DistToPlayer = FVector::Dist(Origin, PlayerPawn->GetActorLocation());
					if (Speed >= FlybyMinSpeed
						&& DistToPlayer <= FlybyMaxDistanceCm
						&& (Now - LastFlybyWorldTime) >= static_cast<double>(FlybyCooldownSec))
					{
						LastFlybyWorldTime = Now;
						AudioSub->PlayGameplaySFX(EGASFeedbackEvent::DroneFlyby, Origin, Owner, 1.05f, FMath::FRandRange(0.95f, 1.08f));
					}

					if (bTriggerThreatDuckOnCloseApproach
						&& DistToPlayer <= ThreatDuckApproachDistCm
						&& (Now - LastThreatDuckWorldTime) >= 1.0)
					{
						LastThreatDuckWorldTime = Now;
						AudioSub->TriggerThreatPriorityDuck(0.75f, 0.36f, 0.54f);
					}
				}
			}
		}
	}
}

FVector UDroneFlightComponent::ComputeContextSteerDirection(
	const UWorld* World,
	const FVector& Origin,
	const FVector& DesiredDir,
	const FVector& CurrentVel)
{
	if (!World || DesiredDir.IsNearlyZero())
	{
		return FVector::ForwardVector;
	}

	const FVector* Dirs = DroneContextConstants::GetDirections14();
	float Interest[14];
	float Danger[14];

	const FVector MomentumDir = CurrentVel.GetSafeNormal();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DroneContext14), false, GetOwner());

	for (int32 i = 0; i < 14; ++i)
	{
		Interest[i] = FMath::Max(0.0f, FVector::DotProduct(Dirs[i], DesiredDir));
		if (!MomentumDir.IsNearlyZero())
		{
			Interest[i] += FMath::Max(0.0f, FVector::DotProduct(Dirs[i], MomentumDir)) * 0.22f;
		}
		Danger[i] = 0.0f;
	}

	// 1. 静态几何 14 向危险场采样并向相邻方向扩散
	for (int32 i = 0; i < 14; ++i)
	{
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, Origin, Origin + Dirs[i] * ContextProbeLength, ECC_WorldStatic, Params))
		{
			const float RawDanger = 1.0f - FMath::Clamp(Hit.Distance / ContextProbeLength, 0.0f, 1.0f);
			for (int32 j = 0; j < 14; ++j)
			{
				const float Align = FVector::DotProduct(Dirs[i], Dirs[j]);
				if (Align > 0.55f)
				{
					Danger[j] = FMath::Max(Danger[j], RawDanger * Align);
				}
			}
		}
	}

	// 2. 友军空中无人机排斥力场（防止空中扎堆重叠）
	AActor* SelfOwner = GetOwner();
	if (AllySeparationRadiusCm > 10.0f && AllySeparationWeight > 0.0f)
	{
		for (TActorIterator<ACharacter> It(const_cast<UWorld*>(World)); It; ++It)
		{
			ACharacter* Other = *It;
			if (!Other || Other == SelfOwner || !Other->FindComponentByClass<UDroneFlightComponent>())
			{
				continue;
			}
			const FVector ToOther = Other->GetActorLocation() - Origin;
			const float Dist = ToOther.Size();
			if (Dist > 1.0f && Dist < AllySeparationRadiusCm)
			{
				const FVector DirToOther = ToOther / Dist;
				const float Repel = (1.0f - (Dist / AllySeparationRadiusCm)) * AllySeparationWeight;
				for (int32 i = 0; i < 14; ++i)
				{
					const float Toward = FVector::DotProduct(Dirs[i], DirToOther);
					if (Toward > 0.0f)
					{
						Danger[i] += Toward * Repel;
					}
					else
					{
						Interest[i] += (-Toward) * Repel * 0.45f;
					}
				}
			}
		}
	}

	// 3. 合成最优无障 3D 航向
	FVector Result = FVector::ZeroVector;
	for (int32 i = 0; i < 14; ++i)
	{
		const float Net = FMath::Max(0.0f, Interest[i] - Danger[i] * 1.15f);
		Result += Dirs[i] * Net;
	}

	const FVector SafeResult = Result.GetSafeNormal();
	return SafeResult.IsNearlyZero() ? DesiredDir : SafeResult;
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
