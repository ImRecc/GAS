#include "TacticalZoneBrush.h"

namespace
{
	// 将外环四边按 PerimeterGapCount 切出 330cm 冲刺断口（供天台 A/B/C 共享）
	void BuildRingSegmentWithOptionalGap(
		ATacticalZoneBrush* Self,
		bool bHorizontalX,
		float FixedCoord,
		float SpanStart,
		float SpanEnd,
		float Width,
		bool bCreateGap,
		const FString& Label)
	{
		const float Len = SpanEnd - SpanStart;
		if (Len < 120.0f) return;

		const float GapLen = 330.0f;
		// Lambda 代理不便调用 private，通过外层局部回调在各函数内实现即可
		(void)Self; (void)bHorizontalX; (void)FixedCoord; (void)Width; (void)bCreateGap; (void)Label;
	}
}

// =============================================================================
// 大类 1: Site_Rooftop（回字形高低差天台 —— A / B / C）
// =============================================================================

void ATacticalZoneBrush::BuildSiteRooftop_A(const FVector& EffSize, FRandomStream& Rng)
{
	// 变体 A: L4D1 No Mercy 经典「3+1 不对称四象限 + 外环回字跑道 + 高空串联管道」
	const float HX = EffSize.X * 0.5f;
	const float HY = EffSize.Y * 0.5f;
	const float TopZ = FMath::Max(320.0f, EffSize.Z);
	const float Tier1Z = FMath::Min(290.0f, TopZ * 0.55f);

	const float RingWidth = FMath::Clamp(FMath::Min(EffSize.X, EffSize.Y) * 0.14f, 360.0f, 520.0f);
	const float CrossWidth = FMath::Clamp(FMath::Min(EffSize.X, EffSize.Y) * 0.13f, 360.0f, 480.0f);

	// 1. 回字外环跑道（支持 PerimeterGapCount 切出 0~4 处 330cm 悬空冲刺断口）
	auto EmitRingBar = [&](bool bAlongX, float FixedCoord, float MinAlong, float MaxAlong, int32 EdgeIdx, const FString& SideName)
	{
		const float Span = MaxAlong - MinAlong;
		const bool bHasGap = (EdgeIdx < PerimeterGapCount) && (Span > 1100.0f);
		if (!bHasGap)
		{
			const float Mid = (MinAlong + MaxAlong) * 0.5f;
			if (bAlongX) AddSlab(Mid, FixedCoord, 0.0f, Span, RingWidth, 50.0f, EZonePalette::FloorGrey, TEXT("Ring_") + SideName);
			else         AddSlab(FixedCoord, Mid, 0.0f, RingWidth, Span, 50.0f, EZonePalette::FloorGrey, TEXT("Ring_") + SideName);
		}
		else
		{
			const float GapLen = 330.0f;
			const float HalfSpan = (Span - GapLen) * 0.5f;
			const float Mid1 = MinAlong + HalfSpan * 0.5f;
			const float Mid2 = MaxAlong - HalfSpan * 0.5f;
			const float GapMid = (MinAlong + MaxAlong) * 0.5f;

			if (bAlongX)
			{
				AddSlab(Mid1, FixedCoord, 0.0f, HalfSpan, RingWidth, 50.0f, EZonePalette::FloorGrey, TEXT("Ring_") + SideName + TEXT("_A"));
				AddSlab(Mid2, FixedCoord, 0.0f, HalfSpan, RingWidth, 50.0f, EZonePalette::FloorGrey, TEXT("Ring_") + SideName + TEXT("_B"));
				AddBox(FVector(GapMid, FixedCoord, 5.0f), FVector(GapLen, 100.0f, 10.0f), 0.0f, EZonePalette::OrangeNoCol, TEXT("RingGapGuide_") + SideName);
			}
			else
			{
				AddSlab(FixedCoord, Mid1, 0.0f, RingWidth, HalfSpan, 50.0f, EZonePalette::FloorGrey, TEXT("Ring_") + SideName + TEXT("_A"));
				AddSlab(FixedCoord, Mid2, 0.0f, RingWidth, HalfSpan, 50.0f, EZonePalette::FloorGrey, TEXT("Ring_") + SideName + TEXT("_B"));
				AddBox(FVector(FixedCoord, GapMid, 5.0f), FVector(100.0f, GapLen, 10.0f), 0.0f, EZonePalette::OrangeNoCol, TEXT("RingGapGuide_") + SideName);
			}
		}

		// 外沿留一部分防坠垛口与缺口
		if (bAlongX)
			AddParapetEdge(FVector2D(MinAlong + 150.0f, FixedCoord + (FixedCoord > 0 ? RingWidth * 0.44f : -RingWidth * 0.44f)),
				FVector2D(MaxAlong - 150.0f, FixedCoord + (FixedCoord > 0 ? RingWidth * 0.44f : -RingWidth * 0.44f)), 0.0f, true, Rng, TEXT("Outer_") + SideName);
		else
			AddParapetEdge(FVector2D(FixedCoord + (FixedCoord > 0 ? RingWidth * 0.44f : -RingWidth * 0.44f), MinAlong + 150.0f),
				FVector2D(FixedCoord + (FixedCoord > 0 ? RingWidth * 0.44f : -RingWidth * 0.44f), MaxAlong - 150.0f), 0.0f, true, Rng, TEXT("Outer_") + SideName);
	};

	const float InnerHX = FMath::Max(450.0f, HX - RingWidth);
	const float InnerHY = FMath::Max(450.0f, HY - RingWidth);

	if (bSpawnBaseFloor)
	{
		EmitRingBar(true,  -HY + RingWidth * 0.5f, -HX, HX, 1, TEXT("W"));
		EmitRingBar(true,   HY - RingWidth * 0.5f, -HX, HX, 2, TEXT("E"));
		EmitRingBar(false, -HX + RingWidth * 0.5f, -InnerHY, InnerHY, 3, TEXT("N"));
		EmitRingBar(false,  HX - RingWidth * 0.5f, -InnerHY, InnerHY, 0, TEXT("S")); // 默认第1个断口在南侧外环！

		// 内部“十”字主街巷
		AddSlab(0.0f, 0.0f, 0.0f, InnerHX * 2.0f, CrossWidth, 50.0f, EZonePalette::FloorGrey, TEXT("InnerCross_X"));
		AddSlab(0.0f, 0.0f, 0.0f, CrossWidth, InnerHY * 2.0f, 50.0f, EZonePalette::FloorGrey, TEXT("InnerCross_Y"));
	}

	// 2. 四象限脚印坐标计算（3 个建筑高点象限 + 1 个露天停机坪大平地象限）
	const float QMinX = -InnerHX + 30.0f;
	const float QMidNegX = -CrossWidth * 0.5f - 20.0f;
	const float QMidPosX = CrossWidth * 0.5f + 20.0f;
	const float QMaxX = InnerHX - 30.0f;

	const float QMinY = -InnerHY + 30.0f;
	const float QMidNegY = -CrossWidth * 0.5f - 20.0f;
	const float QMidPosY = CrossWidth * 0.5f + 20.0f;
	const float QMaxY = InnerHY - 30.0f;

	// 象限 1 (-X, -Y): 双层主通讯指挥楼 (0 -> Tier1Z -> TopZ，可掏空+天窗+狗洞)
	AddSmartBuilding(FVector2D(QMinX, QMinY), FVector2D(QMidNegX, QMidNegY), 0.0f, Tier1Z, TopZ, Rng, TEXT("Q1_RadioTower"));
	// 象限 2 (-X, +Y): 空调水箱机房楼 (0 -> Tier1Z)
	AddSmartBuilding(FVector2D(QMinX, QMidPosY), FVector2D(QMidNegX, QMaxY), 0.0f, Tier1Z, Tier1Z, Rng, TEXT("Q2_HVACHouse"));
	// 象限 3 (+X, -Y): 副观测楼 (0 -> Tier1Z)
	AddSmartBuilding(FVector2D(QMidPosX, QMinY), FVector2D(QMaxX, QMidNegY), 0.0f, Tier1Z, Tier1Z, Rng, TEXT("Q3_RelayWing"));

	// 象限 4 (+X, +Y): 露天停机坪大平地（只铺平地 + "H" 视觉标志 + 零星 120cm 掩体箱 + 加速板）
	const float HCX = (QMidPosX + QMaxX) * 0.5f;
	const float HCY = (QMidPosY + QMaxY) * 0.5f;
	const float HSX = QMaxX - QMidPosX;
	const float HSY = QMaxY - QMidPosY;
	if (bSpawnBaseFloor)
	{
		AddSlab(HCX, HCY, 0.0f, HSX, HSY, 50.0f, EZonePalette::FloorGrey, TEXT("Q4_Helipad_Deck"));
	}
	// 停机坪 "H" 橙色无碰撞标志线 + 零星掩体箱
	AddBox(FVector(HCX - 160.0f, HCY, 4.0f), FVector(45.0f, 360.0f, 8.0f), 0.0f, EZonePalette::OrangeNoCol, TEXT("Q4_HeliMark_L"));
	AddBox(FVector(HCX + 160.0f, HCY, 4.0f), FVector(45.0f, 360.0f, 8.0f), 0.0f, EZonePalette::OrangeNoCol, TEXT("Q4_HeliMark_R"));
	AddBox(FVector(HCX, HCY, 4.0f), FVector(320.0f, 45.0f, 8.0f), 0.0f, EZonePalette::OrangeNoCol, TEXT("Q4_HeliMark_Mid"));

	const int32 HelipadCrates = FMath::Clamp(FMath::RoundToInt(3.0f * FMath::Clamp(ParapetAndPropDensity, 0.3f, 2.0f)), 1, 6);
	for (int32 c = 0; c < HelipadCrates; ++c)
	{
		const float Angle = (static_cast<float>(c) / HelipadCrates) * UE_TWO_PI + 0.4f;
		const float RadX = HSX * 0.30f;
		const float RadY = HSY * 0.30f;
		AddBox(FVector(HCX + FMath::Cos(Angle) * RadX, HCY + FMath::Sin(Angle) * RadY, 60.0f),
			FVector(170.0f, 80.0f, 120.0f), FMath::RadiansToDegrees(Angle) + 90.0f, EZonePalette::Yellow120,
			FString::Printf(TEXT("Q4_HelipadCrate_%d"), c + 1));
	}
	AddMechanism(EZoneMechType::SpeedBoostPad, FVector(HCX, QMidPosY + 120.0f, 2.0f), 0.0f, ENeonColorPreset::ToxicGreen, 260.0f, TEXT("Q4_HelipadSpeedPad"));

	// 3. 上高连接：沿建筑物外缘以 ~25° 平缓斜坡贴边登顶（避免垂直顶撞通道）或原地跳板
	const float Q1MidX = (QMinX + QMidNegX) * 0.5f;
	const float Q1MidY = (QMinY + QMidNegY) * 0.5f;
	const float Q2MidY = (QMidPosY + QMaxY) * 0.5f;
	const float Q3MidX = (QMidPosX + QMaxX) * 0.5f;
	const float RampRun = FMath::Clamp(Tier1Z * 2.15f, 420.0f, 680.0f);

	AddVerticalConnector(FVector2D(QMidNegX + 40.0f, QMidNegY + 115.0f), FVector2D(QMidNegX + 40.0f - RampRun, QMidNegY + 115.0f), 0.0f, Tier1Z, 220.0f, true, TEXT("Climb_Q1"));
	AddVerticalConnector(FVector2D(-CrossWidth * 0.22f, Q2MidY - 120.0f), FVector2D(QMidNegX, Q2MidY - 120.0f), 0.0f, Tier1Z, 220.0f, false, TEXT("Climb_Q2"));
	AddVerticalConnector(FVector2D(QMidPosX - 40.0f, QMidNegY + 115.0f), FVector2D(QMidPosX - 40.0f + RampRun, QMidNegY + 115.0f), 0.0f, Tier1Z, 220.0f, true, TEXT("Climb_Q3"));

	// 4. 高空串联通风管道（架空于十字街巷上空，零阻挡地面跑酷，串联各象限高点）
	AddOverheadPipe(FVector2D(Q1MidX, QMidNegY), FVector2D(Q1MidX, QMidPosY), Tier1Z, 155.0f, false, TEXT("Pipe_Q1_Q2"));
	AddOverheadPipe(FVector2D(QMidNegX, Q1MidY), FVector2D(QMidPosX, Q1MidY), Tier1Z, 155.0f, true,  TEXT("Pipe_Q1_Q3_Dash"));
	AddOverheadPipe(FVector2D(Q3MidX, QMidNegY), FVector2D(HCX - HSX * 0.2f, QMidPosY), Tier1Z, 150.0f, true, TEXT("Pipe_Q3_Q4_Bridge"));

	if (bAutoSpawnNeon)
	{
		AddMechanism(EZoneMechType::NeonStrip, FVector(HCX, QMaxY + 120.0f, 180.0f), 90.0f, ENeonColorPreset::HotMagenta, 460.0f, TEXT("Neon_Q4_Heli"));
		AddMechanism(EZoneMechType::NeonStrip, FVector(Q1MidX, QMinY - 120.0f, TopZ - 60.0f), -90.0f, ENeonColorPreset::NeonAmber, 420.0f, TEXT("Neon_Q1_Warning"));
	}
}

