// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MusicZoneVolume.generated.h"

class UBoxComponent;
class UDA_MusicTheme;
class UPrimitiveComponent;

/**
 * 玩家体感职责：关卡内拖放的配乐区域盒，负责在玩家进出特定房间时无缝切歌，或勾选为全图兜底默认音乐。
 * 编辑器调参入口：在关卡中放置 AMusicZoneVolume，在 Details 面板指定 MusicTheme、Priority 与 bIsLevelDefault。
 * 验收方式：PIE 走入/走出区域盒（或直接进图测兜底），控制台输入 gas.music.stack 查看主题栈压栈与弹栈实况。
 */
UCLASS(Blueprintable)
class GAS_API AMusicZoneVolume : public AActor
{
	GENERATED_BODY()

public:
	AMusicZoneVolume();

	virtual void Tick(float DeltaSeconds) override;

	/** 区域盒生效时要压入配乐导演栈的唱片卡带；留空则本盒不会产生切歌效果。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music Zone")
	TObjectPtr<UDA_MusicTheme> MusicTheme = nullptr;

	/** 主题栈仲裁优先级（局部区域默认 200，Boss/事件用 300，全图兜底固定 100）；数值越高越覆盖低优先级音乐。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music Zone", meta = (ClampMin = "0", ClampMax = "1000", UIMin = "100", UIMax = "300"))
	int32 Priority = 200;

	/** 勾选后在 BeginPlay 自动以优先级 100 压栈兜底全图，无需拉满碰撞盒；不勾选则作为区域触发盒进出切换。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Music Zone")
	bool bIsLevelDefault = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, AdvancedDisplay, Category = "Music Zone", meta = (ClampMin = "0.0", ClampMax = "3.0", ForceUnits = "s"))
	float EdgeDebounceSec = 0.3f;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Music Zone", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UBoxComponent> ZoneBox = nullptr;

	UFUNCTION()
	void HandleZoneBeginOverlap(
		UPrimitiveComponent* OverlappedComp,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex,
		bool bFromSweep,
		const FHitResult& SweepResult);

	UFUNCTION()
	void HandleZoneEndOverlap(
		UPrimitiveComponent* OverlappedComp,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex);

	bool IsPlayerInsideZone() const;
	void ScheduleEdgeDebounce();
	void ApplyZoneMembership(bool bPlayerInside);

	bool bThemePushed = false;
	bool bDebouncePending = false;
	double DebounceExecuteRealTime = 0.0;
};
