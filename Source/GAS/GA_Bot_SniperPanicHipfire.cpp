// Copyright Epic Games, Inc. All Rights Reserved.

#include "GA_Bot_SniperPanicHipfire.h"

#include "AIController.h"
#include "AbilitySystemComponent.h"
#include "CombatEventBusSubsystem.h"
#include "DoomBaseCharacter.h"
#include "EnemyAnimBase.h"
#include "Engine/World.h"
#include "FPSAnimFunctionLibrary.h"
#include "GASCoreAssetSettings.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "NiagaraSystem.h"
#include "TimerManager.h"

UGA_Bot_SniperPanicHipfire::UGA_Bot_SniperPanicHipfire()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;

	FGameplayTagContainer DefaultAssetTags;
	const FGameplayTag PanicTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.SniperPanicHipfire"), false);
	if (PanicTag.IsValid())
	{
		DefaultAssetTags.AddTag(PanicTag);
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

AActor* UGA_Bot_SniperPanicHipfire::ResolveHostileTarget(AActor* Avatar) const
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
	return UFPSAnimFunctionLibrary::CFLF_FindNearestHostileTarget(Avatar, 900.0f, true);
}

void UGA_Bot_SniperPanicHipfire::ActivateAbility(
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
	ShotsFired = 0;

	if (APawn* Pawn = Cast<APawn>(Avatar))
	{
		if (AAIController* AIC = Cast<AAIController>(Pawn->GetController()))
		{
			AIC->SetFocus(Target);
		}
	}

	if (UEnemyRigDriverComponent* Rig = Avatar->FindComponentByClass<UEnemyRigDriverComponent>())
	{
		Rig->StopSniperGlint();
		const FGameplayTag PanicTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.SniperPanicHipfire"), false);
		float DummyLen = 0.0f;
		ActiveAbilityMontage = Rig->PlayDriverActionOrSequenceTracked(PanicTag, 1.15f, FName("UpperBody"), DummyLen);
	}

	World->GetTimerManager().SetTimer(
		WindupTimerHandle,
		this,
		&UGA_Bot_SniperPanicHipfire::OnWindupFinished,
		FMath::Max(0.05f, WindupSeconds),
		false
	);
}

void UGA_Bot_SniperPanicHipfire::OnWindupFinished()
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

	TickPanicShot();
	if (IsActive() && ShotsFired < TotalShots)
	{
		World->GetTimerManager().SetTimer(
			ShotTimerHandle,
			this,
			&UGA_Bot_SniperPanicHipfire::TickPanicShot,
			FMath::Max(0.05f, ShotIntervalSeconds),
			true
		);
	}
}

void UGA_Bot_SniperPanicHipfire::TickPanicShot()
{
	if (!IsActive())
	{
		return;
	}

	AActor* Avatar = GetAvatarActorFromActorInfo();
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	AActor* Target = LockedTarget.Get();
	if (!Avatar || !World || !IsValid(Target) || UFPSAnimFunctionLibrary::CFLF_IsBotAirborneOrLaunching(Avatar))
	{
		K2_EndAbility();
		return;
	}

	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Avatar))
	{
		if (DoomChar->bIsDead)
		{
			K2_EndAbility();
			return;
		}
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

	UClass* SpawnClass = ProjectileClass.Get();
	if (!SpawnClass)
	{
		if (const UGASCoreAssetSettings* CoreAssets = UGASCoreAssetSettings::Get())
		{
			SpawnClass = CoreAssets->DefaultEnemyPlasmaProjectileClass.LoadSynchronous();
		}
	}
	if (!SpawnClass)
	{
		K2_EndAbility();
		return;
	}

	FVector MuzzleLoc = Avatar->GetActorLocation() + Avatar->GetActorForwardVector() * 70.0f + FVector(0.0f, 0.0f, 52.0f);
	if (UEnemyRigDriverComponent* Rig = Avatar->FindComponentByClass<UEnemyRigDriverComponent>())
	{
		FTransform MuzzleTf;
		if (Rig->GetStandardSocketTransform(FName("Socket_Muzzle"), MuzzleTf))
		{
			MuzzleLoc = MuzzleTf.GetLocation();
		}
	}

	const FVector TargetChest = Target->GetActorLocation() + FVector(0.0f, 0.0f, 35.0f);
	FRotator AimRot = (TargetChest - MuzzleLoc).Rotation();
	AimRot.Yaw += FMath::FRandRange(-SpreadHalfAngleDeg, SpreadHalfAngleDeg);
	AimRot.Pitch += FMath::FRandRange(-SpreadHalfAngleDeg * 0.65f, SpreadHalfAngleDeg * 0.65f);

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.Owner = Avatar;
	Params.Instigator = Cast<APawn>(Avatar);

	if (AActor* Proj = World->SpawnActor<AActor>(SpawnClass, MuzzleLoc, AimRot, Params))
	{
		if (UProjectileMovementComponent* PM = Proj->FindComponentByClass<UProjectileMovementComponent>())
		{
			PM->InitialSpeed = ProjectileSpeed;
			PM->MaxSpeed = ProjectileSpeed;
			PM->Velocity = AimRot.Vector() * ProjectileSpeed;
		}
	}

	UNiagaraSystem* MuzzleVFX = nullptr;
	if (const UGASCoreAssetSettings* CoreAssets = UGASCoreAssetSettings::Get())
	{
		MuzzleVFX = CoreAssets->DefaultMuzzleFlashVFX.LoadSynchronous();
	}
	UFPSAnimFunctionLibrary::CFLF_SpawnMuzzleFlashAndLight(
		this,
		Avatar,
		FName("Socket_Muzzle"),
		MuzzleVFX,
		FLinearColor(0.70f, 0.90f, 1.0f, 1.0f),
		3000.0f,
		240.0f,
		0.045f,
		0.36f
	);

	if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
	{
		EventBus->BroadcastGameplaySFX(EGASFeedbackEvent::BotAutoFire, MuzzleLoc, Avatar, 0.85f, FMath::FRandRange(1.14f, 1.24f));
	}

	++ShotsFired;
	if (ShotsFired >= TotalShots)
	{
		World->GetTimerManager().ClearTimer(ShotTimerHandle);
		World->GetTimerManager().SetTimer(
			RecoveryTimerHandle,
			this,
			&UGA_Bot_SniperPanicHipfire::OnRecoveryFinished,
			FMath::Max(0.05f, RecoverySeconds),
			false
		);
	}
}

void UGA_Bot_SniperPanicHipfire::OnRecoveryFinished()
{
	if (IsActive())
	{
		K2_EndAbility();
	}
}

void UGA_Bot_SniperPanicHipfire::EndAbility(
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
			World->GetTimerManager().ClearTimer(ShotTimerHandle);
			World->GetTimerManager().ClearTimer(RecoveryTimerHandle);
		}
		if (UEnemyRigDriverComponent* Rig = Avatar->FindComponentByClass<UEnemyRigDriverComponent>())
		{
			Rig->StopDriverMontageIfPlaying(ActiveAbilityMontage.Get(), 0.15f);
		}
	}
	ActiveAbilityMontage.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
