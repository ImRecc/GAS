"""
一键修复 t_回字型1 卡头管道高度，并扫描铺设全图高低差智能跳跃桥 (BP_SmartNavLink)
既可在运行中的 UE5 编辑器内执行 (Tools -> Execute Python Script)，也可无头命令行调用。
"""

import unreal

MAP_PATH = "/Game/maps/testMap/t_回字型1"


def run():
    editor_sub = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

    world = editor_sub.get_editor_world()
    if not world or "t_回字型1" not in world.get_name():
        unreal.log(f"[RooftopNavSetup] 当前关卡非 t_回字型1，尝试加载: {MAP_PATH}")
        level_sub.load_level(MAP_PATH)
        world = editor_sub.get_editor_world()

    if not world:
        raise RuntimeError("无法获取编辑器 World")

    all_actors = actor_sub.get_all_level_actors()

    # 1. 抬高所有底面净空 < 270cm 的架空管道（包含用户标注的 '这个管道...'）
    lifted_count = 0
    for act in all_actors:
        label = act.get_actor_label()
        if ("管道" in label) or label.startswith("Pipe_"):
            origin, extent = act.get_actor_bounds(False)
            bottom_z = origin.z - extent.z
            if bottom_z < 270.0:
                delta_z = 280.0 - bottom_z
                loc = act.get_actor_location()
                act.set_actor_location(unreal.Vector(loc.x, loc.y, loc.z + delta_z), False, False)
                lifted_count += 1
                unreal.log(f"[RooftopNavSetup] 已抬高管道 [{label}] +{delta_z:.1f}cm -> 新底面净空 280.0cm")

    # 2. 查找或生成 BP_NavLinkAutoBuilder 并扫描全图高台边缘与断口
    builder = None
    for act in all_actors:
        if isinstance(act, unreal.DoomNavLinkAutoBuilder):
            builder = act
            break

    if not builder:
        builder_bp = unreal.load_asset("/Game/bps/levelMap/BP_NavLinkAutoBuilder")
        spawn_cls = builder_bp.generated_class() if builder_bp else unreal.DoomNavLinkAutoBuilder
        builder = actor_sub.spawn_actor_from_class(spawn_cls, unreal.Vector(0.0, 0.0, 150.0))
        if builder:
            builder.set_actor_label("BP_NavLinkAutoBuilder_Rooftop")
            unreal.log("[RooftopNavSetup] 已放置 BP_NavLinkAutoBuilder_Rooftop")

    if builder:
        builder.set_editor_property("scan_extent", unreal.Vector(2800.0, 2800.0, 800.0))
        builder.set_editor_property("min_climb_height_cm", 70.0)
        builder.set_editor_property("max_climb_height_cm", 440.0)
        builder.set_editor_property("max_gap_span_cm", 370.0)
        builder.auto_scan_and_build_links()
        links = builder.get_editor_property("generated_links")
        for act in actor_sub.get_all_level_actors():
            if isinstance(act, unreal.DoomSmartNavLink):
                act.set_editor_property("draw_debug_runtime", True)
        unreal.log(f"[RooftopNavSetup] 扫描完成！共生成 {len(links)} 条智能跳跃/翻越桥 (Outliner -> AutoNavLinks)")

    try:
        saved = level_sub.save_current_level()
        unreal.log(f"[RooftopNavSetup] 保存当前关卡 -> {saved}，抬高管道={lifted_count}")
    except Exception as exc:
        unreal.log_warning(f"[RooftopNavSetup] 自动保存关卡跳过（请在编辑器内按 Ctrl+S 保存）: {exc}")


run()
