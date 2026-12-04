// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TacticalPrefabBase.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInterface;
class USceneComponent;
class UStaticMesh;
class UTextRenderComponent;

/**
 * 战术模块化预制件大类 (8 大可独立拖拽调整的整体蓝图原型)
 */
UENUM(BlueprintType)
enum class ETacticalPrefabType : uint8
{
	SkylightRoom    UMETA(DisplayName = "天井小黑屋 (可进+头顶破洞)"),
	CollapsedRuin   UMETA(DisplayName = "破败塌房 (斜塌楼板天然上高)"),
	AntiCampSpire   UMETA(DisplayName = "防挂机信号尖塔 (遮挡视线+滑落尖顶)"),
	CantileverPad   UMETA(DisplayName = "外悬停机坪高台 (含衔接斜坡与H标)"),
	LCover90        UMETA(DisplayName = "90度 L型双面转角掩体"),
	Crate_Step40    UMETA(DisplayName = "直接踩踏矮箱 (40cm零减速迈上)"),
	Crate_Vault110  UMETA(DisplayName = "单跳/翻越标准箱 (110cm掩体+GA_vault)"),
	Crate_Cluster   UMETA(DisplayName = "巷战战术箱堆 (6种经典阵型切换)")
};

/**
 * 巷战箱堆经典阵型枚举 (专用于 BP_Mod_CrateCluster)
 */
UENUM(BlueprintType)
enum class ECrateFormation : uint8
{
	DoubleStack_220  UMETA(DisplayName = "双层叠箱全遮挡 (220cm防红线/三箱微错位)"),
	Pyramid_Triangle UMETA(DisplayName = "经典三角金字塔堆 (220中柱 + 110左 + 40右阶梯)"),
	PeekGap_Slit     UMETA(DisplayName = "CS双柱架枪缝隙堆 (55cm中缝+40cm垫脚偷视角)"),
	SlideArch_Portal UMETA(DisplayName = "滑铲穿过门洞堆 (底部130cm钻洞+230cm顶台)"),
	L_CoverBunker    UMETA(DisplayName = "L型转角反架掩体堡垒 (220主盾+110侧翼+40垫脚)"),
	Stairway_3Tier   UMETA(DisplayName = "三阶货物梯级箱 (40 -> 110 -> 195cm 跑酷登高)")
};

/**
 * 材质视觉主题开关（白盒尺规色 <-> 雨夜赛博世界空间对齐 PBR）
 */
UENUM(BlueprintType)
enum class ETacticalVisualTheme : uint8
{
	MetricWhitebox UMETA(DisplayName = "白盒尺规色 (调高度/碰撞对齐阶段)"),
	CyberRainPBR   UMETA(DisplayName = "雨夜赛博 PBR (三平面世界UV无拉伸实装材质)")
};

/**
 * 天井小黑屋的开门朝向布局
 */
UENUM(BlueprintType)
enum class EPrefabDoorLayout : uint8
{
	SingleFront    UMETA(DisplayName = "单向正门 (-X)"),
	ThroughTunnel  UMETA(DisplayName = "前后贯通双门 (-X 与 +X)"),
	CornerTwoDoors UMETA(DisplayName = "L型转角双门 (-X 与 -Y)"),
	AllFourOpen    UMETA(DisplayName = "四面通透柱厅")
};

/**
 * 方向边枚举（用于停机坪楼梯朝向等）
 */
UENUM(BlueprintType)
enum class EPrefabSide : uint8
{
	FrontNegX UMETA(DisplayName = "前侧 (-X 方向)"),
	BackPosX  UMETA(DisplayName = "后侧 (+X 方向)"),
	LeftNegY  UMETA(DisplayName = "左侧 (-Y 方向)"),
	RightPosY UMETA(DisplayName = "右侧 (+Y 方向)")
};

/**
 * 整体式战术模块化预制件基类 (ATacticalPrefabBase)
 *
 * 核心设计目标：
 * 1. 绝不炸成几十块碎砖：每个建筑/箱堆作为一个整体 Actor 拖拽、旋转、缩放；
 * 2. 6 个按语义分槽的 ISM（地面/屋顶、墙体、掩体/箱子、金属结构、可走斜坡、无碰撞引导），支持一键切换白盒色与雨夜 PBR；
 * 3. 箱子类支持随时替换 CustomCrateMesh（自动按包围盒归一化缩放到目标尺规高度）；
 * 4. 所有门洞/塔脚净空严格 >= 250cm，保证 237.6cm 高的 Elite_Vanguard 永不卡头。
 */
