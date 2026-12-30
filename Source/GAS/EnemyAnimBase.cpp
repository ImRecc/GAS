// Copyright Epic Games, Inc. All Rights Reserved.

#include "EnemyAnimBase.h"

#include "AIController.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Animation/AimOffsetBlendSpace.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "CombatEventBusSubsystem.h"
#include "CombatJuiceSubsystem.h"
#include "Components/MaterialBillboardComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "DoomBaseCharacter.h"
#include "DroneFlightComponent.h"
#include "EnemyCombatDirector.h"
#include "Engine/CollisionProfile.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GASCoreAssetSettings.h"
#include "TimerManager.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInterface.h"
#include "Retargeter/IKRetargeter.h"

namespace EnemyAnimConstants
{
	constexpr ECollisionChannel WeakspotTraceChannel = ECC_GameTraceChannel2; // Config/DefaultEngine.ini: EnemyWeakspot
}

// ============================================================================
// UEnemyAnimProfileData
// ============================================================================

UAnimMontage* UEnemyAnimProfileData::GetActionMontage(FGameplayTag ActionTag) const
{
	if (!ActionTag.IsValid())
	{
		return nullptr;
	}
	if (const TObjectPtr<UAnimMontage>* Found = ActionMontages.Find(ActionTag))
	{
		return Found->Get();
	}
	return nullptr;
}

UAnimSequence* UEnemyAnimProfileData::GetActionSequenceFallback(FGameplayTag ActionTag) const
{
	if (!ActionTag.IsValid())
	{
		return nullptr;
	}
	if (const TObjectPtr<UAnimSequence>* Found = ActionSequenceFallbacks.Find(ActionTag))
	{
		return Found->Get();
	}
	return nullptr;
}

UAnimMontage* UEnemyAnimProfileData::GetDirectionalHitReact(FGameplayTag StaggerDirTag) const
{
	const FName TagName = StaggerDirTag.GetTagName();
	if (TagName == FName("State.Enemy.Staggered.Back") && HitReactBack)   { return HitReactBack.Get(); }
	if (TagName == FName("State.Enemy.Staggered.Left") && HitReactLeft)   { return HitReactLeft.Get(); }
	if (TagName == FName("State.Enemy.Staggered.Right") && HitReactRight) { return HitReactRight.Get(); }
	if (HitReactFront) { return HitReactFront.Get(); }
	if (HitReactBack)  { return HitReactBack.Get(); }
	if (HitReactLeft)  { return HitReactLeft.Get(); }
	if (HitReactRight) { return HitReactRight.Get(); }
	return nullptr;
}

UAnimSequence* UEnemyAnimProfileData::GetDirectionalLightHitReact(FGameplayTag StaggerDirTag) const
{
	const FName TagName = StaggerDirTag.GetTagName();
	if (TagName == FName("State.Enemy.Staggered.Back") && LightHitReactBack)   { return LightHitReactBack.Get(); }
	if (TagName == FName("State.Enemy.Staggered.Left") && LightHitReactLeft)   { return LightHitReactLeft.Get(); }
	if (TagName == FName("State.Enemy.Staggered.Right") && LightHitReactRight) { return LightHitReactRight.Get(); }
	if (LightHitReactFront) { return LightHitReactFront.Get(); }
	if (LightHitReactBack)  { return LightHitReactBack.Get(); }
	if (LightHitReactLeft)  { return LightHitReactLeft.Get(); }
	if (LightHitReactRight) { return LightHitReactRight.Get(); }
	return nullptr;
}

UAnimMontage* UEnemyAnimProfileData::GetRandomDeathMontage() const
{
	if (DeathMontages.Num() == 0)
	{
		return nullptr;
	}
	const int32 Idx = FMath::RandRange(0, DeathMontages.Num() - 1);
	return DeathMontages[Idx].Get();
}

// ============================================================================
// UEnemyMasterAnimInstance
// ============================================================================

void UEnemyMasterAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

	if (const AActor* OwningActor = GetOwningActor())
	{
		PrevYawDeg = OwningActor->GetActorRotation().Yaw;
		if (!AnimProfile)
		{
			if (const UEnemyRigDriverComponent* RigDriver = OwningActor->FindComponentByClass<UEnemyRigDriverComponent>())
			{
				AnimProfile = RigDriver->AnimProfile;
			}
		}
	}
	PullProfileAssets(false);
}

void UEnemyMasterAnimInstance::PullProfileAssets(bool bCombatStance, bool bDeployedStance, bool bAttacking)
{
	if (!AnimProfile)
	{
		return;
	}

	ActiveLocomotionBS = (bAttacking && AnimProfile->AttackingLocomotionBS)
		? AnimProfile->AttackingLocomotionBS
		: AnimProfile->LocomotionBS;
	if (bDeployedStance && AnimProfile->DeployedIdleAnim)
	{
		ActiveIdleAnim = AnimProfile->DeployedIdleAnim;
	}
	else
	{
		ActiveIdleAnim = (bCombatStance && AnimProfile->CombatIdleAnim) ? AnimProfile->CombatIdleAnim : AnimProfile->IdleAnim;
	}
	ActiveFallLoopAnim = AnimProfile->FallLoopAnim ? AnimProfile->FallLoopAnim : ActiveIdleAnim;
	ActiveLandAnim = AnimProfile->LandAnim ? AnimProfile->LandAnim : ActiveIdleAnim;
	ActiveAimOffsetBS = (bDeployedStance && AnimProfile->DeployedAimOffsetBS) ? AnimProfile->DeployedAimOffsetBS : AnimProfile->AimOffsetBS;
}

void UEnemyMasterAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	AActor* Owner = GetOwningActor();
	if (!Owner)
	{
		return;
	}

	if (!AnimProfile)
	{
		if (const UEnemyRigDriverComponent* RigDriver = Owner->FindComponentByClass<UEnemyRigDriverComponent>())
		{
			if (RigDriver->AnimProfile)
			{
				AnimProfile = RigDriver->AnimProfile;
			}
		}
	}

	CachedVelocity = Owner->GetVelocity();
	CachedActorRotation = Owner->GetActorRotation();

	AActor* FocusActor = nullptr;
	if (const ACharacter* Char = Cast<ACharacter>(Owner))
	{
		if (const UCharacterMovementComponent* CMC = Char->GetCharacterMovement())
		{
			bCachedAirborne = CMC->IsFalling();
		}
		if (const AAIController* AIC = Cast<AAIController>(Char->GetController()))
		{
			FocusActor = AIC->GetFocusActor();
			if (FocusActor)
			{
				const FRotator LookRot = (FocusActor->GetActorLocation() - Char->GetActorLocation()).Rotation();
				const FRotator DeltaRot = (LookRot - CachedActorRotation).GetNormalized();
				CachedAimYaw = FMath::Clamp(DeltaRot.Yaw, -85.0f, 85.0f);
				CachedAimPitch = FMath::Clamp(DeltaRot.Pitch, -55.0f, 55.0f);
			}
			else
			{
				CachedAimYaw = 0.0f;
				CachedAimPitch = 0.0f;
			}
		}
	}

	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Owner))
	{
		bCachedDead = DoomChar->bIsDead;
	}

	if (UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Owner))
	{
		static const FGameplayTag AttackingTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Attacking"), false);
		static const FGameplayTag StaggerTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Staggered"), false);
		static const FGameplayTag DeadTag = FGameplayTag::RequestGameplayTag(FName("State.Dead"), false);
		static const FGameplayTag DeployedTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Stance.Deployed"), false);

		bCachedAttacking = AttackingTag.IsValid() && ASC->HasMatchingGameplayTag(AttackingTag);
		bCachedStaggered = StaggerTag.IsValid() && ASC->HasMatchingGameplayTag(StaggerTag);
		bCachedDeployedStance = DeployedTag.IsValid() && ASC->HasMatchingGameplayTag(DeployedTag);
		if (DeadTag.IsValid() && ASC->HasMatchingGameplayTag(DeadTag))
		{
			bCachedDead = true;
		}
	}
	else
	{
		bCachedDeployedStance = false;
	}

	bCachedCombatStance = (FocusActor != nullptr) || bCachedAttacking;
	bCachedFullBodyCurve = GetCurveValue(FName("FullBody")) > 0.0f;

	if (AnimProfile)
	{
		CachedMoveThreshold = FMath::Max(0.0f, AnimProfile->MoveSpeedThreshold);
		CachedReferenceWalkSpeed = FMath::Max(50.0f, AnimProfile->ReferenceWalkSpeed);
		CachedLocomotionPlayRateScale = FMath::Max(0.1f, AnimProfile->LocomotionPlayRateScale);
		CachedAimOffsetBlendSpeed = FMath::Max(1.0f, AnimProfile->AimOffsetBlendSpeed);
		PullProfileAssets(bCachedCombatStance, bCachedDeployedStance, bCachedAttacking);
		bCachedAllowAimOffset = AnimProfile->bEnableAimOffset && (ActiveAimOffsetBS != nullptr);
	}
	else
	{
		CachedMoveThreshold = 10.0f;
		CachedReferenceWalkSpeed = 500.0f;
		CachedLocomotionPlayRateScale = 1.0f;
		CachedAimOffsetBlendSpeed = 10.0f;
		bCachedAllowAimOffset = false;
	}
}

