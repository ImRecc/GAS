// Copyright Epic Games, Inc. All Rights Reserved.

#include "TacticalPrefabBase.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace TacticalPrefabInternal
{
	static UInstancedStaticMeshComponent* MakeISM(AActor* Owner, USceneComponent* Parent, const TCHAR* Name, bool bSolid)
	{
		UInstancedStaticMeshComponent* ISM = Owner->CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
		ISM->SetMobility(EComponentMobility::Movable);
		ISM->SetupAttachment(Parent);
		if (bSolid)
		{
			ISM->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
			ISM->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			ISM->SetCanEverAffectNavigation(true);
		}
		else
		{
			ISM->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
			ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			ISM->SetGenerateOverlapEvents(false);
			ISM->SetCastShadow(false);
			ISM->SetCanEverAffectNavigation(false);
		}
		return ISM;
	}

	static UMaterialInterface* LoadMatFallback(UMaterialInterface* OverrideMat, const TCHAR* PrimaryPath, const TCHAR* FallbackPath = nullptr)
	{
		if (OverrideMat)
		{
			return OverrideMat;
		}
		if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, PrimaryPath))
		{
			return Mat;
		}
		if (FallbackPath)
		{
			return LoadObject<UMaterialInterface>(nullptr, FallbackPath);
		}
		return nullptr;
	}
}

ATacticalPrefabBase::ATacticalPrefabBase()
{
	PrimaryActorTick.bCanEverTick = false;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	SetRootComponent(Root);

	GeometryRoot = CreateDefaultSubobject<USceneComponent>(TEXT("GeometryRoot"));
	GeometryRoot->SetMobility(EComponentMobility::Movable);
	GeometryRoot->SetupAttachment(Root);

	EditorLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("EditorLabel"));
	EditorLabel->SetMobility(EComponentMobility::Movable);
	EditorLabel->SetupAttachment(GeometryRoot);
	EditorLabel->SetHorizontalAlignment(EHTA_Center);
	EditorLabel->SetVerticalAlignment(EVRTA_TextCenter);
	EditorLabel->SetWorldSize(28.0f);
	EditorLabel->SetTextRenderColor(FColor(140, 245, 255));
	EditorLabel->SetHiddenInGame(true);
	EditorLabel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	EditorLabel->SetCastShadow(false);

	ISM_FloorRoof     = TacticalPrefabInternal::MakeISM(this, GeometryRoot, TEXT("ISM_FloorRoof"), true);
	ISM_WallStructure = TacticalPrefabInternal::MakeISM(this, GeometryRoot, TEXT("ISM_WallStructure"), true);
	ISM_CoverCrate    = TacticalPrefabInternal::MakeISM(this, GeometryRoot, TEXT("ISM_CoverCrate"), true);
	ISM_MetalTrim     = TacticalPrefabInternal::MakeISM(this, GeometryRoot, TEXT("ISM_MetalTrim"), true);
	ISM_RampSlope     = TacticalPrefabInternal::MakeISM(this, GeometryRoot, TEXT("ISM_RampSlope"), true);
	ISM_GuideNoCol    = TacticalPrefabInternal::MakeISM(this, GeometryRoot, TEXT("ISM_GuideNoCol"), false);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded())
	{
		UStaticMesh* Cube = CubeFinder.Object;
		ISM_FloorRoof->SetStaticMesh(Cube);
		ISM_WallStructure->SetStaticMesh(Cube);
		ISM_CoverCrate->SetStaticMesh(Cube);
		ISM_MetalTrim->SetStaticMesh(Cube);
		ISM_RampSlope->SetStaticMesh(Cube);
		ISM_GuideNoCol->SetStaticMesh(Cube);
	}
}

void ATacticalPrefabBase::UpdateCrateMeshMetrics()
{
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* TargetCrateMesh = CustomCrateMesh ? CustomCrateMesh.Get() : Cube;

	if (ISM_CoverCrate && TargetCrateMesh && ISM_CoverCrate->GetStaticMesh() != TargetCrateMesh)
	{
		ISM_CoverCrate->SetStaticMesh(TargetCrateMesh);
	}

	if (TargetCrateMesh)
	{
		const FBox Bounds = TargetCrateMesh->GetBoundingBox();
		const FVector Sz = Bounds.GetSize();
		CustomCrateBoxSize = FVector(
			FMath::Max(1.0f, Sz.X),
			FMath::Max(1.0f, Sz.Y),
			FMath::Max(1.0f, Sz.Z)
		);
		CustomCrateBoxCenter = Bounds.GetCenter();
	}
	else
	{
		CustomCrateBoxSize = FVector(100.0f, 100.0f, 100.0f);
		CustomCrateBoxCenter = FVector::ZeroVector;
	}
}

