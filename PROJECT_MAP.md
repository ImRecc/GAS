# 项目功能与实现总览 (PROJECT_MAP.md)

> **版本**：v1.0 (2026-11 阶段成果归档)  
> **地位**：本项目唯一真实数据源地图（Single Source of Truth），用于人机协作无缝交接，避免新会话重复扫描与逻辑断链。  
> **编辑器自动化双通道**：在线控制走 **UE Editor MCP (`http://localhost:8000/mcp`)**（若编辑器刚重启，需在客户端 MCP 面板点一次刷新重建 Session）；离线批处理脚本统一沉淀在 `Scripts/*.py`（编辑器内 `Tools -> Execute Python Script` 或无头 `-run=pythonscript` 运行）。

---

## 1. 一句话项目定位 (Elevator Pitch)
基于 **Unreal Engine 5.8** 与 **Gameplay Ability System (GAS)** 构建的高机动、纯腰射（Hip-fire Only）第一人称射击（FPS）Demo。目标硬件锁定为 **NVIDIA GTX 1660 Super (6GB)** 达成 **1080p @ 60–120 FPS**。核心特色为全程序化第一人称双臂（IK + C++ 二阶弹簧驱动惯性/后坐力/呼吸）、模块化 3 类基础 AI、以及高质量 PBR 湿冷赛博地面与 3D 棱角碎石环境。

---

## 2. 已实现核心系统资产地图

