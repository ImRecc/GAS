#include "DoomBaseCharacter.h"
#include "Abilities/GameplayAbility.h"
#include "AbilitySystemComponent.h"
#include "AIController.h"
#include "BotTacticalProfile.h"
#include "CombatEventBusSubsystem.h"
#include "DoomAttributeSet.h"
#include "DroneFlightComponent.h"
#include "GASCoreAssetSettings.h"
#include "NavFilters/NavigationQueryFilter.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "RainNightProfileData.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Camera/CameraComponent.h"
#include "Camera/CameraShakeBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "UObject/UnrealType.h"

ADoomBaseCharacter::ADoomBaseCharacter()
{
	// 1. 创建 AbilitySystemComponent (大脑)
	AbilitySystemComponent = CreateDefaultSubobject<UAbilitySystemComponent>(TEXT("AbilitySystemComponent"));

	// 2. 创建 Attributes (属性集)
	Attributes = CreateDefaultSubobject<UDoomAttributeSet>(TEXT("Attributes"));

	// 3. 默认 Doom Eternal 充能节奏：每格 1.4 秒
	DashRechargeInterval = 1.4f;

	// 4. 赛博霓虹浮尘粒子组件（基类默认不自动激活，仅玩家 BP_PlayerCharacter 开启）
	CyberMotesVFX = CreateDefaultSubobject<UNiagaraComponent>(TEXT("CyberMotesVFX"));
	CyberMotesVFX->SetupAttachment(RootComponent);
	CyberMotesVFX->bAutoActivate = false;
	CyberMotesVFX->SetRelativeLocation(FVector(150.0f, 0.0f, 120.0f));

	// 4b. 方案 R1 跟随式 GPU 空间细雨丝（无碰撞，仅玩家开启）
	RainStreaksVFX = CreateDefaultSubobject<UNiagaraComponent>(TEXT("RainStreaksVFX"));
	RainStreaksVFX->SetupAttachment(RootComponent);
	RainStreaksVFX->bAutoActivate = false;
	RainStreaksVFX->SetCastShadow(false);
	RainStreaksVFX->SetRelativeLocation(FVector(260.0f, 0.0f, 260.0f));

	// 5. 同心无顶底圆柱相机雨幕（NoCollision、CastShadow=false，附着胶囊体以保持竖直方向）
	auto InitRainCurtainMesh = [this](const TCHAR* CompName) -> UStaticMeshComponent*
	{
		UStaticMeshComponent* Comp = CreateDefaultSubobject<UStaticMeshComponent>(CompName);
		Comp->SetupAttachment(RootComponent);
		Comp->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCastShadow(false);
		Comp->SetReceivesDecals(false);
		Comp->SetGenerateOverlapEvents(false);
		Comp->bVisibleInReflectionCaptures = false;
		Comp->SetVisibility(false);
		Comp->SetHiddenInGame(true);
		return Comp;
	};

	RainCurtainInnerMesh = InitRainCurtainMesh(TEXT("RainCurtainInnerMesh"));
	RainCurtainOuterMesh = InitRainCurtainMesh(TEXT("RainCurtainOuterMesh"));
}

UAbilitySystemComponent* ADoomBaseCharacter::GetAbilitySystemComponent() const
{
	return AbilitySystemComponent;
}

void ADoomBaseCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);

	// 初始化 ASC ActorInfo (OwnerActor = this, AvatarActor = this)
	if (AbilitySystemComponent)
	{
		AbilitySystemComponent->InitAbilityActorInfo(this, this);
		BindHUDAttributeDelegates();

		// 若配置了默认攻击技能卡带，自动赋予 ASC
		if (DefaultAttackAbility && !AbilitySystemComponent->FindAbilitySpecFromClass(DefaultAttackAbility))
		{
			AbilitySystemComponent->GiveAbility(FGameplayAbilitySpec(DefaultAttackAbility, 1, INDEX_NONE, this));
		}
	}

	ApplyBotNavigationSettings(NewController);
}

void ADoomBaseCharacter::BeginPlay()
{
	Super::BeginPlay();

	// 容错安全检查：确保在非 Controller 附身或客户端情况下也能监听到属性
	BindHUDAttributeDelegates();

	// 确保在 BeginPlay 时也尝试赋予攻击技能卡带（若尚未赋予）
	if (DefaultAttackAbility && AbilitySystemComponent && !AbilitySystemComponent->FindAbilitySpecFromClass(DefaultAttackAbility))
	{
		AbilitySystemComponent->GiveAbility(FGameplayAbilitySpec(DefaultAttackAbility, 1, INDEX_NONE, this));
	}

	ApplyBotNavigationSettings(GetController());
	RefreshAtmosphereVFX();
}

void ADoomBaseCharacter::ApplyBotNavigationSettings(AController* TargetController)
{
	if (IsPlayerControlled())
	{
		return;
	}

	AController* EffectiveController = TargetController ? TargetController : GetController();
	if (AAIController* AIC = Cast<AAIController>(EffectiveController))
	{
		if (BotNavFilterClass)
		{
			if (FClassProperty* FilterProp = FindFProperty<FClassProperty>(AAIController::StaticClass(), TEXT("DefaultNavigationFilterClass")))
			{
				FilterProp->SetPropertyValue_InContainer(AIC, BotNavFilterClass.Get());
			}
		}
	}

	if (bEnableRunningLeapNavigation && !FindComponentByClass<UDroneFlightComponent>())
	{
		if (UCharacterMovementComponent* CMC = GetCharacterMovement())
		{
			if (FNavMovementProperties* NavProps = CMC->GetNavMovementProperties())
			{
				NavProps->bUseAccelerationForPaths = true;
				NavProps->bUseFixedBrakingDistanceForPaths = true;
				NavProps->FixedPathBrakingDistance = FMath::Max(20.0f, RunningLeapFixedBrakingDistCm);
			}
		}
	}
}

