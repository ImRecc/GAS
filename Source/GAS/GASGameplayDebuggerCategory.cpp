// Copyright Epic Games, Inc. All Rights Reserved.

#include "GASGameplayDebuggerCategory.h"

#if WITH_GAMEPLAY_DEBUGGER

#include "AIController.h"
#include "BotTacticalProfile.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "DoomAttributeSet.h"
#include "DoomBaseCharacter.h"
#include "DrawDebugHelpers.h"
#include "DroneFlightComponent.h"
#include "EnemyCombatDirector.h"
#include "EnemyMovesetData.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Navigation/PathFollowingComponent.h"
#include "SpiderSwarmMovementComponent.h"

namespace
{
	FString MoveStatusToString(EPathFollowingStatus::Type Status)
	{
		switch (Status)
		{
		case EPathFollowingStatus::Idle:    return TEXT("Idle");
		case EPathFollowingStatus::Waiting: return TEXT("Waiting");
		case EPathFollowingStatus::Paused:  return TEXT("Paused");
		case EPathFollowingStatus::Moving:  return TEXT("Moving");
		default:                            return TEXT("Unknown");
		}
	}

	FString MoveStyleToString(const AActor* BotActor)
	{
		if (!BotActor)
		{
			return TEXT("N/A");
		}
		if (const FProperty* Prop = FindFProperty<FProperty>(BotActor->GetClass(), TEXT("MoveStyle")))
		{
			const void* ValPtr = Prop->ContainerPtrToValuePtr<void>(BotActor);
			uint8 RawVal = 0;
			if (const FEnumProperty* EnumProp = CastField<FEnumProperty>(Prop))
			{
				if (const FNumericProperty* Under = EnumProp->GetUnderlyingProperty())
				{
					RawVal = static_cast<uint8>(Under->GetUnsignedIntPropertyValue(ValPtr));
				}
			}
			else if (const FByteProperty* ByteProp = CastField<FByteProperty>(Prop))
			{
				RawVal = ByteProp->GetPropertyValue(ValPtr);
			}
			switch (static_cast<EEnemyMoveStyle>(RawVal))
			{
			case EEnemyMoveStyle::Stationary:    return TEXT("Stationary");
			case EEnemyMoveStyle::Chase:         return TEXT("Chase");
			case EEnemyMoveStyle::Skirmish:      return TEXT("Skirmish");
			case EEnemyMoveStyle::CoverSkirmish: return TEXT("CoverSkirmish");
			default:                             return FString::Printf(TEXT("Raw(%u)"), RawVal);
			}
		}
		return TEXT("N/A");
	}

	AActor* ResolveBestDebugBot(APlayerController* OwnerPC, AActor* DebugActor)
	{
		if (DebugActor && DebugActor != (OwnerPC ? OwnerPC->GetPawn() : nullptr))
		{
			if (const APawn* DebugPawn = Cast<APawn>(DebugActor))
			{
				if (!DebugPawn->IsPlayerControlled() && Cast<AAIController>(DebugPawn->GetController()))
				{
					return DebugActor;
				}
			}
		}

		if (!OwnerPC || !OwnerPC->GetWorld())
		{
			return nullptr;
		}

		FVector ViewLoc = FVector::ZeroVector;
		FRotator ViewRot = FRotator::ZeroRotator;
		OwnerPC->GetPlayerViewPoint(ViewLoc, ViewRot);
		const FVector ViewDir = ViewRot.Vector();

		AActor* BestBot = nullptr;
		float BestScore = -FLT_MAX;
		for (TActorIterator<APawn> It(OwnerPC->GetWorld()); It; ++It)
		{
			APawn* Cand = *It;
			if (!Cand || Cand->IsPlayerControlled() || !Cast<AAIController>(Cand->GetController()))
			{
				continue;
			}
			const FVector ToBot = Cand->GetActorLocation() - ViewLoc;
			const float Dist = ToBot.Size();
			if (Dist < 1.0f || Dist > 6000.0f)
			{
				continue;
			}
			const float Align = FVector::DotProduct(ViewDir, ToBot / Dist);
			const float Score = Align * 100.0f - Dist * 0.005f;
			if (Score > BestScore)
			{
				BestScore = Score;
				BestBot = Cand;
			}
		}
		return BestBot;
	}
}

