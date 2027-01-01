// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GASMusicThemeData.generated.h"

class USoundBase;

/**
 * 单首背景配乐条目，封装原始立体声音频与起播/裁切校准参数。
 */
USTRUCT(BlueprintType)
struct GAS_API FGASMusicTrackItem
{
	GENERATED_BODY()

	/** 外部完整立体声音乐资产（支持 WAV/OGG）；拖入即可参与该情绪段的切播与曲尾接力。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Track")
	TSoftObjectPtr<USoundBase> Sound;

	/** 单曲响度校准倍率；某首歌比曲库其他歌偏响就调小，偏轻就调大。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Track", meta = (ClampMin = "0.0", ClampMax = "2.0", UIMin = "0.0", UIMax = "1.5"))
	float VolumeMultiplier = 1.0f;

	/** 可选手动起播秒数点位（留空则正常从头播放）；填入鼓点或副歌秒数可跳过前奏，进战瞬间提劲。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Track", meta = (ForceUnits = "s"))
	TArray<float> EntryOffsetsSec;

	/** 上方起播点留空时，勾选后在全曲 0%~55% 区间随机切入，缓解长时探索或单曲循环的听觉单调。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Track")
	bool bRandomizeStartIfNoOffsets = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "Track", meta = (ClampMin = "0.0", ClampMax = "30.0", ForceUnits = "s"))
	float TrimEndSec = 0.0f;
};

/**
 * 玩家体感职责：定义一片区域或一场 Boss 战在探索、常规交火与高潮阶段播放的曲库、切换节奏及常驻环境底噪。
 * 编辑器调参入口：在 Content Browser 新建 DataAsset 选择 DA_MusicTheme，拖入配乐与环境音后挂到关卡里的 AMusicZoneVolume。
 * 验收方式：PIE 进入对应区域或开战，控制台输入 gas.music.stack 与 gas.ambience 核对生效主题、曲目、环境音与过渡节奏。
 */
UCLASS(BlueprintType)
class GAS_API UDA_MusicTheme : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** 跑图与脱战探索曲库；留空时平时不播旋律，只保留地图环境风声与底噪。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music|Tracks")
	TArray<FGASMusicTrackItem> ExploreTracks;

	/** 常规交火与遭遇战曲库；放入 2 首以上会自动不重复洗牌并在曲尾无缝交叉接力。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music|Tracks")
	TArray<FGASMusicTrackItem> CombatTracks;

	/** 最终波或 Boss 高潮曲库；留空时自动复用战斗曲库并推满响度与高频质感。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music|Tracks")
	TArray<FGASMusicTrackItem> ClimaxTracks;

	/** 进战瞬间叠加播放的短重音素材；用于掩护切歌起拍并立刻拉起进入战斗的紧张感。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music|Tracks")
	TArray<TSoftObjectPtr<USoundBase>> CombatEnterStingers;

	/** 切歌与情绪过渡的双碟交叉淡变时长；调小切换更干脆凌厉，调大过渡更平滑绵长。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music|Pacing", meta = (ClampMin = "0.05", ClampMax = "12.0", UIMin = "0.2", UIMax = "6.0", ForceUnits = "s"))
	float CrossfadeSec = 2.0f;

	/** 非遭遇战自由交火下，最后一次命中后维持战斗曲的时长；调大不易中途断歌，调小清完零星敌人更快回落。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music|Pacing", meta = (ClampMin = "1.0", ClampMax = "60.0", UIMin = "3.0", UIMax = "25.0", ForceUnits = "s"))
	float CombatDecaySec = 10.0f;

	/** 战斗彻底结束后的留白喘息时长（渐弱静默后再淡入探索曲）；调大更有战后余韵，设为 0 则直接切回探索。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music|Pacing", meta = (ClampMin = "0.0", ClampMax = "30.0", UIMin = "0.0", UIMax = "10.0", ForceUnits = "s"))
	float PostCombatQuietSec = 3.5f;

	/** 整张唱片卡带的总音量倍率；调大音乐更有存在感，调小给枪声和敌方高危预警留出更多混音空间。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music|Pacing", meta = (ClampMin = "0.0", ClampMax = "2.0", UIMin = "0.0", UIMax = "1.5"))
	float ThemeVolumeMultiplier = 0.85f;

	/** 本区域常驻 2D 环境底噪资产（如风声、室内嗡鸣，支持 MetaSound/WAV/OGG）；留空则进入本主题时环境音平滑静音。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ambience")
	TSoftObjectPtr<USoundBase> AmbienceSound;

	/** 常驻环境底噪基础音量倍率（与配乐总音量独立）；调大空间氛围更明显，调小让枪声与配乐更突出。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ambience", meta = (ClampMin = "0.0", ClampMax = "2.0", UIMin = "0.0", UIMax = "1.5"))
	float AmbienceVolumeMultiplier = 0.65f;

	/** 跨区域切换环境底噪时的双碟交叉淡变时长；调大过渡更绵长无痕，调小进出室内外切换更利落。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ambience", meta = (ClampMin = "0.05", ClampMax = "15.0", UIMin = "0.5", UIMax = "8.0", ForceUnits = "s"))
	float AmbienceCrossfadeSec = 3.0f;

	/** 进入交火或高潮阶段时对环境底噪的温和压低倍率；调小战斗期环境更安静，调大至 1.0 则战时完全不压低。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ambience", meta = (ClampMin = "0.0", ClampMax = "1.0", UIMin = "0.2", UIMax = "1.0"))
	float AmbienceCombatVolumeScale = 0.6f;

	/** 收集本主题全部有效软引用路径，供配乐导演异步预加载并强持有防 GC。 */
	void CollectSoftAssetPaths(TArray<FSoftObjectPath>& OutPaths) const;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override;
};
