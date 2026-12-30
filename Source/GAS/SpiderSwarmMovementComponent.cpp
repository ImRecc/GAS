// Copyright Epic Games, Inc. All Rights Reserved.

#include "SpiderSwarmMovementComponent.h"

#include "AIController.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "CollisionQueryParams.h"
#include "CombatJuiceSubsystem.h"
#include "Components/SkeletalMeshComponent.h"
#include "DoomBaseCharacter.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "CombatEventBusSubsystem.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameplayTagContainer.h"

namespace SpiderAudioConstants
{
	const FName CrawlLoopKey(TEXT("SpiderCrawl"));
}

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
			CachedMeshBaseRelScale = SkelMesh->GetRelativeScale3D();
			BaseMeshYawOffsetDeg = SkelMesh->GetRelativeRotation().Yaw;
			bHasCachedMeshBase = true;
		}
	}

	if (ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Char))
	{
		DoomChar->bEnableAutoFootsteps = false;
	}

	CrawlPhaseRad = FMath::FRandRange(0.0f, 2.0f * PI);
	NextHopCountdown = FMath::FRandRange(FMath::Min(HopIntervalMin, HopIntervalMax) * 0.4f, FMath::Max(HopIntervalMin, HopIntervalMax));
	NextJukeCountdown = FMath::FRandRange(FMath::Min(JukeIntervalMin, JukeIntervalMax) * 0.4f, FMath::Max(JukeIntervalMin, JukeIntervalMax));

	if (bRandomizeVariantOnBeginPlay)
	{
		const float Roll = FMath::FRand();
		if (Roll < 0.40f)
		{
			SpiderVariant = ESpiderKamikazeVariant::Standard;
		}
		else if (Roll < 0.70f)
		{
			SpiderVariant = ESpiderKamikazeVariant::InstantLeap;
		}
		else
		{
			SpiderVariant = ESpiderKamikazeVariant::InstantProximity;
		}
	}
	ApplyVariantThemeAndSpeed();
}

void USpiderSwarmMovementComponent::SetSpiderVariant(ESpiderKamikazeVariant NewVariant)
{
	SpiderVariant = NewVariant;
	ApplyVariantThemeAndSpeed();
}

void USpiderSwarmMovementComponent::ApplyVariantThemeAndSpeed()
{
	ACharacter* Char = OwnerCharacter.Get();
	if (!Char)
	{
		Char = Cast<ACharacter>(GetOwner());
	}
	if (!Char)
	{
		return;
	}

	float SpeedScale = 1.0f;
	FLinearColor ArmorTint(1.0f, 0.34f, 0.10f, 1.0f);
	float TintStrength = 0.65f;
	FLinearColor AccentEmissive(1.4f, 0.30f, 0.06f, 1.0f);

	switch (SpiderVariant)
	{
	case ESpiderKamikazeVariant::InstantLeap:
		SpeedScale = InstantLeapSpeedScale;
		ArmorTint = FLinearColor(0.16f, 1.0f, 0.26f, 1.0f);
		TintStrength = 0.78f;
		AccentEmissive = FLinearColor(0.20f, 2.4f, 0.35f, 1.0f);
		break;
	case ESpiderKamikazeVariant::InstantProximity:
		SpeedScale = InstantProximitySpeedScale;
		ArmorTint = FLinearColor(0.86f, 0.96f, 1.0f, 1.0f);
		TintStrength = 0.80f;
		AccentEmissive = FLinearColor(2.4f, 2.7f, 3.2f, 1.0f);
		break;
	case ESpiderKamikazeVariant::Standard:
	default:
		break;
	}

	if (UCharacterMovementComponent* CMC = OwnerCMC.Get() ? OwnerCMC.Get() : Char->GetCharacterMovement())
	{
		CMC->MaxWalkSpeed = CrawlSpeed * SpeedScale;
	}
	UCombatJuiceSubsystem::ApplyBotColorTheme(Char, ArmorTint, TintStrength, AccentEmissive);
}