void UEnemyMasterAnimInstance::NativeThreadSafeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeThreadSafeUpdateAnimation(DeltaSeconds);

	Velocity = CachedVelocity;
	GroundSpeed = Velocity.Size2D();
	VerticalSpeed = Velocity.Z;
	bShouldMove = GroundSpeed > CachedMoveThreshold;
	bIsAirborne = bCachedAirborne;
	bIsCombatStance = bCachedCombatStance;
	bIsDeployedStance = bCachedDeployedStance;
	bIsFullBodyMontage = bCachedFullBodyCurve;
	bIsAttacking = bCachedAttacking;
	bIsStaggered = bCachedStaggered;
	bIsDead = bCachedDead;
	AimYaw = CachedAimYaw;
	AimPitch = CachedAimPitch;

	if (GroundSpeed > 5.0f)
	{
		const FVector LocalVel = CachedActorRotation.UnrotateVector(Velocity);
		DirectionAngleDeg = FMath::RadiansToDegrees(FMath::Atan2(LocalVel.Y, LocalVel.X));
		LastMoveDirectionDeg = DirectionAngleDeg;
		bIsMovingBackward = FMath::Abs(DirectionAngleDeg) > 105.0f;
		if (bShouldMove)
		{
			StopDirectionDeg = DirectionAngleDeg;
		}
		LocomotionPlayRate = FMath::Clamp((GroundSpeed / CachedReferenceWalkSpeed) * CachedLocomotionPlayRateScale, 0.55f, 1.85f);
	}
	else
	{
		// 停步保留上一帧移动方向，消除横移起步/停步时 BS 扫过 0° 错方向
		DirectionAngleDeg = LastMoveDirectionDeg;
		bIsMovingBackward = false;
		LocomotionPlayRate = 1.0f;
	}

	const float SafeDt = FMath::Max(DeltaSeconds, 0.001f);
	const float YawDelta = FMath::FindDeltaAngleDegrees(PrevYawDeg, CachedActorRotation.Yaw);
	PrevYawDeg = CachedActorRotation.Yaw;
	const float InstantYawRate = YawDelta / SafeDt;
	YawDeltaRate = FMath::FInterpTo(YawDeltaRate, InstantYawRate, SafeDt, 8.0f);
	LeanAngleDeg = FMath::Clamp(InstantYawRate * 0.12f, -20.0f, 20.0f);

	bHasAimOffset = bCachedAllowAimOffset;
	const float TargetAimAlpha = (bHasAimOffset && !bIsDead && !bIsStaggered) ? 1.0f : 0.0f;
	AimOffsetAlpha = FMath::FInterpTo(AimOffsetAlpha, TargetAimAlpha, SafeDt, CachedAimOffsetBlendSpeed);
}

// ============================================================================
// UEnemyRigDriverComponent
// ============================================================================

UEnemyRigDriverComponent::UEnemyRigDriverComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UEnemyRigDriverComponent::OnRegister()
{
	Super::OnRegister();
	ApplyConfiguredColorTheme();
}

void UEnemyRigDriverComponent::BeginPlay()
{
	Super::BeginPlay();

	if (bUseMannyRetargetDriver)
	{
		SetupDriverMeshIfNeeded();
	}
	else
	{
		ConfigureTrack1VisualMesh();
	}

	AttachWeakspotColliderIfNeeded();
	ApplyConfiguredColorTheme();
}

void UEnemyRigDriverComponent::ConfigureTrack1VisualMesh()
{
	ACharacter* Char = Cast<ACharacter>(GetOwner());
	if (!Char)
	{
		return;
	}

	if (bEnforceSmoothRotationRate)
	{
		if (UCharacterMovementComponent* CMC = Char->GetCharacterMovement())
		{
			CMC->RotationRate.Yaw = FMath::Max(CMC->RotationRate.Yaw, MinSmoothYawRotationRateDeg);
		}
	}

	USkeletalMeshComponent* VisualMesh = Char->GetMesh();
	if (!VisualMesh || !AnimProfile)
	{
		return;
	}

	// 修订 1（P0）：严禁使用 OnlyTickPoseWhenRendered，否则屏幕外 Montage 冻结会锁死攻击令牌
	VisualMesh->bEnableUpdateRateOptimizations = true;
	VisualMesh->VisibilityBasedAnimTickOption = AnimProfile->bRefreshBonesOffscreenForMontages
		? EVisibilityBasedAnimTickOption::OnlyTickMontagesAndRefreshBonesWhenPlayingMontages
		: EVisibilityBasedAnimTickOption::OnlyTickMontagesWhenNotRendered;

	if (UEnemyMasterAnimInstance* MasterInst = Cast<UEnemyMasterAnimInstance>(VisualMesh->GetAnimInstance()))
	{
		MasterInst->AnimProfile = AnimProfile;
	}
}

