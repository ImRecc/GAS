// Copyright Epic Games, Inc. All Rights Reserved.

#include "FPSAnimFunctionLibrary.h"
#include "DoomAttributeSet.h"
#include "DoomBaseCharacter.h"
#include "CombatJuiceSubsystem.h"
#include "EnemyAnimBase.h"
#include "GASAudioSubsystem.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "GameplayEffect.h"
#include "GameplayTagsModule.h"
#include "Abilities/GameplayAbility.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "DrawDebugHelpers.h"
#include "CollisionQueryParams.h"
#include "Engine/OverlapResult.h"
#include "Components/PrimitiveComponent.h"

// ----------------------------------------------------------------------------
// 对目标施加统一伤害 (自动兼容 GAS ASC 目标与传统 UE 目标，支持触发受击 GameplayEvent)
// ----------------------------------------------------------------------------
bool UFPSAnimFunctionLibrary::CFLF_ApplyDamageToTarget(
	AActor* TargetActor,
	float DamageAmount,
	AActor* InstigatorActor,
	TSubclassOf<UGameplayEffect> DamageGEClass,
	FGameplayTag HitEventTag)
{
	if (!TargetActor || DamageAmount <= 0.0f)
	{
		return false;
	}

	// 1. 尝试通过 GAS ASC 施加伤害
	UAbilitySystemComponent* TargetASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(TargetActor);
	if (TargetASC)
	{
		TSubclassOf<UGameplayEffect> EffectiveGEClass = DamageGEClass;
		if (!EffectiveGEClass)
		{
			EffectiveGEClass = LoadClass<UGameplayEffect>(nullptr, TEXT("/Game/bps/gameplayEffect-Ability/GE_Damage.GE_Damage_C"));
		}

		if (EffectiveGEClass)
		{
			FGameplayEffectContextHandle Context = TargetASC->MakeEffectContext();
			Context.AddInstigator(InstigatorActor, InstigatorActor);

			FGameplayEffectSpecHandle SpecHandle = TargetASC->MakeOutgoingSpec(EffectiveGEClass, 1.0f, Context);
			if (SpecHandle.IsValid())
			{
				FGameplayTag DamageTag = FGameplayTag::RequestGameplayTag(FName("Data.Damage"), false);
				if (DamageTag.IsValid())
				{
					SpecHandle.Data->SetSetByCallerMagnitude(DamageTag, -FMath::Abs(DamageAmount));
				}

				TargetASC->ApplyGameplayEffectSpecToSelf(*SpecHandle.Data.Get());

				if (UGASAudioSubsystem* AudioSub = TargetActor->GetWorld() ? TargetActor->GetWorld()->GetSubsystem<UGASAudioSubsystem>() : nullptr)
				{
					const FGameplayTag WeakspotTag = FGameplayTag::RequestGameplayTag(FName("Event.Hit.Weakspot"), false);
					const bool bIsWeakspot = WeakspotTag.IsValid() && HitEventTag.IsValid() && HitEventTag.MatchesTag(WeakspotTag);
					AudioSub->NotifyCombatHit(InstigatorActor, TargetActor, bIsWeakspot, TargetActor->GetActorLocation(), FVector::UpVector);

					if (InstigatorActor != TargetActor)
					{
						if (const APawn* VictimPawn = Cast<APawn>(TargetActor); !VictimPawn || !VictimPawn->IsPlayerControlled())
						{
							if (UCombatJuiceSubsystem* JuiceSub = TargetActor->GetWorld()->GetSubsystem<UCombatJuiceSubsystem>())
							{
								JuiceSub->TriggerHitFlash(TargetActor, bIsWeakspot ? 0.15f : 0.10f, 1.0f);
								if (!bIsWeakspot)
								{
									const ADoomBaseCharacter* VictimDoom = Cast<ADoomBaseCharacter>(TargetActor);
									if (!VictimDoom || !VictimDoom->bIsDead)
									{
										if (UEnemyRigDriverComponent* RigDriver = TargetActor->FindComponentByClass<UEnemyRigDriverComponent>())
										{
											RigDriver->PlayDirectionalLightHitReact(InstigatorActor);
										}
									}
								}
								const APawn* InstPawn = Cast<APawn>(InstigatorActor);
								if (InstPawn && InstPawn->IsPlayerControlled() && (bIsWeakspot || DamageAmount >= 28.0f))
								{
									JuiceSub->TriggerHitstop(bIsWeakspot ? 0.048f : 0.032f, 0.06f);
								}
							}
						}
					}
				}

				// 发送受击打断事件（例如 Event.Hit.Weakspot 触发 GA_Enemy_HitReact 打断蓄力与赋予硬直）
				if (HitEventTag.IsValid())
				{
					FGameplayEventData Payload;
					Payload.EventTag = HitEventTag;
					Payload.Instigator = InstigatorActor;
					Payload.Target = TargetActor;
					Payload.EventMagnitude = DamageAmount;
					UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(TargetActor, HitEventTag, Payload);
				}

				return true;
			}
		}
	}

	// 2. 传统通用 Fallback：对非 GAS 对象调用引擎原生伤害
	AController* InstigatorController = InstigatorActor ? InstigatorActor->GetInstigatorController() : nullptr;
	UGameplayStatics::ApplyDamage(TargetActor, DamageAmount, InstigatorController, InstigatorActor, nullptr);

	if (UGASAudioSubsystem* AudioSub = TargetActor->GetWorld() ? TargetActor->GetWorld()->GetSubsystem<UGASAudioSubsystem>() : nullptr)
	{
		const FGameplayTag WeakspotTag = FGameplayTag::RequestGameplayTag(FName("Event.Hit.Weakspot"), false);
		const bool bIsWeakspot = WeakspotTag.IsValid() && HitEventTag.IsValid() && HitEventTag.MatchesTag(WeakspotTag);
		AudioSub->NotifyCombatHit(InstigatorActor, TargetActor, bIsWeakspot, TargetActor->GetActorLocation(), FVector::UpVector);
	}

	return true;
}

