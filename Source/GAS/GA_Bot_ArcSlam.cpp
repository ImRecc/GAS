// Copyright Epic Games, Inc. All Rights Reserved.

#include "GA_Bot_ArcSlam.h"

#include "AIController.h"
#include "AbilitySystemComponent.h"
#include "Components/CapsuleComponent.h"
#include "DoomBaseCharacter.h"
#include "DrawDebugHelpers.h"
#include "EnemyAnimBase.h"
#include "Engine/World.h"
#include "FPSAnimFunctionLibrary.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"

UGA_Bot_ArcSlam::UGA_Bot_ArcSlam()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;

	FGameplayTagContainer DefaultAssetTags;
	const FGameplayTag SlamTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.EliteDashSlam"), false);
	if (SlamTag.IsValid())
	{
		DefaultAssetTags.AddTag(SlamTag);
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

	FollowupAbilityTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.EliteFollowupUppercut"), false);
}

AActor* UGA_Bot_ArcSlam::ResolveHostileTarget(AActor* Avatar) const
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

	return UFPSAnimFunctionLibrary::CFLF_FindNearestHostileTarget(Avatar, 2500.0f, false);
}

void UGA_Bot_ArcSlam::ActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	if (!Avatar || !World || UFPSAnimFunctionLibrary::CFLF_IsBotAirborneOrLaunching(Avatar))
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

	// 面对目标
	const FVector Delta2D(Target->GetActorLocation().X - Avatar->GetActorLocation().X,
		Target->GetActorLocation().Y - Avatar->GetActorLocation().Y, 0.0f);
	if (!Delta2D.IsNearlyZero(1.0f))
	{
		Avatar->SetActorRotation(FRotator(0.0f, Delta2D.Rotation().Yaw, 0.0f));
	}

	if (UEnemyRigDriverComponent* RigDriver = Avatar->FindComponentByClass<UEnemyRigDriverComponent>())
	{
		float DummyLen = 0.0f;
		ActiveAbilityMontage = RigDriver->PlayDriverActionOrSequenceTracked(
			FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.EliteDashSlam"), false),
			1.0f,
			NAME_None,
			DummyLen
		);
	}

	if (bDrawDebug)
	{
		DrawDebugSphere(World, Avatar->GetActorLocation() + FVector(0.0f, 0.0f, 80.0f), 62.0f, 10, FColor::Orange, false, WindupSeconds, 0, 3.0f);
	}

	World->GetTimerManager().SetTimer(
		WindupTimerHandle,
		this,
		&UGA_Bot_ArcSlam::OnWindupFinished,
		FMath::Max(0.05f, WindupSeconds),
		false
	);
}

void UGA_Bot_ArcSlam::OnWindupFinished()
{
	if (!IsActive())
	{
		return;
	}

	ACharacter* AvatarChar = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	UWorld* World = AvatarChar ? AvatarChar->GetWorld() : nullptr;
	if (!AvatarChar || !World)
	{
		K2_EndAbility();
		return;
	}

	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(AvatarChar); DoomChar && DoomChar->bIsDead)
	{
		K2_EndAbility();
		return;
	}
	if (const UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		static const FGameplayTag StaggerTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Staggered"), false);
		if (StaggerTag.IsValid() && ASC->HasMatchingGameplayTag(StaggerTag))
		{
			K2_EndAbility();
			return;
		}
	}

	AActor* Target = LockedTarget.Get();
	if (!IsValid(Target))
	{
		Target = ResolveHostileTarget(AvatarChar);
		LockedTarget = Target;
	}
	if (!IsValid(Target))
	{
		K2_EndAbility();
		return;
	}

	const float CapsuleHalfH = AvatarChar->GetCapsuleComponent()
		? AvatarChar->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()
		: 88.0f;

	// 带提前量的落点计算 + 向下实体表面吸附（防止目标贴在屋檐边缘时把落点预测到悬崖外）
	const FVector TargetVel2D(Target->GetVelocity().X, Target->GetVelocity().Y, 0.0f);
	const FVector PredictedLoc = Target->GetActorLocation() + TargetVel2D * LeadPredictionSeconds;

	FCollisionQueryParams GroundParams(TEXT("ArcSlamGroundSnap"), false, AvatarChar);
	GroundParams.AddIgnoredActor(AvatarChar);
	GroundParams.AddIgnoredActor(Target);

	FVector LandingPoint = Target->GetActorLocation();
	FHitResult GroundHit;
	if (World->LineTraceSingleByChannel(GroundHit, PredictedLoc + FVector(0, 0, 60.0f), PredictedLoc - FVector(0, 0, 360.0f), ECC_Visibility, GroundParams)
		&& GroundHit.ImpactNormal.Z > 0.65f)
	{
		LandingPoint = GroundHit.ImpactPoint + FVector(0.0f, 0.0f, CapsuleHalfH);
	}
	else if (World->LineTraceSingleByChannel(GroundHit, Target->GetActorLocation() + FVector(0, 0, 60.0f), Target->GetActorLocation() - FVector(0, 0, 360.0f), ECC_Visibility, GroundParams)
		&& GroundHit.ImpactNormal.Z > 0.65f)
	{
		LandingPoint = GroundHit.ImpactPoint + FVector(0.0f, 0.0f, CapsuleHalfH);
	}

	FVector LaunchVel = FVector::ZeroVector;
	float FlightTime = 0.0f;
	UFPSAnimFunctionLibrary::CFLF_LaunchCharacterArcToLocation(
		AvatarChar,
		LandingPoint,
		MinArcClearanceCm,
		MaxLaunchSpeed,
		true,
		bDrawDebug,
		LaunchVel,
		FlightTime
	);

	FlightElapsedSeconds = 0.0f;
	MaxFlightWaitSeconds = FMath::Clamp(FlightTime + 0.12f, 0.25f, 1.85f);

	World->GetTimerManager().SetTimer(
		ImpactCheckTimerHandle,
		this,
		&UGA_Bot_ArcSlam::TickImpactCheck,
		0.04f,
		true
	);
}

