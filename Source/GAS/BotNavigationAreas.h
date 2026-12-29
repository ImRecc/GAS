// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "NavAreas/NavArea.h"
#include "NavFilters/NavigationQueryFilter.h"
#include "BotNavigationAreas.generated.h"

/**
 * 向上跳帮导航区域（单向低->高 SmartNavLink 默认代价）
 */
UCLASS(Blueprintable)
class GAS_API UNavArea_JumpUp : public UNavArea
{
	GENERATED_BODY()

public:
	UNavArea_JumpUp(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};

/**
 * 高台下跃导航区域（单向高->低 SmartNavLink 默认代价）
 */
UCLASS(Blueprintable)
class GAS_API UNavArea_DropDown : public UNavArea
{
	GENERATED_BODY()

public:
	UNavArea_DropDown(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};

/**
 * 跨断口飞跃导航区域（双向平层断口 SmartNavLink 默认代价）
 */
UCLASS(Blueprintable)
class GAS_API UNavArea_GapLeap : public UNavArea
{
	GENERATED_BODY()

public:
	UNavArea_GapLeap(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};

/**
 * 优先通行主路/高架斜坡区域（供关卡 NavModifierVolume 挂载）
 */
UCLASS(Blueprintable)
class GAS_API UNavArea_PreferredPath : public UNavArea
{
	GENERATED_BODY()

public:
	UNavArea_PreferredPath(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};

/**
 * 链路占用冷却高代价区域（2.0s 冷却期间挂入 DisabledAreaClass，促使后排分流改道斜坡，同时保持独木桥不断路）
 */
UCLASS(Blueprintable)
class GAS_API UNavArea_LinkCooldown : public UNavArea
{
	GENERATED_BODY()

public:
	UNavArea_LinkCooldown(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};

/**
 * 敏捷跳帮型过滤器（小蜘蛛 / 精英先锋 Murdock）：偏爱直接上跳与跨断口切入
 */
UCLASS(Blueprintable)
class GAS_API UNavFilter_AgileLeaper : public UNavigationQueryFilter
{
	GENERATED_BODY()

public:
	UNavFilter_AgileLeaper(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};

/**
 * 战术远程型过滤器（远程枪兵）：提高上跳代价，偏好沿高架斜坡/主通道绕路压制
 */
UCLASS(Blueprintable)
class GAS_API UNavFilter_TacticalRanged : public UNavigationQueryFilter
{
	GENERATED_BODY()

public:
	UNavFilter_TacticalRanged(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};

/**
 * 狙击制高点过滤器（Wraith）：愿意上抢高台，但避免轻易下跃离开有利地形
 */
UCLASS(Blueprintable)
class GAS_API UNavFilter_SniperPerch : public UNavigationQueryFilter
{
	GENERATED_BODY()

public:
	UNavFilter_SniperPerch(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};

/**
 * 重装地面压进过滤器（GRIM.exe）：禁用上跳与跨断口，沉稳推进主路与斜坡
 */
UCLASS(Blueprintable)
class GAS_API UNavFilter_HeavyGround : public UNavigationQueryFilter
{
	GENERATED_BODY()

public:
	UNavFilter_HeavyGround(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};
