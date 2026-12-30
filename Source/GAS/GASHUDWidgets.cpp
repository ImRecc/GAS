// Copyright Epic Games, Inc. All Rights Reserved.

#include "GASHUDWidgets.h"
#include "CombatEventBusSubsystem.h"
#include "DoomBaseCharacter.h"
#include "GrappleAnchorSubsystem.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"

namespace GASHUDInternal
{
	constexpr TCHAR CyberCardMatPath[] = TEXT("/Game/Core/UI/WeaponWheel/M_UI_CyberCard.M_UI_CyberCard");

	UMaterialInstanceDynamic* SetupCyberCardBackground(UUserWidget* OwnerWidget, UImage* BgImage)
	{
		if (!OwnerWidget || !BgImage)
		{
			return nullptr;
		}

		UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(nullptr, CyberCardMatPath);
		if (!BaseMat)
		{
			BaseMat = Cast<UMaterialInterface>(BgImage->GetBrush().GetResourceObject());
		}

		if (!BaseMat)
		{
			return nullptr;
		}

		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseMat, OwnerWidget);
		if (MID)
		{
			MID->SetScalarParameterValue(FName(TEXT("HoverAlpha")), 0.0f);
			BgImage->SetBrushFromMaterial(MID);
		}
		return MID;
	}

	bool ColorsNearlyEqual(const FLinearColor& A, const FLinearColor& B, float Tolerance = 0.005f)
	{
		return FMath::IsNearlyEqual(A.R, B.R, Tolerance)
			&& FMath::IsNearlyEqual(A.G, B.G, Tolerance)
			&& FMath::IsNearlyEqual(A.B, B.B, Tolerance)
			&& FMath::IsNearlyEqual(A.A, B.A, Tolerance);
	}
}

// ============================================================================
// UGASCrosshairWidget
// ============================================================================

void UGASCrosshairWidget::NativeConstruct()
{
	Super::NativeConstruct();

	CurrentMoveBonusDeg = 0.0f;
	const float InitialRadiusPx = ComputeProjectedRadiusPx(CurrentSprayAngleDeg);
	CurrentRadiusPx = bIsInAltMode ? AltModeCircleRadiusPx : InitialRadiusPx;
	CurrentCircleColor = bIsInAltMode ? AltModeCircleOutlineColor : NormalCircleOutlineColor;

	if (Border_Circle)
	{
		FSlateBrush Brush = Border_Circle->Background;
		Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
		Brush.TintColor = FSlateColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.0f));
		Brush.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
		Brush.OutlineSettings.Width = 2.0f;
		Brush.OutlineSettings.Color = FSlateColor(CurrentCircleColor);
		Border_Circle->SetBrushColor(FLinearColor::White);
		Border_Circle->SetBrush(Brush);
	}

	UBorder* DashDots[2] = { DashDot_0.Get(), DashDot_1.Get() };
	for (UBorder* Dot : DashDots)
	{
		if (!Dot)
		{
			continue;
		}
		FSlateBrush Brush = Dot->Background;
		Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
		Brush.TintColor = FSlateColor(FLinearColor::White);
		Brush.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
		Brush.OutlineSettings.Width = 0.0f;
		Dot->SetBrush(Brush);
	}

	if (Box_CrosshairDash)
	{
		Box_CrosshairDash->SetRenderTranslation(FVector2D(0.0f, DashDotOffsetY));
		Box_CrosshairDash->SetRenderOpacity(CurrentDashDotsOpacity);
		Box_CrosshairDash->SetRenderScale(FVector2D(1.0f, 1.0f));
	}
	ApplyDashDotColors();

	if (Overlay_HitMarker)
	{
		Overlay_HitMarker->SetRenderOpacity(0.0f);
		Overlay_HitMarker->SetRenderScale(FVector2D(1.0f, 1.0f));
	}

	RefreshActiveStyleIndex();
	ApplyRadiusToVisuals(CurrentRadiusPx);
}

void UGASCrosshairWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	const float Dt = FMath::Clamp(FApp::GetDeltaTime(), 0.001f, 0.033f);

	// 1. 速度动量呼吸（纯视觉，不影响真实弹道散布）
	float TargetMoveBonusDeg = 0.0f;
	if (bEnableVelocityBloom && !bIsInAltMode)
	{
		if (const APawn* OwnerPawn = GetOwningPlayerPawn())
		{
			const float Speed2D = OwnerPawn->GetVelocity().Size2D();
			TargetMoveBonusDeg = FMath::GetMappedRangeValueClamped(
				FVector2D(VelocityBloomStartSpeed, VelocityBloomMaxSpeed),
				FVector2D(0.0f, VelocityBloomMaxBonusDeg),
				Speed2D
			);

			if (const ACharacter* OwnerChar = Cast<ACharacter>(OwnerPawn))
			{
				if (const UCharacterMovementComponent* CMC = OwnerChar->GetCharacterMovement())
				{
					if (CMC->IsFalling())
					{
						TargetMoveBonusDeg += AirborneBloomBonusDeg;
					}
				}
			}
		}
	}

	if (!FMath::IsNearlyEqual(CurrentMoveBonusDeg, TargetMoveBonusDeg, 0.01f))
	{
		CurrentMoveBonusDeg = FMath::FInterpTo(CurrentMoveBonusDeg, TargetMoveBonusDeg, Dt, VelocityBloomInterpSpeed);
		if (FMath::IsNearlyEqual(CurrentMoveBonusDeg, TargetMoveBonusDeg, 0.01f))
		{
			CurrentMoveBonusDeg = TargetMoveBonusDeg;
		}
	}

	// 2. 1:1 透视投影目标半径与颜色插值
	const float TargetRadiusPx = bIsInAltMode
		? AltModeCircleRadiusPx
		: ComputeProjectedRadiusPx(CurrentSprayAngleDeg + CurrentMoveBonusDeg);
	const FLinearColor TargetColor = bIsInAltMode ? AltModeCircleOutlineColor : NormalCircleOutlineColor;

	if (!FMath::IsNearlyEqual(CurrentRadiusPx, TargetRadiusPx, 0.08f))
	{
		CurrentRadiusPx = FMath::FInterpTo(CurrentRadiusPx, TargetRadiusPx, Dt, SpreadInterpSpeed);
		if (FMath::IsNearlyEqual(CurrentRadiusPx, TargetRadiusPx, 0.08f))
		{
			CurrentRadiusPx = TargetRadiusPx;
		}
		ApplyRadiusToVisuals(CurrentRadiusPx);
	}

	if (!GASHUDInternal::ColorsNearlyEqual(CurrentCircleColor, TargetColor, 0.005f))
	{
		CurrentCircleColor = FMath::CInterpTo(CurrentCircleColor, TargetColor, Dt, SpreadInterpSpeed);
		if (GASHUDInternal::ColorsNearlyEqual(CurrentCircleColor, TargetColor, 0.005f))
		{
			CurrentCircleColor = TargetColor;
		}
		ApplyCircleOutlineColor(CurrentCircleColor);
	}

	// 3. 准星下方冲刺蓝点闲置淡化与充能脉冲
	if (Box_CrosshairDash)
	{
		if (CachedDashCount >= CachedMaxDashCount)
		{
			DashIdleTimer += Dt;
		}
		else
		{
			DashIdleTimer = 0.0f;
		}

		const float TargetDotsOpacity = (CachedDashCount >= CachedMaxDashCount && DashIdleTimer >= DashDotsIdleFadeDelay)
			? DashDotsIdleOpacity
			: DashDotsActiveOpacity;

		if (!FMath::IsNearlyEqual(CurrentDashDotsOpacity, TargetDotsOpacity, 0.004f))
		{
			CurrentDashDotsOpacity = FMath::FInterpTo(CurrentDashDotsOpacity, TargetDotsOpacity, Dt, DashDotsFadeSpeed);
			if (FMath::IsNearlyEqual(CurrentDashDotsOpacity, TargetDotsOpacity, 0.004f))
			{
				CurrentDashDotsOpacity = TargetDotsOpacity;
			}
			Box_CrosshairDash->SetRenderOpacity(CurrentDashDotsOpacity);
		}

		if (!FMath::IsNearlyEqual(CurrentDashDotsScale, 1.0f, 0.005f))
		{
			CurrentDashDotsScale = FMath::FInterpTo(CurrentDashDotsScale, 1.0f, Dt, 12.0f);
			if (FMath::IsNearlyEqual(CurrentDashDotsScale, 1.0f, 0.005f))
			{
				CurrentDashDotsScale = 1.0f;
			}
			Box_CrosshairDash->SetRenderScale(FVector2D(CurrentDashDotsScale, CurrentDashDotsScale));
		}
	}

	// 4. 命中确认 X 衰减
	if (HitAlpha > 0.0f && Overlay_HitMarker)
	{
		if (HitHoldRemaining > 0.0f)
		{
			HitHoldRemaining = FMath::Max(0.0f, HitHoldRemaining - Dt);
		}
		else
		{
			HitAlpha = FMath::FInterpTo(HitAlpha, 0.0f, Dt, HitFadeSpeed);
			CurrentHitScale = FMath::FInterpTo(CurrentHitScale, 1.0f, Dt, HitFadeSpeed);
			if (HitAlpha <= 0.005f)
			{
				HitAlpha = 0.0f;
				CurrentHitScale = 1.0f;
			}
		}

		Overlay_HitMarker->SetRenderOpacity(HitAlpha);
		Overlay_HitMarker->SetRenderScale(FVector2D(CurrentHitScale, CurrentHitScale));
	}
}

float UGASCrosshairWidget::ComputeProjectedRadiusPx(float EffectiveSpreadDeg) const
{
	float SafeFOVDeg = FallbackFOVDeg;
	if (const APlayerController* PC = GetOwningPlayer())
	{
		if (PC->PlayerCameraManager)
		{
			const float CamFOV = PC->PlayerCameraManager->GetFOVAngle();
			if (CamFOV > 1.0f)
			{
				SafeFOVDeg = CamFOV;
			}
		}
	}
	SafeFOVDeg = FMath::Clamp(SafeFOVDeg, 20.0f, 150.0f);

	float LogicalWidth = FallbackLogicalWidth;
	const FVector2D ViewportSize = UWidgetLayoutLibrary::GetViewportSize(this);
	const float ViewportScale = UWidgetLayoutLibrary::GetViewportScale(this);
	if (ViewportSize.X > 1.0f && ViewportScale > 0.01f)
	{
		LogicalWidth = ViewportSize.X / ViewportScale;
	}

	const float HalfFovRad = FMath::DegreesToRadians(SafeFOVDeg * 0.5f);
	const float HalfSpreadRad = FMath::DegreesToRadians(FMath::Clamp(EffectiveSpreadDeg, 0.0f, 40.0f));
	const float TrueRadiusPx = (LogicalWidth * 0.5f) * (FMath::Tan(HalfSpreadRad) / FMath::Max(0.01f, FMath::Tan(HalfFovRad)));

	return FMath::Clamp(TrueRadiusPx * SpreadVisualScale, MinSpreadRadiusPx, MaxSpreadRadiusPx);
}

