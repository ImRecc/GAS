// Copyright Epic Games, Inc. All Rights Reserved.

#include "EnemyOnboardingEditorLibrary.h"

#if WITH_EDITOR
#include "AnimGraphNode_BlendListByBool.h"
#include "AnimGraphNode_BlendSpacePlayer.h"
#include "AnimGraphNode_Inertialization.h"
#include "AnimGraphNode_LayeredBoneBlend.h"
#include "AnimGraphNode_Root.h"
#include "AnimGraphNode_RotationOffsetBlendSpace.h"
#include "AnimGraphNode_SaveCachedPose.h"
#include "AnimGraphNode_SequencePlayer.h"
#include "AnimGraphNode_Slot.h"
#include "AnimGraphNode_UseCachedPose.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimCompositeBase.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/BlendSpace.h"
#include "Animation/Skeleton.h"
#include "AnimationGraph.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EnemyAnimBase.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Factories/AnimBlueprintFactory.h"
#include "Factories/AnimMontageFactory.h"
#include "Factories/BlendSpaceFactoryNew.h"
#include "HAL/IConsoleManager.h"
#include "IAssetTools.h"
#include "K2Node_VariableGet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#endif

#if WITH_EDITOR
namespace EnemyOnboardingHelpers
{
	static void SplitAssetPath(const FString& DestAssetPath, FString& OutPackagePath, FString& OutAssetName)
	{
		FString CleanPath = DestAssetPath;
		CleanPath.TrimStartAndEndInline();
		int32 DotIdx = INDEX_NONE;
		if (CleanPath.FindChar(TEXT('.'), DotIdx))
		{
			CleanPath = CleanPath.Left(DotIdx);
		}
		int32 SlashIdx = INDEX_NONE;
		if (CleanPath.FindLastChar(TEXT('/'), SlashIdx))
		{
			OutPackagePath = CleanPath.Left(SlashIdx);
			OutAssetName = CleanPath.Mid(SlashIdx + 1);
		}
		else
		{
			OutPackagePath = TEXT("/Game");
			OutAssetName = CleanPath;
		}
	}

	static FString MakeObjectPath(const FString& DestAssetPath)
	{
		FString PkgPath, AssetName;
		SplitAssetPath(DestAssetPath, PkgPath, AssetName);
		return FString::Printf(TEXT("%s/%s.%s"), *PkgPath, *AssetName, *AssetName);
	}

	template <typename T>
	static T* SpawnAnimNode(UEdGraph* Graph, int32 X, int32 Y)
	{
		T* Node = NewObject<T>(Graph);
		Node->NodePosX = X;
		Node->NodePosY = Y;
		Graph->AddNode(Node, false, false);
		Node->CreateNewGuid();
		Node->PostPlacedNewNode();
		Node->AllocateDefaultPins();
		return Node;
	}

	static void ExposeOptionalPin(UAnimGraphNode_Base* Node, FName PropertyName)
	{
		if (!Node)
		{
			return;
		}
		bool bChanged = false;
		for (FOptionalPinFromProperty& Opt : Node->ShowPinForProperties)
		{
			if (Opt.PropertyName == PropertyName)
			{
				Opt.bShowPin = true;
				bChanged = true;
			}
		}
		if (bChanged)
		{
			Node->ReconstructNode();
		}
	}

	static UEdGraphPin* SpawnVarGetPin(UEdGraph* Graph, FName VarName, int32 X, int32 Y)
	{
		UK2Node_VariableGet* VarNode = NewObject<UK2Node_VariableGet>(Graph);
		VarNode->NodePosX = X;
		VarNode->NodePosY = Y;
		VarNode->VariableReference.SetSelfMember(VarName);
		Graph->AddNode(VarNode, false, false);
		VarNode->CreateNewGuid();
		VarNode->PostPlacedNewNode();
		VarNode->AllocateDefaultPins();
		for (UEdGraphPin* Pin : VarNode->Pins)
		{
			if (Pin && Pin->Direction == EGPD_Output)
			{
				return Pin;
			}
		}
		UE_LOG(LogTemp, Warning, TEXT("[EnemyOnboarding] Failed to create VariableGet output pin for '%s'"), *VarName.ToString());
		return nullptr;
	}

	static UEdGraphPin* FindPinSafe(UEdGraphNode* Node, EEdGraphPinDirection Dir, std::initializer_list<const TCHAR*> Candidates)
	{
		if (!Node)
		{
			return nullptr;
		}
		for (const TCHAR* Cand : Candidates)
		{
			for (UEdGraphPin* Pin : Node->Pins)
			{
				if (Pin && Pin->Direction == Dir && Pin->PinName.ToString().Equals(Cand, ESearchCase::IgnoreCase))
				{
					return Pin;
				}
			}
		}
		if (Candidates.size() == 0)
		{
			for (UEdGraphPin* Pin : Node->Pins)
			{
				if (Pin && Pin->Direction == Dir)
				{
					return Pin;
				}
			}
		}
		UE_LOG(LogTemp, Warning, TEXT("[EnemyOnboarding] Pin not found on node '%s' (dir=%d)"), *Node->GetName(), static_cast<int32>(Dir));
		return nullptr;
	}

	static bool TryLink(UEdGraphPin* OutPin, UEdGraphPin* InPin, const TCHAR* DebugLabel)
	{
		if (!OutPin || !InPin)
		{
			UE_LOG(LogTemp, Warning, TEXT("[EnemyOnboarding] Null pin when linking '%s'"), DebugLabel);
			return false;
		}
		OutPin->MakeLinkTo(InPin);
		return true;
	}

	static void SetBlendListInertialization(UAnimGraphNode_BlendListByBool* BlendNode)
	{
		if (!BlendNode)
		{
			return;
		}
		if (FProperty* Prop = FAnimNode_BlendListBase::StaticStruct()->FindPropertyByName(TEXT("TransitionType")))
		{
			void* ValPtr = Prop->ContainerPtrToValuePtr<void>(&BlendNode->Node);
			if (FEnumProperty* EnumProp = CastField<FEnumProperty>(Prop))
			{
				if (FNumericProperty* Under = EnumProp->GetUnderlyingProperty())
				{
					Under->SetIntPropertyValue(ValPtr, static_cast<int64>(EBlendListTransitionType::Inertialization));
				}
			}
			else if (FByteProperty* ByteProp = CastField<FByteProperty>(Prop))
			{
				ByteProp->SetPropertyValue(ValPtr, static_cast<uint8>(EBlendListTransitionType::Inertialization));
			}
		}
	}

	static bool SaveAssetPackage(UObject* Asset)
	{
		if (!Asset)
		{
			return false;
		}
		UPackage* Pkg = Asset->GetOutermost();
		if (!Pkg)
		{
			return false;
		}
		FString Filename;
		if (!FPackageName::TryConvertLongPackageNameToFilename(Pkg->GetName(), Filename, FPackageName::GetAssetPackageExtension()))
		{
			UE_LOG(LogTemp, Error, TEXT("[Phase1Anim] Failed to resolve filename for package '%s'"), *Pkg->GetName());
			return false;
		}
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.Error = GError;
		const bool bSaved = UPackage::SavePackage(Pkg, Asset, *Filename, SaveArgs);
		UE_LOG(LogTemp, Log, TEXT("[Phase1Anim] Save '%s' -> %s"), *Pkg->GetName(), bSaved ? TEXT("OK") : TEXT("FAIL"));
		return bSaved;
	}