// ----------------------------------------------------------------------------
// 动态向目标 Actor 的 ASC 赋予指定的 GAS 技能 (卡带热插拔)
// ----------------------------------------------------------------------------
FGameplayAbilitySpecHandle UFPSAnimFunctionLibrary::CFLF_GiveAbilityToActor(
	AActor* TargetActor,
	TSubclassOf<UGameplayAbility> AbilityClass,
	int32 AbilityLevel)
{
	if (!TargetActor || !AbilityClass)
	{
		return FGameplayAbilitySpecHandle();
	}

	UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(TargetActor);
	if (!ASC)
	{
		return FGameplayAbilitySpecHandle();
	}

	if (FGameplayAbilitySpec* ExistingSpec = ASC->FindAbilitySpecFromClass(AbilityClass))
	{
		return ExistingSpec->Handle;
	}

	return ASC->GiveAbility(FGameplayAbilitySpec(AbilityClass, AbilityLevel, INDEX_NONE, TargetActor));
}

// ----------------------------------------------------------------------------
// 单节点前方/周围球形范围伤害检测：自动比对 Team.Player 与 Team.Enemy 过滤敌对目标并结算伤害
// ----------------------------------------------------------------------------
int32 UFPSAnimFunctionLibrary::CFLF_SphereDamageHostiles(
	AActor* InstigatorActor,
	FVector SphereCenter,
	float Radius,
	float Damage,
	bool bDrawDebug)
{
	if (!InstigatorActor || Radius <= 0.0f || Damage <= 0.0f)
	{
		return 0;
	}

	UWorld* World = InstigatorActor->GetWorld();
	if (!World)
	{
		return 0;
	}

	if (SphereCenter.IsNearlyZero())
	{
		SphereCenter = InstigatorActor->GetActorLocation();
	}

	if (bDrawDebug)
	{
		DrawDebugSphere(World, SphereCenter, Radius, 16, FColor::Orange, false, 0.4f, 0, 1.5f);
	}

	// 1. 获取攻击者所属阵营
	UAbilitySystemComponent* InstigatorASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(InstigatorActor);
	const FGameplayTag PlayerTag = FGameplayTag::RequestGameplayTag(FName("Team.Player"), false);
	const FGameplayTag EnemyTag = FGameplayTag::RequestGameplayTag(FName("Team.Enemy"), false);

	bool bInstigatorIsPlayer = false;
	bool bInstigatorIsEnemy = false;
	if (InstigatorASC)
	{
		bInstigatorIsPlayer = InstigatorASC->HasMatchingGameplayTag(PlayerTag);
		bInstigatorIsEnemy = InstigatorASC->HasMatchingGameplayTag(EnemyTag);
	}
	else
	{
		const APawn* InstPawn = Cast<APawn>(InstigatorActor);
		bInstigatorIsPlayer = InstPawn && InstPawn->IsPlayerControlled();
		bInstigatorIsEnemy = !bInstigatorIsPlayer;
	}

	// 2. 球形检测重叠的目标 (查询 Pawn 碰撞对象)
	TArray<FOverlapResult> Overlaps;
	FCollisionShape SphereShape = FCollisionShape::MakeSphere(Radius);
	FCollisionObjectQueryParams ObjectQueryParams;
	ObjectQueryParams.AddObjectTypesToQuery(ECC_Pawn);

	FCollisionQueryParams QueryParams(TEXT("SphereDamageHostiles"), false, InstigatorActor);
	QueryParams.AddIgnoredActor(InstigatorActor);

	World->OverlapMultiByObjectType(
		Overlaps,
		SphereCenter,
		FQuat::Identity,
		ObjectQueryParams,
		SphereShape,
		QueryParams
	);

	int32 DamagedCount = 0;
	TSet<AActor*> ProcessedActors;

	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* HitActor = Overlap.GetActor();
		if (!HitActor || HitActor == InstigatorActor || ProcessedActors.Contains(HitActor))
		{
			continue;
		}
		ProcessedActors.Add(HitActor);

		UAbilitySystemComponent* TargetASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(HitActor);
		bool bTargetIsPlayer = false;
		bool bTargetIsEnemy = false;
		if (TargetASC)
		{
			bTargetIsPlayer = TargetASC->HasMatchingGameplayTag(PlayerTag);
			bTargetIsEnemy = TargetASC->HasMatchingGameplayTag(EnemyTag);
		}
		else
		{
			const APawn* TargetPawn = Cast<APawn>(HitActor);
			bTargetIsPlayer = TargetPawn && TargetPawn->IsPlayerControlled();
			bTargetIsEnemy = !bTargetIsPlayer;
		}

		const bool bIsHostile = (bInstigatorIsPlayer && bTargetIsEnemy) || (bInstigatorIsEnemy && bTargetIsPlayer);
		if (bIsHostile)
		{
			if (CFLF_ApplyDamageToTarget(HitActor, Damage, InstigatorActor))
			{
				DamagedCount++;
			}
		}
	}

	return DamagedCount;
}

