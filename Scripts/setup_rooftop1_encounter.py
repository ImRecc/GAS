"""
UE 5.8 为 /Game/maps/testMap/t_回字型1 部署《硬核亨利 / No Mercy》3 波次 22 怪天台决战剧本 (setup_rooftop1_encounter.py)

用法：
1. 在已打开 t_回字型1 的 UE5 编辑器中执行：Tools -> Execute Python Script -> 选择本脚本；
2. 环境变量 DRY_RUN_NO_SAVE=1 时仅做无头只读验证、不保存关卡。
"""

import os
import unreal

MAP_PATH = "/Game/maps/testMap/t_回字型1"
FOLDER_NAME = "RooftopEncounter_Auto"
ENCOUNTER_TAG = "RooftopEncounter_Auto"

REMOVE_OLD_STATIC_BOTS = True

BP_MELEE  = "/Game/bps/BP_enemy_Grunt_Melee"
BP_RANGED = "/Game/bps/BP_enemy_Grunt_Ranged"
BP_TURRET = "/Game/bps/BP_enemy_Grunt_Turret"
BP_ELITE  = "/Game/bps/BP_Bot_Elite_Vanguard"


def build_standard_3wave_texts():
    """返回 3 个波次的结构化配置: [(threshold, [(bp_asset_path, count, [spawn_indices]), ...]), ...]"""
    return [
        (2, [
            (BP_MELEE,  4, [0, 1, 2, 3]),
            (BP_RANGED, 2, [0, 2]),
        ]),
        (2, [
            (BP_TURRET, 2, [4, 5]),
            (BP_MELEE,  3, [1, 3, 6]),
            (BP_RANGED, 2, [0, 6]),
        ]),
        (0, [
            (BP_ELITE,  2, [7, 8]),
            (BP_TURRET, 1, [5]),
            (BP_MELEE,  4, [0, 1, 2, 3]),
            (BP_RANGED, 2, [0, 6]),
        ]),
    ]


def _tag_actor(act, label: str, folder: str):
    act.set_actor_label(label)
    act.set_folder_path(folder)
    tags = list(act.tags)
    if ENCOUNTER_TAG not in tags:
        tags.append(ENCOUNTER_TAG)
        act.tags = tags
    return act


def configure_encounter_in_world(
    actor_sub,
    spawn_defs,
    mgr_loc,
    trigger_extent,
    wave_texts,
    folder_name=FOLDER_NAME,
    remove_static_bots=False,
    extra_cleanup_folders=(),
):
    cleanup_folders = set(extra_cleanup_folders) | {folder_name}
    # 清理旧的同标签/同目录 Actor（幂等重跑）
    for act in list(actor_sub.get_all_level_actors()):
        if not act:
            continue
        lbl = act.get_actor_label()
        fld = str(act.get_folder_path())
        if act.actor_has_tag(ENCOUNTER_TAG) or fld in cleanup_folders:
            actor_sub.destroy_actor(act)
        elif remove_static_bots and lbl in (
            "BP_Bot_Elite_Vanguard",
            "BP_enemy_Grunt_Turret",
            "BP_enemy_Grunt_Melee1",
            "BP_enemy_Grunt_Melee_C_0",
            "BP_enemy_Grunt_Melee_C_1",
        ):
            actor_sub.destroy_actor(act)

    # 1. 生成刷怪点 TargetPoint
    spawn_points = []
    for label, loc, yaw in spawn_defs:
        sp = actor_sub.spawn_actor_from_class(
            unreal.TargetPoint,
            unreal.Vector(*loc),
            unreal.Rotator(roll=0.0, pitch=0.0, yaw=float(yaw)),
        )
        _tag_actor(sp, label, folder_name)
        spawn_points.append(sp)

    # 2. 生成 BP_EncounterManager 并写入 TriggerBox、SpawnPoints、Waves
    em_bp = unreal.load_asset("/Game/bps/levelMap/BP_EncounterManager")
    if not em_bp:
        raise RuntimeError("未找到 /Game/bps/levelMap/BP_EncounterManager")

    mgr = actor_sub.spawn_actor_from_class(
        em_bp.generated_class(),
        unreal.Vector(*mgr_loc),
        unreal.Rotator(0.0, 0.0, 0.0),
    )
    _tag_actor(mgr, "BP_EncounterManager_3Wave", folder_name)

    tbox = mgr.get_editor_property("TriggerBox")
    if tbox:
        tbox.set_box_extent(unreal.Vector(*trigger_extent), update_overlaps=True)

    mgr.set_editor_property("SpawnPoints", spawn_points)

    # 预加载敌人蓝图生成类，直接通过结构体属性写入，确保 100% 序列化成功
    cls_cache = {}
    for _, groups in wave_texts:
        for bp_path, _, _ in groups:
            if bp_path not in cls_cache:
                bp_asset = unreal.load_asset(bp_path)
                if not bp_asset:
                    raise RuntimeError(f"未找到敌人蓝图资产: {bp_path}")
                cls_cache[bp_path] = bp_asset.generated_class()

    waves = mgr.get_editor_property("Waves")
    waves.resize(len(wave_texts))
    for idx, (threshold, groups) in enumerate(wave_texts):
        w_struct = waves[idx]
        sg = w_struct.get_editor_property("SpawnGroups_9_F2454AE948D5F929E981968204AB9483")
        sg.resize(len(groups))
        for g_idx, (bp_path, count, indices) in enumerate(groups):
            g_struct = sg[g_idx]
            g_struct.set_editor_property("EnemyClass_5_F90E5CB04BDC64AEBC16FB9B3FF72439", cls_cache[bp_path])
            g_struct.set_editor_property("Count_7_B328096349AB7F315E94CCAFB4DFA4FC", int(count))
            g_struct.set_editor_property("SpawnPointIndices_11_3541A5E84A8910D7BBC106B6D76C4D00", [int(i) for i in indices])
            sg[g_idx] = g_struct
        w_struct.set_editor_property("SpawnGroups_9_F2454AE948D5F929E981968204AB9483", sg)
        w_struct.set_editor_property("NextWaveAliveThreshold_7_B5E2BFB94BED54839D2612B988F81743", int(threshold))
        waves[idx] = w_struct
    mgr.set_editor_property("Waves", waves)

    return mgr, spawn_points


