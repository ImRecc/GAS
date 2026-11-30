"""
UE 5.8 环形广场雨夜无 Lumen 光影、轻量化体积雾与纯材质雨雾一键部署脚本 (setup_rain_night_atmosphere.py)

运行方式（任选其一）：
1. UE5 编辑器底部 Output Log 左侧下拉框切到 "Python"，粘贴执行：
   exec(open(r"D:/UE5/GAS/Scripts/setup_rain_night_atmosphere.py", encoding="utf-8").read())
2. 或下拉框保留 "Cmd"，直接输入：
   py "D:/UE5/GAS/Scripts/setup_rain_night_atmosphere.py"

特性：
- 轻量化体积雾：EnvAtmo_HeightFog 提亮至 #1E354A 并开启 VolumetricFog (ViewDistance=5000, ExtinctionScale=2.0)。
- 霓虹体积光晕：BP_NeonLightStrip 默认不投射阴影与体积阴影，VolumetricScatteringIntensity=2.5。
- 纯材质贴地流动雾：自动在天桥下方与广场低洼处放置 6 片 BP_FloorMistSheet (700cm x 260cm)。
- 保留受光浮尘粒子 NS_CyberMotes，并将双层同心相机雨幕与浮尘同步至 BP_PlayerCharacter。
"""

import unreal


ENV_FOLDER = "EnvAtmo_Auto"
ENV_TAG = "EnvAtmo_Auto"
NEON_BP_PATH = "/Game/bps/levelMap/BP_NeonLightStrip"
MIST_SHEET_BP_PATH = "/Game/bps/levelMap/BP_FloorMistSheet"
PROFILE_DA_PATH = "/Game/bps/levelMap/DA_RainNight_Profile_V2"
MOTES_NS_PATH = "/Game/Core/VFX/NS_CyberMotes"
OPEN_CYL_PATH = "/Game/Core/VFX/SM_OpenCylinder"
RAIN_INNER_MI_PATH = "/Game/Core/VFX/MI_RainCurtain_Inner"
RAIN_OUTER_MI_PATH = "/Game/Core/VFX/MI_RainCurtain_Outer"
PLAYER_BP_PATH = "/Game/bps/BP_PlayerCharacter"


def _srgb_u8_to_linear_channel(c_u8):
    c = c_u8 / 255.0
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def _load_profile_config():
    da = unreal.EditorAssetLibrary.load_asset(PROFILE_DA_PATH)
    cfg = {
        "moon_color": unreal.Color(r=148, g=186, b=235, a=255),
        "moon_intensity": 0.45,
        "sky_color": unreal.Color(r=88, g=168, b=205, a=255),
        "sky_intensity": 0.20,
        "fog_color": unreal.LinearColor(
            _srgb_u8_to_linear_channel(30),   # #1E354A
            _srgb_u8_to_linear_channel(53),
            _srgb_u8_to_linear_channel(74),
            1.0,
        ),
        "fog_density": 0.04,
        "fog_falloff": 0.05,
        "fog_start_distance": 400.0,
        "fog_max_opacity": 0.90,
        "vol_fog_enable": True,
        "vol_fog_distance": 5000.0,
        "vol_fog_extinction": 2.0,
        "vol_fog_distribution": 0.35,
        "fixed_ev100": 0.0,
        "bloom_intensity": 0.70,
        "vignette_intensity": 0.35,
        "neon_intensity_scale": 0.65,
        "neon_height_scale": 2.5,
        "neon_vol_scattering": 2.5,
        "motes_enable": True,
        "motes_spawn_rate": 18.0,
        "motes_color": unreal.LinearColor(0.32, 0.70, 0.88, 0.25),
        "floor_mist_color": unreal.LinearColor(0.38, 0.68, 0.84, 1.0),
        "floor_mist_opacity": 0.22,
        "floor_mist_fade_dist": 150.0,
        "profile_da": da,
    }
    if da:
        cfg["moon_color"] = da.get_editor_property("moon_light_color")
        cfg["moon_intensity"] = da.get_editor_property("moon_light_intensity")
        cfg["sky_color"] = da.get_editor_property("sky_light_color")
        cfg["sky_intensity"] = da.get_editor_property("sky_light_intensity")
        cfg["fog_color"] = da.get_editor_property("fog_inscattering_color")
        cfg["fog_density"] = da.get_editor_property("fog_density")
        cfg["fog_falloff"] = da.get_editor_property("fog_height_falloff")
        cfg["fog_start_distance"] = da.get_editor_property("fog_start_distance")
        cfg["fog_max_opacity"] = da.get_editor_property("fog_max_opacity")
        cfg["vol_fog_enable"] = da.get_editor_property("enable_volumetric_fog")
        cfg["vol_fog_distance"] = da.get_editor_property("volumetric_fog_view_distance")
        cfg["vol_fog_extinction"] = da.get_editor_property("volumetric_fog_extinction_scale")
        cfg["vol_fog_distribution"] = da.get_editor_property("volumetric_fog_scattering_distribution")
        cfg["fixed_ev100"] = da.get_editor_property("fixed_ev100")
        cfg["bloom_intensity"] = da.get_editor_property("bloom_intensity")
        cfg["vignette_intensity"] = da.get_editor_property("vignette_intensity")
        cfg["neon_intensity_scale"] = da.get_editor_property("neon_light_intensity_scale")
        cfg["neon_height_scale"] = da.get_editor_property("neon_light_source_height_scale")
        cfg["neon_vol_scattering"] = da.get_editor_property("neon_volumetric_scattering_intensity")
        cfg["motes_enable"] = da.get_editor_property("enable_cyber_motes")
        cfg["motes_spawn_rate"] = da.get_editor_property("cyber_motes_spawn_rate")
        cfg["motes_color"] = da.get_editor_property("cyber_motes_color")
        cfg["floor_mist_color"] = da.get_editor_property("floor_mist_color")
        cfg["floor_mist_opacity"] = da.get_editor_property("floor_mist_opacity")
        cfg["floor_mist_fade_dist"] = da.get_editor_property("floor_mist_fade_distance")
    return cfg