	static FEnemyBS2DSampleSpec MakeBSSpec(UAnimSequence* Seq, float DirDeg, float Speed)
	{
		FEnemyBS2DSampleSpec Spec;
		Spec.Sequence = Seq;
		Spec.DirectionDeg = DirDeg;
		Spec.Speed = Speed;
		return Spec;
	}
}
#endif

bool UEnemyOnboardingEditorLibrary::AddOrCopySocketToSkeleton(
	USkeleton* Skeleton,
	FName NewSocketName,
	FName SourceSocketOrBoneName,
	FVector ExtraLocationOffset,
	FRotator ExtraRotationOffset)
{
#if WITH_EDITOR
	if (!Skeleton || NewSocketName.IsNone() || SourceSocketOrBoneName.IsNone())
	{
		UE_LOG(LogTemp, Error, TEXT("[EnemyOnboarding] AddOrCopySocketToSkeleton: invalid arguments."));
		return false;
	}

	FName TargetBone = NAME_None;
	FVector RelLoc = FVector::ZeroVector;
	FRotator RelRot = FRotator::ZeroRotator;
	FVector RelScale = FVector::OneVector;

	if (const USkeletalMeshSocket* SrcSocket = Skeleton->FindSocket(SourceSocketOrBoneName))
	{
		TargetBone = SrcSocket->BoneName;
		RelLoc = SrcSocket->RelativeLocation;
		RelRot = SrcSocket->RelativeRotation;
		RelScale = SrcSocket->RelativeScale;
	}
	else if (Skeleton->GetReferenceSkeleton().FindBoneIndex(SourceSocketOrBoneName) != INDEX_NONE)
	{
		TargetBone = SourceSocketOrBoneName;
	}
	else
	{
		UE_LOG(LogTemp, Error, TEXT("[EnemyOnboarding] Source socket/bone '%s' not found on Skeleton '%s'."),
			*SourceSocketOrBoneName.ToString(), *Skeleton->GetName());
		return false;
	}

	Skeleton->Modify();
	USkeletalMeshSocket* DestSocket = Skeleton->FindSocket(NewSocketName);
	if (!DestSocket)
	{
		DestSocket = NewObject<USkeletalMeshSocket>(Skeleton);
		DestSocket->SocketName = NewSocketName;
		Skeleton->Sockets.Add(DestSocket);
	}

	DestSocket->Modify();
	DestSocket->BoneName = TargetBone;
	DestSocket->RelativeLocation = RelLoc + ExtraLocationOffset;
	DestSocket->RelativeRotation = (RelRot + ExtraRotationOffset).GetNormalized();
	DestSocket->RelativeScale = RelScale;
	Skeleton->MarkPackageDirty();
	return true;
#else
	return false;
#endif
}

UAnimMontage* UEnemyOnboardingEditorLibrary::CreateOrUpdateAnimMontageFromSequence(
	UAnimSequence* Sequence,
	FName SlotName,
	bool bEnableAutoBlendOut,
	const FString& DestAssetPath,
	bool bAllowAdditiveInDefaultSlot)
{
#if WITH_EDITOR
	if (!Sequence || !Sequence->GetSkeleton())
	{
		UE_LOG(LogTemp, Error, TEXT("[EnemyOnboarding] CreateOrUpdateAnimMontageFromSequence: Sequence or Skeleton is null."));
		return nullptr;
	}

	// 修订 2（P0）硬拦截：严禁将 Additive 动画误塞进全姿态 DefaultSlot，防止骨骼扭曲折叠
	const bool bIsAdditive = Sequence->GetAdditiveAnimType() != AAT_None;
	if (bIsAdditive && SlotName == FName(TEXT("DefaultSlot")) && !bAllowAdditiveInDefaultSlot)
	{
		UE_LOG(LogTemp, Error,
			TEXT("[EnemyOnboarding] BLOCKED! Additive AnimSequence '%s' (%d) cannot be placed in DefaultSlot! Use HitReactAdditive slot or an AAT_None sequence (Knock*/Stun*)."),
			*Sequence->GetName(), static_cast<int32>(Sequence->GetAdditiveAnimType()));
		return nullptr;
	}

	const FString ObjPath = EnemyOnboardingHelpers::MakeObjectPath(DestAssetPath);
	UAnimMontage* Montage = LoadObject<UAnimMontage>(nullptr, *ObjPath);
	if (!Montage)
	{
		FString PkgPath, AssetName;
		EnemyOnboardingHelpers::SplitAssetPath(DestAssetPath, PkgPath, AssetName);
		UAnimMontageFactory* Factory = NewObject<UAnimMontageFactory>();
		Factory->TargetSkeleton = Sequence->GetSkeleton();
		Factory->SourceAnimation = Sequence;
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
		Montage = Cast<UAnimMontage>(AssetTools.CreateAsset(AssetName, PkgPath, UAnimMontage::StaticClass(), Factory));
	}
	if (!Montage)
	{
		UE_LOG(LogTemp, Error, TEXT("[EnemyOnboarding] Failed to create/load AnimMontage at '%s'."), *DestAssetPath);
		return nullptr;
	}

	Montage->Modify();
	Montage->SetSkeleton(Sequence->GetSkeleton());
	Montage->SlotAnimTracks.Reset();

	FSlotAnimationTrack& Track = Montage->AddSlot(SlotName.IsNone() ? FName(TEXT("DefaultSlot")) : SlotName);
	FAnimSegment Seg;
	Seg.SetAnimReference(Sequence, true);
	Seg.StartPos = 0.0f;
	Seg.AnimStartTime = 0.0f;
	Seg.AnimEndTime = FMath::Max(0.033f, Sequence->GetPlayLength());
	Seg.AnimPlayRate = 1.0f;
	Seg.LoopingCount = 1;
	Track.AnimTrack.AnimSegments.Add(Seg);

	Montage->bEnableAutoBlendOut = bEnableAutoBlendOut;
	Montage->BlendIn.SetBlendTime(bEnableAutoBlendOut ? 0.10f : 0.08f);
	Montage->BlendOut.SetBlendTime(bEnableAutoBlendOut ? 0.15f : 0.05f);

	if (Montage->CompositeSections.Num() == 0)
	{
		Montage->AddAnimCompositeSection(FName(TEXT("Default")), 0.0f);
	}
	else
	{
		Montage->CompositeSections[0].SectionName = FName(TEXT("Default"));
		Montage->CompositeSections[0].SetTime(0.0f);
	}

	Montage->CalculateSequenceLength();
	Montage->PostEditChange();
	Montage->MarkPackageDirty();
	return Montage;
#else
	return nullptr;
#endif
}

