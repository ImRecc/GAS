// Copyright Epic Games, Inc. All Rights Reserved.

#include "DoomSmartNavLink.h"

#include "AIController.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbility.h"
#include "BotNavigationAreas.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "DoomBaseCharacter.h"
#include "EnemyMovesetData.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "FPSAnimFunctionLibrary.h"
#include "CombatEventBusSubsystem.h"
#include "GASCoreAssetSettings.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "NavAreas/NavArea.h"
#include "NavFilters/NavigationQueryFilter.h"
#include "NavLinkCustomComponent.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationSystem.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "SpiderSwarmMovementComponent.h"
#include "TimerManager.h"
#include "UObject/UnrealType.h"

namespace SmartNavLinkInternal
{
	static const FGameplayTag GetTraversingLinkTag()
	{
		return FGameplayTag::RequestGameplayTag(FName("State.Enemy.TraversingLink"), false);
	}
}

// =============================================================================
// ADoomSmartNavLink
// =============================================================================

ADoomSmartNavLink::ADoomSmartNavLink()
{
	PrimaryActorTick.bCanEverTick = false;
	bSmartLinkIsRelevant = true;
	LinkEnabledAreaClass = UNavArea_JumpUp::StaticClass();
	LinkCooldownAreaClass = UNavArea_LinkCooldown::StaticClass();
	SyncSmartLink();
}

void ADoomSmartNavLink::SyncSmartLink()
{
	PointLinks.Empty();
	bSmartLinkIsRelevant = true;

	if (UNavLinkCustomComponent* Comp = GetSmartLinkComp())
	{
		Comp->SetNavigationRelevancy(true);
		Comp->SetEnabledArea(LinkEnabledAreaClass ? LinkEnabledAreaClass : TSubclassOf<UNavArea>(UNavArea_JumpUp::StaticClass()));
		Comp->SetDisabledArea(LinkCooldownAreaClass ? LinkCooldownAreaClass : TSubclassOf<UNavArea>(UNavArea_LinkCooldown::StaticClass()));
		Comp->SetBroadcastData(bEnableOccupancyCooldown ? CooldownBroadcastRadiusCm : 0.0f, ECC_Pawn, 0.0f);
		Comp->SendBroadcastWhenDisabled(bEnableOccupancyCooldown && OccupancyCooldownSeconds > 0.05f);
		Comp->SendBroadcastWhenEnabled(false);
		Comp->SetLinkData(LinkStartRelative, LinkEndRelative, LinkDirection);
		Comp->SetEnabled(true);
	}

	if (GetWorld())
	{
		FNavigationSystem::UpdateActorData(*this);
	}
	MarkComponentsRenderStateDirty();
}

void ADoomSmartNavLink::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	SyncSmartLink();
}

void ADoomSmartNavLink::PostLoad()
{
	Super::PostLoad();
	SyncSmartLink();
}

#if WITH_EDITOR
void ADoomSmartNavLink::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	SyncSmartLink();
}
#endif

void ADoomSmartNavLink::BeginPlay()
{
	Super::BeginPlay();

	SyncSmartLink();

	if (bTryReuseVaultOnLowObstacles && !VaultAbilityClass)
	{
		if (const UGASCoreAssetSettings* CoreAssets = UGASCoreAssetSettings::Get())
		{
			VaultAbilityClass = CoreAssets->DefaultVaultAbilityClass.LoadSynchronous();
		}
	}

	if (!OnSmartLinkReached.IsAlreadyBound(this, &ADoomSmartNavLink::HandleSmartLinkReached))
	{
		OnSmartLinkReached.AddDynamic(this, &ADoomSmartNavLink::HandleSmartLinkReached);
	}
}

void ADoomSmartNavLink::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(OccupancyCooldownTimerHandle);
		const FGameplayTag TraversingTag = SmartNavLinkInternal::GetTraversingLinkTag();
		for (auto& Pair : ActiveTraversals)
		{
			World->GetTimerManager().ClearTimer(Pair.Value.PollTimerHandle);
			if (Pair.Value.bAddedTraversingTag && TraversingTag.IsValid())
			{
				if (ACharacter* BotChar = Pair.Key.Get(); IsValid(BotChar))
				{
					if (UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(BotChar))
					{
						ASC->RemoveLooseGameplayTag(TraversingTag);
					}
				}
			}
		}
	}
	ActiveTraversals.Empty();

	Super::EndPlay(EndPlayReason);
}

void ADoomSmartNavLink::TriggerOccupancyCooldown()
{
	if (!bEnableOccupancyCooldown || OccupancyCooldownSeconds <= 0.05f)
	{
		return;
	}
	UWorld* World = GetWorld();
	UNavLinkCustomComponent* Comp = GetSmartLinkComp();
	if (!World || !Comp)
	{
		return;
	}

	Comp->SetEnabled(false);
	World->GetTimerManager().SetTimer(
		OccupancyCooldownTimerHandle,
		this,
		&ADoomSmartNavLink::EndOccupancyCooldown,
		OccupancyCooldownSeconds,
		false
	);
}