| 模块分类 | 功能名称 | 核心实现方式 | 物理文件 / 资产引用路径 | 当前状态 |
| :--- | :--- | :--- | :--- | :--- |
| **角色基类** | 移动属性与死亡分发 | C++ 继承 `ACharacter` + `IAbilitySystemInterface`，内置 1.4s 串行 Dash 充能计时器与 `OnCharacterDeath` 事件 | `Source/GAS/DoomBaseCharacter.h/.cpp` | 已落地并验证 |
| **GAS 属性集** | 属性与生命周期门禁 | C++ 管理核心 6 项数值 (`Health`, `MaxHealth`, `JumpCount`, `MaxJumpCount`, `DashCount`, `MaxDashCount`)，移除多余物理冲量属性 | `Source/GAS/DoomAttributeSet.h/.cpp` | 瘦身优化验证完毕 |
| **玩家蓝图** | 输入与机动状态机 | 继承 `ADoomBaseCharacter`，Enhanced Input 映射，GAS 驱动 Dash、滑铲 (Slide)、蹬墙跳 (WallJump) | `/Game/bps/BP_PlayerCharacter` | 已完成 |
| **手部动画** | 虚拟枪骨与程序化惯性 2.0 | 虚拟枪骨 `ik_hand_gun` 架构 + 手腕 `hand_r` 独立后坐力 + 2.0 聚合解算器 (`CFLF_SolveHandSwayV2` / `CFLF_SolveRecoilSpringV2`) | `/Game/FirstPersonArms/customAnim/ABP_arms`<br>`Source/GAS/FPSAnimFunctionLibrary.h`<br>`Source/GAS/FPSAnimFunctionLibrary_Arms.cpp` | 2.0 调优完毕 |
| **武器中枢** | 装备管理与后坐力路由 | ActorComponent 负责武器挂载、插槽同步、开火接口路由与 UI 轮盘通信 | `/Game/bps/gameplayEffect-Ability/equipmentSys/BPAC_propManager` | 已完成 |
| **枪械实装** | 加特林机枪、全自动射击与右键过载蓝爆 | 继承 `BPCA_weaponBase`，通过 `GA_automatical` 全自动射击 + `GA_WeaponAltMode` 右键伪开镜变形（FOV 缩放 + `GE_AltModeSlow` + 进出开火锁）+ 满速过载周期触发枪口前方环形蓝爆 (`NS_OverchargeBlueSparks`) | `/Game/bps/gameplayEffect-Ability/equipmentSys/props/utilities/weapons/BPCA_gatlingGun`<br>`/Game/bps/gameplayEffect-Ability/equipmentSys/props/utilities/GAs/GA_WeaponAltMode`<br>`/Game/bps/gameplayEffect-Ability/equipmentSys/props/utilities/GAs/GE_AltModeSlow`<br>`/Game/Core/VFX/NS_OverchargeBlueSparks` | 已完成编译验证 |
| **伤害与掉落** | 统一伤害与花瓣抛洒 | C++ `CFLF_ApplyDamageToTarget`（优先 GAS GE 负数扣血，Fallback 引擎原生）+ `CFLF_SpawnScatteredPickups` | `Source/GAS/FPSAnimFunctionLibrary.h` | 已集成至死怪与爆炸 |
| **敌人 AI** | 炮塔型杂兵 (Turret) | `AIC_EnemyBase` (`ST_Enemy_Arena`) + `GA_bot_ChargeBeam` 两段式红/黄线锁死蓄力重炮（`RepeatAction` + `WaitDelay` 防打断幽灵伤害） | `/Game/bps/BP_enemy_Grunt_Turret`<br>`/Game/bps/gameplayEffect-Ability/botAbilities/GA_bot_ChargeBeam` | 真攻击实装完成 |
| **敌人 AI** | 近战追击杂兵 (Melee) | 寻路靠近 + `GA_bot_MeleePounce`（0.35s 锁向红球预警 + `LaunchCharacter` 猛扑 + `CFLF_SphereDamageHostiles` + 0.8s 破绽） | `/Game/bps/BP_enemy_Grunt_Melee`<br>`/Game/bps/gameplayEffect-Ability/botAbilities/GA_bot_MeleePounce` | 真攻击实装完成 |
| **敌人 AI** | 远程游走杂兵 (Ranged) | `CFLF_EvaluateCombatStance` 迟滞防抖游走 + `GA_bot_FirePlasma`（0.35s 蓝球预警 + 0.25s 速度提前量预判发射 `BPA_projectile_GruntPlasma`） | `/Game/bps/BP_enemy_Grunt_Ranged`<br>`/Game/bps/gameplayEffect-Ability/botAbilities/GA_bot_FirePlasma`<br>`/Game/bps/gameplayEffect-Ability/equipmentSys/props/projectile/BPA_projectile_GruntPlasma` | 真攻击实装完成 |
| **AI 招式资产** | 招式配置表数据资产与 3 类杂兵招式表 | `UEnemyMovesetData` (`UPrimaryDataAsset`) + `FEnemyMoveRule` + `EEnemyTokenType` + `EEnemyMoveStyle` (走位风格) | `Source/GAS/EnemyMovesetData.h/.cpp`<br>`/Game/bps/botAI/Movesets/DA_Moveset_Melee`<br>`/Game/bps/botAI/Movesets/DA_Moveset_Ranged`<br>`/Game/bps/botAI/Movesets/DA_Moveset_Turret` | 已创建并装配至 3 类杂兵 |
| **AI 状态树大脑** | 现代 StateTree 通用大脑与双脑开关 | `ST_Enemy_Arena` (`STE_EnemyCombatContext` + 3 大 Task) + `AIC_EnemyBase.bUseStateTreeBrain = true` | `/Game/bps/botAI/ST_Enemy_Arena`<br>`/Game/bps/AIC_EnemyBase` | 已启用并全量编译通过 |
| **AI 战斗导演** | 全场进攻令牌裁判中枢 | `UEnemyCombatDirector` (`UWorldSubsystem`) 自动挂载 + `UEnemyCombatSettings` + 视野优先抢占 + 令牌超时防死锁 + `CanRequestAttackToken` / `TryConsumeEQSCooldown` (1.2s 低频 EQS 锁) | `Source/GAS/EnemyCombatDirector.h/.cpp` | 已编译落地 |
| **AI 战术 EQS** | 扇形包抄与《光环》豺狼人掩体走位 | `UBotEQSContext_Target` / `Allies` (BvB 阵营兼容) + `CFLF_RunBotTacticalEQS` (防开火打断 + 自动回退) + `CFLF_ShouldCoverBotPeek` + `EEnemyMoveStyle::CoverSkirmish` | `Source/GAS/BotEQSContexts.h/.cpp`<br>`/Game/bps/botAI/EQS/EQS_Bot_Flank`<br>`/Game/bps/botAI/EQS/EQS_Bot_Cover`<br>`/Game/bps/botAI/STT_EnemyPositioning` | Step 4.2 实装完毕 |
| **AI 立体机动** | 智能跳跃桥 + 复用 `GA_vault` + 自动扫描器 + 3D 抛物线跳砸 | `ADoomSmartNavLink` (矮障复用玩家 `GA_vault` / 高差断口走抛物线) + `ADoomNavLinkAutoBuilder` (一键扫描高台边缘/断口生成 `AutoNavLinks`) + `UGA_Bot_ArcSlam` (3D 抛物线跨高台跳砸与越障) + `RecastNavMesh.bGenerateNavLinks=True` | `Source/GAS/DoomSmartNavLink.h/.cpp`<br>`Source/GAS/GA_Bot_ArcSlam.h/.cpp`<br>`/Game/bps/levelMap/BP_SmartNavLink`<br>`/Game/bps/levelMap/BP_NavLinkAutoBuilder`<br>`/Game/bps/botAI/EliteAbilities/GA_Bot_EliteArcSlam` | Step 1 实装完毕 |
| **精英怪标杆** | 4 招变招精英先锋 (`BP_Bot_Elite_Vanguard`) | 0 行 C++/StateTree 改动；1.35x 体型 + 300HP + `DA_Moveset_Elite`（远距 3D 抛物线跳砸含半血必变招二段上挑 + 中距三连电浆 + 110°~180° 绕背反制横扫）+ `Skirmish` 扇形 EQS | `/Game/bps/BP_Bot_Elite_Vanguard`<br>`/Game/bps/botAI/Movesets/DA_Moveset_Elite`<br>`/Game/bps/botAI/EliteAbilities/GA_Bot_EliteArcSlam`<br>`/Game/bps/botAI/EliteAbilities/GA_Bot_Elite*` | 3D 跳砸已升级 |
| **环境地面** | 湿冷赛博沥青地面 v5 | 88% `Asphalt031` 粗粝基底 + 12% `Asphalt02` 稀疏裂纹破损岛 + 黑曜石镜面水洼 + 霓虹 SSR/Planar 倒影 | `/Game/customMaterials/CleanGround/v5/M_CyberCleanAsphalt_v5`<br>`MI_Ground_RoughAsphalt_v5` | 实机极佳 |
| **战损贴花** | 立体断崖坑洞与地缝 | `M_Decal_Pothole_v2` (360°断崖法线/阶梯暗影/BumpOffset视差) + `M_Decal_Crack` (地缝裂痕) | `/Game/customMaterials/Decals/M_Decal_Pothole_v2`<br>`/Game/customMaterials/Decals/M_Decal_Crack` | 已完成并保存 |
| **3D 碎石** | 实体棱角石块与簇群 | 4 种硬切面低模 `SM_CyberRubble_01~04` (18~36面, NoCollision) + 专属双色材质 + 3 级母子簇群 | `/Game/customMaterials/Meshes/Rubble/`<br>`L_cyber_showcase` (`Rubble_Dense_Cluster`, `Rubble_Sparse_Cluster`) | 实机验证通过 |
| **模块化关卡预制件** | 8 大整体式战术组件 + 6 种巷战箱堆阵型 + 三平面 PBR 一键换装 | `ATacticalPrefabBase` (整体拖拽绝不炸碎；5 大建筑/掩体 + `40cm` 迈步矮箱/`110cm` 翻越箱/6 种巷战箱堆；`M_Prefab_WorldAligned_Master` 世界坐标三平面 UV 无拉伸，支持 `MetricWhitebox <-> CyberRainPBR` 与 `CustomCrateMesh` 归一化替换) | `Source/GAS/TacticalPrefabBase.h/.cpp`<br>`/Game/bps/levelMap/Prefabs/BP_Mod_*` (8 个)<br>`/Game/bps/levelMap/Prefabs/Materials/` (`M_Prefab_WorldAligned_Master` + 3 套 `MI_Prefab_*`) | 已生成并验证通过 |
| **3波遭遇战与地形沙盘** | 2.5 分钟《硬核亨利》天台 3 波剧本 + 起伏坡谷规划底盘 | `setup_rooftop1_encounter.py` (9 刷怪点 + 3 波 22 怪：`BP_EncounterManager` 滚动增援) + `build_terraced_sandbox_blueprint.py` (生成 44m×38m 多级坡谷、中央 -40cm 暗沟、330cm 断峡、9 处规划标注框、雨夜光影与预接波次；已修复 UE5.8 Python `Rotator(roll, pitch, yaw)` 倒置/侧翻问题) | `Scripts/setup_rooftop1_encounter.py`<br>`Scripts/build_terraced_sandbox_blueprint.py`<br>`/Game/maps/testMap/t_起伏坡谷_摆件底盘` | 已生成并验证通过 |
| **一键收尾与预制件拆散** | 全图 `BP_SmartNavLink` + 海拔分层刷怪 + `BP_Mod_*` 单件拆散还原 | `finalize_level_ai_and_waves.py` (清标注 + 扫 `BP_SmartNavLink` + NavMesh 3D 分层自动布波) + `bake_selected_prefabs.py` (选中 `BP_Mod_*` 原地拆散为独立 `StaticMeshActor` 精修或一键还原，支持 `Ctrl+Z`) | `Scripts/finalize_level_ai_and_waves.py`<br>`Scripts/bake_selected_prefabs.py`<br>`LEVEL_TOOLING_STAGE_REPORT.md`<br>`GEMINI_WEB_SYNC_SNAPSHOT.md` | 干跑往返验证完毕 |
| **三层赛博天空天台套装** | 4K Planar 无极点平推云穹顶 + 4:1 真 360° 零重复城市环 + `-180m` 2K 航拍海港深渊底盘 | `preprocess_skybox_assets.py` (4K `Pano360` 垂直雾隐无缝环 + 2K `AerialFloor` 四边环接 + 备选 `NightCity`/`RainyCity`/`Silhouette` POT 化) + `build_cyber_sky_rig.py` (导入 6 贴图；`M_SkyDome_StormNight` 修复天顶截断并用 Planar 平面双层平推云消除极点漩涡；`M_SkylineRing_Silhouette` 自动归一化 `SM_OpenCylinder` UV，默认 `MI_SkylineRing_Pano360` 锁死 `HorizontalRepeats=1.0` 真 360° 不重复；`M_CityAbyssFloor` 替换电子棋盘为 2K 航拍夜景海港岛 + 飘动雾斑 + 外缘淡出；构建 3 层 `BP_CyberSkyRig` 并设 `FogCutoffDistance=250000cm`) | `Scripts/preprocess_skybox_assets.py`<br>`Scripts/build_cyber_sky_rig.py`<br>`rawAssets/ambience/skybox/_processed/*.png`<br>`/Game/customMaterials/LevelEnv/SkyRig/`<br>`/Game/bps/levelMap/BP_CyberSkyRig` | 离线预处理与 UE 5.8 干跑验证通过（待编辑器运行 `build_cyber_sky_rig.py` 写盘更新） |
| **武器轮盘中枢** | 动态数据驱动切枪轮盘 | 常驻 `bp_playerController` 托管 + 虚拟光标累加 + `CFLF_CalculateRadialSector` + 战斗边界保护 | `/Game/Core/UI/WeaponWheel/W_WeaponWheel_4Slot`<br>`/Game/Core/UI/WeaponWheel/W_WeaponWheelSlot` | 现役 4 槽轮盘已就绪 |
| **摄像机震屏矩阵** | 四阶动态相机反馈系统 | `CameraShakeBase` + `WaveOscillator` (FOV变焦) / `PerlinNoise` (射击/落地/爆炸)；BPI 统一解耦派发 | `/Game/Core/Feedback/cameraShake/`<br>`CS_DashFOV` (变焦)<br>`CS_Fire` (射击)<br>`CS_LandImpact` (落地)<br>`CS_Explosion` (范围爆炸) | 现役 4 大资产已就绪 |
| **屏幕视觉反馈** | 冲刺风线与受击红光 HUD | `W_ScreenFeedback` 屏幕控件由 `bp_playerController` 托管；动态材质实例 `MI_UI_SpeedLines` (径向高光风线) 与 `MI_UI_DamageVignette` (受击红光暗角) + Tick 平滑插值衰减 | `/Game/Core/UI/screenFeedBack/W_ScreenFeedback`<br>`MI_UI_SpeedLines`<br>`MI_UI_DamageVignette` | 实机闭环落地 |
| **音频导演与动态反馈** | 多轨自适应配乐 + 物理材质反馈总库 | **Stage 1**：`UGASAudioSubsystem` + `UGASAudioSettings` (`Config/DefaultGame.ini`) + `MSS_AdaptiveMusic` / `MSS_Ambience_Wind` (`BP_EncounterManager` / `W_WeaponWheel_4Slot`)；<br>**Stage 2A**：`UGASFeedbackLibraryData` (`DA_Feedback_Master`) 统一 `(Event × PhysicalSurface)` 反馈驱动 + 4 物理材质 (`Concrete/Metal/Water/EnemyArmor`) + 21 个预洗 48kHz SFX + 受伤/击杀/落地/冲刺/爆炸 Ducking/霓虹嗡鸣 C++ 挂载点 + `[FeedbackStub]` 占位提示 + `gas.sfx` / `gas.audio.stubs` 指令 | `Source/GAS/GASAudioSubsystem.h/.cpp`<br>`Source/GAS/GASFeedbackData.h`<br>`Scripts/preprocess_raw_sfx.py`<br>`Scripts/setup_audio_stage1.py`<br>`Scripts/setup_audio_stage2a.py`<br>`/Game/Core/Audio/`<br>`/Game/Core/Physics/Materials/`<br>`Config/DefaultEngine.ini`<br>`Config/DefaultGame.ini` | Stage 1 已实装验证；Stage 2A C++ 已编译并热重载，待编辑器跑 `setup_audio_stage2a.py` 导入 21 SFX 与生成 `DA_Feedback_Master` |