void FGameplayDebuggerCategory_GASAI::FDebugSnapshot::Serialize(FArchive& Ar)
{
	Ar << bHasBot;
	Ar << BotName;
	Ar << BotClass;
	Ar << BotLocation;
	Ar << Health;
	Ar << MaxHealth;
	Ar << bIsDead;
	Ar << MoveStyle;
	Ar << MoveStatus;
	Ar << Speed2D;
	Ar << MaxWalkSpeed;
	Ar << NoLOSDuration;
	Ar << bHasAttackToken;
	Ar << DirectorSummary;
	Ar << ActiveTags;
	Ar << ActiveAbilities;
	Ar << PlayingMontage;
	Ar << bHasDroneFlight;
	Ar << DroneMode;
	Ar << bAeonixPending;
	Ar << DroneGoal;
	Ar << ChargePoiseCur;
	Ar << ChargePoiseMax;
	Ar << Phase2Summary;
	Ar << SquadRole;
	Ar << TacticalProfileName;
	Ar << SquadNoLOS;
	Ar << GrenadeCD;
	Ar << bPostShotCover;
	Ar << SummonedCount;
	Ar << bHasValidLKP;
	Ar << LKPLocation;
}

FGameplayDebuggerCategory_GASAI::FGameplayDebuggerCategory_GASAI()
{
	bShowOnlyWithDebugActor = false;
	SetDataPackReplication<FDebugSnapshot>(&DataPack);
}

TSharedRef<FGameplayDebuggerCategory> FGameplayDebuggerCategory_GASAI::MakeInstance()
{
	return MakeShareable(new FGameplayDebuggerCategory_GASAI());
}

