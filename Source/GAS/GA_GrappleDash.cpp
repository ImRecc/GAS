// Copyright Epic Games, Inc. All Rights Reserved.

#include "GA_GrappleDash.h"

#include "Abilities/Tasks/AbilityTask_ApplyRootMotionMoveToActorForce.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayEvent.h"
#include "AbilitySystemComponent.h"
#include "CableComponent.h"
#include "Camera/CameraComponent.h"
#include "Camera/CameraShakeBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "Curves/CurveFloat.h"
#include "Curves/CurveVector.h"
#include "DoomBaseCharacter.h"
#include "Engine/World.h"
#include "FPSAnimFunctionLibrary.h"
#include "GASAudioSubsystem.h"
#include "GASHUDWidgets.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/RootMotionSource.h"
#include "GrappleAnchorBase.h"
#include "GrappleAnchorSubsystem.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "TimerManager.h"
#include "UObject/UnrealType.h"

namespace GrappleDashConstants
{
	const FName ParamEmissiveColor(TEXT("EmissiveColor"));
	const FName ParamEmissiveIntensity(TEXT("EmissiveIntensity"));
	const FName GrappleReelLoopKey(TEXT("GrappleReel"));
	constexpr TCHAR DefaultCableMatPath[] = TEXT("/Game/customMaterials/LevelEnv/M_NeonSign_Base.M_NeonSign_Base");
	constexpr TCHAR DefaultSparkVFXPath[] = TEXT("/Game/Core/VFX/NS_DragonBreath_SparkBurst_Small_blue.NS_DragonBreath_SparkBurst_Small_blue");
	constexpr TCHAR DefaultPullShakePath[] = TEXT("/Game/Core/Feedback/cameraShake/CS_DashFOV.CS_DashFOV_C");
	constexpr TCHAR DefaultLatchShakePath[] = TEXT("/Game/Core/Feedback/cameraShake/CS_LandImpact.CS_LandImpact_C");
}

UGA_GrappleDash::UGA_GrappleDash()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;

	FGameplayTagContainer AssetTagContainer;
	const FGameplayTag GrappleTag = FGameplayTag::RequestGameplayTag(FName("Ability.GrappleDash"), false);
	if (GrappleTag.IsValid())
	{
		AssetTagContainer.AddTag(GrappleTag);
	}
	SetAssetTags(AssetTagContainer);

	const FGameplayTag SlideTag = FGameplayTag::RequestGameplayTag(FName("Ability.CrouchSlide"), false);
	const FGameplayTag WallSlideTag = FGameplayTag::RequestGameplayTag(FName("Ability.WallSliding"), false);
	const FGameplayTag DashTag = FGameplayTag::RequestGameplayTag(FName("Ability.Dash"), false);
	if (SlideTag.IsValid())     { CancelAbilitiesWithTag.AddTag(SlideTag); }
	if (WallSlideTag.IsValid()) { CancelAbilitiesWithTag.AddTag(WallSlideTag); }
	if (DashTag.IsValid())      { CancelAbilitiesWithTag.AddTag(DashTag); }

	const FGameplayTag GrapplingStateTag = FGameplayTag::RequestGameplayTag(FName("State.Movement.Grappling"), false);
	if (GrapplingStateTag.IsValid())
	{
		ActivationOwnedTags.AddTag(GrapplingStateTag);
		ActivationBlockedTags.AddTag(GrapplingStateTag);
	}

	const FGameplayTag VaultTag = FGameplayTag::RequestGameplayTag(FName("State.Vaulting"), false);
	const FGameplayTag DeadTag = FGameplayTag::RequestGameplayTag(FName("State.Dead"), false);
	if (VaultTag.IsValid()) { ActivationBlockedTags.AddTag(VaultTag); }
	if (DeadTag.IsValid())  { ActivationBlockedTags.AddTag(DeadTag); }

	LatchSparkVFX = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(GrappleDashConstants::DefaultSparkVFXPath));
	PullCameraShakeClass = TSoftClassPtr<UCameraShakeBase>(FSoftObjectPath(GrappleDashConstants::DefaultPullShakePath));
	LatchCameraShakeClass = TSoftClassPtr<UCameraShakeBase>(FSoftObjectPath(GrappleDashConstants::DefaultLatchShakePath));
}