void UEnemyRigDriverComponent::SetupDriverMeshIfNeeded()
{
	if (!bUseMannyRetargetDriver || !AnimProfile)
	{
		return;
	}

	AActor* Owner = GetOwner();
	ACharacter* Char = Cast<ACharacter>(Owner);
	if (!Owner || !Char || DriverMeshComp)
	{
		return;
	}

	USkeletalMesh* MannyMesh = AnimProfile->DriverMannyMesh.LoadSynchronous();
	if (!MannyMesh)
	{
		MannyMesh = UGASCoreAssetSettings::Get()->DefaultDriverMannyMesh.LoadSynchronous();
	}
	UClass* MasterAnimClass = AnimProfile->DriverMasterAnimClass.LoadSynchronous();
	if (!MannyMesh)
	{
		return;
	}

	DriverMeshComp = NewObject<USkeletalMeshComponent>(Owner, TEXT("SKM_Manny_Driver"));
	DriverMeshComp->SetupAttachment(Owner->GetRootComponent());
	DriverMeshComp->SetSkeletalMeshAsset(MannyMesh);
	if (USkeletalMeshComponent* VisualMesh = Char->GetMesh())
	{
		DriverMeshComp->SetRelativeLocation(VisualMesh->GetRelativeLocation());
		DriverMeshComp->SetRelativeRotation(VisualMesh->GetRelativeRotation());
	}
	DriverMeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	DriverMeshComp->SetCastShadow(false);
	DriverMeshComp->SetGenerateOverlapEvents(false);
	DriverMeshComp->SetVisibility(false);
	DriverMeshComp->SetHiddenInGame(true);
	DriverMeshComp->VisibilityBasedAnimTickOption = AnimProfile->bRefreshBonesOffscreenForMontages
		? EVisibilityBasedAnimTickOption::OnlyTickMontagesAndRefreshBonesWhenPlayingMontages
		: EVisibilityBasedAnimTickOption::OnlyTickMontagesWhenNotRendered;
	DriverMeshComp->bEnableUpdateRateOptimizations = true;
	if (MasterAnimClass)
	{
		DriverMeshComp->SetAnimInstanceClass(MasterAnimClass);
	}
	DriverMeshComp->RegisterComponent();

	if (UEnemyMasterAnimInstance* MasterInst = Cast<UEnemyMasterAnimInstance>(DriverMeshComp->GetAnimInstance()))
	{
		MasterInst->AnimProfile = AnimProfile;
	}
}

void UEnemyRigDriverComponent::AttachWeakspotColliderIfNeeded()
{
	if (!bAutoAttachWeakspotCollider || !AnimProfile || WeakspotSphereComp)
	{
		return;
	}

	ACharacter* Char = Cast<ACharacter>(GetOwner());
	USkeletalMeshComponent* VisualMesh = Char ? Char->GetMesh() : nullptr;
	if (!VisualMesh || !VisualMesh->GetSkeletalMeshAsset())
	{
		return;
	}

	TArray<FName> Candidates;
	if (!AnimProfile->WeakspotSocketName.IsNone()) { Candidates.Add(AnimProfile->WeakspotSocketName); }
	Candidates.Add(FName("Socket_Weakspot"));
	Candidates.Add(FName("FX_Head"));
	Candidates.Add(FName("weakPoint"));
	Candidates.Add(FName("head"));

	FName AttachSocket = NAME_None;
	if (!FindFirstExistingSocketName(VisualMesh, Candidates, AttachSocket))
	{
		return;
	}

	const float Radius = WeakspotRadiusOverrideCm > 0.0f
		? WeakspotRadiusOverrideCm
		: FMath::Max(6.0f, AnimProfile->WeakspotRadiusCm);

	WeakspotSphereComp = NewObject<USphereComponent>(Char, TEXT("AutoWeakspotSphere"));
	WeakspotSphereComp->InitSphereRadius(Radius);
	WeakspotSphereComp->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	WeakspotSphereComp->SetCollisionResponseToAllChannels(ECR_Ignore);
	WeakspotSphereComp->SetCollisionResponseToChannel(EnemyAnimConstants::WeakspotTraceChannel, ECR_Block);
	WeakspotSphereComp->SetGenerateOverlapEvents(false);
	WeakspotSphereComp->SetHiddenInGame(true);
	WeakspotSphereComp->ComponentTags.Add(FName("Weakspot"));
	WeakspotSphereComp->SetupAttachment(VisualMesh, AttachSocket);
	WeakspotSphereComp->RegisterComponent();
}

void UEnemyRigDriverComponent::SetBotColorTheme(FLinearColor NewArmorTint, float NewTintStrength, FLinearColor NewAccentEmissive)
{
	bOverrideBotColorTheme = true;
	ArmorTintColor = NewArmorTint;
	ArmorTintStrength = FMath::Clamp(NewTintStrength, 0.0f, 1.0f);
	AccentEmissiveColor = NewAccentEmissive;
	ApplyConfiguredColorTheme();
}

void UEnemyRigDriverComponent::ApplyConfiguredColorTheme()
{
	AActor* Owner = GetOwner();
	if (!IsValid(Owner))
	{
		return;
	}

	if (bOverrideBotColorTheme)
	{
		UCombatJuiceSubsystem::ApplyBotColorTheme(Owner, ArmorTintColor, ArmorTintStrength, AccentEmissiveColor);
	}
	else if (AnimProfile)
	{
		UCombatJuiceSubsystem::ApplyBotColorTheme(
			Owner,
			AnimProfile->DefaultArmorTintColor,
			AnimProfile->DefaultArmorTintStrength,
			AnimProfile->DefaultAccentEmissiveColor
		);
	}
}

