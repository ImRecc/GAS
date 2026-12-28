// Copyright Epic Games, Inc. All Rights Reserved.

#include "AnimNotifyState_SniperGlint.h"

#include "Components/SkeletalMeshComponent.h"
#include "EnemyAnimBase.h"

void UAnimNotifyState_SniperGlint::NotifyBegin(
	USkeletalMeshComponent* MeshComp,
	UAnimSequenceBase* Animation,
	float TotalDuration,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);

	if (!MeshComp)
	{
		return;
	}

	if (AActor* Owner = MeshComp->GetOwner())
	{
		if (UEnemyRigDriverComponent* Rig = Owner->FindComponentByClass<UEnemyRigDriverComponent>())
		{
			const float SafeRamp = FMath::Max(0.10f, TotalDuration > 0.1f ? TotalDuration : RampDurationSec);
			Rig->StartSniperGlint(InitialSizeCm, MaxSizeCm, SafeRamp);
		}
	}
}

void UAnimNotifyState_SniperGlint::NotifyEnd(
	USkeletalMeshComponent* MeshComp,
	UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	if (MeshComp)
	{
		if (AActor* Owner = MeshComp->GetOwner())
		{
			if (UEnemyRigDriverComponent* Rig = Owner->FindComponentByClass<UEnemyRigDriverComponent>())
			{
				Rig->StopSniperGlint();
			}
		}
	}

	Super::NotifyEnd(MeshComp, Animation, EventReference);
}