def run():
    editor_sub = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

    world = editor_sub.get_editor_world()
    if not world or "t_回字型1" not in world.get_name():
        unreal.log(f"[RooftopEncounter] 加载关卡: {MAP_PATH}")
        level_sub.load_level(MAP_PATH)

    spawn_defs = [
        ("SP0_Courtyard_SE",      ( 700.0,   620.0,  95.0),  160.0),
        ("SP1_EastRing",          (1050.0,  -150.0,  95.0),  180.0),
        ("SP2_NorthAlley",        (-120.0,  -980.0,  95.0),   90.0),
        ("SP3_WestFlank",         (-720.0,  -450.0,  95.0),   30.0),
        ("SP4_HelipadStairPerch", ( 660.0,  1455.0, 305.0), -110.0),
        ("SP5_RuinRoof_NE",       ( 660.0, -1040.0, 460.0),  135.0),
        ("SP6_TowerMid_NW",       (-580.0,  -820.0, 460.0),   45.0),
        ("SP7_HelipadDrop_Main",  ( 810.0,  2050.0, 300.0), -100.0),
        ("SP8_HelipadDrop_Wing",  ( 600.0,  2200.0, 300.0),  -85.0),
    ]

    mgr, sps = configure_encounter_in_world(
        actor_sub=actor_sub,
        spawn_defs=spawn_defs,
        mgr_loc=(250.0, 150.0, 200.0),
        trigger_extent=(950.0, 1100.0, 450.0),
        wave_texts=build_standard_3wave_texts(),
        folder_name=FOLDER_NAME,
        remove_static_bots=REMOVE_OLD_STATIC_BOTS,
    )

    out_waves = mgr.get_editor_property("Waves")
    out_sps = mgr.get_editor_property("SpawnPoints")
    unreal.log(f"[RooftopEncounter] 已配置 {len(out_sps)} 个刷怪点，{len(out_waves)} 个波次 (共 22 怪)。")
    for idx, w in enumerate(out_waves):
        unreal.log(f"[RooftopEncounter] Wave[{idx}] = {w.export_text()}")

    if os.environ.get("DRY_RUN_NO_SAVE") == "1":
        unreal.log("[RooftopEncounter] DRY_RUN_NO_SAVE=1，跳过保存关卡。")
        return

    try:
        saved = level_sub.save_current_level()
        unreal.log(f"[RooftopEncounter] 保存 t_回字型1 -> {saved}")
    except Exception as exc:
        unreal.log_warning(f"[RooftopEncounter] 自动保存跳过（请在编辑器内按 Ctrl+S 保存）: {exc}")


if __name__ == "__main__":
    run()
