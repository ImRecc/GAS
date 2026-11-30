#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "NeonLightStrip.h"
#include "TacticalZoneBrush.generated.h"

class UBoxComponent;
class UInstancedStaticMeshComponent;
class USceneComponent;
class UStaticMesh;
class UTextRenderComponent;

/**
 * 战术区域刷子大类（覆盖决战天台 + 左/中/右三线槽位）
 */
UENUM(BlueprintType)
enum class ETacticalZoneCategory : uint8
{
	Site_Rooftop   UMETA(DisplayName = "包点/决战台 (回字形高低差天台)"),
	Left_Risk      UMETA(DisplayName = "左路 (高压/突进狭长通道)"),
	Mid_Hub        UMETA(DisplayName = "中路 (掩体拉锯/立体枢纽)"),
	Right_Vertical UMETA(DisplayName = "右路 (视觉引导/快速上高)")
};

/**
 * 每个大类下的 3 种机制变体（A / B / C）
 */
UENUM(BlueprintType)
enum class ETacticalZoneVariant : uint8
{
	Variant_A UMETA(DisplayName = "变体 A (经典标准/主原型)"),
	Variant_B UMETA(DisplayName = "变体 B (机制变奏/立体对抗)"),
	Variant_C UMETA(DisplayName = "变体 C (高机动跑酷/跳板流)")
};

/**
 * 垂直上高偏好模式
 */
UENUM(BlueprintType)
enum class EZoneVerticalStyle : uint8
{
	AutoByVariant UMETA(DisplayName = "跟随变体默认"),
	ForceRamps    UMETA(DisplayName = "偏斜坡跑酷 (AI可全程追击)"),
	ForceJumpPads UMETA(DisplayName = "偏弹射跳板 (强空中立体机动)")
};

/**
 * 内部色板调色盘（直接复用 MetricKit 8 套材质）
 */
enum class EZonePalette : uint8
{
	FloorGrey = 0,
	Green95,
	Blue195,
	Yellow120,
	RedRamp,
	Purple340,
	CyanViolet580,
	OrangeNoCol,
	Count
};

/**
 * 运行时或 Bake 阶段生成的交互机关类型
 */
enum class EZoneMechType : uint8
{
	JumpPad = 0,
	SpeedBoostPad,
	ForwardBoostPad,
	NeonStrip
};

/**
 * Buildify 式「战术区域刷子」基类 (ATacticalZoneBrush)
 *
 * 核心机制：
 * 1. 视口内拖拽 3D 角点手柄 (ZoneCornerHandle) 或用 R 键缩放 Actor，触发真·离散切分语法（绝不拉伸变形单跳/掩体尺规）；
 * 2. 一键切换 4 大类 x 3 变体 = 12 套战术构型（含 L4D1 No Mercy 回字形高低差天台）；
 * 3. 原生支持 U2（底层掏空穿行 vs 纯实心开关）与 U3（130cm 滑铲狗洞、天台外机/垛口、高空串联管道、屋顶天窗、自动霓虹）；
 * 4. 预览期间零文件膨胀（8 组 ISM 合批），PIE 运行时自动挂载真实跳板/加速板/霓虹灯条；
 * 5. 调满意后在 Details 点 BakeToActors，一键原地吐出独立 StaticMeshActor 与蓝图机关供人类手工微调（支持 RestoreLiveBrush 无损还原）。
 */
UCLASS(Blueprintable, ClassGroup = (LevelDesign))
class GAS_API ATacticalZoneBrush : public AActor
{
	GENERATED_BODY()

public:
	ATacticalZoneBrush();

	// =========================================================================
	// 1. 核心区域与尺寸配置
	// =========================================================================