USkeletalMeshComponent* UEnemyRigDriverComponent::GetAnimationDriverMesh() const
{
	if (DriverMeshComp)
	{
		return DriverMeshComp.Get();
	}
	if (const ACharacter* Char = Cast<ACharacter>(GetOwner()))
	{
		return Char->GetMesh();
	}
	return nullptr;
}

UIKRetargeter* UEnemyRigDriverComponent::GetActiveRetargeter() const
{
	return AnimProfile ? AnimProfile->RetargetAsset.LoadSynchronous() : nullptr;
}

UAnimMontage* UEnemyRigDriverComponent::ResolveActionMontage(FGameplayTag ActionTag) const
{
	if (!AnimProfile || !ActionTag.IsValid())
	{
		return nullptr;
	}

	if (UAnimMontage* Found = AnimProfile->GetActionMontage(ActionTag))
	{
		return Found;
	}

	static const FGameplayTag StaggerRootTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Staggered"), false);
	if (StaggerRootTag.IsValid() && ActionTag.MatchesTag(StaggerRootTag))
	{
		return AnimProfile->GetDirectionalHitReact(ActionTag);
	}

	return nullptr;
}

UAnimMontage* UEnemyRigDriverComponent::GetRandomDeathMontage() const
{
	return AnimProfile ? AnimProfile->GetRandomDeathMontage() : nullptr;
}

float UEnemyRigDriverComponent::PlayDriverMontage(UAnimMontage* Montage, float PlayRate)
{
	if (!Montage)
	{
		return 0.0f;
	}
	if (USkeletalMeshComponent* Driver = GetAnimationDriverMesh())
	{
		if (UAnimInstance* AnimInst = Driver->GetAnimInstance())
		{
			const float Len = AnimInst->Montage_Play(Montage, PlayRate);
			if (Len > 0.0f)
			{
				LastPlayedActionMontage = Montage;
			}
			return Len;
		}
	}
	return 0.0f;
}

float UEnemyRigDriverComponent::PlayDriverActionTag(FGameplayTag ActionTag, float PlayRate)
{
	return PlayDriverMontage(ResolveActionMontage(ActionTag), PlayRate);
}

UAnimMontage* UEnemyRigDriverComponent::PlayDriverActionOrSequenceTracked(FGameplayTag ActionTag, float PlayRate, FName OverrideSlotName, float& OutPlayLength)
{
	OutPlayLength = 0.0f;
	if (!AnimProfile || !ActionTag.IsValid())
	{
		return nullptr;
	}

	USkeletalMeshComponent* Driver = GetAnimationDriverMesh();
	UAnimInstance* AnimInst = Driver ? Driver->GetAnimInstance() : nullptr;
	if (!AnimInst)
	{
		return nullptr;
	}

	UAnimMontage* Montage = ResolveActionMontage(ActionTag);
	bool bMontageMatchesSlot = true;
	if (Montage && !OverrideSlotName.IsNone())
	{
		bMontageMatchesSlot = (Montage->SlotAnimTracks.Num() > 0 && Montage->SlotAnimTracks[0].SlotName == OverrideSlotName);
	}

	if (Montage && bMontageMatchesSlot)
	{
		const float Len = AnimInst->Montage_Play(Montage, PlayRate);
		if (Len > 0.0f)
		{
			OutPlayLength = Len;
			LastPlayedActionMontage = Montage;
			return Montage;
		}
	}

	UAnimSequenceBase* SeqToPlay = AnimProfile->GetActionSequenceFallback(ActionTag);
	if (!SeqToPlay && Montage && Montage->SlotAnimTracks.Num() > 0 && Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Num() > 0)
	{
		SeqToPlay = Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0].GetAnimReference();
	}
	if (!SeqToPlay)
	{
		return nullptr;
	}

	const FName SlotToUse = !OverrideSlotName.IsNone() ? OverrideSlotName : AnimProfile->UpperBodySlotName;
	if (UAnimMontage* DynMontage = AnimInst->PlaySlotAnimationAsDynamicMontage(SeqToPlay, SlotToUse, 0.10f, 0.15f, PlayRate, 1))
	{
		OutPlayLength = DynMontage->GetPlayLength() / FMath::Max(PlayRate, 0.1f);
		LastPlayedActionMontage = DynMontage;
		return DynMontage;
	}
	return nullptr;
}

float UEnemyRigDriverComponent::PlayDriverActionOrSequence(FGameplayTag ActionTag, float PlayRate, FName OverrideSlotName)
{
	float Len = 0.0f;
	PlayDriverActionOrSequenceTracked(ActionTag, PlayRate, OverrideSlotName, Len);
	return Len;
}

void UEnemyRigDriverComponent::StopDriverMontageIfPlaying(UAnimMontage* Montage, float BlendOutTime)
{
	if (!Montage)
	{
		return;
	}
	if (USkeletalMeshComponent* Driver = GetAnimationDriverMesh())
	{
		if (UAnimInstance* AnimInst = Driver->GetAnimInstance())
		{
			if (AnimInst->Montage_IsPlaying(Montage))
			{
				AnimInst->Montage_Stop(FMath::Max(0.0f, BlendOutTime), Montage);
			}
		}
	}
	if (LastPlayedActionMontage.Get() == Montage)
	{
		LastPlayedActionMontage.Reset();
	}
}

