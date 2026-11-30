# CS 式三线非对称立体战斗模板技术文档 (`COMBAT_ARENA_TEMPLATE_DOC.md`)

> **文档用途**：供关卡策划、团队成员及外部 AI 模型对阶段 2 白盒样板关卡 `/Game/maps/metricTesting1.umap` 进行**结构理解、动线审计与机制评估**。  
> **配套基准**：`D:\UE5\GAS\PROJECT_map.md`（核心系统与 AI） / `D:\UE5\GAS\Scripts\build_metric_kit.py`（尺规积木套装）

---

## 0. 项目机动与 AI 基准参数（阅读前提）

任何评估本模板的评审者或 AI，请先对齐以下真实运行时数值（实测于 `/Game/bps/BP_PlayerCharacter` 与 `/Game/bps/botAI/`）：

| 维度 | 实测基准参数 | 关卡设计含义 |
| :--- | :--- | :--- |
| **地面移动** | `MaxWalkSpeed = 650 cm/s`；全向纯腰射（无 ADS 强制减速） | 通道宽 `< 600 cm` 时几乎无法靠纯横向平移闪避弹幕，必须依赖冲刺或掩体 |
| **跳跃高度** | `JumpZVelocity = 650 cm/s`，`GravityScale = 2.0` (`1960 cm/s²`)<br>单跳理论顶点 **~107.8 cm**；二段跳理论累计 **~215 cm** | `95 cm`（绿色）为标准单跳阈值；`195 cm`（蓝色）为标准二段跳阈值；`290+ cm` 需借垫脚台/跳板/斜坡 |
| **冲刺机动** | 2 格充能、`1.4s` 串行恢复；水平瞬间高速（`> 900 cm/s`，参考跨度 **~350 cm**） | `350 cm` 断口可用 Dash 跨越；支持蹬墙跳 (`WallJump`) 与滑铲 (`CrouchSlide`) |
| **敌方 AI 生态** | `Melee`（近战追击扑击）、`Ranged`（延迟游走+预判电浆）、`Turret`（锁向蓄力重炮）、`Elite_Vanguard`（三连电浆+重砸+绕背横扫） | 通用状态树 `ST_Enemy_Arena` + 战术 `EQS_Bot_Cover`（掩体探头）/ `EQS_Bot_Flank`（扇形包抄）；`NavMesh` `AgentRadius=50`, `MaxSlope=44°` |

---

## 1. 模板核心设计哲学：CS 三线博弈 × 高机动垂直夺高

本模板参考 **Counter-Strike (CS) 经典爆破点进攻结构（A 大 / 中路 / B 点）**，并将其转译为适应 **Doom/Quake 式高机动 FPS** 的可复用战斗房间母版（Macro Arena Cell）：

> **核心原则**：当玩家从“受限低矮掩蔽入口（Compression Overhang）”跨入开阔战区（Release Arena）的瞬间，**第一眼即看见三条风险与收益严格分化的进攻路线**：

1. **左路（`-Y` 侧）：高风险无掩体直道（High-Risk Speed / Punishment Lane）**
   * **结构特征**：宽度约 **5.7 米（`~572 cm`）**、纵深超 **18 米** 的笔直狭长通道，全程**无竖直掩体**。左侧为 `340 cm` 高壁，右侧被 `堵路用小建筑 (580 cm)` 与中路隔离，正前方尽头架设 `视野极佳的高台 (580 cm)` 形成天然交叉火力长枪线（Killbox）。
   * **设计意图**：常规硬冲会瞬间暴露在尽头高台与右翼交叉火力下“大量挨揍”；后续计划在此投放高风险高收益激励（如 `BP_SpeedBoostPad` / `BP_BoostPad` 加速跳板、或强力资源拾取物），将“送死长道”转化为“高速刀锋切后排赌博线”。
2. **中路（Center）：双向共享低掩体绞肉机（Contested Shared-Cover Pit）**
   * **结构特征**：散布 3 段 `120 cm` 高矮墙掩体（`水管还是什么玩意的矮墙掩体生态位 1/2/3`），**玩家与敌方 AI（尤其 `CoverSkirmish` 风格远程怪）可双向借掩体卡枪线、闪避**。但中后方矗立着中央 `580 cm` 高塔（`高层的远程敌人所在`），对地面矮墙构成俯角压制。
   * **设计意图**：防止游戏沦为枯燥的“站桩蹲掩体对射”。玩家可以在中路短暂停留清理近战/破局，但若长时间死守矮墙，会被高层远程火力与多角度包抄逼退，从而被机制自然推动着转向右路寻找上高手段。
