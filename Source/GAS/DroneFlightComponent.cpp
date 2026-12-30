// Copyright Epic Games, Inc. All Rights Reserved.

#include "DroneFlightComponent.h"
#include "VisualLogger/VisualLogger.h"

#include "AIController.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Camera/CameraShakeBase.h"
#include "CollisionQueryParams.h"
#include "Component/AeonixNavAgentComponent.h"
#include "Components/MeshComponent.h"
#include "DoomBaseCharacter.h"
#include "DrawDebugHelpers.h"
#include "EnemyCombatDirector.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FPSAnimFunctionLibrary.h"
#include "CombatEventBusSubsystem.h"
#include "GASCoreAssetSettings.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameplayTagContainer.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Subsystem/AeonixSubsystem.h"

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
			CMC->MaxFlySpeed = FarCruiseSpeed;
			CMC->BrakingDecelerationFlying = CachedNormalBrakingDecel;
			CMC->bUseControllerDesiredRotation = false;
			CMC->bOrientRotationToMovement = false;
		}
		if (!VisualTiltComp.IsValid())
		{
			SetVisualTiltComponent(Char->GetMesh());
		}
	}

	if (Owner && bUseAeonixPathfinding)
	{
		AeonixNavAgent = Owner->FindComponentByClass<UAeonixNavAgentComponent>();
		if (!AeonixNavAgent)
		{
			AeonixNavAgent = NewObject<UAeonixNavAgentComponent>(Owner, TEXT("AeonixNavAgent"));
			if (AeonixNavAgent)
			{
				Owner->AddInstanceComponent(AeonixNavAgent);
				AeonixNavAgent->PathfinderSettings.bUseStringPulling = true;
				AeonixNavAgent->PathfinderSettings.bSmoothPositions = true;
				AeonixNavAgent->PathfinderSettings.bOptimizePath = true;
				AeonixNavAgent->PathfinderSettings.MaxIterations = 3000;
				AeonixNavAgent->RegisterComponent();
			}
		}
	}

	bDeathPresentationHandled = false;
	if (ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Owner))
	{
		DoomChar->bEnableAutoFootsteps = false;
		if (!DoomChar->OnCharacterDied.IsAlreadyBound(this, &UDroneFlightComponent::HandleOwnerDied))
		{
			DoomChar->OnCharacterDied.AddDynamic(this, &UDroneFlightComponent::HandleOwnerDied);
		}
	}

	HoverPhaseTime = FMath::FRandRange(0.0f, 2.0f * PI);
	OrbitAngleRad = FMath::FRandRange(0.0f, 2.0f * PI);
	NextJukeCountdown = FMath::FRandRange(FMath::Min(JukeIntervalMin, JukeIntervalMax) * 0.5f, FMath::Max(JukeIntervalMin, JukeIntervalMax));
	SlotRepickCountdown = FMath::FRandRange(1.2f, OverheadSlotRepickIntervalSec);
	PrevAudioYawDeg = Owner ? Owner->GetActorRotation().Yaw : 0.0f;
	PrevAudioVelocity = FVector::ZeroVector;
	CachedContextSteerDir = Owner ? Owner->GetActorForwardVector() : FVector::ForwardVector;
	CurrentDynamicSpeed = CruiseSpeed;

	if (bAutoLiftOnBeginPlay && Owner)
	{
		GoalLocation = Owner->GetActorLocation() + FVector(0.0f, 0.0f, InitialLiftHeightCm);
		ActiveAcceptanceRadius = 60.0f;
		CurrentMode = EDroneFlightMode::MoveToGoal;
	}

	if (bIsKamikazeDrone)
	{
		if (bRandomizeKamikazeArchetype)
		{
			const int32 Roll = FMath::RandRange(0, 2);
			KamikazeArchetype = static_cast<EKamikazeStagingArchetype>(Roll);
		}
		SetKamikazeArchetype(KamikazeArchetype);
	}
	else if (bRandomizeHarasserStyleOnBeginPlay)
	{
		HarasserStyle = FMath::RandBool() ? EDroneHarasserStyle::Rusher : EDroneHarasserStyle::Kiter;
	}

	if (bEnableDroneAudio && Owner)
	{
		if (UCombatEventBusSubsystem* EventBus = GetWorld() ? GetWorld()->GetSubsystem<UCombatEventBusSubsystem>() : nullptr)
		{
			EventBus->BroadcastGameplaySFX(EGASFeedbackEvent::DroneStart, Owner->GetActorLocation(), Owner, 0.85f, FMath::FRandRange(0.95f, 1.06f));
			EventBus->BroadcastManagedLoop(Owner, true, EGASFeedbackEvent::DroneHoverLoop, DroneAudioConstants::HoverLoopKey, false, EPhysicalSurface::SurfaceType_Default, 0.20f, 0.85f);
		}
	}
}

void UDroneFlightComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (AActor* Owner = GetOwner())
	{
		if (ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Owner))
		{
			DoomChar->OnCharacterDied.RemoveDynamic(this, &UDroneFlightComponent::HandleOwnerDied);
		}
		if (UWorld* World = GetWorld())
		{
			if (UEnemyCombatDirector* Director = World->GetSubsystem<UEnemyCombatDirector>())
			{
				Director->ReleaseDroneOverheadSlot(Owner);
			}
			if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
			{
				EventBus->BroadcastManagedLoop(Owner, false, EGASFeedbackEvent::None, DroneAudioConstants::HoverLoopKey, false, EPhysicalSurface::SurfaceType_Default, 0.12f, 1.0f);
			}
		}
	}
	Super::EndPlay(EndPlayReason);
}