void ADoomBaseCharacter::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	// 1. 钩爪程序化第一人称手臂/镜头弹簧（非激活时零开销）
	if (bGrappleProceduralActive)
	{
		const float SafeDt = FMath::Clamp(DeltaTime, 0.0005f, 0.033f);
		const float SafeReturn = FMath::Clamp(GrappleArmsReturnTimeSec, 0.08f, 1.0f);
		constexpr float Zeta = 0.85f;
		const float OmegaN = 4.0f / (Zeta * SafeReturn);
		const float Stiffness = OmegaN * OmegaN;

		GrappleArmsOffsetLoc = UKismetMathLibrary::VectorSpringInterp(
			GrappleArmsOffsetLoc, FVector::ZeroVector, GrappleArmsLocSpring, Stiffness, Zeta, SafeDt, 1.0f);
		GrappleArmsOffsetRotVec = UKismetMathLibrary::VectorSpringInterp(
			GrappleArmsOffsetRotVec, FVector::ZeroVector, GrappleArmsRotSpring, Stiffness, Zeta, SafeDt, 1.0f);
		CurrentProceduralCameraRollDeg = FMath::FInterpTo(
			CurrentProceduralCameraRollDeg, TargetProceduralCameraRollDeg, SafeDt, CameraRollInterpSpeed);

		if (USkeletalMeshComponent* ArmsMesh = GetFirstPersonArmsMeshComponent())
		{
			if (bHasCachedArmsBaseTransform)
			{
				ArmsMesh->SetRelativeLocation(CachedArmsBaseRelLoc + GrappleArmsOffsetLoc);
				ArmsMesh->SetRelativeRotation(
					CachedArmsBaseRelRot + FRotator(GrappleArmsOffsetRotVec.X, GrappleArmsOffsetRotVec.Y, GrappleArmsOffsetRotVec.Z));
			}
		}

		if (UCameraComponent* FPCam = GetFirstPersonCameraComponent())
		{
			if (bHasCachedCameraBaseRoll)
			{
				FRotator CamRelRot = FPCam->GetRelativeRotation();
				CamRelRot.Roll = CachedCameraBaseRelRoll + CurrentProceduralCameraRollDeg;
				FPCam->SetRelativeRotation(CamRelRot);
			}
		}

		const bool bArmsSettled =
			GrappleArmsOffsetLoc.IsNearlyZero(0.01f) &&
			GrappleArmsLocSpring.Velocity.IsNearlyZero(0.05f) &&
			GrappleArmsOffsetRotVec.IsNearlyZero(0.01f) &&
			GrappleArmsRotSpring.Velocity.IsNearlyZero(0.05f);
		const bool bRollSettled =
			FMath::IsNearlyZero(TargetProceduralCameraRollDeg, 0.01f) &&
			FMath::IsNearlyZero(CurrentProceduralCameraRollDeg, 0.01f);

		if (bArmsSettled && bRollSettled)
		{
			GrappleArmsOffsetLoc = FVector::ZeroVector;
			GrappleArmsOffsetRotVec = FVector::ZeroVector;
			GrappleArmsLocSpring = FVectorSpringState();
			GrappleArmsRotSpring = FVectorSpringState();
			CurrentProceduralCameraRollDeg = 0.0f;
			TargetProceduralCameraRollDeg = 0.0f;
			bGrappleProceduralActive = false;

			if (USkeletalMeshComponent* ArmsMesh = GetFirstPersonArmsMeshComponent())
			{
				if (bHasCachedArmsBaseTransform)
				{
					ArmsMesh->SetRelativeLocation(CachedArmsBaseRelLoc);
					ArmsMesh->SetRelativeRotation(CachedArmsBaseRelRot);
				}
			}
			if (UCameraComponent* FPCam = GetFirstPersonCameraComponent())
			{
				if (bHasCachedCameraBaseRoll)
				{
					FRotator CamRelRot = FPCam->GetRelativeRotation();
					CamRelRot.Roll = CachedCameraBaseRelRoll + CurrentStrafeRollDeg + CurrentHurtRollDeg;
					FPCam->SetRelativeRotation(CamRelRot);
				}
			}
		}
	}

	// 1b. 常规左右横移/冲刺 Roll + 受击方向性镜头倾斜衰减（仅本地玩家）
	if (IsPlayerControlled() && !bIsDead)
	{
		const float SafeRollDt = FMath::Clamp(DeltaTime, 0.0005f, 0.033f);
		float TargetStrafeRoll = 0.0f;
		if (bEnableStrafeCameraRoll)
		{
			const float BaseSpeed = (GetCharacterMovement() && GetCharacterMovement()->MaxWalkSpeed > 100.0f)
				? GetCharacterMovement()->MaxWalkSpeed
				: 650.0f;
			const float RightVel = FVector::DotProduct(GetVelocity(), GetActorRightVector());
			const float RightAlpha = FMath::Clamp(RightVel / FMath::Max(400.0f, BaseSpeed), -1.0f, 1.0f);
			float RollMult = 1.0f;
			if (AbilitySystemComponent)
			{
				static const FGameplayTag DashTag = FGameplayTag::RequestGameplayTag(FName("State.Dashing"), false);
				if (DashTag.IsValid() && AbilitySystemComponent->HasMatchingGameplayTag(DashTag))
				{
					RollMult = DashRollMultiplier;
				}
			}
			TargetStrafeRoll = RightAlpha * MaxStrafeRollDeg * RollMult;
		}

		CurrentStrafeRollDeg = FMath::FInterpTo(CurrentStrafeRollDeg, TargetStrafeRoll, SafeRollDt, StrafeRollInterpSpeed);
		CurrentHurtRollDeg = FMath::FInterpTo(CurrentHurtRollDeg, 0.0f, SafeRollDt, 14.0f);

		if (UCameraComponent* FPCam = GetFirstPersonCameraComponent())
		{
			EnsureProceduralFPCaches();
			if (bHasCachedCameraBaseRoll)
			{
				const float CombinedRoll = CurrentProceduralCameraRollDeg + CurrentStrafeRollDeg + CurrentHurtRollDeg;
				FRotator CamRelRot = FPCam->GetRelativeRotation();
				if (FMath::Abs(CombinedRoll) > 0.01f || FMath::Abs(CamRelRot.Roll - CachedCameraBaseRelRoll) > 0.01f)
				{
					CamRelRot.Roll = CachedCameraBaseRelRoll + CombinedRoll;
					FPCam->SetRelativeRotation(CamRelRot);
				}
			}
		}
	}

	if (!bEnableAutoFootsteps || bIsDead || (bAutoFootstepsPlayerOnly && !IsPlayerControlled()))
	{
		return;
	}

	const UCharacterMovementComponent* CMC = GetCharacterMovement();
	if (!CMC || !CMC->IsMovingOnGround())
	{
		// 腾空时不计步，落稳开始跑动时可快速响出落地后的第一脚
		AccumulatedFootstepDistanceCm = FootstepStrideDistanceCm * 0.65f;
		return;
	}

	if (const UWorld* World = GetWorld())
	{
		if (PostLandFootstepMuteSeconds > 0.0f && (World->GetTimeSeconds() - LastLandedWorldTime) < static_cast<double>(PostLandFootstepMuteSeconds))
		{
			AccumulatedFootstepDistanceCm = 0.0f;
			return;
		}
	}

	bool bSuppressFootsteps = false;
	if (AbilitySystemComponent)
	{
		const FGameplayTag SlideTag = FGameplayTag::RequestGameplayTag(FName("Ability.CrouchSlide"), false);
		const FGameplayTag CrouchSlideStateTag = FGameplayTag::RequestGameplayTag(FName("State.CrouchSliding"), false);
		const FGameplayTag WallSlideTag = FGameplayTag::RequestGameplayTag(FName("State.Movement.WallSliding"), false);
		const FGameplayTag GrapplingTag = FGameplayTag::RequestGameplayTag(FName("State.Movement.Grappling"), false);
		if ((SlideTag.IsValid() && AbilitySystemComponent->HasMatchingGameplayTag(SlideTag))
			|| (CrouchSlideStateTag.IsValid() && AbilitySystemComponent->HasMatchingGameplayTag(CrouchSlideStateTag))
			|| (WallSlideTag.IsValid() && AbilitySystemComponent->HasMatchingGameplayTag(WallSlideTag))
			|| (GrapplingTag.IsValid() && AbilitySystemComponent->HasMatchingGameplayTag(GrapplingTag)))
		{
			bSuppressFootsteps = true;
		}
	}

	if (bSuppressFootsteps)
	{
		AccumulatedFootstepDistanceCm = 0.0f;
		return;
	}

	const float HorizSpeed = GetVelocity().Size2D();
	if (HorizSpeed < MinFootstepSpeedCmPerSec)
	{
		AccumulatedFootstepDistanceCm = FMath::Max(0.0f, AccumulatedFootstepDistanceCm - 300.0f * DeltaTime);
		return;
	}

	const bool bIsPlayer = IsPlayerControlled();
	if (!bIsPlayer)
	{
		if (const UWorld* World = GetWorld())
		{
			if (const APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0))
			{
				const float MaxDistSq = FMath::Square(FMath::Max(300.0f, BotFootstepMaxAudibleDistCm));
				if (FVector::DistSquared(GetActorLocation(), PlayerPawn->GetActorLocation()) > MaxDistSq)
				{
					AccumulatedFootstepDistanceCm = 0.0f;
					return;
				}
			}
		}
	}

	const float SafeStride = FMath::Max(FootstepStrideDistanceCm, 40.0f);
	AccumulatedFootstepDistanceCm += HorizSpeed * DeltaTime;
	if (AccumulatedFootstepDistanceCm >= SafeStride)
	{
		AccumulatedFootstepDistanceCm = FMath::Fmod(AccumulatedFootstepDistanceCm, SafeStride);
		if (UCombatEventBusSubsystem* EventBus = GetWorld() ? GetWorld()->GetSubsystem<UCombatEventBusSubsystem>() : nullptr)
		{
			const FHitResult& FloorHit = CMC->CurrentFloor.HitResult;
			const EPhysicalSurface Surface = FloorHit.PhysMaterial.IsValid()
				? UPhysicalMaterial::DetermineSurfaceType(FloorHit.PhysMaterial.Get())
				: EPhysicalSurface::SurfaceType_Default;
			const FVector FootLoc = FloorHit.bBlockingHit && !FloorHit.ImpactPoint.IsNearlyZero()
				? FVector(FloorHit.ImpactPoint)
				: (GetActorLocation() - FVector(0.0f, 0.0f, 80.0f));
			const FVector FootNormal = FloorHit.bBlockingHit && !FloorHit.ImpactNormal.IsNearlyZero()
				? FVector(FloorHit.ImpactNormal)
				: FVector::UpVector;
			const float Vol = bIsPlayer ? (bIsCrouched ? 0.45f : 1.0f) : BotFootstepVolumeScale;
			const float Pitch = bIsPlayer ? 1.0f : BotFootstepPitchScale;
			EventBus->BroadcastSurfaceFeedback(EGASFeedbackEvent::Footstep, Surface, FootLoc, FootNormal, this, Vol, Pitch);
		}
	}
}