3. **右路（`+Y` 侧）：强视觉引导 + 快速上高推荐线（Guided Verticality Lane）**
   * **结构特征**：地面倾斜摆放 `-20°` 引导掩体（`用作引导作用的掩体`）将入口视角自然偏转至右侧；搭配强对比品红/青色霓虹灯光照，指向 `引导用矮跳台 (95 cm)` 与 `引导(推荐)的高跳台 (顶面 290 cm)`，进而连通外圈环形 `2楼 (580 cm)` 走廊。
   * **设计意图**：**“用视觉引导而非文字教学”**告诉玩家这条路能最快拿到制高点。一旦玩家沿右路跃上 `290 cm` 跳台并登上 `580 cm` 二楼走廊，原本压制中路的 `高层的远程敌人所在 (580 cm)` 与远端 `视野极佳的高台 (580 cm)` 将从“天堑”变为**同一水平面甚至被玩家反包围的猎物**。

---

## 2. 多模态结构表达（人机 / 跨 AI 无障碍理解视图）

> **坐标系约定**（与 `/Game/maps/metricTesting1.umap` 完全一致）：  
> * **`+X`**：场景纵深推进方向（下方图 `↓` 到 `↑`）  
> * **`-Y`**：左侧（Left Lane） ｜ **`+Y`**：右侧（Right Lane）  
> * **`Z`**：垂直高度（基准地面 `Floor` 顶面 `Z = 0 cm`）

### 2.1 ASCII 俯视战术平面图（Top-Down Tactical Blueprint，对应截图 1 视角）

```text
                        [+X 纵深推进方向 / 交战区远端]
   (-Y 左侧 / LEFT)                                        (+Y 右侧 / RIGHT)
   +------------------------------------------------------------------------+
   |  [视野极佳的高台]                         [2楼 580cm 东/远端外廊]       |
   |   580cm 高台                              (2040, 370, Z=580)           |
   |  (1880,-1770)                                                          |
   |       ^                                                                |
   |       |  架枪长视线                  [2楼 580cm 北/右侧外廊]            |
   |       |                            (-320, 1370, Z=580)                 |
   |====+  |  +=======+   +====+============================================|
   |    |  |  | [2楼] |   |                                                 |
   | 高 |  |  | 195cm |   |      [高层的远程敌人所在 580cm]                   |
   | 墙 |  |  | 跳块  |   |         (960, -440)                             |
   | 340|  |  +-------+   |                                                 |
   | cm |  |  |堵路小建筑 |                     ===========================  |
   |    |  |  |  580cm  |                     [ 引导(推荐)的高跳台 ]        |
   | 鼓 |  |  |(60,-1370)                     X:-1001~+1361, Y:555~905      |
   | 风 |  |  +=========+                     顶面 Z=290cm (紫色长平台)      |
   | 机 |  |                      [矮墙3]      ===========================  |
   | 墙 |  |                       120cm                  ^                 |
   |    |  |         [矮墙2]       (rot-90)               | 跳+冲刺 (~342cm) |
   |    |  |          120cm                               | ΔZ=+195cm       |
   |    |  |  [矮墙1]                                 [引导用矮跳台]        |
   |    |  |   120cm                                  95cm 绿色 (-1400,290) |
   |    |  |     ^           [引导掩体 -20°]              ^                 |
   |    |  |     |            (-1238,-330)                |                 |
   |====+  |=====+========================================+=================|
   |       |   (左路)      (中路)                       (右路·推荐)          |
   |  ~~~~~|~~~~~\~~~~~~~~~~|~~~~~~~~~~~~~~~~~~~~~~~~~~/~~~~~~~~~~~~~~~~~~  |
   |  [2楼 / 入口顶部压缩天花板 Z=580cm] (-1620, -830)                        |
   |       * PlayerStart (-2160, -1190, Z=92, Yaw=+20° 朝向中右)            |
   +------------------------------------------------------------------------+
                        [-X 玩家出生入口方向]
```

### 2.2 垂直高度阶梯尺规（Vertical Elevation Ladder）

