"""
UE 5.8 PIE 战斗动线遥测可视化体检脚本 (visualize_playtest_issues.py)

读取 Saved/PlaytestLogs/latest_run.json，在当前关卡 DebugTelemetry_ 文件夹中生成：
- 红色发光标记球：玩家高速失速撞墙点 (StallEvents: >900 -> <350 cm/s)
- 黄色发光标记球：敌方 Bot 连续 3s 位移 <50cm 卡死点 (BotStuckEvents)
所有标记球均为 NoCollision 且 HiddenInGame=True，绝不干扰后续 PIE 压测。

运行方式（UE5 编辑器底部 Output Log 左侧切到 "Python"）：
exec(open(r"D:/UE5/GAS/Scripts/visualize_playtest_issues.py", encoding="utf-8").read())
"""

import json
import os
import unreal


DEBUG_FOLDER = "DebugTelemetry_"
MARKER_MAT_PKG = "/Game/bps/levelMap/MetricKit/Materials"
MARKER_BASE_MAT = f"{MARKER_MAT_PKG}/M_Telemetry_Marker"
MARKER_RED_MI = f"{MARKER_MAT_PKG}/MI_Telemetry_StallRed"
MARKER_YELLOW_MI = f"{MARKER_MAT_PKG}/MI_Telemetry_StuckYellow"


