"""
UE 5.8 选中模块化预制件 (BP_Mod_*) 一键拆散精修 / 一键还原脚本 (bake_selected_prefabs.py)

用途：
解决 ATacticalPrefabBase (BP_Mod_*) 默认作为一个整体 Actor 合批拖拽后，设计师想单独移动/删除/换材质某一块墙板、箱子或斜坡的需求。

用法（直接在 UE5 编辑器内零重启执行）：
1. 在视口或 Outliner 选中 1 个或多个 BP_Mod_*；
2. 菜单 Tools -> Execute Python Script... -> 选择本脚本；
   - 若选中的是未拆散的 BP_Mod_*：自动将其所有 ISM 实例原地拆散为独立 StaticMeshActor，放入 Baked_<名称>/ 文件夹并全选供直接精修，原 BP_Mod_* 自动隐藏禁碰撞放入 _SourcePrefab_Backup 子目录备份（支持 Ctrl+Z 撤销）；
   - 若选中的是已拆散的备份源 BP_Mod_*（带 PrefabBakedSource 标签）：自动销毁拆出来的碎块并还原为活体整体式 BP_Mod_*！

无头验证模式：
设置环境变量 DRY_RUN_NO_SAVE=1 与 DRY_RUN_TEST_LABEL=BP_Mod_SkylightRoom 运行，仅做拆散+还原往返验证，绝不写盘。
"""

import os
import unreal

BAKED_SOURCE_TAG = "PrefabBakedSource"
BAKED_FROM_PREFIX = "BakedFrom_"
ORIG_FOLDER_PREFIX = "OrigFolder_"


def _short_slot_name(ism_name: str) -> str:
    if ism_name.startswith("ISM_"):
        return ism_name[4:]
    return ism_name


def _get_orig_folder_from_tags(tags) -> str:
    for t in tags:
        s = str(t)
        if s.startswith(ORIG_FOLDER_PREFIX):
            val = s[len(ORIG_FOLDER_PREFIX):]
            return "" if val == "__NONE__" else val
    return ""


def _set_tags_clean(act, add_tags=(), remove_tags=(), remove_prefixes=()):
    kept = []
    seen = set()
    for t in list(act.tags):
        s = str(t)
        if s in remove_tags or any(s.startswith(p) for p in remove_prefixes):
            continue
        if s not in seen:
            kept.append(s)
            seen.add(s)
    for t in add_tags:
        if t not in seen:
            kept.append(t)
            seen.add(t)
    act.tags = kept


def bake_single_prefab(actor_sub, prefab) -> list:
    prefab_label = prefab.get_actor_label()
    prefab_name = prefab.get_name()
    link_tag = f"{BAKED_FROM_PREFIX}{prefab_name}"
    orig_folder = str(prefab.get_folder_path())
    if orig_folder in ("None", ""):
        orig_folder = ""
    orig_tag = f"{ORIG_FOLDER_PREFIX}{orig_folder if orig_folder else '__NONE__'}"

    baked_folder = f"Baked_{prefab_label}"
    backup_folder = f"{baked_folder}/_SourcePrefab_Backup"

    spawned = []
    ism_comps = prefab.get_components_by_class(unreal.InstancedStaticMeshComponent)
    for ism in ism_comps:
        if not ism:
            continue
        cnt = ism.get_instance_count()
        if cnt <= 0:
            continue

        mesh = ism.get_editor_property("static_mesh")
        if not mesh:
            continue

        mat = ism.get_material(0) if ism.get_num_materials() > 0 else None
        col_profile = ism.get_collision_profile_name()
        col_enabled = ism.get_collision_enabled()
        cast_shadow = bool(ism.get_editor_property("cast_shadow"))
        can_nav = bool(ism.get_editor_property("can_ever_affect_navigation"))
        slot_short = _short_slot_name(ism.get_name())
        is_solid = col_enabled != unreal.CollisionEnabled.NO_COLLISION

        for idx in range(cnt):
            xf = ism.get_instance_transform(idx, world_space=True)
            loc = xf.translation
            rot = xf.rotation.rotator()
            scl = xf.scale3d

            sma = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, loc, rot)
            if not sma:
                continue
            sma.set_actor_scale3d(scl)

            smc = sma.get_editor_property("static_mesh_component")
            smc.set_mobility(unreal.ComponentMobility.STATIC)
            smc.set_static_mesh(mesh)
            if mat:
                smc.set_material(0, mat)

            smc.set_collision_profile_name(col_profile)
            smc.set_collision_enabled(col_enabled)
            smc.set_cast_shadow(cast_shadow)
            smc.set_editor_property("can_ever_affect_navigation", can_nav)
            if not is_solid:
                smc.set_editor_property("generate_overlap_events", False)

            sma.set_actor_label(f"{prefab_label}_{slot_short}_{idx:02d}")
            sma.set_folder_path(baked_folder)
            sma.tags = [link_tag]
            spawned.append(sma)

    # 隐藏并禁用原整体预制件碰撞（保留备份，随时可一键还原）
    prefab.set_is_temporarily_hidden_in_editor(True)
    prefab.set_actor_hidden_in_game(True)
    prefab.set_actor_enable_collision(False)
    prefab.set_folder_path(backup_folder)
    _set_tags_clean(
        prefab,
        add_tags=(BAKED_SOURCE_TAG, orig_tag),
        remove_prefixes=(ORIG_FOLDER_PREFIX,),
    )

    unreal.log(
        f"[BakePrefab] 已将 [{prefab_label}] 拆散为 {len(spawned)} 个独立 StaticMeshActor -> 文件夹 '{baked_folder}' (原体已备份至 '{backup_folder}')"
    )
    return spawned