bool UGA_GrappleDash::CanActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags,
	const FGameplayTagContainer* TargetTags,
	FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags))
	{
		return false;
	}

	const AActor* Avatar = ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr;
	const UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	if (!World || World->GetTimeSeconds() < NextAllowedGrappleTime)
	{
		return false;
	}

	const UGrappleAnchorSubsystem* Subsystem = World->GetSubsystem<UGrappleAnchorSubsystem>();
	return Subsystem && IsValid(Subsystem->GetLockedAnchor());
}

void UGA_GrappleDash::ActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	bHasEndedCleanup = false;
	bGravityModified = false;
	bIsCableTaut = false;

	AActor* Avatar = ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr;
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	ACharacter* Char = Cast<ACharacter>(Avatar);
	UCharacterMovementComponent* CMC = Char ? Char->GetCharacterMovement() : nullptr;
	UGrappleAnchorSubsystem* Subsystem = World ? World->GetSubsystem<UGrappleAnchorSubsystem>() : nullptr;
	AGrappleAnchorBase* TargetAnchor = Subsystem ? Subsystem->GetLockedAnchor() : nullptr;

	if (!World || !Char || !CMC || !IsValid(TargetAnchor))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	ActiveAnchor = TargetAnchor;
	Subsystem->SetActiveGrapplingAnchor(TargetAnchor);
	CachedPullDirHorizontal = ComputeHorizontalPullDir();

	// 监听 Beat 4：牵引中按 Space 触发跳断
	const FGameplayTag JumpCancelTag = FGameplayTag::RequestGameplayTag(FName("Event.Grapple.JumpCancel"), false);
	if (JumpCancelTag.IsValid())
	{
		JumpCancelTask = UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(this, JumpCancelTag, nullptr, true, true);
		if (JumpCancelTask)
		{
			JumpCancelTask->EventReceived.AddDynamic(this, &UGA_GrappleDash::OnJumpCancelEventReceived);
			JumpCancelTask->ReadyForActivation();
		}
	}

	// ---- Beat 1: 咬合微蓄力 ----
	SavedGravityScale = CMC->GravityScale;
	CMC->GravityScale = BiteGravityScale;
	bGravityModified = true;
	if (CMC->Velocity.Z < -40.0f)
	{
		CMC->Velocity.Z = -40.0f;
	}

	if (ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Avatar))
	{
		DoomChar->RequestTargetFOV(BiteFOV, BiteFOVInterpSpeed);
		DoomChar->TriggerProceduralGrappleImpulse(
			FVector(2.2f, 2.8f, -1.5f),
			FRotator(-3.0f, 2.5f, -4.0f),
			BiteCameraRollDeg,
			0.20f);

		if (OptionalGrappleLaunchMontage)
		{
			if (USkeletalMeshComponent* ArmsMesh = DoomChar->GetFirstPersonArmsMeshComponent())
			{
				if (UAnimInstance* AnimInst = ArmsMesh->GetAnimInstance())
				{
					AnimInst->Montage_Play(OptionalGrappleLaunchMontage, 1.0f);
				}
			}
		}
	}

	UGASMainHUDWidget::TriggerVisorImpulseForWorld(World, FVector2D(85.0f, -45.0f), -1.2f);

	if (UGASAudioSubsystem* AudioSub = World->GetSubsystem<UGASAudioSubsystem>())
	{
		AudioSub->PlayGameplaySFX(EGASFeedbackEvent::GrappleFire, Avatar->GetActorLocation(), Avatar);
	}

	EnsureCableComponent(Avatar);
	BiteStartWorldTime = World->GetTimeSeconds();
	UpdateCableVisual();

	World->GetTimerManager().SetTimer(
		CableUpdateTimerHandle,
		this,
		&UGA_GrappleDash::UpdateCableVisual,
		0.016f,
		true);

	World->GetTimerManager().SetTimer(
		BiteTimerHandle,
		this,
		&UGA_GrappleDash::StartPullPhase,
		FMath::Max(0.02f, BiteDurationSec),
		false);
}