bool USpiderSwarmMovementComponent::IsJukeSideSafe(
	const UWorld* World,
	const ACharacter* Char,
	const FVector& Origin,
	const FVector& Right2D,
	float Sign) const
{
	if (!World || !Char || Right2D.IsNearlyZero())
	{
		return false;
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(SpiderJukeSafety), false, Char);
	// 1. 侧向 120cm 墙体阻挡探测
	if (World->LineTraceTestByChannel(Origin, Origin + Right2D * (120.0f * Sign), ECC_WorldStatic, Params))
	{
		return false;
	}

	// 2. 侧向 135cm 下探 220cm 悬崖/高台跌落安全探测（无地面则严禁侧滑坠崖）
	const FVector SideProbeStart = Origin + Right2D * (135.0f * Sign) + FVector(0.0f, 0.0f, 20.0f);
	const FVector SideProbeEnd = SideProbeStart - FVector(0.0f, 0.0f, FMath::Max(60.0f, JukeLedgeProbeDepthCm));
	return World->LineTraceTestByChannel(SideProbeStart, SideProbeEnd, ECC_WorldStatic, Params);
}

void USpiderSwarmMovementComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (AActor* Owner = GetOwner())
	{
		if (UWorld* World = GetWorld())
		{
			if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
			{
				EventBus->BroadcastManagedLoop(Owner, false, EGASFeedbackEvent::None, SpiderAudioConstants::CrawlLoopKey, false, EPhysicalSurface::SurfaceType_Default, 0.10f, 1.0f);
			}
		}
	}
	Super::EndPlay(EndPlayReason);
}

void USpiderSwarmMovementComponent::RestoreMeshPose(float DeltaTime)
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
	const FVector CurScale = Mesh->GetRelativeScale3D();
	if (!CurScale.Equals(CachedMeshBaseRelScale, 0.002f))
	{
		Mesh->SetRelativeScale3D(FMath::VInterpTo(CurScale, CachedMeshBaseRelScale, DeltaTime, 12.0f));
	}
}

void USpiderSwarmMovementComponent::UpdateSlopeQuat(
	const ACharacter* Char,
	const UCharacterMovementComponent* CMC,
	float DeltaTime)
{
	FVector FloorNormal = FVector::UpVector;
	if (CMC && CMC->IsMovingOnGround() && CMC->CurrentFloor.bBlockingHit)
	{
		const FVector HitNorm = CMC->CurrentFloor.HitResult.ImpactNormal.GetSafeNormal();
		if (!HitNorm.IsNearlyZero())
		{
			const float MaxRad = FMath::DegreesToRadians(FMath::Clamp(MaxFloorSlopeTiltDeg, 0.0f, 75.0f));
			const float Angle = FMath::Acos(FMath::Clamp(FVector::DotProduct(FVector::UpVector, HitNorm), -1.0f, 1.0f));
			if (Angle > MaxRad && Angle > KINDA_SMALL_NUMBER)
			{
				const FVector Axis = FVector::CrossProduct(FVector::UpVector, HitNorm).GetSafeNormal();
				FloorNormal = FQuat(Axis, MaxRad).RotateVector(FVector::UpVector);
			}
			else
			{
				FloorNormal = HitNorm;
			}
		}
	}

	// 将世界斜坡法线转换到角色局部空间，确保无论 Mesh Yaw 偏移多少都精确贴地
	const FVector LocalNormal = Char->GetActorTransform().InverseTransformVectorNoScale(FloorNormal).GetSafeNormal();
	const FQuat TargetSlopeQuat = LocalNormal.IsNearlyZero()
		? FQuat::Identity
		: FQuat::FindBetweenNormals(FVector::UpVector, LocalNormal);
	CurrentSlopeTiltQuat = FQuat::Slerp(CurrentSlopeTiltQuat, TargetSlopeQuat, FMath::Clamp(DeltaTime * FloorSlopeInterpSpeed, 0.0f, 1.0f));
	CurrentSlopeTiltQuat.Normalize();
}

void USpiderSwarmMovementComponent::ApplyMeshRotation(
	USceneComponent* Mesh,
	float ActorPitchDeg,
	float ActorRollDeg,
	float DeltaTime)
{
	if (!Mesh)
	{
		return;
	}
	const FQuat BodyAttitudeQuat(FRotator(ActorPitchDeg, 0.0f, ActorRollDeg));
	const FQuat BaseYawQuat(FRotator(0.0f, BaseMeshYawOffsetDeg, 0.0f));
	const FQuat TargetRelQuat = CurrentSlopeTiltQuat * BodyAttitudeQuat * BaseYawQuat;
	const FQuat BlendedQuat = FQuat::Slerp(Mesh->GetRelativeRotation().Quaternion(), TargetRelQuat, FMath::Clamp(DeltaTime * VisualRotInterpSpeed, 0.0f, 1.0f));
	Mesh->SetRelativeRotation(BlendedQuat.Rotator());
}