void ADoomBaseCharacter::RefreshAtmosphereVFX()
{
	const bool bIsRuntimeWorld = GetWorld() && GetWorld()->IsGameWorld();
	const bool bAllowForPawn = !bIsRuntimeWorld || IsPlayerControlled();

	// 1. 赛博受光浮尘粒子 (NS_CyberMotes)
	if (CyberMotesVFX)
	{
		const bool bProfileMotes = RainNightProfile ? RainNightProfile->bEnableCyberMotes : true;
		const bool bShouldMotes = bEnableCyberMotes && bProfileMotes && bAllowForPawn;

		if (bShouldMotes && !CyberMotesVFX->GetAsset())
		{
			if (UNiagaraSystem* MotesSys = UGASCoreAssetSettings::Get()->DefaultCyberMotesVFX.LoadSynchronous())
			{
				CyberMotesVFX->SetAsset(MotesSys);
			}
		}

		if (bShouldMotes && CyberMotesVFX->GetAsset())
		{
			if (RainNightProfile)
			{
				CyberMotesVFX->SetVariableFloat(FName(TEXT("SpawnRate")), RainNightProfile->CyberMotesSpawnRate);
				CyberMotesVFX->SetVariableLinearColor(FName(TEXT("MistColor")), RainNightProfile->CyberMotesColor);
			}
			CyberMotesVFX->SetVisibility(true);
			CyberMotesVFX->SetHiddenInGame(false);
			CyberMotesVFX->Activate(true);
		}
		else
		{
			CyberMotesVFX->Deactivate();
			CyberMotesVFX->SetVisibility(false);
			CyberMotesVFX->SetHiddenInGame(true);
		}
	}

	// 1b. 方案 R1 跟随式 GPU 空间细雨丝 (NS_RainStreaks)
	if (RainStreaksVFX)
	{
		const bool bProfileStreaks = RainNightProfile ? RainNightProfile->bEnableRainStreaks : true;
		const bool bShouldStreaks = bEnableRainStreaks && bProfileStreaks && bAllowForPawn;

		if (bShouldStreaks && !RainStreaksVFX->GetAsset())
		{
			if (UNiagaraSystem* RainSys = UGASCoreAssetSettings::Get()->DefaultRainStreaksVFX.LoadSynchronous())
			{
				RainStreaksVFX->SetAsset(RainSys);
			}
		}

		if (bShouldStreaks && RainStreaksVFX->GetAsset())
		{
			if (RainNightProfile)
			{
				RainStreaksVFX->SetVariableFloat(FName(TEXT("SpawnRate")), RainNightProfile->RainStreaksSpawnRate);
				RainStreaksVFX->SetVariableLinearColor(FName(TEXT("RainColor")), RainNightProfile->RainStreaksColor);
			}
			RainStreaksVFX->SetVisibility(true);
			RainStreaksVFX->SetHiddenInGame(false);
			RainStreaksVFX->Activate(true);
		}
		else
		{
			RainStreaksVFX->Deactivate();
			RainStreaksVFX->SetVisibility(false);
			RainStreaksVFX->SetHiddenInGame(true);
		}
	}

	// 2. 纯材质双层同心相机雨幕圆柱 (SM_OpenCylinder + MI_RainCurtain_Inner/Outer)
	const bool bProfileCurtain = RainNightProfile ? RainNightProfile->bEnableRainCurtain : true;
	const bool bShouldCurtain = bEnableRainCurtain && bProfileCurtain && bAllowForPawn;

	const float InnerR = RainNightProfile ? RainNightProfile->RainCurtainInnerRadiusCm : RainCurtainInnerRadiusCm;
	const float OuterR = RainNightProfile ? RainNightProfile->RainCurtainOuterRadiusCm : RainCurtainOuterRadiusCm;
	const float HeightCm = RainNightProfile ? RainNightProfile->RainCurtainHeightCm : RainCurtainHeightCm;

	const UGASCoreAssetSettings* AssetSettings = UGASCoreAssetSettings::Get();
	UStaticMesh* OpenCyl = bShouldCurtain
		? AssetSettings->DefaultOpenCylinderMesh.LoadSynchronous()
		: nullptr;

	auto ConfigureCurtain = [bShouldCurtain, OpenCyl, HeightCm](UStaticMeshComponent* MeshComp, float RadiusCm, const TSoftObjectPtr<UMaterialInterface>& MatPtr)
	{
		if (!MeshComp)
		{
			return;
		}
		if (!bShouldCurtain || !OpenCyl)
		{
			MeshComp->SetVisibility(false);
			MeshComp->SetHiddenInGame(true);
			return;
		}
		if (MeshComp->GetStaticMesh() != OpenCyl)
		{
			MeshComp->SetStaticMesh(OpenCyl);
		}
		if (!MeshComp->GetMaterial(0))
		{
			if (UMaterialInterface* Mat = MatPtr.LoadSynchronous())
			{
				MeshComp->SetMaterial(0, Mat);
			}
		}
		// SM_OpenCylinder 默认半径 100cm、高度 100cm
		const float ScaleXY = FMath::Max(60.0f, RadiusCm) / 100.0f;
		const float ScaleZ = FMath::Max(200.0f, HeightCm) / 100.0f;
		MeshComp->SetRelativeLocation(FVector(0.0f, 0.0f, 80.0f));
		MeshComp->SetRelativeScale3D(FVector(ScaleXY, ScaleXY, ScaleZ));
		MeshComp->SetVisibility(true);
		MeshComp->SetHiddenInGame(false);
	};

	ConfigureCurtain(RainCurtainInnerMesh, InnerR, AssetSettings->DefaultRainCurtainInnerMaterial);
	ConfigureCurtain(RainCurtainOuterMesh, OuterR, AssetSettings->DefaultRainCurtainOuterMaterial);
}