UBlendSpace* UEnemyOnboardingEditorLibrary::CreateOrUpdateLocomotionBlendSpace2D(
	USkeleton* Skeleton,
	const TArray<FEnemyBS2DSampleSpec>& Samples,
	const FString& DestAssetPath,
	float MaxSpeed)
{
#if WITH_EDITOR
	if (!Skeleton || Samples.Num() == 0)
	{
		UE_LOG(LogTemp, Error, TEXT("[EnemyOnboarding] CreateOrUpdateLocomotionBlendSpace2D: invalid Skeleton or empty Samples."));
		return nullptr;
	}

	const FString ObjPath = EnemyOnboardingHelpers::MakeObjectPath(DestAssetPath);
	UBlendSpace* BS = LoadObject<UBlendSpace>(nullptr, *ObjPath);
	if (!BS)
	{
		FString PkgPath, AssetName;
		EnemyOnboardingHelpers::SplitAssetPath(DestAssetPath, PkgPath, AssetName);
		UBlendSpaceFactoryNew* Factory = NewObject<UBlendSpaceFactoryNew>();
		Factory->TargetSkeleton = Skeleton;
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
		BS = Cast<UBlendSpace>(AssetTools.CreateAsset(AssetName, PkgPath, UBlendSpace::StaticClass(), Factory));
	}
	if (!BS)
	{
		UE_LOG(LogTemp, Error, TEXT("[EnemyOnboarding] Failed to create/load BlendSpace at '%s'."), *DestAssetPath);
		return nullptr;
	}

	BS->Modify();
	BS->SetSkeleton(Skeleton);

	FBlendParameter& ParamX = const_cast<FBlendParameter&>(BS->GetBlendParameter(0));
	ParamX.DisplayName = TEXT("Direction");
	ParamX.Min = -180.0f;
	ParamX.Max = 180.0f;
	ParamX.GridNum = 4;
	ParamX.bWrapInput = true;

	FBlendParameter& ParamY = const_cast<FBlendParameter&>(BS->GetBlendParameter(1));
	ParamY.DisplayName = TEXT("Speed");
	ParamY.Min = 0.0f;
	ParamY.Max = FMath::Max(100.0f, MaxSpeed);
	ParamY.GridNum = 4;
	ParamY.bWrapInput = false;

	BS->TargetWeightInterpolationSpeedPerSec = 14.0f;

	while (BS->GetNumberOfBlendSamples() > 0)
	{
		BS->DeleteSample(BS->GetNumberOfBlendSamples() - 1);
	}

	for (const FEnemyBS2DSampleSpec& Spec : Samples)
	{
		if (Spec.Sequence)
		{
			BS->AddSample(Spec.Sequence, FVector(Spec.DirectionDeg, Spec.Speed, 0.0f));
		}
	}

	BS->ValidateSampleData();
	BS->ResampleData();
	BS->PostEditChange();
	BS->MarkPackageDirty();
	return BS;
#else
	return nullptr;
#endif
}

