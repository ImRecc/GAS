// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "GASCoreAssetSettings.generated.h"

class AActor;
class APawn;
class UAnimSequence;
class UCameraShakeBase;
class UEnvQuery;
class UGameplayAbility;
class UGameplayEffect;
class UMaterialInterface;
class UNiagaraSystem;
class USkeletalMesh;
class UStaticMesh;

/**
 * 全局核心默认资产引用表 (UGASCoreAssetSettings)
 * @Purpose 集中管理玩法/AI/特效默认资产软引用（配置于 DefaultGame.ini），
 *          消除 C++ 逻辑层中的硬编码 "/Game/..." LoadObject / LoadClass 字符串。
 */
UCLASS(config = Game, defaultconfig, meta = (DisplayName = "GAS Core Asset Registry / 核心资产引用表"))
class GAS_API UGASCoreAssetSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UGASCoreAssetSettings();

	static const UGASCoreAssetSettings* Get() { return GetDefault<UGASCoreAssetSettings>(); }

	// --- Combat / Abilities ---
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Combat|Abilities")
	TSoftClassPtr<UGameplayEffect> DefaultDamageGEClass;

	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Combat|Abilities")
	TSoftClassPtr<AActor> DefaultEnemyPlasmaProjectileClass;

	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Combat|Abilities")
	TSoftClassPtr<UGameplayAbility> DefaultVaultAbilityClass;

	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Combat|Abilities")
	TSoftClassPtr<APawn> DefaultSummonedDroneClass;

	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Combat|AI")
	TSoftObjectPtr<UEnvQuery> DefaultCoverEQSQuery;

	// --- Camera Shakes ---
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Feedback|CameraShake")
	TSoftClassPtr<UCameraShakeBase> DefaultExplosionCameraShakeClass;

	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Feedback|CameraShake")
	TSoftClassPtr<UCameraShakeBase> DefaultPlayerHurtCameraShakeClass;

	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Feedback|CameraShake")
	TSoftClassPtr<UCameraShakeBase> DefaultGrapplePullCameraShakeClass;

	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Feedback|CameraShake")
	TSoftClassPtr<UCameraShakeBase> DefaultGrappleLatchCameraShakeClass;

	// --- VFX (Niagara) ---
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Feedback|VFX")
	TSoftObjectPtr<UNiagaraSystem> DefaultMuzzleFlashVFX;

	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Feedback|VFX")
	TSoftObjectPtr<UNiagaraSystem> DefaultKamikazeExplodeSmallVFX;

	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Feedback|VFX")
	TSoftObjectPtr<UNiagaraSystem> DefaultKamikazeExplodeAirVFX;

	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Feedback|VFX")
	TSoftObjectPtr<UNiagaraSystem> DefaultImpactSparksVFX;

	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Feedback|VFX")
	TSoftObjectPtr<UNiagaraSystem> DefaultGrappleSparkVFX;

	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Feedback|VFX")
	TSoftObjectPtr<UNiagaraSystem> DefaultNavLinkDustVFX;

	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Feedback|VFX")
	TSoftObjectPtr<UNiagaraSystem> DefaultCyberMotesVFX;

	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Feedback|VFX")
	TSoftObjectPtr<UNiagaraSystem> DefaultRainStreaksVFX;

	// --- Materials & Meshes ---
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Visual|Materials")
	TSoftObjectPtr<UMaterialInterface> DefaultKineticBeamMaterial;

	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Visual|Materials")
	TSoftObjectPtr<UMaterialInterface> DefaultSniperGlintMaterial;

	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Visual|Materials")
	TSoftObjectPtr<UMaterialInterface> DefaultDeathDissolveMaterial;

	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Visual|Materials")
	TSoftObjectPtr<UMaterialInterface> DefaultNeonCableMaterial;

	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Visual|Materials")
	TSoftObjectPtr<UMaterialInterface> DefaultRainCurtainInnerMaterial;

	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Visual|Materials")
	TSoftObjectPtr<UMaterialInterface> DefaultRainCurtainOuterMaterial;

	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Visual|Meshes")
	TSoftObjectPtr<UStaticMesh> DefaultOpenCylinderMesh;

	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Visual|Meshes")
	TSoftObjectPtr<USkeletalMesh> DefaultDriverMannyMesh;

	// --- Animations ---
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Animation|Fallback")
	TSoftObjectPtr<UAnimSequence> DefaultTurretDeployStartAnim;

	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Animation|Fallback")
	TSoftObjectPtr<UAnimSequence> DefaultTurretDeployEndAnim;
};
