# 雨夜赛博环形广场场景技术归档 (RAIN_NIGHT_SCENE_DOC.md)

> **版本**：v1.0 (2026-11 场景光影与氛围专题归档)  
> **配套主索引**：`D:\UE5\GAS\PROJECT_map.md`  
> **硬件与渲染基线**：Unreal Engine 5.8 (DX12 / SM6)，面向 **NVIDIA GTX 1660 Super (6GB)** @ 1080p 60–120 FPS，**全程关闭 Lumen GI / Lumen Reflections / Virtual Shadow Maps**，采用 `SSR + 静态天光捕获 + 轻量化 50m 体积雾 + ISM 合批 + GPU 无碰撞粒子` 组合方案。

---

## 1. 全量场景资产与代码地图 (Asset & Code Map)

### 1.1 C++ 基类与角色扩展 (`Source/GAS/`)

| 类名 / 文件 | 职责与核心设计 | 关键暴露属性 (Details 快捷调节) |
| :--- | :--- | :--- |
| **`ANeonLightStrip`**<br>`Source/GAS/NeonLightStrip.h/.cpp` | 赛博霓虹灯条与矩形补光基类。`OnConstruction` / `PostEditChangeProperty` 自动同步灯管网格缩放、动态材质与 `RectLight` 参数，零蓝图节点开销。 | `ColorPreset` (7种预设色板)、`NeonColor`、`EmissiveIntensity`、`LightIntensity`、`StripLengthCm`、`LightSourceHeightScale` (柔化湿地倒影)、`VolumetricScatteringIntensity` (默认 `2.5` 空气彩色光晕)、`bEnableLight`、`bCastLightShadows=false`、`bCastVolumetricShadow=false`、`PulseMode` (常亮零 Tick / 呼吸 / 电流闪烁) |
| **`AFloorMistSheet`**<br>`Source/GAS/FloorMistSheet.h/.cpp` | 纯材质贴地流动雾片基类。驱动原生 `Plane` 缩放与动态材质参数，零粒子模拟开销。 | `SheetLengthCm`、`SheetWidthCm`、`MistColor`、`MistOpacity`、`FadeDistance`、`ScrollSpeedA`、`ScrollSpeedB`、`NoiseScale` |
| **`URainNightProfileData`**<br>`Source/GAS/RainNightProfileData.h/.cpp` | 继承 `UPrimaryDataAsset` 的场景全局母版配置资产，供部署脚本与角色统一读取（类 Material Instance 工作流）。 | 月光/天光色与强度、高度雾与轻量化体积雾参数、曝光/辉光/暗角、霓虹全局倍率、`bEnableCyberMotes`、`bEnableRainStreaks`、`bEnableRainCurtain` |
| **`ADoomBaseCharacter` 扩展**<br>`Source/GAS/DoomBaseCharacter.h/.cpp` | 挂载玩家随身氛围特效组件，内置 `IsPlayerControlled()` 运行时硬门禁，确保全场敌方 AI **零粒子/零网格开销**。 | `bEnableCyberMotes`、`bEnableRainStreaks`、`bEnableRainCurtain` (默认关闭)、`RainNightProfile`、`RefreshAtmosphereVFX()` |

---

### 1.2 蓝图、数据资产、材质与粒子 (`/Game/`)