void ATacticalZoneBrush::BuildSiteRooftop_B(const FVector& EffSize, FRandomStream& Rng)
{
	// 变体 B: 外高内低「天井斗兽场」(四周 290cm 环形建筑群围绕中央 0cm 下沉大平地 + 头顶十字管道)
	const float HX = EffSize.X * 0.5f;
	const float HY = EffSize.Y * 0.5f;
	const float TopZ = FMath::Max(320.0f, EffSize.Z);
	const float Tier1Z = FMath::Min(290.0f, TopZ * 0.58f);
	const float WallBandX = FMath::Clamp(EffSize.X * 0.23f, 520.0f, 820.0f);
	const float WallBandY = FMath::Clamp(EffSize.Y * 0.23f, 520.0f, 820.0f);

	const float PitHX = FMath::Max(400.0f, HX - WallBandX);
	const float PitHY = FMath::Max(400.0f, HY - WallBandY);

	if (bSpawnBaseFloor)
	{
		AddSlab(0.0f, 0.0f, 0.0f, EffSize.X, EffSize.Y, 50.0f, EZonePalette::FloorGrey, TEXT("Bowl_Floor"));
	}

	// 四周环形建筑带（开启掏空则自动变为 360° 避弹回廊 + 滑铲狗洞朝向中央天井！）
	AddSmartBuilding(FVector2D(-HX, -HY), FVector2D(-PitHX, HY), 0.0f, Tier1Z, TopZ, Rng, TEXT("Bowl_NorthGallery"));
	AddSmartBuilding(FVector2D(PitHX, -HY), FVector2D(HX, HY), 0.0f, Tier1Z, Tier1Z, Rng, TEXT("Bowl_SouthGallery"));
	AddSmartBuilding(FVector2D(-PitHX + 30.0f, -HY), FVector2D(PitHX - 30.0f, -PitHY), 0.0f, Tier1Z, Tier1Z, Rng, TEXT("Bowl_WestGallery"));
	AddSmartBuilding(FVector2D(-PitHX + 30.0f, PitHY), FVector2D(PitHX - 30.0f, HY), 0.0f, Tier1Z, TopZ, Rng, TEXT("Bowl_EastGallery"));

	// 中央斗兽场天井零星掩体与弹射跳板
	const int32 PitCovers = FMath::Clamp(FMath::RoundToInt(4.0f * FMath::Clamp(ParapetAndPropDensity, 0.4f, 2.0f)), 2, 8);
	for (int32 i = 0; i < PitCovers; ++i)
	{
		const float A = (static_cast<float>(i) / PitCovers) * UE_TWO_PI;
		AddBox(FVector(FMath::Cos(A) * PitHX * 0.45f, FMath::Sin(A) * PitHY * 0.45f, 60.0f),
			FVector(210.0f, 58.0f, 120.0f), FMath::RadiansToDegrees(A) + 90.0f, EZonePalette::Yellow120,
			FString::Printf(TEXT("Bowl_PitCover_%d"), i + 1));
	}

	// 东西对称上环道斜坡 + 中央弹回二楼跳板（~22°缓坡兼容 AI 寻路）
	AddVerticalConnector(FVector2D(0.0f, -PitHY * 0.22f), FVector2D(0.0f, -PitHY), 0.0f, Tier1Z, 240.0f, true, TEXT("Bowl_ClimbW"));
	AddVerticalConnector(FVector2D(0.0f,  PitHY * 0.22f), FVector2D(0.0f,  PitHY), 0.0f, Tier1Z, 240.0f, true, TEXT("Bowl_ClimbE"));
	AddMechanism(EZoneMechType::JumpPad, FVector(0.0f, 0.0f, 2.0f), 0.0f, ENeonColorPreset::CyberCyan, 300.0f, TEXT("Bowl_CenterJumpPad"));

	// 头顶十字高空管道（跨过中央天井！）
	AddOverheadPipe(FVector2D(-PitHX, 0.0f), FVector2D(PitHX, 0.0f), Tier1Z + 70.0f, 160.0f, true,  TEXT("Bowl_CrossPipeNS"));
	AddOverheadPipe(FVector2D(0.0f, -PitHY), FVector2D(0.0f, PitHY), Tier1Z + 70.0f, 160.0f, false, TEXT("Bowl_CrossPipeWE"));
}

