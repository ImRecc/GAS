#include "TacticalZoneBrush.h"

#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	const TCHAR* GetPaletteMatPath(EZonePalette Palette)
	{
		switch (Palette)
		{
		case EZonePalette::FloorGrey:      return TEXT("/Game/bps/levelMap/MetricKit/Materials/MI_Kit_FloorGrey_50.MI_Kit_FloorGrey_50");
		case EZonePalette::Green95:        return TEXT("/Game/bps/levelMap/MetricKit/Materials/MI_Kit_Green_95.MI_Kit_Green_95");
		case EZonePalette::Blue195:        return TEXT("/Game/bps/levelMap/MetricKit/Materials/MI_Kit_Blue_195.MI_Kit_Blue_195");
		case EZonePalette::Yellow120:      return TEXT("/Game/bps/levelMap/MetricKit/Materials/MI_Kit_Yellow_120.MI_Kit_Yellow_120");
		case EZonePalette::RedRamp:        return TEXT("/Game/bps/levelMap/MetricKit/Materials/MI_Kit_Red_Ramp.MI_Kit_Red_Ramp");
		case EZonePalette::Purple340:      return TEXT("/Game/bps/levelMap/MetricKit/Materials/MI_Kit_Purple_340.MI_Kit_Purple_340");
		case EZonePalette::CyanViolet580:  return TEXT("/Game/bps/levelMap/MetricKit/Materials/MI_Kit_CyanViolet_580.MI_Kit_CyanViolet_580");
		case EZonePalette::OrangeNoCol:    return TEXT("/Game/bps/levelMap/MetricKit/Materials/MI_Kit_Orange_Dash350.MI_Kit_Orange_Dash350");
		default:                           return TEXT("/Game/bps/levelMap/MetricKit/Materials/MI_Kit_FloorGrey_50.MI_Kit_FloorGrey_50");
		}
	}

	const TCHAR* GetPaletteISMName(EZonePalette Palette)
	{
		switch (Palette)
		{
		case EZonePalette::FloorGrey:      return TEXT("ISM_FloorGrey");
		case EZonePalette::Green95:        return TEXT("ISM_Green95");
		case EZonePalette::Blue195:        return TEXT("ISM_Blue195");
		case EZonePalette::Yellow120:      return TEXT("ISM_Yellow120");
		case EZonePalette::RedRamp:        return TEXT("ISM_RedRamp");
		case EZonePalette::Purple340:      return TEXT("ISM_Purple340");
		case EZonePalette::CyanViolet580:  return TEXT("ISM_CyanViolet580");
		case EZonePalette::OrangeNoCol:    return TEXT("ISM_OrangeNoCol");
		default:                           return TEXT("ISM_Other");
		}
	}

	FString DescribeZoneHeader(ETacticalZoneCategory Cat, ETacticalZoneVariant Var, const FVector& EffSize, bool bHollow, bool bBaked)
	{
		const TCHAR* CatStr = TEXT("Rooftop");
		if (Cat == ETacticalZoneCategory::Left_Risk) CatStr = TEXT("Left_Risk");
		else if (Cat == ETacticalZoneCategory::Mid_Hub) CatStr = TEXT("Mid_Hub");
		else if (Cat == ETacticalZoneCategory::Right_Vertical) CatStr = TEXT("Right_Vertical");

		const TCHAR* VarStr = TEXT("A");
		if (Var == ETacticalZoneVariant::Variant_B) VarStr = TEXT("B");
		else if (Var == ETacticalZoneVariant::Variant_C) VarStr = TEXT("C");

		return FString::Printf(TEXT("[%s - %s] %dx%dx%d cm | %s%s"),
			CatStr,
			VarStr,
			FMath::RoundToInt(EffSize.X),
			FMath::RoundToInt(EffSize.Y),
			FMath::RoundToInt(EffSize.Z),
			bHollow ? TEXT("Hollow1F") : TEXT("Solid1F"),
			bBaked ? TEXT(" [BAKED]") : TEXT(""));
	}
}

ATacticalZoneBrush::ATacticalZoneBrush()
{
	PrimaryActorTick.bCanEverTick = false;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	SetRootComponent(Root);

	GeometryRoot = CreateDefaultSubobject<USceneComponent>(TEXT("GeometryRoot"));
	GeometryRoot->SetMobility(EComponentMobility::Movable);
	GeometryRoot->SetupAttachment(Root);

	ZoneWireframe = CreateDefaultSubobject<UBoxComponent>(TEXT("ZoneWireframe"));
	ZoneWireframe->SetMobility(EComponentMobility::Movable);
	ZoneWireframe->SetupAttachment(GeometryRoot);
	ZoneWireframe->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	ZoneWireframe->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ZoneWireframe->SetGenerateOverlapEvents(false);
	ZoneWireframe->SetHiddenInGame(true);
	ZoneWireframe->bDrawOnlyIfSelected = false;
	ZoneWireframe->ShapeColor = FColor(0, 235, 255, 255);
	ZoneWireframe->SetLineThickness(3.0f);

	ZoneTitleText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("ZoneTitleText"));
	ZoneTitleText->SetMobility(EComponentMobility::Movable);
	ZoneTitleText->SetupAttachment(GeometryRoot);
	ZoneTitleText->SetHorizontalAlignment(EHTA_Center);
	ZoneTitleText->SetVerticalAlignment(EVRTA_TextCenter);
	ZoneTitleText->SetWorldSize(42.0f);
	ZoneTitleText->SetTextRenderColor(FColor(140, 245, 255));
	ZoneTitleText->SetHiddenInGame(true);
	ZoneTitleText->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ZoneTitleText->SetCastShadow(false);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* CubeMesh = CubeFinder.Succeeded() ? CubeFinder.Object : nullptr;

	constexpr int32 NumPalettes = static_cast<int32>(EZonePalette::Count);
	PaletteISMs.SetNum(NumPalettes);
	for (int32 i = 0; i < NumPalettes; ++i)
	{
		const EZonePalette Pal = static_cast<EZonePalette>(i);
		UInstancedStaticMeshComponent* ISM = CreateDefaultSubobject<UInstancedStaticMeshComponent>(GetPaletteISMName(Pal));
		ISM->SetMobility(EComponentMobility::Movable);
		ISM->SetupAttachment(GeometryRoot);
		if (CubeMesh)
		{
			ISM->SetStaticMesh(CubeMesh);
		}
		if (UMaterialInterface* Mat = Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr, GetPaletteMatPath(Pal))))
		{
			ISM->SetMaterial(0, Mat);
		}

		if (Pal == EZonePalette::OrangeNoCol)
		{
			ISM->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
			ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			ISM->SetGenerateOverlapEvents(false);
			ISM->SetCastShadow(false);
			ISM->SetCanEverAffectNavigation(false);
		}
		else
		{
			ISM->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
			ISM->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			ISM->SetCanEverAffectNavigation(true);
		}

		PaletteISMs[i] = ISM;
	}
}