```text
Z = 580 cm  ============================================  [2楼外圈 U 型走廊] / [中央远程高台] / [左端瞭望高台]
              ^
              |  (差距 ΔZ = +290 cm: 需借 195cm 二段跳块 / JumpPad / MomentumRamp 衔接)
              |
Z = 340 cm  -------- [左边界 340cm 墙] -----------------
Z = 290 cm  ------------------- [引导(推荐)的高跳台 顶面 290cm]  (loc.Z=-50 嵌地)
              ^
              |  (差距 ΔZ = +195 cm, 水平跨距 ~342 cm: 二段跳 + Dash 恰好够到!)
              |
Z = 195 cm  -------- [2楼标记 195cm 蓝色二段跳块] -------  (位于左中后方 (690, -1150))
Z = 120 cm  --- [黄色矮墙掩体 1/2/3 & 引导掩体] ---------  (蹲/腰射遮挡高度)
Z =  95 cm  ------ [引导用矮跳台 95cm 绿色] -------------  (单跳直接登顶)
Z =   0 cm  ============================================  [基础战场地面 Floor]
```

### 2.3 核心战术决策与流转逻辑图（Mermaid）

```mermaid
flowchart TD
    Entry["入口压缩区 PlayerStart (Z=92, Yaw=+20deg)"] --> Choice{"三线第一眼分流决策"}

    Choice -->|"左路 (-Y): 5.7m 无掩体直道"| LeftLane["高危长通道 (无矮墙掩体)"]
    LeftLane -->|"未来接入 SpeedBoostPad / 资源激励"| RiskCheck{"高速强冲 vs 高台架枪"}
    RiskCheck -->|"速度不够 / 直线对枪"| Punished["遭尽头高台 580cm + 右翼集火"]
    RiskCheck -->|"机动规避成功切入"| BackFlank["绕后突袭远程高台后背"]

    Choice -->|"中路 (Mid): 共享 120cm 矮墙"| MidLane["正面拉锯区 (玩家与 AI 共用掩体)"]
    MidLane -->|"被中央 580cm 高层远程压制"| Pressured["持续对射收益递减，被迫转线"]
    Pressured --> RightLane

    Choice -->|"右路 (+Y): 引导掩体 -20deg + 霓虹光引"| RightLane["推荐上高路线"]
    RightLane --> Step1["单跳登上 95cm 绿色引导矮跳台"]
    Step1 -->|"二段跳 + Dash (水平 ~342cm / 高差 +195cm)"| Step2["登上 290cm 紫色长高台"]
    Step2 -->|"上行衔接至 580cm (待补强阶梯/跳板)"| HighDeck["进入 U 型 580cm 二楼环形走廊"]
    HighDeck --> Control["取得高空控场权：平视/俯射高层远程怪，闭环回扫全场"]
```

### 2.4 机器可读结构描述（YAML Spec，供其他 AI 直接解析评估）

```yaml
template_name: "CS_Asymmetric_3Lane_VerticalArena_v1"
source_level: "/Game/maps/metricTesting1.umap"
genre_fit: "High-Mobility Hip-Fire FPS (Move=650cm/s, Jump=108cm/215cm, Dash=350cm)"
entry_point:
  player_start: [-2160, -1190, 92]
  yaw_deg: 20
  framing: "Low-clearance 580cm ceiling overhang compressing initial view -> sudden wide arena release"

lanes:
  left_lane:
    axis_region: "-Y (approx Y=-2135 to -1563, X=-1368 to +1608)"
    width_cm: 572
    cover_density: "none"
    threat_source: "视野极佳的高台 (580cm at [1880, -1770]) + right-side crossfire"
    intended_role: "Punishment / High-risk speedrun flank (planned: BP_SpeedBoostPad or high-value pickup)"

  mid_lane:
    axis_region: "Center (X=-350 to +960, Y=-810 to +130)"
    cover_density: "medium (3x 120cm Waist-High CoverWalls shared by Player & EQS_Bot_Cover AI)"
    threat_source: "高层的远程敌人所在 (580cm at [960, -440]) applying downward pressure"
    intended_role: "Initial engagement & AI showcase; discourages static camping via vertical suppression"

  right_lane:
    axis_region: "+Y (X=-1400 to +1361, Y=-330 to +905)"
    cover_density: "guiding cover (-20deg angled at [-1238, -330])"
    visual_cues: ["Angled CoverWall (-20deg)", "Green 95cm Step", "Purple 290cm Perch", "Magenta/Cyan neon contrast"]
    vertical_progression:
      - step: "Floor (0cm) -> 引导用矮跳台 (95cm)"
        ability_required: "Single Jump"
      - step: "引导用矮跳台 (95cm) -> 引导(推荐)的高跳台 (290cm)"
        delta_z_cm: 195
        gap_2d_cm: 342
        ability_required: "Double Jump + Dash"
      - step: "引导(推荐)的高跳台 (290cm) -> 2楼环形走廊 (580cm)"
        delta_z_cm: 290
        status: "NEEDS_STEP_OR_JUMPPAD (exceeds single double-jump apex ~215cm)"
    intended_role: "Primary recommended flank & high-ground takeover route"

upper_loop:
  elevation_cm: 580
  layout: "U-shaped FloorSlab perimeter (Entrance Overhang + Right/North Rim + Far/East Rim)"
  role: "Transforms directional CS push into 360-degree vertical combat loop once player ascends"
```