void ATacticalZoneBrush::BuildSiteRooftop_C(const FVector& EffSize, FRandomStream& Rng)
{
	// 变体 C: 双子塔对称天台 + 中央高速风口大道 + 多条串联管道桥
	const float HX = EffSize.X * 0.5f;
	const float HY = EffSize.Y * 0.5f;
	const float TopZ = FMath::Max(320.0f, EffSize.Z);
	const float Tier1Z = FMath::Min(290.0f, TopZ * 0.55f);

	const float ChasmHalfY = FMath::Clamp(EffSize.Y * 0.20f, 450.0f, 750.0f);
	if (bSpawnBaseFloor)
	{
		AddSlab(0.0f, 0.0f, 0.0f, EffSize.X, EffSize.Y, 50.0f, EZonePalette::FloorGrey, TEXT("Twin_Floor"));
	}

	// 西(-Y)与东(+Y)双子主楼
	AddSmartBuilding(FVector2D(-HX + 240.0f, -HY + 120.0f), FVector2D(HX - 240.0f, -ChasmHalfY), 0.0f, Tier1Z, TopZ, Rng, TEXT("TwinTower_West"));
	AddSmartBuilding(FVector2D(-HX + 240.0f,  ChasmHalfY), FVector2D(HX - 240.0f,  HY - 120.0f), 0.0f, Tier1Z, TopZ, Rng, TEXT("TwinTower_East"));

	// 中央风口大道：随长度自动增多加速板与错位掩体
	const int32 SegCount = FMath::Max(2, FMath::RoundToInt(EffSize.X / 950.0f));
	for (int32 i = 0; i < SegCount; ++i)
	{
		const float XPos = FMath::Lerp(-HX + 450.0f, HX - 450.0f, (i + 0.5f) / SegCount);
		const float YSide = (i % 2 == 0) ? -ChasmHalfY * 0.38f : ChasmHalfY * 0.38f;
		AddBox(FVector(XPos, YSide, 60.0f), FVector(220.0f, 60.0f, 120.0f), 15.0f * (i % 2 == 0 ? 1 : -1), EZonePalette::Yellow120,
			FString::Printf(TEXT("Twin_AvenueCover_%d"), i + 1));
		AddMechanism(EZoneMechType::SpeedBoostPad, FVector(XPos, -YSide * 0.6f, 2.0f), 0.0f, ENeonColorPreset::ToxicGreen, 260.0f,
			FString::Printf(TEXT("Twin_SpeedPad_%d"), i + 1));

		// 横跨双子楼的高空管道桥（交替实心管 / 断管）
		AddOverheadPipe(FVector2D(XPos, -ChasmHalfY), FVector2D(XPos, ChasmHalfY), Tier1Z, 165.0f, (i % 2 == 1),
			FString::Printf(TEXT("Twin_SkyPipe_%d"), i + 1));
	}

	// 双侧沿外墙贴边上楼斜坡/跳板（避免斜坡穿入楼体墙面）
	const float TwinRampRun = FMath::Clamp(Tier1Z * 2.15f, 420.0f, 680.0f);
	AddVerticalConnector(FVector2D(-HX + 260.0f, -ChasmHalfY + 115.0f), FVector2D(-HX + 260.0f + TwinRampRun, -ChasmHalfY + 115.0f), 0.0f, Tier1Z, 220.0f, true, TEXT("Twin_ClimbW"));
	AddVerticalConnector(FVector2D( HX - 260.0f,  ChasmHalfY - 115.0f), FVector2D( HX - 260.0f - TwinRampRun,  ChasmHalfY - 115.0f), 0.0f, Tier1Z, 220.0f, false, TEXT("Twin_ClimbE"));
}

