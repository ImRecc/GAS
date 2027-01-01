// Copyright Epic Games, Inc. All Rights Reserved.

#include "FPSAnimFunctionLibrary.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Components/PrimitiveComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "CombatEventBusSubsystem.h"
#include "CombatJuiceSubsystem.h"
#include "DoomAttributeSet.h"
#include "DoomBaseCharacter.h"
#include "EnemyAnimBase.h"
#include "GASAudioSubsystem.h"
#include "GASCoreAssetSettings.h"
#include "AbilitySystemComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/WorldSettings.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"
#include "Misc/App.h"

// ----------------------------------------------------------------------------
// 径向武器轮盘扇区解析算法 (CFLF_CalculateRadialSector)
// 纯数学无状态，输入为屏幕空间虚拟光标 (+X 右, +Y 下)，输出 12 点钟为 0° 的顺时针角度
// ----------------------------------------------------------------------------
void UFPSAnimFunctionLibrary::CFLF_CalculateRadialSector(
	FVector2D InCursorVector,
	int32 NumSectors,
	float DeadZone,
	float& OutAngleDegrees,
	int32& OutSectorIndex,
	bool& bOutInDeadZone)
{
	const int32 SafeSectors = FMath::Max(1, NumSectors);

	const float SafeDeadZone = FMath::Max(0.0f, DeadZone);
	if (InCursorVector.SizeSquared() < SafeDeadZone * SafeDeadZone)
	{
		OutAngleDegrees = 0.0f;
		OutSectorIndex = -1;
		bOutInDeadZone = true;
		return;
	}

	bOutInDeadZone = false;

	const float AngleDeg = FMath::RadiansToDegrees(FMath::Atan2(InCursorVector.X, -InCursorVector.Y));
	OutAngleDegrees = FMath::Fmod(AngleDeg + 360.0f, 360.0f);

	const float SectorStep = 360.0f / static_cast<float>(SafeSectors);
	const float ShiftedAngle = FMath::Fmod(OutAngleDegrees + (SectorStep * 0.5f), 360.0f);
	OutSectorIndex = FMath::FloorToInt(ShiftedAngle / SectorStep) % SafeSectors;
}

// ----------------------------------------------------------------------------
// 获取未受 TimeDilation 缩放的引擎真实绝对时间步长（秒）
// ----------------------------------------------------------------------------
float UFPSAnimFunctionLibrary::CFLF_GetUnscaledDeltaTime()
{
	return FApp::GetDeltaTime();
}