---

## 3. 核心数据流链路地图 (Data Flow Architecture)

### 3.1 玩家开火与手臂动态闭环
```mermaid
flowchart LR
    A[玩家输入 LMB] --> B[BP_PlayerCharacter]
    B -->|TryActivateAbilitiesByTag| C[GA_automatical / GA_tGatlinShot]
    C -->|扣除弹药 Attribute| D[UDoomAttributeSet]
    C -->|ApplyDamage / SpawnProjectile| E[目标结算]
    C -->|BPI_comWithProps 接口| F[BPAC_propManager]
    F -->|OnWeaponFired 广播| G[ABP_arms EventGraph]
    G -->|注入冲击冲量| H[CFLF_solveDualSpringSway]
    H -->|生成 Additive 偏移| I[ik_hand_gun 骨骼变换]
```

### 3.2 手臂程序化惯性每帧计算链路 (ABP_arms 每帧 Tick)
```mermaid
flowchart TD
    Cam[摄像机 AimRotation] -->|计算角速度| F1[CFLF_calLookDragTarget]
    Vel[角色 LocalVelocity] -->|计算加减速与起跳/坠地| F2[CFLF_calMoveImpulseTarget]
    Phase[行走相位 InWalkPhase] -->|计算 8 字形 Lissajous 曲线| F3[CFLF_calWalkBobbingTarget]
    
    F1 -->|OutLookRot/Trans| S[CFLF_solveDualSpringSway 二阶欠阻尼弹簧]
    F2 -->|OutImpulseRot/Trans| S
    F3 -->|OutBobRot/Trans| S
    
    S -->|OutTotalRot & OutTotalTrans| ModifyBone[Transform (Modify) Bone: ik_hand_gun & spine_05]
```

