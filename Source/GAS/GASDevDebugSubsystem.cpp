// Copyright Epic Games, Inc. All Rights Reserved.

#include "GASDevDebugSubsystem.h"

#include "AIController.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "BrainComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DoomAttributeSet.h"
#include "DoomBaseCharacter.h"
#include "DrawDebugHelpers.h"
#include "DroneFlightComponent.h"
#include "EnemyCombatDirector.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationSystem.h"
#include "PlaytestTelemetryRecorder.h"
#include "SpiderSwarmMovementComponent.h"

bool UGASDevDebugSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
#if UE_BUILD_SHIPPING
	return false;
#else
	if (const UWorld* World = Cast<UWorld>(Outer))
	{
		return World->IsGameWorld();
	}
	return false;
#endif
}

void UGASDevDebugSubsystem::Deinitialize()
{
	ForcedIntentMap.Empty();
	FrozenBots.Empty();
	Super::Deinitialize();
}

TStatId UGASDevDebugSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UGASDevDebugSubsystem, STATGROUP_Tickables);
}

bool UGASDevDebugSubsystem::TryGetForcedIntent(const AActor* BotActor, EEnemyTacticalIntent& OutIntent) const
{
	if (!BotActor)
	{
		return false;
	}
	if (const EEnemyTacticalIntent* Found = ForcedIntentMap.Find(TWeakObjectPtr<AActor>(const_cast<AActor*>(BotActor))))
	{
		OutIntent = *Found;
		return true;
	}
	return false;
}

void UGASDevDebugSubsystem::SetForcedIntent(AActor* BotActor, EEnemyTacticalIntent Intent)
{
	if (!IsValid(BotActor))
	{
		return;
	}
	ForcedIntentMap.Add(BotActor, Intent);
}

void UGASDevDebugSubsystem::ClearForcedIntent(AActor* BotActor)
{
	if (!BotActor)
	{
		ForcedIntentMap.Empty();
		return;
	}
	ForcedIntentMap.Remove(BotActor);
}

void UGASDevDebugSubsystem::SetBotFrozen(AActor* BotActor, bool bFrozen)
{
	if (!IsValid(BotActor))
	{
		return;
	}

	APawn* Pawn = Cast<APawn>(BotActor);
	AAIController* AIC = Pawn ? Cast<AAIController>(Pawn->GetController()) : nullptr;

	if (bFrozen)
	{
		FrozenBots.Add(BotActor);
		if (AIC)
		{
			AIC->StopMovement();
			if (UBrainComponent* Brain = AIC->GetBrainComponent())
			{
				Brain->PauseLogic(TEXT("DevFreeze"));
			}
		}
		if (ACharacter* Char = Cast<ACharacter>(BotActor))
		{
			if (UCharacterMovementComponent* CMC = Char->GetCharacterMovement())
			{
				CMC->StopMovementImmediately();
			}
		}
		BotActor->SetActorTickEnabled(false);
		if (UDroneFlightComponent* Flight = BotActor->FindComponentByClass<UDroneFlightComponent>())
		{
			Flight->SetComponentTickEnabled(false);
		}
	}
	else
	{
		FrozenBots.Remove(BotActor);
		BotActor->SetActorTickEnabled(true);
		if (UDroneFlightComponent* Flight = BotActor->FindComponentByClass<UDroneFlightComponent>())
		{
			Flight->SetComponentTickEnabled(true);
		}
		if (AIC)
		{
			if (UBrainComponent* Brain = AIC->GetBrainComponent())
			{
				Brain->ResumeLogic(TEXT("DevUnfreeze"));
			}
		}
	}
}

void UGASDevDebugSubsystem::SetOverlayEnabled(bool bEnabled, const FString& FilterName)
{
	bDrawOverlay = bEnabled;
	DrawFilter = FilterName.IsEmpty() ? TEXT("all") : FilterName.ToLower();
}

