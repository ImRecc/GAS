#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FloorMistSheet.generated.h"

class USceneComponent;
class UStaticMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;

/**
 * 纯材质贴地流动雾片基类（BP_FloorMistSheet 继承于此）
 * - 零粒子模拟开销，支持单实例直接在 Details 面板调节尺寸、雾色、透明度、DepthFade 与双层滚动速度
 */
UCLASS(Blueprintable)
class GAS_API AFloorMistSheet : public AActor
{
	GENERATED_BODY()

public:
	AFloorMistSheet();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Mist")
	void ApplyVisualSettings();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mist|Geometry", meta = (ClampMin = "50.0", UIMin = "100.0", UIMax = "3000.0"))
	float SheetLengthCm = 700.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mist|Geometry", meta = (ClampMin = "50.0", UIMin = "100.0", UIMax = "3000.0"))
	float SheetWidthCm = 260.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mist|Appearance")
	FLinearColor MistColor = FLinearColor(0.38f, 0.68f, 0.84f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mist|Appearance", meta = (ClampMin = "0.0", ClampMax = "1.0", UIMin = "0.0", UIMax = "0.6"))
	float MistOpacity = 0.22f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mist|Appearance", meta = (ClampMin = "10.0", UIMin = "20.0", UIMax = "500.0"))
	float FadeDistance = 150.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mist|Animation")
	FVector2D ScrollSpeedA = FVector2D(0.045f, 0.015f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mist|Animation")
	FVector2D ScrollSpeedB = FVector2D(-0.028f, 0.022f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mist|Appearance", meta = (ClampMin = "0.1", UIMin = "0.5", UIMax = "10.0"))
	float NoiseScale = 2.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mist|Material")
	TObjectPtr<UMaterialInterface> BaseMaterial = nullptr;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> MistSheetMesh;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> DynamicMaterial;
};
