// Copyright Epic Games, Inc. All Rights Reserved.

#include "FPSAnimFunctionLibrary.h"
#include "DoomAttributeSet.h"
#include "DoomBaseCharacter.h"
#include "CombatEventBusSubsystem.h"
#include "DroneFlightComponent.h"
#include "EnemyAnimBase.h"
#include "GASCoreAssetSettings.h"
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
#include "Components/SceneComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "ProjectileVisualConvergenceComponent.h"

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
			EffectiveGEClass = UGASCoreAssetSettings::Get()->DefaultDamageGEClass.LoadSynchronous();
		}

		if (EffectiveGEClass)
		{
			FGameplayEffectContextHandle Context = TargetASC->MakeEffectContext();
			Context.AddInstigator(InstigatorActor, InstigatorActor);

			FGameplayEffectSpecHandle SpecHandle = TargetASC->MakeOutgoingSpec(EffectiveGEClass, 1.0f, Context);
			if (SpecHandle.IsValid())
			{
				const FGameplayTag WeakspotTag = FGameplayTag::RequestGameplayTag(FName("Event.Hit.Weakspot"), false);
				const bool bIsWeakspot = WeakspotTag.IsValid() && HitEventTag.IsValid() && HitEventTag.MatchesTag(WeakspotTag);

				float EffectiveDamage = DamageAmount;
				static const FGameplayTag DeployedTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Stance.Deployed"), false);
				if (DeployedTag.IsValid()
					&& TargetASC->HasMatchingGameplayTag(DeployedTag)
					&& !bIsWeakspot
					&& InstigatorActor
					&& InstigatorActor != TargetActor)
				{
					const FVector ToInstigator2D = (InstigatorActor->GetActorLocation() - TargetActor->GetActorLocation()).GetSafeNormal2D();
					const FVector Forward2D = TargetActor->GetActorForwardVector().GetSafeNormal2D();
					if (!ToInstigator2D.IsNearlyZero() && FVector::DotProduct(Forward2D, ToInstigator2D) >= FMath::Cos(FMath::DegreesToRadians(55.0f)))
					{
						EffectiveDamage *= 0.72f;
						if (UCombatEventBusSubsystem* EventBus = TargetActor->GetWorld() ? TargetActor->GetWorld()->GetSubsystem<UCombatEventBusSubsystem>() : nullptr)
						{
							EventBus->BroadcastSurfaceFeedback(
								EGASFeedbackEvent::Impact,
								EPhysicalSurface::SurfaceType2,
								TargetActor->GetActorLocation() + FVector(0.0f, 0.0f, 55.0f),
								-ToInstigator2D,
								TargetActor
							);
						}
					}
				}

				FGameplayTag DamageTag = FGameplayTag::RequestGameplayTag(FName("Data.Damage"), false);
				if (DamageTag.IsValid())
				{
					SpecHandle.Data->SetSetByCallerMagnitude(DamageTag, -FMath::Abs(EffectiveDamage));
				}

				TargetASC->ApplyGameplayEffectSpecToSelf(*SpecHandle.Data.Get());

				const ADoomBaseCharacter* VictimDoomAfter = Cast<ADoomBaseCharacter>(TargetActor);
				const bool bVictimDiedNow = (VictimDoomAfter && VictimDoomAfter->bIsDead);

				if (UCombatEventBusSubsystem* EventBus = TargetActor->GetWorld() ? TargetActor->GetWorld()->GetSubsystem<UCombatEventBusSubsystem>() : nullptr)
				{
					EventBus->BroadcastCombatHit(
						InstigatorActor,
						TargetActor,
						bIsWeakspot,
						EffectiveDamage,
						bVictimDiedNow,
						TargetActor->GetActorLocation(),
						FVector::UpVector
					);
				}

				if (InstigatorActor != TargetActor)
				{
					if (const APawn* VictimPawn = Cast<APawn>(TargetActor); !VictimPawn || !VictimPawn->IsPlayerControlled())
					{
						if (!bIsWeakspot && !bVictimDiedNow)
						{
							if (UEnemyRigDriverComponent* RigDriver = TargetActor->FindComponentByClass<UEnemyRigDriverComponent>())
							{
								RigDriver->PlayDirectionalLightHitReact(InstigatorActor);
							}
						}
					}
					else if (ADoomBaseCharacter* VictimDoom = Cast<ADoomBaseCharacter>(TargetActor); VictimDoom && !bVictimDiedNow)
					{
						VictimDoom->TriggerDirectionalHurtKick(InstigatorActor, 3.6f);
					}
				}

				// 累计躯干伤害打断蓄力（阈值暴露给蓝图 ADoomBaseCharacter::ChargeInterruptDamageThreshold）
				bool bSentPoiseBreak = false;
				if (!bVictimDiedNow && !bIsWeakspot && InstigatorActor != TargetActor)
				{
					if (ADoomBaseCharacter* VictimDoom = Cast<ADoomBaseCharacter>(TargetActor))
					{
						if (VictimDoom->AccumulateChargeInterruptDamage(EffectiveDamage, InstigatorActor) && WeakspotTag.IsValid())
						{
							FGameplayEventData StaggerPayload;
							StaggerPayload.EventTag = WeakspotTag;
							StaggerPayload.Instigator = InstigatorActor;
							StaggerPayload.Target = TargetActor;
							StaggerPayload.EventMagnitude = EffectiveDamage;
							UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(TargetActor, WeakspotTag, StaggerPayload);
							bSentPoiseBreak = true;
						}
					}
				}

				// 关键守卫：已死亡目标绝不再派发受击/硬直事件（根治爆头击杀尸体起立！）
				if (!bVictimDiedNow && HitEventTag.IsValid() && !(bSentPoiseBreak && HitEventTag == WeakspotTag))
				{
					FGameplayEventData Payload;
					Payload.EventTag = HitEventTag;
					Payload.Instigator = InstigatorActor;
					Payload.Target = TargetActor;
					Payload.EventMagnitude = EffectiveDamage;
					UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(TargetActor, HitEventTag, Payload);
				}

				return true;
			}
		}
	}

	// 2. 传统通用 Fallback：对非 GAS 对象调用引擎原生伤害
	AController* InstigatorController = InstigatorActor ? InstigatorActor->GetInstigatorController() : nullptr;
	UGameplayStatics::ApplyDamage(TargetActor, DamageAmount, InstigatorController, InstigatorActor, nullptr);

	// 仅对 Pawn 级受击目标广播战斗命中，避免无 ASC 的墙体/静态场景触发战斗配乐、受击闪白与顿帧
	if (TargetActor->IsA<APawn>())
	{
		if (UCombatEventBusSubsystem* EventBus = TargetActor->GetWorld() ? TargetActor->GetWorld()->GetSubsystem<UCombatEventBusSubsystem>() : nullptr)
		{
			const FGameplayTag WeakspotTag = FGameplayTag::RequestGameplayTag(FName("Event.Hit.Weakspot"), false);
			const bool bIsWeakspot = WeakspotTag.IsValid() && HitEventTag.IsValid() && HitEventTag.MatchesTag(WeakspotTag);
			EventBus->BroadcastCombatHit(
				InstigatorActor,
				TargetActor,
				bIsWeakspot,
				DamageAmount,
				false,
				TargetActor->GetActorLocation(),
				FVector::UpVector
			);
		}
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

	if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
	{
		EventBus->BroadcastSurfaceFeedback(
			EGASFeedbackEvent::Explosion,
			EPhysicalSurface::SurfaceType_Default,
			ExplodeCenter,
			FVector::UpVector,
			DamageCauser
		);
		EventBus->BroadcastThreatPriorityDuck(0.24f, 0.45f, 1.0f);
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

// ----------------------------------------------------------------------------
// 玩家逻辑开火解算（摄像机轴 + 40cm 防穿墙短扫掠 + 枪口世界坐标）
// ----------------------------------------------------------------------------
void UFPSAnimFunctionLibrary::CFLF_ResolvePlayerFireAimSolution(
	AActor* PlayerActor,
	USceneComponent* WeaponMesh,
	FName MuzzleSocketName,
	float ForwardOffsetCm,
	float WallBackoffCm,
	float SweepRadiusCm,
	FVector& OutLogicalOrigin,
	FVector& OutLogicalDir,
	FVector& OutMuzzleLocation)
{
	OutLogicalOrigin = FVector::ZeroVector;
	OutLogicalDir = FVector::ForwardVector;
	OutMuzzleLocation = FVector::ZeroVector;

	if (!PlayerActor)
	{
		return;
	}

	FVector EyeLoc = PlayerActor->GetActorLocation();
	FVector Forward = PlayerActor->GetActorForwardVector();

	if (const APawn* Pawn = Cast<APawn>(PlayerActor))
	{
		if (const APlayerController* PC = Cast<APlayerController>(Pawn->GetController()))
		{
			if (PC->PlayerCameraManager)
			{
				EyeLoc = PC->PlayerCameraManager->GetCameraLocation();
				Forward = PC->PlayerCameraManager->GetCameraRotation().Vector();
			}
			else
			{
				EyeLoc = Pawn->GetPawnViewLocation();
				Forward = Pawn->GetBaseAimRotation().Vector();
			}
		}
		else
		{
			EyeLoc = Pawn->GetPawnViewLocation();
			Forward = Pawn->GetBaseAimRotation().Vector();
		}
	}
	else
	{
		FRotator EyeRot = FRotator::ZeroRotator;
		PlayerActor->GetActorEyesViewPoint(EyeLoc, EyeRot);
		Forward = EyeRot.Vector();
	}

	Forward = Forward.GetSafeNormal();
	if (Forward.IsNearlyZero())
	{
		Forward = FVector::ForwardVector;
	}

	const float SafeForwardOffset = FMath::Max(0.0f, ForwardOffsetCm);
	const float SafeBackoff = FMath::Max(0.0f, WallBackoffCm);
	const float SafeRadius = FMath::Max(1.0f, SweepRadiusCm);

	OutLogicalOrigin = EyeLoc + Forward * SafeForwardOffset;

	if (UWorld* World = PlayerActor->GetWorld(); World && SafeForwardOffset > 0.0f)
	{
		FHitResult Hit;
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(ResolvePlayerFireAim), false, PlayerActor);
		QueryParams.AddIgnoredActor(PlayerActor);
		if (WeaponMesh && WeaponMesh->GetOwner() && WeaponMesh->GetOwner() != PlayerActor)
		{
			QueryParams.AddIgnoredActor(WeaponMesh->GetOwner());
		}

		const FVector SweepEnd = EyeLoc + Forward * SafeForwardOffset;
		const bool bHit = World->SweepSingleByChannel(
			Hit,
			EyeLoc,
			SweepEnd,
			FQuat::Identity,
			ECC_Visibility,
			FCollisionShape::MakeSphere(SafeRadius),
			QueryParams
		);

		if (bHit)
		{
			OutLogicalOrigin = EyeLoc + Forward * FMath::Max(0.0f, Hit.Distance - SafeBackoff);
		}
	}

	OutLogicalDir = Forward;
	OutMuzzleLocation = (WeaponMesh && !MuzzleSocketName.IsNone() && WeaponMesh->DoesSocketExist(MuzzleSocketName))
		? WeaponMesh->GetSocketLocation(MuzzleSocketName)
		: OutLogicalOrigin;
}

// ----------------------------------------------------------------------------
// 触发弹丸枪口 80ms 视觉收敛（自动复用或动态挂载收敛组件）
// ----------------------------------------------------------------------------
void UFPSAnimFunctionLibrary::CFLF_InitProjectileVisualConvergence(
	AActor* ProjectileActor,
	FVector MuzzleWorldLocation,
	float ConvergeDuration)
{
	if (!IsValid(ProjectileActor))
	{
		return;
	}

	UProjectileVisualConvergenceComponent* Comp = ProjectileActor->FindComponentByClass<UProjectileVisualConvergenceComponent>();
	if (!Comp)
	{
		Comp = NewObject<UProjectileVisualConvergenceComponent>(ProjectileActor, TEXT("ProjectileVisualConvergence"));
		if (!Comp)
		{
			return;
		}
		ProjectileActor->AddInstanceComponent(Comp);
		Comp->RegisterComponent();
	}

	Comp->InitConvergence(MuzzleWorldLocation, ConvergeDuration);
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
	if (!DeadBotActor->FindComponentByClass<UDroneFlightComponent>())
	{
		const UGASCoreAssetSettings* AssetSettings = UGASCoreAssetSettings::Get();
		UNiagaraSystem* VFX = AssetSettings->DefaultKamikazeExplodeSmallVFX.LoadSynchronous();
		if (!VFX)
		{
			VFX = AssetSettings->DefaultImpactSparksVFX.LoadSynchronous();
		}
		if (VFX)
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, VFX, Center, FRotator::ZeroRotator, FVector::OneVector, true, true, ENCPoolMethod::AutoRelease, true);
		}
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