void UGASCrosshairWidget::SetCrosshairStyle(E_CrosshairStyle NewStyle)
{
	BaseStyle = NewStyle;
	RefreshActiveStyleIndex();
}

void UGASCrosshairWidget::SetCrosshairStyleByInt(int32 StyleIndex)
{
	const int32 ClampedIndex = FMath::Clamp(StyleIndex, 0, 2);
	SetCrosshairStyle(static_cast<E_CrosshairStyle>(ClampedIndex));
}

void UGASCrosshairWidget::SetCrosshairSpread(float SprayAngleDeg)
{
	CurrentSprayAngleDeg = FMath::Max(0.0f, SprayAngleDeg);
	if (!bIsInAltMode)
	{
		const float TargetPx = ComputeProjectedRadiusPx(CurrentSprayAngleDeg + CurrentMoveBonusDeg);
		if (FMath::IsNearlyEqual(CurrentRadiusPx, TargetPx, 0.08f))
		{
			CurrentRadiusPx = TargetPx;
			ApplyRadiusToVisuals(CurrentRadiusPx);
		}
	}
}

void UGASCrosshairWidget::SetCrosshairAltMode(bool bInAltMode)
{
	bIsInAltMode = bInAltMode;
	RefreshActiveStyleIndex();
}

void UGASCrosshairWidget::ShowHitMarker(bool bIsWeakspot, bool bIsKill)
{
	HitAlpha = 1.0f;

	FLinearColor TintColor = HitNormalColor;
	if (bIsKill)
	{
		TintColor = HitKillColor;
		CurrentHitScale = 1.35f;
		HitHoldRemaining = 0.06f;
	}
	else if (bIsWeakspot)
	{
		TintColor = HitWeakspotColor;
		CurrentHitScale = 1.22f;
		HitHoldRemaining = 0.02f;
	}
	else
	{
		CurrentHitScale = 1.12f;
		HitHoldRemaining = 0.0f;
	}

	UImage* NamedImages[4] = { Hit_TL.Get(), Hit_TR.Get(), Hit_BL.Get(), Hit_BR.Get() };
	bool bUpdatedAnyNamed = false;
	for (UImage* Img : NamedImages)
	{
		if (Img)
		{
			Img->SetColorAndOpacity(TintColor);
			bUpdatedAnyNamed = true;
		}
	}

	if (!bUpdatedAnyNamed && Overlay_HitMarker)
	{
		const int32 ChildCount = Overlay_HitMarker->GetChildrenCount();
		for (int32 i = 0; i < ChildCount; ++i)
		{
			if (UImage* ChildImg = Cast<UImage>(Overlay_HitMarker->GetChildAt(i)))
			{
				ChildImg->SetColorAndOpacity(TintColor);
			}
		}
	}

	if (Overlay_HitMarker)
	{
		Overlay_HitMarker->SetRenderOpacity(HitAlpha);
		Overlay_HitMarker->SetRenderScale(FVector2D(CurrentHitScale, CurrentHitScale));
	}
}

void UGASCrosshairWidget::UpdateDashDots(int32 CurrentDash, int32 MaxDash)
{
	const int32 SafeMax = FMath::Clamp(MaxDash, 1, 2);
	const int32 SafeCur = FMath::Clamp(CurrentDash, 0, SafeMax);

	if (SafeCur > CachedDashCount)
	{
		CurrentDashDotsScale = 1.35f;
	}

	CachedDashCount = SafeCur;
	CachedMaxDashCount = SafeMax;
	DashIdleTimer = 0.0f;
	CurrentDashDotsOpacity = DashDotsActiveOpacity;

	if (Box_CrosshairDash)
	{
		Box_CrosshairDash->SetRenderOpacity(CurrentDashDotsOpacity);
		Box_CrosshairDash->SetRenderScale(FVector2D(CurrentDashDotsScale, CurrentDashDotsScale));
	}

	ApplyDashDotColors();
}

void UGASCrosshairWidget::ApplyDashDotColors()
{
	UBorder* Dots[2] = { DashDot_0.Get(), DashDot_1.Get() };
	for (int32 i = 0; i < 2; ++i)
	{
		UBorder* Dot = Dots[i];
		if (!Dot)
		{
			continue;
		}
		if (i >= CachedMaxDashCount)
		{
			Dot->SetVisibility(ESlateVisibility::Collapsed);
			continue;
		}
		Dot->SetVisibility(ESlateVisibility::HitTestInvisible);
		Dot->SetBrushColor(i < CachedDashCount ? DashDotReadyColor : DashDotEmptyColor);
	}
}