void ATacticalZoneBrush::InitPaletteISMs()
{
	UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	for (int32 i = 0; i < PaletteISMs.Num(); ++i)
	{
		if (UInstancedStaticMeshComponent* ISM = PaletteISMs[i])
		{
			if (CubeMesh && !ISM->GetStaticMesh())
			{
				ISM->SetStaticMesh(CubeMesh);
			}
			const EZonePalette Pal = static_cast<EZonePalette>(i);
			if (!ISM->GetMaterial(0))
			{
				if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, GetPaletteMatPath(Pal)))
				{
					ISM->SetMaterial(0, Mat);
				}
			}
		}
	}
}

FVector ATacticalZoneBrush::GetEffectiveSize() const
{
	const FVector S = GetActorScale3D();
	const float SX = FMath::Max(600.0f, ZoneSizeCm.X * FMath::Max(0.1f, FMath::Abs(S.X)));
	const float SY = FMath::Max(600.0f, ZoneSizeCm.Y * FMath::Max(0.1f, FMath::Abs(S.Y)));
	const float SZ = FMath::Max(150.0f, ZoneSizeCm.Z * FMath::Max(0.1f, FMath::Abs(S.Z)));
	return FVector(SX, SY, SZ);
}

void ATacticalZoneBrush::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	InitPaletteISMs();

	// 抵消用户在视口中直接用 R 键缩放 Actor 产生的非等比 Scale，改为真实离散切分尺寸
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

	const FVector EffSize = GetEffectiveSize();

	if (ZoneWireframe)
	{
		ZoneWireframe->SetRelativeLocation(FVector(0.0f, 0.0f, EffSize.Z * 0.5f));
		ZoneWireframe->SetBoxExtent(EffSize * 0.5f);
	}

	if (ZoneTitleText)
	{
		ZoneTitleText->SetRelativeLocation(FVector(0.0f, 0.0f, EffSize.Z + 80.0f));
		ZoneTitleText->SetText(FText::FromString(DescribeZoneHeader(ZoneCategory, Variant, EffSize, bHollowGroundFloor, bIsBaked)));
	}

	if (bIsBaked)
	{
		for (UInstancedStaticMeshComponent* ISM : PaletteISMs)
		{
			if (ISM)
			{
				ISM->ClearInstances();
			}
		}
		return;
	}

	GenerateSpecs(EffSize);
	const bool bRuntimeWorld = GetWorld() && GetWorld()->IsGameWorld();
	FlushISMs(!bRuntimeWorld);
}

#if WITH_EDITOR
void ATacticalZoneBrush::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	const FName PropName = PropertyChangedEvent.Property ? PropertyChangedEvent.Property->GetFName() : NAME_None;
	if (PropName == GET_MEMBER_NAME_CHECKED(ATacticalZoneBrush, ZoneCornerHandle))
	{
		ZoneSizeCm.X = FMath::Max(600.0f, FMath::Abs(ZoneCornerHandle.X) * 2.0f);
		ZoneSizeCm.Y = FMath::Max(600.0f, FMath::Abs(ZoneCornerHandle.Y) * 2.0f);
		ZoneSizeCm.Z = FMath::Max(150.0f, ZoneCornerHandle.Z);
		ZoneCornerHandle = FVector(ZoneSizeCm.X * 0.5f, ZoneSizeCm.Y * 0.5f, ZoneSizeCm.Z);
	}
	else if (PropName == GET_MEMBER_NAME_CHECKED(ATacticalZoneBrush, ZoneSizeCm) ||
		PropName == GET_MEMBER_NAME_CHECKED(ATacticalZoneBrush, ZoneCategory))
	{
		// 切换大类时若需要保持清晰，不强行覆盖大小，但同步手柄坐标
		ZoneCornerHandle = FVector(ZoneSizeCm.X * 0.5f, ZoneSizeCm.Y * 0.5f, ZoneSizeCm.Z);
	}

	Super::PostEditChangeProperty(PropertyChangedEvent);
	RebuildZone();
}
#endif

void ATacticalZoneBrush::BeginPlay()
{
	Super::BeginPlay();

	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld() || bIsBaked)
	{
		return;
	}

	if (GeneratedBlocks.Num() == 0 && GeneratedMechanisms.Num() == 0)
	{
		GenerateSpecs(GetEffectiveSize());
	}

	ClearRuntimeMechanisms();
	TArray<AActor*> Spawned;
	SpawnMechanismsIntoWorld(World, NAME_None, Spawned);
	for (AActor* A : Spawned)
	{
		RuntimeSpawnedMechanisms.Add(A);
	}
}