### 3.3 敌人 AI 决策与伤害结算链路
```mermaid
flowchart LR
    AI[AIC_EnemyBase 行为树/Tick] -->|单节点视线与角度判定| LOS[CFLF_CheckAimAndLineOfSight]
    AI -->|两态射程迟滞防抖| Stance[CFLF_EvaluateCombatStance]
    LOS & Stance -->|进入射程并瞄准| Trig[TryActivateAbilitiesByTag]
    Trig -->|近战扑击 / 远程抛射 / 蓄力光束| GA[GA_bot_xxx]
    GA -->|CFLF_SphereDamageHostiles / ExplodeRadialDamage| Dmg[CFLF_ApplyDamageToTarget]
    Dmg -->|扣减目标 Health 属性| TargetASC[目标 ASC: Health 归零]
    TargetASC -->|OnCharacterDeath 广播| Death[死怪掉落: CFLF_SpawnScatteredPickups]
```

### 3.4 武器轮盘输入与切枪动态闭环
```mermaid
flowchart TD
    K[玩家按住 IA_selector] --> B[BP_PlayerCharacter]
    B -->|分流 IA_Look 且阻断视角旋转| PC[bp_playerController]
    B -->|赋予 State.Blocked.Fire 并 Cancel 开火 Ability| ASC[角色 ASC]
    PC -->|IF_ToggleWeaponWheel 打开轮盘| UI[W_weaponWheel_v2]
    UI -->|读取 PropInventory 顺序列表| PropMgr[BPAC_propManager]
    Look[IA_Look 鼠标 Delta] -->|累加虚拟光标| VCur[VirtualCursor 向量]
    VCur -->|CFLF_CalculateRadialSector| Calc[计算指针角度与 0~7 扇区]
    Calc -->|单变量防抖驱动| SlotVis[W_WeaponWheelSlot 变亮/变暗]
    Rel[玩家松开 IA_selector] --> Conf[判断有效槽位 Index]
    Conf -->|0 <= Index < Num 且非当前武器| Equip[BPAC_propManager.F_equipProp]
    Conf -->|死区 -1 或空槽| Keep[维持现有手持武器]
    Rel --> Close[CloseWheel 恢复 1.0 时间流速并移除 Blocked.Fire]
    Death[OnCharacterDeath 广播] -.->|强制兜底| Close
```

### 3.5 摄像机震动与屏幕视觉反馈数据流闭环 (CameraShake & ScreenFeedback Flow)
```mermaid
flowchart TD
    subgraph Triggers ["反馈触发源 (Triggers)"]
        T_Dash["冲刺: GA_dash"]
        T_Land["落地: BP_PlayerCharacter.EventOnLanded"]
        T_Fire["射击: GA_automatical / GA_tSemiAuto"]
        T_Hit["受击/挨揍: 伤害响应"]
        T_Exp["爆炸: BPA_projectileBase.EventHit"]
    end

    subgraph Interface ["解耦中枢: BPI_playerUI"]
        I_Shake["IF_playCameraShake(shakeClass, shakeScale)"]
        I_Speed["IF_TriggerSpeedLines(Strength)"]
        I_Damage["IF_TriggerDamageFlash(Strength)"]
    end

    subgraph Controller ["执行托管: bp_playerController"]
        PC_Shake["ClientStartCameraShake<br>(x GlobalCameraShakeMultiplier)"]
        PC_Widget["W_ScreenFeedback 控件实例"]
    end

    subgraph Assets ["反馈资产与着色器"]
        CS_D["CS_DashFOV (WaveOscillator 动态 FOV 变焦)"]
        CS_L["CS_LandImpact (PerlinNoise 落地顿挫，速度映射 0.14~1.0)"]
        CS_F["CS_Fire (PerlinNoise 射击高频后座震颤)"]
        CS_E["CS_Explosion (3D 世界空间 PlayWorldCameraShake 距离衰减)"]
        MAT_Speed["MI_UI_SpeedLines (径向高光风线拉丝)"]
        MAT_Damage["MI_UI_DamageVignette (受击四周红光暗角)"]
    end

    T_Dash -->|触发变焦震屏| I_Shake
    T_Dash -->|触发风线| I_Speed
    I_Shake -.->|传递 CS_DashFOV| PC_Shake
    PC_Shake --> CS_D
    I_Speed --> PC_Widget
    PC_Widget -->|FInterpTo 动态衰减| MAT_Speed

    T_Land -->|MapRange 速度映射| I_Shake
    I_Shake -.->|传递 CS_LandImpact| PC_Shake
    PC_Shake --> CS_L

    T_Fire -->|武器属性驱动| I_Shake
    I_Shake -.->|传递 CS_Fire| PC_Shake
    PC_Shake --> CS_F

    T_Hit -->|触发受击震屏| I_Shake
    T_Hit -->|触发受击红光| I_Damage
    I_Damage --> PC_Widget
    PC_Widget -->|FInterpTo 动态衰减| MAT_Damage

    T_Exp -->|直接调用| CS_E
```