// =============================================================================
// 大类 2: Left_Risk（左路高压/突进狭长通道 —— A / B / C）
// =============================================================================

void ATacticalZoneBrush::BuildLeftRisk_A(const FVector& EffSize, FRandomStream& Rng)
{
	// 变体 A: 极速赌博直道（无正面矮墙掩体，靠高速加速板硬冲穿透交叉火力）
	const float HX = EffSize.X * 0.5f;
	const float HY = EffSize.Y * 0.5f;
	const float SideH = FMath::Min(340.0f, FMath::Max(220.0f, EffSize.Z));

	if (bSpawnBaseFloor)
	{
		AddSlab(0.0f, 0.0f, 0.0f, EffSize.X, EffSize.Y, 50.0f, EZonePalette::FloorGrey, TEXT("LeftA_Floor"));
	}

	// 两侧导流界墙（只保留边缘低栏 + 远处高墙，不给正面掩体）
	AddParapetEdge(FVector2D(-HX + 80.0f, -HY + 35.0f), FVector2D(HX - 80.0f, -HY + 35.0f), 0.0f, false, Rng, TEXT("LeftA_RailW"));
	AddBox(FVector(0.0f, HY - 40.0f, SideH * 0.5f), FVector(EffSize.X, 80.0f, SideH), 0.0f, EZonePalette::Purple340, TEXT("LeftA_SideWallE"));

	const int32 NumPads = FMath::Max(2, FMath::RoundToInt(EffSize.X / 950.0f));
	for (int32 i = 0; i < NumPads; ++i)
	{
		const float XPos = FMath::Lerp(-HX + 450.0f, HX - 450.0f, (i + 0.5f) / NumPads);
		AddMechanism(EZoneMechType::SpeedBoostPad, FVector(XPos, 0.0f, 2.0f), 0.0f, ENeonColorPreset::NeonAmber, 380.0f,
			FString::Printf(TEXT("LeftA_SpeedPad_%d"), i + 1));
		if (bAutoSpawnNeon)
		{
			AddMechanism(EZoneMechType::NeonStrip, FVector(XPos, HY - 90.0f, SideH * 0.65f), 90.0f, ENeonColorPreset::NeonAmber, 420.0f,
				FString::Printf(TEXT("LeftA_Neon_%d"), i + 1));
		}
	}
}