#if WITH_EDITOR
void ADoomBaseCharacter::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	RefreshAtmosphereVFX();
}
#endif

void ADoomBaseCharacter::Landed(const FHitResult& Hit)
{
	// Super::Landed 会清零 Velocity.Z，必须在之前捕获下落速度
	const float FallSpeed = FMath::Abs(GetVelocity().Z);

	RestoreBallisticMovementParams();

	Super::Landed(Hit);

	if (const UWorld* World = GetWorld())
	{
		LastLandedWorldTime = World->GetTimeSeconds();
	}
	AccumulatedFootstepDistanceCm = 0.0f;

	if (FallSpeed >= 260.0f)
	{
		if (UCombatEventBusSubsystem* EventBus = GetWorld() ? GetWorld()->GetSubsystem<UCombatEventBusSubsystem>() : nullptr)
		{
			const EPhysicalSurface Surface = Hit.PhysMaterial.IsValid()
				? UPhysicalMaterial::DetermineSurfaceType(Hit.PhysMaterial.Get())
				: EPhysicalSurface::SurfaceType_Default;
			const float VolScale = FMath::GetMappedRangeValueClamped(FVector2D(260.0f, 1100.0f), FVector2D(0.45f, 1.0f), FallSpeed);
			const FVector LandLoc = Hit.ImpactPoint.IsNearlyZero() ? GetActorLocation() : FVector(Hit.ImpactPoint);
			const FVector LandNormal = Hit.ImpactNormal.IsNearlyZero() ? FVector::UpVector : FVector(Hit.ImpactNormal);
			EventBus->BroadcastSurfaceFeedback(EGASFeedbackEvent::Land, Surface, LandLoc, LandNormal, this, VolScale);
		}
	}

	// 着地时广播 GAS 状态事件
	if (AbilitySystemComponent)
	{
		FGameplayTag EventTag = FGameplayTag::RequestGameplayTag(FName("State.Movement.Landed"));
		FGameplayEventData Payload;
		UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(this, EventTag, Payload);
	}
}