void ADoomSmartNavLink::EndOccupancyCooldown()
{
	if (UNavLinkCustomComponent* Comp = GetSmartLinkComp())
	{
		Comp->SetEnabled(true);
	}
}

void ADoomSmartNavLink::SpawnTraversalFeedback(ACharacter* BotChar, bool bIsLanding)
{
	if (!bEnableTraversalFeedback || !BotChar)
	{
		return;
	}
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const float CapsuleHalfH = BotChar->GetCapsuleComponent()
		? BotChar->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()
		: 88.0f;
	const FVector FeetStart = BotChar->GetActorLocation();
	FVector EffectLoc = FeetStart - FVector(0.0f, 0.0f, CapsuleHalfH);
	FVector EffectNormal = FVector::UpVector;
	EPhysicalSurface Surface = EPhysicalSurface::SurfaceType_Default;

	FCollisionQueryParams Params(SCENE_QUERY_STAT(SmartNavLinkFeedbackTrace), false, BotChar);
	Params.bReturnPhysicalMaterial = true;
	FHitResult FloorHit;
	if (World->LineTraceSingleByChannel(FloorHit, FeetStart, EffectLoc - FVector(0.0f, 0.0f, 45.0f), ECC_Visibility, Params))
	{
		EffectLoc = FloorHit.ImpactPoint;
		if (!FloorHit.ImpactNormal.IsNearlyZero())
		{
			EffectNormal = FloorHit.ImpactNormal;
		}
		if (FloorHit.PhysMaterial.IsValid())
		{
			Surface = UPhysicalMaterial::DetermineSurfaceType(FloorHit.PhysMaterial.Get());
		}
	}

	UNiagaraSystem* DustVFX = TraversalDustVFX.Get();
	if (!DustVFX)
	{
		if (const UGASCoreAssetSettings* CoreAssets = UGASCoreAssetSettings::Get())
		{
			DustVFX = CoreAssets->DefaultNavLinkDustVFX.LoadSynchronous();
		}
	}
	if (DustVFX)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(
			World,
			DustVFX,
			EffectLoc + FVector(0.0f, 0.0f, 4.0f),
			EffectNormal.Rotation(),
			bIsLanding ? LandingDustScale : TakeoffDustScale,
			true,
			true,
			ENCPoolMethod::AutoRelease,
			true
		);
	}

	if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
	{
		if (!bIsLanding)
		{
			EventBus->BroadcastSurfaceFeedback(EGASFeedbackEvent::Footstep, Surface, EffectLoc, EffectNormal, BotChar, 1.25f, 0.82f);
		}
		else
		{
			bool bRecentlyPlayedLand = false;
			if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(BotChar))
			{
				bRecentlyPlayedLand = (World->GetTimeSeconds() - DoomChar->GetLastLandedWorldTime()) < 0.15;
			}
			if (!bRecentlyPlayedLand)
			{
				EventBus->BroadcastSurfaceFeedback(EGASFeedbackEvent::Land, Surface, EffectLoc, EffectNormal, BotChar, 0.95f, 0.95f);
			}
		}
	}
}