---

## 3. `metricTesting1.umap` 现役资产清单与精准坐标

关卡共 `45` 个 Actor（含雨夜环境与地平线合批），以下为你在本关卡亲手命名并搭建的 **14 个白盒积木 + 关键锚点** 全量数据：

| 关卡内自定义命名 (Outliner Label) | 蓝图类型 | 世界坐标 `(X, Y, Z)` | 旋转 `(P,Y,R)` | 缩放 `(X,Y,Z)` | 顶面高度 `Z` | 模板职能归属 |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **`PlayerStart`** | `PlayerStart` | `(-2160, -1190, 92)` | `(0, 20, 0)` | `(1, 1, 1)` | — | 入口出生点，朝向中右扇区 |
| **`天台上常见的鼓风机还是空调外机什么的`** | `BP_Kit_TurretPerch_340cm` | `(120, -2310, 0)` | `(0, 0, 0)` | `(8.50, 1.00, 1.00)` | **`340 cm`** | **左路外边界壁**：封堵左侧边缘并界定左路直道 |
| **`堵路用小建筑`** | `BP_Kit_OverlookDeck_580cm` | `(60, -1370, 0)` | `(0, 0, 0)` | `(1.20, 0.86, 1.00)` | **`580 cm`** | **左/中隔断体**：将左路切为 `572cm` 无掩体狭道，阻断中路直视左路 |
| **`视野极佳的高台`** | `BP_Kit_OverlookDeck_580cm` | `(1880, -1770, 0)` | `(0, 0, 0)` | `(1.08, 2.81, 1.00)` | **`580 cm`** | **左路尽头架枪台**：直瞄整条左路长通道，惩罚硬冲 |
| **`2楼`** *(左中后蓝色块)* | `BP_Kit_DoubleJump_195cm` | `(690, -1150, 0)` | `(0, 0, 0)` | `(1.12, 0.75, 1.00)` | **`195 cm`** | **左中衔接二段跳台阶**：位于 `堵路小建筑` 后方（注：当前命名为 `2楼`，可按需改为 `左中二段跳踏脚台`） |
| **`水管还是什么玩意的矮墙掩体生态位`** | `BP_Kit_CoverWall_120cm` | `(-350, -810, 0)` | `(0, 0, 0)` | `(1.00, 1.30, 1.00)` | **`120 cm`** | **中路偏左掩体**：正面横墙（宽 `~286cm`） |
| **`水管还是什么玩意的矮墙掩体生态位2`** | `BP_Kit_CoverWall_120cm` | `(-310, -290, 0)` | `(0, 0, 0)` | `(1.00, 2.20, 1.00)` | **`120 cm`** | **中路主掩体**：正面宽墙（宽 `~484cm`） |
| **`水管还是什么玩意的矮墙掩体生态位3`** | `BP_Kit_CoverWall_120cm` | `(-70, 130, 0)` | `(0, -90, 0)` | `(1.00, 1.32, 1.00)` | **`120 cm`** | **中/右斜角掩体**：旋转 `-90°` 切分中右交叉视野 |
| **`高层的远程敌人所在`** | `BP_Kit_OverlookDeck_580cm` | `(960, -440, 0)` | `(0, 0, 0)` | `(1.50, 1.50, 1.00)` | **`580 cm`** | **中后高台核心**：部署远程/炮塔怪对中路矮墙形成俯视压制 |
| **`用作引导作用的掩体`** | `BP_Kit_CoverWall_120cm` | `(-1238, -330, 0)` | `(0, -20, 0)` | `(0.80, 2.46, 1.00)` | **`120 cm`** | **右路斜向引导墙**：`-20°` 顺势导流玩家视线与动线向右推进 |
| **`引导用矮跳台`** | `BP_Kit_SingleJump_95cm` | `(-1400, 290, 0)` | `(0, 0, 0)` | `(1.00, 1.00, 1.00)` | **`95 cm`** | **右路一级跳板**：单跳起手台，接续右前方长跳台 |
| **`引导(推荐)的高跳台`** | `BP_Kit_TurretPerch_340cm` | `(180, 730, -50)` | `(0, 0, 0)` | `(6.75, 1.00, 1.00)` | **`290 cm`** | **右路主干高台**：下沉 50cm 使顶面为 `290cm`，长度达 `~23.6m` 贯通前后 |
| **`2楼`** *(入口顶棚)* | `BP_Kit_FloorSlab_50cm` | `(-1620, -830, 580)` | `(0, -90, 0)` | `(8.75, 2.25, 1.00)` | **`580 cm`** | **入口压缩顶棚 + 二楼南/西翼**（覆盖 `X: -2070..-1170`） |
| **`2楼`** *(右/北侧外廊)* | `BP_Kit_FloorSlab_50cm` | `(-320, 1370, 580)` | `(0, 0, 0)` | `(8.75, 2.25, 1.00)` | **`580 cm`** | **右翼二楼环形主廊**（与入口顶棚完美拼接于 `X=-2070, Y=+920`） |
| **`2楼`** *(远/东侧外廊)* | `BP_Kit_FloorSlab_50cm` | `(2040, 370, 580)` | `(0, -90, 0)` | `(7.55, 2.93, 1.00)` | **`580 cm`** | **远端二楼合围外廊**（将 CS 单向进攻转闭环兜底） |

