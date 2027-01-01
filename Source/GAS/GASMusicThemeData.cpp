// Copyright Epic Games, Inc. All Rights Reserved.

#include "GASMusicThemeData.h"

#include "Sound/SoundBase.h"

namespace
{
	void AppendTrackSoftPaths(const TArray<FGASMusicTrackItem>& Tracks, TArray<FSoftObjectPath>& OutPaths)
	{
		for (const FGASMusicTrackItem& Item : Tracks)
		{
			if (!Item.Sound.IsNull())
			{
				OutPaths.AddUnique(Item.Sound.ToSoftObjectPath());
			}
		}
	}
}

void UDA_MusicTheme::CollectSoftAssetPaths(TArray<FSoftObjectPath>& OutPaths) const
{
	AppendTrackSoftPaths(ExploreTracks, OutPaths);
	AppendTrackSoftPaths(CombatTracks, OutPaths);
	AppendTrackSoftPaths(ClimaxTracks, OutPaths);

	for (const TSoftObjectPtr<USoundBase>& Stinger : CombatEnterStingers)
	{
		if (!Stinger.IsNull())
		{
			OutPaths.AddUnique(Stinger.ToSoftObjectPath());
		}
	}

	if (!AmbienceSound.IsNull())
	{
		OutPaths.AddUnique(AmbienceSound.ToSoftObjectPath());
	}
}

FPrimaryAssetId UDA_MusicTheme::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(FName(TEXT("MusicTheme")), GetFName());
}