void ADoomBaseCharacter::ExecuteBallisticArcLaunch(FVector LaunchVelocity, float ExpectedDurationSeconds)
{
	if (UCharacterMovementComponent* CMC = GetCharacterMovement())
	{
		if (!bIsInBallisticArc)
		{
			SavedBrakingDecelFalling = CMC->BrakingDecelerationFalling;
			SavedFallingLateralFriction = CMC->FallingLateralFriction;
			bIsInBallisticArc = true;
		}
		CMC->BrakingDecelerationFalling = 0.0f;
		CMC->FallingLateralFriction = 0.0f;
	}

	LaunchCharacter(LaunchVelocity, true, true);

	if (UWorld* World = GetWorld())
	{
		const float Timeout = FMath::Clamp(ExpectedDurationSeconds + 0.45f, 0.35f, 3.0f);
		World->GetTimerManager().SetTimer(
			BallisticArcRestoreTimerHandle,
			this,
			&ADoomBaseCharacter::RestoreBallisticMovementParams,
			Timeout,
			false
		);
	}
}

void ADoomBaseCharacter::BeginBallisticGravityOverride(float NewGravityScale)
{
	if (NewGravityScale <= 0.05f)
	{
		return;
	}
	if (UCharacterMovementComponent* CMC = GetCharacterMovement())
	{
		if (!bHasSavedGravityScale)
		{
			SavedGravityScale = CMC->GravityScale;
			bHasSavedGravityScale = true;
		}
		CMC->GravityScale = NewGravityScale;
	}
}

void ADoomBaseCharacter::RestoreBallisticMovementParams()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(BallisticArcRestoreTimerHandle);
	}

	UCharacterMovementComponent* CMC = GetCharacterMovement();
	if (bHasSavedGravityScale)
	{
		if (CMC)
		{
			CMC->GravityScale = SavedGravityScale;
		}
		bHasSavedGravityScale = false;
	}

	if (!bIsInBallisticArc)
	{
		return;
	}

	if (CMC)
	{
		CMC->BrakingDecelerationFalling = SavedBrakingDecelFalling;
		CMC->FallingLateralFriction = SavedFallingLateralFriction;
	}
	bIsInBallisticArc = false;
}

void ADoomBaseCharacter::BindHUDAttributeDelegates()
{
	if (!AbilitySystemComponent || !Attributes)
	{
		return;
	}

	auto BindOnce = [this](const FGameplayAttribute& Attr, void (ADoomBaseCharacter::*Func)(const FOnAttributeChangeData&))
	{
		auto& Delegate = AbilitySystemComponent->GetGameplayAttributeValueChangeDelegate(Attr);
		if (!Delegate.IsBoundToObject(this))
		{
			Delegate.AddUObject(this, Func);
		}
	};

	BindOnce(Attributes->GetDashCountAttribute(), &ADoomBaseCharacter::OnDashCountChanged);
	BindOnce(Attributes->GetMaxDashCountAttribute(), &ADoomBaseCharacter::OnMaxDashCountChanged);
	BindOnce(Attributes->GetHealthAttribute(), &ADoomBaseCharacter::OnHealthChanged);
	BindOnce(Attributes->GetMaxHealthAttribute(), &ADoomBaseCharacter::OnMaxHealthChanged);
}

void ADoomBaseCharacter::BroadcastCurrentHUDAttributes()
{
	if (!Attributes)
	{
		return;
	}

	OnPlayerHealthChanged.Broadcast(Attributes->GetHealth(), Attributes->GetMaxHealth(), 0.0f);
	OnPlayerDashChanged.Broadcast(
		FMath::FloorToInt(Attributes->GetDashCount()),
		FMath::FloorToInt(Attributes->GetMaxDashCount()),
		GetDashRechargePercent()
	);
}

void ADoomBaseCharacter::OnHealthChanged(const FOnAttributeChangeData& Data)
{
	if (!Attributes)
	{
		return;
	}

	OnPlayerHealthChanged.Broadcast(Data.NewValue, Attributes->GetMaxHealth(), Data.NewValue - Data.OldValue);
}

void ADoomBaseCharacter::OnMaxHealthChanged(const FOnAttributeChangeData& Data)
{
	if (!Attributes)
	{
		return;
	}

	OnPlayerHealthChanged.Broadcast(Attributes->GetHealth(), Data.NewValue, 0.0f);
}

void ADoomBaseCharacter::OnMaxDashCountChanged(const FOnAttributeChangeData& Data)
{
	if (!Attributes)
	{
		return;
	}

	OnPlayerDashChanged.Broadcast(
		FMath::FloorToInt(Attributes->GetDashCount()),
		FMath::FloorToInt(Data.NewValue),
		GetDashRechargePercent()
	);
}

void ADoomBaseCharacter::OnDashCountChanged(const FOnAttributeChangeData& Data)
{
	if (!Attributes || !GetWorld())
	{
		return;
	}

	if (IsPlayerControlled() && Data.NewValue < Data.OldValue)
	{
		if (UCombatEventBusSubsystem* EventBus = GetWorld()->GetSubsystem<UCombatEventBusSubsystem>())
		{
			EventBus->BroadcastGameplaySFX(EGASFeedbackEvent::Dash, GetActorLocation(), this);
		}
	}

	float CurrentDash = Data.NewValue;
	float MaxDash = Attributes->GetMaxDashCount();

	// 充能已满（如吃电池拾取物直接回满），立即清除定时器
	if (CurrentDash >= MaxDash)
	{
		GetWorld()->GetTimerManager().ClearTimer(DashRechargeTimerHandle);
	}
	else if (!GetWorld()->GetTimerManager().IsTimerActive(DashRechargeTimerHandle))
	{
		// 冲刺次数不足，且当前没有定时器在跑，启动单格 1.4s 序列充能
		GetWorld()->GetTimerManager().SetTimer(
			DashRechargeTimerHandle,
			this,
			&ADoomBaseCharacter::HandleDashRechargeTick,
			FMath::Max(DashRechargeInterval, 0.05f),
			false
		);
	}

	OnPlayerDashChanged.Broadcast(
		FMath::FloorToInt(CurrentDash),
		FMath::FloorToInt(MaxDash),
		GetDashRechargePercent()
	);
}