void UGA_GrappleDash::StartPullPhase()
{
	const FGameplayAbilityActorInfo* ActorInfo = GetCurrentActorInfo();
	AActor* Avatar = ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr;
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	ACharacter* Char = Cast<ACharacter>(Avatar);
	AGrappleAnchorBase* TargetAnchor = ActiveAnchor.Get();

	if (!World || !Char || !IsValid(TargetAnchor))
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
		return;
	}

	// ---- Beat 2: 咬合瞬间 + 非线性高速弧线牵引 ----
	bIsCableTaut = true;
	CachedPullDirHorizontal = ComputeHorizontalPullDir();
	const FVector AttachLoc = TargetAnchor->GetAttachWorldLocation();
	const FVector PullDir = (AttachLoc - Char->GetActorLocation()).GetSafeNormal();
	const float Dist = FVector::Distance(Char->GetActorLocation(), AttachLoc);

	// 锚点电火花爆发 + 非 Lumen 瞬态冷光闪
	UNiagaraSystem* SparkSys = LatchSparkVFX.LoadSynchronous();
	if (!SparkSys)
	{
		SparkSys = LoadObject<UNiagaraSystem>(nullptr, GrappleDashConstants::DefaultSparkVFXPath);
	}
	if (SparkSys)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, SparkSys, AttachLoc, (-PullDir).Rotation());
	}
	UFPSAnimFunctionLibrary::CFLF_SpawnImpactFlash(this, AttachLoc, -PullDir, CableEmissiveColor, 5500.0f, 420.0f, 0.10f);

	// 3D 金属咬合声 + 托管收绳循环音
	if (UGASAudioSubsystem* AudioSub = World->GetSubsystem<UGASAudioSubsystem>())
	{
		AudioSub->PlaySurfaceFeedback(EGASFeedbackEvent::Impact, EPhysicalSurface::SurfaceType2, AttachLoc, -PullDir, Avatar, 1.15f, 1.25f);
		AudioSub->StartManagedLoop(Avatar, EGASFeedbackEvent::GrappleReelLoop, GrappleDashConstants::GrappleReelLoopKey, false, EPhysicalSurface::SurfaceType_Default, 0.04f, 0.85f);
	}

	// 镜头震动 + 速度线 + FOV 张开 + 手臂回拉冲量
	TriggerCameraShakeSafe(LatchCameraShakeClass, 0.35f);
	TriggerCameraShakeSafe(PullCameraShakeClass, 0.85f);
	TriggerSpeedLinesSafe(SpeedLinesStrength);
	World->GetTimerManager().SetTimer(
		SpeedLinesTimerHandle,
		this,
		&UGA_GrappleDash::PulseSpeedLines,
		FMath::Max(0.03f, SpeedLinesPulseIntervalSec),
		true);

	if (ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Avatar))
	{
		DoomChar->RequestTargetFOV(PullTargetFOV, PullFOVInterpSpeed);
		DoomChar->SetProceduralCameraRollTarget(PullCameraRollDeg, 10.0f);
		DoomChar->TriggerProceduralGrappleImpulse(
			FVector(-2.8f, 1.4f, -1.6f),
			FRotator(2.5f, -1.5f, 2.0f),
			0.0f,
			0.22f);
	}

	EnsureRuntimeCurves();
	UCurveVector* UsePathCurve = PathOffsetCurveOverride ? PathOffsetCurveOverride.Get() : RuntimePathCurve.Get();
	UCurveFloat* UseTimeCurve = TimeMappingCurveOverride ? TimeMappingCurveOverride.Get() : RuntimeTimeCurve.Get();

	const FVector PopVelocity = TargetAnchor->ComputeVaultPopVelocity(
		CachedPullDirHorizontal,
		DefaultPopForwardSpeed,
		DefaultPopUpwardSpeed);
	const float PullDuration = FMath::Clamp(
		Dist / FMath::Max(600.0f, PullSpeedCmPerSec),
		MinPullDurationSec,
		MaxPullDurationSec);

	PullTask = UAbilityTask_ApplyRootMotionMoveToActorForce::ApplyRootMotionMoveToComponentForce(
		this,
		FName(TEXT("GrapplePull")),
		TargetAnchor->GetAttachComponent(),
		FVector::ZeroVector,
		FVector(-EarlyReleaseDistanceCm, 0.0f, EarlyReleaseHeightOffsetCm),
		ERootMotionMoveToActorTargetOffsetType::AlignFromTargetToSource,
		PullDuration,
		nullptr,
		nullptr,
		true,
		MOVE_Falling,
		false,
		UsePathCurve,
		UseTimeCurve,
		ERootMotionFinishVelocityMode::SetVelocity,
		PopVelocity,
		0.0f,
		false,
		ReachedDestinationDistanceCm);

	if (!PullTask)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
		return;
	}

	PullTask->OnFinished.AddDynamic(this, &UGA_GrappleDash::OnPullFinished);
	PullTask->ReadyForActivation();
}

