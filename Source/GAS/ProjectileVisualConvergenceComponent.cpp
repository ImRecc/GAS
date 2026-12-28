// Copyright Epic Games, Inc. All Rights Reserved.

#include "ProjectileVisualConvergenceComponent.h"

#include "Components/SceneComponent.h"
#include "Components/ShapeComponent.h"
#include "GameFramework/Actor.h"
#include "NiagaraComponent.h"

UProjectileVisualConvergenceComponent::UProjectileVisualConvergenceComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
}

void UProjectileVisualConvergenceComponent::InitConvergence(FVector MuzzleWorldLocation, float ConvergeDuration)
{
	AActor* Owner = GetOwner();
	USceneComponent* Root = Owner ? Owner->GetRootComponent() : nullptr;
	if (!Root || MuzzleWorldLocation.IsNearlyZero(1.0f))
	{
		return;
	}

	// 若此前仍在收敛中，先还原已记录子组件的基准相对位置
	for (const FTrackedVisualChild& Entry : TrackedChildren)
	{
		if (USceneComponent* Child = Entry.Component.Get())
		{
			Child->SetRelativeLocation(Entry.BaseRelLoc, false, nullptr, ETeleportType::TeleportPhysics);
		}
	}
	TrackedChildren.Reset();

	FVector WorldDelta = MuzzleWorldLocation - Owner->GetActorLocation();
	if (WorldDelta.SizeSquared() < 1.0f)
	{
		return;
	}
	WorldDelta = WorldDelta.GetClampedToMaxSize(220.0f);

	const FVector LocalOffset = Root->GetComponentTransform().InverseTransformVector(WorldDelta);

	for (USceneComponent* Child : Root->GetAttachChildren())
	{
		if (!Child || Child->IsA<UShapeComponent>())
		{
			continue;
		}

		const FString ChildName = Child->GetName();
		if (ChildName.Contains(TEXT("Collision"), ESearchCase::IgnoreCase) ||
			ChildName.Contains(TEXT("Sensor"), ESearchCase::IgnoreCase))
		{
			continue;
		}

		FTrackedVisualChild Entry;
		Entry.Component = Child;
		Entry.BaseRelLoc = Child->GetRelativeLocation();
		Entry.StartRelLoc = Entry.BaseRelLoc + LocalOffset;

		Child->SetRelativeLocation(Entry.StartRelLoc, false, nullptr, ETeleportType::TeleportPhysics);
		if (UNiagaraComponent* NC = Cast<UNiagaraComponent>(Child))
		{
			if (NC->IsActive())
			{
				NC->ResetSystem();
			}
		}

		TrackedChildren.Add(Entry);
	}

	if (TrackedChildren.Num() > 0)
	{
		ElapsedSeconds = 0.0f;
		DurationSeconds = FMath::Max(0.01f, ConvergeDuration);
		bConverging = true;
		SetComponentTickEnabled(true);
	}
}

void UProjectileVisualConvergenceComponent::TickComponent(
	float DeltaTime,
	ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!bConverging)
	{
		SetComponentTickEnabled(false);
		return;
	}

	ElapsedSeconds += DeltaTime;
	const float RawAlpha = FMath::Clamp(ElapsedSeconds / DurationSeconds, 0.0f, 1.0f);
	const float Inv = 1.0f - RawAlpha;
	const float EaseOutAlpha = 1.0f - (Inv * Inv * Inv);

	for (const FTrackedVisualChild& Entry : TrackedChildren)
	{
		if (USceneComponent* Child = Entry.Component.Get())
		{
			const FVector NewRelLoc = (RawAlpha >= 1.0f)
				? Entry.BaseRelLoc
				: FMath::Lerp(Entry.StartRelLoc, Entry.BaseRelLoc, EaseOutAlpha);
			Child->SetRelativeLocation(NewRelLoc, false, nullptr, ETeleportType::TeleportPhysics);
		}
	}

	if (RawAlpha >= 1.0f)
	{
		TrackedChildren.Reset();
		bConverging = false;
		SetComponentTickEnabled(false);
	}
}