void ADoomSmartNavLink::HandleSmartLinkReached(AActor* MovingActor, const FVector& DestinationPoint)
{
	ACharacter* BotChar = Cast<ACharacter>(MovingActor);
	if (!BotChar || BotChar->IsPlayerControlled())
	{
		ResumePathFollowing(MovingActor);
		return;
	}

	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(BotChar))
	{
		if (DoomChar->bIsDead)
		{
			ResumePathFollowing(MovingActor);
			return;
		}
	}

	// 禁空互斥：攻击中或受击硬直中严禁被 SmartNavLink 强行弹射起飞
	if (const UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(BotChar))
	{
		static const FGameplayTag AttackingTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Attacking"), false);
		static const FGameplayTag StaggeredTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Staggered"), false);
		if ((AttackingTag.IsValid() && ASC->HasMatchingGameplayTag(AttackingTag))
			|| (StaggeredTag.IsValid() && ASC->HasMatchingGameplayTag(StaggeredTag)))
		{
			// 禁止 ResumePathFollowing 导致攻击/硬直中的 Bot 直线顶崖壁！
			if (AAIController* AIC = Cast<AAIController>(BotChar->GetController()))
			{
				AIC->StopMovement();
			}
			return;
		}
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		ResumePathFollowing(MovingActor);
		return;
	}

	if (FActiveBotTraversal* Existing = ActiveTraversals.Find(BotChar))
	{
		World->GetTimerManager().ClearTimer(Existing->PollTimerHandle);
		if (Existing->bAddedTraversingTag)
		{
			const FGameplayTag TraversingTag = SmartNavLinkInternal::GetTraversingLinkTag();
			if (TraversingTag.IsValid())
			{
				if (UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(BotChar))
				{
					ASC->RemoveLooseGameplayTag(TraversingTag);
				}
			}
		}
		ActiveTraversals.Remove(BotChar);
	}

	const float CapsuleHalfH = BotChar->GetCapsuleComponent()
		? BotChar->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()
		: 88.0f;
	const FVector DestCenter = DestinationPoint + FVector(0.0f, 0.0f, CapsuleHalfH);
	const FVector BotLoc = BotChar->GetActorLocation();
	const float HeightDiff = DestCenter.Z - BotLoc.Z;
	const float Dist2D = FVector::Dist2D(BotLoc, DestCenter);

	const FGameplayTag TraversingTag = SmartNavLinkInternal::GetTraversingLinkTag();

	// 1. 矮台/矮墙上跳（50 ~ MaxVaultHeightCm）：优先复用玩家 GA_vault 技能翻越
	if (bTryReuseVaultOnLowObstacles && VaultAbilityClass && HeightDiff >= 50.0f && HeightDiff <= MaxVaultHeightCm && Dist2D <= 250.0f)
	{
		const FVector Delta2D(DestCenter.X - BotLoc.X, DestCenter.Y - BotLoc.Y, 0.0f);
		if (!Delta2D.IsNearlyZero(1.0f))
		{
			BotChar->SetActorRotation(FRotator(0.0f, Delta2D.Rotation().Yaw, 0.0f));
		}

		if (UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(BotChar))
		{
			UFPSAnimFunctionLibrary::CFLF_GiveAbilityToActor(BotChar, VaultAbilityClass, 1);
			if (ASC->TryActivateAbilityByClass(VaultAbilityClass))
			{
				FActiveBotTraversal& State = ActiveTraversals.Add(BotChar);
				State.ElapsedSeconds = 0.0f;
				State.MaxWaitSeconds = 0.95f;
				State.bUsingVault = true;
				if (TraversingTag.IsValid())
				{
					ASC->AddLooseGameplayTag(TraversingTag);
					State.bAddedTraversingTag = true;
				}

				TriggerOccupancyCooldown();
				SpawnTraversalFeedback(BotChar, false);

				TWeakObjectPtr<ACharacter> WeakBot(BotChar);
				World->GetTimerManager().SetTimer(
					State.PollTimerHandle,
					FTimerDelegate::CreateUObject(this, &ADoomSmartNavLink::TickVaultMonitor, WeakBot),
					0.08f,
					true
				);
				return;
			}
		}
	}

	// 2. 高差上下跳、跨断口或 GA_vault 未满足前置射线时：走 1.6g 物理抛物线跃迁
	StartBallisticTraversal(BotChar, DestCenter);
}

void ADoomSmartNavLink::StartBallisticTraversal(ACharacter* BotChar, const FVector& DestCenter)
{
	UWorld* World = GetWorld();
	if (!World || !BotChar)
	{
		ResumePathFollowing(BotChar);
		return;
	}

	// 关键顺序修复：必须在闭式抛物线求解前切换 GravityScale，否则按 1.0g 算出的初速度在 1.6g 下会摔在半山腰
	const bool bIsDropDown = (DestCenter.Z < BotChar->GetActorLocation().Z - 40.0f);
	ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(BotChar);
	if (DoomChar)
	{
		DoomChar->BeginBallisticGravityOverride(bIsDropDown ? DropGravityScale : LeapGravityScale);
	}

	FVector LaunchVel = FVector::ZeroVector;
	float FlightTime = 0.0f;
	const bool bWithinLimit = UFPSAnimFunctionLibrary::CFLF_LaunchCharacterArcToLocation(
		BotChar,
		DestCenter,
		MinArcClearanceCm,
		MaxLaunchSpeed,
		true,
		bDrawDebugRuntime,
		LaunchVel,
		FlightTime
	);

	if (!bWithinLimit || LaunchVel.IsNearlyZero())
	{
		if (DoomChar)
		{
			DoomChar->RestoreBallisticMovementParams();
		}
		TriggerOccupancyCooldown();
		if (AAIController* AIC = Cast<AAIController>(BotChar->GetController()))
		{
			AIC->StopMovement();
		}
		return;
	}

	FActiveBotTraversal& State = ActiveTraversals.Add(BotChar);
	State.ElapsedSeconds = 0.0f;
	State.MaxWaitSeconds = FMath::Clamp(FlightTime + 0.35f, 0.40f, 2.20f);
	State.bUsingVault = false;

	const FGameplayTag TraversingTag = SmartNavLinkInternal::GetTraversingLinkTag();
	if (TraversingTag.IsValid())
	{
		if (UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(BotChar))
		{
			ASC->AddLooseGameplayTag(TraversingTag);
			State.bAddedTraversingTag = true;
		}
	}

	TriggerOccupancyCooldown();
	SpawnTraversalFeedback(BotChar, false);

	TWeakObjectPtr<ACharacter> WeakBot(BotChar);
	World->GetTimerManager().SetTimer(
		State.PollTimerHandle,
		FTimerDelegate::CreateUObject(this, &ADoomSmartNavLink::TickBallisticMonitor, WeakBot),
		0.06f,
		true
	);
}

