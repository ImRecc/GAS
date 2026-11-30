# 场景氛围与白盒关卡总控技术档案 (`SCENE_AND_LEVEL_MASTER_DOC.md`)

> **文档定位**：汇总阶段 1（天空、远景、体积雾、霓虹、粒子/水面效果）与阶段 2（尺规积木、Buildify 区域刷子、PIE 遥测体检）的全部已落地资产、代码与自动化脚本，并给出**下一阶段白盒拼装、人机协同微调手段与参考资料**。  
> **硬件与渲染基线**：UE 5.8 (DX12 / SM6)｜**GTX 1660 Super (6GB)** @ 1080p 60–120 FPS（全程关闭 Lumen GI/Reflections 与 Virtual Shadow Maps，采用 `SSR + 静态天光捕获 + 50m 体积雾 + ISM 合批 + GPU 无碰撞粒子`）。  
> **角色机动尺规基准**：`MaxWalkSpeed = 650 cm/s`｜单跳顶点 `~107.8 cm`｜二段跳 `~215 cm`｜Dash 跨度 `~350 cm`（高速阈值 `> 900 cm/s`）｜滑铲通过高度 `130 cm`。

---

## 1. 全景系统架构图 (Architecture Overview)

```mermaid
flowchart TD
    subgraph Phase1 ["阶段 1: 雨夜赛博光影与氛围层"]
        Horizon["远景地平线三件套<br>(2000m 哑光底盘 + ISM 95栋摩天楼)"]
        Atmo["无 Lumen 夜景光雾<br>(月光 + 天光 + #1E354A 50m体积雾 + EV=0)"]
        Neon["BP_NeonLightStrip<br>(7色预设 / 无阴影体积光晕 / 零Tick静态)"]
        VFX["粒子与材质特化<br>(NS_CyberMotes 小方块 + BP_FloorMistSheet 贴地雾 + 归档雨丝/涟漪)"]
    end

    subgraph Phase2 ["阶段 2: 白盒生产、变形语法与压测闭环"]
        Kit["8 色尺规积木套装 (MetricKit)<br>(95/120/195/340/580cm + 350量尺 + 25度斜坡 + TopZ=0地板)"]
        Brush["BP_TacticalZoneBrush (Buildify 刷子)<br>(4大类 x 3变体=12构型 / 实时切分 / 掏空与狗洞 / 一键Bake)"]
        ScriptGen["build_cs_arena_template.py<br>(整套 CS 三线参数脚本)"]
        Telemetry["BP_PlaytestTelemetry -> latest_run.json<br>(0.25s 采样撞墙失速与 Bot 卡死)"]
        Vis["visualize_playtest_issues.py<br>(视口红球/黄球定位病灶)"]
    end

    Horizon & Atmo & Neon & VFX --> Scene["可玩赛博战场 (.umap)"]
    Kit --> Brush & ScriptGen --> Scene
    Scene -->|"进 PIE 打 2 分钟"| Telemetry
    Telemetry -->|"Output Log 一键可视化 / Agent 联合诊断"| Vis
    Vis -->|"Bake 后定点增删微调"| Scene
```

---

## 2. 第一阶段汇总：天空、地平线、雾效、霓虹与粒子系统