void FGameplayDebuggerCategory_GASAI::CollectData(APlayerController* OwnerPC, AActor* DebugActor)
{
	DataPack = FDebugSnapshot();

	UWorld* World = OwnerPC ? OwnerPC->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}

	if (const UEnemyCombatDirector* Director = World->GetSubsystem<UEnemyCombatDirector>())
	{
		DataPack.DirectorSummary = Director->GetActiveTokenDebugString();
		DataPack.SquadNoLOS = Director->GetSquadNoLOSSeconds();
		DataPack.GrenadeCD = Director->GetFlushGrenadeCooldownRemaining();
		DataPack.LKPLocation = Director->GetLastKnownPlayerPos(DataPack.bHasValidLKP);
		DataPack.SummonedCount = Director->GetActiveSummonedDroneCount(nullptr);
	}

	AActor* Bot = ResolveBestDebugBot(OwnerPC, DebugActor);
	if (!Bot)
	{
		return;
	}

	DataPack.bHasBot = true;
	DataPack.BotName = Bot->GetActorNameOrLabel();
	DataPack.BotClass = Bot->GetClass()->GetName();
	DataPack.BotLocation = Bot->GetActorLocation();
	DataPack.MoveStyle = MoveStyleToString(Bot);

	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Bot))
	{
		DataPack.bIsDead = DoomChar->bIsDead;
		DataPack.ChargePoiseCur = DoomChar->GetAccumulatedChargeInterruptDamage();
		DataPack.ChargePoiseMax = DoomChar->ChargeInterruptDamageThreshold;
		DataPack.TacticalProfileName = DoomChar->TacticalProfile ? DoomChar->TacticalProfile->GetName() : TEXT("None");
		DataPack.bPostShotCover = DoomChar->IsInPostShotCoverWindow();
	}

	if (const APawn* BotPawn = Cast<APawn>(Bot))
	{
		DataPack.Speed2D = BotPawn->GetVelocity().Size2D();
		if (const AAIController* AIC = Cast<AAIController>(BotPawn->GetController()))
		{
			DataPack.MoveStatus = MoveStatusToString(AIC->GetMoveStatus());
		}
	}

	if (const ACharacter* BotChar = Cast<ACharacter>(Bot))
	{
		if (const UCharacterMovementComponent* CMC = BotChar->GetCharacterMovement())
		{
			DataPack.MaxWalkSpeed = CMC->IsFlying() ? CMC->MaxFlySpeed : CMC->MaxWalkSpeed;
		}
		if (const USkeletalMeshComponent* Mesh = BotChar->GetMesh())
		{
			if (const UAnimInstance* AnimInst = Mesh->GetAnimInstance())
			{
				if (UAnimMontage* ActiveMontage = AnimInst->GetCurrentActiveMontage())
				{
					FString SlotName = TEXT("None");
					if (ActiveMontage->SlotAnimTracks.Num() > 0)
					{
						SlotName = ActiveMontage->SlotAnimTracks[0].SlotName.ToString();
					}
					DataPack.PlayingMontage = FString::Printf(TEXT("%s (%s)"), *ActiveMontage->GetName(), *SlotName);
				}
				else
				{
					DataPack.PlayingMontage = TEXT("None");
				}
			}
		}
	}

	if (UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Bot))
	{
		if (const UDoomAttributeSet* Attr = ASC->GetSet<UDoomAttributeSet>())
		{
			DataPack.Health = Attr->GetHealth();
			DataPack.MaxHealth = Attr->GetMaxHealth();
		}

		FGameplayTagContainer OwnedTags;
		ASC->GetOwnedGameplayTags(OwnedTags);
		DataPack.ActiveTags = OwnedTags.ToStringSimple();

		TArray<FString> ActiveGANames;
		for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
		{
			if (Spec.IsActive() && Spec.Ability)
			{
				ActiveGANames.Add(Spec.Ability->GetClass()->GetName());
			}
		}
		DataPack.ActiveAbilities = ActiveGANames.Num() > 0 ? FString::Join(ActiveGANames, TEXT(", ")) : TEXT("None");
	}

	if (const UEnemyCombatDirector* Director = World->GetSubsystem<UEnemyCombatDirector>())
	{
		DataPack.bHasAttackToken = Director->HasAttackToken(Bot);
		DataPack.NoLOSDuration = Director->GetBotNoLOSDuration(Bot);
		DataPack.SquadRole = UEnum::GetValueAsString(Director->GetAssignedSquadRole(Bot));
	}

	if (const UDroneFlightComponent* FlightComp = Bot->FindComponentByClass<UDroneFlightComponent>())
	{
		DataPack.bHasDroneFlight = true;
		DataPack.DroneMode = UEnum::GetValueAsString(FlightComp->GetCurrentFlightMode());
		DataPack.bAeonixPending = FlightComp->IsAeonixPathPending();
		DataPack.DroneGoal = FlightComp->GetCurrentGoalLocation();
		if (FlightComp->bIsKamikazeDrone)
		{
			DataPack.Phase2Summary = FString::Printf(
				TEXT("Kamikaze=%s Trig=%.0fcm Feint=%.2fs"),
				*UEnum::GetValueAsString(FlightComp->GetKamikazeArchetype()),
				FlightComp->GetActiveKamikazeTriggerDistCm(),
				FlightComp->GetOrbitFeintRemainingSec());
		}
		else
		{
			DataPack.Phase2Summary = FString::Printf(
				TEXT("Style=%s LocalNoLOS=%.2fs"),
				*UEnum::GetValueAsString(FlightComp->GetHarasserStyle()),
				FlightComp->GetLocalNoLOSSeconds());
		}
	}
	else if (const USpiderSwarmMovementComponent* SpiderComp = Bot->FindComponentByClass<USpiderSwarmMovementComponent>())
	{
		DataPack.Phase2Summary = FString::Printf(
			TEXT("SpiderVariant=%s"),
			*UEnum::GetValueAsString(SpiderComp->GetSpiderVariant()));
	}
}

