// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ProjectileVisualConvergenceComponent.generated.h"

class USceneComponent;

/**
 * 弹丸枪口视觉收敛组件 (UProjectileVisualConvergenceComponent)
 *
 * 将弹丸逻辑碰撞根（保持在摄像机轴线上飞行）与视觉子组件（BulletMesh / Niagara / PelletVFX）解耦：
 * - 生成时将视觉子组件相对偏移至武器 muzzlePoint 所在位置；
 * - 在 ConvergeDuration（默认 0.08s）内以三次 EaseOut 平滑收敛归零；
 * - 归零后立即关闭自身 Tick，稳态零 CPU 开销。
 */
UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class GAS_API UProjectileVisualConvergenceComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UProjectileVisualConvergenceComponent();

	UFUNCTION(BlueprintCallable, Category = "FPS|Combat")
	void InitConvergence(FVector MuzzleWorldLocation, float ConvergeDuration = 0.08f);

protected:
	virtual void TickComponent(
		float DeltaTime,
		ELevelTick TickType,
		FActorComponentTickFunction* ThisTickFunction
	) override;

private:
	struct FTrackedVisualChild
	{
		TWeakObjectPtr<USceneComponent> Component;
		FVector BaseRelLoc = FVector::ZeroVector;
		FVector StartRelLoc = FVector::ZeroVector;
	};

	TArray<FTrackedVisualChild> TrackedChildren;
	float ElapsedSeconds = 0.0f;
	float DurationSeconds = 0.08f;
	bool bConverging = false;
};