def _tag_and_organize(actor, label):
    actor.set_actor_label(label)
    actor.set_folder_path(ENV_FOLDER)
    tags = list(actor.tags)
    if ENV_TAG not in tags:
        tags.append(ENV_TAG)
        actor.tags = tags
    return actor


def _cleanup_previous_env(editor_sub):
    removed = 0
    for actor in list(editor_sub.get_all_level_actors()):
        if not actor:
            continue
        label = actor.get_actor_label()
        folder = str(actor.get_folder_path())
        if actor.actor_has_tag(ENV_TAG) or folder == ENV_FOLDER or label.startswith("EnvAtmo_"):
            editor_sub.destroy_actor(actor)
            removed += 1
    if removed > 0:
        unreal.log(f"[RainNightAtmo] 已清理旧的 EnvAtmo_ Actor: {removed} 个")


def _neutralize_conflicting_template_lights(editor_sub):
    disabled = []
    for actor in editor_sub.get_all_level_actors():
        if not actor or actor.actor_has_tag(ENV_TAG) or actor.get_actor_label().startswith("EnvAtmo_"):
            continue
        if isinstance(actor, unreal.DirectionalLight):
            comp = actor.get_component_by_class(unreal.DirectionalLightComponent)
            if comp and comp.get_editor_property("affects_world"):
                comp.set_editor_property("affects_world", False)
                comp.set_visibility(False)
                disabled.append(actor.get_actor_label())
        elif isinstance(actor, unreal.SkyLight):
            comp = actor.get_component_by_class(unreal.SkyLightComponent)
            if comp and comp.get_editor_property("affects_world"):
                comp.set_editor_property("affects_world", False)
                comp.set_visibility(False)
                disabled.append(actor.get_actor_label())
        elif isinstance(actor, unreal.ExponentialHeightFog):
            comp = actor.get_component_by_class(unreal.ExponentialHeightFogComponent)
            if comp and comp.get_editor_property("visible"):
                comp.set_visibility(False)
                comp.set_hidden_in_game(True)
                disabled.append(actor.get_actor_label())

    if disabled:
        unreal.log(f"[RainNightAtmo] 已停用原有非 EnvAtmo 光照/雾效以避免叠加: {', '.join(disabled)}")


