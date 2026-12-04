"""
UE 5.8 创建带高低起伏地形 + 「这里放什么」规划标注 + 预接好雨夜与3波次刷怪的参考关卡
产出资产：/Game/maps/testMap/t_起伏坡谷_摆件底盘

用法：
- 由 Agent 无头构建保存，或直接在 UE5 编辑器内执行；
- 打开地图后按设计标注把 /Game/bps/levelMap/Prefabs/BP_Mod_* 拖到对应橙框里；
- 摆完删掉 Outliner 中的 DesignPins_DeleteAfterBuild 文件夹，选中 BP_NavLinkAutoBuilder 点 AutoScanAndBuildLinks 即可开战！
"""

import math
import os
import sys
import unreal

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
if SCRIPT_DIR not in sys.path:
    sys.path.append(SCRIPT_DIR)

from setup_rooftop1_encounter import build_standard_3wave_texts, configure_encounter_in_world

SANDBOX_MAP_PATH = "/Game/maps/testMap/t_起伏坡谷_摆件底盘"
TERRAIN_FOLDER = "TerrainBase_Auto"
PINS_FOLDER = "DesignPins_DeleteAfterBuild"
KIT_FOLDER = "SandboxKit_Auto"
ENCOUNTER_FOLDER = "SandboxEncounter_Auto"


def _org(act, label: str, folder: str):
    act.set_actor_label(label)
    act.set_folder_path(folder)
    return act


def _spawn_block(
    actor_sub,
    cube_mesh,
    mat,
    label: str,
    folder: str,
    center_xyz,
    size_xyz,
    yaw_deg=0.0,
    pitch_deg=0.0,
    solid=True,
):
    sma = actor_sub.spawn_actor_from_class(
        unreal.StaticMeshActor,
        unreal.Vector(*center_xyz),
        unreal.Rotator(roll=0.0, pitch=float(pitch_deg), yaw=float(yaw_deg)),
    )
    smc = sma.get_editor_property("static_mesh_component")
    smc.set_mobility(unreal.ComponentMobility.STATIC)
    smc.set_static_mesh(cube_mesh)
    if mat:
        smc.set_material(0, mat)
    sma.set_actor_scale3d(unreal.Vector(size_xyz[0] / 100.0, size_xyz[1] / 100.0, size_xyz[2] / 100.0))
    if solid:
        smc.set_collision_profile_name("BlockAll")
        smc.set_collision_enabled(unreal.CollisionEnabled.QUERY_AND_PHYSICS)
    else:
        smc.set_collision_profile_name("NoCollision")
        smc.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
        smc.set_editor_property("generate_overlap_events", False)
        smc.set_cast_shadow(False)
    return _org(sma, label, folder)


def _spawn_ramp(actor_sub, cube_mesh, mat, label, folder, start_xyz, end_xyz, width_cm, thick_cm=42.0):
    sx, sy, sz = start_xyz
    ex, ey, ez = end_xyz
    dx = ex - sx
    dy = ey - sy
    dz = ez - sz
    horiz = math.hypot(dx, dy)
    yaw = math.degrees(math.atan2(dy, dx))
    pitch = math.degrees(math.atan2(dz, horiz))
    slope_len = math.hypot(horiz, dz) + 32.0
    mid_x = (sx + ex) * 0.5
    mid_y = (sy + ey) * 0.5
    mid_z = (sz + ez) * 0.5 - (thick_cm * 0.5) * math.cos(math.radians(pitch))
    return _spawn_block(
        actor_sub,
        cube_mesh,
        mat,
        label,
        folder,
        (mid_x, mid_y, mid_z),
        (slope_len, width_cm, thick_cm),
        yaw_deg=yaw,
        pitch_deg=pitch,
        solid=True,
    )


