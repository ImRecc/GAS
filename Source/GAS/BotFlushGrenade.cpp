// Copyright Epic Games, Inc. All Rights Reserved.

#include "BotFlushGrenade.h"

#include "Camera/CameraShakeBase.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "CombatEventBusSubsystem.h"
#include "EnemyCombatDirector.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "FPSAnimFunctionLibrary.h"
#include "GASCoreAssetSettings.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "VisualLogger/VisualLogger.h"

ABotFlushGrenade::ABotFlushGrenade()
{
	PrimaryActorTick.bCanEverTick = true;

	CollisionSphere = CreateDefaultSubobject<USphereComponent>(TEXT("CollisionSphere"));
	CollisionSphere->InitSphereRadius(14.0f);
	CollisionSphere->SetCollisionObjectType(ECC_WorldDynamic);
	CollisionSphere->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	CollisionSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	CollisionSphere->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	CollisionSphere->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
	CollisionSphere->SetGenerateOverlapEvents(false);
	CollisionSphere->SetCanEverAffectNavigation(false);
	RootComponent = CollisionSphere;

	BodyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyMesh"));
	BodyMesh->SetupAttachment(RootComponent);
	BodyMesh->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	BodyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BodyMesh->SetCastShadow(false);
	BodyMesh->SetReceivesDecals(false);
	BodyMesh->bVisibleInReflectionCaptures = false;
	BodyMesh->SetRelativeScale3D(FVector(0.26f));

	WarningRingMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WarningRingMesh"));
	WarningRingMesh->SetupAttachment(RootComponent);
	WarningRingMesh->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	WarningRingMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	WarningRingMesh->SetCastShadow(false);
	WarningRingMesh->SetReceivesDecals(false);
	WarningRingMesh->bVisibleInReflectionCaptures = false;
	WarningRingMesh->SetUsingAbsoluteRotation(true);
	WarningRingMesh->SetVisibility(false);

	ProjectileMovement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("ProjectileMovement"));
	ProjectileMovement->UpdatedComponent = CollisionSphere;
	ProjectileMovement->bRotationFollowsVelocity = true;
	ProjectileMovement->bShouldBounce = true;
	ProjectileMovement->Bounciness = 0.20f;
	ProjectileMovement->Friction = 0.72f;
	ProjectileMovement->BounceVelocityStopSimulatingThreshold = 60.0f;
	ProjectileMovement->ProjectileGravityScale = 1.0f;
}

void ABotFlushGrenade::BeginPlay()
{
	Super::BeginPlay();

	static TWeakObjectPtr<UStaticMesh> CachedSphereMesh;
	if (!CachedSphereMesh.IsValid())
	{
		CachedSphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	}
	if (const UGASCoreAssetSettings* CoreAssets = UGASCoreAssetSettings::Get())
	{
		if (UStaticMesh* CylMesh = CoreAssets->DefaultOpenCylinderMesh.LoadSynchronous())
		{
			WarningRingMesh->SetStaticMesh(CylMesh);
		}
		if (UMaterialInterface* BeamMat = CoreAssets->DefaultKineticBeamMaterial.LoadSynchronous())
		{
			BodyMesh->SetMaterial(0, BeamMat);
			WarningRingMesh->SetMaterial(0, BeamMat);
		}
	}

	// 零 MID：写 CPD[0..3] 为高对比警示橙红
	BodyMesh->SetCustomPrimitiveDataFloat(0, 1.0f);
	BodyMesh->SetCustomPrimitiveDataFloat(1, 0.22f);
	BodyMesh->SetCustomPrimitiveDataFloat(2, 0.04f);
	BodyMesh->SetCustomPrimitiveDataFloat(3, 18.0f);

	ProjectileMovement->OnProjectileBounce.AddUniqueDynamic(this, &ABotFlushGrenade::HandleProjectileBounce);
	ProjectileMovement->OnProjectileStop.AddUniqueDynamic(this, &ABotFlushGrenade::HandleProjectileStop);
}