*(注：现场另留有 `EnvAtmo_Auto` 雨夜光影与霓虹引导灯，其中 `EnvAtmo_NeonStrip_05_GuideAmberSouth` 的暖橙光落在左路入口边界，`EnvAtmo_NeonStrip_06_GuideMagentaNW` 与中心青色高光则点亮中右路径，天然形成冷暖视觉导向对比。)*

---

## 4. 自检评估与提交外部评审的 4 个关键问题 (Review Checklist)

本模板在宏观空间划分与玩家心理学层面**逻辑非常清晰**（压缩→释放、三线差异化、高台压迫感逼迫机动），建议交由外部设计评审或 AI 模型重点评估以下 **4 个量化工程与体验断点**：

1. **右路上高“最后一跳”断层（关键定量发现）**：
   * 实测 `引导用矮跳台 (95cm)` → `引导(推荐)的高跳台 (290cm)` 水平距约 **`342 cm`**、高差 **`+195 cm`**，**二段跳 + Dash 刚好流畅飞跃**，节奏极爽；
   * **但**从 `引导(推荐)的高跳台 (290cm)` 再往上登上 **`2楼 (580cm)`** 存在 **`+290 cm` 垂直差**（超过二段跳上限 `~215 cm`），目前尚未放置衔接台阶、跳板（`BP_JumpPad`）或斜坡（`BP_Kit_MomentumRamp`）。**建议评估**：是在 `290cm` 高台末端接一根红色 `MomentumRamp`（爬升 `338cm`）还是放 `BP_JumpPad` / 一块蓝色 `DoubleJump_195cm` 作为“上二楼节点”？
2. **左路“挨揍赌博线”的正向收益配比**：
   * 目前左路（宽 `5.7m`）惩罚意图明确，但如果没有足够诱人的机制奖励（例如入口前段放 `BP_SpeedBoostPad` 配合滑铲一秒飙穿Killbox，或通道半途放高价值弹药/护甲/过载增益），老练玩家可能会彻底放弃左路使其沦为“无效几何体”。**建议评估**：左路适合采用**速度跳板高速突破**，还是侧墙**蹬墙跳 (`WallJump`) 快穿点**？