void UGA_GrappleDash::OnPullFinished(bool DestinationReached, bool TimedOut, FVector FinalTargetLocation)
{
	if (bHasEndedCleanup)
	{
		return;
	}

	const FGameplayAbilityActorInfo* ActorInfo = GetCurrentActorInfo();
	AActor* Avatar = ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr;
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;

	// ---- Beat 3: 末端高抛破风与轻盈上扬 ----
	if (World)
	{
		if (UGASAudioSubsystem* AudioSub = World->GetSubsystem<UGASAudioSubsystem>())
		{
			AudioSub->PlayGameplaySFX(EGASFeedbackEvent::GrappleRelease, Avatar->GetActorLocation(), Avatar);
		}
		UGASMainHUDWidget::TriggerVisorImpulseForWorld(World, FVector2D(0.0f, 110.0f), 0.0f);
	}

	if (ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Avatar))
	{
		DoomChar->TriggerProceduralGrappleImpulse(
			FVector(0.8f, 0.0f, 2.2f),
			FRotator(3.5f, 0.0f, 0.0f),
			0.0f,
			0.25f);
	}

	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

void UGA_GrappleDash::OnJumpCancelEventReceived(FGameplayEventData Payload)
{
	if (bHasEndedCleanup)
	{
		return;
	}

	const FGameplayAbilityActorInfo* ActorInfo = GetCurrentActorInfo();
	AActor* Avatar = ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr;
	ACharacter* Char = Cast<ACharacter>(Avatar);
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;

	// ---- Beat 4: 牵引中途按 Space 跳断保留惯性 ----
	if (PullTask)
	{
		PullTask->EndTask();
		PullTask = nullptr;
	}

	if (Char)
	{
		const FVector DirXY = ComputeHorizontalPullDir();
		const FVector CancelVel = DirXY * JumpCancelForwardSpeed + FVector(0.0f, 0.0f, JumpCancelUpwardSpeed);
		Char->LaunchCharacter(CancelVel, true, true);
	}

	if (World)
	{
		if (UGASAudioSubsystem* AudioSub = World->GetSubsystem<UGASAudioSubsystem>())
		{
			AudioSub->PlayGameplaySFX(EGASFeedbackEvent::GrappleRelease, Avatar->GetActorLocation(), Avatar);
		}
		UGASMainHUDWidget::TriggerVisorImpulseForWorld(World, FVector2D(0.0f, 125.0f), 0.0f);
	}

	if (ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Avatar))
	{
		DoomChar->TriggerProceduralGrappleImpulse(
			FVector(0.6f, 0.0f, 2.6f),
			FRotator(4.0f, 0.0f, 0.0f),
			0.0f,
			0.24f);
	}

	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

