#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "RainNightProfileData.generated.h"

/**
 * 雨夜场景氛围与特效集中配置资产（类 Material Instance 母版）
 */
UCLASS(BlueprintType)
class GAS_API URainNightProfileData : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	// =========================================================================
	// 1. 天光与月光 (Moon & Sky)
	// =========================================================================

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Atmosphere|Light")
	FColor MoonLightColor = FColor(148, 186, 235, 255);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Atmosphere|Light", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "5.0"))
	float MoonLightIntensity = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Atmosphere|Light")
	FColor SkyLightColor = FColor(88, 168, 205, 255);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Atmosphere|Light", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "2.0"))
	float SkyLightIntensity = 0.20f;

	// =========================================================================
	// 2. 高度雾与轻量化体积雾 (Height & Volumetric Fog)
	// =========================================================================

	/** 深灰青空气透视雾色（默认 #1E354A 线性值） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Atmosphere|Fog")
	FLinearColor FogInscatteringColor = FLinearColor(0.012983f, 0.036889f, 0.068478f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Atmosphere|Fog", meta = (ClampMin = "0.0", UIMin = "0.005", UIMax = "0.15"))
	float FogDensity = 0.04f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Atmosphere|Fog", meta = (ClampMin = "0.001", UIMin = "0.01", UIMax = "2.0"))
	float FogHeightFalloff = 0.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Atmosphere|Fog", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "5000.0"))
	float FogStartDistance = 400.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Atmosphere|Fog", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float FogMaxOpacity = 0.90f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Atmosphere|VolumetricFog")
	bool bEnableVolumetricFog = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Atmosphere|VolumetricFog", meta = (ClampMin = "500.0", UIMin = "1000.0", UIMax = "12000.0"))
	float VolumetricFogViewDistance = 5000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Atmosphere|VolumetricFog", meta = (ClampMin = "0.1", UIMin = "0.5", UIMax = "5.0"))
	float VolumetricFogExtinctionScale = 2.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Atmosphere|VolumetricFog", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float VolumetricFogScatteringDistribution = 0.35f;

	// =========================================================================
	// 3. 曝光与后处理 (Post Process)
	// =========================================================================

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Atmosphere|PostProcess", meta = (UIMin = "-4.0", UIMax = "4.0"))
	float FixedEV100 = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Atmosphere|PostProcess", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "2.0"))
	float BloomIntensity = 0.70f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Atmosphere|PostProcess", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float VignetteIntensity = 0.35f;

	// =========================================================================
	// 4. 霓虹灯条与体积雾散射 (Neon Fill & Halo)
	// =========================================================================

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Neon", meta = (ClampMin = "0.0", UIMin = "0.1", UIMax = "3.0"))
	float NeonLightIntensityScale = 0.65f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Neon", meta = (ClampMin = "0.5", UIMin = "1.0", UIMax = "6.0"))
	float NeonLightSourceHeightScale = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Neon", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "10.0"))
	float NeonVolumetricScatteringIntensity = 2.5f;

	// =========================================================================
	// 5. 赛博受光浮尘小方块 (NS_CyberMotes)
	// =========================================================================

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX|CyberMotes")
	bool bEnableCyberMotes = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX|CyberMotes", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "200.0"))
	float CyberMotesSpawnRate = 18.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX|CyberMotes")
	FLinearColor CyberMotesColor = FLinearColor(0.32f, 0.70f, 0.88f, 0.25f);

	// =========================================================================
	// 6. 方案 R1：GPU 空间细雨丝 (NS_RainStreaks，无粒子碰撞)
	// =========================================================================

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX|RainStreaks")
	bool bEnableRainStreaks = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX|RainStreaks", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "2500.0"))
	float RainStreaksSpawnRate = 850.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX|RainStreaks")
	FLinearColor RainStreaksColor = FLinearColor(0.55f, 0.85f, 1.0f, 0.42f);

	// =========================================================================
	// 7. 纯材质双层同心相机雨幕（已默认止血停用，待 R1 验收后清理）
	// =========================================================================

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX|RainCurtain")
	bool bEnableRainCurtain = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX|RainCurtain", meta = (ClampMin = "60.0", UIMin = "100.0", UIMax = "400.0"))
	float RainCurtainInnerRadiusCm = 180.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX|RainCurtain", meta = (ClampMin = "120.0", UIMin = "200.0", UIMax = "800.0"))
	float RainCurtainOuterRadiusCm = 420.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX|RainCurtain", meta = (ClampMin = "200.0", UIMin = "400.0", UIMax = "1500.0"))
	float RainCurtainHeightCm = 750.0f;

	// =========================================================================
	// 7. 纯材质贴地流动雾片 (BP_FloorMistSheet)
	// =========================================================================

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX|FloorMist")
	FLinearColor FloorMistColor = FLinearColor(0.38f, 0.68f, 0.84f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX|FloorMist", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float FloorMistOpacity = 0.22f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX|FloorMist", meta = (ClampMin = "10.0", UIMin = "50.0", UIMax = "400.0"))
	float FloorMistFadeDistance = 150.0f;
};
