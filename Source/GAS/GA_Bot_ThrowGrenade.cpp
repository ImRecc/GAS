// Copyright Epic Games, Inc. All Rights Reserved.

#include "GA_Bot_ThrowGrenade.h"

#include "AIController.h"
#include "AbilitySystemComponent.h"
#include "BotFlushGrenade.h"
#include "CombatEventBusSubsystem.h"
#include "DoomBaseCharacter.h"
#include "EnemyAnimBase.h"
#include "EnemyCombatDirector.h"
#include "Engine/World.h"
#include "FPSAnimFunctionLibrary.h"
#include "GameFramework/Character.h"
#include "TimerManager.h"
#include "VisualLogger/VisualLogger.h"

UGA_Bot_ThrowGrenade::UGA_Bot_ThrowGrenade()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	GrenadeClass = ABotFlushGrenade::StaticClass();

	FGameplayTagContainer DefaultAssetTags;
	const FGameplayTag ThrowTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.ThrowGrenade"), false);
	if (ThrowTag.IsValid())
	{
		DefaultAssetTags.AddTag(ThrowTag);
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

bool UGA_Bot_ThrowGrenade::TrySolveClearArc(AActor* Avatar, const FVector& SpawnLoc, const FVector& TargetLoc, FVector& OutVelocity) const
{
	UWorld* World = Avatar ? Avatar->GetWorld() : nullptr;
	ACharacter* Char = Cast<ACharacter>(Avatar);
	if (!World || !Char)
	{
		return false;
	}

	const float Dist2D = FVector::Dist2D(SpawnLoc, TargetLoc);
	const float Clearances[2] = { 185.0f, 95.0f };

	FCollisionQueryParams Params(SCENE_QUERY_STAT(ThrowGrenadeCeiling), false, Avatar);
	Params.AddIgnoredActor(Avatar);

	for (float ApexClearance : Clearances)
	{
		FVector CandidateVel = FVector::ZeroVector;
		float FlightTime = 0.0f;
		const bool bSolved = UFPSAnimFunctionLibrary::CFLF_CalculateArcLaunchVelocity(
			Char,
			SpawnLoc,
			TargetLoc,
			ApexClearance,
			MaxLaunchSpeed,
			CandidateVel,
			FlightTime
		);
		if (!bSolved || CandidateVel.IsNearlyZero())
		{
			continue;
		}

		FVector ApexLoc = (SpawnLoc + TargetLoc) * 0.5f;
		ApexLoc.Z = FMath::Max(SpawnLoc.Z, TargetLoc.Z) + FMath::Max(ApexClearance, 75.0f + 0.10f * Dist2D);

		FHitResult Hit1;
		FHitResult Hit2;
		const bool bBlocked1 = World->LineTraceSingleByChannel(Hit1, SpawnLoc, ApexLoc, ECC_WorldStatic, Params);
		const bool bBlocked2 = !bBlocked1 && World->LineTraceSingleByChannel(Hit2, ApexLoc, TargetLoc + FVector(0, 0, 35.0f), ECC_WorldStatic, Params);
		if (!bBlocked1 && !bBlocked2)
		{
			OutVelocity = CandidateVel;
			return true;
		}
	}

	return false;
}

void UGA_Bot_ThrowGrenade::ActivateAbility(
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
	bool bValidLKP = false;
	FVector BaseTargetLoc = Director ? Director->GetLastKnownPlayerPos(bValidLKP) : FVector::ZeroVector;
	if (!bValidLKP)
	{
		AActor* FallbackTarget = nullptr;
		if (const APawn* Pawn = Cast<APawn>(Avatar))
		{
			if (const AAIController* AIC = Cast<AAIController>(Pawn->GetController()))
			{
				FallbackTarget = AIC->GetFocusActor();
			}
		}
		if (!IsValid(FallbackTarget))
		{
			FallbackTarget = UFPSAnimFunctionLibrary::CFLF_FindNearestHostileTarget(Avatar, MaxThrowDistCm, false);
		}
		if (!IsValid(FallbackTarget))
		{
			if (Director)
			{
				Director->RefundFlushGrenadeClaim(Avatar);
			}
			EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
			return;
		}
		BaseTargetLoc = FallbackTarget->GetActorLocation();
	}

	FVector ThrowOrigin = Avatar->GetActorLocation() + Avatar->GetActorForwardVector() * 55.0f + FVector(0.0f, 0.0f, 70.0f);
	if (UEnemyRigDriverComponent* Rig = Avatar->FindComponentByClass<UEnemyRigDriverComponent>())
	{
		FTransform MuzzleTf;
		if (Rig->GetStandardSocketTransform(FName("Socket_Muzzle"), MuzzleTf))
		{
			ThrowOrigin = MuzzleTf.GetLocation();
		}
	}

	const float Dist2D = FVector::Dist2D(ThrowOrigin, BaseTargetLoc);
	if (Dist2D < MinThrowDistCm || Dist2D > MaxThrowDistCm)
	{
		if (Director)
		{
			Director->RefundFlushGrenadeClaim(Avatar);
		}
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	// 在 LKP 掩体侧后方微偏 ±FlankOffsetCm，避开掩体正前死角
	const FVector ToTarget2D = (BaseTargetLoc - ThrowOrigin).GetSafeNormal2D();
	const FVector Right2D(-ToTarget2D.Y, ToTarget2D.X, 0.0f);
	const float SideSign = FMath::RandBool() ? 1.0f : -1.0f;
	FVector FlankLoc = BaseTargetLoc + Right2D * (FlankOffsetCm * SideSign);
	{
		FHitResult SideHit;
		FCollisionQueryParams SideParams(SCENE_QUERY_STAT(ThrowGrenadeFlankOffset), false, Avatar);
		if (World->LineTraceSingleByChannel(SideHit, BaseTargetLoc + FVector(0, 0, 35.0f), FlankLoc + FVector(0, 0, 35.0f), ECC_WorldStatic, SideParams))
		{
			FlankLoc = BaseTargetLoc;
		}
	}

	FVector SolvedVel = FVector::ZeroVector;
	if (!TrySolveClearArc(Avatar, ThrowOrigin, FlankLoc, SolvedVel))
	{
		if (Director)
		{
			Director->RefundFlushGrenadeClaim(Avatar);
		}
		UE_VLOG(Avatar, LogGASAI, Warning, TEXT("ThrowGrenade aborted: overhead ceiling blocked"));
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		if (Director)
		{
			Director->RefundFlushGrenadeClaim(Avatar);
		}
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	CachedTargetLoc = FlankLoc;
	CachedLaunchVel = SolvedVel;
	bGrenadeSpawned = false;

	if (APawn* Pawn = Cast<APawn>(Avatar))
	{
		if (AAIController* AIC = Cast<AAIController>(Pawn->GetController()))
		{
			AIC->StopMovement();
		}
		if (!ToTarget2D.IsNearlyZero())
		{
			Avatar->SetActorRotation(FRotator(0.0f, ToTarget2D.Rotation().Yaw, 0.0f));
		}
	}

	if (Director)
	{
		Director->TryTriggerSquadBark(Avatar, EGASFeedbackEvent::BotBark_ThrowGrenade, 1.25f);
	}
	if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
	{
		static const FGameplayTag FlushEvtTag = FGameplayTag::RequestGameplayTag(FName("Event.Bot.Tactical.FlushGrenade"), false);
		if (FlushEvtTag.IsValid())
		{
			EventBus->BroadcastBotTacticalEvent(Avatar, FlushEvtTag, CachedTargetLoc);
		}
	}

	if (UEnemyRigDriverComponent* Rig = Avatar->FindComponentByClass<UEnemyRigDriverComponent>())
	{
		const FGameplayTag ThrowTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.ThrowGrenade"), false);
		const FGameplayTag ShootTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.shoot"), false);
		float DummyLen = 0.0f;
		UAnimMontage* Played = Rig->PlayDriverActionOrSequenceTracked(ThrowTag, 1.1f, FName("UpperBody"), DummyLen);
		if (!Played || DummyLen <= 0.01f)
		{
			Played = Rig->PlayDriverActionOrSequenceTracked(ShootTag, 1.1f, FName("UpperBody"), DummyLen);
		}
		ActiveAbilityMontage = Played;
	}

	UE_VLOG_SEGMENT(Avatar, LogGASAI, Log, ThrowOrigin, CachedTargetLoc, FColor::Orange, TEXT("ThrowGrenade Windup"));

	World->GetTimerManager().SetTimer(
		WindupTimerHandle,
		this,
		&UGA_Bot_ThrowGrenade::OnWindupFinished,
		FMath::Max(0.08f, WindupSeconds),
		false
	);
}

void UGA_Bot_ThrowGrenade::OnWindupFinished()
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

	FVector SpawnLoc = Avatar->GetActorLocation() + Avatar->GetActorForwardVector() * 55.0f + FVector(0.0f, 0.0f, 70.0f);
	if (UEnemyRigDriverComponent* Rig = Avatar->FindComponentByClass<UEnemyRigDriverComponent>())
	{
		FTransform MuzzleTf;
		if (Rig->GetStandardSocketTransform(FName("Socket_Muzzle"), MuzzleTf))
		{
			SpawnLoc = MuzzleTf.GetLocation();
		}
	}

	UClass* SpawnClass = GrenadeClass ? GrenadeClass.Get() : ABotFlushGrenade::StaticClass();
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.Owner = Avatar;
	Params.Instigator = Cast<APawn>(Avatar);

	if (ABotFlushGrenade* Grenade = World->SpawnActor<ABotFlushGrenade>(SpawnClass, SpawnLoc, CachedLaunchVel.Rotation(), Params))
	{
		const float FuseSec = FMath::FRandRange(1.15f, 1.35f);
		Grenade->InitGrenadeLaunch(Avatar, CachedLaunchVel, ExplosionRadiusCm, FuseSec);
		bGrenadeSpawned = true;
		UE_VLOG_SEGMENT(Avatar, LogGASAI, Log, SpawnLoc, CachedTargetLoc, FColor::Red, TEXT("ThrowGrenade Released (fuse=%.2fs)"), FuseSec);
	}

	World->GetTimerManager().SetTimer(
		RecoveryTimerHandle,
		this,
		&UGA_Bot_ThrowGrenade::OnRecoveryFinished,
		FMath::Max(0.08f, RecoverySeconds),
		false
	);
}

void UGA_Bot_ThrowGrenade::OnRecoveryFinished()
{
	if (IsActive())
	{
		K2_EndAbility();
	}
}

void UGA_Bot_ThrowGrenade::EndAbility(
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
			if (!bGrenadeSpawned && bWasCancelled)
			{
				if (UEnemyCombatDirector* Director = World->GetSubsystem<UEnemyCombatDirector>())
				{
					Director->RefundFlushGrenadeClaim(Avatar);
				}
			}
		}
		UFPSAnimFunctionLibrary::CFLF_StopMontageIfPlaying(Avatar, ActiveAbilityMontage.Get(), 0.15f);
	}
	ActiveAbilityMontage.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
