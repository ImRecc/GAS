#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Chaos/ChaosEngineInterface.h"
#include "GASFeedbackData.generated.h"

class USoundBase;
class USoundAttenuation;
class USoundConcurrency;
class UNiagaraSystem;

/**
 * 反馈事件类型枚举（声音 + VFX 统一事件表驱动）。
 */
UENUM(BlueprintType)
enum class EGASFeedbackEvent : uint8
{
	None				UMETA(DisplayName = "None"),
	Footstep			UMETA(DisplayName = "Footstep (Surface)"),
	Land				UMETA(DisplayName = "Land (Surface)"),
	Impact				UMETA(DisplayName = "Bullet Impact (Surface)"),
	Dash				UMETA(DisplayName = "Player Dash"),
	HitMarker_Normal	UMETA(DisplayName = "HitMarker Normal (2D)"),
	HitMarker_Crit		UMETA(DisplayName = "HitMarker Crit / Weakspot (2D)"),
	KillConfirm			UMETA(DisplayName = "Kill Confirm (2D)"),
	PlayerHurt			UMETA(DisplayName = "Player Hurt (2D)"),
	WeaponFire_Light	UMETA(DisplayName = "Weapon Fire Light"),
	WeaponFire_Med		UMETA(DisplayName = "Weapon Fire Medium"),
	WeaponFire_Heavy	UMETA(DisplayName = "Weapon Fire Heavy"),
	WeaponCharge		UMETA(DisplayName = "Weapon Charge Up"),
	Explosion			UMETA(DisplayName = "Explosion"),
	Combat_Warning		UMETA(DisplayName = "Combat Warning / Alarm"),
	Env_NeonHum			UMETA(DisplayName = "Env Neon Hum Loop"),
	Env_SteamPipe		UMETA(DisplayName = "Env Steam Pipe Loop"),
	HeavyDoor			UMETA(DisplayName = "Heavy Door (Stub)"),
	EnemyRoar			UMETA(DisplayName = "Enemy Roar (Stub)"),
	WeaponReload		UMETA(DisplayName = "Weapon Reload (Stub)"),
	SlideLoop			UMETA(DisplayName = "滑铲循环 (Slide Loop)"),
	WallSlideLoop		UMETA(DisplayName = "贴墙滑行循环 (Wall Slide Loop)"),
	WeaponFire_Shotgun	UMETA(DisplayName = "Weapon Fire Shotgun (龙息喷)"),
	WeaponFire_Rocket	UMETA(DisplayName = "Weapon Fire Rocket / Heavy Cannon (重炮发射)"),
	DashReady			UMETA(DisplayName = "Dash Charge Ready (冲刺充能完毕)"),
	WeaponDryFire		UMETA(DisplayName = "Weapon Dry Fire / Empty Click (空枪咔哒)"),
	PickupAmmo			UMETA(DisplayName = "Pickup Ammo (弹药拾取)"),
	GrappleLock			UMETA(DisplayName = "Grapple Lock-On (2D 绿点锁定)"),
	GrappleFire			UMETA(DisplayName = "Grapple Fire (2D 发射抽射)"),
	GrappleReelLoop		UMETA(DisplayName = "Grapple Reel Loop (高速收绳循环)"),
	GrappleRelease		UMETA(DisplayName = "Grapple Release / Vault Pop (高抛破风)"),
	DroneStart			UMETA(DisplayName = "Drone Start / Spin-Up (3D 无人机启动)"),
	DroneHoverLoop		UMETA(DisplayName = "Drone Hover Loop (3D 无人机悬停循环)"),
	DroneFlyby			UMETA(DisplayName = "Drone Flyby / Dive Whoosh (3D 掠过/俯冲)"),
	DroneFire			UMETA(DisplayName = "Drone Fire (3D 无人机点射)"),
	DroneDeathExplode	UMETA(DisplayName = "Drone Death Explode (3D 无人机爆机)"),
	WeaponFire_ShotgunAlt	UMETA(DisplayName = "Weapon Fire Shotgun Alt / Grenade (2D 霰弹副模式榴弹)"),
	GrenadeExplosion	UMETA(DisplayName = "Grenade Explosion (3D 榴弹爆炸)"),
	SniperLockWarning	UMETA(DisplayName = "Sniper Scope Glint Lock Warning (3D/高危 狙击锁定警报)"),
	SniperFire			UMETA(DisplayName = "Sniper Supersonic Fire (3D 狙击破空击发)"),
	DroneServoPulse		UMETA(DisplayName = "Drone Servo Pulse (3D 急变向姿态伺服脉冲)"),
	BotAutoFire			UMETA(DisplayName = "Bot Auto Fire (3D 敌怪全自动点射)"),
	SpiderLeapAlarm		UMETA(DisplayName = "Spider Leap Alarm (3D 蜘蛛高抛自爆警报)"),
	SpiderCrawlLoop		UMETA(DisplayName = "Spider Crawl Loop (3D 蜘蛛爬行循环)"),
	SpiderJump			UMETA(DisplayName = "Spider Jump (3D 蜘蛛起跳弹射)"),
	DroneDiveLock		UMETA(DisplayName = "Drone Dive Lock (3D 自爆锁定起转)"),
	DroneDiveRampLoop	UMETA(DisplayName = "Drone Dive Ramp Loop (3D 俯冲加速攀升循环)"),
	DroneDiveBeep		UMETA(DisplayName = "Drone Dive Beep (3D 俯冲急促脉冲)"),
	BotBark_SpotPlayer	UMETA(DisplayName = "Bot Bark - Spot Player (3D 遇敌发现语音)"),
	BotBark_AllyDown	UMETA(DisplayName = "Bot Bark - Ally Down (3D 队友阵亡语音)"),
	BotBark_SniperLock	UMETA(DisplayName = "Bot Bark - Sniper Lock (3D 狙击锁定语音)"),
	BotBark_FlankOrDeploy UMETA(DisplayName = "Bot Bark - Flank or Deploy (3D 包抄/架设语音)"),
	BotBark_ThrowGrenade UMETA(DisplayName = "Bot Bark - Throw Grenade (3D 扔雷驱赶语音)"),
	BotBark_SummonDrone  UMETA(DisplayName = "Bot Bark - Summon Drone (3D 召唤无人机语音)"),
	BotBark_Flanking     UMETA(DisplayName = "Bot Bark - Flanking (3D 侧翼包抄语音)"),
	BotBark_Advancing    UMETA(DisplayName = "Bot Bark - Advancing on LKP (3D 推进压迫语音)"),
	GrappleBite          UMETA(DisplayName = "Grapple Bite (3D 锚点咬合)")
};