void ADoomBaseCharacter::HandleDashRechargeTick()
{
	if (!Attributes || !GetWorld() || bIsDead)
	{
		return;
	}

	float CurrentDash = Attributes->GetDashCount();
	float MaxDash = Attributes->GetMaxDashCount();

	if (CurrentDash < MaxDash)
	{
		float NewDash = FMath::Min(CurrentDash + 1.0f, MaxDash);
		Attributes->SetDashCount(NewDash);
		OnDashChargeRecharged(NewDash);

		if (IsPlayerControlled())
		{
			if (UCombatEventBusSubsystem* EventBus = GetWorld()->GetSubsystem<UCombatEventBusSubsystem>())
			{
				EventBus->BroadcastGameplaySFX(EGASFeedbackEvent::DashReady, GetActorLocation(), this);
			}
		}
	}

	// 序列充能核心：若充满一格后依然小于上限（例如连续按了两次冲刺），无缝接着充下一格
	if (Attributes->GetDashCount() < Attributes->GetMaxDashCount())
	{
		GetWorld()->GetTimerManager().SetTimer(
			DashRechargeTimerHandle,
			this,
			&ADoomBaseCharacter::HandleDashRechargeTick,
			FMath::Max(DashRechargeInterval, 0.05f),
			false
		);
	}
	else
	{
		GetWorld()->GetTimerManager().ClearTimer(DashRechargeTimerHandle);
	}

	OnPlayerDashChanged.Broadcast(
		FMath::FloorToInt(Attributes->GetDashCount()),
		FMath::FloorToInt(Attributes->GetMaxDashCount()),
		GetDashRechargePercent()
	);
}

float ADoomBaseCharacter::GetDashRechargePercent() const
{
	if (!Attributes)
	{
		return 1.0f;
	}

	if (Attributes->GetDashCount() >= Attributes->GetMaxDashCount())
	{
		return 1.0f;
	}

	if (GetWorld() && GetWorld()->GetTimerManager().IsTimerActive(DashRechargeTimerHandle))
	{
		float Elapsed = GetWorld()->GetTimerManager().GetTimerElapsed(DashRechargeTimerHandle);
		return FMath::Clamp(Elapsed / FMath::Max(DashRechargeInterval, 0.001f), 0.0f, 1.0f);
	}

	return 0.0f;
}

void ADoomBaseCharacter::ResetDashRechargeTimer()
{
	if (!Attributes || !GetWorld())
	{
		return;
	}

	if (Attributes->GetDashCount() >= Attributes->GetMaxDashCount())
	{
		GetWorld()->GetTimerManager().ClearTimer(DashRechargeTimerHandle);
	}
	else
	{
		GetWorld()->GetTimerManager().SetTimer(
			DashRechargeTimerHandle,
			this,
			&ADoomBaseCharacter::HandleDashRechargeTick,
			FMath::Max(DashRechargeInterval, 0.05f),
			false
		);
	}
}

UCameraComponent* ADoomBaseCharacter::GetFirstPersonCameraComponent() const
{
	if (!CachedFPCamera.IsValid())
	{
		CachedFPCamera = FindComponentByClass<UCameraComponent>();
	}
	return CachedFPCamera.Get();
}

USkeletalMeshComponent* ADoomBaseCharacter::GetFirstPersonArmsMeshComponent() const
{
	if (!CachedFPArmsMesh.IsValid())
	{
		USkeletalMeshComponent* Fallback = nullptr;
		TInlineComponentArray<USkeletalMeshComponent*> SkelComps(this);
		for (USkeletalMeshComponent* Comp : SkelComps)
		{
			if (!Comp || Comp == GetMesh())
			{
				continue;
			}
			if (Comp->GetName().Contains(TEXT("arms"), ESearchCase::IgnoreCase))
			{
				CachedFPArmsMesh = Comp;
				break;
			}
			if (!Fallback)
			{
				Fallback = Comp;
			}
		}
		if (!CachedFPArmsMesh.IsValid() && Fallback)
		{
			CachedFPArmsMesh = Fallback;
		}
	}
	return CachedFPArmsMesh.Get();
}

void ADoomBaseCharacter::EnsureProceduralFPCaches()
{
	if (!bHasCachedArmsBaseTransform)
	{
		if (USkeletalMeshComponent* ArmsMesh = GetFirstPersonArmsMeshComponent())
		{
			CachedArmsBaseRelLoc = ArmsMesh->GetRelativeLocation();
			CachedArmsBaseRelRot = ArmsMesh->GetRelativeRotation();
			bHasCachedArmsBaseTransform = true;
		}
	}
	if (!bHasCachedCameraBaseRoll)
	{
		if (UCameraComponent* FPCam = GetFirstPersonCameraComponent())
		{
			CachedCameraBaseRelRoll = FPCam->GetRelativeRotation().Roll;
			bHasCachedCameraBaseRoll = true;
		}
	}
}