void UDroneFlightComponent::HandleOwnerDied(AActor* DeadActor, AActor* KillerActor)
{
	HandleDroneDeathPresentation(KillerActor);
}

void UDroneFlightComponent::HandleDroneDeathPresentation(AActor* KillerActor)
{
	if (bDeathPresentationHandled)
	{
		return;
	}
	bDeathPresentationHandled = true;

	AActor* Owner = GetOwner();
	UWorld* World = GetWorld();

	SetComponentTickEnabled(false);

	if (Owner && World)
	{
		if (UEnemyCombatDirector* Director = World->GetSubsystem<UEnemyCombatDirector>())
		{
			Director->ReleaseDroneOverheadSlot(Owner);
		}
		if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
		{
			EventBus->BroadcastManagedLoop(Owner, false, EGASFeedbackEvent::None, DroneAudioConstants::HoverLoopKey, false, EPhysicalSurface::SurfaceType_Default, 0.0f, 1.0f);
		}

		// 隐藏机身与挂载部件，干净切换至空中爆炸特效
		Owner->SetActorHiddenInGame(true);
		TArray<UMeshComponent*> MeshComps;
		Owner->GetComponents<UMeshComponent>(MeshComps);
		for (UMeshComponent* Mesh : MeshComps)
		{
			if (Mesh)
			{
				Mesh->SetVisibility(false, true);
				Mesh->SetHiddenInGame(true, true);
			}
		}

		// 防双重爆炸：主动自爆（GA_Bot_KamikazeExplode）传入 KillerActor == Owner 且已自行播放爆炸
		if (bPlayExplosionOnShotDown && KillerActor != Owner)
		{
			const FVector Center = Owner->GetActorLocation();

			UNiagaraSystem* VFX = ShotDownExplosionVFX.Get();
			if (!VFX)
			{
				if (const UGASCoreAssetSettings* CoreAssets = UGASCoreAssetSettings::Get())
				{
					VFX = CoreAssets->DefaultKamikazeExplodeAirVFX.LoadSynchronous();
				}
			}
			if (VFX)
			{
				UNiagaraFunctionLibrary::SpawnSystemAtLocation(
					World,
					VFX,
					Center,
					FRotator::ZeroRotator,
					ShotDownExplosionVFXScale,
					true,
					true,
					ENCPoolMethod::AutoRelease,
					true
				);
			}

			UFPSAnimFunctionLibrary::CFLF_SpawnImpactFlash(
				Owner,
				Center,
				FVector::UpVector,
				ShotDownFlashColor,
				ShotDownFlashIntensity,
				ShotDownFlashRadius,
				ShotDownFlashLifeTime
			);

			if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
			{
				EventBus->BroadcastGameplaySFX(EGASFeedbackEvent::DroneDeathExplode, Center, Owner, 1.30f, FMath::FRandRange(0.94f, 1.06f));
			}

			TSubclassOf<UCameraShakeBase> ShakeClass = ShotDownCameraShakeClass;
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
					ShotDownCameraShakeInnerRadius,
					ShotDownCameraShakeOuterRadius,
					ShotDownCameraShakeFalloff,
					false
				);
			}
		}
	}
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
	if (FVector::DistSquared(GoalLocation, WorldLocation) > FMath::Square(220.0f))
	{
		AeonixWaypoints.Reset();
		CurrentWaypointIndex = 0;
	}
	GoalLocation = WorldLocation;
	ActiveAcceptanceRadius = (OptionalAcceptanceRadius > 0.0f) ? OptionalAcceptanceRadius : ArrivalRadius;
	CurrentMode = EDroneFlightMode::MoveToGoal;
	BurstRemainingSec = FMath::Max(BurstRemainingSec, BurstDurationSec * 0.65f);
}

void UDroneFlightComponent::SetChaseTarget(AActor* TargetActor, float DesiredStandOffDistance)
{
	if (ChaseOrOrbitTarget.Get() != TargetActor)
	{
		AeonixWaypoints.Reset();
		CurrentWaypointIndex = 0;
	}
	ChaseOrOrbitTarget = TargetActor;
	ChaseStandOffDistance = FMath::Max(60.0f, DesiredStandOffDistance);

	if (!IsValid(TargetActor))
	{
		CurrentMode = EDroneFlightMode::Idle;
		return;
	}

	if (bIsKamikazeDrone && KamikazeArchetype == EKamikazeStagingArchetype::OrbitFeint && OrbitFeintRemainingSec > 0.0f)
	{
		CurrentMode = EDroneFlightMode::OrbitTarget;
		return;
	}

	if (!bIsKamikazeDrone && HarasserStyle == EDroneHarasserStyle::Kiter)
	{
		if (AActor* Owner = GetOwner())
		{
			if (FVector::Dist2D(Owner->GetActorLocation(), TargetActor->GetActorLocation()) <= 1450.0f)
			{
				RequestNewOverheadSlot(TargetActor);
				return;
			}
		}
	}

	CurrentMode = EDroneFlightMode::ChaseTarget;
}