// ----------------------------------------------------------------------------
// 投射物与环境范围爆炸结算 (带距离线性衰减、敌对过滤、物理冲击波与死怪炸飞推力)
// ----------------------------------------------------------------------------
int32 UFPSAnimFunctionLibrary::CFLF_ExplodeRadialDamage(
	AActor* DamageCauser,
	AActor* InstigatorActor,
	FVector ExplodeCenter,
	float Radius,
	float BaseDamage,
	float MinDamageFraction,
	float ImpulseStrength,
	bool bDrawDebug)
{
	if (Radius <= 0.0f || BaseDamage <= 0.0f)
	{
		return 0;
	}

	UWorld* World = nullptr;
	if (DamageCauser)
	{
		World = DamageCauser->GetWorld();
	}
	else if (InstigatorActor)
	{
		World = InstigatorActor->GetWorld();
	}

	if (!World)
	{
		return 0;
	}

	if (ExplodeCenter.IsNearlyZero() && DamageCauser)
	{
		ExplodeCenter = DamageCauser->GetActorLocation();
	}

	if (bDrawDebug)
	{
		DrawDebugSphere(World, ExplodeCenter, Radius, 24, FColor::Red, false, 1.0f, 0, 2.0f);
	}

	if (UGASAudioSubsystem* AudioSub = World->GetSubsystem<UGASAudioSubsystem>())
	{
		AudioSub->PlaySurfaceFeedback(
			EGASFeedbackEvent::Explosion,
			EPhysicalSurface::SurfaceType_Default,
			ExplodeCenter,
			FVector::UpVector,
			DamageCauser
		);
		AudioSub->TriggerMusicDuck(0.24f, 0.45f);
	}

	// 1. 获取攻击者所属阵营
	AActor* ActualInstigator = InstigatorActor;
	if (!ActualInstigator && DamageCauser)
	{
		ActualInstigator = DamageCauser->GetInstigator();
	}

	const FGameplayTag PlayerTag = FGameplayTag::RequestGameplayTag(FName("Team.Player"), false);
	const FGameplayTag EnemyTag = FGameplayTag::RequestGameplayTag(FName("Team.Enemy"), false);

	bool bInstigatorIsPlayer = false;
	bool bInstigatorIsEnemy = false;
	if (ActualInstigator)
	{
		UAbilitySystemComponent* InstigatorASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(ActualInstigator);
		if (InstigatorASC)
		{
			bInstigatorIsPlayer = InstigatorASC->HasMatchingGameplayTag(PlayerTag);
			bInstigatorIsEnemy = InstigatorASC->HasMatchingGameplayTag(EnemyTag);
		}
		else
		{
			const APawn* InstPawn = Cast<APawn>(ActualInstigator);
			bInstigatorIsPlayer = InstPawn && InstPawn->IsPlayerControlled();
			bInstigatorIsEnemy = !bInstigatorIsPlayer;
		}
	}

	// 2. 空间球形重叠查询 (查询 Pawn 与 PhysicsBody)
	TArray<FOverlapResult> Overlaps;
	FCollisionShape SphereShape = FCollisionShape::MakeSphere(Radius);
	FCollisionObjectQueryParams ObjectQueryParams;
	ObjectQueryParams.AddObjectTypesToQuery(ECC_Pawn);
	ObjectQueryParams.AddObjectTypesToQuery(ECC_PhysicsBody);

	FCollisionQueryParams QueryParams(TEXT("ExplodeRadialDamage"), false, DamageCauser);
	if (DamageCauser)
	{
		QueryParams.AddIgnoredActor(DamageCauser);
	}

	World->OverlapMultiByObjectType(
		Overlaps,
		ExplodeCenter,
		FQuat::Identity,
		ObjectQueryParams,
		SphereShape,
		QueryParams
	);

	int32 DamagedCount = 0;
	TSet<AActor*> ProcessedActors;
	const float SafeMinFraction = FMath::Clamp(MinDamageFraction, 0.0f, 1.0f);

	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* HitActor = Overlap.GetActor();
		if (!HitActor || HitActor == DamageCauser || ProcessedActors.Contains(HitActor))
		{
			continue;
		}
		ProcessedActors.Add(HitActor);

		bool bShouldDamage = true;
		if (ActualInstigator)
		{
			if (HitActor == ActualInstigator)
			{
				bShouldDamage = false;
			}
			else
			{
				UAbilitySystemComponent* TargetASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(HitActor);
				bool bTargetIsPlayer = false;
				bool bTargetIsEnemy = false;
				if (TargetASC)
				{
					bTargetIsPlayer = TargetASC->HasMatchingGameplayTag(PlayerTag);
					bTargetIsEnemy = TargetASC->HasMatchingGameplayTag(EnemyTag);
				}
				else
				{
					const APawn* TargetPawn = Cast<APawn>(HitActor);
					bTargetIsPlayer = TargetPawn && TargetPawn->IsPlayerControlled();
					bTargetIsEnemy = !bTargetIsPlayer;
				}

				if (bInstigatorIsPlayer || bInstigatorIsEnemy)
				{
					bShouldDamage = (bInstigatorIsPlayer && bTargetIsEnemy) || (bInstigatorIsEnemy && bTargetIsPlayer);
				}
			}
		}

		if (bShouldDamage)
		{
			const float Dist = FVector::Dist(ExplodeCenter, HitActor->GetActorLocation());
			const float DistAlpha = FMath::Clamp(Dist / Radius, 0.0f, 1.0f);
			const float ScaledDamage = FMath::Lerp(BaseDamage, BaseDamage * SafeMinFraction, DistAlpha);

			if (CFLF_ApplyDamageToTarget(HitActor, ScaledDamage, ActualInstigator))
			{
				DamagedCount++;
			}
		}

		// 3. 物理冲击波推力
		if (ImpulseStrength > 0.0f)
		{
			TArray<UPrimitiveComponent*> PrimComponents;
			HitActor->GetComponents<UPrimitiveComponent>(PrimComponents);
			for (UPrimitiveComponent* PrimComp : PrimComponents)
			{
				if (PrimComp && PrimComp->IsSimulatingPhysics())
				{
					PrimComp->AddRadialImpulse(
						ExplodeCenter,
						Radius,
						ImpulseStrength,
						ERadialImpulseFalloff::RIF_Linear,
						true
					);
				}
			}
		}
	}

	return DamagedCount;
}