void ATacticalPrefabBase::SyncMeshesAndMaterials()
{
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	auto EnsureCube = [Cube](UInstancedStaticMeshComponent* ISM)
	{
		if (ISM && Cube && !ISM->GetStaticMesh())
		{
			ISM->SetStaticMesh(Cube);
		}
	};
	EnsureCube(ISM_FloorRoof);
	EnsureCube(ISM_WallStructure);
	EnsureCube(ISM_MetalTrim);
	EnsureCube(ISM_RampSlope);
	EnsureCube(ISM_GuideNoCol);

	UpdateCrateMeshMetrics();

	const TCHAR* WhiteFloor  = TEXT("/Game/bps/levelMap/MetricKit/Materials/MI_Kit_FloorGrey_50.MI_Kit_FloorGrey_50");
	const TCHAR* WhiteWall   = TEXT("/Game/bps/levelMap/MetricKit/Materials/MI_Kit_Purple_340.MI_Kit_Purple_340");
	const TCHAR* WhiteCrate  = (PrefabType == ETacticalPrefabType::Crate_Step40)
		? TEXT("/Game/bps/levelMap/MetricKit/Materials/MI_Kit_Green_95.MI_Kit_Green_95")
		: TEXT("/Game/bps/levelMap/MetricKit/Materials/MI_Kit_Yellow_120.MI_Kit_Yellow_120");
	const TCHAR* WhiteMetal  = TEXT("/Game/bps/levelMap/MetricKit/Materials/MI_Kit_Blue_195.MI_Kit_Blue_195");
	const TCHAR* WhiteRamp   = TEXT("/Game/bps/levelMap/MetricKit/Materials/MI_Kit_Red_Ramp.MI_Kit_Red_Ramp");
	const TCHAR* GuideOrange = TEXT("/Game/bps/levelMap/MetricKit/Materials/MI_Kit_Orange_Dash350.MI_Kit_Orange_Dash350");

	const TCHAR* CyberFloor  = TEXT("/Game/customMaterials/CleanGround/v5/MI_Ground_RoughAsphalt_v5.MI_Ground_RoughAsphalt_v5");
	const TCHAR* CyberWall   = TEXT("/Game/bps/levelMap/Prefabs/Materials/MI_Prefab_CyberConcrete_WA.MI_Prefab_CyberConcrete_WA");
	const TCHAR* CyberCrate  = TEXT("/Game/bps/levelMap/Prefabs/Materials/MI_Prefab_CyberCrate_WA.MI_Prefab_CyberCrate_WA");
	const TCHAR* CyberMetal  = TEXT("/Game/bps/levelMap/Prefabs/Materials/MI_Prefab_CyberMetal_WA.MI_Prefab_CyberMetal_WA");

	const bool bCyber = (VisualTheme == ETacticalVisualTheme::CyberRainPBR);

	if (ISM_FloorRoof)
	{
		ISM_FloorRoof->SetMaterial(0, TacticalPrefabInternal::LoadMatFallback(OverrideFloorRoofMat, bCyber ? CyberFloor : WhiteFloor, WhiteFloor));
	}
	if (ISM_WallStructure)
	{
		ISM_WallStructure->SetMaterial(0, TacticalPrefabInternal::LoadMatFallback(OverrideWallMat, bCyber ? CyberWall : WhiteWall, WhiteWall));
	}
	if (ISM_CoverCrate)
	{
		ISM_CoverCrate->SetMaterial(0, TacticalPrefabInternal::LoadMatFallback(OverrideCoverCrateMat, bCyber ? CyberCrate : WhiteCrate, WhiteCrate));
	}
	if (ISM_MetalTrim)
	{
		ISM_MetalTrim->SetMaterial(0, TacticalPrefabInternal::LoadMatFallback(OverrideMetalTrimMat, bCyber ? CyberMetal : WhiteMetal, WhiteMetal));
	}
	if (ISM_RampSlope)
	{
		ISM_RampSlope->SetMaterial(0, TacticalPrefabInternal::LoadMatFallback(OverrideMetalTrimMat, bCyber ? CyberFloor : WhiteRamp, WhiteRamp));
	}
	if (ISM_GuideNoCol)
	{
		ISM_GuideNoCol->SetMaterial(0, TacticalPrefabInternal::LoadMatFallback(nullptr, GuideOrange));
	}
}

FVector ATacticalPrefabBase::GetEffectiveSize() const
{
	const FVector S = GetActorScale3D();
	return FVector(
		FMath::Max(40.0f, PrefabSizeCm.X * FMath::Max(0.1f, FMath::Abs(S.X))),
		FMath::Max(40.0f, PrefabSizeCm.Y * FMath::Max(0.1f, FMath::Abs(S.Y))),
		FMath::Max(20.0f, PrefabSizeCm.Z * FMath::Max(0.1f, FMath::Abs(S.Z)))
	);
}

void ATacticalPrefabBase::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	// 抵消 R 键缩放产生的 Actor Scale，转为离散像素/厘米构建，保持墙厚与箱子尺规不变形
	const FVector RawScale = GetActorScale3D();
	const FVector SafeScale(
		FMath::Abs(RawScale.X) > 0.01f ? RawScale.X : 1.0f,
		FMath::Abs(RawScale.Y) > 0.01f ? RawScale.Y : 1.0f,
		FMath::Abs(RawScale.Z) > 0.01f ? RawScale.Z : 1.0f
	);
	if (GeometryRoot)
	{
		GeometryRoot->SetRelativeScale3D(FVector(1.0f / SafeScale.X, 1.0f / SafeScale.Y, 1.0f / SafeScale.Z));
	}

	SyncMeshesAndMaterials();

	const FVector EffSize = GetEffectiveSize();
	GeneratedBlocks.Empty();
	FRandomStream Rng(RandomSeed);

	switch (PrefabType)
	{
	case ETacticalPrefabType::SkylightRoom:   BuildSkylightRoom(EffSize, Rng); break;
	case ETacticalPrefabType::CollapsedRuin:  BuildCollapsedRuin(EffSize, Rng); break;
	case ETacticalPrefabType::AntiCampSpire:  BuildAntiCampSpire(EffSize, Rng); break;
	case ETacticalPrefabType::CantileverPad:  BuildCantileverPad(EffSize, Rng); break;
	case ETacticalPrefabType::LCover90:       BuildLCover90(EffSize); break;
	case ETacticalPrefabType::Crate_Step40:   BuildCrateStep40(EffSize); break;
	case ETacticalPrefabType::Crate_Vault110: BuildCrateVault110(EffSize); break;
	case ETacticalPrefabType::Crate_Cluster:  BuildCrateCluster(EffSize, Rng); break;
	}

	FlushAllISMs();

	if (EditorLabel)
	{
		EditorLabel->SetVisibility(bShowEditorLabel);
		EditorLabel->SetRelativeLocation(FVector(0.0f, 0.0f, EffSize.Z + 55.0f));
		EditorLabel->SetText(FText::FromString(BuildLabelText(EffSize)));
	}
}

#if WITH_EDITOR
void ATacticalPrefabBase::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	const FName PropName = PropertyChangedEvent.Property ? PropertyChangedEvent.Property->GetFName() : NAME_None;
	if (PropName == GET_MEMBER_NAME_CHECKED(ATacticalPrefabBase, SizeCornerHandle))
	{
		PrefabSizeCm.X = FMath::Max(60.0f, FMath::Abs(SizeCornerHandle.X) * 2.0f);
		PrefabSizeCm.Y = FMath::Max(60.0f, FMath::Abs(SizeCornerHandle.Y) * 2.0f);
		PrefabSizeCm.Z = FMath::Max(25.0f, SizeCornerHandle.Z);
		SizeCornerHandle = FVector(PrefabSizeCm.X * 0.5f, PrefabSizeCm.Y * 0.5f, PrefabSizeCm.Z);
	}
	else if (PropName == GET_MEMBER_NAME_CHECKED(ATacticalPrefabBase, PrefabSizeCm))
	{
		SizeCornerHandle = FVector(PrefabSizeCm.X * 0.5f, PrefabSizeCm.Y * 0.5f, PrefabSizeCm.Z);
	}

	Super::PostEditChangeProperty(PropertyChangedEvent);
	if (!HasAnyFlags(RF_ClassDefaultObject) && GetWorld())
	{
		RebuildPrefab();
	}
}
#endif