---

## 4. C++ 函数库快速索引表 (`UFPSAnimFunctionLibrary`)

> **物理分文件架构 (类名不变，蓝图 0 断链)**：
> - 头文件：`Source/GAS/FPSAnimFunctionLibrary.h`（包含 4 个 `#pragma region` 逻辑块）
> - 实现文件：按 4 大领域拆分为小文件（150~250 行），告别单文件 1400 行时代！

| 领域 / 物理实现文件 | 函数名称 (DisplayName) | 核心算法与数据流 | 典型调用方与微调滑杆 | 状态 |
| :--- | :--- | :--- | :--- | :--- |
| **手臂与后坐力**<br>`FPSAnimFunctionLibrary_Arms.cpp` | **`CFLF_SolveHandSwayV2`** | 整合视角滞后+移动加减速+跳跃下沉+8字步态，外加独立落地短弹簧与硬限幅，输入常态扣除消除正反馈死循环 | `ABP_arms` (`F_calHandSwayV2`) / `FollowTimeSec`, `LandingReturnTimeSec`, `LandingDropCm` | 现役 2.0 核心 |
| **手臂与后坐力**<br>`FPSAnimFunctionLibrary_Arms.cpp` | **`CFLF_SolveRecoilSpringV2`** | 控制论闭式公式根据回正时间与弹性反算刚度，单帧速度脉冲注入 (上扬/后退/横摆)，二阶欠阻尼回中 | `ABP_arms` (`F_calHandSwayV2`) / `ReturnTimeSec`, `Bounciness`, `KickUpDeg`, `KickBackCm` | 现役 2.0 核心 |
| **手臂与后坐力**<br>`FPSAnimFunctionLibrary_Arms.cpp` | **`CFLF_calLookDragTarget`** | 角度差分算角速度 + 独立轴限幅与符号映射 (组件空间 Roll/Pitch/Yaw) | `customFL` / 供 1.0 老资产过渡兼容 | 1.0 废弃 (保留兼容) |
| **手臂与后坐力**<br>`FPSAnimFunctionLibrary_Arms.cpp` | **`CFLF_calMoveImpulseTarget`** | 水平加速度差分 + 空中抛物线上浮 + 落地负向特征码编码 | `customFL` / 供 1.0 老资产过渡兼容 | 1.0 废弃 (保留兼容) |
| **手臂与后坐力**<br>`FPSAnimFunctionLibrary_Arms.cpp` | **`CFLF_calWalkBobbingTarget`** | 步频驱动李萨如 8 字波 ($\sin(2\theta)$ 纵向 2x 颠簸, $\cos(\theta)$ 横向 1x 晃动) | `customFL` / 供 1.0 老资产过渡兼容 | 1.0 废弃 (保留兼容) |
| **手臂与后坐力**<br>`FPSAnimFunctionLibrary_Arms.cpp` | **`CFLF_solveDualSpringSway`** | 落地冲量解码 + 落地重锤直注速度 + 向量弹簧积分 (`VectorSpringInterp`) | `customFL` / 供 1.0 老资产过渡兼容 | 1.0 废弃 (保留兼容) |
| **战斗与技能**<br>`FPSAnimFunctionLibrary_Combat.cpp` | **`CFLF_ApplyDamageToTarget`** | 自动查找 ASC + 挂载 `GE_Damage` (`Data.Damage` 负数赋值) + 原生 Fallback + 可选 `HitEventTag` (弱点受击事件派发) | 武器/技能 / `DamageAmount`, `HitEventTag` | 现役核心 |
| **战斗与技能**<br>`FPSAnimFunctionLibrary_Combat.cpp` | **`CFLF_GiveAbilityToActor`** | 技能卡带动态插入，自动查重避免重复注册 | `ADoomBaseCharacter` / `AbilityClass` (技能蓝图类) | 现役核心 |
| **战斗与技能**<br>`FPSAnimFunctionLibrary_Combat.cpp` | **`CFLF_SphereDamageHostiles`** | 球形重叠 + `Team.Player` vs `Team.Enemy` 阵营互斥过滤 + 批量伤害 | 近战怪扑击 / `Radius`, `Damage` | 现役核心 |
| **战斗与技能**<br>`FPSAnimFunctionLibrary_Combat.cpp` | **`CFLF_ExplodeRadialDamage`** | 径向爆炸 + 距离线性衰减 (`Dist/Radius`) + 物理刚体冲量炸飞死怪 | 投射物爆炸 / `Radius`, `BaseDamage`, `ImpulseStrength` | 现役核心 |
| **战斗与技能**<br>`FPSAnimFunctionLibrary_Combat.cpp` | **`CFLF_StepSpringRecoil`** | 控制器视角后坐力步进解算，带自动回正与玩家主动下拉压枪抵消防对抗保护 | 视角开火 / `KickInterpSpeed`, `RecoverySpeed` | 现役核心 |
| **AI 感知与姿态**<br>`FPSAnimFunctionLibrary_AI.cpp` | **`CFLF_CheckAimAndLineOfSight`** | 眼部到胸部射线 (`ECC_Visibility`) + 水平点积前向夹角判定 | AI 射击前置 / `MaxAngleDegrees` (允许瞄准夹角) | 现役核心 |
| **AI 感知与姿态**<br>`FPSAnimFunctionLibrary_AI.cpp` | **`CFLF_EvaluateCombatStance`** | 忽略 Z 轴 2D 距离 + 施密特双阈值迟滞（Engage vs Disengage）防频繁踱步 | AI 移动状态机 / `EngageRange`, `DisengageRange` | 现役核心 |
| **AI 感知与姿态**<br>`FPSAnimFunctionLibrary_AI.cpp` | **`CFLF_GetEnemyCombatInfo`** | 聚合水平 2D 距离 + 高低差 + 水平前向夹角 (0°~180°) + 视线检测 + 头顶抛物线净空检测 (`bHasArcClearance`) + 玩家摄像机视锥判定 + ASC 血量比 | AI 每帧态势采集 / `PlayerViewHalfAngleDeg` | 现役核心 |
| **AI 决策与招式**<br>`FPSAnimFunctionLibrary_AI.cpp` | **`CFLF_PickBestEnemyMove`** | 遍历招式表匹配距离/夹角/高低差 (`Min/MaxHeightDiff`)/视线与抛物线越障/血量/独立冷却及 ASC 标签白黑名单，加权随机输出合法招式 | AI 攻击决策 / 招式数据资产 `UEnemyMovesetData` | 现役核心 |
| **AI 索敌与阵营**<br>`FPSAnimFunctionLibrary_AI.cpp` | **`CFLF_FindNearestHostileTarget`** | 扫描世界活体 Pawn，基于阵营互斥标签比对与可选射线检测，输出最近敌对目标（解锁 Bot vs Bot） | AI 动态索敌 / `MaxSearchRadius`, `bRequireLineOfSight` | 现役核心 |
| **AI 抛物线跃迁**<br>`FPSAnimFunctionLibrary_AI.cpp` | **`CFLF_CalculateArcLaunchVelocity`**<br>**`CFLF_LaunchCharacterArcToLocation`** | 闭式物理运动学求解弧顶与飞行时间，结合 `ADoomBaseCharacter::ExecuteBallisticArcLaunch` 临时关闭空中制动摩擦精准跨高台/断口跃迁 | `ADoomSmartNavLink` / `UGA_Bot_ArcSlam` / 独立跳跃调用 | 现役核心 |
| **AI 战术 EQS**<br>`BotEQSContexts.cpp` | **`CFLF_RunBotTacticalEQS`** | 1.2s 硬冷却锁 + 异步 `RandomBest25Pct` 执行 + 回调防攻击/硬直打断 + 主/副 EQS 自动回退 (`Cover -> Flank`) | `STT_EnemyPositioning` / `AcceptanceRadius`, `CooldownSeconds` | 现役核心 |
| **AI 战术 EQS**<br>`BotEQSContexts.cpp` | **`CFLF_ShouldCoverBotPeek`** | 联合 `CanRequestAttackToken` 与招式冷却状态判定《光环》豺狼人 (`CoverSkirmish`) 探头找枪线或缩回掩体 | `STT_EnemyPositioning` / `TokenType` | 现役核心 |
| **UI 与特效**<br>`FPSAnimFunctionLibrary_UI.cpp` | **`CFLF_CalculateRadialSector`** | 虚拟光标死区截断 + $\text{Atan2}(X, -Y)$ 12点钟对齐顺时针角度 + 半扇区偏置居中整除 | `W_weaponWheel_v2` / `NumSectors` (默认8), `DeadZone` (默认35.0) | 现役核心 |
| **UI 与特效**<br>`FPSAnimFunctionLibrary_UI.cpp` | **`CFLF_GetUnscaledDeltaTime`** | 读取 `FApp::GetDeltaTime()` 绝对真实时间步长，杜绝 0.15x 子弹时间下 UI 平滑插值变迟钝 | `W_WeaponWheelSlot` / 供 `Vector2DInterpTo` 真实时间驱动 | 现役核心 |
| **UI 与特效**<br>`FPSAnimFunctionLibrary_UI.cpp` | **`CFLF_SpawnScatteredPickups`** | 环形等角度错位分布 + 刚体径向向外与向上冲量 + 随机三轴角冲量 | 角色死亡事件 / `Count`, `ScatterRadius`, `UpwardImpulse` | 现役核心 |
| **UI 与特效**<br>`FPSAnimFunctionLibrary_UI.cpp` | **`CFLF_SpawnScatteredPickupList`** | 数组化多类掉落物环形花瓣式物理抛洒 | 实体掉落 / `ScatterRadius`, `UpwardImpulse` | 现役核心 |
| **UI 与特效**<br>`FPSAnimFunctionLibrary_UI.cpp` | **`CFLF_SpawnImpactFlash`** | 命中点瞬态无阴影爆闪点光源，定时自毁无额外 Actor 开销 | 子弹击中 / `HitLocation`, `HitNormal`, `Intensity` | 现役核心 |

