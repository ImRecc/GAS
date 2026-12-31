# AGENTS.md — GAS 项目精简意图账本与架构红线

> **基线**：UE `5.8.4` | 工程 `d:\UE5\GAS` | 主关卡 `/Game/maps/L_VS01_MombasaOverpass` | 最后校准 `2026-12-30`
> **快速入口**：[控制面总表](DOCS/INDEX.md) · [7 维架构手册](DOCS/REENTRY_MANUAL_7DIM.md) · [零代码换素材与调参手册](DOCS/ASSET_SWAP_AND_TUNING_COOKBOOK.md) · [控制台与观测速查卡](DOCS/CONSOLE_AND_OBSERVABILITY_CHEATSHEET.md)

---

## 一、为什么这样设计（Core Design Intent）

1. **为什么引入 `UCombatEventBusSubsystem`（12 条委托单向总线）？**
   - 避免玩法/AI/属性层与音频、打击感、HUD 形成网状循环依赖。业务层只管 `Broadcast*`，由 `UGASAudioSubsystem`、`UCombatJuiceSubsystem`、`GASHUDWidgets` 按需单向订阅并成对解绑；全库仅 `GASHUDWidgets.cpp` 自身包含 `GASHUDWidgets.h`。
2. **为什么坚持零 MID + `MF_GAS_BotSurfaceCPD_Opaque` 保持 Opaque？**
   - 运行时创建动态材质实例（MID）会破坏合批与内存稳定，常态 Bot 材质切为 `Masked` 会直接打掉 GPU Early-Z 裁剪。因此全库保持 `CreateDynamicMaterialInstance` **0 处**，14 个 Paragon Bot 常态材质统一走 Opaque + CPD；仅在死亡瞬间切换独立的 `M_GAS_CyberDissolve_Masked` 做溶解。
3. **为什么 `ST_Enemy_Arena` 的 `Root` 状态必须严格 0 Task？**
   - 规避 UE 5.8 已知缺陷 `UE-384337`。所有状态行为只下沉到 3 个子状态（`State: Staggered` / `state:Attack` / `state:Positioning`），全局态势由 `STE_EnemyCombatContext_C_0` 采集。
4. **为什么死亡清场严格按 1→7 原子顺序，软重生统一走 `CFLF_SoftRespawnPlayer`？**
   - 防止已死单位在死亡帧继续激活 GA 或被后续受击事件覆写长溶解；软重生不销毁 `UWorld`，因此必须显式清理跨重生残态（`bIsDead`、`State.Dead`、`ClearAllMusicMuffles()`、`ClearThreatPriorityDuck()`、`ResetTransientPlayerFeedback()`、`StopAllManagedLoopsForActor`）。
5. **为什么把 27 项资产引用与 AI 战术拆到 `UGASCoreAssetSettings` / `UBotTacticalProfile` / `DA_Feedback_Master`？**
   - 消除源码对 `/Game/...` 路径和 `"DA_Moveset_Turret"` / `"DA_Moveset_Sniper"` 兵种名的硬编码，使策划与美术能零代码热换素材与安全调参。

---

## 二、不可侵犯的架构红线（Hard Guardrails）

- **单向依赖红线**：严禁在玩法/AI/属性/子系统代码中 `#include "GASHUDWidgets.h"` 或直接操控 UI；跨系统通知一律走 `UCombatEventBusSubsystem`。
- **零 MID 与 Early-Z 红线**：严禁在运行时调用 `CreateDynamicMaterialInstance`；严禁将 `MF_GAS_BotSurfaceCPD_Opaque` 或常规存活 Bot 材质改为 `Masked`。
- **UE 5.8 StateTree 红线**：严禁在 `ST_Enemy_Arena` 的 `Root` 节点挂任何 Task（`UE-384337`）。
- **原子清场与防泄漏红线**：
  - 严禁打乱 `DoomAttributeSet.cpp:47-116` 的 1→7 死亡清场顺序（`OnCharacterDeath` 启动溶解必须早于 `EventBus->BroadcastActorDied`）。
  - 严禁在弱指针轮询回调（如 `ADoomSmartNavLink::TickVaultMonitor`）中用 `WeakPtr.IsValid()` 门控 `ClearTimer`（会导致 Actor 销毁后定时器永久泄漏）。
  - 任何 GA 的 `EndAbility`（参考 `GA_GrappleDash.cpp:390`）必须幂等清理全部 Timer、AbilityTask、ManagedLoop 与外部子系统占用态。
- **资产与音频合规红线**：
  - 新增 C++ 资产引用必须收口到 `UGASCoreAssetSettings`（禁止新增裸 `LoadObject("/Game/...")`）；音频子系统禁止对软引用 MetaSound 调用 `DuplicateObject`。
  - 3D 音效 WAV 须为单声道；Sonniss 等商用音频库严禁混入 AI 生成音频或用于 AI 训练。
  - 骨骼插槽须写在 `USkeleton` 资产上；移动/重命名/替换资产后必须执行 `Fix Up Redirectors` 并验证 Cook 清单。

---

## 三、已审计待收尾技术债（2026-12-30 基线）

1. **打包 Cook 漏资产风险**：`Config/*.ini` 中 `DirectoriesToAlwaysCook` 当前为 **0 命中**，打包前须补齐软引用目录或 PrimaryAssetLabel。
2. **残留重定向器**：`/Game` 下仍有 **`35` 个 `UObjectRedirector`** 待统一 `Fix Up Redirectors`（及源码中 `12` 处历史裸 `LoadObject`/`LoadClass` 待逐步迁入 `UGASCoreAssetSettings`）。
3. **动态 NavMesh 冷却开销**：`ADoomSmartNavLink::TriggerOccupancyCooldown` / `EndOccupancyCooldown` 仍调用 `Comp->SetEnabled(false/true)`，在 `RecastNavMesh-Default` 为 `Dynamic` 模式下需留意重建开销。
4. **预留通道与单点只读查询**：`OnBotTacticalEvent` 当前 `0` 监听；`CombatJuiceSubsystem.cpp:308` 保留 1 处对 `UGASAudioSubsystem::IsMusicMuffled()` 的只读查询（不得扩展为反写）；`DA_Feedback_Master` 仅余 `idx=26` `WeaponReload` 1 条 `[STUB]`。