void UGASDevDebugSubsystem::Tick(float DeltaTime)
{
#if !UE_BUILD_SHIPPING
	if (!bDrawOverlay)
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// 约 10Hz 刷新，避免每帧 DrawDebugString 拖累帧率
	OverlayAccumSec += DeltaTime;
	if (OverlayAccumSec < 0.10f)
	{
		return;
	}
	constexpr float DrawDuration = 0.12f;
	OverlayAccumSec = 0.0f;

	const bool bShowAll = (DrawFilter == TEXT("all"));
	const bool bShowIntent = bShowAll || DrawFilter == TEXT("intent");
	const bool bShowDrone = bShowAll || DrawFilter == TEXT("drone");
	const bool bShowNav = bShowAll || DrawFilter == TEXT("nav");
	const bool bShowAnim = bShowAll || DrawFilter == TEXT("anim");

	const UEnemyCombatDirector* Director = World->GetSubsystem<UEnemyCombatDirector>();
	if (Director && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(912301, 0.15f, FColor::Yellow,
			FString::Printf(TEXT("[GAS AI] %s | Filter=%s"), *Director->GetActiveTokenDebugString(), *DrawFilter));
	}

	for (TActorIterator<APawn> It(World); It; ++It)
	{
		APawn* Bot = *It;
		if (!Bot || Bot->IsPlayerControlled() || !Cast<AAIController>(Bot->GetController()))
		{
			continue;
		}
		if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Bot); DoomChar && DoomChar->bIsDead)
		{
			continue;
		}

		const FVector Loc = Bot->GetActorLocation();
		const AAIController* AIC = Cast<AAIController>(Bot->GetController());

		FString MoveStatusStr = TEXT("?");
		if (AIC)
		{
			const EPathFollowingStatus::Type St = AIC->GetMoveStatus();
			MoveStatusStr = (St == EPathFollowingStatus::Idle) ? TEXT("Idle")
				: (St == EPathFollowingStatus::Moving) ? TEXT("Move")
				: (St == EPathFollowingStatus::Waiting) ? TEXT("Wait")
				: TEXT("Pause");
		}

		FString Line = FString::Printf(TEXT("%s"), *Bot->GetClass()->GetName());
		if (bShowNav || bShowAll)
		{
			float MaxSpd = 0.0f;
			if (const ACharacter* Char = Cast<ACharacter>(Bot))
			{
				if (const UCharacterMovementComponent* CMC = Char->GetCharacterMovement())
				{
					MaxSpd = CMC->IsFlying() ? CMC->MaxFlySpeed : CMC->MaxWalkSpeed;
				}
			}
			const float NoLOS = Director ? Director->GetBotNoLOSDuration(Bot) : 0.0f;
			Line += FString::Printf(TEXT("\nSpd=%.0f/%.0f %s NoLOS=%.1fs"), Bot->GetVelocity().Size2D(), MaxSpd, *MoveStatusStr, NoLOS);
		}
		if (bShowIntent && Director)
		{
			EEnemyTacticalIntent Forced;
			const FString ForcedStr = TryGetForcedIntent(Bot, Forced) ? FString::Printf(TEXT(" [FORCED:%s]"), *UEnum::GetValueAsString(Forced)) : TEXT("");
			const FString RoleStr = UEnum::GetValueAsString(Director->GetAssignedSquadRole(Bot)).Replace(TEXT("EBotSquadRole::"), TEXT(""));
			const ADoomBaseCharacter* DoomBot = Cast<ADoomBaseCharacter>(Bot);
			const int32 bPSC = (DoomBot && DoomBot->IsInPostShotCoverWindow()) ? 1 : 0;
			Line += FString::Printf(TEXT("\nTok=%d Role=%s PSC=%d%s"), Director->HasAttackToken(Bot) ? 1 : 0, *RoleStr, bPSC, *ForcedStr);
		}
		if (bShowAnim)
		{
			if (const ACharacter* Char = Cast<ACharacter>(Bot))
			{
				if (const USkeletalMeshComponent* Mesh = Char->GetMesh())
				{
					if (const UAnimInstance* AnimInst = Mesh->GetAnimInstance())
					{
						if (UAnimMontage* M = AnimInst->GetCurrentActiveMontage())
						{
							const FString Slot = M->SlotAnimTracks.Num() > 0 ? M->SlotAnimTracks[0].SlotName.ToString() : TEXT("None");
							Line += FString::Printf(TEXT("\nAnim=%s(%s)"), *M->GetName(), *Slot);
						}
					}
				}
			}
		}
		if (bShowDrone)
		{
			if (const UDroneFlightComponent* Flight = Bot->FindComponentByClass<UDroneFlightComponent>())
			{
				const FVector Goal = Flight->GetCurrentGoalLocation();
				Line += FString::Printf(TEXT("\nDrone=%s AeonixPend=%d"),
					*UEnum::GetValueAsString(Flight->GetCurrentFlightMode()),
					Flight->IsAeonixPathPending() ? 1 : 0);
				if (!Goal.IsNearlyZero())
				{
					DrawDebugLine(World, Loc, Goal, FColor::Cyan, false, DrawDuration, 0, 1.5f);
					DrawDebugSphere(World, Goal, 24.0f, 8, FColor::Cyan, false, DrawDuration, 0, 1.5f);
				}
				const TArray<FVector>& WPs = Flight->GetAeonixWaypoints();
				for (int32 i = 1; i < WPs.Num(); ++i)
				{
					DrawDebugLine(World, WPs[i - 1], WPs[i], FColor::Green, false, DrawDuration, 0, 1.2f);
				}
			}
		}

		DrawDebugString(World, Loc + FVector(0.0f, 0.0f, 125.0f), Line, nullptr, FColor::White, DrawDuration, true, 0.95f);
	}
#endif
}

AActor* UGASDevDebugSubsystem::FindTargetBotForConsole(UWorld* World)
{
	if (!World)
	{
		return nullptr;
	}

	APlayerController* PC = UGameplayStatics::GetPlayerController(World, 0);
	FVector ViewLoc = FVector::ZeroVector;
	FRotator ViewRot = FRotator::ZeroRotator;
	if (PC)
	{
		PC->GetPlayerViewPoint(ViewLoc, ViewRot);
	}
	const FVector ViewDir = ViewRot.Vector();

	AActor* BestBot = nullptr;
	float BestScore = -FLT_MAX;
	for (TActorIterator<APawn> It(World); It; ++It)
	{
		APawn* Cand = *It;
		if (!Cand || Cand->IsPlayerControlled() || !Cast<AAIController>(Cand->GetController()))
		{
			continue;
		}
		if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(Cand); DoomChar && DoomChar->bIsDead)
		{
			continue;
		}
		const FVector ToBot = Cand->GetActorLocation() - ViewLoc;
		const float Dist = ToBot.Size();
		if (Dist < 1.0f)
		{
			continue;
		}
		const float Align = FVector::DotProduct(ViewDir, ToBot / Dist);
		const float Score = Align * 120.0f - Dist * 0.01f;
		if (Score > BestScore)
		{
			BestScore = Score;
			BestBot = Cand;
		}
	}
	return BestBot;
}