bool UEnemyRigDriverComponent::PlayDirectionalLightHitReact(AActor* InstigatorActor, float PlayRate)
{
	if (!AnimProfile)
	{
		return false;
	}

	AActor* Owner = GetOwner();
	UWorld* World = Owner ? Owner->GetWorld() : nullptr;
	if (!Owner || !World)
	{
		return false;
	}

	const double NowTime = World->GetTimeSeconds();
	if ((NowTime - LastLightHitReactWorldTime) < LightHitReactCooldownSec)
	{
		return false;
	}

	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Owner))
	{
		if (DoomChar->bIsDead)
		{
			return false;
		}
	}

	// 若正处于重硬直，交给 GA_Enemy_HitReact 的 DefaultSlot 接管，不叠轻抖动
	if (const UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Owner))
	{
		static const FGameplayTag StaggerTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Staggered"), false);
		if (StaggerTag.IsValid() && ASC->HasMatchingGameplayTag(StaggerTag))
		{
			return false;
		}
	}

	FGameplayTag DirTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Staggered.Front"), false);
	if (IsValid(InstigatorActor))
	{
		const FVector ToInst = (InstigatorActor->GetActorLocation() - Owner->GetActorLocation()).GetSafeNormal2D();
		const float DotFwd = FVector::DotProduct(ToInst, Owner->GetActorForwardVector().GetSafeNormal2D());
		const float DotRight = FVector::DotProduct(ToInst, Owner->GetActorRightVector().GetSafeNormal2D());
		if (FMath::Abs(DotFwd) >= FMath::Abs(DotRight))
		{
			DirTag = FGameplayTag::RequestGameplayTag(
				DotFwd >= 0.0f ? FName("State.Enemy.Staggered.Front") : FName("State.Enemy.Staggered.Back"), false);
		}
		else
		{
			DirTag = FGameplayTag::RequestGameplayTag(
				DotRight >= 0.0f ? FName("State.Enemy.Staggered.Right") : FName("State.Enemy.Staggered.Left"), false);
		}
	}

	UAnimSequence* HitSeq = AnimProfile->GetDirectionalLightHitReact(DirTag);
	if (!HitSeq)
	{
		return false;
	}

	if (USkeletalMeshComponent* Driver = GetAnimationDriverMesh())
	{
		if (UAnimInstance* AnimInst = Driver->GetAnimInstance())
		{
			const FName SlotToUse = AnimProfile->HitReactAdditiveSlotName.IsNone()
				? FName(TEXT("HitReactAdditive"))
				: AnimProfile->HitReactAdditiveSlotName;
			if (AnimInst->PlaySlotAnimationAsDynamicMontage(HitSeq, SlotToUse, 0.05f, 0.14f, PlayRate, 1))
			{
				LastLightHitReactWorldTime = NowTime;
				return true;
			}
		}
	}
	return false;
}

bool UEnemyRigDriverComponent::PrepareUnifiedDeath(AActor* KillerActor, float& OutDestroyDelaySeconds)
{
	if (AActor* Owner = GetOwner())
	{
		if (UDroneFlightComponent* FlightComp = Owner->FindComponentByClass<UDroneFlightComponent>())
		{
			FlightComp->HandleDroneDeathPresentation(KillerActor);
			OutDestroyDelaySeconds = 0.05f;
			return true;
		}
	}

	if (!AnimProfile)
	{
		return false;
	}

	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return false;
	}

	if (WeakspotSphereComp)
	{
		WeakspotSphereComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	StopSniperGlint();

	UAnimMontage* DeathMontage = GetRandomDeathMontage();
	const float MontageLen = DeathMontage ? PlayDriverMontage(DeathMontage, 1.0f) : 0.0f;
	const float DissolveDuration = FMath::Clamp(MontageLen > 0.1f ? MontageLen * 0.88f : 0.90f, 0.65f, 2.2f);

	UMaterialInterface* DissolveMat = AnimProfile->DeathDissolveMaterial.LoadSynchronous();
	if (!DissolveMat)
	{
		DissolveMat = UGASCoreAssetSettings::Get()->DefaultDeathDissolveMaterial.LoadSynchronous();
	}

	if (UWorld* World = Owner->GetWorld())
	{
		if (UCombatJuiceSubsystem* JuiceSub = World->GetSubsystem<UCombatJuiceSubsystem>())
		{
			JuiceSub->ApplyDeathDissolveOverlay(Owner, DissolveMat, DissolveDuration);
		}
	}

	OutDestroyDelaySeconds = MontageLen > 0.1f
		? FMath::Clamp(MontageLen * 0.95f, 0.85f, 2.5f)
		: FMath::Max(0.95f, DissolveDuration + 0.1f);
	return true;
}