def _spawn_moon_light(editor_sub, cfg):
    rot = unreal.Rotator(0.0, -38.0, 135.0)
    actor = editor_sub.spawn_actor_from_class(
        unreal.DirectionalLight, unreal.Vector(0.0, 0.0, 1200.0), rot
    )
    _tag_and_organize(actor, "EnvAtmo_MoonLight")
    comp = actor.get_component_by_class(unreal.DirectionalLightComponent)
    if comp:
        comp.set_editor_property("intensity", cfg["moon_intensity"])
        comp.set_editor_property("light_color", cfg["moon_color"])
        comp.set_editor_property("cast_shadows", True)
        comp.set_editor_property("atmosphere_sun_light", True)
    return actor


def _spawn_sky_light(editor_sub, cfg):
    actor = editor_sub.spawn_actor_from_class(
        unreal.SkyLight, unreal.Vector(0.0, 0.0, 900.0), unreal.Rotator(0.0, 0.0, 0.0)
    )
    _tag_and_organize(actor, "EnvAtmo_SkyLight")
    comp = actor.get_component_by_class(unreal.SkyLightComponent)
    if comp:
        comp.set_editor_property("source_type", unreal.SkyLightSourceType.SLS_CAPTURED_SCENE)
        comp.set_editor_property("real_time_capture", False)
        comp.set_editor_property("intensity", cfg["sky_intensity"])
        comp.set_editor_property("light_color", cfg["sky_color"])
        comp.recapture_sky()
    return actor


def _spawn_height_fog(editor_sub, cfg):
    actor = editor_sub.spawn_actor_from_class(
        unreal.ExponentialHeightFog, unreal.Vector(0.0, 0.0, 200.0), unreal.Rotator(0.0, 0.0, 0.0)
    )
    _tag_and_organize(actor, "EnvAtmo_HeightFog")
    comp = actor.get_component_by_class(unreal.ExponentialHeightFogComponent)
    if comp:
        comp.set_editor_property("fog_inscattering_luminance", cfg["fog_color"])
        comp.set_editor_property("fog_density", cfg["fog_density"])
        comp.set_editor_property("fog_height_falloff", cfg["fog_falloff"])
        comp.set_editor_property("start_distance", cfg["fog_start_distance"])
        comp.set_editor_property("fog_max_opacity", cfg["fog_max_opacity"])
        comp.set_editor_property("enable_volumetric_fog", cfg["vol_fog_enable"])
        comp.set_editor_property("volumetric_fog_distance", cfg["vol_fog_distance"])
        comp.set_editor_property("volumetric_fog_extinction_scale", cfg["vol_fog_extinction"])
        comp.set_editor_property("volumetric_fog_scattering_distribution", cfg["vol_fog_distribution"])
    return actor


def _spawn_post_process(editor_sub, cfg):
    actor = editor_sub.spawn_actor_from_class(
        unreal.PostProcessVolume, unreal.Vector(0.0, 0.0, 300.0), unreal.Rotator(0.0, 0.0, 0.0)
    )
    _tag_and_organize(actor, "EnvAtmo_PostProcess")
    actor.set_editor_property("unbound", True)
    actor.set_editor_property("priority", 10.0)
    actor.set_editor_property("enabled", True)

    settings = actor.get_editor_property("settings")
    settings.set_editor_property("override_auto_exposure_method", True)
    settings.set_editor_property("auto_exposure_method", unreal.AutoExposureMethod.AEM_HISTOGRAM)
    settings.set_editor_property("override_auto_exposure_min_brightness", True)
    settings.set_editor_property("auto_exposure_min_brightness", cfg["fixed_ev100"])
    settings.set_editor_property("override_auto_exposure_max_brightness", True)
    settings.set_editor_property("auto_exposure_max_brightness", cfg["fixed_ev100"])
    settings.set_editor_property("override_bloom_intensity", True)
    settings.set_editor_property("bloom_intensity", cfg["bloom_intensity"])
    settings.set_editor_property("override_vignette_intensity", True)
    settings.set_editor_property("vignette_intensity", cfg["vignette_intensity"])
    actor.set_editor_property("settings", settings)
    return actor