	/** 选择该区域扮演的战术角色（包点天台 / 左路 / 中路 / 右路） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Zone Brush|1. Core")
	ETacticalZoneCategory ZoneCategory = ETacticalZoneCategory::Site_Rooftop;

	/** 选择当前大类下的 A / B / C 变体（共 12 套不同节奏构型） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Zone Brush|1. Core")
	ETacticalZoneVariant Variant = ETacticalZoneVariant::Variant_A;

	/** 区域长宽高 (cm)：X=纵深，Y=横宽，Z=目标顶层高度（拖大时按固定人类尺规自动增殖开间与细节） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Zone Brush|1. Core", meta = (ClampMin = "600.0"))
	FVector ZoneSizeCm = FVector(3400.0f, 3400.0f, 580.0f);

	/** 视口可拖拽 3D 菱形手柄：直接拖它改变区域半长/半宽与高度，自动反算 ZoneSizeCm 并实时生长细节 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Zone Brush|1. Core", meta = (MakeEditWidget = true))
	FVector ZoneCornerHandle = FVector(1700.0f, 1700.0f, 580.0f);

	/** 随机种子（控制狗洞位置、掩体错位、外机摆放与断口分布） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Zone Brush|1. Core")
	int32 RandomSeed = 1337;

	/** 是否在区域底部自带 50cm 工业灰地板（拼进现成地面时可关闭） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Zone Brush|1. Core")
	bool bSpawnBaseFloor = true;

	// =========================================================================
	// 2. Buildify 建筑语法与微观细节开关 (U2 & U3)
	// =========================================================================

	/** U2 开关：建筑底层是否掏空为可穿行柱廊与室内厅（关闭则生成纯实心高台方块） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Zone Brush|2. Buildify Details (U2 & U3)")
	bool bHollowGroundFloor = true;

	/** 墙体开间中转为「130cm 限高滑铲狗洞」的比例 (0.0~1.0) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Zone Brush|2. Buildify Details (U2 & U3)", meta = (ClampMin = "0.0", ClampMax = "1.0", UIMin = "0.0", UIMax = "1.0"))
	float SlideVentRatio = 0.35f;

	/** 屋顶是否自动留出 240x240cm 空降天窗洞（仅底层掏空且建筑跨度 >= 850cm 时生效） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Zone Brush|2. Buildify Details (U2 & U3)")
	bool bEnableRoofSkylight = true;

	/** 是否生成串联各高点的 150cm 高空通风管道（不阻挡地面奔跑） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Zone Brush|2. Buildify Details (U2 & U3)")
	bool bEnableOverheadPipes = true;

	/** 部分高空管道是否在正中故意断开 320cm（强迫玩家空中 Dash 飞跃） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Zone Brush|2. Buildify Details (U2 & U3)", meta = (EditCondition = "bEnableOverheadPipes"))
	bool bAllowBrokenDashPipes = true;

	/** 天台边缘 120cm 女墙垛口与空调外机掩体块的密度倍率 (0.0~2.0) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Zone Brush|2. Buildify Details (U2 & U3)", meta = (ClampMin = "0.0", ClampMax = "2.0", UIMin = "0.0", UIMax = "2.0"))
	float ParapetAndPropDensity = 1.0f;

	/** 天台外环/边缘主动切出的 330cm 冲刺断口数量 (0~4) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Zone Brush|2. Buildify Details (U2 & U3)", meta = (ClampMin = "0", ClampMax = "4", UIMin = "0", UIMax = "4"))
	int32 PerimeterGapCount = 1;

	/** 强制覆盖上高偏好（自动 / 偏红斜坡 / 偏弹射跳板） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Zone Brush|2. Buildify Details (U2 & U3)")
	EZoneVerticalStyle VerticalStyle = EZoneVerticalStyle::AutoByVariant;

	/** 是否在关键檐口与路线自动挂载 BP_NeonLightStrip 视觉引导灯条 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Zone Brush|2. Buildify Details (U2 & U3)")
	bool bAutoSpawnNeon = true;

	// =========================================================================
	// 3. 编辑器操作与烘焙状态
	// =========================================================================

	/** 手动立即强制刷新重建当前区域几何与预览 */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Zone Brush|3. Actions")
	void RebuildZone();

	/** 一键烘焙为独立可微调 Actor（归入 Baked_<BrushName> 文件夹并隐藏预览，保留还原能力） */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Zone Brush|3. Actions")
	void BakeToActors();

	/** 撤销烘焙：销毁所有已烘焙的独立 Actor，恢复为实时可拖拽调整的刷子模式 */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Zone Brush|3. Actions")
	void RestoreLiveBrush();