void ATacticalZoneBrush::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearRuntimeMechanisms();
	Super::EndPlay(EndPlayReason);
}

void ATacticalZoneBrush::ClearRuntimeMechanisms()
{
	for (TObjectPtr<AActor>& Ptr : RuntimeSpawnedMechanisms)
	{
		if (IsValid(Ptr))
		{
			Ptr->Destroy();
		}
	}
	RuntimeSpawnedMechanisms.Empty();
}

void ATacticalZoneBrush::RebuildZone()
{
	if (bIsBaked)
	{
		return;
	}
	RerunConstructionScripts();
}

void ATacticalZoneBrush::GenerateSpecs(const FVector& EffSize)
{
	GeneratedBlocks.Empty();
	GeneratedMechanisms.Empty();

	FRandomStream Rng(RandomSeed);

	switch (ZoneCategory)
	{
	case ETacticalZoneCategory::Site_Rooftop:
		if (Variant == ETacticalZoneVariant::Variant_A) BuildSiteRooftop_A(EffSize, Rng);
		else if (Variant == ETacticalZoneVariant::Variant_B) BuildSiteRooftop_B(EffSize, Rng);
		else BuildSiteRooftop_C(EffSize, Rng);
		break;

	case ETacticalZoneCategory::Left_Risk:
		if (Variant == ETacticalZoneVariant::Variant_A) BuildLeftRisk_A(EffSize, Rng);
		else if (Variant == ETacticalZoneVariant::Variant_B) BuildLeftRisk_B(EffSize, Rng);
		else BuildLeftRisk_C(EffSize, Rng);
		break;

	case ETacticalZoneCategory::Mid_Hub:
		if (Variant == ETacticalZoneVariant::Variant_A) BuildMidHub_A(EffSize, Rng);
		else if (Variant == ETacticalZoneVariant::Variant_B) BuildMidHub_B(EffSize, Rng);
		else BuildMidHub_C(EffSize, Rng);
		break;

	case ETacticalZoneCategory::Right_Vertical:
		if (Variant == ETacticalZoneVariant::Variant_A) BuildRightVertical_A(EffSize, Rng);
		else if (Variant == ETacticalZoneVariant::Variant_B) BuildRightVertical_B(EffSize, Rng);
		else BuildRightVertical_C(EffSize, Rng);
		break;
	}
}

void ATacticalZoneBrush::FlushISMs(bool bIncludeMechanismPreviews)
{
	constexpr int32 NumPalettes = static_cast<int32>(EZonePalette::Count);
	TArray<TArray<FTransform>> PerPalette;
	PerPalette.SetNum(NumPalettes);

	for (const FZoneBlockSpec& Spec : GeneratedBlocks)
	{
		const int32 Idx = static_cast<int32>(Spec.Palette);
		if (PerPalette.IsValidIndex(Idx))
		{
			PerPalette[Idx].Add(Spec.LocalTransform);
		}
	}

	if (bIncludeMechanismPreviews)
	{
		for (const FZoneMechanismSpec& Mech : GeneratedMechanisms)
		{
			if (Mech.Type == EZoneMechType::JumpPad)
			{
				PerPalette[static_cast<int32>(EZonePalette::OrangeNoCol)].Add(
					FTransform(Mech.LocalRotation, Mech.LocalLocation + FVector(0.0f, 0.0f, 10.0f), FVector(1.6f, 1.6f, 0.16f)));
			}
			else if (Mech.Type == EZoneMechType::SpeedBoostPad)
			{
				PerPalette[static_cast<int32>(EZonePalette::OrangeNoCol)].Add(
					FTransform(Mech.LocalRotation, Mech.LocalLocation + FVector(0.0f, 0.0f, 8.0f), FVector(1.2f, 1.2f, 0.10f)));
			}
			else if (Mech.Type == EZoneMechType::ForwardBoostPad)
			{
				PerPalette[static_cast<int32>(EZonePalette::OrangeNoCol)].Add(
					FTransform(Mech.LocalRotation, Mech.LocalLocation + FVector(0.0f, 0.0f, 8.0f), FVector(2.4f, 1.2f, 0.12f)));
			}
			else if (Mech.Type == EZoneMechType::NeonStrip)
			{
				PerPalette[static_cast<int32>(EZonePalette::OrangeNoCol)].Add(
					FTransform(Mech.LocalRotation, Mech.LocalLocation, FVector(0.12f, FMath::Max(0.4f, Mech.NeonLengthCm / 100.0f), 0.18f)));
			}
		}
	}

	for (int32 i = 0; i < NumPalettes; ++i)
	{
		if (UInstancedStaticMeshComponent* ISM = PaletteISMs[i])
		{
			ISM->ClearInstances();
			if (PerPalette[i].Num() > 0)
			{
				ISM->AddInstances(PerPalette[i], false);
			}
		}
	}
}