// ----------------------------------------------------------------------------
// 向四周抛洒带随机物理旋转和初速度的实体掉落物 (Halo 式爆装备 / 防堆叠环形分布)
// ----------------------------------------------------------------------------
void UFPSAnimFunctionLibrary::CFLF_SpawnScatteredPickups(
	const UObject* WorldContextObject,
	TSubclassOf<AActor> PickupClass,
	FVector CenterLocation,
	int32 Count,
	float ScatterRadius,
	float UpwardImpulse,
	float OutwardImpulse,
	float RandomAngularImpulse)
{
	if (!WorldContextObject || !PickupClass || Count <= 0)
	{
		return;
	}

	UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull);
	if (!World)
	{
		return;
	}

	FVector ActualCenter = CenterLocation;
	if (ActualCenter.IsNearlyZero(1.0f))
	{
		if (const AActor* ContextActor = Cast<AActor>(WorldContextObject))
		{
			ActualCenter = ContextActor->GetActorLocation();
		}
	}

	const float BaseAngleDeg = FMath::FRandRange(0.0f, 360.0f);
	const float StepAngleDeg = 360.0f / static_cast<float>(Count);

	for (int32 i = 0; i < Count; ++i)
	{
		const float AngleDeg = BaseAngleDeg + StepAngleDeg * static_cast<float>(i) + FMath::FRandRange(-12.0f, 12.0f);
		const float AngleRad = FMath::DegreesToRadians(AngleDeg);

		const FVector HorizontalDir(FMath::Cos(AngleRad), FMath::Sin(AngleRad), 0.0f);
		const float ActualRadius = ScatterRadius + FMath::FRandRange(-5.0f, 15.0f);
		const FVector SpawnLoc = ActualCenter + HorizontalDir * ActualRadius + FVector(0.0f, 0.0f, 25.0f);
		const FRotator SpawnRot(0.0f, AngleDeg, 0.0f);

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		AActor* SpawnedPickup = World->SpawnActor<AActor>(PickupClass, SpawnLoc, SpawnRot, SpawnParams);
		if (!SpawnedPickup)
		{
			continue;
		}

		UPrimitiveComponent* PrimComp = Cast<UPrimitiveComponent>(SpawnedPickup->GetRootComponent());
		if (!PrimComp)
		{
			PrimComp = SpawnedPickup->FindComponentByClass<UPrimitiveComponent>();
		}

		if (PrimComp && PrimComp->IsSimulatingPhysics())
		{
			const FVector Impulse = HorizontalDir * OutwardImpulse + FVector(0.0f, 0.0f, UpwardImpulse + FMath::FRandRange(-25.0f, 25.0f));
			PrimComp->AddImpulse(Impulse, NAME_None, true);

			const FVector RandomSpin(
				FMath::FRandRange(-1.0f, 1.0f),
				FMath::FRandRange(-1.0f, 1.0f),
				FMath::FRandRange(-1.0f, 1.0f)
			);
			PrimComp->AddAngularImpulseInDegrees(RandomSpin.GetSafeNormal() * RandomAngularImpulse, NAME_None, true);
		}
	}
}

// ----------------------------------------------------------------------------
// 环形花瓣状抛洒掉落物数组 (CFLF_SpawnScatteredPickupList)
// ----------------------------------------------------------------------------
void UFPSAnimFunctionLibrary::CFLF_SpawnScatteredPickupList(
	const UObject* WorldContextObject,
	const TArray<TSubclassOf<AActor>>& PickupClasses,
	FVector CenterLocation,
	float ScatterRadius,
	float UpwardImpulse,
	float OutwardImpulse,
	float RandomAngularImpulse)
{
	if (!WorldContextObject || PickupClasses.IsEmpty())
	{
		return;
	}

	UWorld* World = WorldContextObject->GetWorld();
	if (!World)
	{
		return;
	}

	if (CenterLocation.IsNearlyZero())
	{
		if (const AActor* ContextActor = Cast<AActor>(WorldContextObject))
		{
			CenterLocation = ContextActor->GetActorLocation();
		}
	}

	const int32 Count = PickupClasses.Num();
	const float AngleStep = 360.0f / static_cast<float>(Count);

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	for (int32 i = 0; i < Count; ++i)
	{
		TSubclassOf<AActor> PickupClass = PickupClasses[i];
		if (!PickupClass)
		{
			continue;
		}

		const float BaseAngle = i * AngleStep;
		const float Jitter = FMath::FRandRange(-12.0f, 12.0f);
		const float Radians = FMath::DegreesToRadians(BaseAngle + Jitter);

		const FVector Offset(FMath::Cos(Radians) * ScatterRadius, FMath::Sin(Radians) * ScatterRadius, 10.0f);
		const FVector SpawnLoc = CenterLocation + Offset;
		const FRotator SpawnRot(0.0f, FMath::FRandRange(0.0f, 360.0f), 0.0f);

		AActor* SpawnedPickup = World->SpawnActor<AActor>(PickupClass, SpawnLoc, SpawnRot, SpawnParams);
		if (!SpawnedPickup)
		{
			continue;
		}

		UPrimitiveComponent* PrimComp = Cast<UPrimitiveComponent>(SpawnedPickup->GetRootComponent());
		if (!PrimComp)
		{
			PrimComp = SpawnedPickup->FindComponentByClass<UPrimitiveComponent>();
		}

		if (PrimComp)
		{
			if (!PrimComp->IsSimulatingPhysics())
			{
				PrimComp->SetSimulatePhysics(true);
			}

			FVector LaunchVel = FVector(FMath::Cos(Radians), FMath::Sin(Radians), 0.0f) * OutwardImpulse;
			LaunchVel.Z = UpwardImpulse + FMath::FRandRange(-30.0f, 30.0f);

			PrimComp->AddImpulse(LaunchVel, NAME_None, true);

			FVector RandomSpin(
				FMath::FRandRange(-1.0f, 1.0f),
				FMath::FRandRange(-1.0f, 1.0f),
				FMath::FRandRange(-1.0f, 1.0f)
			);
			PrimComp->AddAngularImpulseInDegrees(RandomSpin.GetSafeNormal() * RandomAngularImpulse, NAME_None, true);
		}
	}
}