bool UEnemyRigDriverComponent::FindFirstExistingSocketName(const USkeletalMeshComponent* VisualMesh, const TArray<FName>& Candidates, FName& OutSocket) const
{
	if (!VisualMesh)
	{
		return false;
	}
	for (const FName& Name : Candidates)
	{
		if (!Name.IsNone() && VisualMesh->DoesSocketExist(Name))
		{
			OutSocket = Name;
			return true;
		}
	}
	return false;
}

bool UEnemyRigDriverComponent::GetStandardSocketTransform(FName SocketName, FTransform& OutTransform) const
{
	const ACharacter* Char = Cast<ACharacter>(GetOwner());
	const USkeletalMeshComponent* VisualMesh = Char ? Char->GetMesh() : nullptr;
	if (!VisualMesh)
	{
		if (const AActor* Owner = GetOwner())
		{
			OutTransform = Owner->GetActorTransform();
			return false;
		}
		OutTransform = FTransform::Identity;
		return false;
	}

	auto TrySocket = [VisualMesh, &OutTransform](FName Name) -> bool
	{
		if (!Name.IsNone() && VisualMesh->DoesSocketExist(Name))
		{
			OutTransform = VisualMesh->GetSocketTransform(Name, RTS_World);
			return true;
		}
		return false;
	};

	if (TrySocket(SocketName))
	{
		return true;
	}

	// 自动兼容 Profile 自定义名、Paragon 原生名与老资产插槽名
	if (SocketName == FName("Socket_Muzzle"))
	{
		if (AnimProfile && TrySocket(AnimProfile->MuzzleSocketName)) { return true; }
		if (TrySocket(FName("Muzzle_01")) || TrySocket(FName("Muzzle")) || TrySocket(FName("Muzzle_03"))
			|| TrySocket(FName("Muzzle_Socket")) || TrySocket(FName("hand_rSocket")))
		{
			return true;
		}
	}
	else if (SocketName == FName("Socket_Weakspot"))
	{
		if (AnimProfile && TrySocket(AnimProfile->WeakspotSocketName)) { return true; }
		if (TrySocket(FName("FX_Head")) || TrySocket(FName("weakPoint")) || TrySocket(FName("head")))
		{
			return true;
		}
	}
	else if (SocketName == FName("Socket_CoreVFX"))
	{
		if (AnimProfile && TrySocket(AnimProfile->CoreVFXSocketName)) { return true; }
		if (TrySocket(FName("Chest")) || TrySocket(FName("Impact"))
			|| TrySocket(FName("spine_03")) || TrySocket(FName("spine_02"))
			|| TrySocket(FName("spine_01")) || TrySocket(FName("pelvis")))
		{
			return true;
		}
	}

	OutTransform = VisualMesh->GetComponentTransform();
	return false;
}

void UEnemyRigDriverComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopSniperGlint();
	Super::EndPlay(EndPlayReason);
}

void UEnemyRigDriverComponent::EnsureSniperGlintComponent()
{
	if (IsValid(SniperGlintComp))
	{
		return;
	}

	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	ACharacter* Char = Cast<ACharacter>(Owner);
	USkeletalMeshComponent* VisualMesh = Char ? Char->GetMesh() : nullptr;
	USceneComponent* AttachParent = VisualMesh ? static_cast<USceneComponent*>(VisualMesh) : Owner->GetRootComponent();
	if (!AttachParent)
	{
		return;
	}

	SniperGlintComp = NewObject<UMaterialBillboardComponent>(Owner, TEXT("BF4_SniperGlintBillboard"));
	if (!SniperGlintComp)
	{
		return;
	}

	SniperGlintComp->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	SniperGlintComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SniperGlintComp->SetCastShadow(false);
	SniperGlintComp->SetReceivesDecals(false);
	SniperGlintComp->bVisibleInReflectionCaptures = false;
	SniperGlintComp->SetHiddenInGame(true);
	SniperGlintComp->SetVisibility(false);

	FName AttachSocket = NAME_None;
	if (VisualMesh)
	{
		TArray<FName> Candidates;
		if (AnimProfile && !AnimProfile->MuzzleSocketName.IsNone())
		{
			Candidates.Add(AnimProfile->MuzzleSocketName);
		}
		Candidates.Append({ FName("Socket_Muzzle"), FName("Muzzle_01"), FName("Muzzle"), FName("Muzzle_03"), FName("hand_rSocket"), FName("FX_Head"), FName("head") });
		FindFirstExistingSocketName(VisualMesh, Candidates, AttachSocket);
	}

	SniperGlintComp->SetupAttachment(AttachParent, AttachSocket);
	SniperGlintComp->RegisterComponent();
	if (AttachSocket.IsNone())
	{
		SniperGlintComp->SetRelativeLocation(FVector(40.0f, 0.0f, 65.0f));
	}

	if (UMaterialInterface* GlintMat = UGASCoreAssetSettings::Get()->DefaultSniperGlintMaterial.LoadSynchronous())
	{
		SniperGlintComp->AddElement(GlintMat, nullptr, false, GlintInitialSizeCm, GlintInitialSizeCm, nullptr);
	}
}