void UGASCrosshairWidget::ApplyRadiusToVisuals(float RadiusPx)
{
	if (SizeBox_Circle)
	{
		const float Diameter = FMath::Max(4.0f, RadiusPx * 2.0f);
		SizeBox_Circle->SetWidthOverride(Diameter);
		SizeBox_Circle->SetHeightOverride(Diameter);
	}

	const float Offset = FMath::Max(6.0f, RadiusPx * CrossGapScale) + CrossLineHalfLengthPx;
	if (Cross_Top)
	{
		Cross_Top->SetRenderTranslation(FVector2D(0.0f, -Offset));
	}
	if (Cross_Bottom)
	{
		Cross_Bottom->SetRenderTranslation(FVector2D(0.0f, Offset));
	}
	if (Cross_Left)
	{
		Cross_Left->SetRenderTranslation(FVector2D(-Offset, 0.0f));
	}
	if (Cross_Right)
	{
		Cross_Right->SetRenderTranslation(FVector2D(Offset, 0.0f));
	}
}

void UGASCrosshairWidget::ApplyCircleOutlineColor(const FLinearColor& OutlineColor)
{
	if (!Border_Circle)
	{
		return;
	}

	FSlateBrush Brush = Border_Circle->Background;
	Brush.OutlineSettings.Color = FSlateColor(OutlineColor);
	Border_Circle->SetBrush(Brush);
}

void UGASCrosshairWidget::RefreshActiveStyleIndex()
{
	if (!Switcher_Style)
	{
		return;
	}

	const int32 ActiveIdx = bIsInAltMode
		? static_cast<int32>(E_CrosshairStyle::Circle)
		: static_cast<int32>(BaseStyle);
	Switcher_Style->SetActiveWidgetIndex(ActiveIdx);
}

// ============================================================================
// UGASHealthBarWidget
// ============================================================================

void UGASHealthBarWidget::NativeConstruct()
{
	Super::NativeConstruct();

	BgMID = GASHUDInternal::SetupCyberCardBackground(this, Image_Bg);

	if (Bar_Ghost)
	{
		Bar_Ghost->SetFillColorAndOpacity(GhostFillColor);
		Bar_Ghost->SetPercent(GhostPercent);
	}

	if (Bar_Health)
	{
		Bar_Health->SetFillColorAndOpacity(TargetPercent < LowHealthThreshold ? LowHealthFillColor : NormalFillColor);
		Bar_Health->SetPercent(TargetPercent);
	}
}

void UGASHealthBarWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (GhostPercent <= TargetPercent + 0.002f)
	{
		return;
	}

	const float Dt = FMath::Clamp(FApp::GetDeltaTime(), 0.001f, 0.05f);
	GhostPercent = FMath::FInterpTo(GhostPercent, TargetPercent, Dt, GhostInterpSpeed);
	if (GhostPercent <= TargetPercent + 0.002f)
	{
		GhostPercent = TargetPercent;
	}

	if (Bar_Ghost)
	{
		Bar_Ghost->SetPercent(GhostPercent);
	}
}

void UGASHealthBarWidget::UpdateHealth(float CurrentHealth, float MaxHealth)
{
	const float SafeMax = FMath::Max(1.0f, MaxHealth);
	TargetPercent = FMath::Clamp(CurrentHealth / SafeMax, 0.0f, 1.0f);

	if (!bHasInitializedHealth || TargetPercent >= GhostPercent)
	{
		GhostPercent = TargetPercent;
		if (Bar_Ghost)
		{
			Bar_Ghost->SetPercent(GhostPercent);
		}
	}
	bHasInitializedHealth = true;

	if (Bar_Health)
	{
		Bar_Health->SetPercent(TargetPercent);
		Bar_Health->SetFillColorAndOpacity(TargetPercent < LowHealthThreshold ? LowHealthFillColor : NormalFillColor);
	}

	if (Text_CurrentHP)
	{
		const int32 DisplayHP = (CurrentHealth > 0.0f) ? FMath::CeilToInt(CurrentHealth) : 0;
		Text_CurrentHP->SetText(FText::FromString(FString::FromInt(DisplayHP)));
	}

	if (Text_MaxHP)
	{
		const int32 DisplayMax = FMath::RoundToInt(SafeMax);
		Text_MaxHP->SetText(FText::FromString(FString::Printf(TEXT("/ %d"), DisplayMax)));
	}
}

// ============================================================================
// UGASDashPipsWidget
// ============================================================================

void UGASDashPipsWidget::UpdateDash(int32 CurrentDash, int32 MaxDash, float RechargePercent)
{
	CachedMaxDash = FMath::Clamp(MaxDash, 1, 2);
	CachedCurrentDash = FMath::Clamp(CurrentDash, 0, CachedMaxDash);
	bIsRecharging = (CachedCurrentDash < CachedMaxDash);

	ApplyDashVisuals(CachedCurrentDash, CachedMaxDash, RechargePercent);
}

void UGASDashPipsWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (!bIsRecharging)
	{
		return;
	}

	if (const ADoomBaseCharacter* OwnerChar = Cast<ADoomBaseCharacter>(GetOwningPlayerPawn()))
	{
		const float LivePercent = OwnerChar->GetDashRechargePercent();
		ApplyDashVisuals(CachedCurrentDash, CachedMaxDash, LivePercent);
	}
}