namespace ShotgunTraceInternal
{
	void ResolveActorFaction(const AActor* Actor, const FGameplayTag& PlayerTag, const FGameplayTag& EnemyTag, bool& bOutIsPlayer, bool& bOutIsEnemy)
	{
		bOutIsPlayer = false;
		bOutIsEnemy = false;
		if (!Actor)
		{
			return;
		}

		if (UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(const_cast<AActor*>(Actor)))
		{
			bOutIsPlayer = PlayerTag.IsValid() && ASC->HasMatchingGameplayTag(PlayerTag);
			bOutIsEnemy = EnemyTag.IsValid() && ASC->HasMatchingGameplayTag(EnemyTag);
			return;
		}

		if (const APawn* Pawn = Cast<APawn>(Actor))
		{
			bOutIsPlayer = Pawn->IsPlayerControlled();
			bOutIsEnemy = !bOutIsPlayer;
		}
	}
}

// ----------------------------------------------------------------------------
// 龙息霰弹 9 丸固定环形散射射线（1中心 + 3内圈 + 5外圈，聚合伤害与弱点倍率）
// ----------------------------------------------------------------------------
int32 UFPSAnimFunctionLibrary::CFLF_FireShotgunPatternTraces(
	const UObject* WorldContextObject,
	AActor* InstigatorActor,
	AActor* IgnoreWeaponActor,
	FVector TraceStart,
	FVector AimDirection,
	float Range,
	float SpreadHalfAngleDeg,
	float PelletDamage,
	float WeakspotMultiplier,
	float JitterDegrees,
	bool bDrawDebug,
	TArray<FVector>& OutHitLocations,
	TArray<FVector>& OutHitNormals,
	bool& bOutHitAnyWeakspot)
{
	OutHitLocations.Reset();
	OutHitNormals.Reset();
	bOutHitAnyWeakspot = false;

	UWorld* World = WorldContextObject
		? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull)
		: nullptr;
	if (!World && InstigatorActor)
	{
		World = InstigatorActor->GetWorld();
	}
	if (!World)
	{
		return 0;
	}

	// 智能兜底起点与瞄准方向，防止零向量传参打向世界原点
	FVector EyeLoc = FVector::ZeroVector;
	FRotator EyeRot = FRotator::ZeroRotator;
	if (InstigatorActor)
	{
		InstigatorActor->GetActorEyesViewPoint(EyeLoc, EyeRot);
	}
	if (TraceStart.IsNearlyZero(1.0f))
	{
		TraceStart = !EyeLoc.IsNearlyZero() ? EyeLoc : (InstigatorActor ? InstigatorActor->GetActorLocation() : FVector::ZeroVector);
	}
	if (AimDirection.IsNearlyZero(1.0e-3f))
	{
		AimDirection = InstigatorActor ? EyeRot.Vector() : FVector::ForwardVector;
	}

	const FVector Forward = AimDirection.GetSafeNormal();
	const FVector RefUp = (FMath::Abs(Forward.Z) > 0.99f) ? FVector::RightVector : FVector::UpVector;
	const FVector Right = FVector::CrossProduct(RefUp, Forward).GetSafeNormal();
	const FVector Up = FVector::CrossProduct(Forward, Right).GetSafeNormal();

	const float SafeRange = FMath::Max(50.0f, Range);
	const float SafeSpreadDeg = FMath::Clamp(SpreadHalfAngleDeg, 0.0f, 45.0f);
	const float SafePelletDmg = FMath::Max(0.0f, PelletDamage);
	const float SafeWeakMult = FMath::Max(1.0f, WeakspotMultiplier);
	const float SafeJitterDeg = FMath::Max(0.0f, JitterDegrees);

	// 1. 解析发射者阵营（与 CFLF_SphereDamageHostiles 统一口径）
	const FGameplayTag PlayerTag = FGameplayTag::RequestGameplayTag(FName("Team.Player"), false);
	const FGameplayTag EnemyTag = FGameplayTag::RequestGameplayTag(FName("Team.Enemy"), false);
	bool bInstigatorIsPlayer = false;
	bool bInstigatorIsEnemy = false;
	ShotgunTraceInternal::ResolveActorFaction(InstigatorActor, PlayerTag, EnemyTag, bInstigatorIsPlayer, bInstigatorIsEnemy);

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(DragonBreathShotgunTrace), false, InstigatorActor);
	QueryParams.bReturnPhysicalMaterial = false;
	if (InstigatorActor)
	{
		QueryParams.AddIgnoredActor(InstigatorActor);
	}
	if (IgnoreWeaponActor)
	{
		QueryParams.AddIgnoredActor(IgnoreWeaponActor);
	}

	struct FPelletOffset
	{
		float RingFrac;
		float AngleDeg;
	};
	static constexpr FPelletOffset Pattern[9] = {
		{ 0.0f,   0.0f },
		{ 0.45f,  30.0f }, { 0.45f, 150.0f }, { 0.45f, 270.0f },
		{ 1.0f,   0.0f },  { 1.0f,  72.0f },  { 1.0f,  144.0f }, { 1.0f, 216.0f }, { 1.0f, 288.0f }
	};

	struct FShotgunDamageAccum
	{
		float TotalDamage = 0.0f;
		bool bHitWeakspot = false;
	};
	TMap<AActor*, FShotgunDamageAccum> DamageByActor;

	for (const FPelletOffset& P : Pattern)
	{
		const float AngleRad = FMath::DegreesToRadians(P.AngleDeg);
		const float RingDeg = P.RingFrac * SafeSpreadDeg;
		const float OffXDeg = FMath::Cos(AngleRad) * RingDeg + FMath::FRandRange(-SafeJitterDeg, SafeJitterDeg);
		const float OffYDeg = FMath::Sin(AngleRad) * RingDeg + FMath::FRandRange(-SafeJitterDeg, SafeJitterDeg);

		const FVector PelletDir = (
			Forward
			+ Right * FMath::Tan(FMath::DegreesToRadians(OffXDeg))
			+ Up * FMath::Tan(FMath::DegreesToRadians(OffYDeg))
		).GetSafeNormal();

		const FVector TraceEnd = TraceStart + PelletDir * SafeRange;
		FHitResult Hit;
		const bool bHit = World->LineTraceSingleByChannel(Hit, TraceStart, TraceEnd, ECC_Visibility, QueryParams);

		FColor DebugColor = FColor::Orange;
		if (bHit)
		{
			OutHitLocations.Add(Hit.ImpactPoint);
			OutHitNormals.Add(Hit.ImpactNormal);

			AActor* HitActor = Hit.GetActor();
			if (HitActor && HitActor != InstigatorActor && HitActor != IgnoreWeaponActor)
			{
				bool bTargetIsPlayer = false;
				bool bTargetIsEnemy = false;
				ShotgunTraceInternal::ResolveActorFaction(HitActor, PlayerTag, EnemyTag, bTargetIsPlayer, bTargetIsEnemy);

				const bool bIsHostile = (bInstigatorIsPlayer && bTargetIsEnemy) || (bInstigatorIsEnemy && bTargetIsPlayer);
				if (bIsHostile)
				{
					const bool bCompWeak = Hit.GetComponent() && Hit.GetComponent()->ComponentHasTag(FName("Weakspot"));
					const FString BoneStr = Hit.BoneName.ToString();
					const bool bBoneWeak = BoneStr.Contains(TEXT("head"), ESearchCase::IgnoreCase)
						|| BoneStr.Contains(TEXT("weak"), ESearchCase::IgnoreCase);
					const bool bIsWeak = bCompWeak || bBoneWeak;

					FShotgunDamageAccum& Accum = DamageByActor.FindOrAdd(HitActor);
					Accum.TotalDamage += bIsWeak ? (SafePelletDmg * SafeWeakMult) : SafePelletDmg;
					Accum.bHitWeakspot |= bIsWeak;

					DebugColor = bIsWeak ? FColor::Yellow : FColor::Red;
				}
			}
		}

		if (bDrawDebug)
		{
			const FVector LineEnd = bHit ? Hit.ImpactPoint : TraceEnd;
			DrawDebugLine(World, TraceStart, LineEnd, DebugColor, false, 0.35f, 0, 1.0f);
		}
	}

	const FGameplayTag WeakspotTag = FGameplayTag::RequestGameplayTag(FName("Event.Hit.Weakspot"), false);
	int32 DamagedCount = 0;

	for (const TPair<AActor*, FShotgunDamageAccum>& Pair : DamageByActor)
	{
		if (!IsValid(Pair.Key) || Pair.Value.TotalDamage <= 0.0f)
		{
			continue;
		}
		const FGameplayTag EventTag = (Pair.Value.bHitWeakspot && WeakspotTag.IsValid()) ? WeakspotTag : FGameplayTag();
		if (CFLF_ApplyDamageToTarget(Pair.Key, Pair.Value.TotalDamage, InstigatorActor, nullptr, EventTag))
		{
			++DamagedCount;
			bOutHitAnyWeakspot |= Pair.Value.bHitWeakspot;
		}
	}

	return DamagedCount;
}