UCLASS(Blueprintable, ClassGroup = (LevelDesign))
class GAS_API ATacticalPrefabBase : public AActor
{
	GENERATED_BODY()

public:
	ATacticalPrefabBase();

	// =========================================================================
	// 1. 核心类型与主题切换
	// =========================================================================

	/** 当前预制件原型类型 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prefab|1. Core")
	ETacticalPrefabType PrefabType = ETacticalPrefabType::SkylightRoom;

	/** 一键切换视觉主题（白盒尺规色 <-> 雨夜赛博 PBR 无拉伸世界坐标材质） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prefab|1. Core")
	ETacticalVisualTheme VisualTheme = ETacticalVisualTheme::MetricWhitebox;

	/** 预制件基础长宽高 (cm)：用 R 键缩放或拖 3D 控点均会自动转成离散尺规构建 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prefab|1. Core", meta = (ClampMin = "40.0"))
	FVector PrefabSizeCm = FVector(650.0f, 650.0f, 290.0f);

	/** 视口可拖拽 3D 角点手柄 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prefab|1. Core", meta = (MakeEditWidget = true))
	FVector SizeCornerHandle = FVector(325.0f, 325.0f, 290.0f);

	/** 微扰随机种子（控制箱子微偏角、塌房碎石与垛口变化） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prefab|1. Core")
	int32 RandomSeed = 1024;

	/** 是否在 Z=0 底部额外垫一层地面底板（放在空中时勾上；摆在已有天台地面上保持 false 避免闪烁） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prefab|1. Core")
	bool bAddGroundFloorSlab = false;

	// =========================================================================
	// 2. 建筑与掩体参数 (SkylightRoom / CollapsedRuin / CantileverPad)
	// =========================================================================

	/** [小黑屋] 门洞开启方案（门洞净高 >= 245cm 保证精英怪进出无阻） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prefab|2. Room & Ruin")
	EPrefabDoorLayout DoorLayout = EPrefabDoorLayout::CornerTwoDoors;

	/** [小黑屋] 是否在屋顶正中留出 240x240cm 空降/跳出天窗洞 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prefab|2. Room & Ruin")
	bool bEnableRoofSkylight = true;

	/** [小黑屋] 是否在实墙一侧开设 130cm 限高滑铲穿行狗洞 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prefab|2. Room & Ruin")
	bool bEnableSlideVent = true;

	/** [小黑屋] 是否在屋内角落自动放一个 110cm 垫脚箱，方便玩家从室内直接跳出天窗 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prefab|2. Room & Ruin")
	bool bIncludeInteriorStepCrate = true;

	/** [外悬停机坪] 上下衔接斜坡所在边（默认 -X 贴近天台本体，+X 向外悬挑） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prefab|2. Cantilever Pad")
	EPrefabSide StairSide = EPrefabSide::FrontNegX;

	/** [外悬停机坪] 是否在停机坪外角配两个 110cm 战术箱掩体 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prefab|2. Cantilever Pad")
	bool bAddCornerCoverOnPad = true;

	// =========================================================================
	// 3. 箱子与阵型参数 (Crate_Step40 / Crate_Vault110 / Crate_Cluster)
	// =========================================================================

	/** [箱堆] 选择 6 种经典 FPS 箱子战术阵型 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prefab|3. Crates")
	ECrateFormation CrateFormation = ECrateFormation::Pyramid_Triangle;

	/** 直接迈步垫脚矮箱高度（cm，角色 MaxStepHeight=45cm，默认 40cm 零减速踩上） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prefab|3. Crates", meta = (ClampMin = "20.0", ClampMax = "45.0"))
	float CrateStepHeightCm = 40.0f;

	/** 标准单跳/翻越箱单元高度（cm，玩家单跳 <=125 / AI GA_vault <=140，默认 110cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prefab|3. Crates", meta = (ClampMin = "75.0", ClampMax = "135.0"))
	float CrateUnitHeightCm = 110.0f;

	/** 堆叠的上层箱子是否施加 ±6° 轻微自然旋转错位 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prefab|3. Crates")
	bool bNaturalCrateJitter = true;

	// =========================================================================
	// 4. 美术升级与材质/模型插槽
	// =========================================================================

	/** 替换箱子/掩体网格（留空使用基础方块；放入真实 3D 箱子 StaticMesh 时自动归一化按 cm 缩放到位） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prefab|4. Art & Materials")
	TObjectPtr<UStaticMesh> CustomCrateMesh = nullptr;

	/** 可选自定义覆写：地面/屋顶材质 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prefab|4. Art & Materials")
	TObjectPtr<UMaterialInterface> OverrideFloorRoofMat = nullptr;

	/** 可选自定义覆写：建筑墙体与立柱材质 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prefab|4. Art & Materials")
	TObjectPtr<UMaterialInterface> OverrideWallMat = nullptr;

	/** 可选自定义覆写：箱子与矮墙掩体材质 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prefab|4. Art & Materials")
	TObjectPtr<UMaterialInterface> OverrideCoverCrateMat = nullptr;

	/** 可选自定义覆写：金属构件/钢架材质 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prefab|4. Art & Materials")
	TObjectPtr<UMaterialInterface> OverrideMetalTrimMat = nullptr;

	/** 是否在编辑器里显示浮动标注文字（游戏运行自动隐藏） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Prefab|4. Art & Materials")
	bool bShowEditorLabel = true;

	// =========================================================================
	// 5. 快捷操作按钮
	// =========================================================================

	/** 立即强制重建几何与材质 */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Prefab|Actions")
	void RebuildPrefab();