void UGASDashPipsWidget::ApplyDashVisuals(int32 CurrentDash, int32 MaxDash, float RechargePercent)
{
	UProgressBar* Bars[2] = { Bar_Dash_0.Get(), Bar_Dash_1.Get() };
	const float ClampedRecharge = FMath::Clamp(RechargePercent, 0.0f, 1.0f);

	for (int32 i = 0; i < 2; ++i)
	{
		UProgressBar* Bar = Bars[i];
		if (!Bar)
		{
			continue;
		}

		if (i >= MaxDash)
		{
			Bar->SetVisibility(ESlateVisibility::Collapsed);
			continue;
		}

		Bar->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

		if (i < CurrentDash)
		{
			Bar->SetPercent(1.0f);
			Bar->SetFillColorAndOpacity(ReadyColor);
		}
		else if (i == CurrentDash)
		{
			Bar->SetPercent(ClampedRecharge);
			Bar->SetFillColorAndOpacity(ChargingColor);
		}
		else
		{
			Bar->SetPercent(0.0f);
			Bar->SetFillColorAndOpacity(ChargingColor);
		}
	}
}

// ============================================================================
// UGASAmmoCounterWidget
// ============================================================================

void UGASAmmoCounterWidget::NativeConstruct()
{
	Super::NativeConstruct();
	BgMID = GASHUDInternal::SetupCyberCardBackground(this, Image_Bg);
}

void UGASAmmoCounterWidget::UpdateAmmo(const FText& WeaponName, int32 CurrentAmmo, int32 MaxAmmo)
{
	if (Text_WeaponName)
	{
		Text_WeaponName->SetText(WeaponName.IsEmpty() ? FText::FromString(TEXT("WEAPON")) : WeaponName);
	}

	if (Text_Ammo)
	{
		if (CurrentAmmo < 0)
		{
			Text_Ammo->SetText(FText::FromString(TEXT("\u221E")));
			Text_Ammo->SetColorAndOpacity(FSlateColor(NormalAmmoColor));
		}
		else
		{
			const FString AmmoText = (MaxAmmo > 0)
				? FString::Printf(TEXT("%d / %d"), CurrentAmmo, MaxAmmo)
				: FString::FromInt(CurrentAmmo);
			Text_Ammo->SetText(FText::FromString(AmmoText));

			FLinearColor TargetColor = NormalAmmoColor;
			if (CurrentAmmo == 0)
			{
				TargetColor = EmptyAmmoColor;
			}
			else if (MaxAmmo > 0 && (static_cast<float>(CurrentAmmo) / static_cast<float>(MaxAmmo)) <= LowAmmoThreshold)
			{
				TargetColor = LowAmmoColor;
			}
			Text_Ammo->SetColorAndOpacity(FSlateColor(TargetColor));
		}
	}
}

// ============================================================================
// UGASMainHUDWidget
// ============================================================================

TArray<TWeakObjectPtr<UGASMainHUDWidget>> UGASMainHUDWidget::ActiveMainHUDWidgets;

void UGASMainHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();

	ActiveMainHUDWidgets.RemoveAll([](const TWeakObjectPtr<UGASMainHUDWidget>& Ptr) { return !Ptr.IsValid(); });
	ActiveMainHUDWidgets.AddUnique(this);

	bHasLastControlRot = false;
	LastControlRot = FRotator::ZeroRotator;
	bWasPawnFalling = false;
	LastFallingSpeedZ = 0.0f;
	CurrentSwayVec = FVector::ZeroVector;
	SwaySpringState = FVectorSpringState();

	if (UWorld* World = GetWorld())
	{
		if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
		{
			EventBus->OnVisorImpulseRequested.AddUniqueDynamic(this, &UGASMainHUDWidget::HandleBusVisorImpulse);
		}
	}
}

void UGASMainHUDWidget::NativeDestruct()
{
	if (UWorld* World = GetWorld())
	{
		if (UCombatEventBusSubsystem* EventBus = World->GetSubsystem<UCombatEventBusSubsystem>())
		{
			EventBus->OnVisorImpulseRequested.RemoveDynamic(this, &UGASMainHUDWidget::HandleBusVisorImpulse);
		}
	}
	ActiveMainHUDWidgets.Remove(this);
	Super::NativeDestruct();
}

void UGASMainHUDWidget::HandleBusVisorImpulse(FVector2D LinearVelocityPx, float RollVelocityDeg)
{
	AddVisorImpulse(LinearVelocityPx, RollVelocityDeg);
}

void UGASMainHUDWidget::AddVisorImpulse(FVector2D LinearVelocityPx, float RollVelocityDeg)
{
	SwaySpringState.Velocity.X += LinearVelocityPx.X * HUDSwayStrength;
	SwaySpringState.Velocity.Y += LinearVelocityPx.Y * HUDSwayStrength;
	SwaySpringState.Velocity.Z += RollVelocityDeg * HUDSwayStrength;
}