def _spawn_reflection_captures(editor_sub):
    captures = [
        ("EnvAtmo_Reflection_Center", unreal.Vector(0.0, 0.0, 260.0), 2200.0),
        ("EnvAtmo_Reflection_WestTerrace", unreal.Vector(-1500.0, 0.0, 420.0), 1800.0),
        ("EnvAtmo_Reflection_EastArena", unreal.Vector(1350.0, 0.0, 320.0), 1800.0),
    ]
    spawned = []
    for label, loc, radius in captures:
        actor = editor_sub.spawn_actor_from_class(
            unreal.SphereReflectionCapture, loc, unreal.Rotator(0.0, 0.0, 0.0)
        )
        _tag_and_organize(actor, label)
        comp = actor.get_component_by_class(unreal.SphereReflectionCaptureComponent)
        if comp:
            comp.set_editor_property("influence_radius", radius)
            comp.set_editor_property("brightness", 1.0)
        spawned.append(actor)
    return spawned


def _spawn_neon_strips(editor_sub, cfg):
    neon_cls = unreal.EditorAssetLibrary.load_blueprint_class(NEON_BP_PATH)
    if not neon_cls:
        raise RuntimeError(f"无法加载霓虹灯条蓝图类: {NEON_BP_PATH}")

    cyan = unreal.LinearColor(0.10, 0.85, 1.0, 1.0)
    amber = unreal.LinearColor(1.0, 0.45, 0.08, 1.0)
    magenta = unreal.LinearColor(1.0, 0.12, 0.58, 1.0)
    int_scale = cfg["neon_intensity_scale"]
    h_scale = cfg["neon_height_scale"]
    vol_scatter = cfg["neon_vol_scattering"]

    strips = [
        {
            "label": "EnvAtmo_NeonStrip_01_TerraceNW",
            "loc": unreal.Vector(-1460.0, 1020.0, 390.0),
            "rot": unreal.Rotator(0.0, 0.0, -35.0),
            "preset": unreal.NeonColorPreset.CYBER_CYAN,
            "color": cyan,
            "emissive": 15.0,
            "light_int": 1600.0 * int_scale,
            "radius": 1100.0,
            "length": 500.0,
            "pitch_offset": -25.0,
        },
        {
            "label": "EnvAtmo_NeonStrip_02_TerraceSW",
            "loc": unreal.Vector(-1460.0, -1020.0, 390.0),
            "rot": unreal.Rotator(0.0, 0.0, 35.0),
            "preset": unreal.NeonColorPreset.CYBER_CYAN,
            "color": cyan,
            "emissive": 15.0,
            "light_int": 1600.0 * int_scale,
            "radius": 1100.0,
            "length": 500.0,
            "pitch_offset": -25.0,
        },
        {
            "label": "EnvAtmo_NeonStrip_03_OverpassNorth",
            "loc": unreal.Vector(450.0, 550.0, 315.0),
            "rot": unreal.Rotator(0.0, 0.0, -90.0),
            "preset": unreal.NeonColorPreset.CYBER_CYAN,
            "color": cyan,
            "emissive": 14.0,
            "light_int": 1500.0 * int_scale,
            "radius": 1000.0,
            "length": 450.0,
            "pitch_offset": -55.0,
        },
        {
            "label": "EnvAtmo_NeonStrip_04_OverpassEast",
            "loc": unreal.Vector(950.0, 50.0, 315.0),
            "rot": unreal.Rotator(0.0, 0.0, 180.0),
            "preset": unreal.NeonColorPreset.CYBER_CYAN,
            "color": cyan,
            "emissive": 14.0,
            "light_int": 1500.0 * int_scale,
            "radius": 1000.0,
            "length": 400.0,
            "pitch_offset": -55.0,
        },
        {
            "label": "EnvAtmo_NeonStrip_05_GuideAmberSouth",
            "loc": unreal.Vector(-365.0, -1720.0, 260.0),
            "rot": unreal.Rotator(0.0, 0.0, 90.0),
            "preset": unreal.NeonColorPreset.NEON_AMBER,
            "color": amber,
            "emissive": 16.0,
            "light_int": 1800.0 * int_scale,
            "radius": 1050.0,
            "length": 360.0,
            "pitch_offset": -35.0,
        },
        {
            "label": "EnvAtmo_NeonStrip_06_GuideMagentaNW",
            "loc": unreal.Vector(-650.0, 500.0, 280.0),
            "rot": unreal.Rotator(0.0, 0.0, -15.0),
            "preset": unreal.NeonColorPreset.HOT_MAGENTA,
            "color": magenta,
            "emissive": 16.0,
            "light_int": 1800.0 * int_scale,
            "radius": 1050.0,
            "length": 360.0,
            "pitch_offset": -35.0,
        },
    ]

    spawned = []
    for cfg_item in strips:
        actor = editor_sub.spawn_actor_from_class(neon_cls, cfg_item["loc"], cfg_item["rot"])
        _tag_and_organize(actor, cfg_item["label"])
        actor.set_editor_property("color_preset", cfg_item["preset"])
        actor.set_editor_property("neon_color", cfg_item["color"])
        actor.set_editor_property("emissive_intensity", cfg_item["emissive"])
        actor.set_editor_property("light_intensity", cfg_item["light_int"])
        actor.set_editor_property("light_attenuation_radius", cfg_item["radius"])
        actor.set_editor_property("strip_length_cm", cfg_item["length"])
        actor.set_editor_property("light_source_height_scale", h_scale)
        actor.set_editor_property("cast_light_shadows", False)
        actor.set_editor_property("cast_volumetric_shadow", False)
        actor.set_editor_property("volumetric_scattering_intensity", vol_scatter)
        actor.set_editor_property("enable_light", True)
        actor.set_editor_property("light_pitch_offset_deg", cfg_item["pitch_offset"])
        actor.apply_visual_settings()
        spawned.append(actor)
    return spawned