// ----------------------------------------------------------------------------
// 控制器后坐力单帧步进解算（带自动回正与玩家压枪防对抗保护）
// ----------------------------------------------------------------------------
void UFPSAnimFunctionLibrary::CFLF_StepSpringRecoil(
	FVector2D& CurrentRecoilOffset,
	FVector2D& TargetRecoilOffset,
	float PlayerLookPitchInput,
	float DeltaTime,
	float KickInterpSpeed,
	float RecoverySpeed,
	float& OutDeltaYawInput,
	float& OutDeltaPitchInput)
{
	if (DeltaTime <= KINDA_SMALL_NUMBER)
	{
		OutDeltaYawInput = 0.0f;
		OutDeltaPitchInput = 0.0f;
		return;
	}

	// 1. 防抢鼠标保护：玩家主动下拉压枪时抵消待回正的 Pitch 偏移
	if (PlayerLookPitchInput > 0.0f && CurrentRecoilOffset.Y > 0.0f)
	{
		const float Cancelled = FMath::Min(CurrentRecoilOffset.Y, PlayerLookPitchInput);
		CurrentRecoilOffset.Y -= Cancelled;
		TargetRecoilOffset.Y = FMath::Max(0.0f, TargetRecoilOffset.Y - Cancelled);
	}

	const FVector2D PrevOffset = CurrentRecoilOffset;

	// 2. 目标偏移平滑衰减回 0（触发自动回正）
	const float SafeRecoverySpeed = FMath::Max(0.1f, RecoverySpeed);
	TargetRecoilOffset = FMath::Vector2DInterpTo(TargetRecoilOffset, FVector2D::ZeroVector, DeltaTime, SafeRecoverySpeed);

	// 3. 当前偏移高速追赶目标
	const float SafeKickSpeed = FMath::Max(0.1f, KickInterpSpeed);
	const float ActiveSpeed = (TargetRecoilOffset.SizeSquared() > CurrentRecoilOffset.SizeSquared())
		? SafeKickSpeed
		: SafeRecoverySpeed;
	CurrentRecoilOffset = FMath::Vector2DInterpTo(CurrentRecoilOffset, TargetRecoilOffset, DeltaTime, ActiveSpeed);

	// 4. 输出本帧相对增量（UE5 中负 Pitch = 抬头，因此取反）
	const FVector2D Delta = CurrentRecoilOffset - PrevOffset;
	OutDeltaYawInput = Delta.X;
	OutDeltaPitchInput = -Delta.Y;
}