| 类别 | 资产路径 | 说明与现状 |
| :--- | :--- | :--- |
| **霓虹灯条蓝图** | `/Game/bps/levelMap/BP_NeonLightStrip` | 继承 `ANeonLightStrip`，含 `SceneRoot` + `StripMesh` + `RectLight` + 预留空 `HumAudio` 插槽 |
| **贴地雾片蓝图** | `/Game/bps/levelMap/BP_FloorMistSheet` | 继承 `AFloorMistSheet`，用于天桥下与低洼区大面积流动薄雾 |
| **全局配置母版** | `/Game/bps/levelMap/DA_RainNight_Profile_V2` | 当前现役雨夜参数母版（`#1E354A` 雾色、50m 体积雾、0.65x 柔光霓虹等） |
| **地平线材质** | `/Game/customMaterials/LevelEnv/MI_CyberSkyscraper_Distant`<br>`/Game/customMaterials/LevelEnv/MI_Horizon_DarkMatte` | 远景摩天楼材质（窗户自发光压至 `0.70` 防穿雾抢戏）与 `2000m×2000m` 底盘深暗高粗糙度哑光材质（`Roughness=0.96` 跳过 SSR） |
| **赛博受光浮尘** | `/Game/Core/VFX/NS_CyberMotes` | **核心保留亮点**：漂浮小纸片方块粒子，实时受周围品红/冷青/暖橙光源染色 |
| **贴地流动雾材质** | `/Game/Core/VFX/M_FloorMist_Scroll`<br>`/Game/Core/VFX/MI_FloorMist_Default` | `Translucent + Unlit + TwoSided`，双层 `VALUE_ALU` 异速滚动噪波 + 椭圆软遮罩 + `DepthFade(150)` |
| **GPU 空间细雨丝** | `/Game/Core/VFX/NS_RainStreaks`<br>`/Game/Core/VFX/M_RainStreak_Sprite`<br>`/Game/Core/VFX/MI_RainStreak_Default` | 方案 R1：GPU Compute Sim、无碰撞模块、`VelocityAligned`、满铺软胶囊遮罩（亮度 `< 0.8` 防 Bloom 泛白，`2.8cm × 85cm` 防 TAA 抹除） |
| **水洼涟漪系统** | `/Game/Core/VFX/MPC_RainWeather`<br>`/Game/Core/VFX/MF_RainPuddleRipples` | 档位 P1：全局材质参数集控制开关/强度/速度/密度；双层错峰解析圆环波纹（干沥青像素 `PuddleMask < 0.01` 直接早退），仅扰动 `M_CyberCleanAsphalt_v5` 与 `M_Decal_Puddle_v2` 的积水镜面法线 |
| **实验归档资产** | `/Game/Core/VFX/SM_OpenCylinder`<br>`/Game/Core/VFX/M_RainCurtain_Scroll`<br>`MI_RainCurtain_Inner` / `Outer` | 无顶底圆柱与滚动雨幕材质。近景已停用（`bEnableRainCurtain=false`），保留供后续如需做 `800cm+` 远景背景雨雾帷幕时取用 |

---

### 1.3 自动化幂等 Python 脚本矩阵 (`Content/scripts/` & `Scripts/`)

| 执行顺序 | 脚本物理路径 | Outliner 文件夹 / 前缀 | 作用说明 |
| :---: | :--- | :--- | :--- |
| **1** | `Content/scripts/build_ring_plaza.py` | `RingPlaza_Auto` | 生成 54m×54m 湿沥青主广场、外圈蓝色弧形高台、南北斜坡、中央黑色立体天桥、公交车跳台与外围白盒楼宇 |
| **2** | `Scripts/build_city_horizon.py` | `EnvHorizon_Auto` (`EnvHorizon_*`) | 生成 `EnvHorizon_GroundSkirt` (2000m×2000m 底盘) + 单 Actor `ISM` 合批 95 栋摩天楼（中圈 30 栋 + 远圈 65 栋，安全净距 > 45m） |
| **3** | `Scripts/setup_rain_night_atmosphere.py` | `EnvAtmo_Auto` (`EnvAtmo_*`) | 停用冲突默认光源，读取 `DA_RainNight_Profile_V2` 生成月光、天光、`#1E354A` 轻量化体积雾、锁定 EV100 后处理、3 个反射球、6 根霓虹灯条、6 片贴地流动雾、3 处广场浮尘 |
| **4** | `Scripts/apply_r1_rain_and_p1_ripples.py` | `EnvAtmo_Auto` (`EnvAtmo_RainZone_*`) | 一键实装/救援 R1+P1：重建满铺软胶囊雨丝材质、更新 `NS_RainStreaks`、在中庭布置 3 处环境雨区、挂载玩家随身雨丝并关闭圆筒白线、将 `MF_RainPuddleRipples` 幂等接入地面与水洼贴花材质 |
| *(备选)* | `Scripts/rebuild_rain_and_mist_materials.py` | — | 单独重建 `M_FloorMist_Scroll` 与 `M_RainCurtain_Scroll` 及其材质实例 |

---

## 2. 场景控制与快捷调参数据流架构