def _spawn_pin(actor_sub, cube_mesh, mat_orange, pin_idx: int, title: str, loc_xyz, size_xyz, yaw_deg=0.0):
    # 半透明橙色无碰撞占位脚印框（隐藏于 PIE）
    box = _spawn_block(
        actor_sub,
        cube_mesh,
        mat_orange,
        f"Pin_{pin_idx:02d}_Footprint",
        PINS_FOLDER,
        (loc_xyz[0], loc_xyz[1], loc_xyz[2] + 8.0),
        (size_xyz[0], size_xyz[1], 14.0),
        yaw_deg=yaw_deg,
        solid=False,
    )
    box.set_actor_hidden_in_game(True)

    # Floating design pin label facing -X player start (use ASCII text + keyword Rotator to avoid Pitch=180 flip and tofu glyphs)
    txt_actor = actor_sub.spawn_actor_from_class(
        unreal.TextRenderActor,
        unreal.Vector(loc_xyz[0], loc_xyz[1], loc_xyz[2] + size_xyz[2] + 95.0),
        unreal.Rotator(roll=0.0, pitch=0.0, yaw=180.0),
    )
    tr = txt_actor.get_editor_property("text_render")
    if tr:
        tr.set_editor_property("text", unreal.Text(title))
        tr.set_editor_property("world_size", 48.0)
        tr.set_editor_property("horizontal_alignment", unreal.HorizTextAligment.EHTA_CENTER)
        tr.set_editor_property("vertical_alignment", unreal.VerticalTextAligment.EVRTA_TEXT_CENTER)
        tr.set_editor_property("text_render_color", unreal.Color(r=80, g=245, b=255, a=255))
        tr.set_hidden_in_game(True)
    txt_actor.set_actor_hidden_in_game(True)
    _org(txt_actor, f"Pin_{pin_idx:02d}_Label", PINS_FOLDER)


def _setup_atmosphere(actor_sub):
    # 1. 月光 DirectionalLight
    sun = actor_sub.spawn_actor_from_class(
        unreal.DirectionalLight,
        unreal.Vector(0.0, 0.0, 1200.0),
        unreal.Rotator(roll=0.0, pitch=-42.0, yaw=-35.0),
    )
    lc = sun.get_editor_property("light_component")
    if lc:
        lc.set_editor_property("intensity", 0.55)
        lc.set_editor_property("light_color", unreal.Color(r=148, g=186, b=235, a=255))
    _org(sun, "Atmo_MoonLight", KIT_FOLDER)

    # 2. SkyLight
    sky = actor_sub.spawn_actor_from_class(
        unreal.SkyLight,
        unreal.Vector(0.0, 0.0, 1000.0),
        unreal.Rotator(0.0, 0.0, 0.0),
    )
    sc = sky.get_editor_property("light_component")
    if sc:
        sc.set_editor_property("real_time_capture", False)
        sc.set_editor_property("intensity", 0.35)
        sc.set_editor_property("light_color", unreal.Color(r=90, g=170, b=210, a=255))
    _org(sky, "Atmo_SkyLight", KIT_FOLDER)

    # 3. 轻量化赛博体积雾 (#1E354A)
    fog = actor_sub.spawn_actor_from_class(
        unreal.ExponentialHeightFog,
        unreal.Vector(0.0, 0.0, 200.0),
        unreal.Rotator(0.0, 0.0, 0.0),
    )
    fc = fog.get_editor_property("component")
    if fc:
        fc.set_editor_property("fog_density", 0.025)
        fc.set_editor_property("fog_height_falloff", 0.06)
        fc.set_editor_property("fog_inscattering_luminance", unreal.LinearColor(0.015, 0.038, 0.072, 1.0))
        fc.set_editor_property("enable_volumetric_fog", True)
        fc.set_editor_property("volumetric_fog_distance", 5000.0)
        fc.set_editor_property("volumetric_fog_extinction_scale", 1.8)
    _org(fog, "Atmo_HeightFog", KIT_FOLDER)

    # 4. 锁定曝光 PostProcessVolume
    ppv = actor_sub.spawn_actor_from_class(
        unreal.PostProcessVolume,
        unreal.Vector(0.0, 0.0, 200.0),
        unreal.Rotator(0.0, 0.0, 0.0),
    )
    ppv.set_editor_property("unbound", True)
    settings = ppv.get_editor_property("settings")
    settings.set_editor_property("override_auto_exposure_min_brightness", True)
    settings.set_editor_property("auto_exposure_min_brightness", 0.0)
    settings.set_editor_property("override_auto_exposure_max_brightness", True)
    settings.set_editor_property("auto_exposure_max_brightness", 0.0)
    ppv.set_editor_property("settings", settings)
    _org(ppv, "Atmo_PostProcess", KIT_FOLDER)

    # 5. 4 根地标霓虹灯条（冷青/品红/暖橙/毒绿引导）
    neon_bp = unreal.load_asset("/Game/bps/levelMap/BP_NeonLightStrip")
    if neon_bp:
        neon_cls = neon_bp.generated_class()
        neon_defs = [
            ("Neon_WestRidge",   (-1420.0,    0.0, 320.0), 90.0,  unreal.NeonColorPreset.CYBER_CYAN,    560.0),
            ("Neon_NorthMid",    (  420.0, -950.0, 340.0),  0.0,  unreal.NeonColorPreset.NEON_AMBER,    480.0),
            ("Neon_SouthMid",    (  420.0,  950.0, 400.0),  0.0,  unreal.NeonColorPreset.HOT_MAGENTA,   480.0),
            ("Neon_EastCliff",   ( 1120.0,    0.0, 580.0), 90.0,  unreal.NeonColorPreset.TOXIC_GREEN,   620.0),
        ]
        for lbl, loc, yaw, preset, length_cm in neon_defs:
            n = actor_sub.spawn_actor_from_class(neon_cls, unreal.Vector(*loc), unreal.Rotator(roll=0.0, pitch=0.0, yaw=float(yaw)))
            n.set_editor_property("color_preset", preset)
            n.set_editor_property("strip_length_cm", length_cm)
            n.set_editor_property("light_intensity", 1450.0)
            n.set_editor_property("cast_light_shadows", False)
            n.set_editor_property("cast_volumetric_shadow", False)
            n.apply_visual_settings()
            _org(n, lbl, KIT_FOLDER)