void UDroneFlightComponent::SetHarasserStyle(EDroneHarasserStyle NewStyle)
{
	HarasserStyle = NewStyle;
}

void UDroneFlightComponent::SetKamikazeArchetype(EKamikazeStagingArchetype NewArchetype)
{
	KamikazeArchetype = NewArchetype;
	FeintDirSign = FMath::RandBool() ? 1.0f : -1.0f;
	FeintAltWavePhase = FMath::FRandRange(0.0f, 2.0f * PI);

	switch (NewArchetype)
	{
	case EKamikazeStagingArchetype::CloseDash:
		ActiveKamikazeTriggerDistCm = FMath::FRandRange(FMath::Min(CloseDashMinDistCm, CloseDashMaxDistCm), FMath::Max(CloseDashMinDistCm, CloseDashMaxDistCm));
		OrbitFeintRemainingSec = 0.0f;
		break;
	case EKamikazeStagingArchetype::LongHighDive:
		ActiveKamikazeTriggerDistCm = FMath::FRandRange(FMath::Min(LongDiveMinDistCm, LongDiveMaxDistCm), FMath::Max(LongDiveMinDistCm, LongDiveMaxDistCm));
		OrbitFeintRemainingSec = 0.0f;
		break;
	case EKamikazeStagingArchetype::OrbitFeint:
		ActiveKamikazeTriggerDistCm = 1850.0f;
		OrbitFeintRemainingSec = FMath::FRandRange(FMath::Min(OrbitFeintMinSec, OrbitFeintMaxSec), FMath::Max(OrbitFeintMinSec, OrbitFeintMaxSec));
		break;
	default:
		ActiveKamikazeTriggerDistCm = 1100.0f;
		OrbitFeintRemainingSec = 0.0f;
		break;
	}
}

bool UDroneFlightComponent::IsReadyToTriggerKamikazeDiveAtDistance(float Distance2D) const
{
	if (!bIsKamikazeDrone)
	{
		return true;
	}
	if (KamikazeArchetype == EKamikazeStagingArchetype::OrbitFeint)
	{
		return OrbitFeintRemainingSec <= 0.0f && Distance2D <= 1900.0f;
	}
	return Distance2D <= ActiveKamikazeTriggerDistCm;
}

bool UDroneFlightComponent::RequestAntiCoverFlushSlot(AActor* TargetActor)
{
	AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	if (!Owner || !World || bExternalFlightOverride || !IsValid(TargetActor))
	{
		return false;
	}

	UEnemyCombatDirector* Director = World->GetSubsystem<UEnemyCombatDirector>();
	if (!Director)
	{
		return false;
	}

	FVector SlotPos;
	bool bDeferred = false;
	if (Director->RequestDroneFlushOrOverheadSlot(
		Owner,
		TargetActor,
		HarasserStyle,
		true,
		OverheadSlotMinRadius,
		OverheadSlotMaxRadius,
		OverheadSlotMinHeight,
		OverheadSlotMaxHeight,
		SlotPos,
		bDeferred))
	{
		ChaseOrOrbitTarget = TargetActor;
		AeonixWaypoints.Reset();
		CurrentWaypointIndex = 0;
		SetFlightGoalLocation(SlotPos, ArrivalRadius);
		SlotCommitRemainingSec = 1.1f;
		BurstRemainingSec = FMath::Max(BurstRemainingSec, BurstDurationSec * 1.4f);
		AntiCoverFlushCooldownRemaining = AntiCoverFlushCooldownSec;
		SlotRepickCountdown = FMath::FRandRange(OverheadSlotRepickIntervalSec * 0.7f, OverheadSlotRepickIntervalSec * 1.1f);
		UE_VLOG_SEGMENT(Owner, LogGASAI, Log, Owner->GetActorLocation(), SlotPos, FColor::Cyan, TEXT("Drone AntiCover Flush Slot"));
		return true;
	}

	if (!bDeferred)
	{
		AntiCoverFlushCooldownRemaining = 0.45f;
	}
	return false;
}

