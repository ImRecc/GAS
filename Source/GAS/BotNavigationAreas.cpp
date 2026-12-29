// Copyright Epic Games, Inc. All Rights Reserved.

#include "BotNavigationAreas.h"

UNavArea_JumpUp::UNavArea_JumpUp(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	DefaultCost = 1.0f;
	FixedAreaEnteringCost = 600.0f;
	DrawColor = FColor(255, 165, 0);
}

UNavArea_DropDown::UNavArea_DropDown(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	DefaultCost = 1.0f;
	FixedAreaEnteringCost = 150.0f;
	DrawColor = FColor(60, 220, 255);
}

UNavArea_GapLeap::UNavArea_GapLeap(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	DefaultCost = 1.0f;
	FixedAreaEnteringCost = 450.0f;
	DrawColor = FColor(255, 220, 60);
}

UNavArea_PreferredPath::UNavArea_PreferredPath(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// UE 5.8 NavigationQueryFilter.cpp 对 TravelCost 硬钳位 >= 1.0，此处保持合法基准 1.0，分流主要靠 JumpUp/GapLeap 进入代价
	DefaultCost = 1.0f;
	FixedAreaEnteringCost = 0.0f;
	DrawColor = FColor(60, 235, 110);
}

UNavArea_LinkCooldown::UNavArea_LinkCooldown(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	DefaultCost = 1.0f;
	FixedAreaEnteringCost = 2200.0f;
	DrawColor = FColor(255, 65, 65);
}

UNavFilter_AgileLeaper::UNavFilter_AgileLeaper(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	AddEnteringCostOverride(UNavArea_JumpUp::StaticClass(), 200.0f);
	AddEnteringCostOverride(UNavArea_GapLeap::StaticClass(), 200.0f);
	AddEnteringCostOverride(UNavArea_DropDown::StaticClass(), 100.0f);
}

UNavFilter_TacticalRanged::UNavFilter_TacticalRanged(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	AddEnteringCostOverride(UNavArea_JumpUp::StaticClass(), 800.0f);
	AddEnteringCostOverride(UNavArea_GapLeap::StaticClass(), 600.0f);
}

UNavFilter_SniperPerch::UNavFilter_SniperPerch(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	AddEnteringCostOverride(UNavArea_JumpUp::StaticClass(), 300.0f);
	AddEnteringCostOverride(UNavArea_DropDown::StaticClass(), 900.0f);
	AddEnteringCostOverride(UNavArea_GapLeap::StaticClass(), 550.0f);
}

UNavFilter_HeavyGround::UNavFilter_HeavyGround(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	AddExcludedArea(UNavArea_JumpUp::StaticClass());
	AddExcludedArea(UNavArea_GapLeap::StaticClass());
	AddEnteringCostOverride(UNavArea_DropDown::StaticClass(), 400.0f);
}