// ----------------------------------------------------------------------------
// 在命中点生成瞬态无阴影爆闪点光源 (CFLF_SpawnImpactFlash)
// ----------------------------------------------------------------------------
void UFPSAnimFunctionLibrary::CFLF_SpawnImpactFlash(
	const UObject* WorldContextObject,
	FVector HitLocation,
	FVector HitNormal,
	FLinearColor LightColor,
	float Intensity,
	float Radius,
	float LifeTime)
{
	if (!WorldContextObject)
	{
		return;
	}

	UWorld* World = nullptr;
	if (WorldContextObject)
	{
		World = WorldContextObject->GetWorld();
	}
	if (!World && GEngine)
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.WorldType == EWorldType::Game || Context.WorldType == EWorldType::PIE)
			{
				World = Context.World();
				if (World)
				{
					break;
				}
			}
		}
	}
	if (!World || World->bIsTearingDown || !World->GetWorldSettings())
	{
		return;
	}

	const FVector SpawnLoc = HitLocation + (HitNormal.GetSafeNormal() * 12.0f);

	AWorldSettings* WorldSettings = World->GetWorldSettings();
	UPointLightComponent* LightComp = NewObject<UPointLightComponent>(WorldSettings);
	if (!LightComp)
	{
		return;
	}

	WorldSettings->AddInstanceComponent(LightComp);
	LightComp->RegisterComponentWithWorld(World);
	LightComp->SetWorldLocation(SpawnLoc);
	LightComp->SetLightColor(LightColor);
	LightComp->SetIntensity(Intensity);
	LightComp->SetAttenuationRadius(Radius);
	LightComp->SetCastShadows(false);
	LightComp->SetVolumetricScatteringIntensity(0.0f);
	LightComp->bUseInverseSquaredFalloff = false;

	const float SafeLife = FMath::Max(0.02f, LifeTime);
	if (UCombatJuiceSubsystem* JuiceSub = World->GetSubsystem<UCombatJuiceSubsystem>())
	{
		JuiceSub->RegisterTransientLight(LightComp, SafeLife);
	}
	else
	{
		FTimerHandle Handle;
		TWeakObjectPtr<UPointLightComponent> WeakLight(LightComp);
		World->GetTimerManager().SetTimer(Handle, [WeakLight]()
		{
			if (UPointLightComponent* L = WeakLight.Get(); IsValid(L))
			{
				L->DestroyComponent();
			}
		}, SafeLife, false);
	}
}

