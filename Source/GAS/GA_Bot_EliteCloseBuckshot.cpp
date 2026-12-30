// Copyright Epic Games, Inc. All Rights Reserved.

#include "GA_Bot_EliteCloseBuckshot.h"

#include "AIController.h"
#include "AbilitySystemComponent.h"
#include "CollisionQueryParams.h"
#include "DoomBaseCharacter.h"
#include "EnemyAnimBase.h"
#include "Engine/World.h"
#include "FPSAnimFunctionLibrary.h"
#include "CombatEventBusSubsystem.h"
#include "GASCoreAssetSettings.h"
#include "GameFramework/Character.h"
#include "NiagaraSystem.h"
#include "TimerManager.h"

UGA_Bot_EliteCloseBuckshot::UGA_Bot_EliteCloseBuckshot()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;

	FGameplayTagContainer DefaultAssetTags;
	const FGameplayTag BuckshotTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.EliteCloseBuckshot"), false);
	if (BuckshotTag.IsValid())
	{
		DefaultAssetTags.AddTag(BuckshotTag);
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

AActor* UGA_Bot_EliteCloseBuckshot::ResolveHostileTarget(AActor* Avatar) const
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
	return UFPSAnimFunctionLibrary::CFLF_FindNearestHostileTarget(Avatar, 600.0f, true);
}

void UGA_Bot_EliteCloseBuckshot::ActivateAbility(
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

	if (APawn* Pawn = Cast<APawn>(Avatar))
	{
		if (AAIController* AIC = Cast<AAIController>(Pawn->GetController()))
		{
			AIC->StopMovement();
			AIC->SetFocus(Target);
		}
	}

	const FVector Delta2D(Target->GetActorLocation().X - Avatar->GetActorLocation().X,
		Target->GetActorLocation().Y - Avatar->GetActorLocation().Y, 0.0f);
	if (!Delta2D.IsNearlyZero(1.0f))
	{
		Avatar->SetActorRotation(FRotator(0.0f, Delta2D.Rotation().Yaw, 0.0f));
	}

	if (UEnemyRigDriverComponent* Rig = Avatar->FindComponentByClass<UEnemyRigDriverComponent>())
	{
		const FGameplayTag BuckshotTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.EliteCloseBuckshot"), false);
		float DummyLen = 0.0f;
		ActiveAbilityMontage = Rig->PlayDriverActionOrSequenceTracked(BuckshotTag, 1.0f, FName("UpperBody"), DummyLen);
	}

	World->GetTimerManager().SetTimer(
		WindupTimerHandle,
		this,
		&UGA_Bot_EliteCloseBuckshot::OnWindupFinished,
		FMath::Max(0.05f, WindupSeconds),
		false
	);
}

void UGA_Bot_EliteCloseBuckshot::OnWindupFinished()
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

	FVector MuzzleLoc = Avatar->GetActorLocation() + Avatar->GetActorForwardVector() * 70.0f + FVector(0.0f, 0.0f, 50.0f);
	if (UEnemyRigDriverComponent* Rig = Avatar->FindComponentByClass<UEnemyRigDriverComponent>())
	{
		FTransform MuzzleTf;
		if (Rig->GetStandardSocketTransform(FName("Socket_Muzzle"), MuzzleTf))
		{
			MuzzleLoc = MuzzleTf.GetLocation();
		}
	}

	const FVector TargetChest = Target->GetActorLocation() + FVector(0.0f, 0.0f, 35.0f);
	const FVector BaseDir = (TargetChest - MuzzleLoc).GetSafeNormal();
	const float HalfConeRad = FMath::DegreesToRadians(SpreadConeHalfAngleDeg);

	FCollisionQueryParams Params(SCENE_QUERY_STAT(EliteCloseBuckshot), false, Avatar);
	Params.AddIgnoredActor(Avatar);

	TMap<AActor*, int32> HitCounts;
	const int32 NumPellets = FMath::Clamp(PelletCount, 1, 24);
	for (int32 i = 0; i < NumPellets; ++i)
	{
		const FVector ShotDir = FMath::VRandCone(BaseDir, HalfConeRad, HalfConeRad * 0.55f);
		const FVector TraceEnd = MuzzleLoc + ShotDir * EffectiveRangeCm;

		FHitResult Hit;
		const bool bHit = World->LineTraceSingleByChannel(Hit, MuzzleLoc, TraceEnd, ECC_Visibility, Params);
		const FVector VisualEnd = bHit ? Hit.ImpactPoint : TraceEnd;

		UFPSAnimFunctionLibrary::CFLF_SpawnTransientBeam(
			this,
			MuzzleLoc,
			VisualEnd,
			0.85f,
			FLinearColor(1.0f, 0.48f, 0.14f, 1.0f),
			14.0f,
			0.06f,
			true
		);

		if (bHit)
		{
			if (AActor* HitActor = Hit.GetActor())
			{
				if (HitActor != Avatar && Cast<APawn>(HitActor) != nullptr)
				{
					HitCounts.FindOrAdd(HitActor) += 1;
				}
			}
		}
	}

	for (const TPair<AActor*, int32>& Pair : HitCounts)
	{
		AActor* Victim = Pair.Key;
		if (!IsValid(Victim))
		{
			continue;
		}
		// 仅伤害敌对目标（玩家阵营）
		if (const APawn* VictimPawn = Cast<APawn>(Victim); VictimPawn && !VictimPawn->IsPlayerControlled())
		{
			continue;
		}

		const float TotalDamage = FMath::Min(MaxDamagePerTarget, Pair.Value * DamagePerPellet);
		UFPSAnimFunctionLibrary::CFLF_ApplyDamageToTarget(Victim, TotalDamage, Avatar);

		if (ACharacter* VictimChar = Cast<ACharacter>(Victim))
		{
			const FVector Dir2D = (VictimChar->GetActorLocation() - Avatar->GetActorLocation()).GetSafeNormal2D();
			const FVector LaunchVel = Dir2D * KnockbackHorizontalSpeed + FVector(0.0f, 0.0f, KnockbackUpZ);
			VictimChar->LaunchCharacter(LaunchVel, false, false);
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
		FLinearColor(1.0f, 0.52f, 0.16f, 1.0f),
		4600.0f,
		340.0f,
		0.055f,
		0.65f
	);

	if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
	{
		EventBus->BroadcastGameplaySFX(EGASFeedbackEvent::WeaponFire_Shotgun, MuzzleLoc, Avatar, 0.92f, FMath::FRandRange(0.86f, 0.96f));
	}

	World->GetTimerManager().SetTimer(
		RecoveryTimerHandle,
		this,
		&UGA_Bot_EliteCloseBuckshot::OnRecoveryFinished,
		FMath::Max(0.05f, RecoverySeconds),
		false
	);
}

void UGA_Bot_EliteCloseBuckshot::OnRecoveryFinished()
{
	if (IsActive())
	{
		K2_EndAbility();
	}
}

void UGA_Bot_EliteCloseBuckshot::EndAbility(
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