def _spawn_floor_mist_sheets(editor_sub, cfg):
    mist_cls = unreal.EditorAssetLibrary.load_blueprint_class(MIST_SHEET_BP_PATH)
    if not mist_cls:
        raise RuntimeError(f"无法加载贴地流动雾蓝图类: {MIST_SHEET_BP_PATH}")

    placements = [
        ("EnvAtmo_FloorMist_01_UnderOverpassNorth", unreal.Vector(240.0, 420.0, 14.0), 12.0, 700.0, 260.0),
        ("EnvAtmo_FloorMist_02_UnderOverpassEast", unreal.Vector(820.0, -120.0, 14.0), 85.0, 700.0, 260.0),
        ("EnvAtmo_FloorMist_03_UnderOverpassSouth", unreal.Vector(260.0, -560.0, 14.0), -18.0, 700.0, 260.0),
        ("EnvAtmo_FloorMist_04_PlazaCenterWest", unreal.Vector(-380.0, -80.0, 12.0), 45.0, 720.0, 280.0),
        ("EnvAtmo_FloorMist_05_SouthLowSpot", unreal.Vector(180.0, -1420.0, 12.0), 8.0, 680.0, 250.0),
        ("EnvAtmo_FloorMist_06_NorthLowSpot", unreal.Vector(120.0, 1380.0, 12.0), -22.0, 680.0, 250.0),
    ]

    spawned = []
    for label, loc, yaw, length_cm, width_cm in placements:
        actor = editor_sub.spawn_actor_from_class(
            mist_cls, loc, unreal.Rotator(0.0, 0.0, yaw)
        )
        _tag_and_organize(actor, label)
        actor.set_editor_property("sheet_length_cm", length_cm)
        actor.set_editor_property("sheet_width_cm", width_cm)
        actor.set_editor_property("mist_color", cfg["floor_mist_color"])
        actor.set_editor_property("mist_opacity", cfg["floor_mist_opacity"])
        actor.set_editor_property("fade_distance", cfg["floor_mist_fade_dist"])
        actor.apply_visual_settings()
        spawned.append(actor)
    return spawned