void ATacticalPrefabBase::RebuildPrefab()
{
	if (HasAnyFlags(RF_ClassDefaultObject) || !GetWorld())
	{
		return;
	}
	RerunConstructionScripts();
	MarkComponentsRenderStateDirty();
}

void ATacticalPrefabBase::ToggleVisualTheme()
{
	VisualTheme = (VisualTheme == ETacticalVisualTheme::MetricWhitebox)
		? ETacticalVisualTheme::CyberRainPBR
		: ETacticalVisualTheme::MetricWhitebox;
	RebuildPrefab();
}

int32 ATacticalPrefabBase::GetTotalInstanceCount() const
{
	int32 Total = 0;
	auto CountISM = [&Total](const UInstancedStaticMeshComponent* ISM)
	{
		if (ISM)
		{
			Total += ISM->GetInstanceCount();
		}
	};
	CountISM(ISM_FloorRoof);
	CountISM(ISM_WallStructure);
	CountISM(ISM_CoverCrate);
	CountISM(ISM_MetalTrim);
	CountISM(ISM_RampSlope);
	CountISM(ISM_GuideNoCol);
	return Total;
}

void ATacticalPrefabBase::AddBlock(EPrefabSlot Slot, const FVector& CenterXYZ, const FVector& SizeXYZ, float YawDeg, float PitchDeg, float RollDeg)
{
	if (SizeXYZ.X < 2.0f || SizeXYZ.Y < 2.0f || SizeXYZ.Z < 2.0f)
	{
		return;
	}

	const FRotator Rot(PitchDeg, YawDeg, RollDeg);
	FVector Scale = SizeXYZ / 100.0f;
	FVector Loc = CenterXYZ;

	// 若用户为箱子/掩体槽位指定了外部高精度 3D 模型，按真实包围盒归一化缩放并对齐中心
	if (Slot == EPrefabSlot::CoverCrate && CustomCrateMesh)
	{
		Scale = FVector(
			SizeXYZ.X / CustomCrateBoxSize.X,
			SizeXYZ.Y / CustomCrateBoxSize.Y,
			SizeXYZ.Z / CustomCrateBoxSize.Z
		);
		Loc -= Rot.RotateVector(CustomCrateBoxCenter * Scale);
	}

	FPrefabBlock Block;
	Block.Slot = Slot;
	Block.LocalTransform = FTransform(Rot, Loc, Scale);
	GeneratedBlocks.Add(MoveTemp(Block));
}

void ATacticalPrefabBase::AddWallWithOpening(
	const FVector& MidBottom,
	float WallLen,
	float WallHeight,
	float Thick,
	float YawDeg,
	float OpenWidth,
	float OpenBottomZ,
	float OpenHeight,
	EPrefabSlot Slot)
{
	if (WallLen < 40.0f || WallHeight < 40.0f)
	{
		return;
	}

	const FVector Axis = FRotator(0.0f, YawDeg, 0.0f).Vector();
	if (OpenWidth <= 20.0f || OpenHeight <= 20.0f || WallLen <= OpenWidth + 90.0f)
	{
		AddBlock(Slot, MidBottom + FVector(0, 0, WallHeight * 0.5f), FVector(WallLen, Thick, WallHeight), YawDeg);
		return;
	}

	const float SideLen = (WallLen - OpenWidth) * 0.5f;
	const float Offset = (OpenWidth + SideLen) * 0.5f;
	AddBlock(Slot, MidBottom - Axis * Offset + FVector(0, 0, WallHeight * 0.5f), FVector(SideLen, Thick, WallHeight), YawDeg);
	AddBlock(Slot, MidBottom + Axis * Offset + FVector(0, 0, WallHeight * 0.5f), FVector(SideLen, Thick, WallHeight), YawDeg);

	// 下槛（如有）
	if (OpenBottomZ > 8.0f)
	{
		AddBlock(Slot, MidBottom + FVector(0, 0, OpenBottomZ * 0.5f), FVector(OpenWidth, Thick, OpenBottomZ), YawDeg);
	}
	// 上楣（保证净高 OpenHeight）
	const float LintelBottom = OpenBottomZ + OpenHeight;
	const float LintelH = WallHeight - LintelBottom;
	if (LintelH > 8.0f)
	{
		AddBlock(Slot, MidBottom + FVector(0, 0, LintelBottom + LintelH * 0.5f), FVector(OpenWidth, Thick, LintelH), YawDeg);
	}
}

void ATacticalPrefabBase::FlushAllISMs()
{
	TArray<FTransform> Buckets[static_cast<int32>(EPrefabSlot::Count)];
	for (const FPrefabBlock& B : GeneratedBlocks)
	{
		const int32 Idx = static_cast<int32>(B.Slot);
		if (Idx >= 0 && Idx < static_cast<int32>(EPrefabSlot::Count))
		{
			Buckets[Idx].Add(B.LocalTransform);
		}
	}

	auto FlushOne = [](UInstancedStaticMeshComponent* ISM, const TArray<FTransform>& Xforms)
	{
		if (!ISM) return;
		ISM->ClearInstances();
		if (Xforms.Num() > 0)
		{
			ISM->AddInstances(Xforms, false);
		}
	};

	FlushOne(ISM_FloorRoof,     Buckets[static_cast<int32>(EPrefabSlot::FloorRoof)]);
	FlushOne(ISM_WallStructure, Buckets[static_cast<int32>(EPrefabSlot::WallStructure)]);
	FlushOne(ISM_CoverCrate,    Buckets[static_cast<int32>(EPrefabSlot::CoverCrate)]);
	FlushOne(ISM_MetalTrim,     Buckets[static_cast<int32>(EPrefabSlot::MetalTrim)]);
	FlushOne(ISM_RampSlope,     Buckets[static_cast<int32>(EPrefabSlot::RampSlope)]);
	FlushOne(ISM_GuideNoCol,    Buckets[static_cast<int32>(EPrefabSlot::GuideNoCol)]);
}