bool UDroneFlightComponent::RequestNewOverheadSlot(AActor* TargetActor)
{
	AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	if (!Owner || !World || bExternalFlightOverride)
	{
		return false;
	}

	// 审计修正 #5：在途保护锁——未到达当前目标且未超时前，拒绝 StateTree 1.2s 高频刷槽打断绕障
	if (CurrentMode == EDroneFlightMode::MoveToGoal && SlotCommitRemainingSec > 0.0f)
	{
		if (FVector::Dist(Owner->GetActorLocation(), GoalLocation) > ActiveAcceptanceRadius * 1.15f)
		{
			return true;
		}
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
	bool bDeferred = false;
	if (Director->RequestDroneFlushOrOverheadSlot(
		Owner,
		TargetActor,
		HarasserStyle,
		false,
		OverheadSlotMinRadius,
		OverheadSlotMaxRadius,
		OverheadSlotMinHeight,
		OverheadSlotMaxHeight,
		SlotPos,
		bDeferred))
	{
		ChaseOrOrbitTarget = TargetActor;
		SetFlightGoalLocation(SlotPos, ArrivalRadius);
		SlotCommitRemainingSec = SlotCommitDurationSec;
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
	SlotCommitRemainingSec = 0.0f;
	AeonixWaypoints.Reset();
	CurrentWaypointIndex = 0;
	if (UCharacterMovementComponent* CMC = OwnerCMC.Get())
	{
		CMC->StopMovementImmediately();
	}
}

void UDroneFlightComponent::SetExternalFlightOverride(bool bOverride, float OverrideMaxFlySpeed)
{
	bExternalFlightOverride = bOverride;
	if (UCharacterMovementComponent* CMC = OwnerCMC.Get())
	{
		if (bOverride)
		{
			CMC->SetMovementMode(MOVE_Flying);
			CMC->MaxFlySpeed = FMath::Max(NearCruiseSpeed, OverrideMaxFlySpeed);
			CMC->BrakingDecelerationFlying = 0.0f;
		}
		else
		{
			CMC->BrakingDecelerationFlying = CachedNormalBrakingDecel;
			CMC->MaxFlySpeed = FarCruiseSpeed;
		}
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

void UDroneFlightComponent::SetHoverAudioSuppressedForDive(bool bSuppressed, bool bHardCut)
{
	bSuppressHoverForDive = bSuppressed;
	AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	if (!Owner || !World)
	{
		return;
	}
	UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>();
	if (!EventBus)
	{
		return;
	}
	if (bSuppressed)
	{
		if (bHardCut)
		{
			EventBus->BroadcastManagedLoop(Owner, false, EGASFeedbackEvent::None, DroneAudioConstants::HoverLoopKey, false, EPhysicalSurface::SurfaceType_Default, 0.0f, 1.0f);
		}
		else
		{
			EventBus->BroadcastManagedLoopModulation(Owner, DroneAudioConstants::HoverLoopKey, HoverSpeedParamName, 0.0f, 0.90f, 0.22f, -1.0f);
		}
	}
	else if (bEnableDroneAudio)
	{
		EventBus->BroadcastManagedLoop(Owner, true, EGASFeedbackEvent::DroneHoverLoop, DroneAudioConstants::HoverLoopKey, false, EPhysicalSurface::SurfaceType_Default, 0.12f, 0.85f);
	}
}

void UDroneFlightComponent::TriggerServoPulseSFX(UWorld* World, const FVector& Origin)
{
	if (!bEnableDroneAudio || !World)
	{
		return;
	}
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	if ((Now - LastServoPulseWorldTime) < static_cast<double>(ServoPulseCooldownSec))
	{
		return;
	}
	if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
	{
		LastServoPulseWorldTime = Now;
		EventBus->BroadcastSurfaceFeedback(
			EGASFeedbackEvent::DroneServoPulse,
			EPhysicalSurface::SurfaceType_Default,
			Origin,
			FVector::UpVector,
			Owner,
			ServoPulseVolumeScale,
			FMath::FRandRange(0.95f, 1.06f),
			Owner->GetRootComponent()
		);
	}
}

void UDroneFlightComponent::HandleAeonixPathComplete(EAeonixPathFindStatus PathFindStatus)
{
	bAeonixPathPending = false;
	AeonixPendingElapsedSec = 0.0f;
	if (PathFindStatus != EAeonixPathFindStatus::Complete)
	{
		AeonixWaypoints.Reset();
		CurrentWaypointIndex = 0;
		return;
	}

	const TArray<FAeonixPathPoint>& Pts = ActiveAeonixPath.GetPathPoints();
	AeonixWaypoints.Reset(Pts.Num());
	for (int32 i = 0; i < Pts.Num(); ++i)
	{
		AeonixWaypoints.Add(ActiveAeonixPath.GetPointWorldPosition(i));
	}
	CurrentWaypointIndex = (AeonixWaypoints.Num() > 1) ? 1 : 0;

	if (bDrawAeonixDebugPath && GetWorld())
	{
		for (int32 i = 1; i < AeonixWaypoints.Num(); ++i)
		{
			DrawDebugLine(GetWorld(), AeonixWaypoints[i - 1], AeonixWaypoints[i], FColor::Cyan, false, 0.7f, 0, 2.5f);
		}
	}
}

void UDroneFlightComponent::RequestAeonixPathTo(UWorld* World, const FVector& Origin, const FVector& Destination)
{
	if (!bUseAeonixPathfinding || !World || !AeonixNavAgent || bAeonixPathPending)
	{
		return;
	}

	const bool GoalChanged = FVector::DistSquared(Destination, LastAeonixGoal) > FMath::Square(220.0f);
	if (AeonixRepathCooldownSec > 0.0f && !GoalChanged)
	{
		return;
	}

	UAeonixSubsystem* AeonixSub = World->GetSubsystem<UAeonixSubsystem>();
	if (!AeonixSub
		|| AeonixSub->GetVolumeForAgent(AeonixNavAgent) == nullptr
		|| AeonixSub->GetVolumeForPosition(Origin) == nullptr
		|| AeonixSub->GetVolumeForPosition(Destination) == nullptr)
	{
		return;
	}

	LastAeonixGoal = Destination;
	AeonixRepathCooldownSec = AeonixRepathIntervalSec;
	AeonixPendingElapsedSec = 0.0f;
	bAeonixPathPending = true;

	FAeonixPathFindRequestCompleteDelegate& Delegate = AeonixSub->FindPathAsyncAgent(AeonixNavAgent, Destination, ActiveAeonixPath);
	Delegate.BindUFunction(this, FName("HandleAeonixPathComplete"));
}

FVector UDroneFlightComponent::GetActiveSteerTarget(const UWorld* World, const FVector& Origin, const FVector& FinalGoal)
{
	if (!bUseAeonixPathfinding || !World)
	{
		return FinalGoal;
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(DroneDirectGoalLOS), false, GetOwner());
	const bool bDirectBlocked = World->LineTraceTestByChannel(Origin, FinalGoal, ECC_WorldStatic, Params);
	if (!bDirectBlocked)
	{
		return FinalGoal;
	}

	RequestAeonixPathTo(const_cast<UWorld*>(World), Origin, FinalGoal);

	while (AeonixWaypoints.IsValidIndex(CurrentWaypointIndex)
		&& FVector::Dist(Origin, AeonixWaypoints[CurrentWaypointIndex]) <= WaypointReachRadiusCm)
	{
		++CurrentWaypointIndex;
	}

	if (AeonixWaypoints.IsValidIndex(CurrentWaypointIndex))
	{
		return AeonixWaypoints[CurrentWaypointIndex];
	}

	return FinalGoal;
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

	AeonixRepathCooldownSec = FMath::Max(0.0f, AeonixRepathCooldownSec - DeltaTime);
	SlotCommitRemainingSec = FMath::Max(0.0f, SlotCommitRemainingSec - DeltaTime);
	BurstRemainingSec = FMath::Max(0.0f, BurstRemainingSec - DeltaTime);
	AntiCoverFlushCooldownRemaining = FMath::Max(0.0f, AntiCoverFlushCooldownRemaining - DeltaTime);
	if (bAeonixPathPending)
	{
		AeonixPendingElapsedSec += DeltaTime;
		if (AeonixPendingElapsedSec >= 2.0f)
		{
			bAeonixPathPending = false;
			AeonixPendingElapsedSec = 0.0f;
		}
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

	// 自爆三拍跃升/加速俯冲外部接管：跳过巡航速度与高度限幅，仅保留大倾角视觉俯仰
	if (bExternalFlightOverride)
	{
		UpdateVisualBobAndTilt(DeltaTime, CMC->Velocity, FMath::Max(CruiseSpeed, CMC->Velocity.Size()), DiveVisualMaxPitchDeg);
		return;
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

	// 1. 距离自适应飞行包线（远距高飞加速，近距压低可控）
	const float DistToTarget2D = bHasLookTarget ? FVector::Dist2D(Origin, LookTargetLoc) : 900.0f;
	const float FarAlpha = FMath::Clamp((DistToTarget2D - NearDistanceCm) / FMath::Max(100.0f, FarDistanceCm - NearDistanceCm), 0.0f, 1.0f);
	float AdaptiveSpeed = FMath::Lerp(NearCruiseSpeed, FarCruiseSpeed, FarAlpha);
	const float AdaptiveDesiredHeight = FMath::Lerp(NearDesiredHeightCm, FarDesiredHeightCm, FarAlpha);

	if (!bIsKamikazeDrone)
	{
		if (HarasserStyle == EDroneHarasserStyle::Rusher)
		{
			AdaptiveSpeed *= RusherSpeedMultiplier;
		}
		else if (HarasserStyle == EDroneHarasserStyle::Kiter)
		{
			AdaptiveSpeed *= KiterSpeedMultiplier;
		}
	}
	else if (KamikazeArchetype == EKamikazeStagingArchetype::OrbitFeint && OrbitFeintRemainingSec > 0.0f && bHasLookTarget && DistToTarget2D <= 2100.0f)
	{
		OrbitFeintRemainingSec = FMath::Max(0.0f, OrbitFeintRemainingSec - DeltaTime);
		if (OrbitFeintRemainingSec <= 0.0f)
		{
			BurstRemainingSec = FMath::Max(BurstRemainingSec, BurstDurationSec);
		}
	}

	// 2. 目标 LOS 变化检测（刚绕出掩体恢复视野 -> 爆发加速；失视野 > 0.35s -> 反掩体高顶角抢位）
	if (bHasLookTarget)
	{
		LosCheckAccumSec += DeltaTime;
		if (LosCheckAccumSec >= 0.15f)
		{
			LosCheckAccumSec = 0.0f;
			FCollisionQueryParams LosParams(SCENE_QUERY_STAT(DroneTargetLOS), false, Owner);
			LosParams.AddIgnoredActor(FocusActor);
			FHitResult LosHit;
			const bool bCurHasLOS = !World->LineTraceSingleByChannel(LosHit, Origin, LookTargetLoc + FVector(0.0f, 0.0f, 45.0f), ECC_Visibility, LosParams);
			if (bCurHasLOS)
			{
				LocalNoLOSSeconds = 0.0f;
				if (!bPrevHadTargetLOS)
				{
					BurstRemainingSec = BurstDurationSec;
				}
			}
			else
			{
				LocalNoLOSSeconds += 0.15f;
			}
			bPrevHadTargetLOS = bCurHasLOS;
		}
	}
	else
	{
		LocalNoLOSSeconds = 0.0f;
	}

	const float BurstScale = (BurstRemainingSec > 0.0f) ? BurstSpeedMultiplier : 1.0f;
	CurrentDynamicSpeed = AdaptiveSpeed * BurstScale;

	if (!bIsStaggered)
	{
		if (!bIsKamikazeDrone && IsValid(FocusActor) && LocalNoLOSSeconds >= AntiCoverFlushNoLOSSec && AntiCoverFlushCooldownRemaining <= 0.0f)
		{
			RequestAntiCoverFlushSlot(FocusActor);
		}
		else if (CurrentMode == EDroneFlightMode::Idle && IsValid(FocusActor))
		{
			SlotRepickCountdown -= DeltaTime;
			if (!bPrevHadTargetLOS || SlotRepickCountdown <= 0.0f)
			{
				RequestNewOverheadSlot(FocusActor);
			}
		}

		FVector RawFinalGoal = Origin;
		bool bHasMoveGoal = false;

		switch (CurrentMode)
		{
		case EDroneFlightMode::MoveToGoal:
		{
			const float Dist = FVector::Dist(Origin, GoalLocation);
			if (Dist > ActiveAcceptanceRadius)
			{
				RawFinalGoal = GoalLocation;
				bHasMoveGoal = true;
			}
			else
			{
				CurrentMode = EDroneFlightMode::Idle;
				SlotCommitRemainingSec = 0.0f;
				SlotRepickCountdown = FMath::FRandRange(0.6f, 1.4f);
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
			const FVector TargetHoverPos = Target->GetActorLocation() + FVector(0.0f, 0.0f, FMath::Min(AdaptiveDesiredHeight * 0.72f, MaxHeightAboveTargetCm));
			if (FVector::Dist(Origin, TargetHoverPos) > ChaseStandOffDistance)
			{
				RawFinalGoal = TargetHoverPos;
				bHasMoveGoal = true;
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
			if (bIsKamikazeDrone && KamikazeArchetype == EKamikazeStagingArchetype::OrbitFeint)
			{
				FeintAltWavePhase += DeltaTime * 1.9f;
				OrbitAngleRad += FMath::DegreesToRadians(FallbackOrbitAngularSpeedDeg * 1.25f) * FeintDirSign * DeltaTime;
				const float FeintR = OrbitFeintRadiusCm + 220.0f * FMath::Sin(FeintAltWavePhase * 1.3f);
				const float FeintH = FMath::Min(AdaptiveDesiredHeight + 140.0f * FMath::Cos(FeintAltWavePhase), MaxHeightAboveTargetCm);
				const FVector OrbitOffset(FMath::Cos(OrbitAngleRad) * FeintR, FMath::Sin(OrbitAngleRad) * FeintR, FeintH);
				RawFinalGoal = Target->GetActorLocation() + OrbitOffset;
			}
			else
			{
				OrbitAngleRad += FMath::DegreesToRadians(FallbackOrbitAngularSpeedDeg) * DeltaTime;
				const FVector OrbitOffset(
					FMath::Cos(OrbitAngleRad) * FallbackOrbitRadius,
					FMath::Sin(OrbitAngleRad) * FallbackOrbitRadius,
					FMath::Min(AdaptiveDesiredHeight * 0.85f, MaxHeightAboveTargetCm));
				RawFinalGoal = Target->GetActorLocation() + OrbitOffset;
			}
			bHasMoveGoal = FVector::Dist(Origin, RawFinalGoal) > 30.0f;
			LookTargetLoc = Target->GetActorLocation();
			bHasLookTarget = true;
			break;
		}
		default:
			break;
		}

		if (bHasMoveGoal)
		{
			const FVector SteerTarget = GetActiveSteerTarget(World, Origin, RawFinalGoal);
			const FVector Delta = SteerTarget - Origin;
			const float Dist = Delta.Size();
			if (Dist > 15.0f)
			{
				const float ArriveScale = (CurrentMode == EDroneFlightMode::MoveToGoal && SteerTarget.Equals(RawFinalGoal, 10.0f))
					? FMath::Clamp(Dist / 260.0f, 0.40f, 1.0f)
					: 1.0f;
				DesiredVelocity = (Delta / Dist) * (CurrentDynamicSpeed * ArriveScale);
			}
		}

		// 半正弦急变向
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

		// 14 向 3D Context Steering 局部避障 + 友军分离 + 切弯气动减速
		const float DesiredSpeed = DesiredVelocity.Size();
		if (DesiredSpeed > 15.0f)
		{
			const float DynamicProbeLen = FMath::Clamp(CMC->Velocity.Size() * 0.48f, ContextProbeLength, 680.0f);
			ContextEvalAccumSec += DeltaTime;
			if (ContextEvalAccumSec >= ContextEvalIntervalSec)
			{
				ContextEvalAccumSec = 0.0f;
				CachedContextSteerDir = ComputeContextSteerDirection(World, Origin, DesiredVelocity / DesiredSpeed, CMC->Velocity, DynamicProbeLen);
			}

			float TurnBrakeScale = 1.0f;
			const FVector CurVelDir = CMC->Velocity.GetSafeNormal();
			if (!CurVelDir.IsNearlyZero() && CMC->Velocity.Size() > 240.0f)
			{
				const float TurnAngleDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(CurVelDir, CachedContextSteerDir), -1.0f, 1.0f)));
				if (TurnAngleDeg > TurnBrakeStartAngleDeg)
				{
					const float TurnAlpha = FMath::Clamp((TurnAngleDeg - TurnBrakeStartAngleDeg) / 70.0f, 0.0f, 1.0f);
					TurnBrakeScale = FMath::Lerp(1.0f, MinTurnBrakeScale, TurnAlpha);
					if (TurnAngleDeg >= ServoTurnAngleThresholdDeg && CMC->Velocity.Size() > 280.0f)
					{
						TriggerServoPulseSFX(World, Origin);
					}
				}
			}

			const float FinalSpeed = FMath::Min(DesiredSpeed * TurnBrakeScale, FarCruiseSpeed * BurstSpeedMultiplier * 1.1f);
			DesiredVelocity = CachedContextSteerDir * FinalSpeed;
		}

		ApplyAltitudeClamp(World, Origin, FocusActor, AdaptiveDesiredHeight, CurrentDynamicSpeed, DesiredVelocity);
	}

	// 审计修正 #1：每帧同步放开 CMC->MaxFlySpeed，防止 PhysFlying 将远距高速/爆发加速强行刹回
	const FVector TargetVel = (bIsStaggered ? FVector::ZeroVector : DesiredVelocity) + ExternalImpulseVelocity;
	CMC->MaxFlySpeed = FMath::Max(NearCruiseSpeed, FMath::Max(CurrentDynamicSpeed, TargetVel.Size()) * 1.25f);
	CMC->Velocity = FMath::VInterpTo(CMC->Velocity, TargetVel, DeltaTime, FMath::Max(1.0f, MaxAcceleration / FMath::Max(100.0f, CurrentDynamicSpeed)));

	FVector FaceDir = bHasLookTarget ? (LookTargetLoc - Origin) : CMC->Velocity;
	FaceDir.Z = 0.0f;
	if (!FaceDir.IsNearlyZero(20.0f))
	{
		const FRotator DesiredRot(0.0f, FaceDir.Rotation().Yaw, 0.0f);
		Owner->SetActorRotation(FMath::RInterpTo(Owner->GetActorRotation(), DesiredRot, DeltaTime, TurnInterpSpeed));
	}

	UpdateVisualBobAndTilt(DeltaTime, CMC->Velocity, FMath::Max(NearCruiseSpeed, CurrentDynamicSpeed), MaxPitchBankDeg);

	if (bEnableDroneAudio)
	{
		AudioModulationAccumSec += DeltaTime;
		if (AudioModulationAccumSec >= 0.10f)
		{
			AudioModulationAccumSec = 0.0f;
			if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
			{
				const float Speed = CMC->Velocity.Size();
				if (!bSuppressHoverForDive)
				{
					const float SpeedAlpha = FMath::Clamp(Speed / FMath::Max(100.0f, FarCruiseSpeed), 0.0f, 1.0f);
					const float TargetPitch = FMath::Lerp(HoverPitchMin, HoverPitchMax, SpeedAlpha);
					const float TargetVol = FMath::Lerp(HoverVolumeMin, HoverVolumeMax, SpeedAlpha);
					const float TargetLPF = FMath::Lerp(HoverLowPassMinHz, HoverLowPassMaxHz, SpeedAlpha);
					EventBus->BroadcastManagedLoop(Owner, true, EGASFeedbackEvent::DroneHoverLoop, DroneAudioConstants::HoverLoopKey, false, EPhysicalSurface::SurfaceType_Default, 0.15f, 0.85f);
					EventBus->BroadcastManagedLoopModulation(Owner, DroneAudioConstants::HoverLoopKey, HoverSpeedParamName, SpeedAlpha, TargetPitch, TargetVol, TargetLPF);
				}

				const double Now = World->GetTimeSeconds();
				PrevAudioYawDeg = Owner->GetActorRotation().Yaw;
				PrevAudioVelocity = CMC->Velocity;

				if (const APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0))
				{
					const float DistToPlayer = FVector::Dist(Origin, PlayerPawn->GetActorLocation());
					if (Speed >= FlybyMinSpeed
						&& DistToPlayer <= FlybyMaxDistanceCm
						&& (Now - LastFlybyWorldTime) >= static_cast<double>(FlybyCooldownSec))
					{
						LastFlybyWorldTime = Now;
						EventBus->BroadcastGameplaySFX(EGASFeedbackEvent::DroneFlyby, Origin, Owner, 1.05f, FMath::FRandRange(0.95f, 1.08f));
					}

					if (bTriggerThreatDuckOnCloseApproach
						&& DistToPlayer <= ThreatDuckApproachDistCm
						&& (Now - LastThreatDuckWorldTime) >= 1.0)
					{
						LastThreatDuckWorldTime = Now;
						EventBus->BroadcastThreatPriorityDuck(0.75f, 0.36f, 0.54f);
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
	const FVector& CurrentVel,
	float ProbeLen)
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

	for (int32 i = 0; i < 14; ++i)
	{
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, Origin, Origin + Dirs[i] * ProbeLen, ECC_WorldStatic, Params))
		{
			const float RawDanger = 1.0f - FMath::Clamp(Hit.Distance / ProbeLen, 0.0f, 1.0f);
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

	FVector Result = FVector::ZeroVector;
	for (int32 i = 0; i < 14; ++i)
	{
		const float Net = FMath::Max(0.0f, Interest[i] - Danger[i] * 1.15f);
		Result += Dirs[i] * Net;
	}

	const FVector SafeResult = Result.GetSafeNormal();
	if (!SafeResult.IsNearlyZero())
	{
		return SafeResult;
	}

	// 关键修复：正前方全被封死时绝不返回 DesiredDir 顶墙！挑 Danger 最小（同分优先 Interest 高/向上净空）的逃逸方向
	int32 BestIdx = 0;
	float BestDanger = FLT_MAX;
	float BestInterest = -FLT_MAX;
	for (int32 i = 0; i < 14; ++i)
	{
		const bool bBetter = (Danger[i] < BestDanger - 0.05f)
			|| (FMath::IsNearlyEqual(Danger[i], BestDanger, 0.05f) && Interest[i] > BestInterest);
		if (bBetter)
		{
			BestDanger = Danger[i];
			BestInterest = Interest[i];
			BestIdx = i;
		}
	}
	return Dirs[BestIdx];
}

void UDroneFlightComponent::ApplyAltitudeClamp(
	const UWorld* World,
	const FVector& Origin,
	const AActor* FocusActor,
	float DesiredHeightAboveFloor,
	float MaxSpeedForClamp,
	FVector& InOutDesiredVelocity) const
{
	if (!World)
	{
		return;
	}

	// 审计修正 #4：相对目标高度封顶（防止超 Moveset MinHeightDiff 锁死开火）
	if (IsValid(FocusActor))
	{
		const float MaxAllowedWorldZ = FocusActor->GetActorLocation().Z + MaxHeightAboveTargetCm;
		if (Origin.Z > MaxAllowedWorldZ)
		{
			InOutDesiredVelocity.Z = FMath::Min(InOutDesiredVelocity.Z, -MaxSpeedForClamp * 0.45f);
		}
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(DroneAltitude), false, GetOwner());
	FHitResult FloorHit;
	const float ProbeDist = MaxHoverHeightAboveFloor + 500.0f;
	if (!World->LineTraceSingleByChannel(FloorHit, Origin, Origin - FVector(0.0f, 0.0f, ProbeDist), ECC_WorldStatic, Params))
	{
		return;
	}

	// 关键修复：动态探顶，避免在 < MinHoverHeightAboveFloor 的低矮门洞/通道里把无人机强压死在天花板！
	float EffectiveMinH = MinHoverHeightAboveFloor;
	FHitResult CeilHit;
	if (World->LineTraceSingleByChannel(CeilHit, Origin, Origin + FVector(0.0f, 0.0f, MinHoverHeightAboveFloor), ECC_WorldStatic, Params))
	{
		const float TotalClearance = FloorHit.Distance + CeilHit.Distance;
		if (TotalClearance < MinHoverHeightAboveFloor * 1.45f)
		{
			EffectiveMinH = FMath::Clamp(TotalClearance * 0.45f, 65.0f, MinHoverHeightAboveFloor);
		}
	}

	const float Height = FloorHit.Distance;
	const float EffectiveMaxH = FMath::Min(MaxHoverHeightAboveFloor, FMath::Max(DesiredHeightAboveFloor + 260.0f, 680.0f));
	if (Height < EffectiveMinH)
	{
		const float Urgency = FMath::Clamp((EffectiveMinH - Height) / 150.0f, 0.25f, 1.0f);
		InOutDesiredVelocity.Z = FMath::Max(InOutDesiredVelocity.Z, MaxSpeedForClamp * 0.72f * Urgency);
	}
	else if (Height > EffectiveMaxH)
	{
		const float Urgency = FMath::Clamp((Height - EffectiveMaxH) / 220.0f, 0.15f, 0.75f);
		InOutDesiredVelocity.Z = FMath::Min(InOutDesiredVelocity.Z, -MaxSpeedForClamp * 0.50f * Urgency);
	}
}

void UDroneFlightComponent::UpdateVisualBobAndTilt(float DeltaTime, const FVector& CurrentVelocity, float EffectiveRefSpeed, float ActiveMaxPitchDeg)
{
	USceneComponent* Visual = VisualTiltComp.Get();
	AActor* Owner = GetOwner();
	if (!Visual || !Owner || !bHasCachedVisualBase)
	{
		return;
	}

	if (!bExternalFlightOverride)
	{
		HoverPhaseTime += DeltaTime * HoverBobFrequencyHz * 2.0f * PI;
		const float BobZ = FMath::Sin(HoverPhaseTime) * HoverBobAmplitudeCm;
		Visual->SetRelativeLocation(CachedVisualBaseRelLoc + FVector(0.0f, 0.0f, BobZ));
	}

	const FVector LocalVel = Owner->GetActorTransform().InverseTransformVectorNoScale(CurrentVelocity);
	const float SafeSpeed = FMath::Max(120.0f, EffectiveRefSpeed);
	const float TargetPitch = FMath::Clamp(-LocalVel.X / SafeSpeed, -1.0f, 1.0f) * ActiveMaxPitchDeg;
	const float TargetRoll = FMath::Clamp(LocalVel.Y / SafeSpeed, -1.0f, 1.0f) * MaxRollBankDeg;

	const FRotator TargetRelRot = CachedVisualBaseRelRot + FRotator(TargetPitch, 0.0f, TargetRoll);
	Visual->SetRelativeRotation(FMath::RInterpTo(Visual->GetRelativeRotation(), TargetRelRot, DeltaTime, VisualTiltInterpSpeed));
}
