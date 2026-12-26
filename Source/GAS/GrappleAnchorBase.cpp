// Copyright Epic Games, Inc. All Rights Reserved.

#include "GrappleAnchorBase.h"

#include "Components/ArrowComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GrappleAnchorSubsystem.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace GrappleAnchorConstants
{
	const FName ParamEmissiveColor(TEXT("EmissiveColor"));
	const FName ParamEmissiveIntensity(TEXT("EmissiveIntensity"));

	const FLinearColor ColorIdle(0.06f, 0.72f, 0.58f, 1.0f);
	const FLinearColor ColorPeripheral(0.08f, 0.88f, 0.65f, 1.0f);
	const FLinearColor ColorLocked(0.10f, 1.0f, 0.45f, 1.0f);
	const FLinearColor ColorGrappling(0.65f, 1.0f, 0.80f, 1.0f);
}

AGrappleAnchorBase::AGrappleAnchorBase()
{
	PrimaryActorTick.bCanEverTick = false;

	RootComp = CreateDefaultSubobject<USceneComponent>(TEXT("RootComp"));
	SetRootComponent(RootComp);

	BeaconMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BeaconMesh"));
	BeaconMesh->SetupAttachment(RootComp);
	BeaconMesh->SetRelativeScale3D(FVector(0.30f));
	BeaconMesh->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	BeaconMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BeaconMesh->SetCastShadow(false);
	BeaconMesh->SetReceivesDecals(false);
	BeaconMesh->SetGenerateOverlapEvents(false);
	BeaconMesh->bVisibleInReflectionCaptures = false;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMeshFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (SphereMeshFinder.Succeeded())
	{
		BeaconMesh->SetStaticMesh(SphereMeshFinder.Object);
	}

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> NeonMatFinder(TEXT("/Game/customMaterials/LevelEnv/M_NeonSign_Base.M_NeonSign_Base"));
	if (NeonMatFinder.Succeeded())
	{
		BeaconMesh->SetMaterial(0, NeonMatFinder.Object);
	}

	AttachPoint = CreateDefaultSubobject<USceneComponent>(TEXT("AttachPoint"));
	AttachPoint->SetupAttachment(RootComp);
	AttachPoint->SetRelativeLocation(FVector(0.0f, 0.0f, 20.0f));

	PopDirectionArrow = CreateDefaultSubobject<UArrowComponent>(TEXT("PopDirectionArrow"));
	PopDirectionArrow->SetupAttachment(AttachPoint);
	PopDirectionArrow->ArrowColor = FColor(25, 255, 115);
	PopDirectionArrow->ArrowSize = 1.6f;
	PopDirectionArrow->bIsEditorOnly = true;
}

void AGrappleAnchorBase::BeginPlay()
{
	Super::BeginPlay();

	EnsureBeaconMID();

	if (BeaconMesh)
	{
		BeaconMesh->SetVisibility(bShowWorldBeacon);
		BeaconMesh->SetHiddenInGame(!bShowWorldBeacon);
	}

	CurrentLockState = EGrappleAnchorLockState::Idle;
	SetBeaconLockState(EGrappleAnchorLockState::Idle);

	if (UWorld* World = GetWorld())
	{
		if (UGrappleAnchorSubsystem* Subsystem = World->GetSubsystem<UGrappleAnchorSubsystem>())
		{
			Subsystem->RegisterAnchor(this);
		}
	}
}

void AGrappleAnchorBase::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		if (UGrappleAnchorSubsystem* Subsystem = World->GetSubsystem<UGrappleAnchorSubsystem>())
		{
			Subsystem->UnregisterAnchor(this);
		}
	}

	Super::EndPlay(EndPlayReason);
}

void AGrappleAnchorBase::EnsureBeaconMID()
{
	if (BeaconMID || !BeaconMesh)
	{
		return;
	}

	if (UMaterialInterface* BaseMat = BeaconMesh->GetMaterial(0))
	{
		BeaconMID = BeaconMesh->CreateAndSetMaterialInstanceDynamicFromMaterial(0, BaseMat);
	}
}

FVector AGrappleAnchorBase::GetAttachWorldLocation() const
{
	return AttachPoint ? AttachPoint->GetComponentLocation() : GetActorLocation();
}

bool AGrappleAnchorBase::IsOnCooldown() const
{
	if (CooldownEndWorldTime < 0.0)
	{
		return false;
	}
	const UWorld* World = GetWorld();
	return World && World->GetTimeSeconds() < CooldownEndWorldTime;
}

bool AGrappleAnchorBase::IsAnchorAvailable() const
{
	return bAnchorEnabled && !IsOnCooldown();
}

void AGrappleAnchorBase::TriggerCooldown()
{
	if (CooldownSeconds <= 0.0f)
	{
		CooldownEndWorldTime = -1.0;
		return;
	}
	if (const UWorld* World = GetWorld())
	{
		CooldownEndWorldTime = World->GetTimeSeconds() + static_cast<double>(CooldownSeconds);
	}
}

FVector AGrappleAnchorBase::ComputeVaultPopVelocity(
	const FVector& PullDirHorizontal,
	float DefaultForwardSpeed,
	float DefaultUpwardSpeed) const
{
	FVector ForwardDir = PullDirHorizontal;
	if (bUseArrowPopDirection && PopDirectionArrow)
	{
		ForwardDir = PopDirectionArrow->GetForwardVector();
	}
	ForwardDir.Z = 0.0f;
	if (!ForwardDir.Normalize())
	{
		ForwardDir = GetActorForwardVector();
		ForwardDir.Z = 0.0f;
		ForwardDir.Normalize();
	}

	const float FwdSpeed = (PopForwardSpeedOverride > 0.0f) ? PopForwardSpeedOverride : DefaultForwardSpeed;
	const float UpSpeed = (PopUpwardSpeedOverride > 0.0f) ? PopUpwardSpeedOverride : DefaultUpwardSpeed;
	return ForwardDir * FwdSpeed + FVector(0.0f, 0.0f, UpSpeed);
}

void AGrappleAnchorBase::SetBeaconLockState(EGrappleAnchorLockState NewState)
{
	CurrentLockState = NewState;
	if (!BeaconMesh || !bShowWorldBeacon)
	{
		return;
	}

	EnsureBeaconMID();

	FLinearColor TargetColor = GrappleAnchorConstants::ColorIdle;
	float TargetIntensity = 2.0f;
	float TargetScale = 0.30f;

	switch (NewState)
	{
	case EGrappleAnchorLockState::Idle:
		TargetColor = GrappleAnchorConstants::ColorIdle;
		TargetIntensity = 2.0f;
		TargetScale = 0.30f;
		break;
	case EGrappleAnchorLockState::Peripheral:
		TargetColor = GrappleAnchorConstants::ColorPeripheral;
		TargetIntensity = 4.5f;
		TargetScale = 0.36f;
		break;
	case EGrappleAnchorLockState::Locked:
		TargetColor = GrappleAnchorConstants::ColorLocked;
		TargetIntensity = 14.0f;
		TargetScale = 0.48f;
		break;
	case EGrappleAnchorLockState::Grappling:
		TargetColor = GrappleAnchorConstants::ColorGrappling;
		TargetIntensity = 22.0f;
		TargetScale = 0.52f;
		break;
	}

	if (BeaconMID)
	{
		BeaconMID->SetVectorParameterValue(GrappleAnchorConstants::ParamEmissiveColor, TargetColor);
		BeaconMID->SetScalarParameterValue(GrappleAnchorConstants::ParamEmissiveIntensity, TargetIntensity);
	}
	BeaconMesh->SetRelativeScale3D(FVector(TargetScale));
}
