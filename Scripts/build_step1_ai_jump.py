"""
UE 5.8 Step 1 AI 立体机动资产创建与招式表配置脚本
1. /Game/bps/levelMap/BP_SmartNavLink (继承 DoomSmartNavLink，绑定 GA_vault)
2. /Game/bps/levelMap/BP_NavLinkAutoBuilder (继承 DoomNavLinkAutoBuilder，绑定 BP_SmartNavLink)
3. /Game/bps/botAI/EliteAbilities/GA_Bot_EliteArcSlam (继承 GA_Bot_ArcSlam)
4. 升级 DA_Moveset_Elite / DA_Moveset_Melee / DA_Moveset_Ranged 的高低差与抛物线越障配置
"""

import unreal


def ensure_blueprint(pkg_path: str, bp_name: str, parent_class):
    full_path = f"{pkg_path}/{bp_name}"
    if unreal.EditorAssetLibrary.does_asset_exist(full_path):
        bp = unreal.EditorAssetLibrary.load_asset(full_path)
        unreal.log(f"[Step1] 蓝图已存在，刷新配置: {full_path}")
        return bp

    factory = unreal.BlueprintFactory()
    factory.set_editor_property("parent_class", parent_class)
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    bp = asset_tools.create_asset(bp_name, pkg_path, unreal.Blueprint, factory)
    if not bp:
        raise RuntimeError(f"无法创建蓝图: {full_path}")
    unreal.log(f"[Step1] 已创建蓝图: {full_path}")
    return bp


def safe_compile_and_save(asset, label: str) -> bool:
    try:
        if isinstance(asset, unreal.Blueprint):
            unreal.BlueprintEditorLibrary.compile_blueprint(asset)
        saved = unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False)
        unreal.log(f"[Step1] 编译保存 [{label}] -> {saved}")
        return bool(saved)
    except Exception as exc:
        unreal.log_warning(f"[Step1] 保存 [{label}] 失败（可能被编辑器窗口占用）: {exc}")
        return False


def run():
    # 1. 加载玩家的 GA_vault
    vault_bp = unreal.load_asset("/Game/bps/gameplayEffect-Ability/Movements/Vaulting/GA_vault")
    vault_cls = vault_bp.generated_class() if vault_bp else None
    unreal.log(f"[Step1] GA_vault class = {vault_cls}")

    # 2. 创建 BP_SmartNavLink
    bp_link = ensure_blueprint("/Game/bps/levelMap", "BP_SmartNavLink", unreal.DoomSmartNavLink)
    link_cdo = unreal.get_default_object(bp_link.generated_class())
    if vault_cls:
        link_cdo.set_editor_property("vault_ability_class", vault_cls)
    link_cdo.set_editor_property("try_reuse_vault_on_low_obstacles", True)
    link_cdo.set_editor_property("max_vault_height_cm", 140.0)
    link_cdo.set_editor_property("min_arc_clearance_cm", 125.0)
    safe_compile_and_save(bp_link, "BP_SmartNavLink")

    # 3. 创建 BP_NavLinkAutoBuilder
    bp_builder = ensure_blueprint("/Game/bps/levelMap", "BP_NavLinkAutoBuilder", unreal.DoomNavLinkAutoBuilder)
    builder_cdo = unreal.get_default_object(bp_builder.generated_class())
    builder_cdo.set_editor_property("link_class_to_spawn", bp_link.generated_class())
    safe_compile_and_save(bp_builder, "BP_NavLinkAutoBuilder")

    # 4. 创建 GA_Bot_EliteArcSlam
    bp_arc_slam = ensure_blueprint("/Game/bps/botAI/EliteAbilities", "GA_Bot_EliteArcSlam", unreal.GA_Bot_ArcSlam)
    slam_cdo = unreal.get_default_object(bp_arc_slam.generated_class())
    slam_cdo.set_editor_property("windup_seconds", 0.35)
    slam_cdo.set_editor_property("min_arc_clearance_cm", 175.0)
    slam_cdo.set_editor_property("max_launch_speed", 2600.0)
    slam_cdo.set_editor_property("slam_radius", 260.0)
    slam_cdo.set_editor_property("slam_damage", 35.0)
    slam_cdo.set_editor_property("draw_debug", True)
    safe_compile_and_save(bp_arc_slam, "GA_Bot_EliteArcSlam")

    # 5. 更新 DA_Moveset_Elite（跳过当前可能打开锁定的 DA_Moveset_Turret）
    da_elite = unreal.load_asset("/Game/bps/botAI/Movesets/DA_Moveset_Elite")
    if da_elite:
        moves = list(da_elite.get_editor_property("moves"))
        for idx, rule in enumerate(moves):
            tag = rule.get_editor_property("move_tag")
            tag_str = str(tag.get_editor_property("tag_name")) if tag else ""
            if "DashSlam" in tag_str or idx == 0:
                rule.set_editor_property("move_ability_class", bp_arc_slam.generated_class())
                rule.set_editor_property("min_distance", 350.0)
                rule.set_editor_property("max_distance", 1450.0)
                rule.set_editor_property("min_height_diff", -550.0)
                rule.set_editor_property("max_height_diff", 450.0)
                rule.set_editor_property("require_line_of_sight", True)
                rule.set_editor_property("allow_arc_obstacle_bypass", True)
                unreal.log(f"[Step1] 已将 DA_Moveset_Elite[{idx}] ({tag_str}) 升级为 3D 抛物线跨层跳砸")
            elif "Plasma" in tag_str or "Burst" in tag_str:
                rule.set_editor_property("min_height_diff", -480.0)
                rule.set_editor_property("max_height_diff", 480.0)
                rule.set_editor_property("require_line_of_sight", True)
                rule.set_editor_property("allow_arc_obstacle_bypass", False)
            else:
                rule.set_editor_property("min_height_diff", -150.0)
                rule.set_editor_property("max_height_diff", 150.0)
                rule.set_editor_property("require_line_of_sight", False)
            moves[idx] = rule
        da_elite.set_editor_property("moves", moves)
        safe_compile_and_save(da_elite, "DA_Moveset_Elite")

    # 6. 顺带规整近战/远程杂兵招式表高度差门槛（高台打不到时不瞎空挥）
    da_melee = unreal.load_asset("/Game/bps/botAI/Movesets/DA_Moveset_Melee")
    if da_melee:
        moves = list(da_melee.get_editor_property("moves"))
        for idx, rule in enumerate(moves):
            rule.set_editor_property("min_height_diff", -150.0)
            rule.set_editor_property("max_height_diff", 150.0)
            rule.set_editor_property("require_line_of_sight", False)
            moves[idx] = rule
        da_melee.set_editor_property("moves", moves)
        safe_compile_and_save(da_melee, "DA_Moveset_Melee")

    da_ranged = unreal.load_asset("/Game/bps/botAI/Movesets/DA_Moveset_Ranged")
    if da_ranged:
        moves = list(da_ranged.get_editor_property("moves"))
        for idx, rule in enumerate(moves):
            rule.set_editor_property("min_height_diff", -550.0)
            rule.set_editor_property("max_height_diff", 550.0)
            rule.set_editor_property("require_line_of_sight", True)
            rule.set_editor_property("allow_arc_obstacle_bypass", False)
            moves[idx] = rule
        da_ranged.set_editor_property("moves", moves)
        safe_compile_and_save(da_ranged, "DA_Moveset_Ranged")

    unreal.log("[Step1] 全流程脚本执行完毕。")


run()
