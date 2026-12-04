// Copyright Epic Games, Inc. All Rights Reserved.

#include "GASFeedbackData.h"

namespace
{
	FString FeedbackSurfaceLabel(const EPhysicalSurface Surface)
	{
		switch (Surface)
		{
		case EPhysicalSurface::SurfaceType_Default: return TEXT("Default");
		case EPhysicalSurface::SurfaceType1:       return TEXT("Concrete");
		case EPhysicalSurface::SurfaceType2:       return TEXT("Metal");
		case EPhysicalSurface::SurfaceType3:       return TEXT("Water");
		case EPhysicalSurface::SurfaceType4:       return TEXT("EnemyArmor");
		default:                                    return FString::Printf(TEXT("Surface_%d"), static_cast<int32>(Surface));
		}
	}

	int32 CountValidSounds(const FGASFeedbackEntry& Entry)
	{
		int32 Count = 0;
		for (const TObjectPtr<USoundBase>& Snd : Entry.SoundVariations)
		{
			if (Snd != nullptr)
			{
				++Count;
			}
		}
		return Count;
	}
}

void UGASFeedbackLibraryData::RefreshRowTitles()
{
	const UEnum* EventEnum = StaticEnum<EGASFeedbackEvent>();

	for (FGASSurfaceFeedbackRow& Row : Rows)
	{
		const FString EventName = EventEnum
			? EventEnum->GetNameStringByValue(static_cast<int64>(Row.EventType))
			: TEXT("Unknown");
		const FString SurfaceName = FeedbackSurfaceLabel(Row.SurfaceType.GetValue());

		const int32 SoundCount = CountValidSounds(Row.Entry);
		const bool bHasVFX = (Row.Entry.VFX != nullptr);

		if (SoundCount > 0 || bHasVFX)
		{
			FString AssetSummary;
			if (SoundCount > 0 && bHasVFX)
			{
				AssetSummary = FString::Printf(TEXT("%d SFX + VFX"), SoundCount);
			}
			else if (SoundCount > 0)
			{
				AssetSummary = FString::Printf(TEXT("%d SFX"), SoundCount);
			}
			else
			{
				AssetSummary = TEXT("VFX Only");
			}

			const TCHAR* DimTag = Row.Entry.bIs2D ? TEXT(" [2D]") : TEXT("");
			Row.RowTitle = FString::Printf(TEXT("[OK] %s | %s%s (%s)"), *EventName, *SurfaceName, DimTag, *AssetSummary);
		}
		else
		{
			const FString HintSuffix = Row.PendingHint.IsEmpty()
				? TEXT("(Empty)")
				: FString::Printf(TEXT("- %s"), *Row.PendingHint);
			Row.RowTitle = FString::Printf(TEXT("[STUB] %s | %s %s"), *EventName, *SurfaceName, *HintSuffix);
		}
	}
}

void UGASFeedbackLibraryData::PostLoad()
{
	Super::PostLoad();
	RefreshRowTitles();
}

#if WITH_EDITOR
void UGASFeedbackLibraryData::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	RefreshRowTitles();
}

void UGASFeedbackLibraryData::PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedEvent)
{
	Super::PostEditChangeChainProperty(PropertyChangedEvent);
	RefreshRowTitles();
}
#endif