void ATacticalZoneBrush::SpawnMechanismsIntoWorld(UWorld* World, const FName& FolderName, TArray<AActor*>& OutActors) const
{
	if (!World || !GeometryRoot)
	{
		return;
	}

	UClass* JumpPadCls = LoadClass<AActor>(nullptr, TEXT("/Game/bps/levelMap/BP_JumpPad.BP_JumpPad_C"));
	UClass* SpeedPadCls = LoadClass<AActor>(nullptr, TEXT("/Game/bps/levelMap/BP_SpeedBoostPad.BP_SpeedBoostPad_C"));
	UClass* BoostPadCls = LoadClass<AActor>(nullptr, TEXT("/Game/bps/levelMap/BP_BoostPad.BP_BoostPad_C"));
	UClass* NeonCls = LoadClass<AActor>(nullptr, TEXT("/Game/bps/levelMap/BP_NeonLightStrip.BP_NeonLightStrip_C"));

	const FTransform BaseXform = GeometryRoot->GetComponentTransform();
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	for (const FZoneMechanismSpec& Spec : GeneratedMechanisms)
	{
		UClass* TargetCls = nullptr;
		if (Spec.Type == EZoneMechType::JumpPad) TargetCls = JumpPadCls;
		else if (Spec.Type == EZoneMechType::SpeedBoostPad) TargetCls = SpeedPadCls;
		else if (Spec.Type == EZoneMechType::ForwardBoostPad) TargetCls = BoostPadCls;
		else if (Spec.Type == EZoneMechType::NeonStrip) TargetCls = NeonCls;

		if (!TargetCls)
		{
			continue;
		}

		const FVector WorldLoc = BaseXform.TransformPosition(Spec.LocalLocation);
		const FRotator WorldRot = BaseXform.TransformRotation(Spec.LocalRotation.Quaternion()).Rotator();
		AActor* Spawned = World->SpawnActor<AActor>(TargetCls, WorldLoc, WorldRot, Params);
		if (!Spawned)
		{
			continue;
		}

		if (ANeonLightStrip* Strip = Cast<ANeonLightStrip>(Spawned))
		{
			Strip->ColorPreset = Spec.NeonPreset;
			Strip->NeonColor = ANeonLightStrip::GetPresetLinearColor(Spec.NeonPreset);
			Strip->EmissiveIntensity = 14.0f;
			Strip->LightIntensity = 1550.0f;
			Strip->LightAttenuationRadius = 1050.0f;
			Strip->StripLengthCm = Spec.NeonLengthCm;
			Strip->bEnableLight = true;
			Strip->bCastLightShadows = false;
			Strip->bCastVolumetricShadow = false;
			Strip->VolumetricScatteringIntensity = 2.0f;
			Strip->ApplyVisualSettings();
		}

#if WITH_EDITOR
		if (FolderName != NAME_None)
		{
			Spawned->SetActorLabel(Spec.Label);
			Spawned->SetFolderPath(FolderName);
		}
#endif
		OutActors.Add(Spawned);
	}
}

void ATacticalZoneBrush::BakeToActors()
{
#if WITH_EDITOR
	UWorld* World = GetWorld();
	if (!World || World->IsGameWorld() || !GeometryRoot)
	{
		return;
	}

	// 若之前已烘焙过，先清掉旧的再重新烘焙
	if (bIsBaked || BakedActors.Num() > 0)
	{
		RestoreLiveBrush();
	}

	const FVector EffSize = GetEffectiveSize();
	GenerateSpecs(EffSize);

	UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!CubeMesh)
	{
		return;
	}

	TArray<UMaterialInterface*> PaletteMats;
	PaletteMats.SetNum(static_cast<int32>(EZonePalette::Count));
	for (int32 i = 0; i < PaletteMats.Num(); ++i)
	{
		PaletteMats[i] = LoadObject<UMaterialInterface>(nullptr, GetPaletteMatPath(static_cast<EZonePalette>(i)));
	}

	const FName BakedFolder(*FString::Printf(TEXT("Baked_%s"), *GetActorNameOrLabel()));
	const FTransform BaseXform = GeometryRoot->GetComponentTransform();

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	BakedActors.Empty();
	for (int32 i = 0; i < GeneratedBlocks.Num(); ++i)
	{
		const FZoneBlockSpec& Spec = GeneratedBlocks[i];
		const FTransform WorldXform = Spec.LocalTransform * BaseXform;

		AStaticMeshActor* MeshActor = World->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), WorldXform, SpawnParams);
		if (!MeshActor)
		{
			continue;
		}

		UStaticMeshComponent* SMC = MeshActor->GetStaticMeshComponent();
		if (SMC)
		{
			SMC->SetMobility(EComponentMobility::Static);
			SMC->SetStaticMesh(CubeMesh);
			if (UMaterialInterface* Mat = PaletteMats[static_cast<int32>(Spec.Palette)])
			{
				SMC->SetMaterial(0, Mat);
			}
			if (Spec.Palette == EZonePalette::OrangeNoCol)
			{
				SMC->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
				SMC->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				SMC->SetGenerateOverlapEvents(false);
				SMC->SetCastShadow(false);
			}
			else
			{
				SMC->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
				SMC->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			}
		}

		const FString Label = Spec.Label.IsEmpty() ? FString::Printf(TEXT("Block_%03d"), i + 1) : Spec.Label;
		MeshActor->SetActorLabel(Label);
		MeshActor->SetFolderPath(BakedFolder);
		BakedActors.Add(MeshActor);
	}

	TArray<AActor*> MechActors;
	SpawnMechanismsIntoWorld(World, BakedFolder, MechActors);
	for (AActor* A : MechActors)
	{
		BakedActors.Add(A);
	}

	bIsBaked = true;
	for (UInstancedStaticMeshComponent* ISM : PaletteISMs)
	{
		if (ISM)
		{
			ISM->ClearInstances();
		}
	}
	if (ZoneTitleText)
	{
		ZoneTitleText->SetText(FText::FromString(DescribeZoneHeader(ZoneCategory, Variant, EffSize, bHollowGroundFloor, true)));
	}
#endif
}

void ATacticalZoneBrush::RestoreLiveBrush()
{
#if WITH_EDITOR
	for (const TSoftObjectPtr<AActor>& Ptr : BakedActors)
	{
		if (AActor* A = Ptr.Get())
		{
			if (IsValid(A))
			{
				A->Destroy();
			}
		}
	}
	BakedActors.Empty();
	bIsBaked = false;
	RebuildZone();
#endif
}

