// Copyright Epic Games, Inc. All Rights Reserved.

#include "SpiderSwarmMovementComponent.h"

#include "AIController.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "CollisionQueryParams.h"
#include "Components/SkeletalMeshComponent.h"
#include "DoomBaseCharacter.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameplayTagContainer.h"

USpiderSwarmMovementComponent::USpiderSwarmMovementComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
}

void USpiderSwarmMovementComponent::BeginPlay()
{
	Super::BeginPlay();

	ACharacter* Char = Cast<ACharacter>(GetOwner());
	OwnerCharacter = Char;
	if (Char)
	{
		OwnerCMC = Char->GetCharacterMovement();
		if (UCharacterMovementComponent* CMC = OwnerCMC.Get())
		{
			CMC->MaxWalkSpeed = CrawlSpeed;
			CMC->MaxAcceleration = FMath::Max(CMC->MaxAcceleration, 2600.0f);
		}
		if (USkeletalMeshComponent* SkelMesh = Char->GetMesh())
		{
			VisualMesh = SkelMesh;
			CachedMeshBaseRelLoc = SkelMesh->GetRelativeLocation();
			bHasCachedMeshBase = true;
		}
	}

	NextHopCountdown = FMath::FRandRange(FMath::Min(HopIntervalMin, HopIntervalMax) * 0.4f, FMath::Max(HopIntervalMin, HopIntervalMax));
	NextJukeCountdown = FMath::FRandRange(FMath::Min(JukeIntervalMin, JukeIntervalMax) * 0.4f, FMath::Max(JukeIntervalMin, JukeIntervalMax));
}

void USpiderSwarmMovementComponent::RestoreMeshHeight(float DeltaTime)
{
	USceneComponent* Mesh = VisualMesh.Get();
	if (!Mesh || !bHasCachedMeshBase)
	{
		return;
	}
	FVector RelLoc = Mesh->GetRelativeLocation();
	if (!FMath::IsNearlyEqual(RelLoc.Z, CachedMeshBaseRelLoc.Z, 0.2f))
	{
		RelLoc.Z = FMath::FInterpTo(RelLoc.Z, CachedMeshBaseRelLoc.Z, DeltaTime, 14.0f);
		Mesh->SetRelativeLocation(RelLoc);
	}
}