// ----------------------------------------------------------------------------
// 生成零 MID 瞬态动能光束/红外战术激光圆柱 (CFLF_SpawnTransientBeam)
// ----------------------------------------------------------------------------
void UFPSAnimFunctionLibrary::CFLF_SpawnTransientBeam(
	const UObject* WorldContextObject,
	FVector StartLocation,
	FVector EndLocation,
	float RadiusCm,
	FLinearColor BeamColor,
	float EmissiveBoost,
	float LifeTimeSec,
	bool bFadeOut)
{
	if (!WorldContextObject)
	{
		return;
	}

	const FVector Delta = EndLocation - StartLocation;
	const float Length = Delta.Size();
	if (Length < 2.0f)
	{
		return;
	}

	UWorld* World = WorldContextObject->GetWorld();
	if (!World && GEngine)
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.WorldType == EWorldType::Game || Context.WorldType == EWorldType::PIE)
			{
				World = Context.World();
				if (World)
				{
					break;
				}
			}
		}
	}
	if (!World || World->bIsTearingDown || !World->GetWorldSettings())
	{
		return;
	}

	static TWeakObjectPtr<UStaticMesh> CachedCylinderMesh;
	if (!CachedCylinderMesh.IsValid())
	{
		CachedCylinderMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	}
	if (!CachedCylinderMesh.IsValid())
	{
		return;
	}

	AWorldSettings* WorldSettings = World->GetWorldSettings();
	UStaticMeshComponent* BeamComp = NewObject<UStaticMeshComponent>(WorldSettings);
	if (!BeamComp)
	{
		return;
	}

	BeamComp->SetStaticMesh(CachedCylinderMesh.Get());
	if (UMaterialInterface* BeamMat = UGASCoreAssetSettings::Get()->DefaultKineticBeamMaterial.LoadSynchronous())
	{
		BeamComp->SetMaterial(0, BeamMat);
	}

	BeamComp->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	BeamComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BeamComp->SetGenerateOverlapEvents(false);
	BeamComp->SetCastShadow(false);
	BeamComp->SetReceivesDecals(false);
	BeamComp->bVisibleInReflectionCaptures = false;

	const FVector MidPoint = (StartLocation + EndLocation) * 0.5f;
	const FRotator BeamRot = FRotationMatrix::MakeFromZ(Delta / Length).Rotator();
	const float ScaleXY = FMath::Max(0.004f, RadiusCm / 50.0f);
	const float ScaleZ = Length / 100.0f;

	WorldSettings->AddInstanceComponent(BeamComp);
	BeamComp->RegisterComponentWithWorld(World);
	BeamComp->SetWorldLocationAndRotation(MidPoint, BeamRot);
	BeamComp->SetWorldScale3D(FVector(ScaleXY, ScaleXY, ScaleZ));

	BeamComp->SetCustomPrimitiveDataFloat(0, BeamColor.R);
	BeamComp->SetCustomPrimitiveDataFloat(1, BeamColor.G);
	BeamComp->SetCustomPrimitiveDataFloat(2, BeamColor.B);
	BeamComp->SetCustomPrimitiveDataFloat(3, EmissiveBoost);

	const float SafeLife = FMath::Max(0.02f, LifeTimeSec);
	if (UCombatJuiceSubsystem* JuiceSub = World->GetSubsystem<UCombatJuiceSubsystem>())
	{
		JuiceSub->RegisterTransientBeam(BeamComp, SafeLife, EmissiveBoost, bFadeOut);
	}
	else
	{
		FTimerHandle Handle;
		TWeakObjectPtr<UStaticMeshComponent> WeakBeam(BeamComp);
		World->GetTimerManager().SetTimer(Handle, [WeakBeam]()
		{
			if (UStaticMeshComponent* B = WeakBeam.Get(); IsValid(B))
			{
				B->DestroyComponent();
			}
		}, SafeLife, false);
	}
}