// =============================================================================
// Buildify 离散切分与建筑原语库
// =============================================================================

void ATacticalZoneBrush::AddBox(const FVector& CenterXYZ, const FVector& SizeXYZ, float YawDeg, EZonePalette Palette, const FString& Label, float PitchDeg)
{
	if (SizeXYZ.X < 2.0f || SizeXYZ.Y < 2.0f || SizeXYZ.Z < 2.0f)
	{
		return;
	}
	FZoneBlockSpec Spec;
	Spec.Palette = Palette;
	Spec.LocalTransform = FTransform(FRotator(PitchDeg, YawDeg, 0.0f), CenterXYZ, SizeXYZ / 100.0f);
	Spec.Label = Label;
	GeneratedBlocks.Add(MoveTemp(Spec));
}

void ATacticalZoneBrush::AddSlab(float CenterX, float CenterY, float TopZ, float SizeX, float SizeY, float Thickness, EZonePalette Palette, const FString& Label)
{
	AddBox(FVector(CenterX, CenterY, TopZ - Thickness * 0.5f), FVector(SizeX, SizeY, Thickness), 0.0f, Palette, Label);
}

void ATacticalZoneBrush::AddSlabWithHole(float CenterX, float CenterY, float TopZ, float SizeX, float SizeY, float HoleX, float HoleY, float Thickness, EZonePalette Palette, const FString& LabelPrefix)
{
	const float ClampedHoleX = FMath::Min(HoleX, SizeX - 240.0f);
	const float ClampedHoleY = FMath::Min(HoleY, SizeY - 240.0f);
	if (ClampedHoleX < 140.0f || ClampedHoleY < 140.0f)
	{
		AddSlab(CenterX, CenterY, TopZ, SizeX, SizeY, Thickness, Palette, LabelPrefix);
		return;
	}

	const float SideX = (SizeX - ClampedHoleX) * 0.5f;
	const float SideY = (SizeY - ClampedHoleY) * 0.5f;

	// 四块环绕天窗：北(-X)/南(+X)满宽 + 左(-Y)/右(+Y)夹边
	AddSlab(CenterX - (ClampedHoleX * 0.5f + SideX * 0.5f), CenterY, TopZ, SideX, SizeY, Thickness, Palette, LabelPrefix + TEXT("_RoofN"));
	AddSlab(CenterX + (ClampedHoleX * 0.5f + SideX * 0.5f), CenterY, TopZ, SideX, SizeY, Thickness, Palette, LabelPrefix + TEXT("_RoofS"));
	AddSlab(CenterX, CenterY - (ClampedHoleY * 0.5f + SideY * 0.5f), TopZ, ClampedHoleX, SideY, Thickness, Palette, LabelPrefix + TEXT("_RoofW"));
	AddSlab(CenterX, CenterY + (ClampedHoleY * 0.5f + SideY * 0.5f), TopZ, ClampedHoleX, SideY, Thickness, Palette, LabelPrefix + TEXT("_RoofE"));
}

void ATacticalZoneBrush::AddParapetEdge(const FVector2D& Start2D, const FVector2D& End2D, float BaseZ, bool bLeaveCenterGap, FRandomStream& Rng, const FString& LabelPrefix)
{
	if (ParapetAndPropDensity <= 0.05f)
	{
		return;
	}

	const FVector2D Delta = End2D - Start2D;
	const float Len = Delta.Size();
	if (Len < 220.0f)
	{
		return;
	}

	const float YawDeg = FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X));
	const int32 NumBays = FMath::Max(1, FMath::RoundToInt((Len / 340.0f) * FMath::Clamp(ParapetAndPropDensity, 0.25f, 1.8f)));
	const float StepT = 1.0f / static_cast<float>(NumBays);

	for (int32 i = 0; i < NumBays; ++i)
	{
		const float MidT = (static_cast<float>(i) + 0.5f) * StepT;
		if (bLeaveCenterGap && FMath::Abs(MidT - 0.5f) < 0.16f)
		{
			continue;
		}
		// 密度小于 1 时随机稀疏跳过部分垛口
		if (ParapetAndPropDensity < 0.95f && Rng.FRand() > ParapetAndPropDensity)
		{
			continue;
		}

		const FVector2D Pos2D = FMath::Lerp(Start2D, End2D, MidT);
		const float CrenelLen = FMath::Min(210.0f, (Len / NumBays) * 0.58f);
		AddBox(FVector(Pos2D.X, Pos2D.Y, BaseZ + 60.0f), FVector(CrenelLen, 42.0f, 120.0f), YawDeg, EZonePalette::Yellow120,
			FString::Printf(TEXT("%s_Parapet_%02d"), *LabelPrefix, i + 1));
	}
}

void ATacticalZoneBrush::AddWalkableRamp(const FVector2D& Start2D, const FVector2D& End2D, float BottomZ, float TopZ, float WidthCm, const FString& Label)
{
	const float Dz = TopZ - BottomZ;
	const FVector2D Delta = End2D - Start2D;
	const float Horiz = Delta.Size();
	if (Horiz < 50.0f || FMath::Abs(Dz) < 10.0f)
	{
		return;
	}

	const float YawDeg = FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X));
	const float PitchDeg = FMath::RadiansToDegrees(FMath::Atan2(Dz, Horiz));
	const float SlopeLen = FMath::Sqrt(Horiz * Horiz + Dz * Dz) + 28.0f;
	const float Thick = 40.0f;
	const FVector2D Mid2D = (Start2D + End2D) * 0.5f;
	const float MidZ = (BottomZ + TopZ) * 0.5f - (Thick * 0.5f) * FMath::Cos(FMath::DegreesToRadians(PitchDeg));

	AddBox(FVector(Mid2D.X, Mid2D.Y, MidZ), FVector(SlopeLen, WidthCm, Thick), YawDeg, EZonePalette::RedRamp, Label, PitchDeg);
}