FString ATacticalPrefabBase::BuildLabelText(const FVector& EffSize) const
{
	const TCHAR* ThemeTag = (VisualTheme == ETacticalVisualTheme::CyberRainPBR) ? TEXT("PBR") : TEXT("Whitebox");
	switch (PrefabType)
	{
	case ETacticalPrefabType::SkylightRoom:   return FString::Printf(TEXT("SkylightRoom %dx%d [%s]"), FMath::RoundToInt(EffSize.X), FMath::RoundToInt(EffSize.Y), ThemeTag);
	case ETacticalPrefabType::CollapsedRuin:  return FString::Printf(TEXT("CollapsedRuin %dx%d [%s]"), FMath::RoundToInt(EffSize.X), FMath::RoundToInt(EffSize.Y), ThemeTag);
	case ETacticalPrefabType::AntiCampSpire:  return FString::Printf(TEXT("AntiCampSpire H%d [%s]"), FMath::RoundToInt(EffSize.Z), ThemeTag);
	case ETacticalPrefabType::CantileverPad:  return FString::Printf(TEXT("CantileverPad %dx%d [%s]"), FMath::RoundToInt(EffSize.X), FMath::RoundToInt(EffSize.Y), ThemeTag);
	case ETacticalPrefabType::LCover90:       return FString::Printf(TEXT("LCover90 H%d [%s]"), FMath::RoundToInt(EffSize.Z), ThemeTag);
	case ETacticalPrefabType::Crate_Step40:   return FString::Printf(TEXT("Crate Step %.0fcm [%s]"), CrateStepHeightCm, ThemeTag);
	case ETacticalPrefabType::Crate_Vault110: return FString::Printf(TEXT("Crate Vault %.0fcm [%s]"), CrateUnitHeightCm, ThemeTag);
	case ETacticalPrefabType::Crate_Cluster:  return FString::Printf(TEXT("CrateCluster [%s]"), ThemeTag);
	default: return TEXT("TacticalPrefab");
	}
}

// =============================================================================
// 1. 天井小黑屋 (BP_Mod_SkylightRoom)
// =============================================================================
void ATacticalPrefabBase::BuildSkylightRoom(const FVector& EffSize, FRandomStream& Rng)
{
	const float SX = FMath::Max(420.0f, EffSize.X);
	const float SY = FMath::Max(420.0f, EffSize.Y);
	const float TopZ = FMath::Max(290.0f, EffSize.Z);
	const float RoofThick = 40.0f;
	const float WallH = TopZ - RoofThick;
	const float WallThick = 34.0f;
	const float HX = SX * 0.5f;
	const float HY = SY * 0.5f;

	if (bAddGroundFloorSlab)
	{
		AddBlock(EPrefabSlot::FloorRoof, FVector(0, 0, -25.0f), FVector(SX + 60.0f, SY + 60.0f, 50.0f));
	}

	// 四角钢柱定尺度感
	for (int32 ix = -1; ix <= 1; ix += 2)
	{
		for (int32 iy = -1; iy <= 1; iy += 2)
		{
			AddBlock(EPrefabSlot::MetalTrim, FVector(ix * (HX - 24.0f), iy * (HY - 24.0f), WallH * 0.5f), FVector(52.0f, 52.0f, WallH));
		}
	}

	// 屋顶板（带 240x240 空降/跳出天窗洞）
	const float RoofMidZ = TopZ - RoofThick * 0.5f;
	const float HoleX = bEnableRoofSkylight ? FMath::Clamp(SX * 0.36f, 180.0f, 250.0f) : 0.0f;
	const float HoleY = bEnableRoofSkylight ? FMath::Clamp(SY * 0.36f, 180.0f, 250.0f) : 0.0f;
	if (bEnableRoofSkylight && SX >= 520.0f && SY >= 520.0f)
	{
		const float SideX = (SX - HoleX) * 0.5f;
		const float SideY = (SY - HoleY) * 0.5f;
		AddBlock(EPrefabSlot::FloorRoof, FVector(-(HoleX + SideX) * 0.5f, 0, RoofMidZ), FVector(SideX, SY, RoofThick));
		AddBlock(EPrefabSlot::FloorRoof, FVector( (HoleX + SideX) * 0.5f, 0, RoofMidZ), FVector(SideX, SY, RoofThick));
		AddBlock(EPrefabSlot::FloorRoof, FVector(0, -(HoleY + SideY) * 0.5f, RoofMidZ), FVector(HoleX, SideY, RoofThick));
		AddBlock(EPrefabSlot::FloorRoof, FVector(0,  (HoleY + SideY) * 0.5f, RoofMidZ), FVector(HoleX, SideY, RoofThick));
		// 天窗金属框边
		AddBlock(EPrefabSlot::MetalTrim, FVector(0, -HoleY * 0.5f - 8.0f, TopZ + 8.0f), FVector(HoleX + 32.0f, 16.0f, 16.0f));
		AddBlock(EPrefabSlot::MetalTrim, FVector(0,  HoleY * 0.5f + 8.0f, TopZ + 8.0f), FVector(HoleX + 32.0f, 16.0f, 16.0f));
	}
	else
	{
		AddBlock(EPrefabSlot::FloorRoof, FVector(0, 0, RoofMidZ), FVector(SX, SY, RoofThick));
	}

	// 四面墙开洞策略（门洞净高固定 = WallH >= 250cm 绝不卡 238cm 精英怪；实墙支持滑铲狗洞）
	const float DoorW = FMath::Min(230.0f, FMath::Min(SX, SY) * 0.42f);
	const float VentW = FMath::Min(220.0f, FMath::Min(SX, SY) * 0.38f);
	const bool bFrontDoor = true;
	const bool bBackDoor  = (DoorLayout == EPrefabDoorLayout::ThroughTunnel || DoorLayout == EPrefabDoorLayout::AllFourOpen);
	const bool bLeftDoor  = (DoorLayout == EPrefabDoorLayout::CornerTwoDoors || DoorLayout == EPrefabDoorLayout::AllFourOpen);
	const bool bRightDoor = (DoorLayout == EPrefabDoorLayout::AllFourOpen);

	AddWallWithOpening(FVector(-HX + WallThick * 0.5f, 0, 0), SY - 80.0f, WallH, WallThick, 90.0f,
		bFrontDoor ? DoorW : 0.0f, 0.0f, WallH, EPrefabSlot::WallStructure);
	AddWallWithOpening(FVector( HX - WallThick * 0.5f, 0, 0), SY - 80.0f, WallH, WallThick, 90.0f,
		bBackDoor ? DoorW : (bEnableSlideVent ? VentW : 0.0f), 0.0f, bBackDoor ? WallH : 130.0f, EPrefabSlot::WallStructure);
	AddWallWithOpening(FVector(0, -HY + WallThick * 0.5f, 0), SX - 80.0f, WallH, WallThick, 0.0f,
		bLeftDoor ? DoorW : (bEnableSlideVent ? VentW : 0.0f), 0.0f, bLeftDoor ? WallH : 130.0f, EPrefabSlot::WallStructure);
	AddWallWithOpening(FVector(0,  HY - WallThick * 0.5f, 0), SX - 80.0f, WallH, WallThick, 0.0f,
		bRightDoor ? DoorW : (bEnableSlideVent ? VentW : 0.0f), 0.0f, bRightDoor ? WallH : 130.0f, EPrefabSlot::WallStructure);

	// 室内外小战术细节：内角 110cm 垫脚翻越箱方便从天井跳出；屋顶两个矮垛口
	if (bIncludeInteriorStepCrate)
	{
		AddBlock(EPrefabSlot::CoverCrate, FVector(HX * 0.34f, HY * 0.34f, CrateUnitHeightCm * 0.5f),
			FVector(120.0f, 120.0f, CrateUnitHeightCm), Rng.FRandRange(-8.0f, 8.0f));
	}
	AddBlock(EPrefabSlot::CoverCrate, FVector(-HX + 90.0f, 0.0f, TopZ + 55.0f), FVector(32.0f, FMath::Min(210.0f, SY * 0.36f), 110.0f));
	AddBlock(EPrefabSlot::CoverCrate, FVector( HX - 90.0f, 0.0f, TopZ + 55.0f), FVector(32.0f, FMath::Min(210.0f, SY * 0.36f), 110.0f));
}