UAnimBlueprint* UEnemyOnboardingEditorLibrary::BuildUnifiedEnemyAnimTemplate(const FString& DestAssetPath)
{
#if WITH_EDITOR
	const FString ObjPath = EnemyOnboardingHelpers::MakeObjectPath(DestAssetPath);
	UAnimBlueprint* AnimBP = LoadObject<UAnimBlueprint>(nullptr, *ObjPath);
	if (!AnimBP)
	{
		FString PkgPath, AssetName;
		EnemyOnboardingHelpers::SplitAssetPath(DestAssetPath, PkgPath, AssetName);
		UAnimBlueprintFactory* Factory = NewObject<UAnimBlueprintFactory>();
		Factory->BlueprintType = BPTYPE_Normal;
		Factory->ParentClass = UEnemyMasterAnimInstance::StaticClass();
		Factory->TargetSkeleton = nullptr;
		Factory->bTemplate = true;
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
		AnimBP = Cast<UAnimBlueprint>(AssetTools.CreateAsset(AssetName, PkgPath, UAnimBlueprint::StaticClass(), Factory));
	}
	if (!AnimBP)
	{
		UE_LOG(LogTemp, Error, TEXT("[EnemyOnboarding] Failed to create/load AnimBlueprintTemplate at '%s'."), *DestAssetPath);
		return nullptr;
	}

	AnimBP->bIsTemplate = true;
	if (AnimBP->ParentClass != UEnemyMasterAnimInstance::StaticClass())
	{
		AnimBP->ParentClass = UEnemyMasterAnimInstance::StaticClass();
	}

	UAnimationGraph* AnimGraph = nullptr;
	for (UEdGraph* G : AnimBP->FunctionGraphs)
	{
		if (UAnimationGraph* AG = Cast<UAnimationGraph>(G))
		{
			AnimGraph = AG;
			break;
		}
	}
	if (!AnimGraph)
	{
		UE_LOG(LogTemp, Error, TEXT("[EnemyOnboarding] AnimGraph not found in template '%s'."), *DestAssetPath);
		return nullptr;
	}

	UAnimGraphNode_Root* RootNode = nullptr;
	TArray<UEdGraphNode*> ToRemove;
	for (UEdGraphNode* Node : AnimGraph->Nodes)
	{
		if (UAnimGraphNode_Root* RN = Cast<UAnimGraphNode_Root>(Node))
		{
			RootNode = RN;
		}
		else if (Node)
		{
			ToRemove.Add(Node);
		}
	}
	for (UEdGraphNode* Node : ToRemove)
	{
		AnimGraph->RemoveNode(Node);
	}
	if (!RootNode)
	{
		RootNode = EnemyOnboardingHelpers::SpawnAnimNode<UAnimGraphNode_Root>(AnimGraph, 1900, 0);
	}
	else
	{
		RootNode->NodePosX = 1900;
		RootNode->NodePosY = 0;
	}

	using namespace EnemyOnboardingHelpers;

	// 1. 底层移动骨架：Idle <-> 2D LocomotionBS <-> FallLoop -> SaveCachedPose 'LocoPose'
	UAnimGraphNode_SequencePlayer* SeqIdle = SpawnAnimNode<UAnimGraphNode_SequencePlayer>(AnimGraph, -900, 120);
	SeqIdle->Node.SetLoopAnimation(true);
	ExposeOptionalPin(SeqIdle, FName(TEXT("Sequence")));
	TryLink(SpawnVarGetPin(AnimGraph, FName(TEXT("ActiveIdleAnim")), -1180, 140),
		FindPinSafe(SeqIdle, EGPD_Input, { TEXT("Sequence") }), TEXT("Idle.Sequence"));

	UAnimGraphNode_BlendSpacePlayer* BSLoco = SpawnAnimNode<UAnimGraphNode_BlendSpacePlayer>(AnimGraph, -900, -140);
	BSLoco->Node.SetLoop(true);
	BSLoco->Node.SetResetPlayTimeWhenBlendSpaceChanges(false);
	ExposeOptionalPin(BSLoco, FName(TEXT("BlendSpace")));
	ExposeOptionalPin(BSLoco, FName(TEXT("PlayRate")));
	TryLink(SpawnVarGetPin(AnimGraph, FName(TEXT("ActiveLocomotionBS")), -1180, -220),
		FindPinSafe(BSLoco, EGPD_Input, { TEXT("BlendSpace") }), TEXT("BSLoco.BlendSpace"));
	TryLink(SpawnVarGetPin(AnimGraph, FName(TEXT("DirectionAngleDeg")), -1180, -160),
		FindPinSafe(BSLoco, EGPD_Input, { TEXT("X") }), TEXT("BSLoco.X"));
	TryLink(SpawnVarGetPin(AnimGraph, FName(TEXT("GroundSpeed")), -1180, -100),
		FindPinSafe(BSLoco, EGPD_Input, { TEXT("Y") }), TEXT("BSLoco.Y"));
	TryLink(SpawnVarGetPin(AnimGraph, FName(TEXT("LocomotionPlayRate")), -1180, -40),
		FindPinSafe(BSLoco, EGPD_Input, { TEXT("PlayRate") }), TEXT("BSLoco.PlayRate"));

	UAnimGraphNode_BlendListByBool* BlendIdleMove = SpawnAnimNode<UAnimGraphNode_BlendListByBool>(AnimGraph, -520, 20);
	SetBlendListInertialization(BlendIdleMove);
	TArray<float>& IdleMoveBlendTimes = const_cast<TArray<float>&>(BlendIdleMove->Node.GetBlendTimes());
	if (IdleMoveBlendTimes.Num() >= 2)
	{
		IdleMoveBlendTimes[0] = 0.15f;
		IdleMoveBlendTimes[1] = 0.18f;
	}
	TryLink(FindPinSafe(BSLoco, EGPD_Output, {}),
		FindPinSafe(BlendIdleMove, EGPD_Input, { TEXT("BlendPose_0") }), TEXT("BlendIdleMove.TruePose"));
	TryLink(FindPinSafe(SeqIdle, EGPD_Output, {}),
		FindPinSafe(BlendIdleMove, EGPD_Input, { TEXT("BlendPose_1") }), TEXT("BlendIdleMove.FalsePose"));
	TryLink(SpawnVarGetPin(AnimGraph, FName(TEXT("bShouldMove")), -760, 260),
		FindPinSafe(BlendIdleMove, EGPD_Input, { TEXT("bActiveValue") }), TEXT("BlendIdleMove.bShouldMove"));

	UAnimGraphNode_SequencePlayer* SeqFall = SpawnAnimNode<UAnimGraphNode_SequencePlayer>(AnimGraph, -520, -240);
	SeqFall->Node.SetLoopAnimation(true);
	ExposeOptionalPin(SeqFall, FName(TEXT("Sequence")));
	TryLink(SpawnVarGetPin(AnimGraph, FName(TEXT("ActiveFallLoopAnim")), -760, -260),
		FindPinSafe(SeqFall, EGPD_Input, { TEXT("Sequence") }), TEXT("SeqFall.Sequence"));

	UAnimGraphNode_BlendListByBool* BlendAirGround = SpawnAnimNode<UAnimGraphNode_BlendListByBool>(AnimGraph, -200, -40);
	SetBlendListInertialization(BlendAirGround);
	TArray<float>& AirGroundBlendTimes = const_cast<TArray<float>&>(BlendAirGround->Node.GetBlendTimes());
	if (AirGroundBlendTimes.Num() >= 2)
	{
		AirGroundBlendTimes[0] = 0.12f;
		AirGroundBlendTimes[1] = 0.15f;
	}
	TryLink(FindPinSafe(SeqFall, EGPD_Output, {}),
		FindPinSafe(BlendAirGround, EGPD_Input, { TEXT("BlendPose_0") }), TEXT("BlendAirGround.TruePose"));
	TryLink(FindPinSafe(BlendIdleMove, EGPD_Output, {}),
		FindPinSafe(BlendAirGround, EGPD_Input, { TEXT("BlendPose_1") }), TEXT("BlendAirGround.FalsePose"));
	TryLink(SpawnVarGetPin(AnimGraph, FName(TEXT("bIsAirborne")), -420, 220),
		FindPinSafe(BlendAirGround, EGPD_Input, { TEXT("bActiveValue") }), TEXT("BlendAirGround.bIsAirborne"));

	UAnimGraphNode_SaveCachedPose* SaveLoco = SpawnAnimNode<UAnimGraphNode_SaveCachedPose>(AnimGraph, 120, -40);
	SaveLoco->CacheName = TEXT("LocoPose");
	TryLink(FindPinSafe(BlendAirGround, EGPD_Output, {}),
		FindPinSafe(SaveLoco, EGPD_Input, { TEXT("Pose") }), TEXT("SaveLoco.Pose"));

	// 2. 上半身开火叠层（spine_01 + 必勾 Mesh Space Rotation Blend！）
	UAnimGraphNode_UseCachedPose* UseLocoBase = SpawnAnimNode<UAnimGraphNode_UseCachedPose>(AnimGraph, 340, -100);
	UseLocoBase->SaveCachedPoseNode = SaveLoco;
	UseLocoBase->ReconstructNode();

	UAnimGraphNode_UseCachedPose* UseLocoUpper = SpawnAnimNode<UAnimGraphNode_UseCachedPose>(AnimGraph, 260, 120);
	UseLocoUpper->SaveCachedPoseNode = SaveLoco;
	UseLocoUpper->ReconstructNode();

	UAnimGraphNode_Slot* SlotUpper = SpawnAnimNode<UAnimGraphNode_Slot>(AnimGraph, 480, 120);
	SlotUpper->Node.SlotName = FName(TEXT("UpperBody"));
	TryLink(FindPinSafe(UseLocoUpper, EGPD_Output, {}),
		FindPinSafe(SlotUpper, EGPD_Input, { TEXT("Source") }), TEXT("SlotUpper.Source"));

	UAnimGraphNode_LayeredBoneBlend* LayeredUpper = SpawnAnimNode<UAnimGraphNode_LayeredBoneBlend>(AnimGraph, 760, 0);
	LayeredUpper->Node.BlendMode = ELayeredBoneBlendMode::BranchFilter;
	LayeredUpper->Node.bMeshSpaceRotationBlend = true; // 修订 5：防止横移/倒退扭胯带歪上半身枪口
	LayeredUpper->Node.LayerSetup.Reset();
	FInputBlendPose BlendPoseCfg;
	FBranchFilter SpineFilter;
	SpineFilter.BoneName = FName(TEXT("spine_01"));
	SpineFilter.BlendDepth = 0;
	BlendPoseCfg.BranchFilters.Add(SpineFilter);
	LayeredUpper->Node.LayerSetup.Add(BlendPoseCfg);
	TryLink(FindPinSafe(UseLocoBase, EGPD_Output, {}),
		FindPinSafe(LayeredUpper, EGPD_Input, { TEXT("BasePose") }), TEXT("LayeredUpper.BasePose"));
	TryLink(FindPinSafe(SlotUpper, EGPD_Output, {}),
		FindPinSafe(LayeredUpper, EGPD_Input, { TEXT("BlendPoses_0") }), TEXT("LayeredUpper.BlendPoses_0"));

	// 3. 动态瞄准偏移（AimYaw/AimPitch + AimOffsetAlpha，死亡/硬直自动归 0）
	UAnimGraphNode_RotationOffsetBlendSpace* AimOffset = SpawnAnimNode<UAnimGraphNode_RotationOffsetBlendSpace>(AnimGraph, 1080, 0);
	ExposeOptionalPin(AimOffset, FName(TEXT("BlendSpace")));
	TryLink(FindPinSafe(LayeredUpper, EGPD_Output, {}),
		FindPinSafe(AimOffset, EGPD_Input, { TEXT("BasePose") }), TEXT("AimOffset.BasePose"));
	TryLink(SpawnVarGetPin(AnimGraph, FName(TEXT("ActiveAimOffsetBS")), 840, 210),
		FindPinSafe(AimOffset, EGPD_Input, { TEXT("BlendSpace") }), TEXT("AimOffset.BlendSpace"));
	TryLink(SpawnVarGetPin(AnimGraph, FName(TEXT("AimYaw")), 840, 260),
		FindPinSafe(AimOffset, EGPD_Input, { TEXT("X") }), TEXT("AimOffset.X"));
	TryLink(SpawnVarGetPin(AnimGraph, FName(TEXT("AimPitch")), 840, 310),
		FindPinSafe(AimOffset, EGPD_Input, { TEXT("Y") }), TEXT("AimOffset.Y"));
	TryLink(SpawnVarGetPin(AnimGraph, FName(TEXT("AimOffsetAlpha")), 840, 360),
		FindPinSafe(AimOffset, EGPD_Input, { TEXT("Alpha") }), TEXT("AimOffset.Alpha"));

	// 4. 轻受击 Additive 槽（UE5 SlotEvaluatePose 原生分流 LocalSpaceBase 与 RotationOffsetMeshSpace！）
	UAnimGraphNode_Slot* SlotHitAdd = SpawnAnimNode<UAnimGraphNode_Slot>(AnimGraph, 1380, 0);
	SlotHitAdd->Node.SlotName = FName(TEXT("HitReactAdditive"));
	TryLink(FindPinSafe(AimOffset, EGPD_Output, {}),
		FindPinSafe(SlotHitAdd, EGPD_Input, { TEXT("Source") }), TEXT("SlotHitAdd.Source"));

	// 5. 全身强接管总闸 DefaultSlot（重硬直/死亡/全身横扫，0 LegIK）
	UAnimGraphNode_Slot* SlotDefault = SpawnAnimNode<UAnimGraphNode_Slot>(AnimGraph, 1640, 0);
	SlotDefault->Node.SlotName = FName(TEXT("DefaultSlot"));
	TryLink(FindPinSafe(SlotHitAdd, EGPD_Output, {}),
		FindPinSafe(SlotDefault, EGPD_Input, { TEXT("Source") }), TEXT("SlotDefault.Source"));

	// 6. 显式 Inertialization 惯性混合节点（配合 BlendList TransitionType=Inertialization 消除僵硬滞后）
	UAnimGraphNode_Inertialization* InertNode = SpawnAnimNode<UAnimGraphNode_Inertialization>(AnimGraph, 1880, 0);
	RootNode->NodePosX = 2140;
	TryLink(FindPinSafe(SlotDefault, EGPD_Output, {}),
		FindPinSafe(InertNode, EGPD_Input, { TEXT("Source") }), TEXT("InertNode.Source"));
	TryLink(FindPinSafe(InertNode, EGPD_Output, {}),
		FindPinSafe(RootNode, EGPD_Input, { TEXT("Result") }), TEXT("Root.Result"));

	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(AnimBP);
	FKismetEditorUtilities::CompileBlueprint(AnimBP);
	AnimBP->MarkPackageDirty();
	return AnimBP;
#else
	return nullptr;
#endif
}