void UEnemyRigDriverComponent::SetSniperGlintBillboardSize(float SizeCm)
{
	if (!IsValid(SniperGlintComp) || SniperGlintComp->Elements.Num() == 0)
	{
		return;
	}
	const float Clamped = FMath::Max(4.0f, SizeCm);
	SniperGlintComp->Elements[0].BaseSizeX = Clamped;
	SniperGlintComp->Elements[0].BaseSizeY = Clamped;
	SniperGlintComp->MarkRenderStateDirty();
}

void UEnemyRigDriverComponent::StartSniperGlint(float InitialSizeCm, float MaxSizeCm, float RampDurationSec)
{
	AActor* Owner = GetOwner();
	UWorld* World = Owner ? Owner->GetWorld() : nullptr;
	if (!Owner || !World)
	{
		return;
	}

	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Owner))
	{
		if (DoomChar->bIsDead)
		{
			StopSniperGlint();
			return;
		}
	}

	if (const UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Owner))
	{
		static const FGameplayTag StaggerTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Staggered"), false);
		if (StaggerTag.IsValid() && ASC->HasMatchingGameplayTag(StaggerTag))
		{
			StopSniperGlint();
			return;
		}
	}

	EnsureSniperGlintComponent();
	if (!IsValid(SniperGlintComp))
	{
		return;
	}

	GlintInitialSizeCm = FMath::Max(6.0f, InitialSizeCm);
	GlintMaxSizeCm = FMath::Max(GlintInitialSizeCm, MaxSizeCm);
	GlintRampDurationSec = FMath::Max(0.08f, RampDurationSec);
	GlintElapsedSec = 0.0f;
	bSniperGlintActive = true;

	SetSniperGlintBillboardSize(GlintInitialSizeCm);
	SniperGlintComp->SetHiddenInGame(false);
	SniperGlintComp->SetVisibility(true);

	if (UEnemyCombatDirector* Director = World->GetSubsystem<UEnemyCombatDirector>())
	{
		Director->TryTriggerSquadBark(Owner, EGASFeedbackEvent::BotBark_SniperLock, 1.15f);
	}

	World->GetTimerManager().SetTimer(
		GlintTickTimerHandle,
		this,
		&UEnemyRigDriverComponent::TickSniperGlint,
		0.03f,
		true
	);
}

void UEnemyRigDriverComponent::TickSniperGlint()
{
	AActor* Owner = GetOwner();
	if (!bSniperGlintActive || !Owner || !IsValid(SniperGlintComp))
	{
		StopSniperGlint();
		return;
	}

	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Owner))
	{
		if (DoomChar->bIsDead)
		{
			StopSniperGlint();
			return;
		}
	}

	if (const UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Owner))
	{
		static const FGameplayTag StaggerTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Staggered"), false);
		if (StaggerTag.IsValid() && ASC->HasMatchingGameplayTag(StaggerTag))
		{
			StopSniperGlint();
			return;
		}
	}

	GlintElapsedSec += 0.03f;
	const float Alpha = FMath::Clamp(GlintElapsedSec / GlintRampDurationSec, 0.0f, 1.0f);
	const float Eased = Alpha * Alpha;
	SetSniperGlintBillboardSize(FMath::Lerp(GlintInitialSizeCm, GlintMaxSizeCm, Eased));
}

void UEnemyRigDriverComponent::TriggerSniperGlintFlash(float FlashSizeCm, bool bPlayLockAudio)
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	EnsureSniperGlintComponent();
	if (IsValid(SniperGlintComp))
	{
		SniperGlintComp->SetHiddenInGame(false);
		SniperGlintComp->SetVisibility(true);
		SetSniperGlintBillboardSize(FlashSizeCm);
	}
	bSniperGlintActive = true;

	if (bPlayLockAudio)
	{
		if (UCombatEventBusSubsystem* EventBus = Owner->GetWorld() ? Owner->GetWorld()->GetSubsystem<UCombatEventBusSubsystem>() : nullptr)
		{
			FTransform MuzzleTf;
			GetStandardSocketTransform(FName("Socket_Muzzle"), MuzzleTf);
			EventBus->BroadcastGameplaySFX(EGASFeedbackEvent::SniperLockWarning, MuzzleTf.GetLocation(), Owner, 1.05f, 1.0f);
			EventBus->BroadcastThreatPriorityDuck(0.70f, 0.38f, 0.55f);
		}
	}
}

void UEnemyRigDriverComponent::StopSniperGlint()
{
	if (AActor* Owner = GetOwner())
	{
		if (UWorld* World = Owner->GetWorld())
		{
			World->GetTimerManager().ClearTimer(GlintTickTimerHandle);
		}
	}
	bSniperGlintActive = false;
	if (IsValid(SniperGlintComp))
	{
		SniperGlintComp->SetVisibility(false);
		SniperGlintComp->SetHiddenInGame(true);
	}
}
