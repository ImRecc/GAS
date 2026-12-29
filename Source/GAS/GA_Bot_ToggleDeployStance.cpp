// Copyright Epic Games, Inc. All Rights Reserved.

#include "GA_Bot_ToggleDeployStance.h"

#include "AIController.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "EnemyAnimBase.h"
#include "EnemyCombatDirector.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"

UGA_Bot_ToggleDeployStance::UGA_Bot_ToggleDeployStance()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;

	FGameplayTagContainer DefaultAssetTags;
	const FGameplayTag ToggleTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Stance.ToggleDeploy"), false);
	if (ToggleTag.IsValid())
	{
		DefaultAssetTags.AddTag(ToggleTag);
	}
	SetAssetTags(DefaultAssetTags);

	const FGameplayTag AttackingTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Attacking"), false);
	if (AttackingTag.IsValid())
	{
		ActivationOwnedTags.AddTag(AttackingTag);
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

void UGA_Bot_ToggleDeployStance::ForceUndeployIfDeployed(AActor* BotActor, float RestoreWalkSpeed)
{
	if (!BotActor)
	{
		return;
	}

	UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(BotActor);
	static const FGameplayTag DeployedTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Stance.Deployed"), false);
	static const FGameplayTag MobileTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Stance.Mobile"), false);

	if (ASC && DeployedTag.IsValid() && ASC->HasMatchingGameplayTag(DeployedTag))
	{
		ASC->RemoveLooseGameplayTag(DeployedTag);
		if (MobileTag.IsValid() && !ASC->HasMatchingGameplayTag(MobileTag))
		{
			ASC->AddLooseGameplayTag(MobileTag);
		}
		if (ACharacter* Char = Cast<ACharacter>(BotActor))
		{
			if (UCharacterMovementComponent* CMC = Char->GetCharacterMovement())
			{
				if (CMC->MaxWalkSpeed < 10.0f)
				{
					CMC->MaxWalkSpeed = FMath::Max(150.0f, RestoreWalkSpeed);
				}
			}
		}
	}
}

void UGA_Bot_ToggleDeployStance::PlayStanceTransitionAnim(AActor* Avatar, bool bEnteringDeployed)
{
	if (!Avatar)
	{
		return;
	}

	const FGameplayTag TagKey = FGameplayTag::RequestGameplayTag(
		bEnteringDeployed ? FName("State.Enemy.Stance.Deployed") : FName("State.Enemy.Stance.Mobile"),
		false
	);

	UAnimSequence* SeqToPlay = nullptr;
	FName SlotName(TEXT("DefaultSlot"));

	if (UEnemyRigDriverComponent* Rig = Avatar->FindComponentByClass<UEnemyRigDriverComponent>())
	{
		if (Rig->AnimProfile)
		{
			SeqToPlay = Rig->AnimProfile->GetActionSequenceFallback(TagKey);
			if (!Rig->AnimProfile->FullBodySlotName.IsNone())
			{
				SlotName = Rig->AnimProfile->FullBodySlotName;
			}
		}
	}

	if (!SeqToPlay)
	{
		const TCHAR* FallbackPath = bEnteringDeployed
			? TEXT("/Game/ParagonGRIMexe/Characters/Heroes/GRIM/Animations/Ability_Deploy_Start.Ability_Deploy_Start")
			: TEXT("/Game/ParagonGRIMexe/Characters/Heroes/GRIM/Animations/Ability_R_Deploy_End.Ability_R_Deploy_End");
		SeqToPlay = LoadObject<UAnimSequence>(nullptr, FallbackPath);
	}

	if (!SeqToPlay)
	{
		return;
	}

	if (ACharacter* Char = Cast<ACharacter>(Avatar))
	{
		if (USkeletalMeshComponent* MeshComp = Char->GetMesh())
		{
			if (UAnimInstance* AnimInst = MeshComp->GetAnimInstance())
			{
				AnimInst->PlaySlotAnimationAsDynamicMontage(SeqToPlay, SlotName, 0.12f, 0.15f, 1.0f);
			}
		}
	}
}

void UGA_Bot_ToggleDeployStance::ActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!Avatar || !World || !ASC)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	static const FGameplayTag DeployedTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Stance.Deployed"), false);
	static const FGameplayTag MobileTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Stance.Mobile"), false);

	const bool bIsCurrentlyDeployed = DeployedTag.IsValid() && ASC->HasMatchingGameplayTag(DeployedTag);

	if (bIsCurrentlyDeployed)
	{
		// 撤架 -> 恢复机动
		if (DeployedTag.IsValid())
		{
			ASC->RemoveLooseGameplayTag(DeployedTag);
		}
		if (MobileTag.IsValid() && !ASC->HasMatchingGameplayTag(MobileTag))
		{
			ASC->AddLooseGameplayTag(MobileTag);
		}
		if (ACharacter* Char = Cast<ACharacter>(Avatar))
		{
			if (UCharacterMovementComponent* CMC = Char->GetCharacterMovement())
			{
				CMC->MaxWalkSpeed = FMath::Max(150.0f, MobileWalkSpeed);
			}
		}
		PlayStanceTransitionAnim(Avatar, false);

		World->GetTimerManager().SetTimer(
			TransitionTimerHandle,
			this,
			&UGA_Bot_ToggleDeployStance::OnTransitionFinished,
			FMath::Max(0.1f, UndeployDurationSeconds),
			false
		);
	}
	else
	{
		// 架设 -> 锁定移动进入炮台态
		if (APawn* Pawn = Cast<APawn>(Avatar))
		{
			if (AAIController* AIC = Cast<AAIController>(Pawn->GetController()))
			{
				AIC->StopMovement();
				if (AActor* Focus = AIC->GetFocusActor())
				{
					const FVector Delta2D(Focus->GetActorLocation().X - Avatar->GetActorLocation().X,
						Focus->GetActorLocation().Y - Avatar->GetActorLocation().Y, 0.0f);
					if (!Delta2D.IsNearlyZero(1.0f))
					{
						Avatar->SetActorRotation(FRotator(0.0f, Delta2D.Rotation().Yaw, 0.0f));
					}
				}
			}
		}
		if (ACharacter* Char = Cast<ACharacter>(Avatar))
		{
			if (UCharacterMovementComponent* CMC = Char->GetCharacterMovement())
			{
				CMC->MaxWalkSpeed = 0.0f;
			}
		}
		if (MobileTag.IsValid())
		{
			ASC->RemoveLooseGameplayTag(MobileTag);
		}
		if (DeployedTag.IsValid() && !ASC->HasMatchingGameplayTag(DeployedTag))
		{
			ASC->AddLooseGameplayTag(DeployedTag);
		}

		PlayStanceTransitionAnim(Avatar, true);

		if (UEnemyCombatDirector* Director = World->GetSubsystem<UEnemyCombatDirector>())
		{
			Director->TryTriggerSquadBark(Avatar, EGASFeedbackEvent::BotBark_FlankOrDeploy, 1.15f);
		}

		World->GetTimerManager().SetTimer(
			TransitionTimerHandle,
			this,
			&UGA_Bot_ToggleDeployStance::OnTransitionFinished,
			FMath::Max(0.1f, DeployDurationSeconds),
			false
		);
	}
}

void UGA_Bot_ToggleDeployStance::OnTransitionFinished()
{
	if (IsActive())
	{
		K2_EndAbility();
	}
}

void UGA_Bot_ToggleDeployStance::EndAbility(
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
			World->GetTimerManager().ClearTimer(TransitionTimerHandle);
		}
		if (bWasCancelled)
		{
			ForceUndeployIfDeployed(Avatar, MobileWalkSpeed);
		}
	}
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
