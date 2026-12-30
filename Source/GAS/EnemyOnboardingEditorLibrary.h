// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "EnemyOnboardingEditorLibrary.generated.h"

class UAnimBlueprint;
class UAnimMontage;
class UAnimSequence;
class UBlendSpace;
class UPhysicalMaterial;
class UPhysicsAsset;
class USkeletalMesh;
class USkeleton;

USTRUCT(BlueprintType)
struct FEnemyBS2DSampleSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GAS|Onboarding")
	TObjectPtr<UAnimSequence> Sequence = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GAS|Onboarding")
	float DirectionDeg = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GAS|Onboarding")
	float Speed = 0.0f;
};

/**
 * 编辑器专用 Bot 自动化接入库（#if WITH_EDITOR，打包 Shipping 时自动空壳化）
 *
 * 补齐 UE 5.8 Python API 缺失能力（修订 2 / 3 / 4 / 5 / 6）：
 * - Socket 直接写入共享 USkeleton（全皮肤自动继承）；
 * - 批建 AnimMontage 并硬拦截 Additive 误入 DefaultSlot；
 * - 批建 2D BlendSpace（-180~180° Direction × Speed）；
 * - 程序化生成骨架无关模板 ABPT_Enemy_Unified（MeshSpaceRotationBlend + HitReactAdditive + DefaultSlot，0 LegIK）；
 * - 创建子 AnimBP、设置 SkeletalMesh MinLOD、批量绑定 PhysicsAsset 物理材质。
 */
UCLASS()
class GAS_API UEnemyOnboardingEditorLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "GAS|Onboarding|Editor")
	static bool AddOrCopySocketToSkeleton(
		USkeleton* Skeleton,
		FName NewSocketName,
		FName SourceSocketOrBoneName,
		FVector ExtraLocationOffset = FVector::ZeroVector,
		FRotator ExtraRotationOffset = FRotator::ZeroRotator
	);

	UFUNCTION(BlueprintCallable, Category = "GAS|Onboarding|Editor")
	static UAnimMontage* CreateOrUpdateAnimMontageFromSequence(
		UAnimSequence* Sequence,
		FName SlotName,
		bool bEnableAutoBlendOut,
		const FString& DestAssetPath,
		bool bAllowAdditiveInDefaultSlot = false
	);

	UFUNCTION(BlueprintCallable, Category = "GAS|Onboarding|Editor")
	static UBlendSpace* CreateOrUpdateLocomotionBlendSpace2D(
		USkeleton* Skeleton,
		const TArray<FEnemyBS2DSampleSpec>& Samples,
		const FString& DestAssetPath,
		float MaxSpeed = 600.0f
	);

	UFUNCTION(BlueprintCallable, Category = "GAS|Onboarding|Editor")
	static UAnimBlueprint* BuildUnifiedEnemyAnimTemplate(const FString& DestAssetPath);

	UFUNCTION(BlueprintCallable, Category = "GAS|Onboarding|Editor")
	static UAnimBlueprint* CreateChildEnemyAnimBlueprint(
		UAnimBlueprint* TemplateBP,
		USkeleton* TargetSkeleton,
		const FString& DestAssetPath
	);

	UFUNCTION(BlueprintCallable, Category = "GAS|Onboarding|Editor")
	static bool SetSkeletalMeshMinLOD(USkeletalMesh* Mesh, int32 MinLODIndex);

	UFUNCTION(BlueprintCallable, Category = "GAS|Onboarding|Editor")
	static bool BindPhysicalMaterialToPhysicsAsset(UPhysicsAsset* PhysAsset, UPhysicalMaterial* PhysMat);

	/** Phase 1 一键批处理：升级 ABPT_Enemy_Unified（Inertialization）、提速 BlendSpace 插值、配置 Wraith AutoFire 回退、生成 ToiletBot 统一动画体系并保存 */
	UFUNCTION(BlueprintCallable, Category = "GAS|Onboarding|Editor")
	static bool ApplyPhase1AnimAndToiletBotUpgrade();
};