void ADoomSmartNavLink::TickVaultMonitor(TWeakObjectPtr<ACharacter> WeakBot)
{
	UWorld* World = GetWorld();
	ACharacter* BotChar = WeakBot.Get();
	if (!World)
	{
		ActiveTraversals.Remove(WeakBot);
		return;
	}
	if (!BotChar || !IsValid(BotChar))
	{
		// 关键修复：绝不能再用 WeakBot.IsValid() 门控 ClearTimer，否则销毁后定时器永久泄漏！
		if (FActiveBotTraversal* DeadState = ActiveTraversals.Find(WeakBot))
		{
			World->GetTimerManager().ClearTimer(DeadState->PollTimerHandle);
		}
		ActiveTraversals.Remove(WeakBot);
		return;
	}
	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(BotChar); DoomChar && DoomChar->bIsDead)
	{
		if (FActiveBotTraversal* DeadState = ActiveTraversals.Find(BotChar))
		{
			World->GetTimerManager().ClearTimer(DeadState->PollTimerHandle);
		}
		ActiveTraversals.Remove(BotChar);
		if (UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(BotChar))
		{
			const FGameplayTag TraversingTag = SmartNavLinkInternal::GetTraversingLinkTag();
			if (TraversingTag.IsValid())
			{
				ASC->RemoveLooseGameplayTag(TraversingTag);
			}
		}
		return;
	}

	FActiveBotTraversal* State = ActiveTraversals.Find(BotChar);
	if (!State)
	{
		return;
	}

	State->ElapsedSeconds += 0.08f;

	bool bStillVaulting = false;
	if (const UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(BotChar))
	{
		static const FGameplayTag VaultTag = FGameplayTag::RequestGameplayTag(FName("State.Vaulting"), false);
		if (VaultTag.IsValid() && ASC->HasMatchingGameplayTag(VaultTag))
		{
			bStillVaulting = true;
		}
	}
	if (const UCharacterMovementComponent* CMC = BotChar->GetCharacterMovement())
	{
		if (CMC->MovementMode == MOVE_Flying)
		{
			bStillVaulting = true;
		}
	}

	if ((!bStillVaulting && State->ElapsedSeconds >= 0.16f) || State->ElapsedSeconds >= State->MaxWaitSeconds)
	{
		if (State->ElapsedSeconds >= State->MaxWaitSeconds)
		{
			if (UCharacterMovementComponent* CMC = BotChar->GetCharacterMovement())
			{
				if (CMC->MovementMode == MOVE_Flying)
				{
					CMC->SetMovementMode(MOVE_Falling);
				}
			}
		}
		FinishBotTraversal(BotChar);
	}
}

void ADoomSmartNavLink::TickBallisticMonitor(TWeakObjectPtr<ACharacter> WeakBot)
{
	UWorld* World = GetWorld();
	ACharacter* BotChar = WeakBot.Get();
	if (!World)
	{
		ActiveTraversals.Remove(WeakBot);
		return;
	}
	if (!BotChar || !IsValid(BotChar))
	{
		if (FActiveBotTraversal* DeadState = ActiveTraversals.Find(WeakBot))
		{
			World->GetTimerManager().ClearTimer(DeadState->PollTimerHandle);
		}
		ActiveTraversals.Remove(WeakBot);
		return;
	}
	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(BotChar); DoomChar && DoomChar->bIsDead)
	{
		if (FActiveBotTraversal* DeadState = ActiveTraversals.Find(BotChar))
		{
			World->GetTimerManager().ClearTimer(DeadState->PollTimerHandle);
		}
		ActiveTraversals.Remove(BotChar);
		if (UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(BotChar))
		{
			const FGameplayTag TraversingTag = SmartNavLinkInternal::GetTraversingLinkTag();
			if (TraversingTag.IsValid())
			{
				ASC->RemoveLooseGameplayTag(TraversingTag);
			}
		}
		return;
	}

	FActiveBotTraversal* State = ActiveTraversals.Find(BotChar);
	if (!State)
	{
		return;
	}

	State->ElapsedSeconds += 0.06f;

	const UCharacterMovementComponent* CMC = BotChar->GetCharacterMovement();
	const bool bLanded = !CMC || !CMC->IsFalling();

	if ((State->ElapsedSeconds >= 0.15f && bLanded) || State->ElapsedSeconds >= State->MaxWaitSeconds)
	{
		FinishBotTraversal(BotChar);
	}
}