namespace
{
	bool SpawnBotByAliasImpl(UWorld* World, const FString& Alias, float DistanceCm, int32 Count, FString& OutMessage)
	{
		if (!World)
		{
			OutMessage = TEXT("No active game world (run inside PIE or game).");
			return false;
		}

		const FString Key = Alias.ToLower();
		const TCHAR* AssetPath = nullptr;
		bool bIsDrone = false;

		if (Key == TEXT("spider"))         { AssetPath = TEXT("/Game/bps/BP_enemy_Spider.BP_enemy_Spider_C"); }
		else if (Key == TEXT("harasser"))  { AssetPath = TEXT("/Game/bps/BP_enemy_Drone_Harasser.BP_enemy_Drone_Harasser_C"); bIsDrone = true; }
		else if (Key == TEXT("kamikaze"))  { AssetPath = TEXT("/Game/bps/BP_enemy_Drone_Kamikaze.BP_enemy_Drone_Kamikaze_C"); bIsDrone = true; }
		else if (Key == TEXT("melee"))     { AssetPath = TEXT("/Game/bps/BP_enemy_Grunt_Melee.BP_enemy_Grunt_Melee_C"); }
		else if (Key == TEXT("ranged"))    { AssetPath = TEXT("/Game/bps/BP_enemy_Grunt_Ranged.BP_enemy_Grunt_Ranged_C"); }
		else if (Key == TEXT("turret"))    { AssetPath = TEXT("/Game/bps/BP_enemy_Grunt_Turret.BP_enemy_Grunt_Turret_C"); }
		else if (Key == TEXT("sniper"))    { AssetPath = TEXT("/Game/bps/BP_enemy_Mech_Sniper.BP_enemy_Mech_Sniper_C"); }
		else if (Key == TEXT("elite"))     { AssetPath = TEXT("/Game/bps/BP_Bot_Elite_Vanguard.BP_Bot_Elite_Vanguard_C"); }
		else
		{
			OutMessage = FString::Printf(TEXT("Unknown alias '%s'. Valid aliases: spider, harasser, kamikaze, melee, ranged, turret, sniper, elite"), *Alias);
			return false;
		}

		UClass* BotClass = LoadClass<APawn>(nullptr, AssetPath);
		if (!BotClass)
		{
			OutMessage = FString::Printf(TEXT("Failed to load class: %s"), AssetPath);
			return false;
		}

		APlayerController* PC = UGameplayStatics::GetPlayerController(World, 0);
		FVector BaseLoc = FVector::ZeroVector;
		FRotator BaseRot = FRotator::ZeroRotator;
		if (PC)
		{
			PC->GetPlayerViewPoint(BaseLoc, BaseRot);
		}
		else if (APawn* P = UGameplayStatics::GetPlayerPawn(World, 0))
		{
			BaseLoc = P->GetActorLocation();
			BaseRot = P->GetActorRotation();
		}

		const FVector Fwd2D = BaseRot.Vector().GetSafeNormal2D().IsNearlyZero() ? FVector::ForwardVector : BaseRot.Vector().GetSafeNormal2D();
		const FVector Right2D(-Fwd2D.Y, Fwd2D.X, 0.0f);
		const int32 SafeCount = FMath::Clamp(Count, 1, 12);
		const float SafeDist = FMath::Clamp(DistanceCm, 200.0f, 4500.0f);
		UNavigationSystemV1* NavSys = UNavigationSystemV1::GetCurrent(World);

		int32 Spawned = 0;
		for (int32 i = 0; i < SafeCount; ++i)
		{
			const float Lateral = (i - (SafeCount - 1) * 0.5f) * 180.0f;
			FVector SpawnLoc = BaseLoc + Fwd2D * SafeDist + Right2D * Lateral;
			if (bIsDrone)
			{
				SpawnLoc.Z = BaseLoc.Z + 260.0f;
			}
			else
			{
				FHitResult GroundHit;
				FCollisionQueryParams Params(SCENE_QUERY_STAT(DevBotSpawn), false);
				if (PC && PC->GetPawn())
				{
					Params.AddIgnoredActor(PC->GetPawn());
				}
				if (World->LineTraceSingleByChannel(GroundHit, SpawnLoc + FVector(0, 0, 500.0f), SpawnLoc - FVector(0, 0, 1200.0f), ECC_WorldStatic, Params))
				{
					SpawnLoc = GroundHit.ImpactPoint + FVector(0, 0, 100.0f);
				}
				if (NavSys)
				{
					FNavLocation Projected;
					if (NavSys->ProjectPointToNavigation(SpawnLoc, Projected, FVector(300.0f, 300.0f, 400.0f)))
					{
						SpawnLoc = Projected.Location + FVector(0, 0, 96.0f);
					}
				}
			}

			const FRotator SpawnRot(0.0f, (BaseLoc - SpawnLoc).Rotation().Yaw, 0.0f);
			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

			if (APawn* NewBot = World->SpawnActor<APawn>(BotClass, SpawnLoc, SpawnRot, SpawnParams))
			{
				if (!NewBot->GetController())
				{
					NewBot->SpawnDefaultController();
				}
				++Spawned;
			}
		}

		if (Spawned > 0)
		{
			OutMessage = FString::Printf(TEXT("Spawned %d x %s at dist=%.0fcm"), Spawned, *Key, SafeDist);
			if (DistanceCm > 0.0f && DistanceCm < 200.0f)
			{
				OutMessage += FString::Printf(TEXT(" (clamped from %.0f to 200cm; unit is cm, e.g. 900 = 9m)"), DistanceCm);
			}
			return true;
		}

		OutMessage = FString::Printf(TEXT("SpawnActor failed for %s at dist=%.0fcm"), *Key, SafeDist);
		return false;
	}
}

bool UGASDevDebugSubsystem::SpawnBotByAlias(UWorld* World, const FString& Alias, float DistanceCm, int32 Count)
{
	FString OutMessage;
	const bool bOK = SpawnBotByAliasImpl(World, Alias, DistanceCm, Count, OutMessage);
	if (bOK)
	{
		UE_LOG(LogTemp, Log, TEXT("[gas.bot.spawn] %s"), *OutMessage);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[gas.bot.spawn] %s"), *OutMessage);
	}
	return bOK;
}

#if !UE_BUILD_SHIPPING