void ADoomBaseCharacter::TriggerProceduralGrappleImpulse(
	FVector LocalArmsOffsetImpulseCm,
	FRotator LocalArmsRotImpulseDeg,
	float CameraRollImpulseDeg,
	float ReturnTimeSec)
{
	EnsureProceduralFPCaches();

	GrappleArmsReturnTimeSec = FMath::Clamp(ReturnTimeSec, 0.08f, 1.0f);
	constexpr float Zeta = 0.85f;
	const float OmegaN = 4.0f / (Zeta * GrappleArmsReturnTimeSec);
	const float VelScale = OmegaN * 2.5f;

	GrappleArmsLocSpring.Velocity += LocalArmsOffsetImpulseCm * VelScale;
	GrappleArmsRotSpring.Velocity += FVector(LocalArmsRotImpulseDeg.Pitch, LocalArmsRotImpulseDeg.Yaw, LocalArmsRotImpulseDeg.Roll) * VelScale;
	GrappleArmsLocSpring.Velocity = GrappleArmsLocSpring.Velocity.GetClampedToMaxSize(180.0f);
	GrappleArmsRotSpring.Velocity = GrappleArmsRotSpring.Velocity.GetClampedToMaxSize(360.0f);

	CurrentProceduralCameraRollDeg = FMath::Clamp(CurrentProceduralCameraRollDeg + CameraRollImpulseDeg, -6.0f, 6.0f);
	bGrappleProceduralActive = true;
}

void ADoomBaseCharacter::SetProceduralCameraRollTarget(float TargetRollDeg, float InterpSpeed)
{
	EnsureProceduralFPCaches();
	TargetProceduralCameraRollDeg = FMath::Clamp(TargetRollDeg, -6.0f, 6.0f);
	CameraRollInterpSpeed = FMath::Max(1.0f, InterpSpeed);
	bGrappleProceduralActive = true;
}

void ADoomBaseCharacter::RequestTargetFOV(float NewTargetFOV, float InterpSpeed)
{
	if (UFunction* Fn = FindFunction(FName(TEXT("F_SetTargetFOV"))))
	{
		uint8* ParamBuf = static_cast<uint8*>(FMemory_Alloca(Fn->ParmsSize));
		FMemory::Memzero(ParamBuf, Fn->ParmsSize);
		for (TFieldIterator<FProperty> It(Fn); It && (It->PropertyFlags & CPF_Parm); ++It)
		{
			It->InitializeValue_InContainer(ParamBuf);
			if (It->GetFName() == FName(TEXT("NewTargetFOV")))
			{
				if (const FDoubleProperty* DP = CastField<FDoubleProperty>(*It))
				{
					DP->SetPropertyValue_InContainer(ParamBuf, static_cast<double>(NewTargetFOV));
				}
				else if (const FFloatProperty* FP = CastField<FFloatProperty>(*It))
				{
					FP->SetPropertyValue_InContainer(ParamBuf, NewTargetFOV);
				}
			}
			else if (It->GetFName() == FName(TEXT("NewInterpSpeed")))
			{
				if (const FDoubleProperty* DP = CastField<FDoubleProperty>(*It))
				{
					DP->SetPropertyValue_InContainer(ParamBuf, static_cast<double>(InterpSpeed));
				}
				else if (const FFloatProperty* FP = CastField<FFloatProperty>(*It))
				{
					FP->SetPropertyValue_InContainer(ParamBuf, InterpSpeed);
				}
			}
		}

		ProcessEvent(Fn, ParamBuf);

		for (TFieldIterator<FProperty> It(Fn); It && (It->PropertyFlags & CPF_Parm); ++It)
		{
			It->DestroyValue_InContainer(ParamBuf);
		}
		return;
	}

	if (UCameraComponent* FPCam = GetFirstPersonCameraComponent())
	{
		FPCam->SetFieldOfView(NewTargetFOV);
	}
}

void ADoomBaseCharacter::TriggerFOVPulse(float DeltaFOVDeg, float HoldTimeSec, float ReturnInterpSpeed)
{
	if (!IsPlayerControlled() || bIsDead)
	{
		return;
	}
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	if (AbilitySystemComponent)
	{
		static const FGameplayTag AltTag = FGameplayTag::RequestGameplayTag(FName("State.Weapon.ShotgunAlt"), false);
		static const FGameplayTag GrappleTag = FGameplayTag::RequestGameplayTag(FName("State.Movement.Grappling"), false);
		if ((AltTag.IsValid() && AbilitySystemComponent->HasMatchingGameplayTag(AltTag))
			|| (GrappleTag.IsValid() && AbilitySystemComponent->HasMatchingGameplayTag(GrappleTag)))
		{
			return;
		}
	}

	if (!World->GetTimerManager().IsTimerActive(FOVPulseRestoreTimerHandle))
	{
		SavedBaseFOVForPulse = 90.0f;
		if (const FFloatProperty* FP = FindFProperty<FFloatProperty>(GetClass(), TEXT("DefaultFOV")))
		{
			SavedBaseFOVForPulse = FP->GetPropertyValue_InContainer(this);
		}
		else if (const FDoubleProperty* DP = FindFProperty<FDoubleProperty>(GetClass(), TEXT("DefaultFOV")))
		{
			SavedBaseFOVForPulse = static_cast<float>(DP->GetPropertyValue_InContainer(this));
		}
	}

	RequestTargetFOV(SavedBaseFOVForPulse + DeltaFOVDeg, 45.0f);

	const float RestoreSpeed = FMath::Max(1.0f, ReturnInterpSpeed);
	World->GetTimerManager().SetTimer(
		FOVPulseRestoreTimerHandle,
		FTimerDelegate::CreateWeakLambda(this, [this, RestoreSpeed]()
		{
			RequestTargetFOV(SavedBaseFOVForPulse, RestoreSpeed);
		}),
		FMath::Clamp(HoldTimeSec, 0.02f, 0.25f),
		false
	);
}