UAnimBlueprint* UEnemyOnboardingEditorLibrary::CreateChildEnemyAnimBlueprint(
	UAnimBlueprint* TemplateBP,
	USkeleton* TargetSkeleton,
	const FString& DestAssetPath)
{
#if WITH_EDITOR
	if (!TemplateBP || !TemplateBP->GeneratedClass || !TargetSkeleton)
	{
		UE_LOG(LogTemp, Error, TEXT("[EnemyOnboarding] CreateChildEnemyAnimBlueprint: invalid TemplateBP or TargetSkeleton."));
		return nullptr;
	}

	const FString ObjPath = EnemyOnboardingHelpers::MakeObjectPath(DestAssetPath);
	UAnimBlueprint* ChildBP = LoadObject<UAnimBlueprint>(nullptr, *ObjPath);
	if (!ChildBP)
	{
		FString PkgPath, AssetName;
		EnemyOnboardingHelpers::SplitAssetPath(DestAssetPath, PkgPath, AssetName);
		UAnimBlueprintFactory* Factory = NewObject<UAnimBlueprintFactory>();
		Factory->BlueprintType = BPTYPE_Normal;
		Factory->ParentClass = TemplateBP->GeneratedClass;
		Factory->TargetSkeleton = TargetSkeleton;
		Factory->bTemplate = false;
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
		ChildBP = Cast<UAnimBlueprint>(AssetTools.CreateAsset(AssetName, PkgPath, UAnimBlueprint::StaticClass(), Factory));
	}
	if (!ChildBP)
	{
		UE_LOG(LogTemp, Error, TEXT("[EnemyOnboarding] Failed to create/load child AnimBP at '%s'."), *DestAssetPath);
		return nullptr;
	}

	ChildBP->TargetSkeleton = TargetSkeleton;
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(ChildBP);
	FKismetEditorUtilities::CompileBlueprint(ChildBP);
	ChildBP->MarkPackageDirty();
	return ChildBP;
#else
	return nullptr;
#endif
}

bool UEnemyOnboardingEditorLibrary::SetSkeletalMeshMinLOD(USkeletalMesh* Mesh, int32 MinLODIndex)
{
#if WITH_EDITOR
	if (!Mesh)
	{
		return false;
	}
	Mesh->Modify();
	Mesh->SetMinLod(FPerPlatformInt(MinLODIndex));
	Mesh->SetMinLodIdx(MinLODIndex);
	Mesh->PostEditChange();
	Mesh->MarkPackageDirty();
	return true;
#else
	return false;
#endif
}

bool UEnemyOnboardingEditorLibrary::BindPhysicalMaterialToPhysicsAsset(UPhysicsAsset* PhysAsset, UPhysicalMaterial* PhysMat)
{
#if WITH_EDITOR
	if (!PhysAsset || !PhysMat)
	{
		return false;
	}
	PhysAsset->Modify();
	int32 UpdatedCount = 0;
	for (USkeletalBodySetup* Setup : PhysAsset->SkeletalBodySetups)
	{
		if (Setup)
		{
			Setup->Modify();
			Setup->PhysMaterial = PhysMat;
			UpdatedCount++;
		}
	}
	PhysAsset->MarkPackageDirty();
	UE_LOG(LogTemp, Display, TEXT("[EnemyOnboarding] Bound PhysMaterial '%s' to %d body setups on '%s'."),
		*PhysMat->GetName(), UpdatedCount, *PhysAsset->GetName());
	return UpdatedCount > 0;
#else
	return false;
#endif
}

