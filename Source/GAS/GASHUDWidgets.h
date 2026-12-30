// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Kismet/KismetMathLibrary.h"
#include "GASHUDWidgets.generated.h"

class UBorder;
class UImage;
class UMaterialInstanceDynamic;
class UOverlay;
class UProgressBar;
class USizeBox;
class UTextBlock;
class UWidget;
class UWidgetSwitcher;

/**
 * 准星外观样式枚举
 */
UENUM(BlueprintType)
enum class E_CrosshairStyle : uint8
{
	Cross = 0  UMETA(DisplayName = "十字准星 / Cross"),
	Circle = 1 UMETA(DisplayName = "散射圆圈 / Circle"),
	Dot = 2    UMETA(DisplayName = "中心点 / Dot")
};

/**
 * 1:1 透视投影散布 + 速度视觉呼吸 + 副模式收束 + 准星下冲刺蓝点 + 三态命中确认
 */
UCLASS()
class GAS_API UGASCrosshairWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "HUD|Crosshair")
	void SetCrosshairStyle(E_CrosshairStyle NewStyle);

	UFUNCTION(BlueprintCallable, Category = "HUD|Crosshair")
	void SetCrosshairStyleByInt(int32 StyleIndex);

	UFUNCTION(BlueprintCallable, Category = "HUD|Crosshair")
	void SetCrosshairSpread(float SprayAngleDeg);

	UFUNCTION(BlueprintCallable, Category = "HUD|Crosshair")
	void SetCrosshairAltMode(bool bInAltMode);

	UFUNCTION(BlueprintCallable, Category = "HUD|Crosshair")
	void ShowHitMarker(bool bIsWeakspot, bool bIsKill);

	UFUNCTION(BlueprintCallable, Category = "HUD|Crosshair")
	void UpdateDashDots(int32 CurrentDash, int32 MaxDash);

	// --- 透视投影与阈值 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair|Spread")
	float SpreadVisualScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair|Spread")
	float MinSpreadRadiusPx = 12.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair|Spread")
	float MaxSpreadRadiusPx = 240.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair|Spread")
	float AltModeCircleRadiusPx = 14.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair|Spread")
	float CrossGapScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair|Spread")
	float CrossLineHalfLengthPx = 5.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair|Spread")
	float FallbackFOVDeg = 90.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair|Spread")
	float FallbackLogicalWidth = 1920.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair|Spread")
	float SpreadInterpSpeed = 16.0f;

	// --- 速度动态视觉呼吸（纯视觉，不影响真实散布） ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair|Velocity")
	bool bEnableVelocityBloom = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair|Velocity")
	float VelocityBloomStartSpeed = 200.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair|Velocity")
	float VelocityBloomMaxSpeed = 1800.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair|Velocity")
	float VelocityBloomMaxBonusDeg = 1.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair|Velocity")
	float AirborneBloomBonusDeg = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair|Velocity")
	float VelocityBloomInterpSpeed = 10.0f;

	// --- 准星下方双冲刺蓝点 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair|DashDots")
	FLinearColor DashDotReadyColor = FLinearColor(0.122f, 0.941f, 1.0f, 0.92f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair|DashDots")
	FLinearColor DashDotEmptyColor = FLinearColor(0.25f, 0.35f, 0.45f, 0.22f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair|DashDots")
	float DashDotsIdleFadeDelay = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair|DashDots")
	float DashDotsIdleOpacity = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair|DashDots")
	float DashDotsActiveOpacity = 0.95f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair|DashDots")
	float DashDotsFadeSpeed = 6.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair|DashDots")
	float DashDotOffsetY = 26.0f;

	// --- 外观与命中反馈颜色 ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair")
	float HitFadeSpeed = 12.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair")
	FLinearColor NormalCircleOutlineColor = FLinearColor(1.0f, 1.0f, 1.0f, 0.85f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair")
	FLinearColor AltModeCircleOutlineColor = FLinearColor(0.12f, 0.94f, 1.0f, 0.95f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair")
	FLinearColor HitNormalColor = FLinearColor(1.0f, 1.0f, 1.0f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair")
	FLinearColor HitWeakspotColor = FLinearColor(1.0f, 0.78f, 0.24f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Crosshair")
	FLinearColor HitKillColor = FLinearColor(1.0f, 0.18f, 0.30f, 1.0f);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidgetSwitcher> Switcher_Style = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<USizeBox> SizeBox_Circle = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UBorder> Border_Circle = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UOverlay> Overlay_HitMarker = nullptr;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> Cross_Top = nullptr;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> Cross_Bottom = nullptr;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> Cross_Left = nullptr;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> Cross_Right = nullptr;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> Hit_TL = nullptr;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> Hit_TR = nullptr;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> Hit_BL = nullptr;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> Hit_BR = nullptr;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> Box_CrosshairDash = nullptr;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> DashDot_0 = nullptr;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> DashDot_1 = nullptr;

private:
	float ComputeProjectedRadiusPx(float EffectiveSpreadDeg) const;
	void ApplyRadiusToVisuals(float RadiusPx);
	void ApplyCircleOutlineColor(const FLinearColor& OutlineColor);
	void RefreshActiveStyleIndex();
	void ApplyDashDotColors();

	E_CrosshairStyle BaseStyle = E_CrosshairStyle::Cross;
	bool bIsInAltMode = false;
	float CurrentSprayAngleDeg = 8.0f;
	float CurrentMoveBonusDeg = 0.0f;
	float CurrentRadiusPx = 135.0f;
	FLinearColor CurrentCircleColor = FLinearColor(1.0f, 1.0f, 1.0f, 0.85f);

	int32 CachedDashCount = 2;
	int32 CachedMaxDashCount = 2;
	float DashIdleTimer = 0.0f;
	float CurrentDashDotsOpacity = 0.95f;
	float CurrentDashDotsScale = 1.0f;

	float HitAlpha = 0.0f;
	float HitHoldRemaining = 0.0f;
	float CurrentHitScale = 1.0f;
};

/**
 * 泰坦陨落斜切分段血条 + 掉血残影 + 低血量警报变红
 */
UCLASS()
class GAS_API UGASHealthBarWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "HUD|Health")
	void UpdateHealth(float CurrentHealth, float MaxHealth);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Health")
	float GhostInterpSpeed = 4.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Health")
	float LowHealthThreshold = 0.30f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Health")
	FLinearColor NormalFillColor = FLinearColor(0.122f, 0.941f, 1.0f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Health")
	FLinearColor LowHealthFillColor = FLinearColor(0.937f, 0.267f, 0.267f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Health")
	FLinearColor GhostFillColor = FLinearColor(1.0f, 0.690f, 0.404f, 0.85f);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UProgressBar> Bar_Ghost = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UProgressBar> Bar_Health = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_CurrentHP = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_MaxHP = nullptr;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> Image_Bg = nullptr;

private:
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BgMID = nullptr;

	bool bHasInitializedHealth = false;
	float TargetPercent = 1.0f;
	float GhostPercent = 1.0f;
};

/**
 * 斜切 2 段冲刺充能格（仅充能期间读取进度，满格零 Tick 开销）
 */
UCLASS()
class GAS_API UGASDashPipsWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "HUD|Dash")
	void UpdateDash(int32 CurrentDash, int32 MaxDash, float RechargePercent);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Dash")
	FLinearColor ReadyColor = FLinearColor(0.122f, 0.941f, 1.0f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Dash")
	FLinearColor ChargingColor = FLinearColor(0.055f, 0.455f, 0.565f, 1.0f);

protected:
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UProgressBar> Bar_Dash_0 = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UProgressBar> Bar_Dash_1 = nullptr;

private:
	void ApplyDashVisuals(int32 CurrentDash, int32 MaxDash, float RechargePercent);

	int32 CachedCurrentDash = 2;
	int32 CachedMaxDash = 2;
	bool bIsRecharging = false;
};

/**
 * 泰坦陨落斜切武器名与弹药卡
 */
UCLASS()
class GAS_API UGASAmmoCounterWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "HUD|Ammo")
	void UpdateAmmo(const FText& WeaponName, int32 CurrentAmmo, int32 MaxAmmo);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Ammo", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float LowAmmoThreshold = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Ammo")
	FLinearColor NormalAmmoColor = FLinearColor(0.94f, 0.97f, 1.0f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Ammo")
	FLinearColor LowAmmoColor = FLinearColor(1.0f, 0.78f, 0.24f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Ammo")
	FLinearColor EmptyAmmoColor = FLinearColor(0.937f, 0.267f, 0.267f, 1.0f);

protected:
	virtual void NativeConstruct() override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_WeaponName = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_Ammo = nullptr;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> Image_Bg = nullptr;

private:
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BgMID = nullptr;
};

/**
 * 常态战斗总画布 W_MainHUD 基类（含外环头盔惯性弹簧晃动）
 */
UCLASS()
class GAS_API UGASMainHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "HUD")
	void UpdateHealth(float CurrentHealth, float MaxHealth);

	UFUNCTION(BlueprintCallable, Category = "HUD")
	void UpdateDash(int32 CurrentDash, int32 MaxDash, float RechargePercent);

	UFUNCTION(BlueprintCallable, Category = "HUD")
	void UpdateAmmo(const FText& WeaponName, int32 CurrentAmmo, int32 MaxAmmo);

	UFUNCTION(BlueprintCallable, Category = "HUD")
	void SetCrosshairStyle(E_CrosshairStyle Style);

	UFUNCTION(BlueprintCallable, Category = "HUD")
	void SetCrosshairStyleByInt(int32 StyleIndex);

	UFUNCTION(BlueprintCallable, Category = "HUD")
	void SetCrosshairSpread(float SprayAngleDeg);

	UFUNCTION(BlueprintCallable, Category = "HUD")
	void SetCrosshairAltMode(bool bInAltMode);

	UFUNCTION(BlueprintCallable, Category = "HUD")
	void ShowHitMarker(bool bIsWeakspot, bool bIsKill);

	UFUNCTION(BlueprintCallable, Category = "HUD")
	void SetCrosshairVisible(bool bVisible);

	/** 向外环头盔护目镜弹簧层注入瞬态惯性冲量（供钩爪发射/高抛反馈复用） */
	UFUNCTION(BlueprintCallable, Category = "HUD|VisorSway")
	void AddVisorImpulse(FVector2D LinearVelocityPx, float RollVelocityDeg = 0.0f);

	static void TriggerVisorImpulseForWorld(const UWorld* World, FVector2D LinearVelocityPx, float RollVelocityDeg = 0.0f);

	UFUNCTION()
	void HandleBusVisorImpulse(FVector2D LinearVelocityPx, float RollVelocityDeg);

	// --- 外环头盔惯性弹簧晃动（绝对不晃动中心准星） ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|VisorSway")
	bool bEnableHUDSway = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|VisorSway")
	float HUDSwayStrength = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|VisorSway")
	float LookSwayScaleX = 0.035f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|VisorSway")
	float LookSwayScaleY = 0.028f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|VisorSway")
	float MaxLookSwayPx = 12.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|VisorSway")
	float StrafeSwayMaxPx = 9.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|VisorSway")
	float ForwardSwayMaxPx = 4.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|VisorSway")
	float StrafeRollMaxDeg = 0.55f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|VisorSway")
	float LandingImpulseMinFallSpeed = 220.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|VisorSway")
	float LandingImpulseMaxFallSpeed = 1100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|VisorSway")
	float LandingImpulseStrength = 260.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|VisorSway")
	float MaxTotalSwayOffsetPx = 22.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|VisorSway")
	float SwaySpringStiffness = 140.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|VisorSway")
	float SwaySpringDamping = 0.72f;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UGASCrosshairWidget> W_Crosshair = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UGASHealthBarWidget> W_HealthBar = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UGASDashPipsWidget> W_DashPips = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UGASAmmoCounterWidget> W_AmmoCounter = nullptr;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> Canvas_SwayLayer = nullptr;

private:
	bool bHasLastControlRot = false;
	FRotator LastControlRot = FRotator::ZeroRotator;
	bool bWasPawnFalling = false;
	float LastFallingSpeedZ = 0.0f;
	FVector CurrentSwayVec = FVector::ZeroVector;
	FVectorSpringState SwaySpringState;

	static TArray<TWeakObjectPtr<UGASMainHUDWidget>> ActiveMainHUDWidgets;
};

/**
 * 只狼式二段式钩爪锁定准星 (W_GrappleHUD)
 * 纯矢量 Slate 绘制，零贴图依赖，任意分辨率清晰锐利：
 * - 外围感知态：暗青色空心菱形 + 微弱外圈
 * - 绿点锁定态：亮翡翠绿向心收缩聚焦环 + 四角锁框 + 双层菱形 + [F] 提示
 * - 牵引中：紧缩脉冲白绿锁定标记
 */
UCLASS()
class GAS_API UGASGrappleReticleWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UGASGrappleReticleWidget(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Grapple")
	FLinearColor PeripheralColor = FLinearColor(0.28f, 0.85f, 0.78f, 0.50f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Grapple")
	FLinearColor LockedColor = FLinearColor(0.10f, 1.0f, 0.45f, 0.96f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Grapple")
	FLinearColor GrapplingColor = FLinearColor(0.75f, 1.0f, 0.86f, 0.98f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Grapple")
	FString KeyPromptLabel = TEXT("[F]");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Grapple", meta = (ClampMin = "0.05"))
	float LockContractDurationSec = 0.14f;

protected:
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(
		const FPaintArgs& Args,
		const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements,
		int32 LayerId,
		const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;

private:
	double LastSeenLockAcquireTime = -10.0;
	float LockContractAlpha = 0.0f; // 1.0 -> 0.0 快速向心收缩
	float PulseTime = 0.0f;
};