// =============================================================================
// 2. 破败塌房 (BP_Mod_CollapsedRuin)
// =============================================================================
void ATacticalPrefabBase::BuildCollapsedRuin(const FVector& EffSize, FRandomStream& Rng)
{
	const float SX = FMath::Max(550.0f, EffSize.X);
	const float SY = FMath::Max(500.0f, EffSize.Y);
	const float TopZ = FMath::Max(260.0f, EffSize.Z);
	const float SlabThick = 42.0f;
	const float WallH = TopZ - SlabThick;
	const float HX = SX * 0.5f;
	const float HY = SY * 0.5f;

	if (bAddGroundFloorSlab)
	{
		AddBlock(EPrefabSlot::FloorRoof, FVector(0, 0, -25.0f), FVector(SX + 60.0f, SY + 60.0f, 50.0f));
	}

	// 完整角落骨架 (-X, -Y 区域保存完好，+X / +Y 侧呈现坍塌断壁)
	const float IntactX = SX * 0.56f;
	const float IntactY = SY * 0.58f;
	AddBlock(EPrefabSlot::WallStructure, FVector(-HX + 20.0f, -HY + IntactY * 0.5f, WallH * 0.5f), FVector(40.0f, IntactY, WallH));
	AddBlock(EPrefabSlot::WallStructure, FVector(-HX + IntactX * 0.5f, -HY + 20.0f, WallH * 0.5f), FVector(IntactX, 40.0f, WallH));

	// 半完整二层楼板（悬在 -X/-Y 象限上方）+ 露头钢筋条
	const float RoofCX = -HX + IntactX * 0.5f;
	const float RoofCY = -HY + IntactY * 0.5f;
	AddBlock(EPrefabSlot::FloorRoof, FVector(RoofCX, RoofCY, TopZ - SlabThick * 0.5f), FVector(IntactX, IntactY, SlabThick));
	AddBlock(EPrefabSlot::MetalTrim, FVector(RoofCX + IntactX * 0.5f + 22.0f, RoofCY - 40.0f, TopZ - 16.0f), FVector(70.0f, 12.0f, 12.0f), 6.0f);
	AddBlock(EPrefabSlot::MetalTrim, FVector(RoofCX - 30.0f, RoofCY + IntactY * 0.5f + 20.0f, TopZ - 16.0f), FVector(12.0f, 65.0f, 12.0f), -8.0f);

	// 残破半高矮墙（提供半身掩体，留足缺口不卡怪）
	AddBlock(EPrefabSlot::WallStructure, FVector(HX - 22.0f, -HY + 140.0f, 75.0f), FVector(44.0f, 220.0f, 150.0f));
	AddBlock(EPrefabSlot::WallStructure, FVector(HX - 140.0f, HY - 22.0f, 55.0f), FVector(210.0f, 44.0f, 110.0f));
	AddBlock(EPrefabSlot::WallStructure, FVector(-HX + 150.0f, HY - 22.0f, 65.0f), FVector(220.0f, 44.0f, 130.0f));

	// 核心玩法亮点：整块倾斜坍塌的大楼板（从 +X/+Y 空地 Z=0 顺滑爬升到二层完整楼板，~22° 人/怪皆可直接跑上去）
	const FVector2D RampStart(HX - 80.0f, HY * 0.32f);
	const FVector2D RampEnd(RoofCX + IntactX * 0.35f, RoofCY + 30.0f);
	const FVector2D Delta = RampEnd - RampStart;
	const float Horiz = FMath::Max(120.0f, Delta.Size());
	const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X));
	const float Pitch = FMath::RadiansToDegrees(FMath::Atan2(TopZ, Horiz));
	const float SlopeLen = FMath::Sqrt(Horiz * Horiz + TopZ * TopZ) + 25.0f;
	const FVector2D Mid2D = (RampStart + RampEnd) * 0.5f;
	const float MidZ = TopZ * 0.5f - 18.0f * FMath::Cos(FMath::DegreesToRadians(Pitch));
	AddBlock(EPrefabSlot::RampSlope, FVector(Mid2D.X, Mid2D.Y, MidZ), FVector(SlopeLen, FMath::Clamp(SY * 0.36f, 220.0f, 300.0f), 38.0f), Yaw, Pitch, 2.5f);

	// 屋顶残垣掩体 + 内部散落方块掩体
	AddBlock(EPrefabSlot::CoverCrate, FVector(-HX + 90.0f, RoofCY, TopZ + 55.0f), FVector(34.0f, IntactY * 0.55f, 110.0f));
	AddBlock(EPrefabSlot::CoverCrate, FVector(80.0f, -HY + 140.0f, 50.0f), FVector(125.0f, 80.0f, 100.0f), Rng.FRandRange(-18.0f, 18.0f));
}