void UGA_GrappleDash::EndAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicateEndAbility,
	bool bWasCancelled)
{
	if (bHasEndedCleanup)
	{
		Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
		return;
	}
	bHasEndedCleanup = true;

	AActor* Avatar = ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr;
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;

	if (World)
	{
		FTimerManager& TM = World->GetTimerManager();
		TM.ClearTimer(BiteTimerHandle);
		TM.ClearTimer(CableUpdateTimerHandle);
		TM.ClearTimer(SpeedLinesTimerHandle);

		if (UGASAudioSubsystem* AudioSub = World->GetSubsystem<UGASAudioSubsystem>())
		{
			AudioSub->StopManagedLoop(Avatar, GrappleDashConstants::GrappleReelLoopKey, 0.12f);
		}

		if (UGrappleAnchorSubsystem* Subsystem = World->GetSubsystem<UGrappleAnchorSubsystem>())
		{
			Subsystem->SetActiveGrapplingAnchor(nullptr);
		}

		NextAllowedGrappleTime = World->GetTimeSeconds() + static_cast<double>(PostGrappleCooldownSec);
	}

	if (AGrappleAnchorBase* TargetAnchor = ActiveAnchor.Get())
	{
		TargetAnchor->TriggerCooldown();
	}
	ActiveAnchor.Reset();

	if (PullTask)
	{
		PullTask->EndTask();
		PullTask = nullptr;
	}
	if (JumpCancelTask)
	{
		JumpCancelTask->EndTask();
		JumpCancelTask = nullptr;
	}

	if (bGravityModified)
	{
		if (ACharacter* Char = Cast<ACharacter>(Avatar))
		{
			if (UCharacterMovementComponent* CMC = Char->GetCharacterMovement())
			{
				CMC->GravityScale = SavedGravityScale;
			}
		}
		bGravityModified = false;
	}

	if (ActiveCableComp)
	{
		ActiveCableComp->SetVisibility(false);
		ActiveCableComp->SetHiddenInGame(true);
		ActiveCableComp->SetComponentTickEnabled(false);
	}

	if (ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Avatar))
	{
		DoomChar->RequestTargetFOV(RestoreFOV, RestoreFOVInterpSpeed);
		DoomChar->SetProceduralCameraRollTarget(0.0f, 9.0f);
	}

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UGA_GrappleDash::EnsureCableComponent(AActor* Avatar)
{
	if (!Avatar)
	{
		return;
	}

	if (!ActiveCableComp || ActiveCableComp->GetOwner() != Avatar)
	{
		USceneComponent* AttachParent = Avatar->GetRootComponent();
		if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Avatar))
		{
			if (UCameraComponent* FPCam = DoomChar->GetFirstPersonCameraComponent())
			{
				AttachParent = FPCam;
			}
		}

		ActiveCableComp = NewObject<UCableComponent>(Avatar, TEXT("GrappleTetherCable"));
		ActiveCableComp->SetupAttachment(AttachParent);
		ActiveCableComp->SetRelativeLocation(CableStartCameraOffset);
		ActiveCableComp->bAttachStart = true;
		ActiveCableComp->bAttachEnd = false;
		ActiveCableComp->bEnableCollision = false;
		ActiveCableComp->bEnableStiffness = true;
		ActiveCableComp->SetCastShadow(false);
		ActiveCableComp->SetReceivesDecals(false);
		ActiveCableComp->CableWidth = CableWidth;
		ActiveCableComp->NumSegments = CableNumSegments;
		ActiveCableComp->SolverIterations = CableSolverIterations;
		ActiveCableComp->TileMaterial = 2.0f;
		ActiveCableComp->RegisterComponent();

		UMaterialInterface* BaseMat = CableMaterialOverride.LoadSynchronous();
		if (!BaseMat)
		{
			BaseMat = LoadObject<UMaterialInterface>(nullptr, GrappleDashConstants::DefaultCableMatPath);
		}
		if (BaseMat)
		{
			ActiveCableMID = ActiveCableComp->CreateAndSetMaterialInstanceDynamicFromMaterial(0, BaseMat);
		}
	}

	if (ActiveCableMID)
	{
		ActiveCableMID->SetVectorParameterValue(GrappleDashConstants::ParamEmissiveColor, CableEmissiveColor);
		ActiveCableMID->SetScalarParameterValue(GrappleDashConstants::ParamEmissiveIntensity, CableEmissiveIntensity);
	}

	ActiveCableComp->SetRelativeLocation(CableStartCameraOffset);
	ActiveCableComp->CableWidth = CableWidth;
	ActiveCableComp->SetComponentTickEnabled(true);
	ActiveCableComp->SetHiddenInGame(false);
	ActiveCableComp->SetVisibility(true);
}

void UGA_GrappleDash::UpdateCableVisual()
{
	if (!ActiveCableComp || !ActiveAnchor.IsValid())
	{
		return;
	}

	const UWorld* World = ActiveCableComp->GetWorld();
	const FVector StartWorld = ActiveCableComp->GetComponentLocation();
	const FVector TargetWorld = ActiveAnchor->GetAttachWorldLocation();

	float ShootAlpha = 1.0f;
	if (!bIsCableTaut && World)
	{
		const float Elapsed = static_cast<float>(World->GetTimeSeconds() - BiteStartWorldTime);
		ShootAlpha = FMath::Clamp(Elapsed / FMath::Max(0.02f, BiteDurationSec), 0.0f, 1.0f);
	}

	const FVector CurrentEndWorld = FMath::Lerp(StartWorld, TargetWorld, ShootAlpha);
	const float CurrentDist = FVector::Distance(StartWorld, CurrentEndWorld);

	ActiveCableComp->EndLocation = ActiveCableComp->GetComponentTransform().InverseTransformPosition(CurrentEndWorld);
	if (!bIsCableTaut)
	{
		ActiveCableComp->CableLength = FMath::Max(15.0f, CurrentDist * 1.18f);
		ActiveCableComp->CableGravityScale = 0.65f;
	}
	else
	{
		ActiveCableComp->CableLength = FMath::Max(15.0f, CurrentDist * 0.88f);
		ActiveCableComp->CableGravityScale = 0.0f;
	}
}