void FGameplayDebuggerCategory_GASAI::DrawData(APlayerController* OwnerPC, FGameplayDebuggerCanvasContext& CanvasContext)
{
	CanvasContext.Printf(TEXT("{yellow}Director Tokens:{white} %s | SquadNoLOS=%.1fs | GrenCD=%.1fs | Summoned=%d"),
		*DataPack.DirectorSummary, DataPack.SquadNoLOS, DataPack.GrenadeCD, DataPack.SummonedCount);
	if (DataPack.bHasValidLKP)
	{
		if (UWorld* World = OwnerPC ? OwnerPC->GetWorld() : nullptr)
		{
			DrawDebugSphere(World, DataPack.LKPLocation + FVector(0.0f, 0.0f, 50.0f), 34.0f, 10, FColor::Orange, false, 0.1f, 0, 2.2f);
		}
	}
	if (!DataPack.bHasBot)
	{
		CanvasContext.Printf(TEXT("{grey}No AI bot under crosshair / nearby."));
		return;
	}

	CanvasContext.Printf(TEXT("{cyan}Bot:{white} %s ({yellow}%s{white}) | Dead=%s | HP=%.0f/%.0f"),
		*DataPack.BotName,
		*DataPack.BotClass,
		DataPack.bIsDead ? TEXT("TRUE") : TEXT("false"),
		DataPack.Health,
		DataPack.MaxHealth);

	CanvasContext.Printf(TEXT("{cyan}Move:{white} Style=%s | Status=%s | Spd2D=%.0f / Max=%.0f | Token=%s | NoLOS=%.2fs"),
		*DataPack.MoveStyle,
		*DataPack.MoveStatus,
		DataPack.Speed2D,
		DataPack.MaxWalkSpeed,
		DataPack.bHasAttackToken ? TEXT("{green}YES{white}") : TEXT("no"),
		DataPack.NoLOSDuration);

	CanvasContext.Printf(TEXT("{cyan}Active GA:{white} %s | {cyan}Montage:{white} %s"),
		*DataPack.ActiveAbilities,
		*DataPack.PlayingMontage);

	CanvasContext.Printf(TEXT("{cyan}Tags:{white} %s"), *DataPack.ActiveTags);

	if (DataPack.ChargePoiseMax > 0.0f)
	{
		CanvasContext.Printf(TEXT("{cyan}ChargePoise:{white} %.1f / %.1f"), DataPack.ChargePoiseCur, DataPack.ChargePoiseMax);
	}
	if (!DataPack.Phase2Summary.IsEmpty())
	{
		CanvasContext.Printf(TEXT("{green}Phase2:{white} %s"), *DataPack.Phase2Summary);
	}
	CanvasContext.Printf(TEXT("{cyan}Phase3:{white} Role=%s | Profile=%s | PostShotCover=%s"),
		*DataPack.SquadRole,
		*DataPack.TacticalProfileName,
		DataPack.bPostShotCover ? TEXT("{yellow}YES{white}") : TEXT("no"));

	if (DataPack.bHasDroneFlight)
	{
		CanvasContext.Printf(TEXT("{green}Drone:{white} Mode=%s | AeonixPending=%s | Goal=%s"),
			*DataPack.DroneMode,
			DataPack.bAeonixPending ? TEXT("YES") : TEXT("no"),
			*DataPack.DroneGoal.ToCompactString());
		if (UWorld* World = OwnerPC ? OwnerPC->GetWorld() : nullptr)
		{
			DrawDebugSphere(World, DataPack.DroneGoal, 28.0f, 8, FColor::Cyan, false, 0.1f, 0, 2.0f);
			DrawDebugLine(World, DataPack.BotLocation, DataPack.DroneGoal, FColor::Cyan, false, 0.1f, 0, 1.5f);
		}
	}

	if (UWorld* World = OwnerPC ? OwnerPC->GetWorld() : nullptr)
	{
		DrawDebugSphere(World, DataPack.BotLocation + FVector(0.0f, 0.0f, 120.0f), 22.0f, 8, FColor::Yellow, false, 0.1f, 0, 2.0f);
	}
}

#endif // WITH_GAMEPLAY_DEBUGGER