void ADoomBaseCharacter::TriggerDirectionalHurtKick(AActor* DamageCauser, float KickRollDeg)
{
	if (!IsPlayerControlled() || bIsDead)
	{
		return;
	}

	float SideSign = FMath::RandBool() ? 1.0f : -1.0f;
	if (IsValid(DamageCauser) && DamageCauser != this)
	{
		const FVector ToAttacker = (DamageCauser->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
		const float DotRight = FVector::DotProduct(ToAttacker, GetActorRightVector().GetSafeNormal2D());
		SideSign = (DotRight >= 0.0f) ? -1.0f : 1.0f;
	}
	CurrentHurtRollDeg = FMath::Clamp(CurrentHurtRollDeg + SideSign * FMath::Abs(KickRollDeg), -6.5f, 6.5f);

	TSubclassOf<UCameraShakeBase> ShakeClass = PlayerHurtCameraShakeClass;
	if (!ShakeClass)
	{
		ShakeClass = UGASCoreAssetSettings::Get()->DefaultPlayerHurtCameraShakeClass.LoadSynchronous();
	}
	if (ShakeClass)
	{
		if (APlayerController* PC = Cast<APlayerController>(GetController()))
		{
			PC->ClientStartCameraShake(ShakeClass, 1.0f);
		}
	}
}

void ADoomBaseCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DashRechargeTimerHandle);
		World->GetTimerManager().ClearTimer(BallisticArcRestoreTimerHandle);
		World->GetTimerManager().ClearTimer(FOVPulseRestoreTimerHandle);
		World->GetTimerManager().ClearTimer(PostShotCoverTimerHandle);
	}
	ClearPostShotCoverWindow();
	Super::EndPlay(EndPlayReason);
}

void ADoomBaseCharacter::ResetTransientPlayerFeedback()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(BallisticArcRestoreTimerHandle);
		World->GetTimerManager().ClearTimer(FOVPulseRestoreTimerHandle);
	}
	RestoreBallisticMovementParams();
	if (UCharacterMovementComponent* CMC = GetCharacterMovement())
	{
		CMC->GravityScale = 1.0f;
	}
	CurrentHurtRollDeg = 0.0f;
	TargetProceduralCameraRollDeg = 0.0f;
	CurrentProceduralCameraRollDeg = 0.0f;
	ResetChargeInterruptDamage();
	ClearPostShotCoverWindow();
	RequestTargetFOV(SavedBaseFOVForPulse, 18.0f);
}

void ADoomBaseCharacter::StartPostShotCoverWindow(float DurationSeconds)
{
	if (bIsDead || !AbilitySystemComponent || DurationSeconds <= 0.01f)
	{
		return;
	}
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	static const FGameplayTag PostShotCoverTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.PostShotCover"), false);
	if (PostShotCoverTag.IsValid() && !AbilitySystemComponent->HasMatchingGameplayTag(PostShotCoverTag))
	{
		AbilitySystemComponent->AddLooseGameplayTag(PostShotCoverTag);
	}

	World->GetTimerManager().ClearTimer(PostShotCoverTimerHandle);
	World->GetTimerManager().SetTimer(
		PostShotCoverTimerHandle,
		this,
		&ADoomBaseCharacter::ClearPostShotCoverWindow,
		FMath::Max(0.05f, DurationSeconds),
		false
	);
}

void ADoomBaseCharacter::ClearPostShotCoverWindow()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PostShotCoverTimerHandle);
	}
	if (AbilitySystemComponent)
	{
		static const FGameplayTag PostShotCoverTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.PostShotCover"), false);
		if (PostShotCoverTag.IsValid() && AbilitySystemComponent->HasMatchingGameplayTag(PostShotCoverTag))
		{
			AbilitySystemComponent->RemoveLooseGameplayTag(PostShotCoverTag);
		}
	}
}

bool ADoomBaseCharacter::IsInPostShotCoverWindow() const
{
	if (!AbilitySystemComponent || bIsDead)
	{
		return false;
	}
	static const FGameplayTag PostShotCoverTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.PostShotCover"), false);
	return PostShotCoverTag.IsValid() && AbilitySystemComponent->HasMatchingGameplayTag(PostShotCoverTag);
}

bool ADoomBaseCharacter::IsRunningChargeInterruptibleAbility() const
{
	if (!AbilitySystemComponent || bIsDead)
	{
		return false;
	}

	if (bChargeInterruptAnyAttackAbility)
	{
		static const FGameplayTag AttackingTag = FGameplayTag::RequestGameplayTag(FName("State.Enemy.Attacking"), false);
		return AttackingTag.IsValid() && AbilitySystemComponent->HasMatchingGameplayTag(AttackingTag);
	}

	FGameplayTagContainer EffectiveTags = ChargeInterruptAbilityTags;
	if (EffectiveTags.IsEmpty())
	{
		static const FGameplayTag DefaultChargeTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.ChargeBeam"), false);
		if (DefaultChargeTag.IsValid())
		{
			EffectiveTags.AddTag(DefaultChargeTag);
		}
	}

	if (EffectiveTags.IsEmpty())
	{
		return false;
	}

	for (const FGameplayAbilitySpec& Spec : AbilitySystemComponent->GetActivatableAbilities())
	{
		if (Spec.IsActive() && Spec.Ability && Spec.Ability->GetAssetTags().HasAny(EffectiveTags))
		{
			return true;
		}
	}

	return false;
}

bool ADoomBaseCharacter::AccumulateChargeInterruptDamage(float DamageAmount, AActor* InstigatorActor)
{
	if (bIsDead || IsPlayerControlled() || ChargeInterruptDamageThreshold <= 0.0f || DamageAmount <= 0.0f)
	{
		return false;
	}

	if (!IsRunningChargeInterruptibleAbility())
	{
		ResetChargeInterruptDamage();
		return false;
	}

	UWorld* World = GetWorld();
	const double NowSec = World ? World->GetTimeSeconds() : 0.0;
	if (LastChargeInterruptDamageTime < 0.0 || (NowSec - LastChargeInterruptDamageTime) > static_cast<double>(FMath::Max(0.1f, ChargeInterruptDamageWindowSec)))
	{
		AccumulatedChargeInterruptDamage = 0.0f;
	}

	AccumulatedChargeInterruptDamage += DamageAmount;
	LastChargeInterruptDamageTime = NowSec;

	if (AccumulatedChargeInterruptDamage >= ChargeInterruptDamageThreshold)
	{
		ResetChargeInterruptDamage();
		return true;
	}

	return false;
}

void ADoomBaseCharacter::ResetChargeInterruptDamage()
{
	AccumulatedChargeInterruptDamage = 0.0f;
	LastChargeInterruptDamageTime = -100.0;
}