// ----------------------------------------------------------------------------
// 空中踩怪弹反击退 (CFLF_ApplyKickBounceKnockback)
// ----------------------------------------------------------------------------
bool UFPSAnimFunctionLibrary::CFLF_ApplyKickBounceKnockback(
	AActor* VictimActor,
	AActor* InstigatorActor,
	float HorizontalSpeed,
	float VerticalZ)
{
	if (!VictimActor || !InstigatorActor || VictimActor == InstigatorActor)
	{
		return false;
	}

	if (const ADoomBaseCharacter* DoomChar = Cast<ADoomBaseCharacter>(VictimActor))
	{
		if (DoomChar->bIsDead)
		{
			return false;
		}
	}

	if (UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(VictimActor))
	{
		const FGameplayTag DeadTag = FGameplayTag::RequestGameplayTag(FName("State.Dead"), false);
		if (DeadTag.IsValid() && ASC->HasMatchingGameplayTag(DeadTag))
		{
			return false;
		}
	}

	FVector PushDir = (VictimActor->GetActorLocation() - InstigatorActor->GetActorLocation()).GetSafeNormal2D();
	if (PushDir.IsNearlyZero())
	{
		PushDir = InstigatorActor->GetActorForwardVector().GetSafeNormal2D();
	}
	if (PushDir.IsNearlyZero())
	{
		return false;
	}

	if (ACharacter* VictimChar = Cast<ACharacter>(VictimActor))
	{
		if (UCharacterMovementComponent* MoveComp = VictimChar->GetCharacterMovement())
		{
			if (MoveComp->MovementMode == MOVE_Flying)
			{
				FVector NewVel = MoveComp->Velocity * 0.25f + PushDir * FMath::Max(0.0f, HorizontalSpeed) + FVector(0.0f, 0.0f, VerticalZ * 0.4f);
				MoveComp->Velocity = NewVel.GetClampedToMaxSize(900.0f);
				return true;
			}
		}

		VictimChar->LaunchCharacter(
			PushDir * FMath::Max(0.0f, HorizontalSpeed) + FVector(0.0f, 0.0f, VerticalZ),
			true,
			true
		);
		return true;
	}

	return false;
}