	/** 一键在「白盒尺规色」与「雨夜赛博 PBR」之间来回切换 */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Prefab|Actions")
	void ToggleVisualTheme();

	/** 返回当前各 ISM 合批后的总实例数量（供脚本验证与诊断） */
	UFUNCTION(BlueprintPure, Category = "Prefab|Actions")
	int32 GetTotalInstanceCount() const;

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

private:
	enum class EPrefabSlot : uint8
	{
		FloorRoof = 0,
		WallStructure,
		CoverCrate,
		MetalTrim,
		RampSlope,
		GuideNoCol,
		Count
	};

	UPROPERTY(VisibleAnywhere, Category = "Prefab|Components")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "Prefab|Components")
	TObjectPtr<USceneComponent> GeometryRoot;

	UPROPERTY(VisibleAnywhere, Category = "Prefab|Components")
	TObjectPtr<UTextRenderComponent> EditorLabel;

	UPROPERTY(VisibleAnywhere, Category = "Prefab|Components")
	TObjectPtr<UInstancedStaticMeshComponent> ISM_FloorRoof;

	UPROPERTY(VisibleAnywhere, Category = "Prefab|Components")
	TObjectPtr<UInstancedStaticMeshComponent> ISM_WallStructure;

	UPROPERTY(VisibleAnywhere, Category = "Prefab|Components")
	TObjectPtr<UInstancedStaticMeshComponent> ISM_CoverCrate;

	UPROPERTY(VisibleAnywhere, Category = "Prefab|Components")
	TObjectPtr<UInstancedStaticMeshComponent> ISM_MetalTrim;

	UPROPERTY(VisibleAnywhere, Category = "Prefab|Components")
	TObjectPtr<UInstancedStaticMeshComponent> ISM_RampSlope;

	UPROPERTY(VisibleAnywhere, Category = "Prefab|Components")
	TObjectPtr<UInstancedStaticMeshComponent> ISM_GuideNoCol;

	struct FPrefabBlock
	{
		EPrefabSlot Slot = EPrefabSlot::WallStructure;
		FTransform LocalTransform = FTransform::Identity;
	};

	TArray<FPrefabBlock> GeneratedBlocks;
	FVector CustomCrateBoxSize = FVector(100.0f, 100.0f, 100.0f);
	FVector CustomCrateBoxCenter = FVector::ZeroVector;

	void SyncMeshesAndMaterials();
	void UpdateCrateMeshMetrics();
	FVector GetEffectiveSize() const;
	void AddBlock(EPrefabSlot Slot, const FVector& CenterXYZ, const FVector& SizeXYZ, float YawDeg = 0.0f, float PitchDeg = 0.0f, float RollDeg = 0.0f);
	void AddWallWithOpening(const FVector& MidBottom, float WallLen, float WallHeight, float Thick, float YawDeg, float OpenWidth, float OpenBottomZ, float OpenHeight, EPrefabSlot Slot);
	void FlushAllISMs();
	FString BuildLabelText(const FVector& EffSize) const;

	// 8 大原型几何生成函数
	void BuildSkylightRoom(const FVector& EffSize, FRandomStream& Rng);
	void BuildCollapsedRuin(const FVector& EffSize, FRandomStream& Rng);
	void BuildAntiCampSpire(const FVector& EffSize, FRandomStream& Rng);
	void BuildCantileverPad(const FVector& EffSize, FRandomStream& Rng);
	void BuildLCover90(const FVector& EffSize);
	void BuildCrateStep40(const FVector& EffSize);
	void BuildCrateVault110(const FVector& EffSize);
	void BuildCrateCluster(const FVector& EffSize, FRandomStream& Rng);
};