void ATacticalZoneBrush::BuildLeftRisk_B(const FVector& EffSize, FRandomStream& Rng)
{
	// 变体 B: S 形锯齿走廊 + 130cm 滑铲狗洞隔断（拉长自动按 650cm 一组增长隔板与狗洞）
	const float HX = EffSize.X * 0.5f;
	const float HY = EffSize.Y * 0.5f;
	const float WallH = FMath::Clamp(EffSize.Z, 260.0f, 380.0f);

	if (bSpawnBaseFloor)
	{
		AddSlab(0.0f, 0.0f, 0.0f, EffSize.X, EffSize.Y, 50.0f, EZonePalette::FloorGrey, TEXT("LeftB_Floor"));
	}

	AddBox(FVector(0.0f, -HY + 35.0f, WallH * 0.5f), FVector(EffSize.X, 70.0f, WallH), 0.0f, EZonePalette::Purple340, TEXT("LeftB_OuterW"));
	AddBox(FVector(0.0f,  HY - 35.0f, WallH * 0.5f), FVector(EffSize.X, 70.0f, WallH), 0.0f, EZonePalette::Purple340, TEXT("LeftB_OuterE"));

	const int32 NumBaffles = FMath::Max(2, FMath::RoundToInt(EffSize.X / 680.0f));
	const float ClearCorridorY = FMath::Max(320.0f, EffSize.Y - 140.0f);
	const float BaffleLen = ClearCorridorY * 0.56f;

	for (int32 i = 0; i < NumBaffles; ++i)
	{
		const float XPos = FMath::Lerp(-HX + 450.0f, HX - 450.0f, (i + 0.5f) / NumBaffles);
		const bool bFromLeft = (i % 2 == 0);
		const float BaffleCenterY = bFromLeft ? (-HY + 70.0f + BaffleLen * 0.5f) : (HY - 70.0f - BaffleLen * 0.5f);

		const bool bIsSlideVent = (Rng.FRand() < SlideVentRatio);
		if (bIsSlideVent)
		{
			// 130cm 以上悬吊遮挡板：可滑铲抄近道，不必绕 S 形死角
			const float LintelH = FMath::Max(90.0f, WallH - 130.0f);
			AddBox(FVector(XPos, BaffleCenterY, 130.0f + LintelH * 0.5f), FVector(55.0f, BaffleLen, LintelH), 0.0f, EZonePalette::Yellow120,
				FString::Printf(TEXT("LeftB_SlideBaffle_%d"), i + 1));
		}
		else
		{
			AddBox(FVector(XPos, BaffleCenterY, WallH * 0.5f), FVector(55.0f, BaffleLen, WallH), 0.0f, EZonePalette::FloorGrey,
				FString::Printf(TEXT("LeftB_SolidBaffle_%d"), i + 1));
			AddBox(FVector(XPos + 140.0f, BaffleCenterY, 60.0f), FVector(120.0f, BaffleLen * 0.45f, 120.0f), 0.0f, EZonePalette::Yellow120,
				FString::Printf(TEXT("LeftB_CornerCover_%d"), i + 1));
		}
	}
}

void ATacticalZoneBrush::BuildLeftRisk_C(const FVector& EffSize, FRandomStream& Rng)
{
	// 变体 C: 断桥冲刺 / 蹬墙跳跑酷道（真地面断口 + 340cm 高侧蹬墙）
	const float HX = EffSize.X * 0.5f;
	const float HY = EffSize.Y * 0.5f;
	const float WallH = FMath::Max(340.0f, EffSize.Z);

	const float GapLen = 330.0f;
	const int32 NumIslands = FMath::Max(2, FMath::RoundToInt(EffSize.X / 880.0f));
	const float TotalGaps = GapLen * static_cast<float>(NumIslands - 1);
	const float IslandLen = FMath::Max(320.0f, (EffSize.X - TotalGaps) / static_cast<float>(NumIslands));

	for (int32 i = 0; i < NumIslands; ++i)
	{
		const float StartX = -HX + i * (IslandLen + GapLen);
		const float MidX = StartX + IslandLen * 0.5f;
		AddSlab(MidX, 0.0f, 0.0f, IslandLen, EffSize.Y * 0.72f, 50.0f, EZonePalette::FloorGrey,
			FString::Printf(TEXT("LeftC_Island_%d"), i + 1));

		if (i < NumIslands - 1)
		{
			const float GapMidX = StartX + IslandLen + GapLen * 0.5f;
			const float WallSideY = (i % 2 == 0) ? (-HY + 55.0f) : (HY - 55.0f);
			// 断口边立 340cm 蹬墙跳跑酷墙面 + 橙色 330cm 冲刺参考线
			AddBox(FVector(GapMidX, WallSideY, WallH * 0.5f), FVector(GapLen + 260.0f, 65.0f, WallH), 0.0f, EZonePalette::Purple340,
				FString::Printf(TEXT("LeftC_WallRun_%d"), i + 1));
			AddBox(FVector(GapMidX, 0.0f, 5.0f), FVector(GapLen, 110.0f, 10.0f), 0.0f, EZonePalette::OrangeNoCol,
				FString::Printf(TEXT("LeftC_DashGap_%d"), i + 1));
			if (bAutoSpawnNeon)
			{
				AddMechanism(EZoneMechType::NeonStrip, FVector(GapMidX, WallSideY * 0.85f, WallH * 0.6f), (i % 2 == 0) ? 90.0f : -90.0f,
					ENeonColorPreset::CyberCyan, 360.0f, FString::Printf(TEXT("LeftC_Neon_%d"), i + 1));
			}
		}
	}
	(void)Rng;
}