namespace GASDevDebugConsole
{
	static void PrintDevMsg(FOutputDevice& Ar, const FString& Msg, FColor Color = FColor::Cyan)
	{
		TArray<FString> Lines;
		Msg.ParseIntoArrayLines(Lines, false);
		if (Lines.Num() == 0)
		{
			Ar.Logf(TEXT("[GASDev] %s"), *Msg);
		}
		else
		{
			for (const FString& Line : Lines)
			{
				Ar.Logf(TEXT("[GASDev] %s"), *Line);
			}
		}
		UE_LOG(LogTemp, Log, TEXT("[GASDev] %s"), *Msg);
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 3.5f, Color, FString::Printf(TEXT("[GASDev] %s"), *Msg));
		}
	}

	static TArray<FString> NormalizeArgs(const TArray<FString>& RawArgs)
	{
		TArray<FString> Out;
		for (const FString& Raw : RawArgs)
		{
			FString Clean = Raw;
			Clean.ReplaceInline(TEXT("<"), TEXT(" "));
			Clean.ReplaceInline(TEXT(">"), TEXT(" "));
			Clean.ReplaceInline(TEXT("["), TEXT(" "));
			Clean.ReplaceInline(TEXT("]"), TEXT(" "));
			Clean.ReplaceInline(TEXT("\""), TEXT(""));

			TArray<FString> Parts;
			Clean.ParseIntoArrayWS(Parts);
			for (FString& Part : Parts)
			{
				Part.TrimStartAndEndInline();
				if (!Part.IsEmpty())
				{
					Out.Add(Part);
				}
			}
		}
		return Out;
	}

	static bool StripKeyPrefix(const FString& Token, const TCHAR* KeyName, FString& OutVal)
	{
		const FString Prefix = FString::Printf(TEXT("%s="), KeyName);
		if (Token.StartsWith(Prefix, ESearchCase::IgnoreCase))
		{
			OutVal = Token.Mid(Prefix.Len());
			return true;
		}
		return false;
	}

	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdBotSpawn(
		TEXT("gas.bot.spawn"),
		TEXT("Example: gas.bot.spawn spider 900 1  (aliases: spider|harasser|kamikaze|melee|ranged|turret|sniper|elite; dist in cm)"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& RawArgs, UWorld* World, FOutputDevice& Ar)
		{
			const TArray<FString> Args = NormalizeArgs(RawArgs);
			if (!World)
			{
				PrintDevMsg(Ar, TEXT("No active game world (run inside PIE or game)."), FColor::Red);
				return;
			}
			if (Args.Num() < 1)
			{
				PrintDevMsg(Ar, TEXT("Example: gas.bot.spawn spider 900 1  (aliases: spider|harasser|kamikaze|melee|ranged|turret|sniper|elite; dist in cm)"), FColor::Yellow);
				return;
			}

			FString Alias;
			float Dist = 900.0f;
			int32 Count = 1;
			bool bDistSet = false;
			bool bCountSet = false;

			for (const FString& Token : Args)
			{
				FString Val;
				if (StripKeyPrefix(Token, TEXT("alias"), Val) || StripKeyPrefix(Token, TEXT("type"), Val))
				{
					Alias = Val;
				}
				else if (StripKeyPrefix(Token, TEXT("dist"), Val))
				{
					Dist = FCString::Atof(*Val);
					bDistSet = true;
				}
				else if (StripKeyPrefix(Token, TEXT("count"), Val))
				{
					Count = FCString::Atoi(*Val);
					bCountSet = true;
				}
				else if (Alias.IsEmpty())
				{
					Alias = Token;
				}
				else if (!bDistSet)
				{
					Dist = FCString::Atof(*Token);
					bDistSet = true;
				}
				else if (!bCountSet)
				{
					Count = FCString::Atoi(*Token);
					bCountSet = true;
				}
			}

			if (Alias.IsEmpty())
			{
				PrintDevMsg(Ar, TEXT("Example: gas.bot.spawn spider 900 1  (aliases: spider|harasser|kamikaze|melee|ranged|turret|sniper|elite; dist in cm)"), FColor::Yellow);
				return;
			}

			FString OutMsg;
			const bool bOK = SpawnBotByAliasImpl(World, Alias, Dist, Count, OutMsg);
			PrintDevMsg(Ar, OutMsg, bOK ? FColor::Green : FColor::Red);
		}));

	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdBotClear(
		TEXT("gas.bot.clear"),
		TEXT("Example: gas.bot.clear 0  (optional: keepNearest=1)"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& RawArgs, UWorld* World, FOutputDevice& Ar)
		{
			if (!World)
			{
				PrintDevMsg(Ar, TEXT("No active game world (run inside PIE or game)."), FColor::Red);
				return;
			}
			const TArray<FString> Args = NormalizeArgs(RawArgs);
			bool bKeepNearest = false;
			if (Args.Num() >= 1)
			{
				FString Val;
				if (StripKeyPrefix(Args[0], TEXT("keepNearest"), Val))
				{
					bKeepNearest = (FCString::Atoi(*Val) != 0);
				}
				else
				{
					bKeepNearest = (FCString::Atoi(*Args[0]) != 0);
				}
			}
			AActor* KeepActor = bKeepNearest ? UGASDevDebugSubsystem::FindTargetBotForConsole(World) : nullptr;
			int32 Destroyed = 0;
			TArray<APawn*> ToDestroy;
			for (TActorIterator<APawn> It(World); It; ++It)
			{
				APawn* Cand = *It;
				if (Cand && !Cand->IsPlayerControlled() && Cand != KeepActor && Cast<AAIController>(Cand->GetController()))
				{
					ToDestroy.Add(Cand);
				}
			}
			for (APawn* P : ToDestroy)
			{
				P->Destroy();
				++Destroyed;
			}
			PrintDevMsg(Ar, FString::Printf(TEXT("Cleared %d bots (keepNearest=%d)."), Destroyed, bKeepNearest ? 1 : 0));
		}));

	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdBotFreeze(
		TEXT("gas.bot.freeze"),
		TEXT("Example: gas.bot.freeze 1 all  (or: gas.bot.freeze 0, gas.bot.freeze 1 others)"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& RawArgs, UWorld* World, FOutputDevice& Ar)
		{
			const TArray<FString> Args = NormalizeArgs(RawArgs);
			if (!World)
			{
				PrintDevMsg(Ar, TEXT("No active game world (run inside PIE or game)."), FColor::Red);
				return;
			}
			if (Args.Num() < 1)
			{
				PrintDevMsg(Ar, TEXT("Example: gas.bot.freeze 1 all  (or: gas.bot.freeze 0, gas.bot.freeze 1 others)"), FColor::Yellow);
				return;
			}
			UGASDevDebugSubsystem* DevSub = World->GetSubsystem<UGASDevDebugSubsystem>();
			if (!DevSub)
			{
				PrintDevMsg(Ar, TEXT("UGASDevDebugSubsystem not available in this world."), FColor::Red);
				return;
			}

			const bool bFreeze = (FCString::Atoi(*Args[0]) != 0);
			const bool bOthersOnly = (Args.Num() >= 2 && Args[1].Equals(TEXT("others"), ESearchCase::IgnoreCase));
			AActor* TargetBot = bOthersOnly ? UGASDevDebugSubsystem::FindTargetBotForConsole(World) : nullptr;

			int32 Affected = 0;
			for (TActorIterator<APawn> It(World); It; ++It)
			{
				APawn* Cand = *It;
				if (!Cand || Cand->IsPlayerControlled() || !Cast<AAIController>(Cand->GetController()))
				{
					continue;
				}
				if (bOthersOnly && Cand == TargetBot)
				{
					DevSub->SetBotFrozen(Cand, false);
					continue;
				}
				DevSub->SetBotFrozen(Cand, bFreeze);
				++Affected;
			}
			PrintDevMsg(Ar, FString::Printf(TEXT("%s %d bots (%s)."), bFreeze ? TEXT("Froze") : TEXT("Unfroze"), Affected, bOthersOnly ? TEXT("others") : TEXT("all")));
		}));

	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdBotForceGA(
		TEXT("gas.bot.forcega"),
		TEXT("Example: gas.bot.forcega Ability.Enemy.Attack 1  (optional: ignoreToken=0)"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& RawArgs, UWorld* World, FOutputDevice& Ar)
		{
			const TArray<FString> Args = NormalizeArgs(RawArgs);
			if (!World)
			{
				PrintDevMsg(Ar, TEXT("No active game world (run inside PIE or game)."), FColor::Red);
				return;
			}
			if (Args.Num() < 1)
			{
				PrintDevMsg(Ar, TEXT("Example: gas.bot.forcega <AbilityTag> [ignoreToken=1]"), FColor::Yellow);
				return;
			}
			AActor* Bot = UGASDevDebugSubsystem::FindTargetBotForConsole(World);
			if (!Bot)
			{
				PrintDevMsg(Ar, TEXT("No target bot found."), FColor::Red);
				return;
			}
			UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Bot);
			const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(FName(*Args[0]), false);
			if (!ASC || !Tag.IsValid())
			{
				PrintDevMsg(Ar, FString::Printf(TEXT("Invalid ASC or GameplayTag '%s'."), *Args[0]), FColor::Red);
				return;
			}
			bool bIgnoreToken = true;
			if (Args.Num() >= 2)
			{
				FString Val;
				if (StripKeyPrefix(Args[1], TEXT("ignoreToken"), Val))
				{
					bIgnoreToken = (FCString::Atoi(*Val) != 0);
				}
				else
				{
					bIgnoreToken = (FCString::Atoi(*Args[1]) != 0);
				}
			}
			if (bIgnoreToken)
			{
				if (UEnemyCombatDirector* Director = World->GetSubsystem<UEnemyCombatDirector>())
				{
					Director->TryRequestAttackToken(Bot, EEnemyTokenType::Melee);
				}
			}
			FGameplayTagContainer Container;
			Container.AddTag(Tag);
			const bool bOK = ASC->TryActivateAbilitiesByTag(Container);
			PrintDevMsg(Ar, FString::Printf(TEXT("ForceGA %s on %s -> %s"), *Args[0], *Bot->GetActorNameOrLabel(), bOK ? TEXT("SUCCESS") : TEXT("FAILED")), bOK ? FColor::Green : FColor::Red);
		}));

	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdBotForceStyle(
		TEXT("gas.bot.forcestyle"),
		TEXT("Example: gas.bot.forcestyle Chase  (Chase|Skirmish|CoverSkirmish|Stationary)"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& RawArgs, UWorld* World, FOutputDevice& Ar)
		{
			const TArray<FString> Args = NormalizeArgs(RawArgs);
			if (!World)
			{
				PrintDevMsg(Ar, TEXT("No active game world (run inside PIE or game)."), FColor::Red);
				return;
			}
			if (Args.Num() < 1)
			{
				PrintDevMsg(Ar, TEXT("Example: gas.bot.forcestyle Chase  (Chase|Skirmish|CoverSkirmish|Stationary)"), FColor::Yellow);
				return;
			}
			AActor* Bot = UGASDevDebugSubsystem::FindTargetBotForConsole(World);
			if (!Bot)
			{
				PrintDevMsg(Ar, TEXT("No target bot found."), FColor::Red);
				return;
			}
			EEnemyMoveStyle NewStyle = EEnemyMoveStyle::Skirmish;
			if (Args[0].Equals(TEXT("Stationary"), ESearchCase::IgnoreCase)) NewStyle = EEnemyMoveStyle::Stationary;
			else if (Args[0].Equals(TEXT("Chase"), ESearchCase::IgnoreCase)) NewStyle = EEnemyMoveStyle::Chase;
			else if (Args[0].Equals(TEXT("Skirmish"), ESearchCase::IgnoreCase)) NewStyle = EEnemyMoveStyle::Skirmish;
			else if (Args[0].Equals(TEXT("CoverSkirmish"), ESearchCase::IgnoreCase)) NewStyle = EEnemyMoveStyle::CoverSkirmish;
			else
			{
				PrintDevMsg(Ar, FString::Printf(TEXT("Unknown MoveStyle '%s'. Use: Chase|Skirmish|CoverSkirmish|Stationary"), *Args[0]), FColor::Red);
				return;
			}

			if (FProperty* Prop = FindFProperty<FProperty>(Bot->GetClass(), TEXT("MoveStyle")))
			{
				void* ValPtr = Prop->ContainerPtrToValuePtr<void>(Bot);
				if (FEnumProperty* EnumProp = CastField<FEnumProperty>(Prop))
				{
					if (FNumericProperty* Under = EnumProp->GetUnderlyingProperty())
					{
						Under->SetIntPropertyValue(ValPtr, static_cast<int64>(NewStyle));
						PrintDevMsg(Ar, FString::Printf(TEXT("Set %s MoveStyle -> %s"), *Bot->GetActorNameOrLabel(), *Args[0]), FColor::Green);
						return;
					}
				}
				else if (FByteProperty* ByteProp = CastField<FByteProperty>(Prop))
				{
					ByteProp->SetPropertyValue(ValPtr, static_cast<uint8>(NewStyle));
					PrintDevMsg(Ar, FString::Printf(TEXT("Set %s MoveStyle -> %s"), *Bot->GetActorNameOrLabel(), *Args[0]), FColor::Green);
					return;
				}
			}
			PrintDevMsg(Ar, TEXT("Bot has no MoveStyle property."), FColor::Red);
		}));

	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdBotForceIntent(
		TEXT("gas.bot.forceintent"),
		TEXT("Example: gas.bot.forceintent Attack  (Attack|PositionFlank|DeployStance|UndeployStance|SniperKiteRetreat|SniperPanicFire|NoTokenGuard|PostShotCover|FlushGrenade|SummonDrone|clear)"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& RawArgs, UWorld* World, FOutputDevice& Ar)
		{
			const TArray<FString> Args = NormalizeArgs(RawArgs);
			if (!World)
			{
				PrintDevMsg(Ar, TEXT("No active game world (run inside PIE or game)."), FColor::Red);
				return;
			}
			if (Args.Num() < 1)
			{
				PrintDevMsg(Ar, TEXT("Example: gas.bot.forceintent Attack  (Attack|PositionFlank|DeployStance|UndeployStance|SniperKiteRetreat|SniperPanicFire|NoTokenGuard|PostShotCover|FlushGrenade|SummonDrone|clear)"), FColor::Yellow);
				return;
			}
			UGASDevDebugSubsystem* DevSub = World->GetSubsystem<UGASDevDebugSubsystem>();
			if (!DevSub)
			{
				PrintDevMsg(Ar, TEXT("UGASDevDebugSubsystem not available in this world."), FColor::Red);
				return;
			}

			if (Args[0].Equals(TEXT("clear"), ESearchCase::IgnoreCase))
			{
				DevSub->ClearForcedIntent(nullptr);
				PrintDevMsg(Ar, TEXT("Cleared all forced intents."));
				return;
			}
			AActor* Bot = UGASDevDebugSubsystem::FindTargetBotForConsole(World);
			if (!Bot)
			{
				PrintDevMsg(Ar, TEXT("No target bot found."), FColor::Red);
				return;
			}
			EEnemyTacticalIntent Intent = EEnemyTacticalIntent::Attack;
			if (Args[0].Equals(TEXT("Attack"), ESearchCase::IgnoreCase)) Intent = EEnemyTacticalIntent::Attack;
			else if (Args[0].Equals(TEXT("PositionFlank"), ESearchCase::IgnoreCase)) Intent = EEnemyTacticalIntent::PositionFlank;
			else if (Args[0].Equals(TEXT("DeployStance"), ESearchCase::IgnoreCase)) Intent = EEnemyTacticalIntent::DeployStance;
			else if (Args[0].Equals(TEXT("UndeployStance"), ESearchCase::IgnoreCase)) Intent = EEnemyTacticalIntent::UndeployStance;
			else if (Args[0].Equals(TEXT("SniperKiteRetreat"), ESearchCase::IgnoreCase)) Intent = EEnemyTacticalIntent::SniperKiteRetreat;
			else if (Args[0].Equals(TEXT("SniperPanicFire"), ESearchCase::IgnoreCase)) Intent = EEnemyTacticalIntent::SniperPanicFire;
			else if (Args[0].Equals(TEXT("NoTokenGuard"), ESearchCase::IgnoreCase)) Intent = EEnemyTacticalIntent::NoTokenGuard;
			else if (Args[0].Equals(TEXT("PostShotCover"), ESearchCase::IgnoreCase)) Intent = EEnemyTacticalIntent::PostShotCover;
			else if (Args[0].Equals(TEXT("FlushGrenade"), ESearchCase::IgnoreCase)) Intent = EEnemyTacticalIntent::FlushGrenade;
			else if (Args[0].Equals(TEXT("SummonDrone"), ESearchCase::IgnoreCase)) Intent = EEnemyTacticalIntent::SummonDrone;
			else
			{
				PrintDevMsg(Ar, FString::Printf(TEXT("Unknown intent '%s'. Use: Attack|PositionFlank|DeployStance|UndeployStance|SniperKiteRetreat|SniperPanicFire|NoTokenGuard|PostShotCover|FlushGrenade|SummonDrone|clear"), *Args[0]), FColor::Red);
				return;
			}

			DevSub->SetForcedIntent(Bot, Intent);
			PrintDevMsg(Ar, FString::Printf(TEXT("Forced %s Intent -> %s"), *Bot->GetActorNameOrLabel(), *Args[0]), FColor::Green);
		}));

	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdBotStagger(
		TEXT("gas.bot.stagger"),
		TEXT("Example: gas.bot.stagger  (optional: front|back|left|right)"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& RawArgs, UWorld* World, FOutputDevice& Ar)
		{
			if (!World)
			{
				PrintDevMsg(Ar, TEXT("No active game world (run inside PIE or game)."), FColor::Red);
				return;
			}
			AActor* Bot = UGASDevDebugSubsystem::FindTargetBotForConsole(World);
			if (!Bot)
			{
				PrintDevMsg(Ar, TEXT("No target bot found."), FColor::Red);
				return;
			}
			const FGameplayTag WeakspotTag = FGameplayTag::RequestGameplayTag(FName("Event.Hit.Weakspot"), false);
			if (!WeakspotTag.IsValid())
			{
				PrintDevMsg(Ar, TEXT("GameplayTag 'Event.Hit.Weakspot' is not registered."), FColor::Red);
				return;
			}
			FGameplayEventData Payload;
			Payload.EventTag = WeakspotTag;
			Payload.Instigator = UGameplayStatics::GetPlayerPawn(World, 0);
			Payload.Target = Bot;
			UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(Bot, WeakspotTag, Payload);
			PrintDevMsg(Ar, FString::Printf(TEXT("Sent Event.Hit.Weakspot to %s"), *Bot->GetActorNameOrLabel()));
		}));

	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdBotHP(
		TEXT("gas.bot.hp"),
		TEXT("Example: gas.bot.hp 50"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& RawArgs, UWorld* World, FOutputDevice& Ar)
		{
			const TArray<FString> Args = NormalizeArgs(RawArgs);
			if (!World)
			{
				PrintDevMsg(Ar, TEXT("No active game world (run inside PIE or game)."), FColor::Red);
				return;
			}
			if (Args.Num() < 1)
			{
				PrintDevMsg(Ar, TEXT("Example: gas.bot.hp 50"), FColor::Yellow);
				return;
			}
			AActor* Bot = UGASDevDebugSubsystem::FindTargetBotForConsole(World);
			if (!Bot)
			{
				PrintDevMsg(Ar, TEXT("No target bot found."), FColor::Red);
				return;
			}
			if (UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Bot))
			{
				const float NewHP = FCString::Atof(*Args[0]);
				ASC->SetNumericAttributeBase(UDoomAttributeSet::GetHealthAttribute(), NewHP);
				PrintDevMsg(Ar, FString::Printf(TEXT("Set %s HP -> %.1f"), *Bot->GetActorNameOrLabel(), NewHP));
				return;
			}
			PrintDevMsg(Ar, FString::Printf(TEXT("Bot %s has no AbilitySystemComponent."), *Bot->GetActorNameOrLabel()), FColor::Red);
		}));

	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdAIDirector(
		TEXT("gas.ai.director"),
		TEXT("Example: gas.ai.director status  (or: tokens 2 3 2 | reset)"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& RawArgs, UWorld* World, FOutputDevice& Ar)
		{
			if (!World)
			{
				PrintDevMsg(Ar, TEXT("No active game world (run inside PIE or game)."), FColor::Red);
				return;
			}
			UEnemyCombatDirector* Director = World->GetSubsystem<UEnemyCombatDirector>();
			if (!Director)
			{
				PrintDevMsg(Ar, TEXT("UEnemyCombatDirector not available in this world."), FColor::Red);
				return;
			}
			const TArray<FString> Args = NormalizeArgs(RawArgs);
			if (Args.Num() == 0 || Args[0].Equals(TEXT("status"), ESearchCase::IgnoreCase))
			{
				PrintDevMsg(Ar, Director->GetDetailedDebugString());
			}
			else if (Args[0].Equals(TEXT("tokens"), ESearchCase::IgnoreCase) && Args.Num() >= 4)
			{
				Director->SetMaxMeleeTokens(FCString::Atoi(*Args[1]));
				Director->SetMaxRangedTokens(FCString::Atoi(*Args[2]));
				Director->SetMaxSwarmLeapTokens(FCString::Atoi(*Args[3]));
				PrintDevMsg(Ar, FString::Printf(TEXT("Updated token caps -> %s"), *Director->GetActiveTokenDebugString()), FColor::Green);
			}
			else if (Args[0].Equals(TEXT("reset"), ESearchCase::IgnoreCase))
			{
				if (const UEnemyCombatSettings* Settings = GetDefault<UEnemyCombatSettings>())
				{
					Director->SetMaxMeleeTokens(Settings->MaxMeleeTokens);
					Director->SetMaxRangedTokens(Settings->MaxRangedTokens);
					Director->SetMaxSwarmLeapTokens(Settings->MaxSwarmLeapTokens);
				}
				PrintDevMsg(Ar, TEXT("Reset director token caps to defaults."));
			}
			else
			{
				PrintDevMsg(Ar, TEXT("Example: gas.ai.director status  (or: tokens <melee> <ranged> <swarm> | reset)"), FColor::Yellow);
			}
		}));

	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdAIDraw(
		TEXT("gas.ai.draw"),
		TEXT("Example: gas.ai.draw 1 all  (0|1, filter: all|intent|drone|nav|anim)"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& RawArgs, UWorld* World, FOutputDevice& Ar)
		{
			const TArray<FString> Args = NormalizeArgs(RawArgs);
			if (!World)
			{
				PrintDevMsg(Ar, TEXT("No active game world (run inside PIE or game)."), FColor::Red);
				return;
			}
			if (Args.Num() < 1)
			{
				PrintDevMsg(Ar, TEXT("Example: gas.ai.draw 1 all  (0|1, filter: all|intent|drone|nav|anim)"), FColor::Yellow);
				return;
			}
			if (UGASDevDebugSubsystem* DevSub = World->GetSubsystem<UGASDevDebugSubsystem>())
			{
				const bool bOn = (FCString::Atoi(*Args[0]) != 0);
				const FString Filter = Args.Num() >= 2 ? Args[1] : TEXT("all");
				DevSub->SetOverlayEnabled(bOn, Filter);
				PrintDevMsg(Ar, FString::Printf(TEXT("AI Draw Overlay = %d (Filter=%s)"), bOn ? 1 : 0, *Filter));
				return;
			}
			PrintDevMsg(Ar, TEXT("UGASDevDebugSubsystem not available in this world."), FColor::Red);
		}));

	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdAIGDT(
		TEXT("gas.ai.gdt"),
		TEXT("Toggle GameplayDebugger HUD (alias for gdt.Toggle / EnableGDT / ' key)"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>&, UWorld* World, FOutputDevice& Ar)
		{
			if (!World)
			{
				PrintDevMsg(Ar, TEXT("No active game world (run inside PIE or game) to toggle GameplayDebugger."), FColor::Yellow);
				return;
			}
			if (GEngine)
			{
				GEngine->Exec(World, TEXT("gdt.Toggle"), Ar);
				PrintDevMsg(Ar, TEXT("Toggled GameplayDebugger (gdt.Toggle). Enable GASAI via: gdt.EnableCategoryName GASAI or Numpad 5."));
			}
		}));

	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdTelemetryMark(
		TEXT("gas.telemetry.mark"),
		TEXT("Example: gas.telemetry.mark spider_stuck_test"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& RawArgs, UWorld* World, FOutputDevice& Ar)
		{
			if (!World)
			{
				PrintDevMsg(Ar, TEXT("No active game world (run inside PIE or game)."), FColor::Red);
				return;
			}
			const FString Label = RawArgs.Num() >= 1 ? FString::Join(RawArgs, TEXT(" ")) : TEXT("manual_mark");
			if (UPlaytestTelemetrySubsystem* Sub = World->GetSubsystem<UPlaytestTelemetrySubsystem>())
			{
				Sub->RecordManualBookmark(Label);
				PrintDevMsg(Ar, FString::Printf(TEXT("Telemetry bookmark flushed: '%s'"), *Label), FColor::Green);
				return;
			}
			PrintDevMsg(Ar, TEXT("UPlaytestTelemetrySubsystem not available in this world."), FColor::Red);
		}));

	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdBotVariant(
		TEXT("gas.bot.variant"),
		TEXT("Example: gas.bot.variant InstantLeap  (Spider: Standard|InstantLeap|InstantProximity; Harasser: Balanced|Rusher|Kiter; Kamikaze: CloseDash|LongHighDive|OrbitFeint)"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& RawArgs, UWorld* World, FOutputDevice& Ar)
		{
			const TArray<FString> Args = NormalizeArgs(RawArgs);
			if (!World)
			{
				PrintDevMsg(Ar, TEXT("No active game world (run inside PIE or game)."), FColor::Red);
				return;
			}
			if (Args.Num() < 1)
			{
				PrintDevMsg(Ar, TEXT("Usage: gas.bot.variant <Standard|InstantLeap|InstantProximity|Balanced|Rusher|Kiter|CloseDash|LongHighDive|OrbitFeint>"), FColor::Yellow);
				return;
			}
			AActor* Bot = UGASDevDebugSubsystem::FindTargetBotForConsole(World);
			if (!Bot)
			{
				PrintDevMsg(Ar, TEXT("No target bot found."), FColor::Red);
				return;
			}

			const FString Token = Args[0];
			if (USpiderSwarmMovementComponent* Spider = Bot->FindComponentByClass<USpiderSwarmMovementComponent>())
			{
				if (Token.Equals(TEXT("Standard"), ESearchCase::IgnoreCase))
				{
					Spider->SetSpiderVariant(ESpiderKamikazeVariant::Standard);
				}
				else if (Token.Equals(TEXT("InstantLeap"), ESearchCase::IgnoreCase))
				{
					Spider->SetSpiderVariant(ESpiderKamikazeVariant::InstantLeap);
				}
				else if (Token.Equals(TEXT("InstantProximity"), ESearchCase::IgnoreCase))
				{
					Spider->SetSpiderVariant(ESpiderKamikazeVariant::InstantProximity);
				}
				else
				{
					PrintDevMsg(Ar, TEXT("Invalid spider variant. Use: Standard|InstantLeap|InstantProximity"), FColor::Red);
					return;
				}
				PrintDevMsg(Ar, FString::Printf(TEXT("Set %s SpiderVariant -> %s"), *Bot->GetActorNameOrLabel(), *Token), FColor::Green);
				return;
			}

			if (UDroneFlightComponent* Flight = Bot->FindComponentByClass<UDroneFlightComponent>())
			{
				if (Token.Equals(TEXT("Balanced"), ESearchCase::IgnoreCase))
				{
					Flight->SetHarasserStyle(EDroneHarasserStyle::Balanced);
					PrintDevMsg(Ar, FString::Printf(TEXT("Set %s HarasserStyle -> Balanced"), *Bot->GetActorNameOrLabel()), FColor::Green);
					return;
				}
				if (Token.Equals(TEXT("Rusher"), ESearchCase::IgnoreCase))
				{
					Flight->SetHarasserStyle(EDroneHarasserStyle::Rusher);
					PrintDevMsg(Ar, FString::Printf(TEXT("Set %s HarasserStyle -> Rusher"), *Bot->GetActorNameOrLabel()), FColor::Green);
					return;
				}
				if (Token.Equals(TEXT("Kiter"), ESearchCase::IgnoreCase))
				{
					Flight->SetHarasserStyle(EDroneHarasserStyle::Kiter);
					PrintDevMsg(Ar, FString::Printf(TEXT("Set %s HarasserStyle -> Kiter"), *Bot->GetActorNameOrLabel()), FColor::Green);
					return;
				}
				if (Token.Equals(TEXT("CloseDash"), ESearchCase::IgnoreCase))
				{
					Flight->bIsKamikazeDrone = true;
					Flight->SetKamikazeArchetype(EKamikazeStagingArchetype::CloseDash);
					PrintDevMsg(Ar, FString::Printf(TEXT("Set %s KamikazeArchetype -> CloseDash (Trig=%.0fcm)"), *Bot->GetActorNameOrLabel(), Flight->GetActiveKamikazeTriggerDistCm()), FColor::Green);
					return;
				}
				if (Token.Equals(TEXT("LongHighDive"), ESearchCase::IgnoreCase))
				{
					Flight->bIsKamikazeDrone = true;
					Flight->SetKamikazeArchetype(EKamikazeStagingArchetype::LongHighDive);
					PrintDevMsg(Ar, FString::Printf(TEXT("Set %s KamikazeArchetype -> LongHighDive (Trig=%.0fcm)"), *Bot->GetActorNameOrLabel(), Flight->GetActiveKamikazeTriggerDistCm()), FColor::Green);
					return;
				}
				if (Token.Equals(TEXT("OrbitFeint"), ESearchCase::IgnoreCase))
				{
					Flight->bIsKamikazeDrone = true;
					Flight->SetKamikazeArchetype(EKamikazeStagingArchetype::OrbitFeint);
					PrintDevMsg(Ar, FString::Printf(TEXT("Set %s KamikazeArchetype -> OrbitFeint (Feint=%.2fs)"), *Bot->GetActorNameOrLabel(), Flight->GetOrbitFeintRemainingSec()), FColor::Green);
					return;
				}
				PrintDevMsg(Ar, TEXT("Invalid drone variant. Use: Balanced|Rusher|Kiter|CloseDash|LongHighDive|OrbitFeint"), FColor::Red);
				return;
			}

			PrintDevMsg(Ar, FString::Printf(TEXT("Bot %s has neither SpiderSwarmMovementComponent nor DroneFlightComponent."), *Bot->GetActorNameOrLabel()), FColor::Red);
		}));

	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdAIVLog(
		TEXT("gas.ai.vlog"),
		TEXT("Example: gas.ai.vlog start  (start|stop — wraps UE Visual Logger recording)"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& RawArgs, UWorld* World, FOutputDevice& Ar)
		{
			if (!World || !GEngine)
			{
				PrintDevMsg(Ar, TEXT("No active game world (run inside PIE or game)."), FColor::Red);
				return;
			}
			const TArray<FString> Args = NormalizeArgs(RawArgs);
			const FString Mode = Args.Num() >= 1 ? Args[0].ToLower() : TEXT("start");
			if (Mode == TEXT("stop") || Mode == TEXT("0") || Mode == TEXT("off"))
			{
				GEngine->Exec(World, TEXT("vislog stop"), Ar);
				PrintDevMsg(Ar, TEXT("Visual Logger stopped. Saved logs under Saved/Logs/*.bvlog (open via Window -> Developer Tools -> Visual Logger)."), FColor::Green);
			}
			else
			{
				GEngine->Exec(World, TEXT("vislog record"), Ar);
				PrintDevMsg(Ar, TEXT("Visual Logger recording started (LogGASAI). Stop with: gas.ai.vlog stop"), FColor::Green);
			}
		}));

	static FAutoConsoleCommandWithWorldArgsAndOutputDevice CmdBotHelp(
		TEXT("gas.bot.help"),
		TEXT("Print all GAS bot/AI dev console commands with examples"),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>&, UWorld*, FOutputDevice& Ar)
		{
			const FString HelpText =
				TEXT("GAS Dev Console Commands (dist in cm, omit <> []):\n")
				TEXT("  gas.bot.spawn spider 900 1          (spider|harasser|kamikaze|melee|ranged|turret|sniper|elite)\n")
				TEXT("  gas.bot.clear 0                     (optional: 1 or keepNearest=1)\n")
				TEXT("  gas.bot.freeze 1 all                (0|1, all|others)\n")
				TEXT("  gas.bot.forcega <AbilityTag> 1      (optional: ignoreToken=0)\n")
				TEXT("  gas.bot.forcestyle Chase            (Chase|Skirmish|CoverSkirmish|Stationary)\n")
				TEXT("  gas.bot.variant InstantLeap         (Spider: Standard|InstantLeap|InstantProximity; Drone: Balanced|Rusher|Kiter|CloseDash|LongHighDive|OrbitFeint)\n")
				TEXT("  gas.bot.forceintent Attack          (Attack|PositionFlank|DeployStance|UndeployStance|SniperKiteRetreat|SniperPanicFire|NoTokenGuard|PostShotCover|FlushGrenade|SummonDrone|clear)\n")
				TEXT("  gas.bot.stagger                     (send Event.Hit.Weakspot)\n")
				TEXT("  gas.bot.hp 50                       (set health base)\n")
				TEXT("  gas.ai.director status              (or: tokens 2 3 2 | reset)\n")
				TEXT("  gas.ai.draw 1 all                   (0|1, all|intent|drone|nav|anim)\n")
				TEXT("  gas.ai.vlog start                   (start|stop Visual Logger recording)\n")
				TEXT("  gas.ai.gdt                          (toggle GameplayDebugger HUD)\n")
				TEXT("  gas.telemetry.mark my_label         (flush telemetry bookmark)\n")
				TEXT("GameplayDebugger: press ' key, or run gdt.Toggle / EnableGDT, then gdt.EnableCategoryName GASAI (or Numpad 5).");
			PrintDevMsg(Ar, HelpText, FColor::Cyan);
		}));
}

#endif // !UE_BUILD_SHIPPING