void ATacticalZoneBrush::AddOverheadPipe(const FVector2D& Start2D, const FVector2D& End2D, float TopZ, float WidthCm, bool bBrokenDash, const FString& LabelPrefix)
{
	if (!bEnableOverheadPipes)
	{
		return;
	}

	const FVector2D Delta = End2D - Start2D;
	const float Len = Delta.Size();
	if (Len < 200.0f)
	{
		return;
	}

	const FVector2D Dir = Delta / Len;
	const float YawDeg = FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X));
	const float Thick = 62.0f;
	// 保证管底净空 >= 278cm（340 - 62），彻底避免卡住 238cm 高的 Elite_Vanguard
	const float SafeTopZ = FMath::Max(TopZ, 340.0f);
	const float CenterZ = SafeTopZ - Thick * 0.5f;

	if (bBrokenDash && bAllowBrokenDashPipes && Len >= 720.0f)
	{
		// 中心断开 320cm（契合 350cm Dash 飞跃），两侧保留实体管桥
		const float GapLen = 320.0f;
		const float SegLen = (Len - GapLen) * 0.5f;
		const FVector2D MidA = Start2D + Dir * (SegLen * 0.5f);
		const FVector2D MidB = End2D - Dir * (SegLen * 0.5f);
		const FVector2D MidGap = (Start2D + End2D) * 0.5f;

		AddBox(FVector(MidA.X, MidA.Y, CenterZ), FVector(SegLen, WidthCm, Thick), YawDeg, EZonePalette::Blue195, LabelPrefix + TEXT("_PipeA"));
		AddBox(FVector(MidB.X, MidB.Y, CenterZ), FVector(SegLen, WidthCm, Thick), YawDeg, EZonePalette::Blue195, LabelPrefix + TEXT("_PipeB"));
		AddBox(FVector(MidGap.X, MidGap.Y, SafeTopZ + 5.0f), FVector(GapLen, 90.0f, 10.0f), YawDeg, EZonePalette::OrangeNoCol, LabelPrefix + TEXT("_DashGapGuide"));
	}
	else
	{
		const FVector2D Mid = (Start2D + End2D) * 0.5f;
		AddBox(FVector(Mid.X, Mid.Y, CenterZ), FVector(Len, WidthCm, Thick), YawDeg, EZonePalette::Blue195, LabelPrefix + TEXT("_Pipe"));
	}
}

void ATacticalZoneBrush::AddMechanism(EZoneMechType Type, const FVector& LocalLoc, float YawDeg, ENeonColorPreset NeonPreset, float NeonLengthCm, const FString& Label)
{
	FZoneMechanismSpec Spec;
	Spec.Type = Type;
	Spec.LocalLocation = LocalLoc;
	Spec.LocalRotation = FRotator(0.0f, YawDeg, 0.0f);
	Spec.NeonPreset = NeonPreset;
	Spec.NeonLengthCm = NeonLengthCm;
	Spec.Label = Label;
	GeneratedMechanisms.Add(MoveTemp(Spec));
}

bool ATacticalZoneBrush::ShouldUseRamps(bool bDefaultRamps) const
{
	if (VerticalStyle == EZoneVerticalStyle::ForceRamps) return true;
	if (VerticalStyle == EZoneVerticalStyle::ForceJumpPads) return false;
	return bDefaultRamps;
}

void ATacticalZoneBrush::AddVerticalConnector(const FVector2D& Start2D, const FVector2D& End2D, float BottomZ, float TopZ, float WidthCm, bool bPreferRamp, const FString& LabelPrefix)
{
	if (ShouldUseRamps(bPreferRamp))
	{
		AddWalkableRamp(Start2D, End2D, BottomZ, TopZ, WidthCm, LabelPrefix + TEXT("_Ramp"));
	}
	else
	{
		// 在起点处放置 JumpPad + 一个过渡台阶/引导块
		AddMechanism(EZoneMechType::JumpPad, FVector(Start2D.X, Start2D.Y, BottomZ + 2.0f), 0.0f, ENeonColorPreset::CyberCyan, 300.0f, LabelPrefix + TEXT("_JumpPad"));
	}
}