// =============================================================================
// 大类 3: Mid_Hub（中路掩体拉锯/立体枢纽 —— A / B / C）
// =============================================================================

void ATacticalZoneBrush::BuildMidHub_A(const FVector& EffSize, FRandomStream& Rng)
{
	// 变体 A: 错落共享 120cm 矮墙群 + 95cm 翻越跳块（按长宽网格自动增殖单元）
	const float HX = EffSize.X * 0.5f;
	const float HY = EffSize.Y * 0.5f;
	if (bSpawnBaseFloor)
	{
		AddSlab(0.0f, 0.0f, 0.0f, EffSize.X, EffSize.Y, 50.0f, EZonePalette::FloorGrey, TEXT("MidA_Floor"));
	}

	const int32 Cols = FMath::Max(2, FMath::RoundToInt(EffSize.X / 720.0f));
	const int32 Rows = FMath::Max(2, FMath::RoundToInt(EffSize.Y / 720.0f));

	for (int32 ix = 0; ix < Cols; ++ix)
	{
		for (int32 iy = 0; iy < Rows; ++iy)
		{
			const float PX = FMath::Lerp(-HX + 360.0f, HX - 360.0f, (ix + 0.5f) / Cols) + Rng.FRandRange(-70.0f, 70.0f);
			const float PY = FMath::Lerp(-HY + 360.0f, HY - 360.0f, (iy + 0.5f) / Rows) + Rng.FRandRange(-70.0f, 70.0f);
			const float Yaw = ((ix + iy) % 2 == 0) ? Rng.FRandRange(-20.0f, 20.0f) : 90.0f + Rng.FRandRange(-20.0f, 20.0f);

			AddBox(FVector(PX, PY, 60.0f), FVector(60.0f, 260.0f, 120.0f), Yaw, EZonePalette::Yellow120,
				FString::Printf(TEXT("MidA_Cover_%d_%d"), ix, iy));

			// 每隔一格加一块 95cm 绿跳块支持快速翻台
			if ((ix + iy) % 2 == 1)
			{
				AddBox(FVector(PX + 170.0f, PY + 140.0f, 47.5f), FVector(190.0f, 190.0f, 95.0f), 0.0f, EZonePalette::Green95,
					FString::Printf(TEXT("MidA_Hop95_%d_%d"), ix, iy));
			}
		}
	}
}

void ATacticalZoneBrush::BuildMidHub_B(const FVector& EffSize, FRandomStream& Rng)
{
	// 变体 B: 顶天大粗柱阵 + 柱脚斜掩体（专克高台炮塔蓄力红线、强迫秦王绕柱近战）
	const float HX = EffSize.X * 0.5f;
	const float HY = EffSize.Y * 0.5f;
	const float PillarH = FMath::Max(340.0f, EffSize.Z);

	if (bSpawnBaseFloor)
	{
		AddSlab(0.0f, 0.0f, 0.0f, EffSize.X, EffSize.Y, 50.0f, EZonePalette::FloorGrey, TEXT("MidB_Floor"));
	}

	const int32 Cols = FMath::Max(2, FMath::RoundToInt(EffSize.X / 880.0f));
	const int32 Rows = FMath::Max(1, FMath::RoundToInt(EffSize.Y / 880.0f));

	for (int32 ix = 0; ix < Cols; ++ix)
	{
		for (int32 iy = 0; iy < Rows; ++iy)
		{
			const float StaggerY = (Rows == 1) ? ((ix % 2 == 0) ? -140.0f : 140.0f) : 0.0f;
			const float PX = FMath::Lerp(-HX + 420.0f, HX - 420.0f, (ix + 0.5f) / Cols);
			const float PY = (Rows == 1) ? StaggerY : FMath::Lerp(-HY + 420.0f, HY - 420.0f, (iy + 0.5f) / Rows);

			AddBox(FVector(PX, PY, PillarH * 0.5f), FVector(175.0f, 175.0f, PillarH), 0.0f, EZonePalette::CyanViolet580,
				FString::Printf(TEXT("MidB_MegaPillar_%d_%d"), ix, iy));

			// 柱脚两侧斜向护盾墙
			AddBox(FVector(PX - 155.0f, PY + 145.0f, 60.0f), FVector(180.0f, 55.0f, 120.0f), 45.0f, EZonePalette::Yellow120,
				FString::Printf(TEXT("MidB_SkirtL_%d_%d"), ix, iy));
			AddBox(FVector(PX + 155.0f, PY - 145.0f, 60.0f), FVector(180.0f, 55.0f, 120.0f), 45.0f, EZonePalette::Yellow120,
				FString::Printf(TEXT("MidB_SkirtR_%d_%d"), ix, iy));
		}
	}
	(void)Rng;
}