// ----------------------------------------------------------------------------
// 在武器枪口播放池化火光 Niagara 并生成 50ms 无阴影瞬态点光 (CFLF_SpawnMuzzleFlashAndLight)
// ----------------------------------------------------------------------------
void UFPSAnimFunctionLibrary::CFLF_SpawnMuzzleFlashAndLight(
	const UObject* WorldContextObject,
	AActor* WeaponActor,
	FName MuzzleSocketName,
	UNiagaraSystem* MuzzleVFX,
	FLinearColor LightColor,
	float LightIntensity,
	float LightRadius,
	float LightLifeTimeSec,
	float VFXScale)
{
	if (!WeaponActor)
	{
		return;
	}

	UWorld* World = WeaponActor->GetWorld();
	if (!World && WorldContextObject)
	{
		World = WorldContextObject->GetWorld();
	}
	if (!World || World->bIsTearingDown || !World->GetWorldSettings())
	{
		return;
	}

	USceneComponent* AttachComp = WeaponActor->FindComponentByClass<USkeletalMeshComponent>();
	if (!AttachComp)
	{
		AttachComp = WeaponActor->GetRootComponent();
	}

	FName SocketToUse = NAME_None;
	FVector MuzzleWorldLoc = WeaponActor->GetActorLocation() + WeaponActor->GetActorForwardVector() * 40.0f;
	if (AttachComp && !MuzzleSocketName.IsNone() && AttachComp->DoesSocketExist(MuzzleSocketName))
	{
		SocketToUse = MuzzleSocketName;
		MuzzleWorldLoc = AttachComp->GetSocketLocation(MuzzleSocketName);
	}
	else if (UEnemyRigDriverComponent* Rig = WeaponActor->FindComponentByClass<UEnemyRigDriverComponent>())
	{
		FTransform MuzzleTf;
		if (Rig->GetStandardSocketTransform(MuzzleSocketName.IsNone() ? FName("Socket_Muzzle") : MuzzleSocketName, MuzzleTf))
		{
			MuzzleWorldLoc = MuzzleTf.GetLocation();
		}
	}
	else if (AttachComp)
	{
		MuzzleWorldLoc = AttachComp->GetComponentLocation() + AttachComp->GetForwardVector() * 40.0f;
	}

	if (MuzzleVFX && AttachComp)
	{
		if (UNiagaraComponent* VFXComp = UNiagaraFunctionLibrary::SpawnSystemAttached(
			MuzzleVFX,
			AttachComp,
			SocketToUse,
			FVector::ZeroVector,
			FRotator::ZeroRotator,
			EAttachLocation::SnapToTarget,
			true,
			true,
			ENCPoolMethod::AutoRelease))
		{
			VFXComp->SetRelativeScale3D(FVector(FMath::Max(0.05f, VFXScale)));
		}
	}

	AWorldSettings* WorldSettings = World->GetWorldSettings();
	UPointLightComponent* LightComp = NewObject<UPointLightComponent>(WorldSettings);
	if (!LightComp)
	{
		return;
	}

	WorldSettings->AddInstanceComponent(LightComp);
	LightComp->RegisterComponentWithWorld(World);
	LightComp->SetWorldLocation(MuzzleWorldLoc);
	LightComp->SetLightColor(LightColor);
	LightComp->SetIntensity(LightIntensity);
	LightComp->SetAttenuationRadius(LightRadius);
	LightComp->SetCastShadows(false);
	LightComp->SetVolumetricScatteringIntensity(0.0f);
	LightComp->bUseInverseSquaredFalloff = false;

	const float SafeLife = FMath::Clamp(LightLifeTimeSec, 0.02f, 0.25f);
	if (UCombatJuiceSubsystem* JuiceSub = World->GetSubsystem<UCombatJuiceSubsystem>())
	{
		JuiceSub->RegisterTransientLight(LightComp, SafeLife);
	}
	else
	{
		FTimerHandle Handle;
		TWeakObjectPtr<UPointLightComponent> WeakLight(LightComp);
		World->GetTimerManager().SetTimer(Handle, [WeakLight]()
		{
			if (UPointLightComponent* L = WeakLight.Get(); IsValid(L))
			{
				L->DestroyComponent();
			}
		}, SafeLife, false);
	}
}

