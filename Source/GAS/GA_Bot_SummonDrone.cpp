// Copyright Epic Games, Inc. All Rights Reserved.

#include "GA_Bot_SummonDrone.h"

#include "AIController.h"
#include "AbilitySystemComponent.h"
#include "CombatEventBusSubsystem.h"
#include "DoomBaseCharacter.h"
#include "EnemyAnimBase.h"
#include "EnemyCombatDirector.h"
#include "Engine/World.h"
#include "FPSAnimFunctionLibrary.h"
#include "GASCoreAssetSettings.h"
#include "TimerManager.h"
#include "VisualLogger/VisualLogger.h"

UGA_Bot_SummonDrone::UGA_Bot_SummonDrone()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	if (const UGASCoreAssetSettings* CoreAssets = UGASCoreAssetSettings::Get())
	{
		DroneClass = CoreAssets->DefaultSummonedDroneClass;
	}

	FGameplayTagContainer DefaultAssetTags;
	const FGameplayTag SummonTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.SummonDrone"), false);
	if (SummonTag.IsValid())
	{
		DefaultAssetTags.AddTag(SummonTag);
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

FVector UGA_Bot_SummonDrone::ComputeClearSpawnLocation(AActor* MotherAvatar) const
{
	UWorld* World = MotherAvatar ? MotherAvatar->GetWorld() : nullptr;
	const FVector BaseLoc = MotherAvatar->GetActorLocation();
	const FVector Fwd = MotherAvatar->GetActorForwardVector().GetSafeNormal2D();
	const FVector Right = MotherAvatar->GetActorRightVector().GetSafeNormal2D();
	const float SideSign = FMath::RandBool() ? 1.0f : -1.0f;

	FVector Desired = BaseLoc - Fwd * 130.0f + Right * (120.0f * SideSign) + FVector(0.0f, 0.0f, 240.0f);
	if (!World)
	{
		return Desired;
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(SummonDroneSpawnClearance), false, MotherAvatar);
	FHitResult WallHit;
	if (World->LineTraceSingleByChannel(WallHit, BaseLoc + FVector(0, 0, 80.0f), Desired, ECC_WorldStatic, Params))
	{
		Desired = WallHit.ImpactPoint - (Desired - BaseLoc).GetSafeNormal() * 75.0f;
	}
	FHitResult CeilHit;
	if (World->LineTraceSingleByChannel(CeilHit, BaseLoc + FVector(0, 0, 80.0f), Desired + FVector(0, 0, 60.0f), ECC_WorldStatic, Params))
	{
		Desired.Z = FMath::Max(BaseLoc.Z + 120.0f, CeilHit.ImpactPoint.Z - 70.0f);
	}
	return Desired;
}

void UGA_Bot_SummonDrone::ActivateAbility(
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

	UEnemyCombatDirector* Director = World->GetSubsystem<UEnemyCombatDirector>();
	if (Director && !Director->CanSummonDrone(Avatar, MaxPerMother, MaxGlobal))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	if (APawn* Pawn = Cast<APawn>(Avatar))
	{
		if (AAIController* AIC = Cast<AAIController>(Pawn->GetController()))
		{
			AIC->StopMovement();
		}
	}

	if (Director)
	{
		Director->TryTriggerSquadBark(Avatar, EGASFeedbackEvent::BotBark_SummonDrone, 1.2f);
	}
	if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
	{
		static const FGameplayTag SummonEvtTag = FGameplayTag::RequestGameplayTag(FName("Event.Bot.Tactical.SummonDrone"), false);
		if (SummonEvtTag.IsValid())
		{
			EventBus->BroadcastBotTacticalEvent(Avatar, SummonEvtTag, Avatar->GetActorLocation());
		}
	}

	if (UEnemyRigDriverComponent* Rig = Avatar->FindComponentByClass<UEnemyRigDriverComponent>())
	{
		const FGameplayTag SummonTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.SummonDrone"), false);
		const FGameplayTag DeployTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Stance.Deployed"), false);
		float DummyLen = 0.0f;
		UAnimMontage* Played = Rig->PlayDriverActionOrSequenceTracked(SummonTag, 1.0f, FName("UpperBody"), DummyLen);
		if (!Played || DummyLen <= 0.01f)
		{
			Played = Rig->PlayDriverActionOrSequenceTracked(DeployTag, 1.15f, FName("UpperBody"), DummyLen);
		}
		ActiveAbilityMontage = Played;
	}

	UE_VLOG(Avatar, LogGASAI, Log, TEXT("SummonDrone Windup started"));

	World->GetTimerManager().SetTimer(
		WindupTimerHandle,
		this,
		&UGA_Bot_SummonDrone::OnWindupFinished,
		FMath::Max(0.1f, WindupSeconds),
		false
	);
}

void UGA_Bot_SummonDrone::OnWindupFinished()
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
	if (const ADoomBaseCharacter* DoomMother = Cast<ADoomBaseCharacter>(Avatar); DoomMother && DoomMother->bIsDead)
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

	UEnemyCombatDirector* Director = World->GetSubsystem<UEnemyCombatDirector>();
	if (Director && !Director->CanSummonDrone(Avatar, MaxPerMother, MaxGlobal))
	{
		K2_EndAbility();
		return;
	}

	UClass* SpawnClass = DroneClass.LoadSynchronous();
	if (!SpawnClass)
	{
		UE_VLOG(Avatar, LogGASAI, Warning, TEXT("SummonDrone failed: DroneClass could not be loaded"));
		K2_EndAbility();
		return;
	}

	const FVector SpawnLoc = ComputeClearSpawnLocation(Avatar);
	const FRotator SpawnRot(0.0f, Avatar->GetActorRotation().Yaw, 0.0f);
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	Params.Owner = Avatar;

	if (APawn* SpawnedDrone = World->SpawnActor<APawn>(SpawnClass, SpawnLoc, SpawnRot, Params))
	{
		// D5-A: 绝不注册进 BP_EncounterManager::TrackedEnemies；清空掉落防止无限刷装备
		if (ADoomBaseCharacter* DoomDrone = Cast<ADoomBaseCharacter>(SpawnedDrone))
		{
			DoomDrone->LootDrops.Empty();
			DoomDrone->bIsSummonedMinion = true;
		}
		if (!SpawnedDrone->GetController())
		{
			SpawnedDrone->SpawnDefaultController();
		}
		if (Director)
		{
			Director->RegisterSummonedDrone(Avatar, SpawnedDrone);
		}
		if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
		{
			EventBus->BroadcastGameplaySFX(EGASFeedbackEvent::DroneStart, SpawnLoc, SpawnedDrone, 1.05f, FMath::FRandRange(0.95f, 1.05f));
		}
		UFPSAnimFunctionLibrary::CFLF_SpawnImpactFlash(
			this,
			SpawnLoc,
			FVector::UpVector,
			FLinearColor(0.25f, 0.85f, 1.0f, 1.0f),
			6000.0f,
			420.0f,
			0.12f
		);
		UE_VLOG_LOCATION(Avatar, LogGASAI, Log, SpawnLoc, 45.0f, FColor::Cyan, TEXT("SummonDrone spawned %s"), *SpawnedDrone->GetActorNameOrLabel());
	}

	World->GetTimerManager().SetTimer(
		RecoveryTimerHandle,
		this,
		&UGA_Bot_SummonDrone::OnRecoveryFinished,
		FMath::Max(0.1f, RecoverySeconds),
		false
	);
}

void UGA_Bot_SummonDrone::OnRecoveryFinished()
{
	if (IsActive())
	{
		K2_EndAbility();
	}
}

void UGA_Bot_SummonDrone::EndAbility(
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
		UFPSAnimFunctionLibrary::CFLF_StopMontageIfPlaying(Avatar, ActiveAbilityMontage.Get(), 0.15f);
	}
	ActiveAbilityMontage.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
