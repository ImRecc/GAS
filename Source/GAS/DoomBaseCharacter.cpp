#include "DoomBaseCharacter.h"
#include "AbilitySystemComponent.h"
#include "DoomAttributeSet.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "RainNightProfileData.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"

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

		// 绑定 DashCount 属性变化监听（仅单次绑定）
		if (Attributes)
		{
			auto& Delegate = AbilitySystemComponent->GetGameplayAttributeValueChangeDelegate(Attributes->GetDashCountAttribute());
			if (!Delegate.IsBoundToObject(this))
			{
				Delegate.AddUObject(this, &ADoomBaseCharacter::OnDashCountChanged);
			}
		}

		// 若配置了默认攻击技能卡带，自动赋予 ASC
		if (DefaultAttackAbility && !AbilitySystemComponent->FindAbilitySpecFromClass(DefaultAttackAbility))
		{
			AbilitySystemComponent->GiveAbility(FGameplayAbilitySpec(DefaultAttackAbility, 1, INDEX_NONE, this));
		}
	}
}

void ADoomBaseCharacter::BeginPlay()
{
	Super::BeginPlay();

	// 容错安全检查：确保在非 Controller 附身或客户端情况下也能监听到属性
	if (AbilitySystemComponent && Attributes)
	{
		auto& Delegate = AbilitySystemComponent->GetGameplayAttributeValueChangeDelegate(Attributes->GetDashCountAttribute());
		if (!Delegate.IsBoundToObject(this))
		{
			Delegate.AddUObject(this, &ADoomBaseCharacter::OnDashCountChanged);
		}
	}

	// 确保在 BeginPlay 时也尝试赋予攻击技能卡带（若尚未赋予）
	if (DefaultAttackAbility && AbilitySystemComponent && !AbilitySystemComponent->FindAbilitySpecFromClass(DefaultAttackAbility))
	{
		AbilitySystemComponent->GiveAbility(FGameplayAbilitySpec(DefaultAttackAbility, 1, INDEX_NONE, this));
	}

	RefreshAtmosphereVFX();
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
			if (UNiagaraSystem* MotesSys = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/Core/VFX/NS_CyberMotes.NS_CyberMotes")))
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
			if (UNiagaraSystem* RainSys = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/Core/VFX/NS_RainStreaks.NS_RainStreaks")))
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

	UStaticMesh* OpenCyl = bShouldCurtain
		? LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Core/VFX/SM_OpenCylinder.SM_OpenCylinder"))
		: nullptr;

	auto ConfigureCurtain = [bShouldCurtain, OpenCyl, HeightCm](UStaticMeshComponent* MeshComp, float RadiusCm, const TCHAR* MatPath)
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
			if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, MatPath))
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

	ConfigureCurtain(RainCurtainInnerMesh, InnerR, TEXT("/Game/Core/VFX/MI_RainCurtain_Inner.MI_RainCurtain_Inner"));
	ConfigureCurtain(RainCurtainOuterMesh, OuterR, TEXT("/Game/Core/VFX/MI_RainCurtain_Outer.MI_RainCurtain_Outer"));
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
	Super::Landed(Hit);

	// 着地时广播 GAS 状态事件
	if (AbilitySystemComponent)
	{
		FGameplayTag EventTag = FGameplayTag::RequestGameplayTag(FName("State.Movement.Landed"));
		FGameplayEventData Payload;
		UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(this, EventTag, Payload);
	}
}

void ADoomBaseCharacter::OnDashCountChanged(const FOnAttributeChangeData& Data)
{
	if (!Attributes || !GetWorld())
	{
		return;
	}

	float CurrentDash = Data.NewValue;
	float MaxDash = Attributes->GetMaxDashCount();

	// 充能已满（如吃电池拾取物直接回满），立即清除定时器
	if (CurrentDash >= MaxDash)
	{
		GetWorld()->GetTimerManager().ClearTimer(DashRechargeTimerHandle);
		return;
	}

	// 冲刺次数不足，且当前没有定时器在跑，启动单格 1.4s 序列充能
	if (!GetWorld()->GetTimerManager().IsTimerActive(DashRechargeTimerHandle))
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

void ADoomBaseCharacter::HandleDashRechargeTick()
{
	if (!Attributes || !GetWorld())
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