// ----------------------------------------------------------------------------
// 重载关卡前的安全清理 (CFLF_PrepareSafeLevelRestart)
// ----------------------------------------------------------------------------
void UFPSAnimFunctionLibrary::CFLF_PrepareSafeLevelRestart(const UObject* WorldContextObject)
{
	if (!WorldContextObject)
	{
		return;
	}
	UWorld* World = WorldContextObject->GetWorld();
	if (!World)
	{
		return;
	}

	if (UCombatJuiceSubsystem* JuiceSub = World->GetSubsystem<UCombatJuiceSubsystem>())
	{
		JuiceSub->ResetAllTransientEffects();
	}
	else if (!World->bIsTearingDown && World->GetWorldSettings())
	{
		UGameplayStatics::SetGlobalTimeDilation(World, 1.0f);
	}

	if (APlayerController* PC = World->GetFirstPlayerController())
	{
		if (PC->PlayerCameraManager)
		{
			PC->PlayerCameraManager->StopAllCameraShakes(true);
		}
	}

	if (UGASAudioSubsystem* AudioSub = World->GetSubsystem<UGASAudioSubsystem>())
	{
		AudioSub->StopAllManagedLoopsForActor(nullptr, 0.0f);
	}
}

// ----------------------------------------------------------------------------
// 零卸载原地复活玩家 (CFLF_SoftRespawnPlayer)
// ----------------------------------------------------------------------------
bool UFPSAnimFunctionLibrary::CFLF_SoftRespawnPlayer(AActor* PlayerActor)
{
	ADoomBaseCharacter* PlayerChar = Cast<ADoomBaseCharacter>(PlayerActor);
	if (!PlayerChar)
	{
		return false;
	}
	UWorld* World = PlayerChar->GetWorld();
	if (!World)
	{
		return false;
	}

	CFLF_PrepareSafeLevelRestart(PlayerChar);

	PlayerChar->bIsDead = false;

	if (UAbilitySystemComponent* ASC = PlayerChar->GetAbilitySystemComponent())
	{
		ASC->CancelAllAbilities();

		const FGameplayTag DeathTag = FGameplayTag::RequestGameplayTag(FName("State.Dead"), false);
		if (DeathTag.IsValid())
		{
			ASC->RemoveLooseGameplayTag(DeathTag);
		}

		const float MaxHP = FMath::Max(1.0f, ASC->GetNumericAttribute(UDoomAttributeSet::GetMaxHealthAttribute()));
		ASC->SetNumericAttributeBase(UDoomAttributeSet::GetHealthAttribute(), MaxHP);

		const float MaxDash = FMath::Max(1.0f, ASC->GetNumericAttribute(UDoomAttributeSet::GetMaxDashCountAttribute()));
		ASC->SetNumericAttributeBase(UDoomAttributeSet::GetDashCountAttribute(), MaxDash);
	}

	if (UGASAudioSubsystem* AudioSub = World->GetSubsystem<UGASAudioSubsystem>())
	{
		AudioSub->ClearThreatPriorityDuck();
	}
	if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
	{
		EventBus->BroadcastClearMusicSuppression();
	}

	PlayerChar->ResetTransientPlayerFeedback();

	AActor* StartSpot = nullptr;
	if (AGameModeBase* GM = World->GetAuthGameMode())
	{
		StartSpot = GM->FindPlayerStart(PlayerChar->GetController());
	}
	if (!StartSpot)
	{
		StartSpot = UGameplayStatics::GetActorOfClass(World, APlayerStart::StaticClass());
	}

	if (StartSpot)
	{
		PlayerChar->SetActorLocationAndRotation(
			StartSpot->GetActorLocation(),
			FRotator(0.0f, StartSpot->GetActorRotation().Yaw, 0.0f),
			false,
			nullptr,
			ETeleportType::TeleportPhysics
		);
		if (AController* Ctrl = PlayerChar->GetController())
		{
			Ctrl->SetControlRotation(FRotator(0.0f, StartSpot->GetActorRotation().Yaw, 0.0f));
		}
	}

	if (UCharacterMovementComponent* CMC = PlayerChar->GetCharacterMovement())
	{
		CMC->StopMovementImmediately();
		CMC->SetMovementMode(MOVE_Walking);
	}

	PlayerChar->BroadcastCurrentHUDAttributes();
	return true;
}