*(专项技术细节与踩坑避雷亦见 [RAIN_NIGHT_SCENE_DOC.md](file:///d:/UE5/GAS/RAIN_NIGHT_SCENE_DOC.md))*

### 2.1 天空与城市远景地平线 (`Scripts/build_city_horizon.py`)
* **2000m×2000m 深暗底盘 (`EnvHorizon_GroundSkirt`)**：采用 `/Game/customMaterials/LevelEnv/MI_Horizon_DarkMatte`（`Roughness = 0.96`，主动跳过高耗 SSR，消除地图边缘的灰蓝底板穿帮）。
* **单 Actor 合批天际线 (`EnvHorizon_Skyline_Actor`)**：使用 `InstancedStaticMeshComponent` 将 **95 栋摩天楼**（中圈 30 栋 + 远圈 65 栋，距玩家活动圈保留 `> 45m` 安全净距）合并为 **1 个 Draw Call**，配 `/Game/customMaterials/LevelEnv/MI_CyberSkyscraper_Distant`（窗户自发光压至 `0.70` 避免抢夺前景交互视线）。

### 2.2 雨夜无 Lumen 光影与轻量化体积雾 (`Scripts/setup_rain_night_atmosphere.py`)
* **配置母版**：`Source/GAS/RainNightProfileData.h/.cpp` → 现役数据资产 `/Game/bps/levelMap/DA_RainNight_Profile_V2`（类 Material Instance 集中调参）。
* **核心环境节点 (`EnvAtmo_Auto`)**：
  * `EnvAtmo_MoonLight`（冷蓝月光主方向灯）+ `EnvAtmo_SkyLight`（`SLS_CapturedScene` 静态捕获，`bRealTimeCapture = false` 省 GPU）；
  * `EnvAtmo_HeightFog`：深海蓝灰 `#1E354A` 指数高度雾，开启 **50m 轻量化体积雾（`VolumetricFogDistance = 5000cm`）**；
  * `EnvAtmo_PostProcess`：锁定 `EV100`（`Min = Max`）防止黑夜自动曝光来回呼吸闪烁；
  * 3 个分区域 `SphereReflectionCapture` 提供高性价比湿地面霓虹反射底色。

### 2.3 可快捷换色与闪烁的赛博霓虹灯条 (`BP_NeonLightStrip`)
* **C++ 基类**：`Source/GAS/NeonLightStrip.h/.cpp`（`ANeonLightStrip`）→ 蓝图 `/Game/bps/levelMap/BP_NeonLightStrip`。
* **核心特性**：Details 面板选择 `ColorPreset`（冷青/暖橙/品红/冰白/毒绿/警报红）或调 `StripLengthCm`、`VolumetricScatteringIntensity`（默认 `2.5` 产生彩色雾晕）、`PulseMode`（默认 `Static` 零 Tick 开销，支持呼吸/电流闪烁），`OnConstruction` 自动同步 Mesh 与 `RectLight`（默认关闭光影与体积雾阴影保帧率）。

### 2.4 粒子与材质氛围系统（含已归档雨雪交互）
1. **核心保留亮点 — 受光赛博小方块浮尘 (`NS_CyberMotes`)**：
   * `/Game/Core/VFX/NS_CyberMotes`：随空气漂浮并实时受附近品红/冷青/暖橙灯照变色的小纸片方块。
   * 挂载于 `ADoomBaseCharacter`（`CyberMotesVFX`），内置 `IsPlayerControlled()` 运行时硬门禁，确保敌方 AI 零粒子开销；同时在中心广场布置 3 处静止环境节点。
2. **零粒子贴地流动薄雾 (`BP_FloorMistSheet`)**：
   * C++ 基类 `Source/GAS/FloorMistSheet.h/.cpp` → 蓝图 `/Game/bps/levelMap/BP_FloorMistSheet` + 材质 `/Game/Core/VFX/M_FloorMist_Scroll` / `MI_FloorMist_Default`。
   * 双层 `VALUE_ALU` 异速滚动噪波 + 椭圆软边界 + `DepthFade(150)`，铺于天桥与低洼处零粒子性能损耗。
3. **归档保留的雨水与涟漪模块（可随时启用或继续保持静默）**：
   * **空间细雨丝 (R1)**：`/Game/Core/VFX/NS_RainStreaks` + 满铺软胶囊 `M_RainStreak_Sprite`（`2.8cm × 85cm`，亮度 `< 0.8`），脚本 `Scripts/apply_r1_rain_and_p1_ripples.py` 可在中庭布置 3 处 `EnvAtmo_RainZone_*`；
   * **水洼解析涟漪 (P1)**：`/Game/Core/VFX/MPC_RainWeather` + `/Game/Core/VFX/MF_RainPuddleRipples`（干地面像素 `PuddleMask < 0.01` 早退，在 `MPC_RainWeather` 改 `RainRippleEnable = 0/1` 即时开关）。

---

## 3. 第二阶段汇总：尺规积木、Buildify 区域刷子与 PIE 遥测闭环

### 3.1 8 色尺规积木套装 (`/Game/bps/levelMap/MetricKit/`)
由 `Scripts/build_metric_kit.py` 一键生成（2 个极简母材质 + 8 个材质实例 + 8 个带仅编辑器可见标注 `TextRenderComponent` 的蓝图）：

| 资产名 | 颜色 / 材质 | 尺寸与碰撞 | 轴心对齐特性与用途 |
| :--- | :--- | :--- | :--- |
| `BP_Kit_SingleJump_95cm` | 绿 (`MI_Kit_Green_95`) | `95H × 200 × 200`，`BlockAll` | 底面 `Z=0`，标准单跳高度门槛 |
| `BP_Kit_DoubleJump_195cm` | 蓝 (`MI_Kit_Blue_195`) | `195H × 250 × 250`，`BlockAll` | 底面 `Z=0`，标准二段跳门槛 |
| `BP_Kit_CoverWall_120cm` | 黄 (`MI_Kit_Yellow_120`) | `120H × 220W × 60T`，`BlockAll` | 底面 `Z=0`，双向共用腰射掩体 |
| `BP_Kit_DashRuler_350cm` | 橙半透明 (`MI_Kit_Orange_Dash350`) | `350L × 120W × 10H`，`NoCollision` | 底面 `Z=0`，纯 Dash 跨度量尺 |
| `BP_Kit_MomentumRamp` | 红 (`MI_Kit_Red_Ramp`) | `400W × 800L`，`25°` 坡（爬升 `338cm`），`BlockAll` | 入口前沿 `Z=0` 无绊脚台阶 |
| `BP_Kit_TurretPerch_340cm` | 紫 (`MI_Kit_Purple_340`) | `340H × 350 × 350`，`BlockAll` | 底面 `Z=0`，炮塔/远程平台基座 |
| `BP_Kit_OverlookDeck_580cm` | 青紫 (`MI_Kit_CyanViolet_580`) | `580H × 450 × 450`，`BlockAll` | 底面 `Z=0`，高空制高台 |
| `BP_Kit_FloorSlab_50cm` | 灰 (`MI_Kit_FloorGrey_50`) | `400 × 400 × 50T`，`BlockAll` | **顶面 `Z=0`**，直接设 `Z=340/580` 严丝合缝延展二楼 |

### 3.2 Buildify 式实时战术区域刷子 (`BP_TacticalZoneBrush`)
* **代码与蓝图**：`Source/GAS/TacticalZoneBrush.h/.cpp` + `TacticalZoneBrush_Variants.cpp` → `/Game/bps/levelMap/BP_TacticalZoneBrush`（详表见 [TACTICAL_ZONE_BRUSH_DOC.md](file:///d:/UE5/GAS/TACTICAL_ZONE_BRUSH_DOC.md)）。
* **核心突破**：
  1. **抗拉伸真切分**：拖拽 3D 手柄 `ZoneCornerHandle` 或直接按 `R` 缩放盒子时，按固定人类尺规动态增殖立柱、门洞、`130cm` 滑铲狗洞、屋顶 `240×240cm` 空降天窗、女墙垛口、空调外机与高空串联管道，**绝不把方块拉扁拉变形**。
  2. **4 大类 × 3 变体 = 12 套构型**：
     * `Site_Rooftop`：**A**（L4D1 No Mercy 3+1 四象限回字天台+“H”停机坪大平地+高空管道）、**B**（外高内低天井斗兽场）、**C**（双子高楼风口断谷）；
     * `Left_Risk`：**A**（极速飙车道）、**B**（S 形锯齿+狗洞走廊）、**C**（断桥蹬墙跑酷道）；
     * `Mid_Hub`：**A**（错落矮墙网格）、**B**（顶天大粗柱阵）、**C**（双层过街天桥）；
     * `Right_Vertical`：**A**（梯级平台楼）、**B**（折返超频红斜坡）、**C**（弹射板浮岛阵）。
  3. **PIE 无缝实装 + 无损 Bake**：进游戏自动挂载真实 `BP_JumpPad` / `BP_SpeedBoostPad` / `BP_BoostPad` / `BP_NeonLightStrip`；摆好后点 **`BakeToActors`** 打散入独立文件夹供精修，改乱可点 **`RestoreLiveBrush`** 瞬间还原。

### 3.3 辅助整房脚本与 PIE 遥测体检闭环
* **三线整房参数化脚本**：`Scripts/build_cs_arena_template.py`（暴露 `COVER_DENSITY`、`LANE_WIDTH_MULT`、`VERTICAL_ACCESS`、`HAS_ENTRY_CEILING` 4 参数，样本记录见 [COMBAT_ARENA_TEMPLATE_DOC.md](file:///d:/UE5/GAS/COMBAT_ARENA_TEMPLATE_DOC.md)）。
* **PIE 动线遥测器**：`Source/GAS/PlaytestTelemetryRecorder.h/.cpp` → `/Game/bps/levelMap/BP_PlaytestTelemetry`。以 `0.25s` 周期记录玩家轨迹、`StallEvents`（水平速度 `>900 → <350 cm/s` 撞墙失速）与 `BotStuckEvents`（非炮塔敌方 AI 连续 3s 位移 `<50cm`），`EndPlay` 自动输出 `Saved/PlaytestLogs/latest_run.json`。
* **视口红黄球体检**：`Scripts/visualize_playtest_issues.py` 读取 `latest_run.json`，生成 `NoCollision` 且 `HiddenInGame=True` 的**红球（失速点）**与**黄球（Bot 卡死点）**。

---

## 4. 全量资产、代码与脚本速查目录

| 类型 | 路径 | 用途简述 |
| :--- | :--- | :--- |
| **C++ 基类** | `Source/GAS/NeonLightStrip.h/.cpp` | 霓虹灯条与彩色雾晕矩形光 |
| **C++ 基类** | `Source/GAS/FloorMistSheet.h/.cpp` | 纯材质贴地流动薄雾片 |
| **C++ 数据** | `Source/GAS/RainNightProfileData.h/.cpp` | 雨夜光影/雾效/浮尘母版数据资产 |
| **C++ 角色** | `Source/GAS/DoomBaseCharacter.h/.cpp` | 玩家专属浮尘与细雨组件（AI 零开销门禁） |
| **C++ 遥测** | `Source/GAS/PlaytestTelemetryRecorder.h/.cpp` | 0.25s 轻量 PIE 动线与 AI 卡死记录器 |
| **C++ 刷子** | `Source/GAS/TacticalZoneBrush*.h/.cpp` | 12 变体 Buildify 实时战术区域刷子与 Bake |
| **核心蓝图** | `/Game/bps/levelMap/BP_TacticalZoneBrush` | 拖框即用的 12 变体区域刷子 |
| **核心蓝图** | `/Game/bps/levelMap/MetricKit/*` (×8) | 8 色标准 FPS 尺规积木与地板 |
| **核心蓝图** | `/Game/bps/levelMap/BP_PlaytestTelemetry` | PIE 遥测日志收集器 |
| **交互机关** | `/Game/bps/levelMap/BP_JumpPad` / `BP_SpeedBoostPad` / `BP_BoostPad` | 跳板、速度加成与前向助推机关 |
| **关卡脚本** | `Scripts/build_city_horizon.py` | 一键生成 2000m 底盘 + 95 栋 ISM 远景大楼 |
| **关卡脚本** | `Scripts/setup_rain_night_atmosphere.py` | 一键部署无 Lumen 雨夜月光、50m 体积雾、霓虹与雾片 |
| **关卡脚本** | `Scripts/build_metric_kit.py` / `build_tactical_zone_brush.py` | 构建 MetricKit 套装与刷子蓝图 |
| **关卡脚本** | `Scripts/build_cs_arena_template.py` | 一键生成/拼接参数化 CS 三线房间 |
| **体检脚本** | `Scripts/visualize_playtest_issues.py` | 将 `latest_run.json` 转为视口红黄诊断球 |

---

## 5. 下一阶段推荐流程、微调协助与参考资料

### 5.1 推荐四步微操流（“1+1 组合”小步快跑，不要一上来铺大地图）
1. **第 1 步 — “1 个入口通道 + 1 个天台包点”快速拼胚（3 分钟）**：
   * 在空关卡拖 1 个 `BP_TacticalZoneBrush` 选 `Site_Rooftop::Variant_A`（No Mercy 回字天台）作为主战区，再在它的一侧拼 1 个 `Left_Risk` 或 `Right_Vertical` 作为接敌走廊；
   * 拖入 `NavMeshBoundsVolume` 裹住全场（按 **`P`** 看绿网）和 1 个 `BP_PlaytestTelemetry`；
   * **先不放怪，自己空手进 PIE 跑 30 秒**：只检验“单跳、二段跳、Dash、130cm 滑铲狗洞、高空断口管道、从 290→580 登顶”顺不顺滑，哪里别扭直接调刷子的 `SlideVentRatio`、`PerimeterGapCount`、`VerticalStyle` 等参数。
2. **第 2 步 — 首轮 2 分钟带怪实战压测**：
   * 在各区摆几只 `BP_enemy_Grunt_Melee`、`BP_enemy_Grunt_Ranged`、高台放 1~2 只 `BP_enemy_Grunt_Turret`、空旷区或中庭放 1 只 `BP_Bot_Elite_Vanguard`；
   * 进 PIE 认真打完 90~120 秒（故意去试每条路线），`Esc` 退出自动生成 `Saved/PlaytestLogs/latest_run.json`。
3. **第 3 步 — 一键 `BakeToActors` + 红黄球定点手术**：
   * 在 Output Log (`Python`) 执行 `exec(open(r"D:/UE5/GAS/Scripts/visualize_playtest_issues.py", encoding="utf-8").read())` 看哪里出红球（撞墙失速）和黄球（怪卡住）；
   * 选中 `BP_TacticalZoneBrush` 点 **`BakeToActors`** 把它打散成独立砖块，集中微调：删掉绊脚柱、斜摆直角掩体、拉宽卡怪拐角或补跳板，再跑 1 轮 PIE 对比红黄球是否归零。
4. **第 4 步 — 叠加第一阶段雨夜光雾做视线验收**：
   * 跑 `Scripts/build_city_horizon.py` + `Scripts/setup_rain_night_atmosphere.py`（或单独摆 `BP_NeonLightStrip`），在真实 50m 体积雾与暗部光影下走一遍，验证天际线剪影是否清晰、不打灯条的狗洞和跳台在黑夜里看不看得见。

### 5.2 微调阶段 Agent 可以怎样帮你？（人机分工实操办法）
你完全不用自己对着 JSON 坐标和密密麻麻的砖块干瞪眼，微调期可以直接把这 4 类工作交给我：
1. **“遥测日志 + 关卡坐标”联合诊断**：你打完一局直接告诉我“跑完了看下数据”，我同时读取 `Saved/PlaytestLogs/latest_run.json` 和你保存的 `.umap` 积木坐标，精确指出来是“坐标 `(X,Y)` 的哪根柱子导致你 `1150 -> 180 cm/s` 撞墙”，或者“哪只怪卡在几楼坡脚”。
2. **全自动枪线与遮挡扫描脚本**：我可以写只读扫描脚本，从你摆放的 `Turret`/`Ranged` 高台位置向地面与停机坪发射批量射线，标出哪些掩体高度不够漏头、哪些角落完全无风险变成“无伤挂机死角”。
3. **“改名批注”式批量几何手术**：你在 UE 大纲里把某几块 Bake 出来的砖顺手改个名（比如 `太高降到290` / `这里掏个狗洞` / `拆掉太堵`）并 `Ctrl+S` 保存地图，然后喊我读取地图按你的中文命名批注批量精修或齐平对齐。
4. **好手感结构“反向入库”**：当你把某块白盒手工调出极佳手感时，我可以把它的结构与比例反解回 `TacticalZoneBrush_Variants.cpp`，沉淀成你的永久 **Variant D** 模板供后续关卡无限复用。

### 5.3 白盒微调 5 条黄金判断尺规
1. **瑞士奶酪法则（Swiss Cheese）**：任何二楼房间或高台**至少要有 2 条上去的路 + 1 条快速脱身口**（屋顶天窗洞 / 130cm 滑铲狗洞 / 外沿悬空跳下），绝不留单出口死胡同。
2. **1.5 秒断线法则**：玩家处于无掩体开阔地（如停机坪）被远程或 `Turret` 红线锁定时，向任意方向 1.5 秒机动半径（`~1000cm`）内，必须能碰到 1 根柱子、矮墙或进 1 个狗洞切断视线。
3. **斜切导流防挂墙**：高速走廊里的掩体和导流墙尽量旋转 `15° ~ 30°`（参考 Dust2 的斜向箱体与坡道），避免正面 `90°` 死角在 1300 cm/s 冲刺时擦墙骤停。
4. **高台“高收益 = 高暴露”对等**：视野最好的 `580cm` 高台顶面，垛口一定要有缺口，否则玩家在屋顶边缘靠微探头就能无伤清光全场。
5. **AI 追击保底路径**：使用 `JumpPad` 爽弹的同时，确保一楼掏空大厅或至少保留一条侧面斜坡能把高机动战斗逼到玩家脸上，不让地面近战怪与 `Elite_Vanguard` 在高台底下集体罚站。

### 5.4 推荐参考资料（按与本项目的贴合度排序）
1. **《Left 4 Dead》Valve 官方开发者评论（No Mercy Finale 医院屋顶章节）**
   * *重点看什么*：Valve 为什么把屋顶中央电台房四周做通透、为什么在角落留出停机坪空地与高架管道——核心是逼迫守方不断在“高台-平地-外圈”之间轮转，完美对应你的 `Site_Rooftop_A`。
2. **《Doom Eternal》GDC 演讲与总监访谈（Hugo Martin / Maxime Lebled — "Skate Park" Arena Design）**
   * *重点看什么*：检索关键词 `Doom Eternal Combat Arena Skate Park / Donut Loop / Monkey Bars`。学习竞技场如何用“甜甜圈环形外道 + 8 字形中轴 + 跳板抛物线”让玩家永远处于移动而非蹲点。
3. **《Titanfall 2》关卡设计剖析（Swiss Cheese Architecture — Christopher Dionne GDC）**
   * *重点看什么*：检索关键词 `Titanfall 2 Swiss Cheese Level Design`。学习建筑内部如何用“门洞、半高通道、天窗、二层连桥”多层穿孔，让地面重火力单位和高机动跑酷玩家在同一栋建筑内共存而不互相卡死。
4. **《CS2 / Dust2 & Mirage》角度隔离与三线控场分析（Steve Lee 等职业关卡设计师油管/博客拆解）**
   * *重点看什么*：学习经典的 **Sightline Breaking（视线切割）** 与 **Angle Isolation（单次只暴露给 1 个敌方火力角）**——这正是你用来微调每一块 `120cm` 矮墙和隔断箱体角度的最直接方法论。