void ATacticalZoneBrush::BuildMidHub_C(const FVector& EffSize, FRandomStream& Rng)
{
	// 变体 C: 双层过街天桥（桥下可高速滑铲穿越、桥上可 290cm 抢高对枪）
	const float HX = EffSize.X * 0.5f;
	const float HY = EffSize.Y * 0.5f;
	const float BridgeZ = FMath::Clamp(EffSize.Z * 0.55f, 260.0f, 340.0f);

	if (bSpawnBaseFloor)
	{
		AddSlab(0.0f, 0.0f, 0.0f, EffSize.X, EffSize.Y, 50.0f, EZonePalette::FloorGrey, TEXT("MidC_Floor"));
	}

	// 横向拉长自动生出 1~2 座立体过街天桥（留足两端 ~25° 上桥引坡长度）
	const int32 NumBridges = FMath::Max(1, FMath::RoundToInt(EffSize.X / 1800.0f));
	const float BridgeWidth = FMath::Clamp(EffSize.X * 0.16f, 340.0f, 480.0f);
	const float DeckSpanY = EffSize.Y * 0.54f;

	for (int32 b = 0; b < NumBridges; ++b)
	{
		const float BX = (NumBridges == 1) ? 0.0f : FMath::Lerp(-HX * 0.45f, HX * 0.45f, static_cast<float>(b) / (NumBridges - 1));
		AddSlab(BX, 0.0f, BridgeZ, BridgeWidth, DeckSpanY, 45.0f, EZonePalette::FloorGrey,
			FString::Printf(TEXT("MidC_Overpass_%d"), b + 1));

		// 桥面双侧垛口护栏
		AddParapetEdge(FVector2D(BX - BridgeWidth * 0.42f, -DeckSpanY * 0.45f),
			FVector2D(BX - BridgeWidth * 0.42f, DeckSpanY * 0.45f), BridgeZ, true, Rng, FString::Printf(TEXT("MidC_ParW_%d"), b + 1));
		AddParapetEdge(FVector2D(BX + BridgeWidth * 0.42f, -DeckSpanY * 0.45f),
			FVector2D(BX + BridgeWidth * 0.42f, DeckSpanY * 0.45f), BridgeZ, true, Rng, FString::Printf(TEXT("MidC_ParE_%d"), b + 1));

		// 桥墩立柱（架空保证桥下 >= 240cm 高度穿行）
		const float PierH = BridgeZ - 45.0f;
		AddBox(FVector(BX, -DeckSpanY * 0.35f, PierH * 0.5f), FVector(90.0f, 90.0f, PierH), 0.0f, EZonePalette::Purple340,
			FString::Printf(TEXT("MidC_PierW_%d"), b + 1));
		AddBox(FVector(BX,  DeckSpanY * 0.35f, PierH * 0.5f), FVector(90.0f, 90.0f, PierH), 0.0f, EZonePalette::Purple340,
			FString::Printf(TEXT("MidC_PierE_%d"), b + 1));

		// 两端上桥斜坡或弹射跳板
		AddVerticalConnector(FVector2D(BX, -HY + 140.0f), FVector2D(BX, -DeckSpanY * 0.5f), 0.0f, BridgeZ, 260.0f, true,
			FString::Printf(TEXT("MidC_UpW_%d"), b + 1));
		AddVerticalConnector(FVector2D(BX,  HY - 140.0f), FVector2D(BX,  DeckSpanY * 0.5f), 0.0f, BridgeZ, 260.0f, false,
			FString::Printf(TEXT("MidC_UpE_%d"), b + 1));
	}

	if (bAutoSpawnNeon)
	{
		AddMechanism(EZoneMechType::NeonStrip, FVector(0.0f, 0.0f, BridgeZ - 55.0f), 0.0f, ENeonColorPreset::CyberCyan, 420.0f, TEXT("MidC_UnderNeon"));
	}
}

// =============================================================================
// 大类 4: Right_Vertical（右路视觉引导 / 快速上高 —— A / B / C）
// =============================================================================

void ATacticalZoneBrush::BuildRightVertical_A(const FVector& EffSize, FRandomStream& Rng)
{
	// 变体 A: 经典三连梯级高台（引导 95cm -> 二段跳 195cm -> 智能建筑长台 290cm -> 580cm 制高顶）
	const float HX = EffSize.X * 0.5f;
	const float HY = EffSize.Y * 0.5f;
	const float TopZ = FMath::Max(320.0f, EffSize.Z);
	const float Tier1Z = FMath::Min(290.0f, TopZ * 0.55f);

	if (bSpawnBaseFloor)
	{
		AddSlab(0.0f, 0.0f, 0.0f, EffSize.X, EffSize.Y, 50.0f, EZonePalette::FloorGrey, TEXT("RightA_Floor"));
	}

	// 入口 -20° 视觉引导矮墙
	AddBox(FVector(-HX + 260.0f, -HY * 0.45f, 60.0f), FVector(60.0f, 260.0f, 120.0f), -20.0f, EZonePalette::Yellow120, TEXT("RightA_GuideCover"));

	// 右侧智能阶梯长高台（支持 U2 掏空柱廊/狗洞 + 随长度自动增多侧面登顶口）
	AddSmartBuilding(FVector2D(-HX + 680.0f, -HY * 0.15f), FVector2D(HX - 180.0f, HY - 120.0f), 0.0f, Tier1Z, TopZ, Rng, TEXT("RightA_TerraceBuilding"));

	const int32 NumSteps = FMath::Max(1, FMath::RoundToInt(EffSize.X / 1300.0f));
	for (int32 i = 0; i < NumSteps; ++i)
	{
		const float SX = FMath::Lerp(-HX + 350.0f, HX - 550.0f, static_cast<float>(i) / FMath::Max(1, NumSteps));
		AddBox(FVector(SX, -HY * 0.45f, 47.5f), FVector(210.0f, 210.0f, 95.0f), 0.0f, EZonePalette::Green95,
			FString::Printf(TEXT("RightA_Step95_%d"), i + 1));
		AddBox(FVector(SX + 310.0f, -HY * 0.35f, 97.5f), FVector(230.0f, 230.0f, 195.0f), 0.0f, EZonePalette::Blue195,
			FString::Printf(TEXT("RightA_Step195_%d"), i + 1));
	}

	if (bAutoSpawnNeon)
	{
		AddMechanism(EZoneMechType::NeonStrip, FVector(-HX + 680.0f, -HY * 0.18f, Tier1Z - 40.0f), -90.0f, ENeonColorPreset::HotMagenta, 420.0f, TEXT("RightA_NeonEntry"));
	}
}