void UGASMainHUDWidget::TriggerVisorImpulseForWorld(const UWorld* World, FVector2D LinearVelocityPx, float RollVelocityDeg)
{
	if (!World)
	{
		return;
	}
	for (const TWeakObjectPtr<UGASMainHUDWidget>& Ptr : ActiveMainHUDWidgets)
	{
		if (UGASMainHUDWidget* HUD = Ptr.Get())
		{
			if (HUD->GetWorld() == World)
			{
				HUD->AddVisorImpulse(LinearVelocityPx, RollVelocityDeg);
			}
		}
	}
}

void UGASMainHUDWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (!Canvas_SwayLayer)
	{
		return;
	}

	if (!bEnableHUDSway || HUDSwayStrength <= KINDA_SMALL_NUMBER)
	{
		Canvas_SwayLayer->SetRenderTranslation(FVector2D::ZeroVector);
		Canvas_SwayLayer->SetRenderTransformAngle(0.0f);
		return;
	}

	const float Dt = FMath::Clamp(FApp::GetDeltaTime(), 0.001f, 0.033f);

	float LookX = 0.0f;
	float LookY = 0.0f;
	if (const APlayerController* PC = GetOwningPlayer())
	{
		const FRotator CurRot = PC->GetControlRotation();
		if (!bHasLastControlRot)
		{
			LastControlRot = CurRot;
			bHasLastControlRot = true;
		}
		else
		{
			const FRotator DeltaRot = UKismetMathLibrary::NormalizedDeltaRotator(CurRot, LastControlRot);
			LastControlRot = CurRot;

			const float YawRate = DeltaRot.Yaw / Dt;
			const float PitchRate = DeltaRot.Pitch / Dt;
			LookX = FMath::Clamp(-YawRate * LookSwayScaleX, -MaxLookSwayPx, MaxLookSwayPx);
			LookY = FMath::Clamp(PitchRate * LookSwayScaleY, -MaxLookSwayPx, MaxLookSwayPx);
		}
	}

	float MoveX = 0.0f;
	float MoveY = 0.0f;
	float TargetRoll = 0.0f;
	if (const APawn* Pawn = GetOwningPlayerPawn())
	{
		const FVector WorldVel = Pawn->GetVelocity();
		const FVector LocalVel = Pawn->GetActorTransform().InverseTransformVectorNoScale(WorldVel);

		MoveX = FMath::Clamp(-LocalVel.Y / 900.0f, -1.0f, 1.0f) * StrafeSwayMaxPx;
		MoveY = FMath::Clamp(LocalVel.X / 1200.0f, -1.0f, 1.0f) * ForwardSwayMaxPx;
		TargetRoll = FMath::Clamp(-LocalVel.Y / 1200.0f, -1.0f, 1.0f) * StrafeRollMaxDeg;

		bool bNowFalling = false;
		if (const ACharacter* Char = Cast<ACharacter>(Pawn))
		{
			if (const UCharacterMovementComponent* CMC = Char->GetCharacterMovement())
			{
				bNowFalling = CMC->IsFalling();
			}
		}

		if (bWasPawnFalling && !bNowFalling && LastFallingSpeedZ >= LandingImpulseMinFallSpeed)
		{
			const float ImpulseAlpha = FMath::GetMappedRangeValueClamped(
				FVector2D(LandingImpulseMinFallSpeed, LandingImpulseMaxFallSpeed),
				FVector2D(0.35f, 1.0f),
				LastFallingSpeedZ
			);
			SwaySpringState.Velocity.Y += ImpulseAlpha * LandingImpulseStrength * HUDSwayStrength;
		}

		bWasPawnFalling = bNowFalling;
		LastFallingSpeedZ = bNowFalling ? FMath::Max(0.0f, -WorldVel.Z) : 0.0f;
	}

	const FVector TargetVec(
		(LookX + MoveX) * HUDSwayStrength,
		(LookY + MoveY) * HUDSwayStrength,
		TargetRoll * HUDSwayStrength
	);

	CurrentSwayVec = UKismetMathLibrary::VectorSpringInterp(
		CurrentSwayVec,
		TargetVec,
		SwaySpringState,
		SwaySpringStiffness,
		SwaySpringDamping,
		Dt,
		1.0f
	);

	const float ClampedX = FMath::Clamp(CurrentSwayVec.X, -MaxTotalSwayOffsetPx, MaxTotalSwayOffsetPx);
	const float ClampedY = FMath::Clamp(CurrentSwayVec.Y, -MaxTotalSwayOffsetPx, MaxTotalSwayOffsetPx);
	const float ClampedRoll = FMath::Clamp(CurrentSwayVec.Z, -1.5f, 1.5f);

	Canvas_SwayLayer->SetRenderTranslation(FVector2D(ClampedX, ClampedY));
	Canvas_SwayLayer->SetRenderTransformAngle(ClampedRoll);
}

void UGASMainHUDWidget::UpdateHealth(float CurrentHealth, float MaxHealth)
{
	if (W_HealthBar)
	{
		W_HealthBar->UpdateHealth(CurrentHealth, MaxHealth);
	}
}

void UGASMainHUDWidget::UpdateDash(int32 CurrentDash, int32 MaxDash, float RechargePercent)
{
	if (W_DashPips)
	{
		W_DashPips->UpdateDash(CurrentDash, MaxDash, RechargePercent);
	}
	if (W_Crosshair)
	{
		W_Crosshair->UpdateDashDots(CurrentDash, MaxDash);
	}
}

