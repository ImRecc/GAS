# 场景氛围、AI 立体机动与模块化关卡工具链阶段交付报告 (`LEVEL_TOOLING_STAGE_REPORT.md`)

> **交付日期**：2026-12-02  
> **基准工程**：Unreal Engine 5.8 (DX12 / SM6) ｜ 目标硬件 **NVIDIA GTX 1660 Super (6GB)** @ 1080p 60–120 FPS  
> **角色机动尺规**：`MaxWalkSpeed = 650 cm/s`｜单跳顶点 `~107.8 cm`｜二段跳 `~215 cm`｜Dash 跨度 `~350 cm`｜滑铲通道高度 `130 cm`｜`MaxStepHeight = 45 cm`｜`WalkableFloorAngle = 44.77°`

---

## 1. 阶段总结：从“逐个调盒子”到“搭底盘 → 摆预制件 → 一键智能化”

本阶段完整打通了 **氛围视觉 → AI 立体追击与越障 → 整体式战术预制件 → 自动化导航与高低分层遭遇战收尾** 四层管线，彻底解决“手动抠白盒太慢”和“AI 卡管/不会上下高台”的核心痛点：

1. **阶段 1：雨夜赛博氛围层**（详见 [RAIN_NIGHT_SCENE_DOC.md](file:///d:/UE5/GAS/RAIN_NIGHT_SCENE_DOC.md) & [SCENE_AND_LEVEL_MASTER_DOC.md](file:///d:/UE5/GAS/SCENE_AND_LEVEL_MASTER_DOC.md)）：无 Lumen 月光 + 静态天光 + `#1E354A` 50m 体积雾 + EV100 锁曝 + `BP_NeonLightStrip` + `NS_CyberMotes` 浮尘 + `BP_FloorMistSheet` 贴地雾 + 95 栋 ISM 远景摩天楼。
2. **阶段 2：AI 立体机动与 3D 抛物线跳砸**：
   - 解决 `BP_Bot_Elite_Vanguard`（碰撞体全高 `237.6cm`）卡在架空管道下的问题，将架空管底面净空抬高至 `≥ 278cm`；
   - 新增 `ADoomSmartNavLink`（`50–140cm` 矮障优先复用玩家 `GA_vault`，高差/断口自动走 `CFLF_LaunchCharacterArcToLocation` 无空中摩擦闭式抛物线）与 `ADoomNavLinkAutoBuilder` 一键全图扫描铺桥；
   - 新增 `GA_Bot_EliteArcSlam`（含头顶两段射线净空 `bHasArcClearance`、半血变招 `EliteFollowupUppercut` 与悬崖向下贴地吸附），已在 [t_回字型1](file:///d:/UE5/GAS/Content/maps/testMap/t_回字型1.umap) 验证通过。
3. **阶段 3：整体式战术预制件 (`BP_Mod_*`) + 起伏坡谷底盘 + 一键收尾与高低分层刷怪**：
   - 基于 `ATacticalPrefabBase` 生成 8 个**整体式蓝图预制件**（永不炸碎成散块，拖大不拉扁纹理）及世界坐标三平面无拉伸 PBR 母材质；
   - 生成 [t_起伏坡谷_摆件底盘](file:///d:/UE5/GAS/Content/maps/testMap/t_起伏坡谷_摆件底盘.umap) 参考地形与规划框；
   - 新建通用一键收尾工具 [finalize_level_ai_and_waves.py](file:///d:/UE5/GAS/Scripts/finalize_level_ai_and_waves.py)，一键清理标注、扫描生成 `BP_SmartNavLink`、并**按相对海拔自动分层生成 3 波次遭遇战**（高处出炮台/远程，矮处出近战/精英）。

---

## 2. 全量交付资产与源码索引

| 分类 | 核心文件 / 资产路径 | 核心作用 |
| :--- | :--- | :--- |
| **AI 立体机动 C++** | [DoomSmartNavLink.h](file:///d:/UE5/GAS/Source/GAS/DoomSmartNavLink.h) / [DoomSmartNavLink.cpp](file:///d:/UE5/GAS/Source/GAS/DoomSmartNavLink.cpp) | `ADoomSmartNavLink` 智能跳跃/复用 `GA_vault` + `ADoomNavLinkAutoBuilder` 全图自动扫桥 |
| **精英 3D 跳砸 C++** | [GA_Bot_ArcSlam.h](file:///d:/UE5/GAS/Source/GAS/GA_Bot_ArcSlam.h) / [GA_Bot_ArcSlam.cpp](file:///d:/UE5/GAS/Source/GAS/GA_Bot_ArcSlam.cpp) | 3D 抛物线越障跳砸 + 速度提前量 + 半血变招连段 |
| **AI 态势与发射库** | [FPSAnimFunctionLibrary.h](file:///d:/UE5/GAS/Source/GAS/FPSAnimFunctionLibrary.h) / [FPSAnimFunctionLibrary_AI.cpp](file:///d:/UE5/GAS/Source/GAS/FPSAnimFunctionLibrary_AI.cpp) | `CFLF_CalculateArcLaunchVelocity` / `CFLF_LaunchCharacterArcToLocation` / `bHasArcClearance` |
| **模块化预制件 C++** | [TacticalPrefabBase.h](file:///d:/UE5/GAS/Source/GAS/TacticalPrefabBase.h) / [TacticalPrefabBase.cpp](file:///d:/UE5/GAS/Source/GAS/TacticalPrefabBase.cpp) | 8 大 `BP_Mod_*` 整体建筑与箱堆生成器 + 6 槽 ISM 合批 + `ToggleVisualTheme` + `CustomCrateMesh` |
| **架空管道净空修复** | [TacticalZoneBrush.cpp](file:///d:/UE5/GAS/Source/GAS/TacticalZoneBrush.cpp) | 强制架空管 `SafeTopZ ≥ 340cm`（底面 `≥ 278cm`），杜绝卡头 |
| **8 大 `BP_Mod_*` 蓝图** | `/Game/bps/levelMap/Prefabs/BP_Mod_*` (由 [build_tactical_prefabs.py](file:///d:/UE5/GAS/Scripts/build_tactical_prefabs.py) 生成) | `SkylightRoom` / `CollapsedRuin` / `AntiCampSpire` / `CantileverPad` / `LCover90` / `Crate_Step40` / `Crate_Vault110` / `CrateCluster` |
| **三平面 PBR 材质** | `/Game/bps/levelMap/Prefabs/Materials/M_Prefab_WorldAligned_Master` + 3 套 `MI_Prefab_*_WA` | 世界空间三平面投影（任意缩放旋转 UV 零拉伸），一键替换白盒色 |
| **地形与遭遇战脚本** | [build_terraced_sandbox_blueprint.py](file:///d:/UE5/GAS/Scripts/build_terraced_sandbox_blueprint.py) / [setup_rooftop1_encounter.py](file:///d:/UE5/GAS/Scripts/setup_rooftop1_encounter.py) | 44m×38m 起伏坡谷规划底盘 & 3 波次 22 怪结构体直接序列化复用模块 |
| **一键关卡收尾工具** | [finalize_level_ai_and_waves.py](file:///d:/UE5/GAS/Scripts/finalize_level_ai_and_waves.py) | 删规划框 + 全图扫 `BP_SmartNavLink` + 按高/中/低海拔权重自动布波 |
| **现役测试关卡** | [t_回字型1](file:///d:/UE5/GAS/Content/maps/testMap/t_回字型1.umap) / [t_起伏坡谷_摆件底盘](file:///d:/UE5/GAS/Content/maps/testMap/t_起伏坡谷_摆件底盘.umap) | 天台 3 波验证图 & 起伏坡谷预制件实战图 |

---

## 3. 本次排查出的 UE 5.8 Python 坑点与修复记录

1. **为什么场景里的提示文字 (`Pin_*_Label`) 是倒过来的，且中文变成方框 `[][]`？**
   - **根因 1（轴向顺序错位）**：UE 5.8 Python `unreal.Rotator(a, b, c)` 位置参数顺序是 **`(Roll, Pitch, Yaw)`**，而不是 C++ `FRotator` 的 `(Pitch, Yaw, Roll)`！原脚本传入 `unreal.Rotator(0.0, 180.0, 0.0)` 时把 `180°` 赋给了 **`Pitch`**，直接把文字沿俯仰角翻了个底朝天；同一机制也导致部分 `Ramp_*` 斜坡把 `pitch_deg` 错塞进了 `Roll` 造成侧翻。
   - **根因 2（缺字库）**：`TextRenderActor` 默认字体 `RobotoDistanceField` 不含中文字符集，所以中文会显示为豆腐块 `[][]`。
   - **已修复**：已修正 [build_terraced_sandbox_blueprint.py](file:///d:/UE5/GAS/Scripts/build_terraced_sandbox_blueprint.py) 与 [setup_rooftop1_encounter.py](file:///d:/UE5/GAS/Scripts/setup_rooftop1_encounter.py) 中的 `unreal.Rotator(roll=..., pitch=..., yaw=...)` 关键字写法，并将 [build_terraced_sandbox_blueprint.py](file:///d:/UE5/GAS/Scripts/build_terraced_sandbox_blueprint.py) 浮动文字改为纯英文 ASCII 标注；[finalize_level_ai_and_waves.py](file:///d:/UE5/GAS/Scripts/finalize_level_ai_and_waves.py) 也全程使用关键字传参。
   - *(注：对于已经摆好的 `t_起伏坡谷_摆件底盘` 里旧的倒置 `Pin_*` 标注框，运行收尾脚本 Stage A 会直接清理干净；斜坡若保留手动调整后的角度，收尾脚本也不会覆盖你的地形摆件。)*

---

## 4. `BP_Mod_*` 预制件微调速查手册

所有 `BP_Mod_*` 均继承 [TacticalPrefabBase.h](file:///d:/UE5/GAS/Source/GAS/TacticalPrefabBase.h)，在编辑器选中任意一个即可在右侧 **Details 面板** 无损精修：

| 调整目标 | 具体操作位置 / 属性 | 说明与注意点 |
| :--- | :--- | :--- |
| **无损调长宽高** | 拖视口 3D 白色菱形控点 `SizeCornerHandle`，或直接按 **`R` 键缩放**，或填 `PrefabSizeCm` | 自动按 cm 离散切分立柱与门洞，**绝不会拉扁模型**；若遇到旋转贴图问题请切换世界材质 |
| **一键切换白盒 ↔ 雨夜材质** | `Details -> Prefab \| Actions -> ToggleVisualTheme` 按钮（或改 `VisualTheme`） | 在 `MetricWhitebox`（看尺规色块）与 `CyberRainPBR`（三平面无拉伸沥青/混凝土/钢构）间切换 |
| **小黑屋开关门/天窗/狗洞** | `Prefab \| 2. Room & Ruin`：`DoorLayout` / `bEnableRoofSkylight` / `bEnableSlideVent` / `bIncludeInteriorStepCrate` | 门洞严格 `≥ 245cm` 兼容精英怪，屋顶破洞与内角 110cm 垫脚箱可一键开关 |
| **停机坪上下斜坡方向** | `Prefab \| 2. Cantilever Pad`：`StairSide` (`FrontNegX` 等) / `bAddCornerCoverOnPad` | 直接改变衔接斜坡位于哪一侧，无需手动拆斜坡 |
| **箱堆 6 阵型与微错位** | `Prefab \| 3. Crates`：`CrateFormation` / `CrateStepHeightCm` (40) / `CrateUnitHeightCm` (110) / `bNaturalCrateJitter` / `RandomSeed` | `BP_Mod_CrateCluster` 可一键切换 `DoubleStack_220` / `Pyramid_Triangle` / `PeekGap_Slit` / `SlideArch_Portal` / `L_CoverBunker` / `Stairway_3Tier` |
| **替换真实 3D 美术箱模型** | `Prefab \| 4. Art & Materials -> CustomCrateMesh` + 4 个 `Override*Mat` 材质槽 | 放入任意商城木箱/军火箱 StaticMesh，C++ 自动读取包围盒并精确缩放到目标 cm 尺规高度 |
| **放在起伏地形/悬空处防穿透** | `Prefab \| 1. Core -> bAddGroundFloorSlab` | 放在已有平地上保持 `false` 防 Z-Fighting 闪烁；**放在 Landscape 斜坡或悬崖外延上请勾选 `true`** 并整体微往下压 `10~15cm` 贴地 |

---

## 5. 一键收尾脚本 & 高度分层刷怪说明

使用方式（在 UE5 编辑器打开任意做好的关卡后）：  
**菜单 `Tools -> Execute Python Script...` → 选择 [finalize_level_ai_and_waves.py](file:///d:/UE5/GAS/Scripts/finalize_level_ai_and_waves.py) → 完成后按 `Ctrl + S` 保存关卡。**

### 5.1 脚本做了什么
1. **Stage A**：自动清理 `DesignPins_DeleteAfterBuild` 占位框（不会动你的地形、灯光或 `BP_Mod_*`）。
2. **Stage B**：调用 `BP_NavLinkAutoBuilder` 覆盖整个 `NavMeshBoundsVolume`，按 `max_climb_height_cm = 350cm`（兼顾制高点价值）一键生成全图 `BP_SmartNavLink`。
   - **手动微调方法**：视口按 **`P`** 显示绿网与跳跃弧线，任意点选一条 `AutoNavLinks/SmartLink_*`，直接拖动它的 `LinkStartRelative` / `LinkEndRelative` 两个 3D 手柄或按 `Delete` 删掉多余的即可；需要运行时也画调试线可在顶部把 `DEBUG_DRAW_NAVLINKS = True`。
3. **Stage C（高度权重刷怪引擎）**：
   - 基于已烘焙 `RecastNavMesh` 做 3D 网格投影采样（并校验四向 55cm 边缘稳固度，在编辑器内还会做 `245cm` 头顶净空射线校验 + 避开 `PlayerStart` 周围 `750cm`）；
   - 自动提取关卡相对海拔 `BaseZ (P20)` 与 `MaxZ (P95)` 切成 3 层（若为纯平地则自动降级为距出生点远/中/近）：
     - **`High` 高点** (`SP_High_*`)：默认 `55% Turret` + `45% Ranged`；
     - **`Mid` 中台** (`SP_Mid_*`)：默认 `45% Ranged` + `35% Melee` + `20% Elite`；
     - **`Low` 矮处** (`SP_Low_*`)：默认 `65% Melee` + `25% Elite` + `10% Ranged`；
   - 按 3 波次（6 → 7 → 9 共 22 怪，第 3 波保底 2 只 `BP_Bot_Elite_Vanguard` 压阵）写入 `BP_EncounterManager`。脚本顶部 `RANDOM_SEED` 改成 `None` 可每次生成全新点位与波次组合。

---

## 6. 关于 UE5 `Landscape` Sculpting（平滑起伏地形）的可行性与实操规范

**完全可行，而且非常适合与我们现有这套工作流直接对接！**

1. **现有系统 100% 原生兼容 `Landscape`**：
   - **导航 (`RecastNavMesh`)**：UE5 的动态 `NavMesh` 原生支持 `Landscape` 高度场；
   - **智能跳点与收尾脚本**：[finalize_level_ai_and_waves.py](file:///d:/UE5/GAS/Scripts/finalize_level_ai_and_waves.py) 的 Stage C 已改为 **NavMesh 主采样**，`BP_NavLinkAutoBuilder`（`ECC_Visibility` 射线）也原生穿透并贴合 `Landscape` 曲面，雕塑完后照样一键扫桥 + 按海拔分层刷怪；
   - **`BP_Mod_*` 贴合坡地**：在起伏山坡放 `BP_Mod_SkylightRoom` / `CrateCluster` 时，勾选 `bAddGroundFloorSlab = True`，并将底座 Z 略向下按入坡面 `10~15cm` 消除悬空角即可。
2. **针对 GTX 1660 Super (6GB) 的推荐 Landscape 新建参数**：
   - 保持紧凑竞技场体量，切勿拉 2km 开放世界尺寸，推荐 **Component Size = `63×63 Quads`、`Sections Per Component = 1×1`、`Number of Components = 2×2`（约 `127m × 127m`）或缩成局部可用区**，默认 `Scale = (100, 100, 100)`；
   - 配合三平面世界材质 `M_Prefab_WorldAligned_Master` 或现有湿沥青/泥土材质即可零拉伸覆盖坡面。
3. **雕地形唯一要注意的两条游戏性红线**：
   - **坡度 `< 44°`**：角色 `WalkableFloorAngle = 44.77°`（建议用 Sculpt + Smooth 刷保持平缓，陡坡超过 `45°` 角色会滑落；需要断崖阻隔时故意刷出 `> 60°` 峭壁搭配 `BP_JumpPad` 或 `BP_SmartNavLink` 即可）；
   - **大平地只雕高低轮廓，掩体用 `BP_Mod_*`**：用 Landscape 雕出“高台坡、凹谷战壕、缓坡冲锋道”，然后再把 `BP_Mod_LCover90` / `BP_Mod_CrateCluster` / `BP_Mod_CantileverPad` 放上去，既顺滑又不失 FPS 的硬朗掩体架枪角度。

---

## 7. 下一阶段可选推进方向（供选择）

当前“白盒/坡谷构建 → AI 立体追击 → 刷怪收尾”工具链已经全部闭环。进入下一阶段，建议从以下 3 个方向中挑选 1 个作为主攻目标：

1. **方向 A：战斗爽感与关卡推进（多区域串场 + Boss 原型 + 音效/Hitstop）**  
   利用现有 `BP_EnergyGate`（已在 `BP_EncounterManager.TargetGates` 预留字段）把 `t_回字型1` 与 `t_起伏坡谷_摆件底盘` 或新区域串成“清场破门 → 冲锋推进 → 终极 Boss 战”的完整 3~5 分钟游玩切片，并补齐受击反馈/击杀音效与过场节奏。
2. **方向 B：武器轮盘 Phase 3~5 与枪械扩充**  
   按 [PROJECT_MAP.md](file:///d:/UE5/GAS/PROJECT_MAP.md) 第 6 节规划，完成武器轮盘 UMG 切片装配（`W_weaponWheel_v2`）、`bp_playerController` 接入与 120FPS 子弹时间切枪，并扩充 1~2 把贴合高机动跑酷的副武器（如霰弹/轨道炮）。
3. **方向 C：户外 `Landscape` Sculpt 实战图验证**  
   新建 1 张小型 `63×63 (2×2)` Landscape 起伏峡谷图，使用 `Landscape Sculpt + BP_Mod_* + finalize_level_ai_and_waves.py` 走通一遍纯顺滑地形实战闭环。