	/** 当前刷子是否已处于“已烘焙打散”状态 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Zone Brush|3. Actions")
	bool bIsBaked = false;

	/** 记录通过 BakeToActors 生成的独立 Actor，供 RestoreLiveBrush 一键清理 */
	UPROPERTY()
	TArray<TSoftObjectPtr<AActor>> BakedActors;

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

private:
	UPROPERTY(VisibleAnywhere, Category = "Zone Brush|Components")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "Zone Brush|Components")
	TObjectPtr<USceneComponent> GeometryRoot;

	UPROPERTY(VisibleAnywhere, Category = "Zone Brush|Components")
	TObjectPtr<UBoxComponent> ZoneWireframe;

	UPROPERTY(VisibleAnywhere, Category = "Zone Brush|Components")
	TObjectPtr<UTextRenderComponent> ZoneTitleText;

	UPROPERTY(VisibleAnywhere, Category = "Zone Brush|Components")
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> PaletteISMs;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> RuntimeSpawnedMechanisms;

	struct FZoneBlockSpec
	{
		EZonePalette Palette = EZonePalette::FloorGrey;
		FTransform LocalTransform = FTransform::Identity;
		FString Label;
	};

	struct FZoneMechanismSpec
	{
		EZoneMechType Type = EZoneMechType::JumpPad;
		FVector LocalLocation = FVector::ZeroVector;
		FRotator LocalRotation = FRotator::ZeroRotator;
		ENeonColorPreset NeonPreset = ENeonColorPreset::CyberCyan;
		float NeonLengthCm = 400.0f;
		FString Label;
	};

	TArray<FZoneBlockSpec> GeneratedBlocks;
	TArray<FZoneMechanismSpec> GeneratedMechanisms;

	void InitPaletteISMs();
	FVector GetEffectiveSize() const;
	void GenerateSpecs(const FVector& EffSize);
	void FlushISMs(bool bIncludeMechanismPreviews);
	void ClearRuntimeMechanisms();
	void SpawnMechanismsIntoWorld(UWorld* World, const FName& FolderName, TArray<AActor*>& OutActors) const;

	// Buildify 离散切分与几何构造原语
	void AddBox(const FVector& CenterXYZ, const FVector& SizeXYZ, float YawDeg, EZonePalette Palette, const FString& Label, float PitchDeg = 0.0f);
	void AddSlab(float CenterX, float CenterY, float TopZ, float SizeX, float SizeY, float Thickness, EZonePalette Palette, const FString& Label);
	void AddSlabWithHole(float CenterX, float CenterY, float TopZ, float SizeX, float SizeY, float HoleX, float HoleY, float Thickness, EZonePalette Palette, const FString& LabelPrefix);
	void AddParapetEdge(const FVector2D& Start2D, const FVector2D& End2D, float BaseZ, bool bLeaveCenterGap, FRandomStream& Rng, const FString& LabelPrefix);
	void AddSmartBuilding(const FVector2D& Min2D, const FVector2D& Max2D, float BaseZ, float Tier1Z, float Tier2Z, FRandomStream& Rng, const FString& LabelPrefix);
	void AddWalkableRamp(const FVector2D& Start2D, const FVector2D& End2D, float BottomZ, float TopZ, float WidthCm, const FString& Label);
	void AddOverheadPipe(const FVector2D& Start2D, const FVector2D& End2D, float TopZ, float WidthCm, bool bBrokenDash, const FString& LabelPrefix);
	void AddMechanism(EZoneMechType Type, const FVector& LocalLoc, float YawDeg, ENeonColorPreset NeonPreset, float NeonLengthCm, const FString& Label);
	bool ShouldUseRamps(bool bDefaultRamps) const;
	void AddVerticalConnector(const FVector2D& Start2D, const FVector2D& End2D, float BottomZ, float TopZ, float WidthCm, bool bPreferRamp, const FString& LabelPrefix);

	// 4 大类 x 3 变体 = 12 套战术区域生成器 (实现于 TacticalZoneBrush_Variants.cpp)
	void BuildSiteRooftop_A(const FVector& EffSize, FRandomStream& Rng);
	void BuildSiteRooftop_B(const FVector& EffSize, FRandomStream& Rng);
	void BuildSiteRooftop_C(const FVector& EffSize, FRandomStream& Rng);

	void BuildLeftRisk_A(const FVector& EffSize, FRandomStream& Rng);
	void BuildLeftRisk_B(const FVector& EffSize, FRandomStream& Rng);
	void BuildLeftRisk_C(const FVector& EffSize, FRandomStream& Rng);

	void BuildMidHub_A(const FVector& EffSize, FRandomStream& Rng);
	void BuildMidHub_B(const FVector& EffSize, FRandomStream& Rng);
	void BuildMidHub_C(const FVector& EffSize, FRandomStream& Rng);

	void BuildRightVertical_A(const FVector& EffSize, FRandomStream& Rng);
	void BuildRightVertical_B(const FVector& EffSize, FRandomStream& Rng);
	void BuildRightVertical_C(const FVector& EffSize, FRandomStream& Rng);
};