void USpiderSwarmMovementComponent::UpdateCrawlLoopAudio(
	UWorld* World,
	ACharacter* Char,
	bool bShouldPlay,
	float GroundSpeed,
	float DeltaTime)
{
	if (!bEnableCrawlLoopAudio || !World || !Char)
	{
		return;
	}

	UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>();
	if (!EventBus)
	{
		return;
	}

	if (!bShouldPlay)
	{
		EventBus->BroadcastManagedLoop(Char, false, EGASFeedbackEvent::None, SpiderAudioConstants::CrawlLoopKey, false, EPhysicalSurface::SurfaceType_Default, 0.12f, 1.0f);
		return;
	}

	CrawlAudioModAccumSec += DeltaTime;
	if (CrawlAudioModAccumSec >= 0.10f)
	{
		CrawlAudioModAccumSec = 0.0f;
		const float SpeedAlpha = FMath::Clamp(GroundSpeed / FMath::Max(150.0f, CrawlSpeed), 0.0f, 1.0f);
		const float Pitch = FMath::Lerp(CrawlAudioPitchMin, CrawlAudioPitchMax, SpeedAlpha);
		const float Vol = FMath::Lerp(0.60f, 1.25f, SpeedAlpha);
		EventBus->BroadcastManagedLoop(Char, true, EGASFeedbackEvent::SpiderCrawlLoop, SpiderAudioConstants::CrawlLoopKey, false, EPhysicalSurface::SurfaceType_Default, 0.08f, 1.0f);
		EventBus->BroadcastManagedLoopModulation(Char, SpiderAudioConstants::CrawlLoopKey, NAME_None, 0.0f, Pitch, Vol, -1.0f);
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

	bool bIsDead = false;
	bool bIsAttacking = false;
	bool bIsStaggered = false;
	bool bTraversingLink = false;
	bool bInBallistic = false;

	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Char))
	{
		bIsDead = DoomChar->bIsDead;
		bInBallistic = DoomChar->IsInBallisticArc();
	}
	if (!bIsDead)
	{
		if (const UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Char))
		{
			static const FGameplayTag DeadTag = FGameplayTag::RequestGameplayTag(FName("State.Dead"), false);
			static const FGameplayTag AttackingTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Attacking"), false);
			static const FGameplayTag StaggerTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Staggered"), false);
			static const FGameplayTag TraversingTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.TraversingLink"), false);
			bIsDead = DeadTag.IsValid() && ASC->HasMatchingGameplayTag(DeadTag);
			bIsAttacking = AttackingTag.IsValid() && ASC->HasMatchingGameplayTag(AttackingTag);
			bIsStaggered = StaggerTag.IsValid() && ASC->HasMatchingGameplayTag(StaggerTag);
			bTraversingLink = TraversingTag.IsValid() && ASC->HasMatchingGameplayTag(TraversingTag);
		}
	}

	if (bIsDead)
	{
		bIsHopping = false;
		bIsJuking = false;
		UpdateCrawlLoopAudio(World, Char, false, 0.0f, DeltaTime);
		RestoreMeshPose(DeltaTime);
		return;
	}

	const bool bAirborne = CMC->IsFalling() || bInBallistic || bTraversingLink;
	const float GroundSpeed = CMC->Velocity.Size2D();
	USceneComponent* Mesh = VisualMesh.Get();

	// 飞扑滞空：关闭爬行音，按实时速度向量抬头/俯仰追踪目标
	if (bAirborne)
	{
		bIsHopping = false;
		bIsJuking = false;
		ActiveJukeBankAlpha = 0.0f;
		UpdateCrawlLoopAudio(World, Char, false, 0.0f, DeltaTime);
		RestoreMeshPose(DeltaTime);

		if (bEnableProceduralAnim && Mesh)
		{
			CurrentSlopeTiltQuat = FQuat::Slerp(CurrentSlopeTiltQuat, FQuat::Identity, FMath::Clamp(DeltaTime * 10.0f, 0.0f, 1.0f));
			const float HorizSpd = FMath::Max(120.0f, GroundSpeed);
			const float RawVelPitch = FMath::RadiansToDegrees(FMath::Atan2(CMC->Velocity.Z, HorizSpd));
			const float TargetPitch = FMath::Clamp(RawVelPitch + (CMC->Velocity.Z > 40.0f ? 10.0f : 0.0f), -48.0f, AirborneLaunchPitchDeg);
			ApplyMeshRotation(Mesh, TargetPitch, 0.0f, DeltaTime);
		}
		return;
	}

	// 地面斜坡法线对齐
	if (bEnableProceduralAnim)
	{
		UpdateSlopeQuat(Char, CMC, DeltaTime);
	}

	const bool bSuppressJukeAndHop = bIsAttacking || bIsStaggered;
	if (bSuppressJukeAndHop)
	{
		bIsHopping = false;
		bIsJuking = false;
		ActiveJukeBankAlpha = 0.0f;
		UpdateCrawlLoopAudio(World, Char, false, 0.0f, DeltaTime);
		RestoreMeshPose(DeltaTime);
		if (bEnableProceduralAnim && Mesh)
		{
			ApplyMeshRotation(Mesh, 0.0f, 0.0f, DeltaTime);
		}
		return;
	}

	// 地面爬行循环音
	UpdateCrawlLoopAudio(World, Char, GroundSpeed > 90.0f, GroundSpeed, DeltaTime);

	// 1. 零 NavMesh 中断视觉随机微跳（仅改 Mesh->RelativeLocation.Z）
	if (bEnableVisualMicroHop && bHasCachedMeshBase && Mesh)
	{
		if (bIsHopping)
		{
			ActiveHopElapsed += DeltaTime;
			const float Alpha = FMath::Clamp(ActiveHopElapsed / FMath::Max(0.05f, ActiveHopDuration), 0.0f, 1.0f);
			const float ZOffset = FMath::Sin(PI * Alpha) * ActiveHopHeight;
			FVector RelLoc = Mesh->GetRelativeLocation();
			RelLoc.Z = CachedMeshBaseRelLoc.Z + ZOffset;
			Mesh->SetRelativeLocation(RelLoc);
			if (Alpha >= 1.0f)
			{
				bIsHopping = false;
				NextHopCountdown = FMath::FRandRange(FMath::Min(HopIntervalMin, HopIntervalMax), FMath::Max(HopIntervalMin, HopIntervalMax));
			}
		}
		else
		{
			FVector RelLoc = Mesh->GetRelativeLocation();
			if (!FMath::IsNearlyEqual(RelLoc.Z, CachedMeshBaseRelLoc.Z, 0.2f))
			{
				RelLoc.Z = FMath::FInterpTo(RelLoc.Z, CachedMeshBaseRelLoc.Z, DeltaTime, 14.0f);
				Mesh->SetRelativeLocation(RelLoc);
			}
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

	// 2. 半正弦急变向
	ActiveJukeBankAlpha = 0.0f;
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
					const FVector Origin = Char->GetActorLocation();
					FCollisionQueryParams LedgeParams(SCENE_QUERY_STAT(SpiderJukeActiveLedge), false, Char);
					const FVector AheadStart = Origin + Right2D * (90.0f * ActiveJukeSign) + FVector(0.0f, 0.0f, 20.0f);
					const bool bHasFloorAhead = World->LineTraceTestByChannel(
						AheadStart, AheadStart - FVector(0.0f, 0.0f, FMath::Max(60.0f, JukeLedgeProbeDepthCm)), ECC_WorldStatic, LedgeParams);
					if (!bHasFloorAhead)
					{
						bIsJuking = false;
						NextJukeCountdown = 0.7f;
					}
					else
					{
						const float SineVal = FMath::Sin(PI * Alpha);
						ActiveJukeBankAlpha = SineVal * ActiveJukeSign;
						const float SideSpeed = SineVal * JukePeakLateralSpeed * ActiveJukeSign;
						const float MaxSpd = FMath::Max(CrawlSpeed, CMC->MaxWalkSpeed) * 1.18f;
						FVector NewVelXY(CMC->Velocity.X + Right2D.X * SideSpeed * DeltaTime * 6.0f, CMC->Velocity.Y + Right2D.Y * SideSpeed * DeltaTime * 6.0f, 0.0f);
						NewVelXY = NewVelXY.GetClampedToMaxSize(MaxSpd);
						CMC->Velocity.X = NewVelXY.X;
						CMC->Velocity.Y = NewVelXY.Y;
					}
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
				const bool bRightSafe = IsJukeSideSafe(World, Char, Origin, Right2D, 1.0f);
				const bool bLeftSafe = IsJukeSideSafe(World, Char, Origin, Right2D, -1.0f);

				if (!bRightSafe && !bLeftSafe)
				{
					NextJukeCountdown = 0.6f;
				}
				else
				{
					ActiveJukeSign = (bRightSafe && bLeftSafe)
						? (FMath::RandBool() ? 1.0f : -1.0f)
						: (bRightSafe ? 1.0f : -1.0f);
					ActiveJukeDuration = FMath::FRandRange(FMath::Min(JukeDurationMin, JukeDurationMax), FMath::Max(JukeDurationMin, JukeDurationMax));
					ActiveJukeElapsed = 0.0f;
					bIsJuking = true;
				}
			}
		}
	}

	// 2b. 虫群友军分离排斥力（防多只蜘蛛叠成一个胶囊）
	if (SpiderSeparationRadiusCm > 10.0f && SpiderSeparationStrength > 0.0f && GroundSpeed > 60.0f)
	{
		SeparationEvalAccumSec += DeltaTime;
		if (SeparationEvalAccumSec >= SeparationEvalIntervalSec)
		{
			SeparationEvalAccumSec = 0.0f;
			FVector RepelAccum = FVector::ZeroVector;
			const FVector Origin = Char->GetActorLocation();
			for (TActorIterator<ACharacter> It(World); It; ++It)
			{
				ACharacter* Other = *It;
				if (!Other || Other == Char || !Other->FindComponentByClass<USpiderSwarmMovementComponent>())
				{
					continue;
				}
				if (const ADoomBaseCharacter* OtherDoom = Cast<ADoomBaseCharacter>(Other); OtherDoom && OtherDoom->bIsDead)
				{
					continue;
				}
				FVector Away = Origin - Other->GetActorLocation();
				Away.Z = 0.0f;
				const float Dist = Away.Size();
				if (Dist > 1.0f && Dist < SpiderSeparationRadiusCm)
				{
					const float Weight = 1.0f - (Dist / SpiderSeparationRadiusCm);
					RepelAccum += (Away / Dist) * Weight;
				}
			}
			CachedSeparationVel2D = RepelAccum.GetClampedToMaxSize(1.5f) * SpiderSeparationStrength;
		}
		if (!CachedSeparationVel2D.IsNearlyZero(1.0f))
		{
			const float MaxSpd = FMath::Max(CrawlSpeed, CMC->MaxWalkSpeed) * 1.18f;
			FVector NewVelXY(
				CMC->Velocity.X + CachedSeparationVel2D.X * DeltaTime * 5.0f,
				CMC->Velocity.Y + CachedSeparationVel2D.Y * DeltaTime * 5.0f,
				0.0f);
			NewVelXY = NewVelXY.GetClampedToMaxSize(MaxSpd);
			CMC->Velocity.X = NewVelXY.X;
			CMC->Velocity.Y = NewVelXY.Y;
		}
	}

	// 3. 程序化高频爬行摆动（Roll ±12° + Pitch ±5.5° + 呼吸缩放 ±5% + 急变向压倾 ±25°）
	if (bEnableProceduralAnim && Mesh && bHasCachedMeshBase)
	{
		float TargetRollDeg = 0.0f;
		float TargetPitchDeg = 0.0f;
		FVector TargetScale = CachedMeshBaseRelScale;

		if (GroundSpeed > 100.0f)
		{
			const float SpeedAlpha = FMath::Clamp(GroundSpeed / FMath::Max(150.0f, CrawlSpeed), 0.25f, 1.35f);
			CrawlPhaseRad += DeltaTime * CrawlWobbleFreqHz * 2.0f * PI * SpeedAlpha;
			const float Wave1 = FMath::Sin(CrawlPhaseRad);
			const float Wave2 = FMath::Sin(CrawlPhaseRad * 2.0f);

			TargetRollDeg = Wave1 * CrawlRollAmpDeg * FMath::Min(1.0f, SpeedAlpha) + ActiveJukeBankAlpha * JukeBankRollDeg;
			TargetPitchDeg = Wave2 * CrawlPitchAmpDeg * FMath::Min(1.0f, SpeedAlpha);
			const float Breath = Wave2 * CrawlBreathScaleAmp * FMath::Min(1.0f, SpeedAlpha);
			TargetScale = FVector(
				CachedMeshBaseRelScale.X * (1.0f + Breath),
				CachedMeshBaseRelScale.Y * (1.0f + Breath),
				CachedMeshBaseRelScale.Z * (1.0f - Breath * 0.8f));
		}

		ApplyMeshRotation(Mesh, TargetPitchDeg, TargetRollDeg, DeltaTime);
		Mesh->SetRelativeScale3D(FMath::VInterpTo(Mesh->GetRelativeScale3D(), TargetScale, DeltaTime, 14.0f));
	}
}