void ABotFlushGrenade::InitGrenadeLaunch(AActor* InInstigator, const FVector& LaunchVelocity, float InExplosionRadius, float InGroundFuseSec)
{
	ThrowerActor = InInstigator;
	SetOwner(InInstigator);
	SetInstigator(Cast<APawn>(InInstigator));

	ExplosionRadiusCm = FMath::Max(100.0f, InExplosionRadius);
	GroundFuseDurationSec = FMath::Clamp(InGroundFuseSec, 0.85f, 1.65f);

	if (CollisionSphere && InInstigator)
	{
		CollisionSphere->IgnoreActorWhenMoving(InInstigator, true);
	}

	if (ProjectileMovement)
	{
		ProjectileMovement->MaxSpeed = FMath::Max(2500.0f, LaunchVelocity.Size() * 1.15f);
		ProjectileMovement->Velocity = LaunchVelocity;
		ProjectileMovement->Activate(true);
	}
}

void ABotFlushGrenade::HandleProjectileBounce(const FHitResult& ImpactResult, const FVector& ImpactVelocity)
{
	if (!bIsArmed)
	{
		ArmGrenade(ImpactResult.ImpactPoint);
	}
}

void ABotFlushGrenade::HandleProjectileStop(const FHitResult& ImpactResult)
{
	if (!bIsArmed)
	{
		ArmGrenade(ImpactResult.ImpactPoint);
	}
}

void ABotFlushGrenade::ArmGrenade(const FVector& HintFloorPoint)
{
	if (bIsArmed || bHasDetonated)
	{
		return;
	}
	bIsArmed = true;
	ArmedElapsedSec = 0.0f;
	BeepAccumSec = BeepIntervalStartSec; // 落地即响第一声

	if (WarningRingMesh)
	{
		WarningRingMesh->SetVisibility(true);
		const float ScaleXY = FMath::Max(0.5f, ExplosionRadiusCm / 100.0f);
		WarningRingMesh->SetWorldScale3D(FVector(ScaleXY, ScaleXY, 0.025f));
		WarningRingMesh->SetWorldRotation(FRotator::ZeroRotator);
		UpdateWarningRingVisual(0.0f);
	}

	UE_VLOG_LOCATION(this, LogGASAI, Log, HintFloorPoint, ExplosionRadiusCm, FColor::Orange, TEXT("FlushGrenade Armed (fuse=%.2fs)"), GroundFuseDurationSec);
}

void ABotFlushGrenade::UpdateWarningRingVisual(float ProgressAlpha)
{
	if (!WarningRingMesh || !WarningRingMesh->IsVisible())
	{
		return;
	}

	UWorld* World = GetWorld();
	FVector RingLoc = GetActorLocation();
	if (World)
	{
		FHitResult FloorHit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(FlushGrenadeRingFloor), false, this);
		if (World->LineTraceSingleByChannel(FloorHit, GetActorLocation() + FVector(0, 0, 24.0f), GetActorLocation() - FVector(0, 0, 220.0f), ECC_WorldStatic, Params))
		{
			RingLoc = FloorHit.ImpactPoint + FVector(0.0f, 0.0f, 4.0f);
		}
	}
	WarningRingMesh->SetWorldLocationAndRotation(RingLoc, FRotator::ZeroRotator);

	// 随引信逼近加快闪烁频率并增强红光亮度
	const float PulseFreqHz = FMath::Lerp(3.0f, 11.0f, ProgressAlpha);
	const float PulseWave = 0.5f + 0.5f * FMath::Sin(ArmedElapsedSec * PulseFreqHz * 2.0f * PI);
	const float GlowStrength = FMath::Lerp(10.0f, 34.0f, ProgressAlpha * 0.65f + PulseWave * 0.35f);

	WarningRingMesh->SetCustomPrimitiveDataFloat(0, 1.0f);
	WarningRingMesh->SetCustomPrimitiveDataFloat(1, FMath::Lerp(0.18f, 0.04f, ProgressAlpha));
	WarningRingMesh->SetCustomPrimitiveDataFloat(2, 0.02f);
	WarningRingMesh->SetCustomPrimitiveDataFloat(3, GlowStrength);

	BodyMesh->SetCustomPrimitiveDataFloat(3, GlowStrength);
}