void UGASMainHUDWidget::UpdateAmmo(const FText& WeaponName, int32 CurrentAmmo, int32 MaxAmmo)
{
	if (W_AmmoCounter)
	{
		W_AmmoCounter->UpdateAmmo(WeaponName, CurrentAmmo, MaxAmmo);
	}
}

void UGASMainHUDWidget::SetCrosshairStyle(E_CrosshairStyle Style)
{
	if (W_Crosshair)
	{
		W_Crosshair->SetCrosshairStyle(Style);
	}
}

void UGASMainHUDWidget::SetCrosshairStyleByInt(int32 StyleIndex)
{
	if (W_Crosshair)
	{
		W_Crosshair->SetCrosshairStyleByInt(StyleIndex);
	}
}

void UGASMainHUDWidget::SetCrosshairSpread(float SprayAngleDeg)
{
	if (W_Crosshair)
	{
		W_Crosshair->SetCrosshairSpread(SprayAngleDeg);
	}
}

void UGASMainHUDWidget::SetCrosshairAltMode(bool bInAltMode)
{
	if (W_Crosshair)
	{
		W_Crosshair->SetCrosshairAltMode(bInAltMode);
	}
}

void UGASMainHUDWidget::ShowHitMarker(bool bIsWeakspot, bool bIsKill)
{
	if (W_Crosshair)
	{
		W_Crosshair->ShowHitMarker(bIsWeakspot, bIsKill);
	}
}

void UGASMainHUDWidget::SetCrosshairVisible(bool bVisible)
{
	if (W_Crosshair)
	{
		W_Crosshair->SetVisibility(bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

// ============================================================================
// UGASGrappleReticleWidget (只狼式矢量绿点锁定准星)
// ============================================================================

namespace GrappleReticleDraw
{
	void DrawCircle(
		FSlateWindowElementList& OutDrawElements,
		int32 LayerId,
		const FPaintGeometry& PaintGeom,
		const FVector2f& Center,
		float Radius,
		int32 Segments,
		const FLinearColor& Color,
		float Thickness)
	{
		TArray<FVector2f> Points;
		Points.Reserve(Segments + 1);
		for (int32 i = 0; i <= Segments; ++i)
		{
			const float Angle = (static_cast<float>(i) / static_cast<float>(Segments)) * 2.0f * PI;
			Points.Add(Center + FVector2f(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius));
		}
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId, PaintGeom, MoveTemp(Points), ESlateDrawEffect::None, Color, true, Thickness);
	}

	void DrawDiamond(
		FSlateWindowElementList& OutDrawElements,
		int32 LayerId,
		const FPaintGeometry& PaintGeom,
		const FVector2f& Center,
		float Radius,
		const FLinearColor& Color,
		float Thickness)
	{
		TArray<FVector2f> Points = {
			Center + FVector2f(0.0f, -Radius),
			Center + FVector2f(Radius, 0.0f),
			Center + FVector2f(0.0f, Radius),
			Center + FVector2f(-Radius, 0.0f),
			Center + FVector2f(0.0f, -Radius)
		};
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId, PaintGeom, MoveTemp(Points), ESlateDrawEffect::None, Color, true, Thickness);
	}

	void DrawCornerBrackets(
		FSlateWindowElementList& OutDrawElements,
		int32 LayerId,
		const FPaintGeometry& PaintGeom,
		const FVector2f& Center,
		float HalfExtent,
		float ArmLen,
		const FLinearColor& Color,
		float Thickness)
	{
		const FVector2f Signs[4] = {
			FVector2f(-1.0f, -1.0f),
			FVector2f(1.0f, -1.0f),
			FVector2f(1.0f, 1.0f),
			FVector2f(-1.0f, 1.0f)
		};
		for (const FVector2f& S : Signs)
		{
			const FVector2f Corner = Center + FVector2f(S.X * HalfExtent, S.Y * HalfExtent);
			TArray<FVector2f> Seg = {
				Corner + FVector2f(-S.X * ArmLen, 0.0f),
				Corner,
				Corner + FVector2f(0.0f, -S.Y * ArmLen)
			};
			FSlateDrawElement::MakeLines(OutDrawElements, LayerId, PaintGeom, MoveTemp(Seg), ESlateDrawEffect::None, Color, true, Thickness);
		}
	}
}

UGASGrappleReticleWidget::UGASGrappleReticleWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UGASGrappleReticleWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	const float Dt = FMath::Clamp(FApp::GetDeltaTime(), 0.001f, 0.05f);
	PulseTime += Dt;

	if (const UWorld* World = GetWorld())
	{
		if (const UGrappleAnchorSubsystem* Subsystem = World->GetSubsystem<UGrappleAnchorSubsystem>())
		{
			const double AcquireTime = Subsystem->GetLastLockAcquireTime();
			if (AcquireTime > LastSeenLockAcquireTime + KINDA_SMALL_NUMBER)
			{
				LastSeenLockAcquireTime = AcquireTime;
				LockContractAlpha = 1.0f;
			}
		}
	}

	if (LockContractAlpha > 0.0f)
	{
		const float SafeDur = FMath::Max(0.05f, LockContractDurationSec);
		LockContractAlpha = FMath::Max(0.0f, LockContractAlpha - Dt / SafeDur);
	}
}