// =============================================================================
// 3. 防挂机信号尖塔 (BP_Mod_AntiCampSpire)
// =============================================================================
void ATacticalPrefabBase::BuildAntiCampSpire(const FVector& EffSize, FRandomStream& Rng)
{
	(void)Rng;
	const float SX = FMath::Max(280.0f, EffSize.X);
	const float SY = FMath::Max(280.0f, EffSize.Y);
	const float TotalZ = FMath::Max(520.0f, EffSize.Z);
	const float HX = SX * 0.5f;
	const float HY = SY * 0.5f;

	// 底部 4 根钢腿架空至 280cm（地面彻底畅通，绝不卡 238cm 精英怪）
	const float LegH = FMath::Min(280.0f, TotalZ * 0.44f);
	const float LegOffsetX = HX - 34.0f;
	const float LegOffsetY = HY - 34.0f;
	for (int32 ix = -1; ix <= 1; ix += 2)
	{
		for (int32 iy = -1; iy <= 1; iy += 2)
		{
			AddBlock(EPrefabSlot::MetalTrim, FVector(ix * LegOffsetX, iy * LegOffsetY, LegH * 0.5f), FVector(48.0f, 48.0f, LegH));
		}
	}

	// 中段阻挡视线的机房箱体（专治炮塔跨全图直瞄红线）
	const float CabinBaseZ = LegH;
	const float RoofBaseZ = FMath::Max(CabinBaseZ + 140.0f, TotalZ * 0.72f);
	const float CabinH = RoofBaseZ - CabinBaseZ;
	const float CabinW = SX * 0.84f;
	const float CabinD = SY * 0.84f;
	AddBlock(EPrefabSlot::WallStructure, FVector(0, 0, CabinBaseZ + CabinH * 0.5f), FVector(CabinW, CabinD, CabinH));

	// 顶部 52° 大斜角双坡顶（> WalkableFloorAngle 44.7°：玩家跳上去直接滑下来，物理级防高塔挂机！）
	const float RoofPeakH = FMath::Min(155.0f, SX * 0.36f);
	const float PanelSpan = FMath::Sqrt((CabinW * 0.55f) * (CabinW * 0.55f) + RoofPeakH * RoofPeakH);
	const float RoofPitch = 52.0f;
	AddBlock(EPrefabSlot::MetalTrim, FVector(-CabinW * 0.24f, 0, RoofBaseZ + RoofPeakH * 0.42f), FVector(PanelSpan, CabinD + 24.0f, 22.0f), 0.0f, RoofPitch);
	AddBlock(EPrefabSlot::MetalTrim, FVector( CabinW * 0.24f, 0, RoofBaseZ + RoofPeakH * 0.42f), FVector(PanelSpan, CabinD + 24.0f, 22.0f), 0.0f, -RoofPitch);

	// 冲破天际线主天线桅杆 + 警示引导杆
	const float MastH = FMath::Max(90.0f, TotalZ - RoofBaseZ);
	AddBlock(EPrefabSlot::MetalTrim, FVector(0, 0, RoofBaseZ + MastH * 0.5f), FVector(28.0f, 28.0f, MastH));
	AddBlock(EPrefabSlot::GuideNoCol, FVector(0, 0, TotalZ - 18.0f), FVector(44.0f, 44.0f, 36.0f));
}

// =============================================================================
// 4. 外悬式停机坪高台 (BP_Mod_CantileverPad)
// =============================================================================
void ATacticalPrefabBase::BuildCantileverPad(const FVector& EffSize, FRandomStream& Rng)
{
	(void)Rng;
	const float SX = FMath::Max(700.0f, EffSize.X);
	const float SY = FMath::Max(650.0f, EffSize.Y);
	const float TopZ = FMath::Max(160.0f, EffSize.Z);
	const float DeckThick = 46.0f;
	const float HX = SX * 0.5f;
	const float HY = SY * 0.5f;

	// 主停机坪甲板
	AddBlock(EPrefabSlot::FloorRoof, FVector(0, 0, TopZ - DeckThick * 0.5f), FVector(SX, SY, DeckThick));

	// 底部外悬钢构斜撑（强化“悬挑在楼外”的工业剪影）
	const float StrutLen = FMath::Clamp(TopZ * 1.45f, 260.0f, SX * 0.55f);
	AddBlock(EPrefabSlot::MetalTrim, FVector(-HX * 0.25f, -HY * 0.34f, TopZ * 0.48f), FVector(StrutLen, 36.0f, 36.0f), 0.0f, 34.0f);
	AddBlock(EPrefabSlot::MetalTrim, FVector(-HX * 0.25f,  HY * 0.34f, TopZ * 0.48f), FVector(StrutLen, 36.0f, 36.0f), 0.0f, 34.0f);

	// "H" 标志线（无碰撞）
	AddBlock(EPrefabSlot::GuideNoCol, FVector(0, -145.0f, TopZ + 3.0f), FVector(340.0f, 42.0f, 6.0f));
	AddBlock(EPrefabSlot::GuideNoCol, FVector(0,  145.0f, TopZ + 3.0f), FVector(340.0f, 42.0f, 6.0f));
	AddBlock(EPrefabSlot::GuideNoCol, FVector(0,  0.0f,   TopZ + 3.0f), FVector(42.0f, 290.0f, 6.0f));

	// 外沿留护栏垛口，不封死边缘留跑酷跳跃空间
	AddBlock(EPrefabSlot::MetalTrim, FVector(HX - 24.0f, -HY * 0.36f, TopZ + 45.0f), FVector(28.0f, SY * 0.24f, 90.0f));
	AddBlock(EPrefabSlot::MetalTrim, FVector(HX - 24.0f,  HY * 0.36f, TopZ + 45.0f), FVector(28.0f, SY * 0.24f, 90.0f));

	if (bAddCornerCoverOnPad)
	{
		AddBlock(EPrefabSlot::CoverCrate, FVector(HX * 0.38f, -HY * 0.32f, TopZ + CrateUnitHeightCm * 0.5f),
			FVector(120.0f, 120.0f, CrateUnitHeightCm), 18.0f);
		AddBlock(EPrefabSlot::CoverCrate, FVector(HX * 0.36f,  HY * 0.34f, TopZ + CrateStepHeightCm * 0.5f),
			FVector(100.0f, 100.0f, CrateStepHeightCm), -12.0f);
	}

	// 衔接楼梯斜坡（默认放在 StairSide 外接至 Z=0，~21°缓坡让玩家与 Bot 都能顺畅登台）
	const float RampRun = FMath::Clamp(TopZ * 2.35f, 340.0f, 520.0f);
	const float RampW = 240.0f;
	FVector2D EdgePt(-HX, 0.0f);
	FVector2D FootPt(-HX - RampRun, 0.0f);
	if (StairSide == EPrefabSide::BackPosX)
	{
		EdgePt = FVector2D(HX, 0.0f); FootPt = FVector2D(HX + RampRun, 0.0f);
	}
	else if (StairSide == EPrefabSide::LeftNegY)
	{
		EdgePt = FVector2D(0.0f, -HY); FootPt = FVector2D(0.0f, -HY - RampRun);
	}
	else if (StairSide == EPrefabSide::RightPosY)
	{
		EdgePt = FVector2D(0.0f, HY); FootPt = FVector2D(0.0f, HY + RampRun);
	}

	const FVector2D Delta = EdgePt - FootPt;
	const float Horiz = Delta.Size();
	const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X));
	const float Pitch = FMath::RadiansToDegrees(FMath::Atan2(TopZ, Horiz));
	const float SlopeLen = FMath::Sqrt(Horiz * Horiz + TopZ * TopZ) + 28.0f;
	const FVector2D Mid2D = (FootPt + EdgePt) * 0.5f;
	const float MidZ = TopZ * 0.5f - 19.0f * FMath::Cos(FMath::DegreesToRadians(Pitch));
	AddBlock(EPrefabSlot::RampSlope, FVector(Mid2D.X, Mid2D.Y, MidZ), FVector(SlopeLen, RampW, 38.0f), Yaw, Pitch);
}