void ATacticalZoneBrush::BuildRightVertical_B(const FVector& EffSize, FRandomStream& Rng)
{
	// 变体 B: 折返超频红斜坡（连续 25° 斜坡从 0 -> 290 -> TopZ，不减速飙车直冲 & 怪物可强追）
	const float HX = EffSize.X * 0.5f;
	const float HY = EffSize.Y * 0.5f;
	const float TopZ = FMath::Max(320.0f, EffSize.Z);
	const float MidZ = FMath::Min(290.0f, TopZ * 0.52f);

	if (bSpawnBaseFloor)
	{
		AddSlab(0.0f, 0.0f, 0.0f, EffSize.X, EffSize.Y, 50.0f, EZonePalette::FloorGrey, TEXT("RightB_Floor"));
	}

	// 中段转角平台 (MidZ) + 顶层瞭望平台 (TopZ)
	const float PadW = FMath::Clamp(EffSize.Y * 0.36f, 340.0f, 520.0f);
	AddSmartBuilding(FVector2D(HX - 760.0f, -HY + 140.0f), FVector2D(HX - 140.0f, 0.0f), 0.0f, MidZ, MidZ, Rng, TEXT("RightB_TurnDeck"));
	AddSmartBuilding(FVector2D(-HX + 240.0f, 120.0f), FVector2D(HX - 780.0f, HY - 120.0f), 0.0f, TopZ, TopZ, Rng, TEXT("RightB_TopDeck"));

	// 两段折返斜坡：锁定合理坡长 (~22-26°)，下段爬至 TurnDeck；上段折返爬至 TopDeck
	const float R1End = HX - 760.0f;
	const float R1Start = FMath::Max(-HX + 260.0f, R1End - FMath::Clamp(MidZ * 2.4f, 520.0f, 820.0f));
	const float R2Start = HX - 420.0f;
	const float R2End = FMath::Max(-HX + 520.0f, R2Start - FMath::Clamp((TopZ - MidZ) * 2.4f, 520.0f, 820.0f));
	AddWalkableRamp(FVector2D(R1Start, -PadW * 0.55f), FVector2D(R1End, -PadW * 0.55f), 0.0f, MidZ, 280.0f, TEXT("RightB_Ramp1"));
	AddWalkableRamp(FVector2D(R2Start, 120.0f + PadW * 0.45f), FVector2D(R2End, 120.0f + PadW * 0.45f), MidZ, TopZ, 280.0f, TEXT("RightB_Ramp2"));
	AddMechanism(EZoneMechType::SpeedBoostPad, FVector(R1Start - 40.0f, -PadW * 0.55f, 2.0f), 0.0f, ENeonColorPreset::ToxicGreen, 260.0f, TEXT("RightB_BoostStart"));
}

void ATacticalZoneBrush::BuildRightVertical_C(const FVector& EffSize, FRandomStream& Rng)
{
	// 变体 C: 弹射板浮岛阵（随长度增殖交替高台浮岛 + BP_JumpPad + 悬空管道串联）
	const float HX = EffSize.X * 0.5f;
	const float HY = EffSize.Y * 0.5f;
	const float TopZ = FMath::Max(340.0f, EffSize.Z);
	const float LowZ = FMath::Min(260.0f, TopZ * 0.48f);

	if (bSpawnBaseFloor)
	{
		AddSlab(0.0f, 0.0f, 0.0f, EffSize.X, EffSize.Y, 50.0f, EZonePalette::FloorGrey, TEXT("RightC_Floor"));
	}

	const int32 NumIslands = FMath::Max(2, FMath::RoundToInt(EffSize.X / 880.0f));
	FVector2D PrevCenter = FVector2D(-HX + 350.0f, 0.0f);

	for (int32 i = 0; i < NumIslands; ++i)
	{
		const float IX = FMath::Lerp(-HX + 480.0f, HX - 480.0f, static_cast<float>(i) / FMath::Max(1, NumIslands - 1));
		const float IY = (i % 2 == 0) ? -HY * 0.30f : HY * 0.30f;
		const float IZ = (i % 2 == 0) ? LowZ : TopZ;
		const float Side = 420.0f;

		// 支持底层掏空或悬空柱墩浮岛
		if (bHollowGroundFloor)
		{
			AddSlab(IX, IY, IZ, Side, Side, 48.0f, (i % 2 == 0) ? EZonePalette::Purple340 : EZonePalette::CyanViolet580,
				FString::Printf(TEXT("RightC_FloatIsland_%d"), i + 1));
			AddBox(FVector(IX, IY, (IZ - 48.0f) * 0.5f), FVector(110.0f, 110.0f, IZ - 48.0f), 0.0f, EZonePalette::FloorGrey,
				FString::Printf(TEXT("RightC_Pier_%d"), i + 1));
		}
		else
		{
			AddBox(FVector(IX, IY, IZ * 0.5f), FVector(Side, Side, IZ), 0.0f, (i % 2 == 0) ? EZonePalette::Purple340 : EZonePalette::CyanViolet580,
				FString::Printf(TEXT("RightC_SolidIsland_%d"), i + 1));
		}

		AddParapetEdge(FVector2D(IX - Side * 0.4f, IY - Side * 0.4f), FVector2D(IX + Side * 0.4f, IY - Side * 0.4f), IZ, true, Rng,
			FString::Printf(TEXT("RightC_Par_%d"), i + 1));

		if (i == 0)
		{
			// 地面入口弹射上首座浮岛
			AddMechanism(EZoneMechType::JumpPad, FVector(IX - 340.0f, IY, 2.0f), 0.0f, ENeonColorPreset::HotMagenta, 320.0f, TEXT("RightC_EntryJumpPad"));
		}
		else
		{
			AddMechanism(EZoneMechType::JumpPad, FVector(PrevCenter.X, PrevCenter.Y, LowZ + 2.0f), 0.0f, ENeonColorPreset::CyberCyan, 300.0f,
				FString::Printf(TEXT("RightC_HopPad_%d"), i));
			AddOverheadPipe(PrevCenter, FVector2D(IX, IY), (LowZ + IZ) * 0.5f, 130.0f, true, FString::Printf(TEXT("RightC_Pipe_%d"), i));
		}
		PrevCenter = FVector2D(IX, IY);
	}
}