def restore_single_prefab(actor_sub, prefab) -> int:
    prefab_label = prefab.get_actor_label()
    prefab_name = prefab.get_name()
    link_tag = f"{BAKED_FROM_PREFIX}{prefab_name}"
    orig_folder = _get_orig_folder_from_tags(prefab.tags)

    destroyed = 0
    for act in list(actor_sub.get_all_level_actors()):
        if act and act.actor_has_tag(link_tag):
            actor_sub.destroy_actor(act)
            destroyed += 1

    prefab.set_is_temporarily_hidden_in_editor(False)
    prefab.set_actor_hidden_in_game(False)
    prefab.set_actor_enable_collision(True)
    prefab.set_folder_path(orig_folder if orig_folder else "")
    _set_tags_clean(
        prefab,
        remove_tags=(BAKED_SOURCE_TAG,),
        remove_prefixes=(ORIG_FOLDER_PREFIX,),
    )
    prefab.rebuild_prefab()

    unreal.log(
        f"[BakePrefab] 已还原活体预制件 [{prefab_label}]（清理 {destroyed} 个拆散散件，总 ISM 实例数={prefab.get_total_instance_count()}）"
    )
    return destroyed


def run():
    editor_sub = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

    dry_test_label = os.environ.get("DRY_RUN_TEST_LABEL", "").strip()
    target_map = os.environ.get("TARGET_MAP", "").strip()
    world = editor_sub.get_editor_world()
    if target_map and (not world or target_map.rsplit("/", 1)[-1] not in world.get_name()):
        unreal.log(f"[BakePrefab] 加载目标关卡: {target_map}")
        level_sub.load_level(target_map)
        world = editor_sub.get_editor_world()

    # 无头自测模式：对指定预制件执行 Bake -> 核对散件属性 -> Restore 往返测试
    if dry_test_label:
        target = None
        for act in actor_sub.get_all_level_actors():
            if act and isinstance(act, unreal.TacticalPrefabBase) and act.get_actor_label() == dry_test_label:
                target = act
                break
        if not target:
            raise RuntimeError(f"[BakePrefab] 未找到测试预制件: {dry_test_label}")

        expected_cnt = target.get_total_instance_count()
        unreal.log(f"[BakePrefab] 测试目标 [{dry_test_label}] 预期实例数 = {expected_cnt}")
        spawned = bake_single_prefab(actor_sub, target)
        if len(spawned) != expected_cnt or len(spawned) == 0:
            raise RuntimeError(f"[BakePrefab] 拆散数量不匹配: spawned={len(spawned)}, expected={expected_cnt}")

        for sample in spawned[:3]:
            sl = sample.get_actor_location()
            sc = sample.get_actor_scale3d()
            smc = sample.get_editor_property("static_mesh_component")
            mat = smc.get_material(0)
            unreal.log(
                f"[BakePrefab]   样本散件 {sample.get_actor_label()} | loc=({sl.x:.1f},{sl.y:.1f},{sl.z:.1f}) | scl=({sc.x:.2f},{sc.y:.2f},{sc.z:.2f}) | mat={mat.get_name() if mat else None}"
            )

        destroyed = restore_single_prefab(actor_sub, target)
        if destroyed != expected_cnt:
            raise RuntimeError(f"[BakePrefab] 还原销毁数量不匹配: destroyed={destroyed}, expected={expected_cnt}")

        unreal.log("[BakePrefab] Bake -> Restore 往返测试全部通过（DRY_RUN_NO_SAVE=1，未写入磁盘）。")
        return

    selected = [
        act for act in actor_sub.get_selected_level_actors()
        if act and isinstance(act, unreal.TacticalPrefabBase)
    ]
    if not selected:
        unreal.log_warning("[BakePrefab] 请先在视口或 Outliner 中选中至少一个 BP_Mod_* 预制件再运行本脚本！")
        return

    with unreal.ScopedEditorTransaction("Toggle Bake/Restore Selected Tactical Prefabs"):
        to_select = []
        for prefab in selected:
            if prefab.actor_has_tag(BAKED_SOURCE_TAG):
                restore_single_prefab(actor_sub, prefab)
                to_select.append(prefab)
            else:
                spawned = bake_single_prefab(actor_sub, prefab)
                to_select.extend(spawned if spawned else [prefab])

        if to_select:
            actor_sub.set_selected_level_actors(to_select)


if __name__ == "__main__":
    run()