bool UEnemyOnboardingEditorLibrary::ApplyPhase1AnimAndToiletBotUpgrade()
{
#if WITH_EDITOR
	using namespace EnemyOnboardingHelpers;
	bool bAllOK = true;

	// 1. 重建 ABPT_Enemy_Unified（插入 Inertialization + BlendList Inertialization + bResetPlayTime=false）
	UAnimBlueprint* TemplateBP = BuildUnifiedEnemyAnimTemplate(TEXT("/Game/Core/botAnim/Master/ABPT_Enemy_Unified"));
	if (!TemplateBP)
	{
		UE_LOG(LogTemp, Error, TEXT("[Phase1Anim] Failed to rebuild ABPT_Enemy_Unified."));
		return false;
	}
	bAllOK &= SaveAssetPackage(TemplateBP);

	const TCHAR* ChildAnimBPs[] = {
		TEXT("/Game/Core/botAnim/Paragon/Wraith/ABP_Bot_Wraith.ABP_Bot_Wraith"),
		TEXT("/Game/Core/botAnim/Paragon/GRIMexe/ABP_Bot_GRIMexe.ABP_Bot_GRIMexe"),
		TEXT("/Game/Core/botAnim/Paragon/Murdock/ABP_Bot_Murdock.ABP_Bot_Murdock")
	};
	for (const TCHAR* Path : ChildAnimBPs)
	{
		if (UAnimBlueprint* ChildBP = LoadObject<UAnimBlueprint>(nullptr, Path))
		{
			FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(ChildBP);
			FKismetEditorUtilities::CompileBlueprint(ChildBP);
			bAllOK &= SaveAssetPackage(ChildBP);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("[Phase1Anim] Child AnimBP not found: %s"), Path);
			bAllOK = false;
		}
	}

	// 2. 提升现役 BlendSpace 权重插值速率至 14.0f
	const TCHAR* ExistingBSPaths[] = {
		TEXT("/Game/Core/botAnim/Paragon/Wraith/BS_Wraith_Locomotion.BS_Wraith_Locomotion"),
		TEXT("/Game/ParagonGRIMexe/Characters/Heroes/GRIM/Animations/Blendspaces/GRIM_Locomotion_BS.GRIM_Locomotion_BS"),
		TEXT("/Game/ParagonMurdock/Characters/Heroes/Murdock/Animations/BlendSpaces/Murdock_Locomotion_BS.Murdock_Locomotion_BS"),
		TEXT("/Game/Core/botAnim/小机器人/bs_ttBotWalkRun.bs_ttBotWalkRun")
	};
	for (const TCHAR* BSPath : ExistingBSPaths)
	{
		if (UBlendSpace* BS = LoadObject<UBlendSpace>(nullptr, BSPath))
		{
			BS->Modify();
			BS->TargetWeightInterpolationSpeedPerSec = 14.0f;
			BS->PostEditChange();
			BS->MarkPackageDirty();
			bAllOK &= SaveAssetPackage(BS);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("[Phase1Anim] BlendSpace not found: %s"), BSPath);
			bAllOK = false;
		}
	}

	// 3. 确保 DA_AnimProfile_Wraith 配置了 AutoFire 快射回退序列
	if (UEnemyAnimProfileData* WraithProfile = LoadObject<UEnemyAnimProfileData>(
			nullptr, TEXT("/Game/Core/botAnim/Paragon/Wraith/DA_AnimProfile_Wraith.DA_AnimProfile_Wraith")))
	{
		if (UAnimSequence* FastFire = LoadObject<UAnimSequence>(
				nullptr, TEXT("/Game/ParagonWraith/Characters/Heroes/Wraith/Animations/Fire_A_Fast_V1.Fire_A_Fast_V1")))
		{
			const FGameplayTag AutoFireTag = FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.AutoFire"), false);
			if (AutoFireTag.IsValid())
			{
				WraithProfile->Modify();
				WraithProfile->ActionSequenceFallbacks.Add(AutoFireTag, FastFire);
				WraithProfile->MarkPackageDirty();
				bAllOK &= SaveAssetPackage(WraithProfile);
			}
		}
	}

	// 4. 给 ToiletMech 共享 Skeleton 写入标准插槽
	USkeleton* ToiletSkel = LoadObject<USkeleton>(
		nullptr, TEXT("/Game/SciFi_ToiletMech/Mesh/SKEL_SciFi_ToiletMech_Skeleton.SKEL_SciFi_ToiletMech_Skeleton"));
	if (!ToiletSkel)
	{
		UE_LOG(LogTemp, Error, TEXT("[Phase1Anim] ToiletMech Skeleton not found."));
		return false;
	}

	const FName MuzzleParent = (ToiletSkel->GetReferenceSkeleton().FindBoneIndex(FName("weapon_r")) != INDEX_NONE)
		? FName("weapon_r")
		: FName("hand_r");
	bAllOK &= AddOrCopySocketToSkeleton(ToiletSkel, FName("Socket_Muzzle"), MuzzleParent, FVector(45.0f, 0.0f, 10.0f));
	bAllOK &= AddOrCopySocketToSkeleton(ToiletSkel, FName("Socket_Weakspot"), FName("head"), FVector(0.0f, 0.0f, 12.0f));
	bAllOK &= AddOrCopySocketToSkeleton(ToiletSkel, FName("Socket_CoreVFX"), FName("spine_02"));
	bAllOK &= SaveAssetPackage(ToiletSkel);

	auto LoadSeq = [](const TCHAR* Name) -> UAnimSequence*
	{
		const FString FullPath = FString::Printf(TEXT("/Game/SciFi_ToiletMech/Animation/%s.%s"), Name, Name);
		UAnimSequence* Seq = LoadObject<UAnimSequence>(nullptr, *FullPath);
		if (!Seq)
		{
			UE_LOG(LogTemp, Warning, TEXT("[Phase1Anim] Missing ToiletMech seq: %s"), *FullPath);
		}
		return Seq;
	};

	UAnimSequence* Idle2 = LoadSeq(TEXT("Anim_SciFi_ToiletMech_Idle2"));
	UAnimSequence* Idle3 = LoadSeq(TEXT("Anim_SciFi_ToiletMech_Idle3"));
	UAnimSequence* WalkF = LoadSeq(TEXT("Anim_SciFi_ToiletMech_Walk_F"));
	UAnimSequence* WalkB = LoadSeq(TEXT("Anim_SciFi_ToiletMech_Walk_B"));
	UAnimSequence* WalkL = LoadSeq(TEXT("Anim_SciFi_ToiletMech_Walk_L"));
	UAnimSequence* WalkR = LoadSeq(TEXT("Anim_SciFi_ToiletMech_Walk_R"));
	UAnimSequence* RunSeq = LoadSeq(TEXT("Anim_SciFi_ToiletMech_Run"));

	UAnimSequence* WalkFShoot = LoadSeq(TEXT("Anim_SciFi_ToiletMech_Walk_F_Shoot"));
	UAnimSequence* WalkBShoot = LoadSeq(TEXT("Anim_SciFi_ToiletMech_Walk_B_Shoot"));
	UAnimSequence* WalkLShoot = LoadSeq(TEXT("Anim_SciFi_ToiletMech_Walk_L_Shoot"));
	UAnimSequence* WalkRShoot = LoadSeq(TEXT("Anim_SciFi_ToiletMech_Walk_R_Shoot"));

	UAnimSequence* JumpStart = LoadSeq(TEXT("Anim_SciFi_ToiletMech_JumpStart"));
	UAnimSequence* JumpLoop = LoadSeq(TEXT("Anim_SciFi_ToiletMech_JumpLoop"));
	UAnimSequence* JumpEnd = LoadSeq(TEXT("Anim_SciFi_ToiletMech_JumpEnd"));
	UAnimSequence* KnockLoop = LoadSeq(TEXT("Anim_SciFi_ToiletMech_KnockLoop"));

	UAnimSequence* AttackShoot = LoadSeq(TEXT("Anim_SciFi_ToiletMech_Attack6_Shoot_射击"));
	UAnimSequence* AttackSweep = LoadSeq(TEXT("Anim_SciFi_ToiletMech_Attack2_横扫"));
	UAnimSequence* AttackKick = LoadSeq(TEXT("Anim_SciFi_ToiletMech_Attack3_前踢"));
	UAnimSequence* AttackSlam = LoadSeq(TEXT("Anim_SciFi_ToiletMech_Attack4_锤地"));
	UAnimSequence* AttackPunch = LoadSeq(TEXT("Anim_SciFi_ToiletMech_Attack5_踏步拳"));

	UAnimSequence* HitF = LoadSeq(TEXT("Anim_SciFi_ToiletMech_GetHit_F"));
	UAnimSequence* HitB = LoadSeq(TEXT("Anim_SciFi_ToiletMech_GetHit_B"));
	UAnimSequence* HitL = LoadSeq(TEXT("Anim_SciFi_ToiletMech_GetHit_L"));
	UAnimSequence* HitR = LoadSeq(TEXT("Anim_SciFi_ToiletMech_GetHit_R"));

	UAnimSequence* Death1 = LoadSeq(TEXT("Anim_SciFi_ToiletMech_Death1"));
	UAnimSequence* Death2 = LoadSeq(TEXT("Anim_SciFi_ToiletMech_Death2"));

	// 5. 生成 BS_ToiletBot_Locomotion 与 BS_ToiletBot_WalkShoot
	TArray<FEnemyBS2DSampleSpec> LocoSamples;
	LocoSamples.Add(MakeBSSpec(Idle2, -180.0f, 0.0f));
	LocoSamples.Add(MakeBSSpec(Idle2, 0.0f, 0.0f));
	LocoSamples.Add(MakeBSSpec(Idle2, 180.0f, 0.0f));
	LocoSamples.Add(MakeBSSpec(WalkB, -180.0f, 300.0f));
	LocoSamples.Add(MakeBSSpec(WalkL, -90.0f, 300.0f));
	LocoSamples.Add(MakeBSSpec(WalkF, 0.0f, 300.0f));
	LocoSamples.Add(MakeBSSpec(WalkR, 90.0f, 300.0f));
	LocoSamples.Add(MakeBSSpec(WalkB, 180.0f, 300.0f));
	LocoSamples.Add(MakeBSSpec(WalkB, -180.0f, 600.0f));
	LocoSamples.Add(MakeBSSpec(WalkL, -90.0f, 600.0f));
	LocoSamples.Add(MakeBSSpec(RunSeq, 0.0f, 600.0f));
	LocoSamples.Add(MakeBSSpec(WalkR, 90.0f, 600.0f));
	LocoSamples.Add(MakeBSSpec(WalkB, 180.0f, 600.0f));
	UBlendSpace* BSLoco = CreateOrUpdateLocomotionBlendSpace2D(
		ToiletSkel, LocoSamples, TEXT("/Game/Core/botAnim/ToiletBot/BS_ToiletBot_Locomotion"), 600.0f);
	bAllOK &= SaveAssetPackage(BSLoco);

	TArray<FEnemyBS2DSampleSpec> ShootLocoSamples;
	ShootLocoSamples.Add(MakeBSSpec(Idle3, -180.0f, 0.0f));
	ShootLocoSamples.Add(MakeBSSpec(Idle3, 0.0f, 0.0f));
	ShootLocoSamples.Add(MakeBSSpec(Idle3, 180.0f, 0.0f));
	ShootLocoSamples.Add(MakeBSSpec(WalkBShoot, -180.0f, 280.0f));
	ShootLocoSamples.Add(MakeBSSpec(WalkLShoot, -90.0f, 280.0f));
	ShootLocoSamples.Add(MakeBSSpec(WalkFShoot, 0.0f, 280.0f));
	ShootLocoSamples.Add(MakeBSSpec(WalkRShoot, 90.0f, 280.0f));
	ShootLocoSamples.Add(MakeBSSpec(WalkBShoot, 180.0f, 280.0f));
	ShootLocoSamples.Add(MakeBSSpec(WalkBShoot, -180.0f, 450.0f));
	ShootLocoSamples.Add(MakeBSSpec(WalkLShoot, -90.0f, 450.0f));
	ShootLocoSamples.Add(MakeBSSpec(WalkFShoot, 0.0f, 450.0f));
	ShootLocoSamples.Add(MakeBSSpec(WalkRShoot, 90.0f, 450.0f));
	ShootLocoSamples.Add(MakeBSSpec(WalkBShoot, 180.0f, 450.0f));
	UBlendSpace* BSShoot = CreateOrUpdateLocomotionBlendSpace2D(
		ToiletSkel, ShootLocoSamples, TEXT("/Game/Core/botAnim/ToiletBot/BS_ToiletBot_WalkShoot"), 450.0f);
	bAllOK &= SaveAssetPackage(BSShoot);

	// 6. 生成标准 Montages + 修复旧 AM_attack_shoot 到 UpperBody
	UAnimMontage* AMShoot = CreateOrUpdateAnimMontageFromSequence(
		AttackShoot, FName("UpperBody"), true, TEXT("/Game/Core/botAnim/ToiletBot/Montages/AM_ToiletBot_Shoot"));
	bAllOK &= SaveAssetPackage(AMShoot);

	UAnimMontage* AMLegacyShoot = CreateOrUpdateAnimMontageFromSequence(
		AttackShoot, FName("UpperBody"), true, TEXT("/Game/Core/botAnim/小机器人/AM_attack_shoot"));
	bAllOK &= SaveAssetPackage(AMLegacyShoot);

	UAnimMontage* AMSweep = CreateOrUpdateAnimMontageFromSequence(
		AttackSweep, FName("DefaultSlot"), true, TEXT("/Game/Core/botAnim/ToiletBot/Montages/AM_ToiletBot_MeleeSweep"));
	bAllOK &= SaveAssetPackage(AMSweep);

	UAnimMontage* AMPounce = CreateOrUpdateAnimMontageFromSequence(
		AttackKick, FName("DefaultSlot"), true, TEXT("/Game/Core/botAnim/ToiletBot/Montages/AM_ToiletBot_MeleePounce"));
	bAllOK &= SaveAssetPackage(AMPounce);

	UAnimMontage* AMSlam = CreateOrUpdateAnimMontageFromSequence(
		AttackSlam, FName("DefaultSlot"), true, TEXT("/Game/Core/botAnim/ToiletBot/Montages/AM_ToiletBot_HeavySlam"));
	bAllOK &= SaveAssetPackage(AMSlam);

	UAnimMontage* AMPunch = CreateOrUpdateAnimMontageFromSequence(
		AttackPunch, FName("DefaultSlot"), true, TEXT("/Game/Core/botAnim/ToiletBot/Montages/AM_ToiletBot_StepPunch"));
	bAllOK &= SaveAssetPackage(AMPunch);

	UAnimMontage* AMHitF = CreateOrUpdateAnimMontageFromSequence(
		HitF, FName("DefaultSlot"), true, TEXT("/Game/Core/botAnim/ToiletBot/Montages/AM_ToiletBot_HitReact_Front"));
	UAnimMontage* AMHitB = CreateOrUpdateAnimMontageFromSequence(
		HitB, FName("DefaultSlot"), true, TEXT("/Game/Core/botAnim/ToiletBot/Montages/AM_ToiletBot_HitReact_Back"));
	UAnimMontage* AMHitL = CreateOrUpdateAnimMontageFromSequence(
		HitL, FName("DefaultSlot"), true, TEXT("/Game/Core/botAnim/ToiletBot/Montages/AM_ToiletBot_HitReact_Left"));
	UAnimMontage* AMHitR = CreateOrUpdateAnimMontageFromSequence(
		HitR, FName("DefaultSlot"), true, TEXT("/Game/Core/botAnim/ToiletBot/Montages/AM_ToiletBot_HitReact_Right"));
	bAllOK &= SaveAssetPackage(AMHitF);
	bAllOK &= SaveAssetPackage(AMHitB);
	bAllOK &= SaveAssetPackage(AMHitL);
	bAllOK &= SaveAssetPackage(AMHitR);

	UAnimMontage* AMDeath1 = CreateOrUpdateAnimMontageFromSequence(
		Death1, FName("DefaultSlot"), false, TEXT("/Game/Core/botAnim/ToiletBot/Montages/AM_ToiletBot_Death_1"));
	UAnimMontage* AMDeath2 = CreateOrUpdateAnimMontageFromSequence(
		Death2, FName("DefaultSlot"), false, TEXT("/Game/Core/botAnim/ToiletBot/Montages/AM_ToiletBot_Death_2"));
	bAllOK &= SaveAssetPackage(AMDeath1);
	bAllOK &= SaveAssetPackage(AMDeath2);

	// 7. 生成统一子动画蓝图 ABP_ToiletBot_Unified
	UAnimBlueprint* ToiletABP = CreateChildEnemyAnimBlueprint(
		TemplateBP, ToiletSkel, TEXT("/Game/Core/botAnim/ToiletBot/ABP_ToiletBot_Unified"));
	bAllOK &= SaveAssetPackage(ToiletABP);

	// 8. 创建/更新 DA_AnimProfile_ToiletMech
	const FString ProfilePkgPath = TEXT("/Game/Core/botAnim/ToiletBot/DA_AnimProfile_ToiletMech");
	const FString ProfileObjPath = ProfilePkgPath + TEXT(".DA_AnimProfile_ToiletMech");
	UEnemyAnimProfileData* ToiletProfile = LoadObject<UEnemyAnimProfileData>(nullptr, *ProfileObjPath);
	if (!ToiletProfile)
	{
		UPackage* Pkg = CreatePackage(*ProfilePkgPath);
		ToiletProfile = NewObject<UEnemyAnimProfileData>(Pkg, FName(TEXT("DA_AnimProfile_ToiletMech")), RF_Public | RF_Standalone);
		FAssetRegistryModule::AssetCreated(ToiletProfile);
	}

	ToiletProfile->Modify();
	ToiletProfile->LocomotionBS = BSLoco;
	ToiletProfile->AttackingLocomotionBS = BSShoot;
	ToiletProfile->IdleAnim = Idle2;
	ToiletProfile->CombatIdleAnim = Idle3;
	ToiletProfile->JumpStartAnim = JumpStart;
	ToiletProfile->FallLoopAnim = JumpLoop;
	ToiletProfile->LandAnim = JumpEnd;
	ToiletProfile->StunLoopAnim = KnockLoop;
	ToiletProfile->ReferenceWalkSpeed = 480.0f;
	ToiletProfile->MoveSpeedThreshold = 10.0f;
	ToiletProfile->UpperBodyBlendBone = FName(TEXT("spine_01"));
	ToiletProfile->bDisableLegIK = true;
	ToiletProfile->WeakspotRadiusCm = 24.0f;
	ToiletProfile->MuzzleSocketName = FName(TEXT("Socket_Muzzle"));
	ToiletProfile->WeakspotSocketName = FName(TEXT("Socket_Weakspot"));
	ToiletProfile->CoreVFXSocketName = FName(TEXT("Socket_CoreVFX"));

	ToiletProfile->ActionMontages.Reset();
	if (AMShoot)
	{
		ToiletProfile->ActionMontages.Add(FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.shoot"), false), AMShoot);
		ToiletProfile->ActionMontages.Add(FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.AutoFire"), false), AMShoot);
	}
	if (AMSweep)
	{
		ToiletProfile->ActionMontages.Add(FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.MeleeSweep"), false), AMSweep);
	}
	if (AMPounce)
	{
		ToiletProfile->ActionMontages.Add(FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.MeleePounce"), false), AMPounce);
	}

	ToiletProfile->ActionSequenceFallbacks.Reset();
	if (WalkFShoot)
	{
		ToiletProfile->ActionSequenceFallbacks.Add(FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.AutoFire"), false), WalkFShoot);
	}
	if (AttackShoot)
	{
		ToiletProfile->ActionSequenceFallbacks.Add(FGameplayTag::RequestGameplayTag(FName("Ability.Enemy.Attack.EliteBurstPlasma"), false), AttackShoot);
	}

	ToiletProfile->HitReactFront = AMHitF;
	ToiletProfile->HitReactBack = AMHitB;
	ToiletProfile->HitReactLeft = AMHitL;
	ToiletProfile->HitReactRight = AMHitR;

	ToiletProfile->DeathMontages.Reset();
	if (AMDeath1) { ToiletProfile->DeathMontages.Add(AMDeath1); }
	if (AMDeath2) { ToiletProfile->DeathMontages.Add(AMDeath2); }

	ToiletProfile->DeathDissolveMaterial = TSoftObjectPtr<UMaterialInterface>(
		FSoftObjectPath(TEXT("/Game/Core/Materials/M_GAS_CyberDissolve_Masked.M_GAS_CyberDissolve_Masked")));

	ToiletProfile->MarkPackageDirty();
	bAllOK &= SaveAssetPackage(ToiletProfile);

	UE_LOG(LogTemp, Display, TEXT("[Phase1Anim] Completed. bAllOK=%d"), bAllOK ? 1 : 0);
	return bAllOK;
#else
	return false;
#endif
}

#if WITH_EDITOR
namespace
{
	static FAutoConsoleCommand CmdSetupPhase1Anim(
		TEXT("gas.editor.setup_phase1_anim"),
		TEXT("Run Phase 1 automated animation upgrade (Inertialization, BlendSpace interp 14, ToiletBot unified assets)."),
		FConsoleCommandDelegate::CreateStatic([]()
		{
			const bool bOK = UEnemyOnboardingEditorLibrary::ApplyPhase1AnimAndToiletBotUpgrade();
			UE_LOG(LogTemp, Display, TEXT("[gas.editor.setup_phase1_anim] Finished -> %s"), bOK ? TEXT("SUCCESS") : TEXT("WITH_WARNINGS"));
		})
	);
}
#endif