// =============================================================================
// 5. 90° L型双面转角掩体 (BP_Mod_LCover90)
// =============================================================================
void ATacticalPrefabBase::BuildLCover90(const FVector& EffSize)
{
	const float WingX = FMath::Max(120.0f, EffSize.X);
	const float WingY = FMath::Max(120.0f, EffSize.Y);
	const float H = FMath::Max(80.0f, EffSize.Z);
	const float Thick = 54.0f;

	// X 翼与 Y 翼交汇于 (-WingX*0.5, -WingY*0.5) 转角，无缝贴合且带金属护边顶盖
	const float CornerX = -WingX * 0.5f + Thick * 0.5f;
	const float CornerY = -WingY * 0.5f + Thick * 0.5f;

	AddBlock(EPrefabSlot::CoverCrate, FVector(0.0f, CornerY, H * 0.5f), FVector(WingX, Thick, H));
	AddBlock(EPrefabSlot::CoverCrate, FVector(CornerX, Thick * 0.5f, H * 0.5f), FVector(Thick, WingY - Thick, H));

	// 顶部薄金属护檐，在白盒/PBR下都能清晰辨认转角边缘
	AddBlock(EPrefabSlot::MetalTrim, FVector(0.0f, CornerY, H + 5.0f), FVector(WingX + 6.0f, Thick + 6.0f, 10.0f));
	AddBlock(EPrefabSlot::MetalTrim, FVector(CornerX, Thick * 0.5f, H + 5.0f), FVector(Thick + 6.0f, WingY - Thick + 6.0f, 10.0f));
}

// =============================================================================
// 6 & 7. 单个标准战术箱（40cm 迈步矮箱 & 110cm 单跳翻越箱）
// =============================================================================
void ATacticalPrefabBase::BuildCrateStep40(const FVector& EffSize)
{
	const float SX = FMath::Max(60.0f, EffSize.X);
	const float SY = FMath::Max(60.0f, EffSize.Y);
	const float H  = FMath::Clamp(CrateStepHeightCm, 20.0f, 45.0f);
	if (bAddGroundFloorSlab)
	{
		AddBlock(EPrefabSlot::FloorRoof, FVector(0, 0, -10.0f), FVector(SX + 40.0f, SY + 40.0f, 20.0f));
	}
	AddBlock(EPrefabSlot::CoverCrate, FVector(0, 0, H * 0.5f), FVector(SX, SY, H));
	AddBlock(EPrefabSlot::MetalTrim,  FVector(0, 0, 6.0f),    FVector(SX + 6.0f, SY + 6.0f, 12.0f));
}

void ATacticalPrefabBase::BuildCrateVault110(const FVector& EffSize)
{
	const float SX = FMath::Max(70.0f, EffSize.X);
	const float SY = FMath::Max(70.0f, EffSize.Y);
	const float H  = FMath::Clamp(CrateUnitHeightCm, 75.0f, 135.0f);
	if (bAddGroundFloorSlab)
	{
		AddBlock(EPrefabSlot::FloorRoof, FVector(0, 0, -10.0f), FVector(SX + 40.0f, SY + 40.0f, 20.0f));
	}
	AddBlock(EPrefabSlot::CoverCrate, FVector(0, 0, H * 0.5f), FVector(SX, SY, H));
	AddBlock(EPrefabSlot::MetalTrim,  FVector(0, 0, H * 0.5f), FVector(SX + 5.0f, 16.0f, H - 10.0f));
	AddBlock(EPrefabSlot::MetalTrim,  FVector(0, 0, H * 0.5f), FVector(16.0f, SY + 5.0f, H - 10.0f));
}

