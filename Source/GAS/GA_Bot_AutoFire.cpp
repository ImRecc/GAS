// Copyright Epic Games, Inc. All Rights Reserved.

#include "GA_Bot_AutoFire.h"

#include "AIController.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "CombatEventBusSubsystem.h"
#include "DoomBaseCharacter.h"
#include "EnemyAnimBase.h"
#include "Engine/World.h"
#include "FPSAnimFunctionLibrary.h"
#include "GASCoreAssetSettings.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "NiagaraSystem.h"
#include "TimerManager.h"

UGA_Bot_AutoFire::UGA_Bot_AutoFire()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;

	FGameplayTagContainer DefaultAssetTags;
	const FGameplayTag AutoFireTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.AutoFire"), false);
	if (AutoFireTag.IsValid())
	{
		DefaultAssetTags.AddTag(AutoFireTag);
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

AActor* UGA_Bot_AutoFire::ResolveHostileTarget(AActor* Avatar) const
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
	return UFPSAnimFunctionLibrary::CFLF_FindNearestHostileTarget(Avatar, 4200.0f, true);
}

void UGA_Bot_AutoFire::ActivateAbility(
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
			AIC->SetFocus(Target);
			if (bEnableStrafeDuringFire)
			{
				UFPSAnimFunctionLibrary::CFLF_StepTokenGuardStrafe(AIC, Target, 240.0f, 0.4f, true);
			}
		}
	}

	if (ACharacter* Char = Cast<ACharacter>(Avatar))
	{
		if (UCharacterMovementComponent* CMC = Char->GetCharacterMovement())
		{
			bool bIsDeployed = false;
			if (const UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
			{
				static const FGameplayTag DeployedTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Stance.Deployed"), false);
				bIsDeployed = DeployedTag.IsValid() && ASC->HasMatchingGameplayTag(DeployedTag);
			}
			// 绝不把 Deployed 的 0 速缓存成基准移速，防止撤架后被 AutoFire 结束回写永久定身！
			if (!bIsDeployed && CMC->MaxWalkSpeed >= 50.0f)
			{
				OriginalMaxWalkSpeed = CMC->MaxWalkSpeed;
				bSavedWalkSpeed = true;
				CMC->MaxWalkSpeed = FMath::Max(120.0f, OriginalMaxWalkSpeed * StrafeSpeedScale);
			}
			else
			{
				bSavedWalkSpeed = false;
			}
		}
	}

	if (UEnemyRigDriverComponent* Rig = Avatar->FindComponentByClass<UEnemyRigDriverComponent>())
	{
		const FGameplayTag AutoTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.AutoFire"), false);
		const FGameplayTag BurstTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.EliteBurstPlasma"), false);
		const FGameplayTag ShootTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.shoot"), false);
		float PlayLen = 0.0f;
		UAnimMontage* Played = Rig->PlayDriverActionOrSequenceTracked(AutoTag, 1.0f, FName("UpperBody"), PlayLen);
		if (!Played || PlayLen <= 0.01f)
		{
			Played = Rig->PlayDriverActionOrSequenceTracked(BurstTag, 1.0f, FName("UpperBody"), PlayLen);
		}
		if (!Played || PlayLen <= 0.01f)
		{
			Played = Rig->PlayDriverActionOrSequenceTracked(ShootTag, 1.0f, FName("UpperBody"), PlayLen);
		}
		ActiveAbilityMontage = Played;
	}

	World->GetTimerManager().SetTimer(
		WindupTimerHandle,
		this,
		&UGA_Bot_AutoFire::OnWindupFinished,
		FMath::Max(0.05f, WindupSeconds),
		false
	);
}

void UGA_Bot_AutoFire::OnWindupFinished()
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

	const float BurstDur = FMath::FRandRange(FMath::Min(MinBurstDuration, MaxBurstDuration), FMath::Max(MinBurstDuration, MaxBurstDuration));
	TotalShotsToFire = FMath::Clamp(FMath::RoundToInt(BurstDur / FMath::Max(0.05f, FireIntervalSeconds)), 6, 16);
	ShotsFired = 0;

	TickAutoFireShot();
	if (IsActive() && ShotsFired < TotalShotsToFire)
	{
		World->GetTimerManager().SetTimer(
			FireLoopTimerHandle,
			this,
			&UGA_Bot_AutoFire::TickAutoFireShot,
			FMath::Max(0.05f, FireIntervalSeconds),
			true
		);
	}
}