void ABotFlushGrenade::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (bHasDetonated)
	{
		return;
	}

	TotalElapsedSec += DeltaTime;
	if (TotalElapsedSec >= MaxTotalLifetimeSec)
	{
		Detonate();
		return;
	}

	if (bIsArmed)
	{
		ArmedElapsedSec += DeltaTime;
		const float Alpha = FMath::Clamp(ArmedElapsedSec / FMath::Max(0.1f, GroundFuseDurationSec), 0.0f, 1.0f);
		UpdateWarningRingVisual(Alpha);

		BeepAccumSec += DeltaTime;
		const float CurBeepInterval = FMath::Lerp(BeepIntervalStartSec, BeepIntervalEndSec, Alpha);
		if (BeepAccumSec >= CurBeepInterval)
		{
			BeepAccumSec = 0.0f;
			if (UCombatEventBusSubsystem* EventBus = GetWorld() ? GetWorld()->GetSubsystem<UCombatEventBusSubsystem>() : nullptr)
			{
				const float Pitch = FMath::Lerp(1.0f, 1.85f, Alpha);
				const float Vol = FMath::Lerp(0.75f, 1.15f, Alpha);
				EventBus->BroadcastGameplaySFX(EGASFeedbackEvent::DroneDiveBeep, GetActorLocation(), this, Vol, Pitch);
			}
		}

		if (ArmedElapsedSec >= GroundFuseDurationSec)
		{
			Detonate();
		}
	}
}

void ABotFlushGrenade::Detonate()
{
	if (bHasDetonated)
	{
		return;
	}
	bHasDetonated = true;

	UWorld* World = GetWorld();
	const FVector DetonateLoc = GetActorLocation();
	AActor* EffectiveInstigator = ThrowerActor.IsValid() ? ThrowerActor.Get() : static_cast<AActor*>(GetInstigator());

	UFPSAnimFunctionLibrary::CFLF_ExplodeRadialDamage(
		this,
		EffectiveInstigator,
		DetonateLoc,
		ExplosionRadiusCm,
		BaseDamage,
		MinDamageFraction,
		ImpulseStrength,
		false
	);

	if (World)
	{
		if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
		{
			EventBus->BroadcastGameplaySFX(EGASFeedbackEvent::GrenadeExplosion, DetonateLoc, this, 1.2f, FMath::FRandRange(0.94f, 1.06f));
		}

		UNiagaraSystem* VFX = ExplosionVFX.Get();
		if (!VFX)
		{
			if (const UGASCoreAssetSettings* CoreAssets = UGASCoreAssetSettings::Get())
			{
				VFX = CoreAssets->DefaultKamikazeExplodeSmallVFX.LoadSynchronous();
			}
		}
		if (VFX)
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, VFX, DetonateLoc, FRotator::ZeroRotator, FVector(1.25f), true, true, ENCPoolMethod::AutoRelease);
		}

		UFPSAnimFunctionLibrary::CFLF_SpawnImpactFlash(
			this,
			DetonateLoc,
			FVector::UpVector,
			FLinearColor(1.0f, 0.42f, 0.08f, 1.0f),
			9500.0f,
			680.0f,
			0.12f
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
			UGameplayStatics::PlayWorldCameraShake(World, ShakeClass, DetonateLoc, 260.0f, 1300.0f, 1.0f, false);
		}
	}

	UE_VLOG_LOCATION(this, LogGASAI, Log, DetonateLoc, ExplosionRadiusCm, FColor::Red, TEXT("FlushGrenade Detonated"));
	Destroy();
}