def _spawn_cyber_motes(editor_sub, cfg):
    motes_ns = unreal.EditorAssetLibrary.load_asset(MOTES_NS_PATH)
    if not motes_ns or not cfg["motes_enable"]:
        return []

    placements = [
        ("EnvAtmo_CyberMotes_01_Center", unreal.Vector(0.0, 0.0, 160.0)),
        ("EnvAtmo_CyberMotes_02_OverpassEast", unreal.Vector(750.0, 100.0, 260.0)),
        ("EnvAtmo_CyberMotes_03_TerraceWest", unreal.Vector(-1200.0, 0.0, 260.0)),
    ]

    spawned = []
    for label, loc in placements:
        actor = editor_sub.spawn_actor_from_class(
            unreal.NiagaraActor, loc, unreal.Rotator(0.0, 0.0, 0.0)
        )
        _tag_and_organize(actor, label)
        comp = actor.get_component_by_class(unreal.NiagaraComponent)
        if comp:
            comp.set_asset(motes_ns)
            comp.set_cast_shadow(False)
            comp.set_variable_float("SpawnRate", cfg["motes_spawn_rate"])
            comp.set_variable_linear_color("MistColor", cfg["motes_color"])
            comp.activate(True)
        spawned.append(actor)
    return spawned


def _ensure_player_atmosphere_vfx(cfg):
    bp_pc = unreal.EditorAssetLibrary.load_asset(PLAYER_BP_PATH)
    motes_ns = unreal.EditorAssetLibrary.load_asset(MOTES_NS_PATH)
    open_cyl = unreal.EditorAssetLibrary.load_asset(OPEN_CYL_PATH)
    inner_mi = unreal.EditorAssetLibrary.load_asset(RAIN_INNER_MI_PATH)
    outer_mi = unreal.EditorAssetLibrary.load_asset(RAIN_OUTER_MI_PATH)
    if not bp_pc:
        return

    try:
        gen_cls = bp_pc.generated_class()
        cdo = unreal.get_default_object(gen_cls)

        cdo.set_editor_property("enable_cyber_motes", True)
        cdo.set_editor_property("enable_rain_curtain", True)
        if cfg["profile_da"]:
            cdo.set_editor_property("rain_night_profile", cfg["profile_da"])

        motes_comp = cdo.get_editor_property("cyber_motes_vfx")
        if motes_comp and motes_ns:
            motes_comp.set_asset(motes_ns)
            motes_comp.set_editor_property("auto_activate", False)

        for prop_name, mi in [("rain_curtain_inner_mesh", inner_mi), ("rain_curtain_outer_mesh", outer_mi)]:
            mc = cdo.get_editor_property(prop_name)
            if mc:
                if open_cyl:
                    mc.set_static_mesh(open_cyl)
                if mi:
                    mc.set_material(0, mi)

        unreal.BlueprintEditorLibrary.compile_blueprint(bp_pc)
        unreal.EditorAssetLibrary.save_loaded_asset(bp_pc, only_if_is_dirty=False)
        unreal.log("[RainNightAtmo] 已同步 BP_PlayerCharacter：NS_CyberMotes 浮尘 + 双层同心相机雨幕")
    except Exception as exc:
        unreal.log_warning(
            f"[RainNightAtmo] 暂未能更新 BP_PlayerCharacter（若刚编译 C++，请先 Live Coding Ctrl+Alt+F11 或重启编辑器后再重跑一次本脚本）: {exc}"
        )


def run():
    unreal_editor_sub = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    editor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    world = unreal_editor_sub.get_editor_world()
    if not world:
        raise RuntimeError("未检测到当前打开的编辑器关卡！")

    cfg = _load_profile_config()

    with unreal.ScopedEditorTransaction("Setup Rain Night Atmosphere"):
        _cleanup_previous_env(editor_sub)
        _neutralize_conflicting_template_lights(editor_sub)

        _spawn_moon_light(editor_sub, cfg)
        _spawn_sky_light(editor_sub, cfg)
        _spawn_height_fog(editor_sub, cfg)
        _spawn_post_process(editor_sub, cfg)
        refls = _spawn_reflection_captures(editor_sub)
        strips = _spawn_neon_strips(editor_sub, cfg)
        sheets = _spawn_floor_mist_sheets(editor_sub, cfg)
        motes = _spawn_cyber_motes(editor_sub, cfg)

    _ensure_player_atmosphere_vfx(cfg)

    unreal.log(
        f"[RainNightAtmo] 升级版雨夜光影+体积雾+纯材质雨雾已部署至关卡 '{world.get_name()}' "
        f"(ReflectionCaptures: {len(refls)}, NeonStrips: {len(strips)}, FloorMistSheets: {len(sheets)}, CyberMotes: {len(motes)})"
    )


run()