def run():
    level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

    if unreal.EditorAssetLibrary.does_asset_exist(SANDBOX_MAP_PATH):
        level_sub.load_level(SANDBOX_MAP_PATH)
        for act in list(actor_sub.get_all_level_actors()):
            if act and str(act.get_folder_path()) in (TERRAIN_FOLDER, PINS_FOLDER, KIT_FOLDER, ENCOUNTER_FOLDER):
                actor_sub.destroy_actor(act)
    else:
        level_sub.new_level(SANDBOX_MAP_PATH)

    cube = unreal.load_asset("/Engine/BasicShapes/Cube")
    mat_asphalt = unreal.load_asset("/Game/customMaterials/CleanGround/v5/MI_Ground_RoughAsphalt_v5")
    mat_concrete = unreal.load_asset("/Game/bps/levelMap/Prefabs/Materials/MI_Prefab_CyberConcrete_WA")
    mat_metal = unreal.load_asset("/Game/bps/levelMap/Prefabs/Materials/MI_Prefab_CyberMetal_WA")
    mat_orange = unreal.load_asset("/Game/bps/levelMap/MetricKit/Materials/MI_Kit_Orange_Dash350")

    # =========================================================================
    # 1. 多级起伏坡谷地形骨架 (TerrainBase_Auto, 44m x 38m)
    # =========================================================================
    # 1a. 西侧高台出生脊 (X: -2200..-1400, Z_top = 160)
    _spawn_block(actor_sub, cube, mat_concrete, "Base_WestRidge_Core", TERRAIN_FOLDER, (-1800.0, 0.0, 35.0), (800.0, 3600.0, 190.0))
    _spawn_block(actor_sub, cube, mat_asphalt,  "Base_WestRidge_Deck", TERRAIN_FOLDER, (-1800.0, 0.0, 145.0), (800.0, 3600.0, 30.0))

    # 双侧宽幅滑铲下坡斜道 (160cm -> 0cm, ~16°)，正中留直降陡坎可跃下中央排水槽
    _spawn_ramp(actor_sub, cube, mat_asphalt, "Ramp_EntryDown_N", TERRAIN_FOLDER, (-1400.0, -900.0, 160.0), (-850.0, -900.0, 0.0), 1300.0)
    _spawn_ramp(actor_sub, cube, mat_asphalt, "Ramp_EntryDown_S", TERRAIN_FOLDER, (-1400.0,  900.0, 160.0), (-850.0,  900.0, 0.0), 1300.0)

    # 1b. 中央下沉盆地 (Z_top = 0) + 中轴 -40cm 排水暗沟（两侧刚好形成 40cm 直接迈步台阶）
    _spawn_block(actor_sub, cube, mat_asphalt,  "Basin_Floor_North",   TERRAIN_FOLDER, (-150.0, -1010.0, -25.0), (2500.0, 1580.0, 50.0))
    _spawn_block(actor_sub, cube, mat_asphalt,  "Basin_Floor_South",   TERRAIN_FOLDER, (-150.0,   955.0, -25.0), (2500.0, 1690.0, 50.0))
    _spawn_block(actor_sub, cube, mat_concrete, "Basin_Trench_Bed",    TERRAIN_FOLDER, (-150.0,   -55.0, -65.0), (2500.0,  330.0, 50.0))

    # 1c. 非对称双中台 + 中央 330cm Dash 断峡
    # 北中台 Z_top = 180
    _spawn_block(actor_sub, cube, mat_concrete, "MidTerrace_N_Core",   TERRAIN_FOLDER, (425.0, -960.0,  75.0), (1050.0, 1480.0, 150.0))
    _spawn_block(actor_sub, cube, mat_asphalt,  "MidTerrace_N_Deck",   TERRAIN_FOLDER, (425.0, -960.0, 165.0), (1050.0, 1480.0,  30.0))
    _spawn_ramp(actor_sub,  cube, mat_asphalt,  "Ramp_BasinToNorth",   TERRAIN_FOLDER, (-550.0, -1380.0, 0.0), (-100.0, -1380.0, 180.0), 360.0)

    # 南中台 Z_top = 240
    _spawn_block(actor_sub, cube, mat_concrete, "MidTerrace_S_Core",   TERRAIN_FOLDER, (425.0,  905.0, 105.0), (1050.0, 1590.0, 210.0))
    _spawn_block(actor_sub, cube, mat_asphalt,  "MidTerrace_S_Deck",   TERRAIN_FOLDER, (425.0,  905.0, 225.0), (1050.0, 1590.0,  30.0))
    _spawn_ramp(actor_sub,  cube, mat_asphalt,  "Ramp_BasinToSouth",   TERRAIN_FOLDER, (-660.0,  1420.0, 0.0), (-100.0,  1420.0, 240.0), 360.0)

    # 中央 330cm 断峡冲刺视觉标尺
    _spawn_block(actor_sub, cube, mat_orange, "Guide_DashChasm_330", TERRAIN_FOLDER, (350.0, -55.0, 205.0), (120.0, 330.0, 8.0), solid=False)

    # 1d. 东侧终局悬崖高台 (X: 1100..2100, Z_top = 420) + 北翼高速上山长坡 (~15°)
    _spawn_block(actor_sub, cube, mat_concrete, "EastCliff_Core",      TERRAIN_FOLDER, (1600.0, 0.0, 190.0), (1000.0, 3600.0, 380.0))
    _spawn_block(actor_sub, cube, mat_asphalt,  "EastCliff_Deck",      TERRAIN_FOLDER, (1600.0, 0.0, 400.0), (1000.0, 3600.0,  40.0))
    _spawn_ramp(actor_sub,  cube, mat_asphalt,  "Ramp_HighwayToCliff", TERRAIN_FOLDER, (260.0, -1520.0, 180.0), (1120.0, -1520.0, 420.0), 340.0)

    # 1e. 外围防坠金属边栏
    _spawn_block(actor_sub, cube, mat_metal, "Border_West",  TERRAIN_FOLDER, (-2230.0,     0.0, 260.0), (60.0, 3660.0, 200.0))
    _spawn_block(actor_sub, cube, mat_metal, "Border_North", TERRAIN_FOLDER, (   0.0, -1830.0, 280.0), (4460.0,  60.0, 560.0))
    _spawn_block(actor_sub, cube, mat_metal, "Border_South", TERRAIN_FOLDER, (   0.0,  1830.0, 280.0), (4460.0,  60.0, 560.0))
    # 东侧留出 Y = +100..+1100 给外悬停机坪（仅封两侧边缘）
    _spawn_block(actor_sub, cube, mat_metal, "Border_EastN", TERRAIN_FOLDER, (2130.0, -1000.0, 460.0), (60.0, 1600.0, 180.0))
    _spawn_block(actor_sub, cube, mat_metal, "Border_EastS", TERRAIN_FOLDER, (2130.0,  1480.0, 460.0), (60.0,  660.0, 180.0))

    # =========================================================================
    # 2. 8 处「这里放什么」可视化规划标注 (DesignPins_DeleteAfterBuild)
    # =========================================================================
    _spawn_pin(actor_sub, cube, mat_orange, 1, "[1] Place: BP_Mod_SkylightRoom\n(Entry Right CQB + Skylight)", (-880.0,   920.0,   0.0), (650.0, 650.0, 290.0))
    _spawn_pin(actor_sub, cube, mat_orange, 2, "[2] Place: BP_Mod_CollapsedRuin\n(NE Sloped Ruin -> Cliff)", ( 650.0, -1050.0, 180.0), (800.0, 700.0, 300.0))
    _spawn_pin(actor_sub, cube, mat_orange, 3, "[3] Place: BP_Mod_AntiCampSpire\n(Cliff Center Sightbreak Pillar)", (1520.0,  -120.0, 420.0), (420.0, 420.0, 660.0))
    _spawn_pin(actor_sub, cube, mat_orange, 4, "[4] Place: BP_Mod_CantileverPad\n(East Cantilever Helipad / StairSide=-X)", (2600.0,   600.0, 210.0), (1100.0, 900.0, 210.0))
    _spawn_pin(actor_sub, cube, mat_orange, 5, "[5] Place: BP_Mod_CrateCluster\n(Formation: Pyramid_Triangle)", (-520.0,  -880.0,   0.0), (420.0, 340.0, 220.0))
    _spawn_pin(actor_sub, cube, mat_orange, 6, "[6] Place: BP_Mod_CrateCluster\n(Formation: SlideArch_Portal)", (-600.0,   -55.0, -40.0), (360.0, 240.0, 230.0))
    _spawn_pin(actor_sub, cube, mat_orange, 7, "[7] Place: BP_Mod_CrateCluster\n(Formation: PeekGap_Slit)", ( 380.0,   980.0, 240.0), (420.0, 340.0, 220.0))
    _spawn_pin(actor_sub, cube, mat_orange, 8, "[8] Place: BP_Mod_LCover90 (x2)\n(330cm Chasm Landing Cover)", ( 350.0,  -420.0, 180.0), (240.0, 200.0, 120.0))
    _spawn_pin(actor_sub, cube, mat_orange, 9, "[8b] Place: BP_Mod_LCover90\n(South Chasm Corner Cover)",       ( 350.0,   340.0, 240.0), (240.0, 200.0, 120.0))

    # =========================================================================
    # 3. 完整可玩基础设施：PlayerStart / 跳板 / NavMesh / Telemetry / AutoBuilder / 3波刷怪
    # =========================================================================
    ps = actor_sub.spawn_actor_from_class(unreal.PlayerStart, unreal.Vector(-1900.0, 0.0, 255.0), unreal.Rotator(0.0, 0.0, 0.0))
    _org(ps, "PlayerStart_WestRidge", KIT_FOLDER)

    jp_bp = unreal.load_asset("/Game/bps/levelMap/BP_JumpPad")
    if jp_bp:
        jp = actor_sub.spawn_actor_from_class(jp_bp.generated_class(), unreal.Vector(920.0, 1380.0, 242.0), unreal.Rotator(0.0, 0.0, 0.0))
        _org(jp, "BP_JumpPad_SouthToCliff", KIT_FOLDER)

    nav_vol = actor_sub.spawn_actor_from_class(unreal.NavMeshBoundsVolume, unreal.Vector(150.0, 0.0, 200.0), unreal.Rotator(0.0, 0.0, 0.0))
    nav_vol.set_actor_scale3d(unreal.Vector(32.0, 24.0, 14.0))
    _org(nav_vol, "NavMeshBounds_Valley", KIT_FOLDER)
    nv_orig, nv_ext = nav_vol.get_actor_bounds(False)
    unreal.log(f"[TerracedSandbox] NavMeshBounds orig={nv_orig} ext={nv_ext}")

    tel_bp = unreal.load_asset("/Game/bps/levelMap/BP_PlaytestTelemetry")
    if tel_bp:
        tel = actor_sub.spawn_actor_from_class(tel_bp.generated_class(), unreal.Vector(-1900.0, -400.0, 180.0), unreal.Rotator(0.0, 0.0, 0.0))
        _org(tel, "BP_PlaytestTelemetry", KIT_FOLDER)

    builder_bp = unreal.load_asset("/Game/bps/levelMap/BP_NavLinkAutoBuilder")
    if builder_bp:
        bld = actor_sub.spawn_actor_from_class(builder_bp.generated_class(), unreal.Vector(100.0, 0.0, 200.0), unreal.Rotator(0.0, 0.0, 0.0))
        bld.set_editor_property("scan_extent", unreal.Vector(2800.0, 2200.0, 900.0))
        bld.set_editor_property("max_climb_height_cm", 360.0)
        _org(bld, "BP_NavLinkAutoBuilder_Valley", KIT_FOLDER)

    _setup_atmosphere(actor_sub)

    # 预接好 9 个刷怪点 + 3 波次 22 怪（摆完建筑直接能打！）
    valley_spawns = [
        ("SP0_Basin_N",       (-480.0,  -620.0,  95.0),  170.0),
        ("SP1_Basin_S",       (-480.0,   520.0,  95.0), -170.0),
        ("SP2_Basin_East",    (-180.0,   -55.0,  55.0),  180.0),
        ("SP3_NorthMid_W",    ( 150.0,  -720.0, 275.0),  170.0),
        ("SP4_NorthMid_E",    ( 760.0,  -900.0, 275.0),  150.0),
        ("SP5_SouthMid_E",    ( 760.0,  1120.0, 335.0), -150.0),
        ("SP6_Cliff_N",       (1480.0,  -850.0, 515.0),  165.0),
        ("SP7_Cliff_Center",  (1720.0,   150.0, 515.0),  180.0),
        ("SP8_Cliff_South",   (1560.0,  1050.0, 515.0), -155.0),
    ]
    configure_encounter_in_world(
        actor_sub=actor_sub,
        spawn_defs=valley_spawns,
        mgr_loc=(50.0, 0.0, 200.0),
        trigger_extent=(1300.0, 1750.0, 600.0),
        wave_texts=build_standard_3wave_texts(),
        folder_name=ENCOUNTER_FOLDER,
        remove_static_bots=False,
    )

    saved = level_sub.save_current_level()
    unreal.log(f"[TerracedSandbox] 已生成并保存参考地形关卡: {SANDBOX_MAP_PATH} -> {saved}")


if __name__ == "__main__":
    run()