// ----------------------------------------------------------------------------
// 玩家击杀触发死亡连锁殉爆 (CFLF_TriggerPlayerKillChainExplosion)
// ----------------------------------------------------------------------------
int32 UFPSAnimFunctionLibrary::CFLF_TriggerPlayerKillChainExplosion(
	AActor* DeadBotActor,
	AActor* KillerActor,
	float Radius,
	float BaseDamage,
	float ImpulseStrength)
{
	if (!DeadBotActor || !KillerActor || KillerActor == DeadBotActor)
	{
		return 0;
	}

	UWorld* World = DeadBotActor->GetWorld();
	if (!World)
	{
		return 0;
	}

	// 仅在玩家击杀时触发连锁殉爆（主动自爆 Killer==Self 或 AI 互殴不触发二次引爆）
	bool bKillerIsPlayer = false;
	if (const UAbilitySystemComponent* KillerASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(KillerActor))
	{
		const FGameplayTag PlayerTag = FGameplayTag::RequestGameplayTag(FName("Team.Player"), false);
		bKillerIsPlayer = PlayerTag.IsValid() && KillerASC->HasMatchingGameplayTag(PlayerTag);
	}
	if (!bKillerIsPlayer)
	{
		if (const APawn* KillerPawn = Cast<APawn>(KillerActor))
		{
			bKillerIsPlayer = KillerPawn->IsPlayerControlled();
		}
		else if (const APawn* InstPawn = KillerActor->GetInstigator())
		{
			bKillerIsPlayer = InstPawn->IsPlayerControlled();
		}
	}

	if (!bKillerIsPlayer)
	{
		return 0;
	}

	const FVector Center = DeadBotActor->GetActorLocation();
	if (UNiagaraSystem* VFX = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/Core/VFX/NS_ImpactSparks_Armor.NS_ImpactSparks_Armor")))
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, VFX, Center, FRotator::ZeroRotator);
	}

	return CFLF_ExplodeRadialDamage(
		DeadBotActor,
		KillerActor,
		Center,
		Radius,
		BaseDamage,
		0.35f,
		ImpulseStrength,
		false
	);
}

