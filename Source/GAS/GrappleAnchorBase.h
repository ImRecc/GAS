// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GrappleAnchorBase.generated.h"

class UArrowComponent;
class UMaterialInstanceDynamic;
class USceneComponent;
class UStaticMeshComponent;

/**
 * 钩爪锚点的锁定视觉状态（供世界发光信标与 W_GrappleHUD 绿点准星同步驱动）
 */
UENUM(BlueprintType)
enum class EGrappleAnchorLockState : uint8
{
	Idle		UMETA(DisplayName = "Idle / 未感知"),
	Peripheral	UMETA(DisplayName = "Peripheral / 外围感知"),
	Locked		UMETA(DisplayName = "Locked / 绿点锁定"),
	Grappling	UMETA(DisplayName = "Grappling / 牵引中")
};

/**
 * 只狼式固定锚点基类 (AGrappleAnchorBase)
 *
 * BPA_grappleAnchor 重设父类至此即可获得：
 * - 自动向 UGrappleAnchorSubsystem 注册/注销
 * - 赛博青绿发光信标（雨夜远距离辨识度，NoCollision / CastShadow=false）
 * - 末端高抛越障参数覆盖（支持每个锚点单独配置 Pop 方向箭头或速度）
 * - 触发后冷却管理
 */
UCLASS(Blueprintable)
class GAS_API AGrappleAnchorBase : public AActor
{
	GENERATED_BODY()

public:
	AGrappleAnchorBase();

	/** 是否启用此锚点 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple Anchor")
	bool bAnchorEnabled = true;

	/** 自定义最小可钩距离 (cm)；<=0 表示使用子系统默认值 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple Anchor", meta = (ClampMin = "0.0"))
	float CustomMinRangeCm = 0.0f;

	/** 自定义最大可钩距离 (cm)；<=0 表示使用子系统默认值 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple Anchor", meta = (ClampMin = "0.0"))
	float CustomMaxRangeCm = 0.0f;

	/** 末端高抛水平速度覆盖 (cm/s)；<=0 表示使用技能默认值 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple Anchor|Vault Pop", meta = (ClampMin = "0.0"))
	float PopForwardSpeedOverride = 0.0f;

	/** 末端高抛垂直速度覆盖 (cm/s)；<=0 表示使用技能默认值 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple Anchor|Vault Pop", meta = (ClampMin = "0.0"))
	float PopUpwardSpeedOverride = 0.0f;

	/** 勾选后使用 PopDirectionArrow 的水平朝向作为末端高抛方向 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple Anchor|Vault Pop")
	bool bUseArrowPopDirection = false;

	/** 每次松绳后该锚点的独立冷却时间（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple Anchor", meta = (ClampMin = "0.0"))
	float CooldownSeconds = 0.35f;

	/** 是否显示世界空间发光信标球 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grapple Anchor|Visual")
	bool bShowWorldBeacon = true;

	UFUNCTION(BlueprintPure, Category = "Grapple Anchor")
	FVector GetAttachWorldLocation() const;

	UFUNCTION(BlueprintPure, Category = "Grapple Anchor")
	USceneComponent* GetAttachComponent() const { return AttachPoint ? AttachPoint.Get() : RootComp.Get(); }

	UFUNCTION(BlueprintPure, Category = "Grapple Anchor")
	bool IsAnchorAvailable() const;

	UFUNCTION(BlueprintPure, Category = "Grapple Anchor")
	bool IsOnCooldown() const;

	UFUNCTION(BlueprintCallable, Category = "Grapple Anchor")
	void TriggerCooldown();

	/** 计算只狼式末端高抛越障初速度 */
	UFUNCTION(BlueprintPure, Category = "Grapple Anchor|Vault Pop")
	FVector ComputeVaultPopVelocity(const FVector& PullDirHorizontal, float DefaultForwardSpeed, float DefaultUpwardSpeed) const;

	/** 同步更新世界发光信标的锁定态颜色、亮度与缩放 */
	UFUNCTION(BlueprintCallable, Category = "Grapple Anchor|Visual")
	void SetBeaconLockState(EGrappleAnchorLockState NewState);

	UFUNCTION(BlueprintPure, Category = "Grapple Anchor|Visual")
	EGrappleAnchorLockState GetBeaconLockState() const { return CurrentLockState; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Grapple Anchor|Components")
	TObjectPtr<USceneComponent> RootComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Grapple Anchor|Components")
	TObjectPtr<UStaticMeshComponent> BeaconMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Grapple Anchor|Components")
	TObjectPtr<USceneComponent> AttachPoint;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Grapple Anchor|Components")
	TObjectPtr<UArrowComponent> PopDirectionArrow;

private:
	void EnsureBeaconMID();

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BeaconMID = nullptr;

	EGrappleAnchorLockState CurrentLockState = EGrappleAnchorLockState::Idle;
	double CooldownEndWorldTime = -1.0;
};
