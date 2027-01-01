// Copyright Epic Games, Inc. All Rights Reserved.

#include "MusicZoneVolume.h"

#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "GASMusicDirectorSubsystem.h"
#include "GASMusicThemeData.h"
#include "GameFramework/Pawn.h"
#include "HAL/PlatformTime.h"

namespace
{
	constexpr int32 LevelDefaultPriority = 100;

	bool IsLocalOrControlledPlayerPawn(const AActor* Actor)
	{
		const APawn* Pawn = Cast<APawn>(Actor);
		return Pawn && Pawn->IsPlayerControlled();
	}
}

AMusicZoneVolume::AMusicZoneVolume()
{
	// 仅在 0.3s 进出边缘防抖窗口内按真实壁钟时间短暂开启 Tick，空闲态零开销
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	PrimaryActorTick.bTickEvenWhenPaused = true;

	ZoneBox = CreateDefaultSubobject<UBoxComponent>(TEXT("ZoneBox"));
	SetRootComponent(ZoneBox);
	ZoneBox->InitBoxExtent(FVector(300.0f, 300.0f, 200.0f));
	ZoneBox->SetCollisionProfileName(TEXT("Trigger"));
	ZoneBox->SetHiddenInGame(true);
	ZoneBox->ShapeColor = FColor(95, 205, 255);
}

void AMusicZoneVolume::BeginPlay()
{
	Super::BeginPlay();

	if (!MusicTheme || !GetWorld())
	{
		return;
	}

	if (bIsLevelDefault)
	{
		if (ZoneBox)
		{
			ZoneBox->SetGenerateOverlapEvents(false);
		}
		if (UGASMusicDirectorSubsystem* Director = GetWorld()->GetSubsystem<UGASMusicDirectorSubsystem>())
		{
			Director->PushMusicTheme(this, MusicTheme, LevelDefaultPriority);
			bThemePushed = true;
		}
		return;
	}

	if (ZoneBox)
	{
		ZoneBox->SetGenerateOverlapEvents(true);
		ZoneBox->OnComponentBeginOverlap.AddDynamic(this, &AMusicZoneVolume::HandleZoneBeginOverlap);
		ZoneBox->OnComponentEndOverlap.AddDynamic(this, &AMusicZoneVolume::HandleZoneEndOverlap);

		// 玩家出生点若直接位于区域盒内部，首帧立即压栈而不等待下一次穿边界事件
		if (IsPlayerInsideZone())
		{
			ApplyZoneMembership(true);
		}
	}
}

void AMusicZoneVolume::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	bDebouncePending = false;
	SetActorTickEnabled(false);

	if (bThemePushed && GetWorld())
	{
		if (UGASMusicDirectorSubsystem* Director = GetWorld()->GetSubsystem<UGASMusicDirectorSubsystem>())
		{
			Director->PopMusicTheme(this);
		}
	}
	bThemePushed = false;

	Super::EndPlay(EndPlayReason);
}

void AMusicZoneVolume::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bDebouncePending)
	{
		SetActorTickEnabled(false);
		return;
	}

	if (FPlatformTime::Seconds() >= DebounceExecuteRealTime)
	{
		bDebouncePending = false;
		SetActorTickEnabled(false);
		ApplyZoneMembership(IsPlayerInsideZone());
	}
}

void AMusicZoneVolume::HandleZoneBeginOverlap(
	UPrimitiveComponent* OverlappedComp,
	AActor* OtherActor,
	UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex,
	bool bFromSweep,
	const FHitResult& SweepResult)
{
	if (!bIsLevelDefault && IsLocalOrControlledPlayerPawn(OtherActor))
	{
		ScheduleEdgeDebounce();
	}
}

void AMusicZoneVolume::HandleZoneEndOverlap(
	UPrimitiveComponent* OverlappedComp,
	AActor* OtherActor,
	UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex)
{
	if (!bIsLevelDefault && IsLocalOrControlledPlayerPawn(OtherActor))
	{
		ScheduleEdgeDebounce();
	}
}

bool AMusicZoneVolume::IsPlayerInsideZone() const
{
	if (!ZoneBox)
	{
		return false;
	}

	TArray<AActor*> OverlappingPawns;
	ZoneBox->GetOverlappingActors(OverlappingPawns, APawn::StaticClass());
	for (const AActor* Actor : OverlappingPawns)
	{
		if (IsLocalOrControlledPlayerPawn(Actor))
		{
			return true;
		}
	}
	return false;
}

void AMusicZoneVolume::ScheduleEdgeDebounce()
{
	if (EdgeDebounceSec <= KINDA_SMALL_NUMBER)
	{
		bDebouncePending = false;
		SetActorTickEnabled(false);
		ApplyZoneMembership(IsPlayerInsideZone());
		return;
	}

	// 使用壁钟时间做边缘防抖，避免 0.15x 武器轮盘慢动作将 0.3s 拉长成 2.0s
	bDebouncePending = true;
	DebounceExecuteRealTime = FPlatformTime::Seconds() + static_cast<double>(EdgeDebounceSec);
	SetActorTickEnabled(true);
}

void AMusicZoneVolume::ApplyZoneMembership(const bool bPlayerInside)
{
	if (!MusicTheme || !GetWorld())
	{
		return;
	}

	UGASMusicDirectorSubsystem* Director = GetWorld()->GetSubsystem<UGASMusicDirectorSubsystem>();
	if (!Director)
	{
		return;
	}

	if (bPlayerInside && !bThemePushed)
	{
		Director->PushMusicTheme(this, MusicTheme, Priority);
		bThemePushed = true;
	}
	else if (!bPlayerInside && bThemePushed)
	{
		Director->PopMusicTheme(this);
		bThemePushed = false;
	}
}