void ADoomSmartNavLink::FinishBotTraversal(ACharacter* BotChar)
{
	bool bRemoveTraversingTag = false;
	if (FActiveBotTraversal* State = ActiveTraversals.Find(BotChar))
	{
		bRemoveTraversingTag = State->bAddedTraversingTag;
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(State->PollTimerHandle);
		}
	}
	ActiveTraversals.Remove(BotChar);

	if (!BotChar || !IsValid(BotChar))
	{
		return;
	}

	if (bRemoveTraversingTag)
	{
		const FGameplayTag TraversingTag = SmartNavLinkInternal::GetTraversingLinkTag();
		if (TraversingTag.IsValid())
		{
			if (UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(BotChar))
			{
				ASC->RemoveLooseGameplayTag(TraversingTag);
			}
		}
	}

	ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(BotChar);
	if (DoomChar)
	{
		DoomChar->RestoreBallisticMovementParams();
	}

	SpawnTraversalFeedback(BotChar, true);
	ResumePathFollowing(BotChar);

	// 仅对近战追击型 (Chase) 在落地空闲时自动续接贴脸追击；Stationary / Skirmish / CoverSkirmish 交由 StateTree + EQS 走位
	EEnemyMoveStyle MoveStyle = EEnemyMoveStyle::Chase;
	if (const FProperty* MoveStyleProp = FindFProperty<FProperty>(BotChar->GetClass(), TEXT("MoveStyle")))
	{
		const void* ValuePtr = MoveStyleProp->ContainerPtrToValuePtr<void>(BotChar);
		if (const FEnumProperty* EnumProp = CastField<FEnumProperty>(MoveStyleProp))
		{
			if (const FNumericProperty* UnderlyingProp = EnumProp->GetUnderlyingProperty())
			{
				MoveStyle = static_cast<EEnemyMoveStyle>(UnderlyingProp->GetUnsignedIntPropertyValue(ValuePtr));
			}
		}
		else if (const FByteProperty* ByteProp = CastField<FByteProperty>(MoveStyleProp))
		{
			MoveStyle = static_cast<EEnemyMoveStyle>(ByteProp->GetPropertyValue(ValuePtr));
		}
	}

	if (MoveStyle == EEnemyMoveStyle::Chase)
	{
		if (AAIController* AIC = Cast<AAIController>(BotChar->GetController()))
		{
			if (AIC->GetMoveStatus() == EPathFollowingStatus::Idle)
			{
				if (AActor* Focus = AIC->GetFocusActor())
				{
					if (IsValid(Focus))
					{
						TSubclassOf<UNavigationQueryFilter> FilterClass = AIC->GetDefaultNavigationFilterClass();
						if (!FilterClass && DoomChar)
						{
							FilterClass = DoomChar->BotNavFilterClass;
						}
						AIC->MoveToActor(Focus, 120.0f, true, true, true, FilterClass, true);
					}
				}
			}
		}
	}
}

// =============================================================================
// ADoomNavLinkAutoBuilder
// =============================================================================

ADoomNavLinkAutoBuilder::ADoomNavLinkAutoBuilder()
{
	PrimaryActorTick.bCanEverTick = false;

	ScanBox = CreateDefaultSubobject<UBoxComponent>(TEXT("ScanBox"));
	SetRootComponent(ScanBox);
	ScanBox->SetMobility(EComponentMobility::Static);
	ScanBox->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	ScanBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ScanBox->SetGenerateOverlapEvents(false);
	ScanBox->SetCanEverAffectNavigation(false);
	ScanBox->SetHiddenInGame(true);
	ScanBox->ShapeColor = FColor(0, 220, 140, 255);
	ScanBox->SetLineThickness(3.0f);

	SyncScanBox();
}

void ADoomNavLinkAutoBuilder::SyncScanBox()
{
	if (ScanBox)
	{
		ScanBox->SetBoxExtent(ScanExtent);
	}
}

void ADoomNavLinkAutoBuilder::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	SyncScanBox();
}

#if WITH_EDITOR
void ADoomNavLinkAutoBuilder::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	SyncScanBox();
}
#endif

void ADoomNavLinkAutoBuilder::ClearGeneratedLinks()
{
	for (const TSoftObjectPtr<ADoomSmartNavLink>& Ptr : GeneratedLinks)
	{
		if (ADoomSmartNavLink* Link = Ptr.Get())
		{
			if (IsValid(Link))
			{
				Link->Destroy();
			}
		}
	}
	GeneratedLinks.Empty();
}