// =============================================================================
// 8. 6 种经典巷战战术箱堆阵型 (BP_Mod_CrateCluster)
// =============================================================================
void ATacticalPrefabBase::BuildCrateCluster(const FVector& EffSize, FRandomStream& Rng)
{
	(void)EffSize;
	const float StepH = FMath::Clamp(CrateStepHeightCm, 20.0f, 45.0f);   // 默认 40cm 直接踩上去
	const float UnitH = FMath::Clamp(CrateUnitHeightCm, 75.0f, 135.0f);  // 默认 110cm 单跳/GA_vault
	const float BaseW = 120.0f;
	const float StepW = 100.0f;

	auto Jitter = [this, &Rng]() -> float
	{
		return bNaturalCrateJitter ? Rng.FRandRange(-6.0f, 6.0f) : 0.0f;
	};

	if (bAddGroundFloorSlab)
	{
		AddBlock(EPrefabSlot::FloorRoof, FVector(0, 0, -10.0f), FVector(460.0f, 400.0f, 20.0f));
	}

	switch (CrateFormation)
	{
	case ECrateFormation::DoubleStack_220:
		// 经典双层叠箱（220cm 全身防红线）+ 旁边一个微微错位的 110cm 伴随箱
		AddBlock(EPrefabSlot::CoverCrate, FVector(0, 0, UnitH * 0.5f), FVector(BaseW, BaseW, UnitH), 0.0f);
		AddBlock(EPrefabSlot::CoverCrate, FVector(4.0f, -2.0f, UnitH * 1.5f), FVector(BaseW * 0.96f, BaseW * 0.96f, UnitH), Jitter());
		AddBlock(EPrefabSlot::CoverCrate, FVector(0, BaseW + 10.0f, UnitH * 0.5f), FVector(BaseW, BaseW, UnitH), Jitter() * 0.5f);
		break;

	case ECrateFormation::Pyramid_Triangle:
		// 经典 CS 三角金字塔堆：中间双层 220cm 柱 + 一侧 110cm 单跳箱 + 一侧 40cm 垫脚矮箱（形成连续阶梯）
		AddBlock(EPrefabSlot::CoverCrate, FVector(0, 0, UnitH * 0.5f), FVector(BaseW, BaseW, UnitH));
		AddBlock(EPrefabSlot::CoverCrate, FVector(2.0f, 0.0f, UnitH * 1.5f), FVector(BaseW * 0.95f, BaseW * 0.95f, UnitH), Jitter());
		AddBlock(EPrefabSlot::CoverCrate, FVector(0, -BaseW - 12.0f, UnitH * 0.5f), FVector(BaseW, BaseW, UnitH), Jitter() * 0.5f);
		AddBlock(EPrefabSlot::CoverCrate, FVector(0,  BaseW + 8.0f, StepH * 0.5f), FVector(StepW, StepW, StepH), Jitter() * 0.5f);
		AddBlock(EPrefabSlot::CoverCrate, FVector(BaseW + 8.0f, 0, StepH * 0.5f), FVector(StepW, StepW, StepH), Jitter() * 0.5f);
		break;

	case ECrateFormation::PeekGap_Slit:
		// 经典双柱 55cm 狙击/探头偷视野缝隙 + 后方隐藏一个 40cm 垫脚矮箱用于切换爆头线高度
		AddBlock(EPrefabSlot::CoverCrate, FVector(0, -90.0f, UnitH * 0.5f), FVector(BaseW, BaseW, UnitH));
		AddBlock(EPrefabSlot::CoverCrate, FVector(0, -90.0f, UnitH * 1.5f), FVector(BaseW * 0.96f, BaseW * 0.96f, UnitH), Jitter());
		AddBlock(EPrefabSlot::CoverCrate, FVector(0,  90.0f, UnitH * 0.5f), FVector(BaseW, BaseW, UnitH));
		AddBlock(EPrefabSlot::CoverCrate, FVector(0,  90.0f, UnitH * 1.5f), FVector(BaseW * 0.96f, BaseW * 0.96f, UnitH), Jitter());
		AddBlock(EPrefabSlot::CoverCrate, FVector(-BaseW - 10.0f, 0, StepH * 0.5f), FVector(StepW, 110.0f, StepH));
		break;

	case ECrateFormation::SlideArch_Portal:
		// 桥门箱堆：两侧 135cm 箱柱支撑顶部 340cm 横梁长箱 -> 正中留出 160x130cm 滑铲穿行通道 + 顶部 230cm 站立制高点！
		AddBlock(EPrefabSlot::CoverCrate, FVector(0, -135.0f, 67.5f), FVector(BaseW, 105.0f, 135.0f));
		AddBlock(EPrefabSlot::CoverCrate, FVector(0,  135.0f, 67.5f), FVector(BaseW, 105.0f, 135.0f));
		AddBlock(EPrefabSlot::MetalTrim,  FVector(0,    0.0f, 138.0f), FVector(BaseW + 8.0f, 360.0f, 14.0f));
		AddBlock(EPrefabSlot::CoverCrate, FVector(0,    0.0f, 190.0f), FVector(BaseW, 340.0f, 90.0f));
		break;

	case ECrateFormation::L_CoverBunker:
		// L型交叉火力堡垒：正面 220cm 防炮塔叠箱 + 垂直 110cm 侧翼半身高墙 + 内角 40cm 垫脚箱跳头皮反打
		AddBlock(EPrefabSlot::CoverCrate, FVector(65.0f, 0.0f, UnitH * 0.5f), FVector(BaseW, BaseW, UnitH));
		AddBlock(EPrefabSlot::CoverCrate, FVector(65.0f, 0.0f, UnitH * 1.5f), FVector(BaseW * 0.95f, BaseW * 0.95f, UnitH), Jitter());
		AddBlock(EPrefabSlot::CoverCrate, FVector(65.0f, -BaseW - 10.0f, UnitH * 0.5f), FVector(BaseW, BaseW, UnitH));
		AddBlock(EPrefabSlot::CoverCrate, FVector(-65.0f, -BaseW - 10.0f, UnitH * 0.5f), FVector(BaseW, BaseW, UnitH), Jitter() * 0.5f);
		AddBlock(EPrefabSlot::CoverCrate, FVector(-60.0f, 0.0f, StepH * 0.5f), FVector(StepW, StepW, StepH));
		break;

	case ECrateFormation::Stairway_3Tier:
		// 三阶货物跑酷登高梯（40cm 迈步 -> 110cm 单跳 -> 195cm 二段跳高台无缝串联）
		AddBlock(EPrefabSlot::CoverCrate, FVector(-130.0f, 0, StepH * 0.5f), FVector(110.0f, 130.0f, StepH));
		AddBlock(EPrefabSlot::CoverCrate, FVector(   0.0f, 0, UnitH * 0.5f), FVector(120.0f, 130.0f, UnitH));
		AddBlock(EPrefabSlot::CoverCrate, FVector( 135.0f, 0, 97.5f),         FVector(130.0f, 140.0f, 195.0f));
		break;
	}
}