```mermaid
flowchart TD
    DA["DA_RainNight_Profile_V2<br>(全局光影/雾效/雨丝配置母版)"]
    MPC["MPC_RainWeather<br>(RainRippleEnable / Intensity / Speed / Density)"]

    subgraph LevelEnv ["关卡光影与远景层 (幂等脚本驱动)"]
        Horizon["EnvHorizon_GroundSkirt + ISM 95栋摩天楼<br>(MI_Horizon_DarkMatte / MI_CyberSkyscraper_Distant)"]
        Fog["EnvAtmo_HeightFog (#1E354A + 50m 轻量化体积雾)<br>+ MoonLight / SkyLight / PostProcess(EV=0)"]
        Neon["6x BP_NeonLightStrip<br>(0.65x 柔光 + 2.5x 光源高 + 2.5x 体积雾光晕)"]
        FloorMist["6x BP_FloorMistSheet<br>(纯材质双层滚动 + DepthFade 150)"]
    end

    subgraph RainAndMotes ["立体降雨与浮尘层"]
        Motes["NS_CyberMotes<br>(受光变色小纸片方块：玩家随身 + 广场3处)"]
        Rain["NS_RainStreaks (GPU无碰撞细雨丝)<br>(玩家随身 + 中庭霓虹区3处环境雨区)"]
    end

    subgraph GroundPuddles ["镜面水洼涟漪层 (档位 P1)"]
        MF["MF_RainPuddleRipples<br>(双层错峰解析同心圆法线，干区早退)"]
        Asphalt["M_CyberCleanAsphalt_v5 (乘 PuddleMask Multiply_33)<br>& M_Decal_Puddle_v2"]
    end

    DA --> Fog & Neon & FloorMist & Motes & Rain
    MPC --> MF --> Asphalt
```

### 日常微调速查表（无需改代码）
* **想调水洼涟漪开关 / 强弱 / 快慢**：直接双击打开 `/Game/Core/VFX/MPC_RainWeather`，改 `RainRippleEnable`（`0` 关 / `1` 开）或 `RainRippleIntensity`（默认 `0.90`），视口与 PIE 即时生效。
* **想调雨丝粗细 / 透明度 / 颜色**：双击 `/Game/Core/VFX/MI_RainStreak_Default` 调 `RainBrightness`（建议保持 `< 0.8` 防泛白）与 `RainAlpha`，或在 `/Game/Core/VFX/NS_RainStreaks` 调 `User.StreakSize` / `User.SpawnRate`。
* **想调单根霓虹灯颜色 / 雾晕 / 闪烁**：在场景中选中任意 `EnvAtmo_NeonStrip_*`，在 Details 面板切换 `ColorPreset`、`VolumetricScatteringIntensity` 或 `PulseMode`。
* **想调某片贴地雾浓淡 / 流速**：选中任意 `EnvAtmo_FloorMist_*`，直接在 Details 面板调 `MistOpacity`、`ScrollSpeedA/B`。

---

## 3. 从零一键重建关卡标准命令流

在 UE5 编辑器打开目标关卡，底部 **Output Log** 左侧下拉框切为 **`Python`**，按需粘贴执行：

```python
# 1. (可选) 重建广场白盒几何体
exec(open(r"D:/UE5/GAS/Content/scripts/build_ring_plaza.py", encoding="utf-8").read())

# 2. 部署地平线三件套（2000m 底盘 + 95 栋 ISM 合批摩天楼）
exec(open(r"D:/UE5/GAS/Scripts/build_city_horizon.py", encoding="utf-8").read())

# 3. 部署雨夜无 Lumen 光影、50m 体积雾、霓虹灯条、贴地流动雾与小方块浮尘
exec(open(r"D:/UE5/GAS/Scripts/setup_rain_night_atmosphere.py", encoding="utf-8").read())

# 4. 实装 R1 细雨丝（随身+中庭雨区）与 P1 水洼涟漪（接入地面材质）
exec(open(r"D:/UE5/GAS/Scripts/apply_r1_rain_and_p1_ripples.py", encoding="utf-8").read())
```

---

## 4. 关键踩坑实录与 UE 5.8 工程避坑铁律 (Lessons Learned)

本轮迭代中定位并解决的 4 个隐蔽工程陷阱，后续开发务必遵循：

1. **陷阱一：UE5 Output Log (`Python`) 下 `if __name__ == "__main__":` 静默不执行！**
   * **现象**：粘贴 `exec(open(...).read())` 后无报错也无任何日志输出，导致材质连线与角色属性根本没跑。
   * **原因**：UE5 Python 交互控制台中默认全局命名空间的 `__name__` 不是 `"__main__"`。
   * **铁律**：所有供 UE5 Output Log `exec(...)` 调用的脚本，末尾必须直接裸调 `run()`，严禁包裹 `if __name__ == "__main__":`。