---

## 5. 跨模块核心通信契约表 (Core Communication Contracts)

| 序号 | 契约载体 (接口 / Tag / 属性) | 签名 / 类型 | 职责与数据流向 |
| :---: | :--- | :--- | :--- |
| **1** | `ADoomBaseCharacter::OnCharacterDeath` / `OnCharacterDied` | `(AActor* KillerActor)` 蓝图事件 / `(AActor* DeadActor, AActor* KillerActor)` 动态多播 | 广播角色死亡；触发 UI 强制关闭、恢复 `TimeDilation = 1.0` 及关卡波次管理器计数监听 |
| **2** | `BPAC_propManager::PropInventory` | `TArray<ABPA_propBase*>` | 只读公开属性；UI 初始化/呼出时拉取当前已装配武器列表 |
| **3** | `BPAC_propManager::currentPropIndex` | `int32` | 当前手持武器下标；UI 呼出时高亮当前槽位 |
| **4** | `BPAC_propManager::F_equipProp` | `(int32 newIndex)` 成员函数 | 切枪中枢；传入目标扇区索引，执行装配与网格体同步 |
| **5** | `BPA_propBase::(PropIcon, DisplayName)` | `(TSoftObjectPtr<UTexture2D>, FText)` | 武器基类元数据，各扇区子控件动态绑定的真实数据源 |
| **6** | `GameplayTag: State.Blocked.Fire` | `FGameplayTag` | 轮盘开启时赋予角色 ASC，阻塞 LMB 开火技能防止走火 |
| **7** | `BPI_PlayerUI::IF_ToggleWeaponWheel` | `(bool bOpen)` 接口函数 | 角色通过接口通知 PlayerController 显隐轮盘与切枪控制 |
| **8** | `W_weaponWheel::OnSectorConfirmed` | `(int32 ConfirmedIndex)` Dispatcher | 松开选择键时广播有效切枪索引（-1 或空槽则放弃切枪） |
| **9** | `CFLF_CalculateRadialSector` | `(FVector2D, int32, float, float&, int32&)` | C++ 纯函数；将虚拟光标映射为角度与 [0~7] 扇区索引 |
| **10** | `BPI_PlayerUI::IF_playCameraShake` | `(TSubclassOf<UCameraShakeBase>, float)` | 跨模块统一相机震动调度；由 PlayerController 乘以全局倍率后调用 ClientStartCameraShake |
| **11** | `BPI_PlayerUI::IF_TriggerSpeedLines` | `(float Strength)` | 冲刺机动风线触发；通知 `W_ScreenFeedback` 激活 `MI_UI_SpeedLines` 并于 Tick 平滑衰减 |
| **12** | `BPI_PlayerUI::IF_TriggerDamageFlash` | `(float Strength)` | 受击挨揍红光触发；通知 `W_ScreenFeedback` 激活 `MI_UI_DamageVignette` 并于 Tick 平滑衰减 |
| **13** | `UEnemyCombatDirector::TryRequestAttackToken` | `(AActor*, EEnemyTokenType) -> bool` | 申请进攻令牌；执行池容量门禁、视野优先抢占与超时防死锁回收 |
| **14** | `UEnemyCombatDirector::ReleaseAttackToken` | `(AActor*) -> void` | 释放进攻令牌；于攻击结束、技能被打断或怪死亡时调用 |
| **15** | `CFLF_GetEnemyCombatInfo` | `(AActor*, AActor*, float) -> FEnemyCombatInfo` | 纯数学无状态；聚合 2D 距离、高低差、夹角、视线、玩家视锥与血量比 |
| **16** | `CFLF_PickBestEnemyMove` | `(UEnemyMovesetData*, FEnemyCombatInfo, ASC*, TMap, float, FEnemyMoveRule&) -> bool` | 招式决策中枢；加权抽签并校验几何/血量/冷却/Tag 白黑名单 |
| **17** | `BPI_BotConfig::IF_GetBotMoveset` | `() -> UEnemyMovesetData*` | 解耦接口；返回 Bot 装备的招式表数据资产 |
| **18** | `BPI_BotConfig::IF_GetBotMoveStyle` | `() -> EEnemyMoveStyle` | 解耦接口；返回 Bot 的基础机动走位风格 |
| **19** | `BPI_BotConfig::IF_GetBotCooldownMap` | `() -> TMap<FGameplayTag, float>` | 解耦接口；只读拉取当前各招式冷却时间字典 |
| **20** | `BPI_BotConfig::IF_RecordBotMoveUsed` | `(FGameplayTag, float) -> void` | 解耦接口；Bot 内部更新招式使用时间戳，避免值拷贝写回失效 |
| **21** | `CFLF_FindNearestHostileTarget` | `(AActor*, float, bool) -> AActor*` | 纯函数索敌；扫描周围最近活体敌对 Pawn（解锁 Bot vs Bot） |
| **22** | `CFLF_LaunchCharacterArcToLocation` | `(ACharacter*, FVector, float, float, bool, bool, FVector&, float&) -> bool` | 闭式抛物线物理求解并关闭空中制动摩擦精准发射（供 `ADoomSmartNavLink` 与 `UGA_Bot_ArcSlam` 复用） |
| **23** | 最小自定义碰撞通道 (`DefaultEngine.ini`) | `Projectile` (Obj/Block), `EnemyWeakspot` (Trace/Ignore), `Pickup` (Obj/Ignore) | 隔离弹道、弱点射线与掉落物碰撞，避免死怪物理核心/掉落物阻挡弹道 |
| **24** | `UGASAudioSubsystem::SetMusicState` / `PlayMusicTrackById` | `(EGASMusicState, float)` / `(FName, EGASMusicState, float)` | 驱动垂直分层配乐状态 (`Explore/Combat/Elite/Victory`) 或跨曲目双轨交叉淡变 |
| **25** | `UGASAudioSubsystem::SetMusicMuffled` / `PlayAmbienceBed` | `(bool, FName)` / `(USoundBase*, float, float)` | 按原因栈 (`WeaponWheel`/`LowHealth`) 开关低通压闷，或驱动 2D 全局雨夜环境底床 |
| **26** | `MSS_AdaptiveMusic` MetaSound 输入契约 | `Wave_Bass/Drums/Other/Lead` (`WaveAsset`), `BassGain/DrumsGain/OtherGain/LeadGain` (`Float`), `LowPassCutoffHz` (`Float`), `FadeTimeSec` (`Float`) | `UGASAudioSubsystem` 与编辑器 MetaSound 资产间的参数通信规范（见 `GASAudioParamNames`） |
| **27** | `UGASAudioSubsystem::NotifyEncounterWaveStarted` / `NotifyEncounterCleared` | `(int32, int32)` / `()` | 单节点遭遇战配乐调度：普通波次切 `Combat`，最终波自动交叉淡变切 `ClimaxTrackId` (`Track_Combat`) + `Elite`，清场切 `Victory` |
| **28** | CS 风格音频调试控制台指令 (`gas.*`) | `gas.music` / `gas.track` / `gas.muffle` / `gas.ambience` / `gas.sfx` / `gas.audio.stubs` / `gas.audio.status` / `gas.audio.help` | PIE 下按 `~` 一键测试分层切态、跨曲淡变、轮盘压闷、风声音量、材质反馈与缺省 Stub 提示开关 |
| **29** | `UGASFeedbackLibraryData` (`DA_Feedback_Master`) | `(EGASFeedbackEvent × EPhysicalSurface)` 查询表（含 `TitleProperty=RowTitle` 自动生成可读行标题）；Exact 匹配失败后自动回退 `SurfaceType_Default`；空槽位打印 `[FeedbackStub]` | 统一收纳声音变体数组、衰减/并发 Preset 与可选 Niagara VFX；新增 `Concrete/Metal/Water/EnemyArmor` 4 个物理表面 (`DefaultEngine.ini`) |
| **30** | `UGASAudioSubsystem` Stage 2A 玩法与持续循环接口 | `PlaySurfaceFeedback` / `TriggerActorFootstep` / `StartManagedLoop` / `StopManagedLoop` / `UpdateManagedLoopSurface` / `NotifyCombatHit` / `NotifyCombatKill` / `TriggerMusicDuck` | 托管滑铲/滑墙连续循环音防叠音与材质切换；`ADoomBaseCharacter::Tick` 自动距离驱动脚步声（滑铲/腾空自动抑制）；仅对玩家触发 HitMarker/KillConfirm |