void ATacticalZoneBrush::AddSmartBuilding(const FVector2D& Min2D, const FVector2D& Max2D, float BaseZ, float Tier1Z, float Tier2Z, FRandomStream& Rng, const FString& LabelPrefix)
{
	const float SizeX = Max2D.X - Min2D.X;
	const float SizeY = Max2D.Y - Min2D.Y;
	if (SizeX < 250.0f || SizeY < 250.0f)
	{
		return;
	}

	const float CX = (Min2D.X + Max2D.X) * 0.5f;
	const float CY = (Min2D.Y + Max2D.Y) * 0.5f;
	const float SlabThick = 45.0f;

	// 1. 一楼建筑体：根据 U2 开关决定“掏空柱廊+门洞+滑铲狗洞”还是“纯实心方块”
	if (!bHollowGroundFloor || SizeX < 520.0f || SizeY < 520.0f)
	{
		const float H1 = FMath::Max(120.0f, Tier1Z - BaseZ);
		AddBox(FVector(CX, CY, BaseZ + H1 * 0.5f), FVector(SizeX, SizeY, H1), 0.0f, EZonePalette::Purple340, LabelPrefix + TEXT("_SolidBase"));
	}
	else
	{
		// 屋顶板（尺寸足够大且开启天窗时，中央留出 240x240 空降洞）
		if (bEnableRoofSkylight && SizeX >= 850.0f && SizeY >= 850.0f)
		{
			AddSlabWithHole(CX, CY, Tier1Z, SizeX, SizeY, 240.0f, 240.0f, SlabThick, EZonePalette::FloorGrey, LabelPrefix);
		}
		else
		{
			AddSlab(CX, CY, Tier1Z, SizeX, SizeY, SlabThick, EZonePalette::FloorGrey, LabelPrefix + TEXT("_Roof1"));
		}

		const float WallTopZ = Tier1Z - SlabThick;
		const float WallH = FMath::Max(160.0f, WallTopZ - BaseZ);
		const float ColSize = 62.0f;
		const float WallThick = 36.0f;
		const float BayUnit = 380.0f;

		const int32 BaysX = FMath::Max(2, FMath::RoundToInt(SizeX / BayUnit));
		const int32 BaysY = FMath::Max(2, FMath::RoundToInt(SizeY / BayUnit));

		// 四角及沿边立柱网格（保障结构尺度严谨，不随拉伸变形）
		for (int32 ix = 0; ix <= BaysX; ++ix)
		{
			const float Px = FMath::Lerp(Min2D.X + ColSize * 0.5f, Max2D.X - ColSize * 0.5f, static_cast<float>(ix) / BaysX);
			AddBox(FVector(Px, Min2D.Y + ColSize * 0.5f, BaseZ + WallH * 0.5f), FVector(ColSize, ColSize, WallH), 0.0f, EZonePalette::Purple340,
				FString::Printf(TEXT("%s_ColW_%d"), *LabelPrefix, ix));
			AddBox(FVector(Px, Max2D.Y - ColSize * 0.5f, BaseZ + WallH * 0.5f), FVector(ColSize, ColSize, WallH), 0.0f, EZonePalette::Purple340,
				FString::Printf(TEXT("%s_ColE_%d"), *LabelPrefix, ix));
		}
		for (int32 iy = 1; iy < BaysY; ++iy)
		{
			const float Py = FMath::Lerp(Min2D.Y + ColSize * 0.5f, Max2D.Y - ColSize * 0.5f, static_cast<float>(iy) / BaysY);
			AddBox(FVector(Min2D.X + ColSize * 0.5f, Py, BaseZ + WallH * 0.5f), FVector(ColSize, ColSize, WallH), 0.0f, EZonePalette::Purple340,
				FString::Printf(TEXT("%s_ColN_%d"), *LabelPrefix, iy));
			AddBox(FVector(Max2D.X - ColSize * 0.5f, Py, BaseZ + WallH * 0.5f), FVector(ColSize, ColSize, WallH), 0.0f, EZonePalette::Purple340,
				FString::Printf(TEXT("%s_ColS_%d"), *LabelPrefix, iy));
		}

		// 墙体开间切分 Lambda：中心固定留大门洞，其余开间按 SlideVentRatio 变成「130cm 滑铲狗洞」或实墙
		auto FillWallBays = [&](bool bAlongX, float FixedCoord, int32 NumBays, const FString& SideTag)
		{
			const float Span = bAlongX ? (SizeX - ColSize) : (SizeY - ColSize);
			const float BaySpan = Span / static_cast<float>(NumBays);
			const float PanelLen = FMath::Max(80.0f, BaySpan - ColSize);
			const int32 DoorBay = NumBays / 2;

			for (int32 b = 0; b < NumBays; ++b)
			{
				if (b == DoorBay)
				{
					continue; // 中心门洞完全敞开（宽 >= 220cm，玩家与精英怪自由穿行）
				}

				const float T = (static_cast<float>(b) + 0.5f) / static_cast<float>(NumBays);
				const float AlongCoord = bAlongX
					? FMath::Lerp(Min2D.X + ColSize * 0.5f, Max2D.X - ColSize * 0.5f, T)
					: FMath::Lerp(Min2D.Y + ColSize * 0.5f, Max2D.Y - ColSize * 0.5f, T);

				const float Roll = Rng.FRand();
				if (Roll < SlideVentRatio)
				{
					// U3 细节：限高 130cm 滑铲通风狗洞！（上方 130cm..WallTopZ 封住，底部留 130cm 高供高速滑铲穿过）
					const float LintelBottom = BaseZ + 130.0f;
					const float LintelH = WallTopZ - LintelBottom;
					if (LintelH > 20.0f)
					{
						const FVector Pos = bAlongX
							? FVector(AlongCoord, FixedCoord, LintelBottom + LintelH * 0.5f)
							: FVector(FixedCoord, AlongCoord, LintelBottom + LintelH * 0.5f);
						const FVector Dim = bAlongX
							? FVector(PanelLen, WallThick, LintelH)
							: FVector(WallThick, PanelLen, LintelH);
						AddBox(Pos, Dim, 0.0f, EZonePalette::Yellow120, FString::Printf(TEXT("%s_SlideVent_%s_%d"), *LabelPrefix, *SideTag, b));
					}
				}
				else if (Roll < SlideVentRatio + 0.45f)
				{
					// 半透明实墙/掩体堵墙（阻挡长射线）
					const FVector Pos = bAlongX
						? FVector(AlongCoord, FixedCoord, BaseZ + WallH * 0.5f)
						: FVector(FixedCoord, AlongCoord, BaseZ + WallH * 0.5f);
					const FVector Dim = bAlongX
						? FVector(PanelLen, WallThick, WallH)
						: FVector(WallThick, PanelLen, WallH);
					AddBox(Pos, Dim, 0.0f, EZonePalette::FloorGrey, FString::Printf(TEXT("%s_Wall_%s_%d"), *LabelPrefix, *SideTag, b));
				}
				// 剩余约 20%~35% 开间保留通透敞开柱廊，防室内视野彻底憋死
			}
		};

		FillWallBays(true, Min2D.Y + ColSize * 0.5f, BaysX, TEXT("W"));
		FillWallBays(true, Max2D.Y - ColSize * 0.5f, BaysX, TEXT("E"));
		FillWallBays(false, Min2D.X + ColSize * 0.5f, BaysY, TEXT("N"));
		FillWallBays(false, Max2D.X - ColSize * 0.5f, BaysY, TEXT("S"));

		// 室内中心柱或矮箱（随建筑面积增大自动增生）
		if (SizeX >= 1000.0f && SizeY >= 1000.0f)
		{
			AddBox(FVector(CX, CY, BaseZ + 60.0f), FVector(160.0f, 160.0f, 120.0f), 45.0f, EZonePalette::Yellow120, LabelPrefix + TEXT("_InteriorCover"));
		}
	}

	// 2. 天台边缘 120cm 女墙垛口 + 空调外机掩体簇（U3）
	AddParapetEdge(FVector2D(Min2D.X + 25.0f, Min2D.Y + 25.0f), FVector2D(Max2D.X - 25.0f, Min2D.Y + 25.0f), Tier1Z, true, Rng, LabelPrefix + TEXT("_W"));
	AddParapetEdge(FVector2D(Min2D.X + 25.0f, Max2D.Y - 25.0f), FVector2D(Max2D.X - 25.0f, Max2D.Y - 25.0f), Tier1Z, true, Rng, LabelPrefix + TEXT("_E"));
	AddParapetEdge(FVector2D(Min2D.X + 25.0f, Min2D.Y + 25.0f), FVector2D(Min2D.X + 25.0f, Max2D.Y - 25.0f), Tier1Z, true, Rng, LabelPrefix + TEXT("_N"));
	AddParapetEdge(FVector2D(Max2D.X - 25.0f, Min2D.Y + 25.0f), FVector2D(Max2D.X - 25.0f, Max2D.Y - 25.0f), Tier1Z, true, Rng, LabelPrefix + TEXT("_S"));

	if (ParapetAndPropDensity > 0.2f && SizeX >= 650.0f && SizeY >= 650.0f)
	{
		const int32 NumHVAC = FMath::Max(1, FMath::RoundToInt(((SizeX * SizeY) / 900000.0f) * ParapetAndPropDensity));
		for (int32 h = 0; h < NumHVAC; ++h)
		{
			const float Ox = Rng.FRandRange(-SizeX * 0.25f, SizeX * 0.25f);
			const float Oy = Rng.FRandRange(-SizeY * 0.25f, SizeY * 0.25f);
			// 若一楼开启天窗，外机避开正中心天窗范围
			if (bHollowGroundFloor && bEnableRoofSkylight && FMath::Abs(Ox) < 190.0f && FMath::Abs(Oy) < 190.0f)
			{
				continue;
			}
			AddBox(FVector(CX + Ox, CY + Oy, Tier1Z + 60.0f), FVector(160.0f, 110.0f, 120.0f), Rng.FRandRange(-20.0f, 20.0f),
				EZonePalette::Yellow120, FString::Printf(TEXT("%s_HVAC_%d"), *LabelPrefix, h + 1));
		}
	}

	// 3. 当 Z 高度够高时，Buildify 自动往上长出「二楼制高机房 / Penthouse」
	if (Tier2Z > Tier1Z + 180.0f && SizeX >= 650.0f && SizeY >= 650.0f)
	{
		const float PSizeX = SizeX * 0.48f;
		const float PSizeY = SizeY * 0.48f;
		const float PH = Tier2Z - Tier1Z;
		const float PCX = Min2D.X + PSizeX * 0.5f + 40.0f;
		const float PCY = Min2D.Y + PSizeY * 0.5f + 40.0f;

		AddBox(FVector(PCX, PCY, Tier1Z + PH * 0.5f), FVector(PSizeX, PSizeY, PH), 0.0f, EZonePalette::CyanViolet580, LabelPrefix + TEXT("_Tier2Core"));
		AddParapetEdge(FVector2D(PCX - PSizeX * 0.5f + 25.0f, PCY + PSizeY * 0.5f - 25.0f),
			FVector2D(PCX + PSizeX * 0.5f - 25.0f, PCY + PSizeY * 0.5f - 25.0f), Tier2Z, true, Rng, LabelPrefix + TEXT("_TopParapet"));

		// 从一层天台登上二层顶（单跳 95 + 二段跳 195 阶梯，或 JumpPad）
		const float StepSideX = PCX + PSizeX * 0.5f + 115.0f;
		if (ShouldUseRamps(false))
		{
			AddWalkableRamp(FVector2D(Max2D.X - 80.0f, PCY), FVector2D(PCX + PSizeX * 0.5f, PCY), Tier1Z, Tier2Z, 220.0f, LabelPrefix + TEXT("_RoofRamp"));
		}
		else
		{
			AddBox(FVector(StepSideX, PCY - 120.0f, Tier1Z + 47.5f), FVector(190.0f, 190.0f, 95.0f), 0.0f, EZonePalette::Green95, LabelPrefix + TEXT("_Step95"));
			AddBox(FVector(StepSideX, PCY + 120.0f, Tier1Z + 97.5f), FVector(210.0f, 210.0f, 195.0f), 0.0f, EZonePalette::Blue195, LabelPrefix + TEXT("_Step195"));
		}
	}

	if (bAutoSpawnNeon)
	{
		AddMechanism(EZoneMechType::NeonStrip, FVector(CX, Max2D.Y + 12.0f, Tier1Z - 24.0f), 0.0f,
			ENeonColorPreset::CyberCyan, FMath::Clamp(SizeX * 0.45f, 200.0f, 600.0f), LabelPrefix + TEXT("_Neon"));
	}
}