void UGA_GrappleDash::EnsureRuntimeCurves()
{
	if (!RuntimePathCurve)
	{
		RuntimePathCurve = NewObject<UCurveVector>(this, TEXT("RuntimeGrapplePathCurve"));
		FRichCurve& ZCurve = RuntimePathCurve->FloatCurves[2];
		ZCurve.AddKey(0.0f, 0.0f);
		const FKeyHandle PeakKey = ZCurve.AddKey(0.48f, ArcPeakHeightCm);
		ZCurve.SetKeyInterpMode(PeakKey, RCIM_Cubic);
		ZCurve.SetKeyTangentMode(PeakKey, RCTM_Auto);
		ZCurve.AddKey(1.0f, 0.0f);
	}

	if (!RuntimeTimeCurve)
	{
		RuntimeTimeCurve = NewObject<UCurveFloat>(this, TEXT("RuntimeGrappleTimeCurve"));
		FRichCurve& TCurve = RuntimeTimeCurve->FloatCurve;
		const FKeyHandle K0 = TCurve.AddKey(0.0f, 0.0f);
		const FKeyHandle K1 = TCurve.AddKey(0.14f, 0.07f);
		const FKeyHandle K2 = TCurve.AddKey(0.55f, 0.62f);
		const FKeyHandle K3 = TCurve.AddKey(0.86f, 0.93f);
		const FKeyHandle K4 = TCurve.AddKey(1.0f, 1.0f);
		for (const FKeyHandle K : { K0, K1, K2, K3, K4 })
		{
			TCurve.SetKeyInterpMode(K, RCIM_Cubic);
			TCurve.SetKeyTangentMode(K, RCTM_Auto);
		}
	}
}

FVector UGA_GrappleDash::ComputeHorizontalPullDir() const
{
	const FGameplayAbilityActorInfo* ActorInfo = GetCurrentActorInfo();
	const AActor* Avatar = ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr;
	const AGrappleAnchorBase* TargetAnchor = ActiveAnchor.Get();
	if (Avatar && TargetAnchor)
	{
		FVector Dir = TargetAnchor->GetAttachWorldLocation() - Avatar->GetActorLocation();
		Dir.Z = 0.0f;
		if (Dir.Normalize())
		{
			return Dir;
		}
	}
	return CachedPullDirHorizontal.IsNearlyZero() ? FVector::ForwardVector : CachedPullDirHorizontal;
}

void UGA_GrappleDash::PulseSpeedLines()
{
	TriggerSpeedLinesSafe(SpeedLinesStrength);
}

void UGA_GrappleDash::TriggerCameraShakeSafe(const TSoftClassPtr<UCameraShakeBase>& ShakeSoftClass, float Scale) const
{
	const FGameplayAbilityActorInfo* ActorInfo = GetCurrentActorInfo();
	const APawn* Pawn = ActorInfo ? Cast<APawn>(ActorInfo->AvatarActor.Get()) : nullptr;
	APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (!PC)
	{
		return;
	}

	if (UClass* ShakeClass = ShakeSoftClass.LoadSynchronous())
	{
		PC->ClientStartCameraShake(ShakeClass, Scale);
	}
}

void UGA_GrappleDash::TriggerSpeedLinesSafe(float Strength) const
{
	const FGameplayAbilityActorInfo* ActorInfo = GetCurrentActorInfo();
	const APawn* Pawn = ActorInfo ? Cast<APawn>(ActorInfo->AvatarActor.Get()) : nullptr;
	APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (!PC)
	{
		return;
	}

	if (UFunction* Fn = PC->FindFunction(FName(TEXT("IF_TriggerSpeedLines"))))
	{
		uint8* ParamBuf = static_cast<uint8*>(FMemory_Alloca(Fn->ParmsSize));
		FMemory::Memzero(ParamBuf, Fn->ParmsSize);
		for (TFieldIterator<FProperty> It(Fn); It && (It->PropertyFlags & CPF_Parm); ++It)
		{
			It->InitializeValue_InContainer(ParamBuf);
			if (It->GetFName() == FName(TEXT("Strength")))
			{
				if (const FDoubleProperty* DP = CastField<FDoubleProperty>(*It))
				{
					DP->SetPropertyValue_InContainer(ParamBuf, static_cast<double>(Strength));
				}
				else if (const FFloatProperty* FP = CastField<FFloatProperty>(*It))
				{
					FP->SetPropertyValue_InContainer(ParamBuf, Strength);
				}
			}
		}

		PC->ProcessEvent(Fn, ParamBuf);

		for (TFieldIterator<FProperty> It(Fn); It && (It->PropertyFlags & CPF_Parm); ++It)
		{
			It->DestroyValue_InContainer(ParamBuf);
		}
	}
}
