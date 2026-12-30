// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "CombatJuiceSubsystem.generated.h"

/**
 * 轻量战斗打击感与时间膨胀仲裁子系统 (UCombatJuiceSubsystem)
 *
 * 1. 分层优先级时间膨胀仲裁（解决 Hitstop 顿帧与 0.15x 武器轮盘子弹时间互相覆盖还原到 1.0x 的经典隐患）；
 * 2. 零 MID 材质 Custom Primitive Data (CPD) 统一受击反馈通道：
 *    - CPD[0]: HitFlashAlpha (受击白闪 1.0 -> 0.0)
 *    - CPD[1]: DeathDissolveAlpha (死亡溶解 0.0 -> 1.0)
 *    - CPD[2]: WarningPulseAlpha (自爆/精英蓄力预警脉冲 0.0 ~ 1.0)
 */
UCLASS()
class GAS_API UCombatJuiceSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static constexpr int32 CPD_HitFlashIndex = 0;
	static constexpr int32 CPD_DeathDissolveIndex = 1;
	static constexpr int32 CPD_WarningPulseIndex = 2;
	static constexpr int32 CPD_ArmorTintRIndex = 3;
	static constexpr int32 CPD_ArmorTintGIndex = 4;
	static constexpr int32 CPD_ArmorTintBIndex = 5;
	static constexpr int32 CPD_ArmorTintStrengthIndex = 6;
	static constexpr int32 CPD_AccentRIndex = 7;
	static constexpr int32 CPD_AccentGIndex = 8;
	static constexpr int32 CPD_AccentBIndex = 9;
	static constexpr int32 CPD_RimIntensityIndex = 10;

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	// --- 分层时间膨胀仲裁 ---
	UFUNCTION(BlueprintCallable, Category = "GAS|Juice|Time")
	void SetSlowMoLayer(FName LayerName, float TimeDilation, int32 Priority = 50);

	UFUNCTION(BlueprintCallable, Category = "GAS|Juice|Time")
	void ClearSlowMoLayer(FName LayerName);

	UFUNCTION(BlueprintCallable, Category = "GAS|Juice|Time")
	void SetWeaponWheelSlowMo(bool bActive, float SlowMoScale = 0.15f);

	UFUNCTION(BlueprintCallable, Category = "GAS|Juice|Time")
	bool TriggerHitstop(float DurationRealSec = 0.045f, float HitstopTimeScale = 0.06f);

	// --- 零 MID 材质 Custom Primitive Data (CPD) ---
	UFUNCTION(BlueprintCallable, Category = "GAS|Juice|Visual")
	void TriggerHitFlash(AActor* TargetActor, float DurationSec = 0.11f, float PeakIntensity = 1.0f);

	UFUNCTION(BlueprintCallable, Category = "GAS|Juice|Visual")
	void TriggerDeathDissolve(AActor* DeadActor, float DurationSec = 0.85f);

	UFUNCTION(BlueprintPure, Category = "GAS|Juice|Visual")
	bool HasActiveDeathDissolve(const AActor* TargetActor) const;

	UFUNCTION(BlueprintCallable, Category = "GAS|Juice|Visual")
	void SetWarningPulseCPD(AActor* TargetActor, float PulseAlpha);

	/** 零 MID 实时调节敌怪 Fresnel 轮廓光强度（CPD[10]，保留 BLEND_Opaque Early-Z） */
	UFUNCTION(BlueprintCallable, Category = "GAS|Juice|Visual")
	void SetRimLightIntensityCPD(AActor* TargetActor, float RimIntensity);

	/** 注册瞬态动能弹道圆柱网格，按未缩放真实时间渐变淡出并自动销毁 */
	void RegisterTransientBeam(class UStaticMeshComponent* BeamComp, float DurationSec, float StartEmissive, bool bFadeOut);

	/** 注册瞬态枪口/命中点光源，纳入 WorldSubsystem 生命周期托管并在 Deinitialize 时强制销毁 */
	void RegisterTransientLight(class UPointLightComponent* LightComp, float DurationSec);

	/** 重置所有时间膨胀层并立即销毁当前活跃的瞬态光束与点光源（供安全重启关卡前调用） */
	UFUNCTION(BlueprintCallable, Category = "GAS|Juice|Time")
	void ResetAllTransientEffects();

	/** 零 MID 实时写入角色盔甲染色与强调自发光（CPD[3..9]，支持编辑器预览与运行时动态换色） */
	UFUNCTION(BlueprintCallable, Category = "GAS|Juice|Visual")
	static void ApplyBotColorTheme(AActor* TargetActor, FLinearColor ArmorTint, float TintStrength, FLinearColor AccentEmissive);

	/** 死亡瞬间临时切换为轻量 Masked 溶解覆写材质并驱动 CPD[1] 0->1（存活态保持 Opaque Early-Z） */
	UFUNCTION(BlueprintCallable, Category = "GAS|Juice|Visual")
	void ApplyDeathDissolveOverlay(AActor* DeadActor, class UMaterialInterface* DissolveMaterial, float DurationSec = 0.85f);

private:
	struct FTimeDilationLayer
	{
		float Dilation = 1.0f;
		int32 Priority = 0;
		double ExpireRealTime = -1.0; // <0 表示持续生效直到手动 Clear
	};

	struct FCPDAnimation
	{
		TWeakObjectPtr<AActor> Actor;
		int32 ChannelIndex = 0;
		float ElapsedSec = 0.0f;
		float DurationSec = 0.1f;
		float StartValue = 1.0f;
		float EndValue = 0.0f;
	};

	struct FTransientBeamAnim
	{
		TWeakObjectPtr<class UStaticMeshComponent> MeshComp;
		float ElapsedSec = 0.0f;
		float DurationSec = 0.1f;
		float StartEmissive = 10.0f;
		bool bFadeOut = true;
	};

	struct FTransientLightAnim
	{
		TWeakObjectPtr<class UPointLightComponent> LightComp;
		float ElapsedSec = 0.0f;
		float DurationSec = 0.05f;
	};

	void ApplyResolvedTimeDilation();
	static void WriteActorCPD(AActor* TargetActor, int32 ChannelIndex, float Value);
	void UpsertCPDAnimation(AActor* TargetActor, int32 ChannelIndex, float DurationSec, float StartValue, float EndValue);

	UFUNCTION()
	void HandleBusActorDied(AActor* DeadActor, AActor* KillerActor);
	UFUNCTION()
	void HandleBusCombatHitOccurred(AActor* InstigatorActor, AActor* VictimActor, bool bIsWeakspot, float EffectiveDamage, bool bVictimDiedNow, FVector HitLocation, FVector HitNormal, EPhysicalSurface VictimSurface);
	UFUNCTION()
	void HandleBusWarningPulseRequested(AActor* TargetActor, float PulseAlpha);

	TMap<FName, FTimeDilationLayer> TimeDilationLayers;
	TArray<FCPDAnimation> ActiveCPDAnims;
	TArray<FTransientBeamAnim> ActiveTransientBeams;
	TArray<FTransientLightAnim> ActiveTransientLights;
	double LastHitstopRealTime = -10.0;
};