2. **陷阱二：UE 5.8 `MaterialEditingLibrary` 特殊引脚名导致 SM6 编译静默回退**
   * **现象**：Python 连线不抛异常，但材质编译报 `(Node Saturate) Missing Saturate input`，回退为默认灰白棋盘格材质（这也是此前 `NS_CyberMotes` 意外变成受光小纸片方块、以及雨幕最初不可见的直接原因）。
   * **实测真值表**：
     * `Saturate`、`OneMinus`、`Abs`、`SquareRoot`、`ComponentMask`：输入引脚名均为空字符串 **`""`**（绝非 `"Input"`）；
     * `MaterialExpressionNoise`：位置输入引脚名为 **`"World Position"`**（绝非 `"Position"`）；
     * `MaterialExpressionFunctionInput`：`preview_value` 类型为 `unreal.Vector4f`（需无参构造后 `import_text`）。
   * **铁律**：Python 材质连线必须检查 `connect_material_expressions(...)` 返回值为 `True`，失败立即抛异常阻断。

3. **陷阱三：外部 `UnrealEditor-Cmd.exe` 与已打开编辑器争抢 `.uasset` 文件锁**
   * **现象**：编辑器打开期间，后台命令行进程尝试保存已被编辑器加载的资产（如 `BP_PlayerCharacter`、`DA_RainNight_Profile`）会报 `MoveFile Error Code 32`，且即使落盘也不会刷新运行中编辑器的内存对象。
   * **铁律**：新建独立资产可走离线命令行，但**修改已存在的核心蓝图/母材质，一律封装为编辑器内 Python 脚本在当前打开的 Editor 进程中执行保存**。

4. **陷阱四：第一人称雨效的光学尺度两极陷阱（“粗白栏杆” vs “TAA 抹除消失”）**
   * **过近过粗**：半径 `180cm` 的贴脸相机圆筒噪波条纹宽 `4~5cm`，投影到 1080p 屏幕宽达 `~27px`，叠加 `Bloom` 后直接变成发光白铁栏杆，且进桥洞会穿帮。
   * **过细过空**：改用中心仅一丁点亮斑的 `T_Flare` 贴图贴在 `0.9cm` 宽 Quad 上，有效亮区不足 `0.13cm`（`< 0.1px`），会被 TAA/TSR 时域抗锯齿彻底抹平消失；且仅在玩家身边小范围下大雨时，玩家站在暗处屋檐往外看远处霓虹光柱会“看不见远处的雨”。
   * **稳态解法**：材质采用**满铺软胶囊程序化遮罩**（亮度 `< 0.8` 防泛白），粒子尺寸取 `2.8cm × 85cm`，采用**“玩家随身雨盒 + 中庭霓虹高光区 3 处环境雨盒”**双层组合，近处有擦肩视差、远处霓虹光柱里有清晰雨幕剪影。

---

## 5. 后续可选演进储备 (Future Backlog)

后续如果重新想打磨雨夜细节，可按优先级随时启用以下任一方向：
1. **外部高质量写实雨效贴图替换**：从 Fab 免费包导入 1 张折射雨丝贴图 + 1 张 `4×4` 雨滴水花 Flipbook 法线贴图，直接替换 `M_RainStreak_Sprite` 与 `MF_RainPuddleRipples` 内部实现，控制链路（`DA_RainNight_Profile_V2` + `MPC_RainWeather`）无需任何改动。
2. **头顶遮挡自动收雨**：在玩家 Tick / 0.15s 定时器向 `+Z` 打一根 `800cm` 单射线，进天桥/室内时平滑插值压低玩家随身 `RainStreaksVFX` 的 `SpawnRate`（中庭环境雨区照常下雨，站在桥洞底下往外看雨景极度真实）。
3. **档位 P2 真·踩水与弹孔水圈**：在 `MPC_RainWeather` 增加 6~8 个 `Vector4 (X, Y, Time, Strength)` 环形脉冲槽，C++ 封装 `CFLF_TriggerWaterRipple` 挂载至 `Landed` 落地与子弹命中点，零 RenderTarget 开销实现踩水与射击荡开真实水波纹。
