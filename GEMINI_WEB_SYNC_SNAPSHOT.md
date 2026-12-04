# UE5 GAS 项目全景上下文同步档案 & 下一阶段视听规划书

> **文档用途**：一键发给网页端 Gemini 同步最新工程进度、资产现状、待办总表，并直接对齐下一阶段 **「音效、枪声、枪模、子弹视听、空间声学与动态配乐」** 的完整产品级方案。  
> **基准日期**：2026-12-02｜**引擎版本**：Unreal Engine 5.8 (DX12 / SM6)  
> **硬件与性能红线**：**NVIDIA GTX 1660 Super (6GB)** @ 1080p 60–120 FPS（**全程禁用 Lumen GI/Reflections 与 Virtual Shadow Maps**，使用静态天光捕获 + 轻量化 50m 体积雾 + SSR + ISM 合批 + 音效并发池控制）。

---

## 1. 项目定位、核心尺规与架构铁律

* **核心玩法**：高机动、纯腰射（Hip-fire Only）Doom 风格现代 FPS Demo（移动即生存，鼓励跳扑、滑铲、Dash 与垂直立交攻防）。
* **已验证移动尺规**：`MaxWalkSpeed = 650 cm/s`｜单跳顶点 `~107.8 cm`｜二段跳 `~215 cm`｜Dash 跨度 `~350 cm`（1.4s 串行充能，高速阈值 `>900 cm/s`）｜滑铲通过高度 `130 cm`｜`MaxStepHeight = 45 cm`｜`WalkableFloorAngle = 44.77°`。
* **必须遵守的项目铁律**（详见 [GEMINI.md](file:///d:/UE5/GAS/GEMINI.md)）：
  1. **阵营检查**：统一复用 `FPSAnimFunctionLibrary` 的 `CFLF_isHostileTarget` / `CFLF_getActorFactionName`（`Team.Player` vs `Team.Enemy`，支持 Bot vs Bot）。
  2. **伤害管线**：所有武器/爆炸/技能伤害统一走 `CFLF_ApplyDamageToTarget` → `GE_Damage`（`Data.Damage` SetByCaller 负数扣血）+ 原生 Fallback + 可选 `HitEventTag` 弱点事件派发。
  3. **死亡分发**：`DoomAttributeSet::PostGameplayEffectExecute` 归零直接触发 `ADoomBaseCharacter::OnCharacterDeath`（清理 UI、掉落物花瓣抛洒、波次计数）。
  4. **人机协作分工**：蓝图骨架/Tag门禁/节点连线由开发者在编辑器亲手装配，Agent 负责设计数据流、封装 `CFLF_*` C++ 纯函数与自动化 Python 工具链，提供精确引脚连线指引。

---

## 2. 当前工程资产与功能全量清点（2026-12 截至状态）

### 2.1 角色、GAS、手部动画与现役武器管线
* **角色与 GAS 核心**：`ADoomBaseCharacter` + `UDoomAttributeSet`（`Health`/`MaxHealth`/`JumpCount`/`MaxJumpCount`/`DashCount`/`MaxDashCount`）+ `BP_PlayerCharacter`（Enhanced Input 驱动 Dash / 滑铲 / 蹬墙跳 / `GA_vault` 翻越）。
* **第一人称程序化手臂 2.0**：`ABP_arms`（`ik_hand_gun` 虚拟枪骨 + `hand_r` 独立后坐力）+ C++ 二阶弹簧解算器 `CFLF_SolveHandSwayV2` & `CFLF_SolveRecoilSpringV2`。
* **武器系统现状**：
  * `BPCA_propManager`（装备切换与接口路由）+ `BPCA_weaponBase`（基类）+ `BPCA_gatlingGun` / `BPCA_testWeapon`；
  * 技能与右键机制：`GA_automatical` / `GA_tGatlinShot` / `GA_tSemiAuto` + `GA_WeaponAltMode`（右键变形 FOV 缩放 + `GE_AltModeSlow` + 加特林过载环状蓝爆 `NS_OverchargeBlueSparks`）；
  * 投射物与接口：`BPA_projectileBase`、`BPA_projectile_GruntPlasma`、`BPA_projectile_TurretHeavy`、`BPCA_homingBullet`、`bpca_homingBlastBullet`；反馈接口 `BPI_playerUI`（已通 `IF_playCameraShake` / `IF_TriggerSpeedLines` / `IF_TriggerDamageFlash`）。
* **工程内已导入但尚未完全接入实战的枪模/特效库（现成弹药库！）**：
  * **武器包 `Content/LP_LiteWeapons_JC/`**：含 `SM_SciFi_Weapons_01~05`、`SM_Weapon_01~02` 系列、`SK_Weapons_02_MERGED`、`SM_BulletLite_01/02`（实体弹头模型）、`SM_Knife_01` 与自发光材质 `MI_LiteWepons_Emissive`；
  * **高精科幻手枪 `Content/MagmaSciFiPistol/`**：含 `SK_Pistol` / `SKM_Pistol` / `SM_Pistol`（骨骼网格+2K ARM/Emissive/Normal 贴图）；
  * **武器开火动画蒙太奇**：`Content/customMaterials/weaponAnim_AAMG/` & `weaponAnim_HHG/`；
  * **特效资产**：`Content/MuzzleFlash/MuzzleFlash/Niagara/NS_MuzzleFlash`（枪口火光）与 `Content/MixedVFX/Particles/`（多种弹道 `NS_Projectile_*`、斩击与受击爆点粒子 `NS_*_Hit`）+ C++ `CFLF_SpawnImpactFlash`（命中瞬态无阴影点光源）。

### 2.2 AI 通用大脑与立体机动
* **StateTree + 战斗导演**：`ST_Enemy_Arena` + `UEnemyCombatDirector`（全场进攻令牌、视野抢占、1.2s 低频 EQS 锁）+ 扇形包抄 `EQS_Bot_Flank` / 掩体探头 `EQS_Bot_Cover`。
* **4 大敌方单位**：近战追击 `BP_enemy_Grunt_Melee`、远程游走 `BP_enemy_Grunt_Ranged`、蓄力重炮 `BP_enemy_Grunt_Turret`、4 招变招精英 `BP_Bot_Elite_Vanguard`（`1.35x` 体型 `237.6cm` 高、`300HP`、`DA_Moveset_Elite`）。
* **AI 立体越障与 3D 跳砸**：`ADoomSmartNavLink`（`50–140cm` 矮障直接复用玩家 `GA_vault`，高差/断口走闭式抛物线 `CFLF_LaunchCharacterArcToLocation`）+ `ADoomNavLinkAutoBuilder` 一键全图扫桥 + `GA_Bot_EliteArcSlam`（跨高台 3D 跳砸与半血二段变招上挑）。

### 2.3 场景光影、关卡预制件与自动化工具链
* **雨夜光影氛围**：`DA_RainNight_Profile_V2`（月光 + 静态天光 + `#1E354A` 50m 轻量化体积雾 + EV100 锁曝）+ `BP_NeonLightStrip`（**已预留空 `HumAudio` 声源槽位**）+ `NS_CyberMotes` + `BP_FloorMistSheet` + 95 栋 ISM 远景摩天楼。
* **模块化关卡资产**：8 色 `MetricKit` + 12 变体区域刷子 `BP_TacticalZoneBrush` + **8 大整体式 `BP_Mod_*` 预制件**（`SkylightRoom` / `CollapsedRuin` / `AntiCampSpire` / `CantileverPad` / `LCover90` / `Crate_Step40` / `Crate_Vault110` / `CrateCluster` 6 阵型 + 三平面无拉伸世界材质 `M_Prefab_WorldAligned_Master`）。
* **配套工具脚本**：
  * [bake_selected_prefabs.py](file:///d:/UE5/GAS/Scripts/bake_selected_prefabs.py)：选中任意 `BP_Mod_*` 一键原地拆散为独立 `StaticMeshActor` 单改细节，再运行可一键还原；
  * [finalize_level_ai_and_waves.py](file:///d:/UE5/GAS/Scripts/finalize_level_ai_and_waves.py)：一键清标注 + 扫 `BP_SmartNavLink` + 按高/中/低相对海拔权重（高处出炮台/远程，矮处出近战/精英）自动生成 3 波 22 怪 `BP_EncounterManager`；
  * `BP_PlaytestTelemetry` + `visualize_playtest_issues.py`：0.25s 采样撞墙失速与 Bot 卡死。
* **现役地图**：[t_回字型1](file:///d:/UE5/GAS/Content/maps/testMap/t_回字型1.umap)、[t_起伏坡谷_摆件底盘](file:///d:/UE5/GAS/Content/maps/testMap/t_起伏坡谷_摆件底盘.umap)（均已验证通过）。

### 2.4 视听反馈与音效现状（当前最核心短板）
* **已有视觉震动基础**：4 套 `CameraShake`（`CS_DashFOV` / `CS_Fire` / `CS_LandImpact` / `CS_Explosion`）与 HUD 特效 `W_ScreenFeedback`（风线 `MI_UI_SpeedLines` + 受击红光暗角 `MI_UI_DamageVignette`）。
* **音频几乎为零资产状态**：全工程目前仅有 **2 个** 原始音效（`Content/customMaterials/sounds/sci-fi-weapon-shoot-firing-plasma-ku-03-233817` 与 `wingman`），**无 SoundClass/Submix 分层混音、无 Hitmarker 命中提示音、无 AI 攻击预警音、无脚步/滑铲/冲刺声、无环境音、无动态配乐**；`GAS.uproject` 尚未启用 `Metasound` 插件。

---

## 3. 更新后的全项目待做总表 (Master Roadmap)

| 优先级 | 模块归属 | 任务内容 | 当前状态 | 关联接口 / 核心资产 |
| :---: | :--- | :--- | :---: | :--- |
| — | AI 立体机动 & 3D 跳砸 | `BP_SmartNavLink` + `GA_vault` 复用 + `BP_NavLinkAutoBuilder` + `GA_Bot_EliteArcSlam` | ✅ 已完成 | `DoomSmartNavLink.h`, `GA_Bot_ArcSlam.h` |
| — | 关卡工业化工具链 | 8 大 `BP_Mod_*` + 三平面 PBR + 一键拆散/还原脚本 + 海拔权重自动布波 | ✅ 已完成 | `TacticalPrefabBase.h`, `bake_selected_prefabs.py`, `finalize_level_ai_and_waves.py` |
| **P0** | **视听阶段 1：混音底座** | 启用 `Metasound`（或统一 SoundCue）+ 建 `Submix / SoundClass` 架构（Master/SFX_PlayerWeapon/SFX_Enemy/SFX_Foley/Ambience/Music + Sidechain Ducking 压低环境保枪声穿刺力） | 🔥 **下一步核心** | 需新建 `/Game/Core/Audio/` 体系 |
| **P0** | **视听阶段 2：枪声与命中反馈** | 实装 **3 层叠加枪声**（机械扳机+主体爆响+尾音）+ **Hitmarker 命中嘀声 / 弱点爆头脆响 / 击杀确认重音** + 玩家子弹曳光与受击火花强化 | 🔥 **下一步核心** | `GA_automatical` / `CFLF_ApplyDamageToTarget` (`HitEventTag`) / `NS_MuzzleFlash` |
| **P0** | **视听阶段 3：枪模与手感差异化** | 为 `BPCA_gatlingGun` 加枪管预转/过载循环音与枪口火光；用现成 `MagmaSciFiPistol` 或 `LP_LiteWeapons_JC` 实装 **第 2 把武器**（如左轮手炮/轨道霰弹）并接入 `BPCA_weaponBase` 独立音画参数 | 🔥 **下一步核心** | `MagmaSciFiPistol`, `LP_LiteWeapons_JC`, `BPCA_weaponBase`, `ABP_arms` |
| **P1** | **视听阶段 4：高速机动与敌人声场** | 补全 **脚步/Dash/滑铲连续摩擦音/二段跳/落地重音** + **4 类敌人蓄力/扑击/跳砸声与弹道呼啸（带 3D 衰减 + `SoundConcurrency` 并发上限保护）** | 🟡 紧随推进 | `BP_PlayerCharacter`, `GA_bot_*`, `GA_Bot_EliteArcSlam` |
| **P1** | **视听阶段 5：场景空间声景与动态配乐** | 雨夜环境底噪 + `BP_NeonLightStrip.HumAudio` 电流嗡鸣 + 室内外混响 + **3 态自适应战斗配乐**（探索 → 波次激战 → Elite 登场高潮 → 胜利定音，直连 `BP_EncounterManager`） | 🟡 紧随推进 | `BP_NeonLightStrip`, `BP_JumpPad`, `BP_EncounterManager` |
| **P1** | **武器轮盘与 UI 收尾** | `W_weaponWheel_v2` 轮盘贴图装配 + `bp_playerController` 常驻接入 + 子弹时间切枪联动音效（开轮盘低通滤波 Low-Pass Filter） | 🟡 待接入 | `PROJECT_MAP.md` Phase 3~5 |
| **P2** | **多区关卡串联 & Boss** | 利用 `BP_EnergyGate` 串联 `t_回字型1` / `t_起伏坡谷_摆件底盘` / `Landscape` Sculpt 峡谷为 3~5 分钟完整关卡，加入独立 Boss | ⚪ 后续拓展 | `BP_EnergyGate`, `BP_EncounterManager.TargetGates` |

---

## 4. 一款完整 FPS 游戏所需的“视听与打击感”架构清单（供对齐分工）

针对 Doom 系高机动腰射 FPS，声音和视觉的核心职责不只是“好听”，而是 **打击爽感 + 战场信息降噪 + 360° 防偷袭雷达**：

### 4.1 枪械模型、动画与枪声叠层（Player Weapon Feel）
1. **三层复合枪声结构（SoundCue / MetaSound 标准结构）**：
   * `Layer 1 Mechanical`：高频极短干脆的击锤/枪栓机械声（~30ms，保证全自动高射速不糊）；
   * `Layer 2 Body Punch`：核心火药/等离子炸裂（随机 `Pitch 0.94–1.06` / `Volume 0.92–1.05` 防机关枪“电报机单调感”）；
   * `Layer 3 Tail`：低音量枪声尾韵；
   * **全自动/加特林专属**：起转 `SpinUp` + 持续旋转机械嗡鸣 `Loop`（随射速提升 Pitch）+ 停火棘轮 `SpinDown` + 配合 `NS_OverchargeBlueSparks` 的过载充能释放音效。
2. **现成模型与动画快速差异化**：
   * 立即利用仓库已有的 [MagmaSciFiPistol](file:///d:/UE5/GAS/Content/MagmaSciFiPistol/Mesh/SK_Pistol.uasset)（2K 自发光材质 + 可动击锤，做高伤左轮/爆裂手炮）和 [LP_LiteWeapons_JC](file:///d:/UE5/GAS/Content/LP_LiteWeapons_JC/Models/SM_SciFi_Weapons_01.uasset)（科幻步枪/霰弹），配合 [NS_MuzzleFlash](file:///d:/UE5/GAS/Content/MuzzleFlash/MuzzleFlash/Niagara/NS_MuzzleFlash.uasset) 挂载到枪口 Socket；
   * 每次开火联动 `CFLF_SpawnImpactFlash` 枪口瞬闪 + `CS_Fire` 微震 + `CFLF_SolveRecoilSpringV2` 手臂弹簧后坐 + 抛壳/能量过热材质自发光参数脉冲（Dynamic Material Scalar）。

### 4.2 子弹轨迹、命中确认与“多巴胺击杀反馈”（最关键 ROI 项！）
1. **高对比度弹道可读性**：
   * 玩家子弹高速轻曳光 + 略微带方向偏移（视觉从枪口飞向准星落点，不遮挡视野）；
   * **敌方子弹必须高饱和醒目 + 带声音**：远程等离子球加 `Niagara Ribbon` 尾迹与飞行呼啸 Loop；**擦身而过（Whiz-by / Near-Miss）** 球形 Trigger 播短促破风声，让玩家无需转身也能感知后方被集火。
2. **命中三件套（FPS 爽感灵魂）**：
   * **普通命中音 (Hitmarker Tick)**：每次 `CFLF_ApplyDamageToTarget` 成功扣血触发极短（15–25ms）高辨识度“嗒”声（不受 3D 距离衰减，直走 2D UI Submix）；
   * **弱点/暴击音 (Crit Ding)**：命中 `EnemyWeakspot`（已在 `DefaultEngine.ini` 注册该 Trace 通道！）触发清脆金属叮响 + 更高对比击打粒子；
   * **击杀确认音 (Kill Confirm)**：`OnCharacterDeath` 绑定浑厚低频下潜 + 清脆铃声收尾（参考《APEX》《Doom Eternal》击杀确认），配合 25ms 轻量化局部视觉冲击，能瞬间把整个游戏的打击感拉高一个档次。
3. **材质差异受击反馈**：区分击中**敌人护甲/血肉**（火花+能量溅射+钝击）与击中**赛博沥青/金属建筑**（火星+碎石+`M_Decal_Crack` 弹孔贴花对象池）。

### 4.3 玩家高速机动与状态体征听觉（Movement & Survival Audio）
* **移动音效闭环**：
  * **滑铲 (Slide)**：速度映射音量/Pitch 的地面擦刮 Loop，停滑即时淡出；
  * **冲刺 (Dash)**：爆发气压风声 + **1.4s 充能完成清脆提示音 (`DashReady`)**（不用低头看 UI 就知道能二连 Dash）；
  * **跳跃 / 二段跳 / `GA_vault` 翻越**：轻量气动喷射/抓攀手部摩擦音；
  * **落地重音 (LandImpact)**：与 `BP_PlayerCharacter.EventOnLanded` 速度映射同步，高坠配沉重低频闷响，对应 `CS_LandImpact` 震屏；
  * **生命危急信号**：血量 `< 30%` 时触发轻微 **低通滤波（世界声音变闷）+ 低频心跳声**，吃到 `BPCA_pu_HealthRegen` 恢复瞬间通透。

### 4.4 敌人“听声辨位”预警与并发保护（AI Combat Readability）
在混战中玩家根本看不过来 15 只怪，**必须用提前量声音取代纯视觉瞎猜**：
* `BP_enemy_Grunt_Turret`：红/黄线蓄力阶段播上升高频充能啸叫（让玩家凭声音提前 Dash 躲重炮）；
* `BP_enemy_Grunt_Melee`：0.35s 扑击预警前播凶狠机械嘶吼；
* `BP_Bot_Elite_Vanguard`：触发 `GA_Bot_EliteArcSlam` 跳扑滞空时配喷射推进音 + 砸地重低音冲击波；
* **同屏并发防火墙 (`SoundConcurrency` + Attenuation)**：给杂兵开火与脚步设 `MaxCount = 4~6`（`PreventNew` 或 `StopQuietest`），避免 20 只怪同时刷屏爆音破音；高威胁信号（Turret 蓄力、Elite 跳砸）赋予更高 `Priority`。

### 4.5 赛博雨夜环境音景与空间声学
* **全局背景床 (2D Bed)**：细雨落沥青底噪 + 低频夜风城市底噪（音量压低在 `-18dB ~ -24dB` 左右，绝不掩盖战斗语音）；
* **场景发光点声源**：利用 `BP_NeonLightStrip` 已预留的 **`HumAudio`** 插槽挂载极轻距内衰减电流嗡鸣；`BP_JumpPad` 挂载待机嗡鸣与弹射脉冲音效；`BP_EnergyGate` 挂载力场嗡鸣与解锁消散音效；
* **室内外空间感 (`AudioVolume`)**：在 `BP_Mod_SkylightRoom` 内部预置小型混响对比（可选阶段做）。

### 4.6 动态分层混音与自适应战斗配乐（Submix + Adaptive Music）
1. **混音总线与 Sidechain Ducking**：
   * 建 5 条核心 `SoundClass / Submix`：`Weapon_Player`（最高优先级）> `Feedback_HitKill` > `Enemy_Telegraph` > `Foley_Move` > `Ambience_Music`；
   * 开火与爆炸瞬间自动把 `Ambience_Music` 侧链压低 `2~4 dB` 再快速回弹，确保“音乐越燃、枪声依然炸裂清晰”。
2. **4 状态无缝切轨配乐**：直连 `BP_EncounterManager` 事件：
   * `Explore`（仅脉冲 Synth Bass）→ `Combat_Wave1_2`（加入电子鼓点）→ `Combat_Wave3_Elite`（高能工业金属/Synthwave 主旋律）→ `Arena_Clear`（5s 胜利收尾切回探索）。
3. **UE5 实现载体与免费合规音源**：
   * 在 `GAS.uproject` 开启官方 **`Metasound`** 插件，可将 1 个原始开火采样变成音色千变万化的自适应枪声，且无需额外第三方库；
   * 原型期推荐零成本高速采集源：**Sonniss GDC Free Audio Bundles**（官方年度免费商用包，含大量真实枪械/爆炸/UI）、**Freesound (CC0)**、或配合 **Synth / Reaper / Audacity** 对现有 2 个音频二次切片变调。

---

## 5. 给网页端 Gemini 的接力开场白（可直接全篇粘贴后附一句）

> 「以上是我当前 UE5.8 GAS 高机动 FPS 项目的完整最新同步档案与工具链清点。请基于第 3 节待做表与第 4 节视听设计清单，帮我做两件事：
> 1. 评审第 4 节视听方案的轻重缓急（针对 1660S 和我个人开发效率），指出哪里可以裁剪或合并；
> 2. 拆解出下一阶段 **【视听与枪械手感 Stage 1（混音底座 + 枪声叠层 + 命中/击杀反馈 + 第二把实装枪械）】** 的具体蓝图/C++分工实施蓝图（严格遵守第 1 节人机协作铁律），供我拿回 IDE 让本地 Agent 落地！」
