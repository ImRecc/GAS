// Copyright Epic Games, Inc. All Rights Reserved.

#include "GA_Bot_DroneHarasserFire.h"

#include "AIController.h"
#include "DroneFlightComponent.h"
#include "Engine/World.h"
#include "FPSAnimFunctionLibrary.h"
#include "GASAudioSubsystem.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "TimerManager.h"

UGA_Bot_DroneHarasserFire::UGA_Bot_DroneHarasserFire()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;

	FGameplayTagContainer DefaultAssetTags;
	const FGameplayTag BurstTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.DroneBurst"), false);
	if (BurstTag.IsValid())
	{
		DefaultAssetTags.AddTag(BurstTag);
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
}

AActor* UGA_Bot_DroneHarasserFire::ResolveHostileTarget(AActor* Avatar) const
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
	return UFPSAnimFunctionLibrary::CFLF_FindNearestHostileTarget(Avatar, 3200.0f, true);
}

void UGA_Bot_DroneHarasserFire::ActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	if (!Avatar || !World)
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
	RoundsFired = 0;
	TotalRounds = FMath::RandRange(FMath::Min(MinBurstRounds, MaxBurstRounds), FMath::Max(MinBurstRounds, MaxBurstRounds));

	if (APawn* Pawn = Cast<APawn>(Avatar))
	{
		if (AAIController* AIC = Cast<AAIController>(Pawn->GetController()))
		{
			AIC->SetFocus(Target);
		}
	}

	World->GetTimerManager().SetTimer(
		TelegraphTimerHandle,
		this,
		&UGA_Bot_DroneHarasserFire::OnTelegraphFinished,
		FMath::Max(0.05f, TelegraphSeconds),
		false
	);
}

void UGA_Bot_DroneHarasserFire::OnTelegraphFinished()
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

	FireSingleRound();
	if (IsActive() && RoundsFired < TotalRounds)
	{
		World->GetTimerManager().SetTimer(
			BurstTimerHandle,
			this,
			&UGA_Bot_DroneHarasserFire::FireSingleRound,
			FMath::Max(0.05f, ShotIntervalSeconds),
			true
		);
	}
	else if (IsActive())
	{
		World->GetTimerManager().SetTimer(
			RecoveryTimerHandle,
			this,
			&UGA_Bot_DroneHarasserFire::OnRecoveryFinished,
			FMath::Max(0.05f, RecoverySeconds),
			false
		);
	}
}

void UGA_Bot_DroneHarasserFire::FireSingleRound()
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

	AActor* Target = LockedTarget.Get();
	if (!IsValid(Target))
	{
		Target = ResolveHostileTarget(Avatar);
		LockedTarget = Target;
	}
	if (!IsValid(Target))
	{
		World->GetTimerManager().ClearTimer(BurstTimerHandle);
		OnRecoveryFinished();
		return;
	}

	TSubclassOf<AActor> ProjCls = ProjectileClass;
	if (!ProjCls)
	{
		ProjCls = LoadClass<AActor>(nullptr, TEXT("/Game/bps/gameplayEffect-Ability/equipmentSys/props/projectile/BPA_projectile_GruntPlasma.BPA_projectile_GruntPlasma_C"));
	}
	if (!ProjCls)
	{
		World->GetTimerManager().ClearTimer(BurstTimerHandle);
		K2_EndAbility();
		return;
	}

	const FVector MuzzleLoc = Avatar->GetActorLocation() + Avatar->GetActorForwardVector() * 80.0f - FVector(0.0f, 0.0f, 10.0f);
	const FVector LeadTarget = UFPSAnimFunctionLibrary::CFLF_ComputeLeadAimLocation(MuzzleLoc, Target, ProjectileSpeed, LeadFactor, 0.55f);
	const FVector BaseDir = (LeadTarget - MuzzleLoc).GetSafeNormal();
	const FVector ShotDir = FMath::VRandCone(BaseDir.IsNearlyZero() ? Avatar->GetActorForwardVector() : BaseDir, FMath::DegreesToRadians(SpreadHalfAngleDeg));

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = Avatar;
	SpawnParams.Instigator = Cast<APawn>(Avatar);
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	if (AActor* Proj = World->SpawnActor<AActor>(ProjCls, MuzzleLoc, ShotDir.Rotation(), SpawnParams))
	{
		if (UProjectileMovementComponent* PM = Proj->FindComponentByClass<UProjectileMovementComponent>())
		{
			PM->InitialSpeed = ProjectileSpeed;
			PM->MaxSpeed = ProjectileSpeed;
			PM->Velocity = ShotDir * ProjectileSpeed;
		}
	}

	if (UGASAudioSubsystem* AudioSub = World->GetSubsystem<UGASAudioSubsystem>())
	{
		AudioSub->PlayGameplaySFX(EGASFeedbackEvent::DroneFire, MuzzleLoc, Avatar, 1.05f, FMath::FRandRange(0.98f, 1.12f));
	}

	UFPSAnimFunctionLibrary::CFLF_SpawnImpactFlash(
		Avatar,
		MuzzleLoc,
		ShotDir,
		FLinearColor(1.0f, 0.55f, 0.14f, 1.0f),
		4500.0f,
		260.0f,
		0.05f
	);

	if (UDroneFlightComponent* FlightComp = Avatar->FindComponentByClass<UDroneFlightComponent>())
	{
		FlightComp->AddRecoilKick(-ShotDir, RecoilKickStrength);
	}

	++RoundsFired;
	if (RoundsFired >= TotalRounds)
	{
		World->GetTimerManager().ClearTimer(BurstTimerHandle);
		World->GetTimerManager().SetTimer(
			RecoveryTimerHandle,
			this,
			&UGA_Bot_DroneHarasserFire::OnRecoveryFinished,
			FMath::Max(0.05f, RecoverySeconds),
			false
		);
	}
}

void UGA_Bot_DroneHarasserFire::OnRecoveryFinished()
{
	if (IsActive())
	{
		K2_EndAbility();
	}
}

void UGA_Bot_DroneHarasserFire::EndAbility(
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
			World->GetTimerManager().ClearTimer(TelegraphTimerHandle);
			World->GetTimerManager().ClearTimer(BurstTimerHandle);
			World->GetTimerManager().ClearTimer(RecoveryTimerHandle);
		}
	}
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