// ----------------------------------------------------------------------------
// 平滑对齐模型到地面斜坡法线 (CFLF_AlignMeshToFloorSlope)
// ----------------------------------------------------------------------------
void UFPSAnimFunctionLibrary::CFLF_AlignMeshToFloorSlope(
	ACharacter* Character,
	USceneComponent* MeshToTilt,
	float DeltaTime,
	float InterpSpeed,
	float MaxTiltDeg,
	float BaseYawOffset)
{
	if (!Character || !MeshToTilt || DeltaTime <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	FVector FloorNormal = FVector::UpVector;
	if (const UCharacterMovementComponent* MoveComp = Character->GetCharacterMovement())
	{
		if (MoveComp->IsMovingOnGround() && MoveComp->CurrentFloor.bBlockingHit)
		{
			const FVector HitNorm = MoveComp->CurrentFloor.HitResult.ImpactNormal.GetSafeNormal();
			if (!HitNorm.IsNearlyZero())
			{
				const float MaxRad = FMath::DegreesToRadians(FMath::Clamp(MaxTiltDeg, 0.0f, 75.0f));
				const float CosAngle = FMath::Clamp(FVector::DotProduct(FVector::UpVector, HitNorm), -1.0f, 1.0f);
				const float Angle = FMath::Acos(CosAngle);
				if (Angle > MaxRad && Angle > KINDA_SMALL_NUMBER)
				{
					const FVector Axis = FVector::CrossProduct(FVector::UpVector, HitNorm).GetSafeNormal();
					FloorNormal = FQuat(Axis, MaxRad).RotateVector(FVector::UpVector);
				}
				else
				{
					FloorNormal = HitNorm;
				}
			}
		}
	}

	FVector ActorFwd2D = Character->GetActorForwardVector().GetSafeNormal2D();
	if (ActorFwd2D.IsNearlyZero())
	{
		ActorFwd2D = FVector::ForwardVector;
	}

	const FMatrix SlopeWorldMat = FRotationMatrix::MakeFromZX(FloorNormal, ActorFwd2D);
	const FQuat SlopeLocalQuat = Character->GetActorTransform().InverseTransformRotation(SlopeWorldMat.ToQuat());
	const FRotator DesiredRelRot = (SlopeLocalQuat * FQuat(FRotator(0.0f, BaseYawOffset, 0.0f))).Rotator();
	const FRotator Smoothed = FMath::RInterpTo(MeshToTilt->GetRelativeRotation(), DesiredRelRot, DeltaTime, FMath::Max(0.1f, InterpSpeed));
	MeshToTilt->SetRelativeRotation(Smoothed);
}