void USpiderSwarmMovementComponent::TickComponent(
	float DeltaTime,
	ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	ACharacter* Char = OwnerCharacter.Get();
	UCharacterMovementComponent* CMC = OwnerCMC.Get();
	UWorld* World = GetWorld();
	if (!Char || !CMC || !World)
	{
		return;
	}

	bool bSuppress = CMC->IsFalling();
	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Char))
	{
		if (DoomChar->bIsDead)
		{
			bSuppress = true;
		}
	}
	if (!bSuppress)
	{
		if (const UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Char))
		{
			static const FGameplayTag DeadTag = FGameplayTag::RequestGameplayTag(FName("State.Dead"), false);
			static const FGameplayTag AttackingTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Attacking"), false);
			static const FGameplayTag StaggerTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Staggered"), false);
			if ((DeadTag.IsValid() && ASC->HasMatchingGameplayTag(DeadTag)) ||
				(AttackingTag.IsValid() && ASC->HasMatchingGameplayTag(AttackingTag)) ||
				(StaggerTag.IsValid() && ASC->HasMatchingGameplayTag(StaggerTag)))
			{
				bSuppress = true;
			}
		}
	}

	if (bSuppress)
	{
		bIsHopping = false;
		bIsJuking = false;
		RestoreMeshHeight(DeltaTime);
		return;
	}

	const float GroundSpeed = CMC->Velocity.Size2D();

	// 1. 零 NavMesh 中断视觉随机微跳（仅改 Mesh->RelativeLocation.Z）
	if (bEnableVisualMicroHop && bHasCachedMeshBase && VisualMesh.IsValid())
	{
		if (bIsHopping)
		{
			ActiveHopElapsed += DeltaTime;
			const float Alpha = FMath::Clamp(ActiveHopElapsed / FMath::Max(0.05f, ActiveHopDuration), 0.0f, 1.0f);
			const float ZOffset = FMath::Sin(PI * Alpha) * ActiveHopHeight;
			FVector RelLoc = VisualMesh->GetRelativeLocation();
			RelLoc.Z = CachedMeshBaseRelLoc.Z + ZOffset;
			VisualMesh->SetRelativeLocation(RelLoc);
			if (Alpha >= 1.0f)
			{
				bIsHopping = false;
				NextHopCountdown = FMath::FRandRange(FMath::Min(HopIntervalMin, HopIntervalMax), FMath::Max(HopIntervalMin, HopIntervalMax));
			}
		}
		else
		{
			RestoreMeshHeight(DeltaTime);
			if (GroundSpeed > 180.0f)
			{
				NextHopCountdown -= DeltaTime;
				if (NextHopCountdown <= 0.0f)
				{
					bIsHopping = true;
					ActiveHopElapsed = 0.0f;
					ActiveHopDuration = FMath::FRandRange(FMath::Min(HopDurationMin, HopDurationMax), FMath::Max(HopDurationMin, HopDurationMax));
					ActiveHopHeight = FMath::FRandRange(FMath::Min(HopHeightMinCm, HopHeightMaxCm), FMath::Max(HopHeightMinCm, HopHeightMaxCm));
				}
			}
		}
	}

	// 2. 半正弦急变向（仅在距目标大于阈值且处于奔跑时触发）
	if (bEnableHalfSineJuke)
	{
		AActor* FocusTarget = nullptr;
		if (const AAIController* AIC = Cast<AAIController>(Char->GetController()))
		{
			FocusTarget = AIC->GetFocusActor();
		}

		const bool bCanJuke = (GroundSpeed > 220.0f) && IsValid(FocusTarget)
			&& (FVector::Dist2D(Char->GetActorLocation(), FocusTarget->GetActorLocation()) > MinTargetDistForJukeCm);

		if (bIsJuking)
		{
			ActiveJukeElapsed += DeltaTime;
			const float Alpha = FMath::Clamp(ActiveJukeElapsed / FMath::Max(0.10f, ActiveJukeDuration), 0.0f, 1.0f);
			if (!bCanJuke || Alpha >= 1.0f)
			{
				bIsJuking = false;
				NextJukeCountdown = FMath::FRandRange(FMath::Min(JukeIntervalMin, JukeIntervalMax), FMath::Max(JukeIntervalMin, JukeIntervalMax));
			}
			else
			{
				const FVector Fwd2D = CMC->Velocity.GetSafeNormal2D();
				if (!Fwd2D.IsNearlyZero())
				{
					const FVector Right2D(-Fwd2D.Y, Fwd2D.X, 0.0f);
					const float SideSpeed = FMath::Sin(PI * Alpha) * JukePeakLateralSpeed * ActiveJukeSign;
					FVector NewVelXY(CMC->Velocity.X + Right2D.X * SideSpeed * DeltaTime * 6.0f, CMC->Velocity.Y + Right2D.Y * SideSpeed * DeltaTime * 6.0f, 0.0f);
					NewVelXY = NewVelXY.GetClampedToMaxSize(CrawlSpeed * 1.18f);
					CMC->Velocity.X = NewVelXY.X;
					CMC->Velocity.Y = NewVelXY.Y;
				}
			}
		}
		else if (bCanJuke)
		{
			NextJukeCountdown -= DeltaTime;
			if (NextJukeCountdown <= 0.0f)
			{
				const FVector Fwd2D = CMC->Velocity.GetSafeNormal2D();
				const FVector Right2D(-Fwd2D.Y, Fwd2D.X, 0.0f);
				const FVector Origin = Char->GetActorLocation();
				FCollisionQueryParams Params(SCENE_QUERY_STAT(SpiderJukeProbe), false, Char);
				const bool bHitRight = World->LineTraceTestByChannel(Origin, Origin + Right2D * 120.0f, ECC_WorldStatic, Params);
				const bool bHitLeft = World->LineTraceTestByChannel(Origin, Origin - Right2D * 120.0f, ECC_WorldStatic, Params);

				if (bHitRight && bHitLeft)
				{
					NextJukeCountdown = 0.6f;
				}
				else
				{
					ActiveJukeSign = bHitRight ? -1.0f : (bHitLeft ? 1.0f : (FMath::RandBool() ? 1.0f : -1.0f));
					ActiveJukeDuration = FMath::FRandRange(FMath::Min(JukeDurationMin, JukeDurationMax), FMath::Max(JukeDurationMin, JukeDurationMax));
					ActiveJukeElapsed = 0.0f;
					bIsJuking = true;
				}
			}
		}
	}
}