---

## 6. 当前开发阶段与下一步待办 (Roadmap)
1. **阶段总结**：
   - 基础环境与 AI 模块全部落地；
   - 武器轮盘系统 Phase 1~2 顺利就绪（`PROJECT_MAP.md` 契约录入完毕、`CFLF_CalculateRadialSector` 纯函数通过 C++ 编译落地）；
   - **现代敌人系统 Step 1~3 全量落地并启用 StateTree 新大脑**：
     - `UEnemyMovesetData` + 3 份现役杂兵招式表（`DA_Moveset_Melee` / `DA_Moveset_Ranged` / `DA_Moveset_Turret`）已创建并装配至 3 类咕噜怪 CDO；
     - `UEnemyCombatDirector`：全场进攻令牌裁判（`UWorldSubsystem`，带视野优先抢占、死怪自动清理与超时防死锁）；
     - `UEnemyCombatSettings`：编辑器 Project Settings 面板配置（`Edit -> Project Settings -> Game -> Enemy Combat Director`）；
     - `CFLF_GetEnemyCombatInfo` 与 `CFLF_PickBestEnemyMove`：C++ 高性能无状态纯函数落地；
     - `ST_Enemy_Arena` 通用大脑（Evaluator + Stagger/Attack/Positioning）与 `AIC_EnemyBase` 双脑开关（`bUseStateTreeBrain = true`）已全量编译保存，可随时进 PIE 压测；
   - **摄像机震屏与屏幕视觉反馈闭环全量就绪**：
     - 四阶震感矩阵（`CS_DashFOV`, `CS_Fire`, `CS_LandImpact`, `CS_Explosion`）配置完成；
     - 屏幕后处理控件 `W_ScreenFeedback`（风线 `MI_UI_SpeedLines` + 受击红光 `MI_UI_DamageVignette`）完成集成与 Tick 衰减；
     - `BPI_playerUI` 三大统一反馈接口（震屏、风线、受击红光）全面打通。
   - **音频系统 Stage 1 & Stage 2A（C++ 与离线管线完成）**：
     - Stage 1 垂直分层自适应配乐（`MSS_AdaptiveMusic`）、风声底床（`MSS_Ambience_Wind`）、`BP_EncounterManager` / `W_WeaponWheel_4Slot` 与 `gas.*` 控制台调试指令已闭环实装；
     - Stage 2A 离线预洗脚本 `Scripts/preprocess_raw_sfx.py` 已输出 21 个 48kHz 16-bit PCM WAV 至 `rawAssets/_processed/`，`UGASFeedbackLibraryData`、材质反馈/受击/击杀/落地/冲刺/霓虹嗡鸣/配乐 Ducking 与 `[FeedbackStub]` 已写入 C++ 并完成编译（`Build.bat GASEditor` 退出码 `0`）；待在 UE 编辑器中运行 `Scripts/setup_audio_stage2a.py` 完成资产导入与 `DA_Feedback_Master` 装配。
   - **场景、AI 立体机动与模块化关卡工具链全部收尾交付 (`LEVEL_TOOLING_STAGE_REPORT.md`)**：
     - `BP_SmartNavLink`（矮障复用 `GA_vault` + 高差抛物线）与 `BP_NavLinkAutoBuilder`（一键扫桥）+ `GA_Bot_EliteArcSlam`（3D 抛物线跳砸）+ 架空管净空防卡死；
     - 8 大整体式 `BP_Mod_*` 战术预制件 + 6 种巷战箱堆 + 世界坐标三平面无拉伸 PBR（`M_Prefab_WorldAligned_Master`）；
     - 通用一键收尾工具 `Scripts/finalize_level_ai_and_waves.py`（清规划框 + 全图扫 `BP_SmartNavLink` + 按高/中/低海拔权重自动生成 3 波遭遇战），已在 `t_起伏坡谷_摆件底盘` 与 `t_回字型1` 跨图干跑验证通过。
2. **下一步施工可选方向 (Next Stage Options)**：
   - **方向 A（战斗推进与爽感）**：利用 `BP_EnergyGate` + `BP_EncounterManager.TargetGates` 串联多区域破门决战 + 补齐受击/击杀音效、Hitstop 与 Boss 原型；
   - **方向 B（武器轮盘 Phase 3~5 与新枪械）**：完成 `W_weaponWheel_v2` 切枪闭环与副武器扩充；
   - **方向 C（`Landscape` Sculpt 户外顺滑峡谷实战图）**：用 `63×63 (2×2)` Landscape Sculpt + `BP_Mod_*` + `finalize_level_ai_and_waves.py` 验证纯户外起伏地形闭环。