void UGA_Bot_ArcSlam::TickImpactCheck()
{
	if (!IsActive())
	{
		return;
	}

	ACharacter* AvatarChar = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	UWorld* World = AvatarChar ? AvatarChar->GetWorld() : nullptr;
	if (!AvatarChar || !World)
	{
		K2_EndAbility();
		return;
	}

	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(AvatarChar); DoomChar && DoomChar->bIsDead)
	{
		K2_EndAbility();
		return;
	}
	if (const UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		static const FGameplayTag StaggerTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Staggered"), false);
		if (StaggerTag.IsValid() && ASC->HasMatchingGameplayTag(StaggerTag))
		{
			K2_EndAbility();
			return;
		}
	}

	FlightElapsedSeconds += 0.04f;

	const UCharacterMovementComponent* CMC = AvatarChar->GetCharacterMovement();
	const bool bLanded = !CMC || !CMC->IsFalling();
	if ((FlightElapsedSeconds >= 0.15f && bLanded) || FlightElapsedSeconds >= MaxFlightWaitSeconds)
	{
		World->GetTimerManager().ClearTimer(ImpactCheckTimerHandle);
		OnSlamImpact();
	}
}

void UGA_Bot_ArcSlam::OnSlamImpact()
{
	if (!IsActive())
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
	if (const UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		static const FGameplayTag StaggerTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Staggered"), false);
		if (StaggerTag.IsValid() && ASC->HasMatchingGameplayTag(StaggerTag))
		{
			K2_EndAbility();
			return;
		}
	}

	if (ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Avatar))
	{
		DoomChar->RestoreBallisticMovementParams();
	}

	const FVector SlamCenter = Avatar->GetActorLocation() - FVector(0.0f, 0.0f, 40.0f);
	UFPSAnimFunctionLibrary::CFLF_SphereDamageHostiles(Avatar, SlamCenter, SlamRadius, SlamDamage, bDrawDebug);

	// 残血近身变招检查：先结束本技能释放 State.Enemy.Attacking，再尝试触发二段上挑
	AActor* Target = LockedTarget.Get();
	if (!IsValid(Target))
	{
		Target = ResolveHostileTarget(Avatar);
	}

	if (FollowupAbilityTag.IsValid() && IsValid(Target))
	{
		const FEnemyCombatInfo Info = UFPSAnimFunctionLibrary::CFLF_GetEnemyCombatInfo(Avatar, Target);
		if (Info.SelfHealthPercent <= FollowupHealthThreshold && Info.Distance2D <= FollowupMaxDistance2D)
		{
			if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
			{
				FGameplayTagContainer FollowupTags;
				FollowupTags.AddTag(FollowupAbilityTag);
				K2_EndAbility();
				ASC->TryActivateAbilitiesByTag(FollowupTags);
				return;
			}
		}
	}

	World->GetTimerManager().SetTimer(
		RecoveryTimerHandle,
		this,
		&UGA_Bot_ArcSlam::OnRecoveryFinished,
		FMath::Max(0.05f, RecoverySeconds),
		false
	);
}

void UGA_Bot_ArcSlam::OnRecoveryFinished()
{
	if (IsActive())
	{
		K2_EndAbility();
	}
}

void UGA_Bot_ArcSlam::EndAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicateEndAbility,
	bool bWasCancelled)
{
	if (AActor* Avatar = GetAvatarActorFromActorInfo())
	{
		if (UWorld* World = Avatar->GetWorld())
		{
			World->GetTimerManager().ClearTimer(WindupTimerHandle);
			World->GetTimerManager().ClearTimer(ImpactCheckTimerHandle);
			World->GetTimerManager().ClearTimer(RecoveryTimerHandle);
		}
		if (UEnemyRigDriverComponent* RigDriver = Avatar->FindComponentByClass<UEnemyRigDriverComponent>())
		{
			RigDriver->StopDriverMontageIfPlaying(ActiveAbilityMontage.Get(), 0.15f);
		}
		if (ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Avatar))
		{
			DoomChar->RestoreBallisticMovementParams();
		}
	}
	ActiveAbilityMontage.Reset();

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