def _ensure_marker_materials():
    mel = unreal.MaterialEditingLibrary
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()

    if unreal.EditorAssetLibrary.does_asset_exist(MARKER_BASE_MAT):
        base_mat = unreal.EditorAssetLibrary.load_asset(MARKER_BASE_MAT)
    else:
        base_mat = asset_tools.create_asset("M_Telemetry_Marker", MARKER_MAT_PKG, unreal.Material, unreal.MaterialFactoryNew())
        base_mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
        base_mat.set_editor_property("two_sided", False)
        col_param = mel.create_material_expression(base_mat, unreal.MaterialExpressionVectorParameter, -260, 0)
        col_param.set_editor_property("parameter_name", "MarkerColor")
        col_param.set_editor_property("default_value", unreal.LinearColor(1.0, 0.1, 0.1, 1.0))

        mul = mel.create_material_expression(base_mat, unreal.MaterialExpressionMultiply, -40, 0)
        c_bright = mel.create_material_expression(base_mat, unreal.MaterialExpressionConstant, -220, 120)
        c_bright.set_editor_property("r", 2.5)
        mel.connect_material_expressions(col_param, "RGB", mul, "A")
        mel.connect_material_expressions(c_bright, "", mul, "B")
        mel.connect_material_property(mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        mel.recompile_material(base_mat)
        unreal.EditorAssetLibrary.save_loaded_asset(base_mat, only_if_is_dirty=False)

    def _get_mi(asset_path, name, color):
        if unreal.EditorAssetLibrary.does_asset_exist(asset_path):
            mi = unreal.EditorAssetLibrary.load_asset(asset_path)
        else:
            mi = asset_tools.create_asset(name, MARKER_MAT_PKG, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mel.set_material_instance_parent(mi, base_mat)
        mel.set_material_instance_vector_parameter_value(mi, "MarkerColor", color)
        mel.update_material_instance(mi)
        unreal.EditorAssetLibrary.save_loaded_asset(mi, only_if_is_dirty=False)
        return mi

    mi_red = _get_mi(MARKER_RED_MI, "MI_Telemetry_StallRed", unreal.LinearColor(1.0, 0.06, 0.06, 1.0))
    mi_yellow = _get_mi(MARKER_YELLOW_MI, "MI_Telemetry_StuckYellow", unreal.LinearColor(1.0, 0.82, 0.05, 1.0))
    return mi_red, mi_yellow


def _clear_old_markers(editor_sub):
    removed = 0
    for actor in list(editor_sub.get_all_level_actors()):
        if not actor:
            continue
        folder = str(actor.get_folder_path())
        label = actor.get_actor_label()
        if folder == DEBUG_FOLDER or label.startswith("DebugTelemetry_"):
            editor_sub.destroy_actor(actor)
            removed += 1
    return removed


def _spawn_marker_sphere(editor_sub, sphere_mesh, material, label, loc_dict, scale_val, text_info, text_color):
    loc = unreal.Vector(float(loc_dict.get("x", 0.0)), float(loc_dict.get("y", 0.0)), float(loc_dict.get("z", 0.0)))
    actor = editor_sub.spawn_actor_from_class(unreal.StaticMeshActor, loc, unreal.Rotator(0.0, 0.0, 0.0))
    actor.set_actor_label(label)
    actor.set_folder_path(DEBUG_FOLDER)
    actor.set_actor_scale3d(unreal.Vector(scale_val, scale_val, scale_val))
    actor.set_actor_enable_collision(False)

    comp = actor.static_mesh_component
    comp.set_static_mesh(sphere_mesh)
    comp.set_material(0, material)
    comp.set_collision_profile_name("NoCollision")
    comp.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    comp.set_editor_property("generate_overlap_events", False)
    comp.set_cast_shadow(False)
    comp.set_hidden_in_game(True)

    # 附加悬浮文字说明（仅编辑器可见）
    txt_actor = editor_sub.spawn_actor_from_class(unreal.TextRenderActor, loc + unreal.Vector(0.0, 0.0, 65.0), unreal.Rotator(0.0, 0.0, 0.0))
    txt_actor.set_actor_label(f"{label}_Text")
    txt_actor.set_folder_path(DEBUG_FOLDER)
    txt_actor.set_actor_enable_collision(False)
    tr = txt_actor.text_render
    tr.set_text(unreal.Text(text_info))
    tr.set_horizontal_alignment(unreal.HorizTextAligment.EHTA_CENTER)
    tr.set_vertical_alignment(unreal.VerticalTextAligment.EVRTA_TEXT_CENTER)
    tr.set_world_size(26.0)
    tr.set_text_render_color(text_color)
    tr.set_hidden_in_game(True)
    tr.set_cast_shadow(False)
    return actor


def run():
    saved_dir = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())
    json_path = os.path.join(saved_dir, "PlaytestLogs", "latest_run.json")

    if not os.path.exists(json_path):
        unreal.log_warning(f"[Telemetry] 未找到遥测日志: {json_path}。请先在关卡中放置 BP_PlaytestTelemetry 并运行一次 PIE 压测。")
        return

    with open(json_path, "r", encoding="utf-8") as f:
        data = json.load(f)

    editor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    removed = _clear_old_markers(editor_sub)

    sphere_mesh = unreal.EditorAssetLibrary.load_asset("/Engine/BasicShapes/Sphere")
    mi_red, mi_yellow = _ensure_marker_materials()

    stalls = data.get("stall_events", [])
    stucks = data.get("bot_stuck_events", [])

    for idx, ev in enumerate(stalls, start=1):
        loc = ev.get("location", {})
        t = ev.get("t", 0.0)
        p_spd = ev.get("prev_speed_2d", 0.0)
        n_spd = ev.get("new_speed_2d", 0.0)
        dash_tag = " [DASH]" if ev.get("was_dashing") else ""
        label = f"DebugTelemetry_Stall_{idx:02d}"
        info = f"STALL #{idx} @{t:.1f}s{dash_tag}\n{p_spd:.0f}->{n_spd:.0f} cm/s"
        _spawn_marker_sphere(editor_sub, sphere_mesh, mi_red, label, loc, 0.75, info, unreal.Color(255, 70, 70, 255))

    for idx, ev in enumerate(stucks, start=1):
        loc = ev.get("location", {})
        t = ev.get("t", 0.0)
        bot_cls = ev.get("bot_class", "Bot").replace("_C", "")
        move_st = ev.get("move_status", "?")
        label = f"DebugTelemetry_BotStuck_{idx:02d}"
        info = f"BOT STUCK #{idx} @{t:.1f}s\n{bot_cls} ({move_st})"
        _spawn_marker_sphere(editor_sub, sphere_mesh, mi_yellow, label, loc, 0.85, info, unreal.Color(255, 220, 40, 255))

    unreal.log(
        f"[Telemetry] 体检报告已加载 ({data.get('map', '?')}, 时长 {data.get('duration_sec', 0):.1f}s, "
        f"峰值速度 {data.get('peak_speed_2d', 0):.0f} cm/s): "
        f"清理旧标记 {removed} 个 | 生成红色撞墙失速球 {len(stalls)} 个 | 黄色 Bot 卡死球 {len(stucks)} 个"
    )


# 注意：直接裸调 run()，不要包裹 if __name__ == "__main__":
run()
