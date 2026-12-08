// Copyright Epic Games, Inc. All Rights Reserved.

#include "GASPropManagerComponent.h"

void UGASPropManagerComponent::F_InitAmmoInventory()
{
	AmmoInventory.Empty(DefaultAmmoPools.Num());

	for (const TPair<FGameplayTag, FGASAmmoPool>& Pair : DefaultAmmoPools)
	{
		if (!Pair.Key.IsValid())
		{
			continue;
		}

		FGASAmmoPool SanitizedPool;
		SanitizedPool.MaxAmmo = FMath::Max(0, Pair.Value.MaxAmmo);
		SanitizedPool.CurrentAmmo = FMath::Clamp(Pair.Value.CurrentAmmo, 0, SanitizedPool.MaxAmmo);
		AmmoInventory.Add(Pair.Key, SanitizedPool);
	}
}

bool UGASPropManagerComponent::F_GetAmmoPool(FGameplayTag AmmoTag, int32& OutCurrentAmmo, int32& OutMaxAmmo) const
{
	if (AmmoTag.IsValid())
	{
		if (const FGASAmmoPool* Pool = AmmoInventory.Find(AmmoTag))
		{
			OutCurrentAmmo = Pool->CurrentAmmo;
			OutMaxAmmo = Pool->MaxAmmo;
			return true;
		}
	}

	OutCurrentAmmo = 0;
	OutMaxAmmo = 0;
	return false;
}

bool UGASPropManagerComponent::F_HasEnoughAmmo(FGameplayTag AmmoTag, int32 Cost, bool bInfiniteAmmo) const
{
	if (bInfiniteAmmo || Cost <= 0 || !AmmoTag.IsValid())
	{
		return true;
	}

	const FGASAmmoPool* Pool = AmmoInventory.Find(AmmoTag);
	return Pool != nullptr && Pool->CurrentAmmo >= Cost;
}

bool UGASPropManagerComponent::F_TryConsumeAmmo(FGameplayTag AmmoTag, int32 Cost, bool bInfiniteAmmo)
{
	if (bInfiniteAmmo || Cost <= 0 || !AmmoTag.IsValid())
	{
		return true;
	}

	FGASAmmoPool* Pool = AmmoInventory.Find(AmmoTag);
	if (!Pool || Pool->CurrentAmmo < Cost)
	{
		return false;
	}

	Pool->CurrentAmmo -= Cost;
	F_NotifyAmmoUI();
	return true;
}

bool UGASPropManagerComponent::F_TryAddAmmo(FGameplayTag AmmoTag, float RefillPercent, int32 FlatAmount, bool bRefillAll)
{
	FGameplayTag ActiveTag;
	bool bActiveInfinite = false;
	K2_GetActiveWeaponAmmoInfo(ActiveTag, bActiveInfinite);

	auto TryAddToPool = [RefillPercent, FlatAmount](FGASAmmoPool& Pool) -> bool
	{
		if (Pool.MaxAmmo <= 0 || Pool.CurrentAmmo >= Pool.MaxAmmo)
		{
			return false;
		}

		const int32 AddAmount = (RefillPercent > 0.0f)
			? FMath::Max(1, FMath::CeilToInt(static_cast<float>(Pool.MaxAmmo) * RefillPercent))
			: FlatAmount;

		if (AddAmount <= 0)
		{
			return false;
		}

		Pool.CurrentAmmo = FMath::Min(Pool.MaxAmmo, Pool.CurrentAmmo + AddAmount);
		return true;
	};

	if (bRefillAll)
	{
		bool bAnyAdded = false;
		bool bAffectedActive = false;

		for (TPair<FGameplayTag, FGASAmmoPool>& Pair : AmmoInventory)
		{
			if (TryAddToPool(Pair.Value))
			{
				bAnyAdded = true;
				if (!bActiveInfinite && ActiveTag.IsValid() && Pair.Key == ActiveTag)
				{
					bAffectedActive = true;
				}
			}
		}

		if (bAffectedActive)
		{
			F_NotifyAmmoUI();
		}
		return bAnyAdded;
	}

	if (!AmmoTag.IsValid() && bActiveInfinite)
	{
		return false;
	}

	const FGameplayTag TargetTag = AmmoTag.IsValid() ? AmmoTag : ActiveTag;
	if (!TargetTag.IsValid())
	{
		return false;
	}

	FGASAmmoPool* Pool = AmmoInventory.Find(TargetTag);
	if (!Pool || !TryAddToPool(*Pool))
	{
		return false;
	}

	if (!bActiveInfinite && ActiveTag.IsValid() && TargetTag == ActiveTag)
	{
		F_NotifyAmmoUI();
	}

	return true;
}