3. **中路 `120cm` 矮墙对 AI 与玩家的对等安全性**：
   * 中路三道 `120cm` 矮墙非常适合本项目的 `EQS_Bot_Cover` 机制，但 `高层的远程敌人所在 (580cm)` 俯视角较大（高差 `460cm`）。需验证在标准交火距离下，`120cm` 矮墙是否仍能有效遮挡来自 `580cm` 俯射角的预判电浆球，还是会被居高临下直接越顶打头。
4. **“CS 单向破点”向“Doom 循环竞技场”的转换节奏**：
   * 依靠 U 型 `2楼 (580cm)` 外廊，本模板兼具了“初见像 CS 破点”和“打起来像竞技场绕圈”的双重优点。建议评估当玩家拿到二楼制高点后，是否需要给**地面近战怪/精英怪（`BP_Bot_Elite_Vanguard`）**保留一条或两条上二楼的慢速斜坡/追击动线，避免玩家站上 `580cm` 二楼后变成“纯无伤打靶”。

---

## 5. 参数化一键生成与自定义指南 (`Scripts/build_cs_arena_template.py`)

为解决上节提到的体验断点并支持快速批量实验，已将本模板抽离为幂等可调参脚本 `Scripts/build_cs_arena_template.py`。所有生成物均按 `FOLDER_NAME`（默认 `CS_Arena_Auto`）分夹隔离管理，重跑自动清空旧实例并重建，绝不误删手工搭建的白盒。

### 5.1 核心暴露参数说明

| 参数名 | 默认值 | 取值范围 / 选项 | 影响范围与设计作用 |
| :--- | :--- | :--- | :--- |
| **`COVER_DENSITY`** | `1.0` | 浮点 `0.0 ~ 2.0`<br>(`0.5` 稀疏 / `1.0` 标准 / `1.5` 密集) | 固定保留入口 `-20°` 引导掩体，按比例从 8 槽战术掩体池生成 120cm 黄块掩体（`0.5`→共3块、`1.0`→共5块、`1.5`→共7块、`2.0`→含二楼掩体共9块） |
| **`LANE_WIDTH_MULT`** | `1.0` | 浮点 `0.75 ~ 1.50`<br>(推荐 `0.85 ~ 1.30`) | 同步缩放左路无掩体通道净宽（`570 × mult` cm）与中路交火半宽（`675 × mult` cm）；`0.85` 更压迫，`1.30` 适合滑铲/超频高速飙车 |
| **`VERTICAL_ACCESS`** | `"balanced"` | `"balanced"`<br>`"jumppad_heavy"`<br>`"ramp_heavy"` | 控制 0→290→580 上高链路：<br>• **`balanced`**：右路跳台+踏脚块/弹射板组合上 2 楼，远端留 1 条 AI 追击红斜坡<br>• **`jumppad_heavy`**：零红斜坡，全靠 `BP_JumpPad` / `BP_BoostPad` 垂直空战，地面近战怪无法徒步上二楼<br>• **`ramp_heavy`**：零跳板，右路与左路均配严丝合缝 25° 红色斜坡，玩家与近战/精英怪均可全层无缝追击 |
| **`HAS_ENTRY_CEILING`** | `True` | `True` / `False` | `True` 时生成入口 580cm 压缩顶棚（室内破点压迫感）；`False` 时撤除顶棚转为纯露天高架入口视角 |

### 5.2 快速使用与多房间拼接

在 UE5 编辑器打开任意目标空关卡或测试图，底部 **Output Log** 左侧切为 **`Python`**：

```python
# 方式 A：直接按脚本顶部 4 个全局常量一键生成 / 重建 CS_Arena_Auto
exec(open(r"D:/UE5/GAS/Scripts/build_cs_arena_template.py", encoding="utf-8").read())

# 方式 B：不改源文件，一行传参快速切风格（如：稀疏快打 + 1.3x 飙车宽道 + 纯跳板 + 露天）
import sys; sys.path.append(r"D:/UE5/GAS/Scripts"); import build_cs_arena_template as cs
cs.build_arena(cover_density=0.5, lane_width_mult=1.3, vertical_access="jumppad_heavy", has_entry_ceiling=False)

# 方式 C：多房间流水线拼接（指定独立的 folder_name / origin_offset / yaw_offset_deg 互不覆盖）
cs.build_arena(cover_density=1.5, lane_width_mult=0.85, vertical_access="ramp_heavy", has_entry_ceiling=True,
               folder_name="CS_Arena_Room2", origin_offset=(6000.0, 0.0, 0.0), yaw_offset_deg=90.0)
```