/**
 * 单条反馈资产包：支持多音效变体随机、空间衰减、并发控制及可选 Niagara VFX。
 */
USTRUCT(BlueprintType)
struct GAS_API FGASFeedbackEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Feedback|Sound")
	TArray<TObjectPtr<USoundBase>> SoundVariations;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Feedback|Sound")
	TObjectPtr<USoundAttenuation> AttenuationOverride = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Feedback|Sound")
	TObjectPtr<USoundConcurrency> ConcurrencyOverride = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Feedback|VFX")
	TObjectPtr<UNiagaraSystem> VFX = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Feedback|Tuning", meta = (ClampMin = "0.0", ClampMax = "4.0"))
	float VolumeMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Feedback|Tuning", meta = (ClampMin = "0.2", ClampMax = "3.0"))
	float PitchMin = 0.95f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Feedback|Tuning", meta = (ClampMin = "0.2", ClampMax = "3.0"))
	float PitchMax = 1.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Feedback|Routing")
	bool bIs2D = false;

	bool HasValidSound() const
	{
		for (const TObjectPtr<USoundBase>& Snd : SoundVariations)
		{
			if (Snd != nullptr)
			{
				return true;
			}
		}
		return false;
	}

	bool HasAnyAsset() const
	{
		return HasValidSound() || (VFX != nullptr);
	}
};

/**
 * (EventType x EPhysicalSurface) 查询行。
 */
USTRUCT(BlueprintType)
struct GAS_API FGASSurfaceFeedbackRow
{
	GENERATED_BODY()

	/** 自动生成的可读行标题（方便在 DA_Feedback_Master 中折叠浏览与搜索） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Feedback")
	FString RowTitle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Feedback")
	EGASFeedbackEvent EventType = EGASFeedbackEvent::None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Feedback")
	TEnumAsByte<EPhysicalSurface> SurfaceType = EPhysicalSurface::SurfaceType_Default;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Feedback")
	FGASFeedbackEntry Entry;

	/** 该槽位为空时，[FeedbackStub] 提示显示的占位描述（方便策划或补素材时定位） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Feedback|Debug")
	FString PendingHint;
};

/**
 * 全局材质与事件反馈总库 DataAsset（DA_Feedback_Master）。
 */
UCLASS(BlueprintType)
class GAS_API UGASFeedbackLibraryData : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Feedback", meta = (TitleProperty = "RowTitle"))
	TArray<FGASSurfaceFeedbackRow> Rows;

	/** 重新生成所有行的可读标题（[OK] Event | Surface 或 [STUB] ...） */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Feedback")
	void RefreshRowTitles();

	virtual void PostLoad() override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual void PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedEvent) override;
#endif

	/**
	 * 先精确匹配 (EventType, SurfaceType)；若未找到，再回退到 (EventType, SurfaceType_Default)。
	 */
	const FGASSurfaceFeedbackRow* FindRow(
		EGASFeedbackEvent EventType,
		EPhysicalSurface SurfaceType,
		bool& bOutUsedFallback) const
	{
		bOutUsedFallback = false;
		if (EventType == EGASFeedbackEvent::None)
		{
			return nullptr;
		}

		for (const FGASSurfaceFeedbackRow& Row : Rows)
		{
			if (Row.EventType == EventType && Row.SurfaceType == SurfaceType)
			{
				return &Row;
			}
		}

		if (SurfaceType != EPhysicalSurface::SurfaceType_Default)
		{
			for (const FGASSurfaceFeedbackRow& Row : Rows)
			{
				if (Row.EventType == EventType && Row.SurfaceType == EPhysicalSurface::SurfaceType_Default)
				{
					bOutUsedFallback = true;
					return &Row;
				}
			}
		}

		return nullptr;
	}
};