int32 UGASGrappleReticleWidget::NativePaint(
	const FPaintArgs& Args,
	const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements,
	int32 LayerId,
	const FWidgetStyle& InWidgetStyle,
	bool bParentEnabled) const
{
	const int32 BaseLayer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);

	const UWorld* World = GetWorld();
	APlayerController* PC = GetOwningPlayer();
	if (!World || !PC)
	{
		return BaseLayer;
	}

	const UGrappleAnchorSubsystem* Subsystem = World->GetSubsystem<UGrappleAnchorSubsystem>();
	if (!Subsystem)
	{
		return BaseLayer;
	}

	const TArray<FGrappleAnchorCandidate>& Candidates = Subsystem->GetVisibleCandidates();
	if (Candidates.Num() == 0)
	{
		return BaseLayer;
	}

	const FPaintGeometry PaintGeom = AllottedGeometry.ToPaintGeometry();
	const FVector2D LocalSize = AllottedGeometry.GetLocalSize();
	const FSlateFontInfo PromptFont = FCoreStyle::GetDefaultFontStyle("Bold", 11);

	for (const FGrappleAnchorCandidate& Cand : Candidates)
	{
		const AGrappleAnchorBase* Anchor = Cand.Anchor.Get();
		if (!Anchor)
		{
			continue;
		}

		FVector2D ScreenPos;
		if (!UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(PC, Anchor->GetAttachWorldLocation(), ScreenPos, true))
		{
			continue;
		}

		if (ScreenPos.X < -40.0f || ScreenPos.X > LocalSize.X + 40.0f || ScreenPos.Y < -40.0f || ScreenPos.Y > LocalSize.Y + 40.0f)
		{
			continue;
		}

		const FVector2f Center(static_cast<float>(ScreenPos.X), static_cast<float>(ScreenPos.Y));

		switch (Cand.LockState)
		{
		case EGrappleAnchorLockState::Peripheral:
		{
			const FLinearColor OuterCol(PeripheralColor.R, PeripheralColor.G, PeripheralColor.B, PeripheralColor.A * 0.45f);
			GrappleReticleDraw::DrawCircle(OutDrawElements, BaseLayer + 1, PaintGeom, Center, 13.0f, 20, OuterCol, 1.2f);
			GrappleReticleDraw::DrawDiamond(OutDrawElements, BaseLayer + 1, PaintGeom, Center, 8.5f, PeripheralColor, 1.6f);
			break;
		}
		case EGrappleAnchorLockState::Locked:
		{
			const float EaseOut = LockContractAlpha * LockContractAlpha;
			const float RingRadius = FMath::Lerp(19.0f, 44.0f, EaseOut);
			const float Breath = 1.0f + 0.06f * FMath::Sin(PulseTime * 11.0f);
			const float HaloRadius = RingRadius * Breath + 4.5f;

			const FLinearColor HaloCol(LockedColor.R, LockedColor.G, LockedColor.B, 0.30f);
			GrappleReticleDraw::DrawCircle(OutDrawElements, BaseLayer + 1, PaintGeom, Center, HaloRadius, 28, HaloCol, 1.5f);
			GrappleReticleDraw::DrawCircle(OutDrawElements, BaseLayer + 2, PaintGeom, Center, RingRadius, 28, LockedColor, 2.4f);

			const float BracketExtent = FMath::Lerp(22.0f, 34.0f, EaseOut);
			GrappleReticleDraw::DrawCornerBrackets(OutDrawElements, BaseLayer + 2, PaintGeom, Center, BracketExtent, 6.5f, LockedColor, 2.0f);

			GrappleReticleDraw::DrawDiamond(OutDrawElements, BaseLayer + 3, PaintGeom, Center, 9.0f, LockedColor, 2.2f);
			GrappleReticleDraw::DrawDiamond(OutDrawElements, BaseLayer + 3, PaintGeom, Center, 3.8f, FLinearColor::White, 2.0f);

			if (!KeyPromptLabel.IsEmpty())
			{
				const FVector2f TextOffset(Center.X - 11.0f, Center.Y + BracketExtent + 6.0f);
				const FPaintGeometry TextGeom = AllottedGeometry.ToPaintGeometry(
					FVector2f(64.0f, 20.0f),
					FSlateLayoutTransform(TextOffset));
				FSlateDrawElement::MakeText(OutDrawElements, BaseLayer + 3, TextGeom, KeyPromptLabel, PromptFont, ESlateDrawEffect::None, LockedColor);
			}
			break;
		}
		case EGrappleAnchorLockState::Grappling:
		{
			const float TightRadius = 11.0f + 2.0f * FMath::Sin(PulseTime * 22.0f);
			GrappleReticleDraw::DrawCircle(OutDrawElements, BaseLayer + 2, PaintGeom, Center, TightRadius, 24, GrapplingColor, 2.2f);
			GrappleReticleDraw::DrawDiamond(OutDrawElements, BaseLayer + 3, PaintGeom, Center, 5.5f, LockedColor, 2.0f);
			break;
		}
		default:
			break;
		}
	}

	return BaseLayer + 4;
}
