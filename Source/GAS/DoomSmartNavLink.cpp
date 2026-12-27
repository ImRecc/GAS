// Copyright Epic Games, Inc. All Rights Reserved.

#include "DoomSmartNavLink.h"

#include "AIController.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbility.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "DoomBaseCharacter.h"
#include "EnemyMovesetData.h"
#include "Engine/CollisionProfile.h"
#include "UObject/UnrealType.h"
#include "Engine/World.h"
#include "FPSAnimFunctionLibrary.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "NavLinkCustomComponent.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationSystem.h"
#include "TimerManager.h"

// =============================================================================
// ADoomSmartNavLink
// =============================================================================

ADoomSmartNavLink::ADoomSmartNavLink()
{
	PrimaryActorTick.bCanEverTick = false;
	bSmartLinkIsRelevant = true;
	SyncSmartLink();
}

void ADoomSmartNavLink::SyncSmartLink()
{
	PointLinks.Empty();
	bSmartLinkIsRelevant = true;

	if (UNavLinkCustomComponent* Comp = GetSmartLinkComp())
	{
		Comp->SetNavigationRelevancy(true);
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
		VaultAbilityClass = LoadClass<UGameplayAbility>(nullptr, TEXT("/Game/bps/gameplayEffect-Ability/Movements/Vaulting/GA_vault.GA_vault_C"));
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
		for (auto& Pair : ActiveTraversals)
		{
			World->GetTimerManager().ClearTimer(Pair.Value.PollTimerHandle);
		}
	}
	ActiveTraversals.Empty();

	Super::EndPlay(EndPlayReason);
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
			ResumePathFollowing(MovingActor);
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
		ActiveTraversals.Remove(BotChar);
	}

	const float CapsuleHalfH = BotChar->GetCapsuleComponent()
		? BotChar->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()
		: 88.0f;
	const FVector DestCenter = DestinationPoint + FVector(0.0f, 0.0f, CapsuleHalfH);
	const FVector BotLoc = BotChar->GetActorLocation();
	const float HeightDiff = DestCenter.Z - BotLoc.Z;
	const float Dist2D = FVector::Dist2D(BotLoc, DestCenter);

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

	// 2. 高差上下跳、跨断口或 GA_vault 未满足前置射线时：走通用物理抛物线跃迁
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

	FVector LaunchVel = FVector::ZeroVector;
	float FlightTime = 0.0f;
	UFPSAnimFunctionLibrary::CFLF_LaunchCharacterArcToLocation(
		BotChar,
		DestCenter,
		MinArcClearanceCm,
		MaxLaunchSpeed,
		true,
		bDrawDebugRuntime,
		LaunchVel,
		FlightTime
	);

	if (LaunchVel.IsNearlyZero())
	{
		ResumePathFollowing(BotChar);
		return;
	}

	FActiveBotTraversal& State = ActiveTraversals.Add(BotChar);
	State.ElapsedSeconds = 0.0f;
	State.MaxWaitSeconds = FMath::Clamp(FlightTime + 0.35f, 0.40f, 2.20f);
	State.bUsingVault = false;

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
	ACharacter* BotChar = WeakBot.Get();
	UWorld* World = GetWorld();
	if (!BotChar || !IsValid(BotChar) || !World)
	{
		if (World && WeakBot.IsValid())
		{
			if (FActiveBotTraversal* State = ActiveTraversals.Find(WeakBot))
			{
				World->GetTimerManager().ClearTimer(State->PollTimerHandle);
			}
		}
		ActiveTraversals.Remove(WeakBot);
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
	ACharacter* BotChar = WeakBot.Get();
	UWorld* World = GetWorld();
	if (!BotChar || !IsValid(BotChar) || !World)
	{
		if (World)
		{
			if (FActiveBotTraversal* State = ActiveTraversals.Find(WeakBot))
			{
				World->GetTimerManager().ClearTimer(State->PollTimerHandle);
			}
		}
		ActiveTraversals.Remove(WeakBot);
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
	if (UWorld* World = GetWorld())
	{
		if (FActiveBotTraversal* State = ActiveTraversals.Find(BotChar))
		{
			World->GetTimerManager().ClearTimer(State->PollTimerHandle);
		}
	}
	ActiveTraversals.Remove(BotChar);

	if (!BotChar || !IsValid(BotChar))
	{
		return;
	}

	if (ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(BotChar))
	{
		DoomChar->RestoreBallisticMovementParams();
	}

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
						AIC->MoveToActor(Focus, 120.0f, true, true, true, nullptr, true);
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

			// 忽略角色、已生成导航桥与非实体网格
			AActor* HitActor = Hit.GetActor();
			if (HitActor && (HitActor->IsA<APawn>() || HitActor->IsA<ADoomSmartNavLink>() || HitActor->IsA<ADoomNavLinkAutoBuilder>()))
			{
				CurTopZ = Hit.ImpactPoint.Z - 30.0f;
				continue;
			}

			if (Hit.ImpactNormal.Z >= 0.78f)
			{
				// 检查该站立面上方 190cm 是否有实心顶盖（排除墙体夹层）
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

	struct FCandidateLink
	{
		FVector Start;
		FVector End;
		ENavLinkDirection::Type Dir;
		bool bIsGap;
	};

	TArray<FCandidateLink> Candidates;
	const FVector2D CardinalDirs[4] = {
		FVector2D(1.0f, 0.0f),
		FVector2D(-1.0f, 0.0f),
		FVector2D(0.0f, 1.0f),
		FVector2D(0.0f, -1.0f)
	};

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
					// 如果紧邻格同高度依然是地板，说明这里是平坦腹地而非高台边缘，直接跳过
					FVector DummySame;
					if (HasSurfaceNearZ(ColNext, TopPt.Z, 45.0f, DummySame))
					{
						continue;
					}

					// 情形 A：检测高低差边缘（上跳 / 下跳）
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
								if (IsArcClear(TopPt, LowPt))
								{
									FCandidateLink Cand;
									Cand.Start = TopPt;
									Cand.End = LowPt;
									Cand.Dir = (DropZ <= MaxClimbHeightCm) ? ENavLinkDirection::BothWays : ENavLinkDirection::LeftToRight;
									Cand.bIsGap = false;
									Candidates.Add(Cand);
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

					// 情形 B：检测水平断口（例如 330cm 回字形外环断桥），仅朝正向(+X / +Y)配对避免双向重复
					if (Dir.X > 0.5f || Dir.Y > 0.5f)
					{
						for (float GapDist = Step * 1.5f; GapDist <= MaxGapSpanCm; GapDist += Step * 0.75f)
						{
							SampleWalkableColumn(X + Dir.X * GapDist, Y + Dir.Y * GapDist, ColFar);
							FVector OtherPt;
							if (HasSurfaceNearZ(ColFar, TopPt.Z, 90.0f, OtherPt))
							{
								if (IsArcClear(TopPt, OtherPt))
								{
									FCandidateLink Cand;
									Cand.Start = TopPt;
									Cand.End = OtherPt;
									Cand.Dir = ENavLinkDirection::BothWays;
									Cand.bIsGap = true;
									Candidates.Add(Cand);
								}
								break;
							}
						}
					}
				}
			}
		}
	}

	// 按 MinLinkSpacingCm 去重，保留干净简洁的一组跳跃线
	TArray<FCandidateLink> Accepted;
	for (const FCandidateLink& Cand : Candidates)
	{
		const FVector CandMid = (Cand.Start + Cand.End) * 0.5f;
		bool bTooClose = false;
		for (const FCandidateLink& Prev : Accepted)
		{
			const FVector PrevMid = (Prev.Start + Prev.End) * 0.5f;
			if (FVector::Dist2D(CandMid, PrevMid) < MinLinkSpacingCm && FMath::Abs(CandMid.Z - PrevMid.Z) < 120.0f)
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

	int32 Index = 1;
	for (const FCandidateLink& LinkInfo : Accepted)
	{
		const FVector MidWorld = (LinkInfo.Start + LinkInfo.End) * 0.5f;
		ADoomSmartNavLink* NewLink = World->SpawnActor<ADoomSmartNavLink>(SpawnCls, MidWorld, FRotator::ZeroRotator, SpawnParams);
		if (!NewLink)
		{
			continue;
		}

		NewLink->LinkStartRelative = LinkInfo.Start - MidWorld;
		NewLink->LinkEndRelative = LinkInfo.End - MidWorld;
		NewLink->LinkDirection = LinkInfo.Dir;
		NewLink->SyncSmartLink();

#if WITH_EDITOR
		const FString Prefix = LinkInfo.bIsGap ? TEXT("SmartLink_Gap") : (LinkInfo.Dir == ENavLinkDirection::BothWays ? TEXT("SmartLink_Ledge") : TEXT("SmartLink_Drop"));
		NewLink->SetActorLabel(FString::Printf(TEXT("%s_%02d"), *Prefix, Index++));
		NewLink->SetFolderPath(FName(TEXT("AutoNavLinks")));
#endif
		GeneratedLinks.Add(NewLink);
	}

	UE_LOG(LogTemp, Log, TEXT("[DoomNavLinkAutoBuilder] Scanned %d candidates -> Spawned %d SmartNavLinks."), Candidates.Num(), GeneratedLinks.Num());
}