void ADoomNavLinkAutoBuilder::AutoScanAndBuildLinks()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	ClearGeneratedLinks();

	UClass* SpawnCls = LinkClassToSpawn ? LinkClassToSpawn.Get() : ADoomSmartNavLink::StaticClass();
	UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);

	const FVector Origin = GetActorLocation();
	const float Step = FMath::Max(80.0f, GridStepCm);
	const float MinX = Origin.X - ScanExtent.X;
	const float MaxX = Origin.X + ScanExtent.X;
	const float MinY = Origin.Y - ScanExtent.Y;
	const float MaxY = Origin.Y + ScanExtent.Y;
	const float MinZ = Origin.Z - ScanExtent.Z;
	const float MaxZ = Origin.Z + ScanExtent.Z;

	FCollisionQueryParams TraceParams(TEXT("AutoNavLinkScan"), false, this);
	TraceParams.AddIgnoredActor(this);

	// 向下多层采样某一个 (X, Y) 柱状空间内所有有 190cm 头顶净空的可站立表面点
	auto SampleWalkableColumn = [&](float X, float Y, TArray<FVector>& OutPoints)
	{
		OutPoints.Reset();
		float CurTopZ = MaxZ;

		for (int32 Layer = 0; Layer < 6 && CurTopZ > MinZ + 60.0f; ++Layer)
		{
			FHitResult Hit;
			const bool bHit = World->LineTraceSingleByChannel(
				Hit,
				FVector(X, Y, CurTopZ),
				FVector(X, Y, MinZ),
				ECC_Visibility,
				TraceParams
			);
			if (!bHit)
			{
				break;
			}

			AActor* HitActor = Hit.GetActor();
			if (HitActor && (HitActor->IsA<APawn>() || HitActor->IsA<ADoomSmartNavLink>() || HitActor->IsA<ADoomNavLinkAutoBuilder>()))
			{
				CurTopZ = Hit.ImpactPoint.Z - 30.0f;
				continue;
			}

			if (Hit.ImpactNormal.Z >= 0.78f)
			{
				FHitResult HeadHit;
				const bool bBlockedHead = World->LineTraceSingleByChannel(
					HeadHit,
					Hit.ImpactPoint + FVector(0.0f, 0.0f, 15.0f),
					Hit.ImpactPoint + FVector(0.0f, 0.0f, 195.0f),
					ECC_Visibility,
					TraceParams
				);
				if (!bBlockedHead)
				{
					FVector CandidatePt = Hit.ImpactPoint;
					if (NavSys)
					{
						FNavLocation NavLoc;
						if (NavSys->ProjectPointToNavigation(CandidatePt, NavLoc, FVector(55.0f, 55.0f, 70.0f)))
						{
							if (FVector::Dist2D(CandidatePt, NavLoc.Location) <= 65.0f && FMath::Abs(CandidatePt.Z - NavLoc.Location.Z) <= 40.0f)
							{
								CandidatePt = NavLoc.Location;
							}
						}
					}
					OutPoints.Add(CandidatePt);
				}
			}

			CurTopZ = Hit.ImpactPoint.Z - 65.0f;
		}
	};

	auto HasSurfaceNearZ = [](const TArray<FVector>& ColumnPts, float RefZ, float TolZ, FVector& OutPt) -> bool
	{
		for (const FVector& Pt : ColumnPts)
		{
			if (FMath::Abs(Pt.Z - RefZ) <= TolZ)
			{
				OutPt = Pt;
				return true;
			}
		}
		return false;
	};

	auto IsArcClear = [&](const FVector& PtA, const FVector& PtB) -> bool
	{
		FVector Apex = (PtA + PtB) * 0.5f;
		Apex.Z = FMath::Max(PtA.Z, PtB.Z) + 135.0f;
		FHitResult HitA;
		FHitResult HitB;
		const bool bHitA = World->LineTraceSingleByChannel(HitA, PtA + FVector(0, 0, 95.0f), Apex, ECC_Visibility, TraceParams);
		const bool bHitB = !bHitA && World->LineTraceSingleByChannel(HitB, Apex, PtB + FVector(0, 0, 95.0f), ECC_Visibility, TraceParams);
		return !bHitA && !bHitB;
	};

	// 安全助跑点/内缩点计算：水平防穿墙射线 + NavMesh 边界回退，窄路自动退至保底距离
	auto ComputeSafeRunupPoint = [&](const FVector& BaseNavPt, const FVector2D& PullDir2D, float DesiredDistCm, float MinFallbackCm) -> FVector
	{
		const FVector Dir3D(PullDir2D.X, PullDir2D.Y, 0.0f);
		if (Dir3D.IsNearlyZero() || DesiredDistCm <= 5.0f)
		{
			return BaseNavPt;
		}

		float SafeDist = DesiredDistCm;
		FHitResult WallHit;
		if (World->LineTraceSingleByChannel(
			WallHit,
			BaseNavPt + FVector(0.0f, 0.0f, 70.0f),
			BaseNavPt + FVector(0.0f, 0.0f, 70.0f) + Dir3D * DesiredDistCm,
			ECC_WorldStatic,
			TraceParams))
		{
			SafeDist = FMath::Max(0.0f, WallHit.Distance - 55.0f);
		}

		FVector TargetPt = BaseNavPt + Dir3D * SafeDist;
		if (NavSys && SafeDist > 10.0f)
		{
			FVector NavHitPt = TargetPt;
			if (UNavigationSystemV1::NavigationRaycast(World, BaseNavPt, TargetPt, NavHitPt))
			{
				const float NavDist = FVector::Dist2D(BaseNavPt, NavHitPt);
				TargetPt = BaseNavPt + Dir3D * FMath::Max(0.0f, NavDist - 35.0f);
			}

			FNavLocation Projected;
			if (NavSys->ProjectPointToNavigation(TargetPt, Projected, FVector(65.0f, 65.0f, 85.0f)))
			{
				if (FMath::Abs(Projected.Location.Z - BaseNavPt.Z) <= 55.0f)
				{
					return Projected.Location;
				}
			}

			// 窄路回退：尝试保底距离或逐级缩短至 BaseNavPt
			if (MinFallbackCm > 0.0f && MinFallbackCm < SafeDist)
			{
				const FVector FallbackPt = BaseNavPt + Dir3D * MinFallbackCm;
				if (NavSys->ProjectPointToNavigation(FallbackPt, Projected, FVector(65.0f, 65.0f, 85.0f))
					&& FMath::Abs(Projected.Location.Z - BaseNavPt.Z) <= 55.0f)
				{
					return Projected.Location;
				}
			}
			return BaseNavPt;
		}
		return TargetPt;
	};

	struct FLedgePairCandidate
	{
		bool bIsGap = false;
		// Ledge pair (JumpUp + DropDown)
		FVector TopInset = FVector::ZeroVector;
		FVector LowDrop = FVector::ZeroVector;
		FVector LowRunup = FVector::ZeroVector;
		FVector2D EdgeTangent2D = FVector2D(1.0f, 0.0f);
		bool bHasJumpUp = false;
		// Gap pair (BothWays)
		FVector GapStart = FVector::ZeroVector;
		FVector GapEnd = FVector::ZeroVector;
	};

	TArray<FLedgePairCandidate> Candidates;
	const FVector2D CardinalDirs[4] = {
		FVector2D(1.0f, 0.0f),
		FVector2D(-1.0f, 0.0f),
		FVector2D(0.0f, 1.0f),
		FVector2D(0.0f, -1.0f)
	};

	const float DesiredJumpUpPullback = 0.5f * (FMath::Min(JumpUpPullbackMinCm, JumpUpPullbackMaxCm) + FMath::Max(JumpUpPullbackMinCm, JumpUpPullbackMaxCm));

	TArray<FVector> ColHere;
	TArray<FVector> ColNext;
	TArray<FVector> ColFar;

	for (float X = MinX + Step; X <= MaxX - Step; X += Step)
	{
		for (float Y = MinY + Step; Y <= MaxY - Step; Y += Step)
		{
			SampleWalkableColumn(X, Y, ColHere);
			if (ColHere.Num() == 0)
			{
				continue;
			}

			for (const FVector2D& Dir : CardinalDirs)
			{
				const float NextX = X + Dir.X * Step;
				const float NextY = Y + Dir.Y * Step;
				SampleWalkableColumn(NextX, NextY, ColNext);

				for (const FVector& TopPt : ColHere)
				{
					FVector DummySame;
					if (HasSurfaceNearZ(ColNext, TopPt.Z, 45.0f, DummySame))
					{
						continue;
					}

					// 情形 A：高低差台沿拆分为成对单向链（DropDown + 可选 JumpUp），彻底杜绝双向代价倒挂、斜坡假跳点与“能上不能下”
					bool bFoundDrop = false;
					const float ProbeDists[2] = { Step, FMath::Min(Step * 1.65f, 240.0f) };
					for (float D : ProbeDists)
					{
						const TArray<FVector>* ProbeCol = &ColNext;
						if (!FMath::IsNearlyEqual(D, Step))
						{
							SampleWalkableColumn(X + Dir.X * D, Y + Dir.Y * D, ColFar);
							ProbeCol = &ColFar;
						}

						for (const FVector& LowPt : *ProbeCol)
						{
							const float DropZ = TopPt.Z - LowPt.Z;
							if (DropZ >= MinClimbHeightCm && DropZ <= MaxDropOnlyHeightCm)
							{
								// 关键斜坡过滤：若 NavMesh 上 TopPt 与 LowPt 本就连续可走通（斜坡），严禁生成假跳链
								if (NavSys)
								{
									FVector NavHitPt;
									if (!UNavigationSystemV1::NavigationRaycast(World, TopPt, LowPt, NavHitPt))
									{
										bFoundDrop = true;
										break;
									}
								}

								const FVector TopInset = ComputeSafeRunupPoint(TopPt, -Dir, TopEdgeInsetCm, 35.0f);
								const FVector LowDrop = ComputeSafeRunupPoint(LowPt, Dir, FMath::Max(0.0f, DropDownLowOffsetCm - 60.0f), 0.0f);

								if (IsArcClear(TopInset, LowDrop))
								{
									FLedgePairCandidate Pair;
									Pair.bIsGap = false;
									Pair.TopInset = TopInset;
									Pair.LowDrop = LowDrop;
									Pair.EdgeTangent2D = FVector2D(-Dir.Y, Dir.X);
									Pair.bHasJumpUp = false;

									if (DropZ <= MaxClimbHeightCm)
									{
										const FVector LowRunup = ComputeSafeRunupPoint(LowPt, Dir, DesiredJumpUpPullback, JumpUpPullbackNarrowFallbackCm);
										if (IsArcClear(LowRunup, TopInset))
										{
											Pair.LowRunup = LowRunup;
											Pair.bHasJumpUp = true;
										}
									}

									Candidates.Add(Pair);
									bFoundDrop = true;
									break;
								}
							}
						}
						if (bFoundDrop)
						{
							break;
						}
					}

					// 情形 B：水平断口（双向 GapLeap，两端对称后撤助跑；同样排除连续斜坡/地板）
					if (Dir.X > 0.5f || Dir.Y > 0.5f)
					{
						for (float GapDist = Step * 1.5f; GapDist <= MaxGapSpanCm; GapDist += Step * 0.75f)
						{
							SampleWalkableColumn(X + Dir.X * GapDist, Y + Dir.Y * GapDist, ColFar);
							FVector OtherPt;
							if (HasSurfaceNearZ(ColFar, TopPt.Z, 90.0f, OtherPt))
							{
								if (NavSys)
								{
									FVector NavHitPt;
									if (!UNavigationSystemV1::NavigationRaycast(World, TopPt, OtherPt, NavHitPt))
									{
										break;
									}
								}
								const FVector EndA = ComputeSafeRunupPoint(TopPt, -Dir, GapLeapPullbackCm, 80.0f);
								const FVector EndB = ComputeSafeRunupPoint(OtherPt, Dir, GapLeapPullbackCm, 80.0f);
								if (IsArcClear(EndA, EndB))
								{
									FLedgePairCandidate GapCand;
									GapCand.bIsGap = true;
									GapCand.GapStart = EndA;
									GapCand.GapEnd = EndB;
									Candidates.Add(GapCand);
								}
								break;
							}
						}
					}
				}
			}
		}
	}

	// 按台沿/断口成对去重：保证每一处被接受的可攀爬台沿必定同时生成 DropDown + JumpUp（零“有上无下”）
	TArray<FLedgePairCandidate> Accepted;
	for (const FLedgePairCandidate& Cand : Candidates)
	{
		const FVector CandAnchor = Cand.bIsGap ? ((Cand.GapStart + Cand.GapEnd) * 0.5f) : Cand.TopInset;
		bool bTooClose = false;
		for (const FLedgePairCandidate& Prev : Accepted)
		{
			if (Prev.bIsGap != Cand.bIsGap)
			{
				continue;
			}
			const FVector PrevAnchor = Prev.bIsGap ? ((Prev.GapStart + Prev.GapEnd) * 0.5f) : Prev.TopInset;
			if (FVector::Dist2D(CandAnchor, PrevAnchor) < MinLinkSpacingCm && FMath::Abs(CandAnchor.Z - PrevAnchor.Z) < 120.0f)
			{
				bTooClose = true;
				break;
			}
		}
		if (!bTooClose)
		{
			Accepted.Add(Cand);
		}
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	int32 JumpIdx = 1;
	int32 DropIdx = 1;
	int32 GapIdx = 1;

	auto SpawnOneLink = [&](const FVector& StartW, const FVector& EndW, ENavLinkDirection::Type DirType, TSubclassOf<UNavArea> AreaCls, const FString& Label)
	{
		const FVector MidWorld = (StartW + EndW) * 0.5f;
		ADoomSmartNavLink* NewLink = World->SpawnActor<ADoomSmartNavLink>(SpawnCls, MidWorld, FRotator::ZeroRotator, SpawnParams);
		if (!NewLink)
		{
			return;
		}
		NewLink->LinkStartRelative = StartW - MidWorld;
		NewLink->LinkEndRelative = EndW - MidWorld;
		NewLink->LinkDirection = DirType;
		NewLink->LinkEnabledAreaClass = AreaCls;
		NewLink->SyncSmartLink();
#if WITH_EDITOR
		NewLink->SetActorLabel(Label);
		NewLink->SetFolderPath(FName(TEXT("AutoNavLinks")));
#endif
		GeneratedLinks.Add(NewLink);
	};

	for (const FLedgePairCandidate& Pair : Accepted)
	{
		if (Pair.bIsGap)
		{
			SpawnOneLink(
				Pair.GapStart,
				Pair.GapEnd,
				ENavLinkDirection::BothWays,
				UNavArea_GapLeap::StaticClass(),
				FString::Printf(TEXT("SmartLink_Gap_%02d"), GapIdx++)
			);
			continue;
		}

		// 将 DropDown 上端点沿台沿切向微错开 45cm，避免与 JumpUp 落点完全重叠
		const FVector DropStart = Pair.bHasJumpUp
			? ComputeSafeRunupPoint(Pair.TopInset, Pair.EdgeTangent2D, 45.0f, 0.0f)
			: Pair.TopInset;
		SpawnOneLink(
			DropStart,
			Pair.LowDrop,
			ENavLinkDirection::LeftToRight,
			UNavArea_DropDown::StaticClass(),
			FString::Printf(TEXT("SmartLink_Drop_%02d"), DropIdx++)
		);

		if (Pair.bHasJumpUp)
		{
			SpawnOneLink(
				Pair.LowRunup,
				Pair.TopInset,
				ENavLinkDirection::LeftToRight,
				UNavArea_JumpUp::StaticClass(),
				FString::Printf(TEXT("SmartLink_JumpUp_%02d"), JumpIdx++)
			);
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[DoomNavLinkAutoBuilder] Scanned %d ledge/gap pairs -> Spawned %d SmartNavLinks (JumpUp=%d, Drop=%d, Gap=%d)."),
		Candidates.Num(), GeneratedLinks.Num(), JumpIdx - 1, DropIdx - 1, GapIdx - 1);
}
