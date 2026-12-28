// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "AnimNotifyState_SniperGlint.generated.h"

/**
 * BF4 风格狙击镜面反光（Scope Glint）动画通知状态
 *
 * 放置在 AM_Wraith_ChargeBeam / AM_GRIMexe_ChargeBeam 真正进入稳固抬枪瞄准帧的区间，
 * 确保大灯泡反光绝不在 Idle 阶段抢跑；退出或受击打断自动熄灭。
 */
UCLASS(meta = (DisplayName = "ANS_SniperGlint (BF4 Scope Glint)"))
class GAS_API UAnimNotifyState_SniperGlint : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SniperGlint", meta = (ClampMin = "6.0"))
	float InitialSizeCm = 24.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SniperGlint", meta = (ClampMin = "10.0"))
	float MaxSizeCm = 72.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SniperGlint", meta = (ClampMin = "0.08"))
	float RampDurationSec = 0.70f;

	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
};