void UGA_Bot_AutoFire::TickAutoFireShot()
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

	FVector MuzzleLoc = Avatar->GetActorLocation() + Avatar->GetActorForwardVector() * 75.0f + FVector(0.0f, 0.0f, 50.0f);
	if (UEnemyRigDriverComponent* Rig = Avatar->FindComponentByClass<UEnemyRigDriverComponent>())
	{
		FTransform MuzzleTf;
		if (Rig->GetStandardSocketTransform(FName("Socket_Muzzle"), MuzzleTf))
		{
			MuzzleLoc = MuzzleTf.GetLocation();
		}
	}

	const FVector LeadLoc = UFPSAnimFunctionLibrary::CFLF_ComputeLeadAimLocation(MuzzleLoc, Target, ProjectileSpeed, LeadFactor, MaxLeadTimeSec);
	FRotator AimRot = (LeadLoc - MuzzleLoc).Rotation();
	if (ShotsFired < WarningShotsCount)
	{
		AimRot.Yaw += (ShotsFired % 2 == 0 ? 1.0f : -1.0f) * WarningOffsetYawDeg;
	}
	else
	{
		AimRot.Yaw += FMath::FRandRange(-SpreadHalfAngleDeg, SpreadHalfAngleDeg);
		AimRot.Pitch += FMath::FRandRange(-SpreadHalfAngleDeg * 0.6f, SpreadHalfAngleDeg * 0.6f);
	}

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
		FLinearColor(1.0f, 0.65f, 0.22f, 1.0f),
		3200.0f,
		260.0f,
		0.05f,
		0.38f
	);

	if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
	{
		EventBus->BroadcastGameplaySFX(EGASFeedbackEvent::BotAutoFire, MuzzleLoc, Avatar, 0.88f, FMath::FRandRange(0.94f, 1.08f));
	}

	++ShotsFired;

	if (ShotsFired % 3 == 0 && bEnableStrafeDuringFire)
	{
		if (UEnemyRigDriverComponent* Rig = Avatar->FindComponentByClass<UEnemyRigDriverComponent>())
		{
			const FGameplayTag BurstTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.EliteBurstPlasma"), false);
			float RefreshLen = 0.0f;
			if (UAnimMontage* Refreshed = Rig->PlayDriverActionOrSequenceTracked(BurstTag, 1.15f, FName("UpperBody"), RefreshLen))
			{
				ActiveAbilityMontage = Refreshed;
			}
		}
		if (APawn* Pawn = Cast<APawn>(Avatar))
		{
			if (AAIController* AIC = Cast<AAIController>(Pawn->GetController()))
			{
				UFPSAnimFunctionLibrary::CFLF_StepTokenGuardStrafe(AIC, Target, 240.0f, 0.4f, true);
			}
		}
	}

	if (ShotsFired >= TotalShotsToFire)
	{
		OnBurstFinished();
	}
}

void UGA_Bot_AutoFire::OnBurstFinished()
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	if (World)
	{
		World->GetTimerManager().ClearTimer(FireLoopTimerHandle);
	}
	if (UEnemyRigDriverComponent* Rig = Avatar ? Avatar->FindComponentByClass<UEnemyRigDriverComponent>() : nullptr)
	{
		Rig->StopDriverMontageIfPlaying(ActiveAbilityMontage.Get(), 0.15f);
	}
	ActiveAbilityMontage.Reset();
	RestoreWalkSpeed(Avatar);

	if (World)
	{
		World->GetTimerManager().SetTimer(
			RecoveryTimerHandle,
			this,
			&UGA_Bot_AutoFire::OnRecoveryFinished,
			FMath::Max(0.1f, RecoverySeconds),
			false
		);
	}
	else
	{
		K2_EndAbility();
	}
}

void UGA_Bot_AutoFire::OnRecoveryFinished()
{
	if (IsActive())
	{
		K2_EndAbility();
	}
}

void UGA_Bot_AutoFire::RestoreWalkSpeed(AActor* Avatar)
{
	if (!bSavedWalkSpeed || !Avatar)
	{
		return;
	}
	if (ACharacter* Char = Cast<ACharacter>(Avatar))
	{
		if (UCharacterMovementComponent* CMC = Char->GetCharacterMovement())
		{
			bool bIsDeployed = false;
			if (const UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
			{
				static const FGameplayTag DeployedTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Stance.Deployed"), false);
				bIsDeployed = DeployedTag.IsValid() && ASC->HasMatchingGameplayTag(DeployedTag);
			}
			if (bIsDeployed)
			{
				CMC->MaxWalkSpeed = 0.0f;
			}
			else
			{
				float SafeRestore = OriginalMaxWalkSpeed;
				if (SafeRestore < 50.0f)
				{
					if (const ACharacter* CDOChar = Cast<ACharacter>(Char->GetClass()->GetDefaultObject()))
					{
						if (const UCharacterMovementComponent* CDOCMC = CDOChar->GetCharacterMovement())
						{
							SafeRestore = CDOCMC->MaxWalkSpeed;
						}
					}
				}
				CMC->MaxWalkSpeed = FMath::Max(150.0f, SafeRestore);
			}
		}
	}
	bSavedWalkSpeed = false;
}

void UGA_Bot_AutoFire::EndAbility(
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
			World->GetTimerManager().ClearTimer(FireLoopTimerHandle);
			World->GetTimerManager().ClearTimer(RecoveryTimerHandle);
		}
		if (UEnemyRigDriverComponent* Rig = Avatar->FindComponentByClass<UEnemyRigDriverComponent>())
		{
			Rig->StopDriverMontageIfPlaying(ActiveAbilityMontage.Get(), 0.15f);
		}
		RestoreWalkSpeed(Avatar);
	}
	ActiveAbilityMontage.Reset();

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
