#include "FloorMistSheet.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace FloorMistConstants
{
	const FName ParamMistColor(TEXT("MistColor"));
	const FName ParamMistOpacity(TEXT("MistOpacity"));
	const FName ParamFadeDistance(TEXT("FadeDistance"));
	const FName ParamNoiseScale(TEXT("NoiseScale"));
	const FName ParamScrollSpeedAU(TEXT("ScrollSpeedAU"));
	const FName ParamScrollSpeedAV(TEXT("ScrollSpeedAV"));
	const FName ParamScrollSpeedBU(TEXT("ScrollSpeedBU"));
	const FName ParamScrollSpeedBV(TEXT("ScrollSpeedBV"));
	constexpr float PlaneExtentCm = 100.0f;
}

AFloorMistSheet::AFloorMistSheet()
{
	PrimaryActorTick.bCanEverTick = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	MistSheetMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MistSheetMesh"));
	MistSheetMesh->SetupAttachment(SceneRoot);
	MistSheetMesh->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	MistSheetMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	MistSheetMesh->SetCastShadow(false);
	MistSheetMesh->SetReceivesDecals(false);
	MistSheetMesh->SetGenerateOverlapEvents(false);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneFinder(TEXT("/Engine/BasicShapes/Plane.Plane"));
	if (PlaneFinder.Succeeded())
	{
		MistSheetMesh->SetStaticMesh(PlaneFinder.Object);
	}

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MistMatFinder(TEXT("/Game/Core/VFX/M_FloorMist_Scroll.M_FloorMist_Scroll"));
	if (MistMatFinder.Succeeded())
	{
		BaseMaterial = MistMatFinder.Object;
		MistSheetMesh->SetMaterial(0, BaseMaterial);
	}
}

void AFloorMistSheet::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyVisualSettings();
}

void AFloorMistSheet::BeginPlay()
{
	Super::BeginPlay();
	ApplyVisualSettings();
}

#if WITH_EDITOR
void AFloorMistSheet::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	ApplyVisualSettings();
}
#endif

void AFloorMistSheet::ApplyVisualSettings()
{
	if (!MistSheetMesh)
	{
		return;
	}

	MistSheetMesh->SetRelativeScale3D(FVector(
		FMath::Max(50.0f, SheetLengthCm) / FloorMistConstants::PlaneExtentCm,
		FMath::Max(50.0f, SheetWidthCm) / FloorMistConstants::PlaneExtentCm,
		1.0f
	));

	UMaterialInterface* TargetMat = BaseMaterial.Get();
	if (!TargetMat)
	{
		TargetMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Core/VFX/M_FloorMist_Scroll.M_FloorMist_Scroll"));
		BaseMaterial = TargetMat;
	}

	if (TargetMat)
	{
		if (!DynamicMaterial || DynamicMaterial->Parent != TargetMat)
		{
			DynamicMaterial = UMaterialInstanceDynamic::Create(TargetMat, this);
		}
		if (DynamicMaterial)
		{
			if (MistSheetMesh->GetMaterial(0) != DynamicMaterial)
			{
				MistSheetMesh->SetMaterial(0, DynamicMaterial);
			}
			DynamicMaterial->SetVectorParameterValue(FloorMistConstants::ParamMistColor, MistColor);
			DynamicMaterial->SetScalarParameterValue(FloorMistConstants::ParamMistOpacity, MistOpacity);
			DynamicMaterial->SetScalarParameterValue(FloorMistConstants::ParamFadeDistance, FadeDistance);
			DynamicMaterial->SetScalarParameterValue(FloorMistConstants::ParamNoiseScale, NoiseScale);
			DynamicMaterial->SetScalarParameterValue(FloorMistConstants::ParamScrollSpeedAU, ScrollSpeedA.X);
			DynamicMaterial->SetScalarParameterValue(FloorMistConstants::ParamScrollSpeedAV, ScrollSpeedA.Y);
			DynamicMaterial->SetScalarParameterValue(FloorMistConstants::ParamScrollSpeedBU, ScrollSpeedB.X);
			DynamicMaterial->SetScalarParameterValue(FloorMistConstants::ParamScrollSpeedBV, ScrollSpeedB.Y);
		}
	}
}
