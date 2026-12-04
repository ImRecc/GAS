"""
UE 5.8 音频与材质反馈管线 Stage 2A 一键装配脚本 (Scripts/setup_audio_stage2a.py)

前置条件：
- 已运行 Scripts/preprocess_raw_sfx.py 生成 D:/UE5/GAS/rawAssets/_processed/*.wav (21个干净WAV)
- 已编译包含 GASFeedbackData / PhysicalSurface 扩展的 UnrealEditor-GAS 模块

功能：
1. 安全清理 Stage 1 遗留的 /Game/Core/Audio/MSS_AdaptiveMusic 游离副本（确认 Music/ 目录下存在主资产后）
2. 创建 4 个 PhysicalMaterial: /Game/Core/Physics/Materials/PM_{Concrete,Metal,Water,EnemyArmor}
3. 创建 4 个 SoundAttenuation + 3 个 SoundConcurrency（复用 Stage 1 的 Mix SoundClass）
4. 导入 21 个预洗 WAV 到 /Game/Core/Audio/SFX/{UI,Weapons,Surface,Ambience3D}
5. 创建并填充 /Game/Core/Audio/DA_Feedback_Master（含已就绪行 + 待补素材的空 Stub 行）
6. 将 DA_Feedback_Master 挂载到 UGASAudioSettings::DefaultFeedbackLibrary
"""

import os
import unreal

PROC_ROOT = r"D:\UE5\GAS\rawAssets\_processed"
AUDIO_ROOT = "/Game/Core/Audio"
MIX_PKG = f"{AUDIO_ROOT}/Mix"
SFX_ROOT = f"{AUDIO_ROOT}/SFX"
PHYS_MAT_PKG = "/Game/Core/Physics/Materials"

FORCE_REIMPORT = False


def _save_asset(obj_or_path):
    path = obj_or_path if isinstance(obj_or_path, str) else obj_or_path.get_path_name().split(".")[0]
    unreal.EditorAssetLibrary.save_asset(path, only_if_is_dirty=False)


def _get_or_create_asset(pkg_path: str, asset_name: str, asset_class, factory):
    eal = unreal.EditorAssetLibrary
    full_path = f"{pkg_path}/{asset_name}"
    if eal.does_asset_exist(full_path):
        loaded = unreal.load_asset(full_path)
        if loaded:
            return loaded
    eal.make_directory(pkg_path)
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    created = asset_tools.create_asset(asset_name, pkg_path, asset_class, factory)
    if not created:
        raise RuntimeError(f"[setup_audio_stage2a] Failed to create asset: {full_path}")
    return created


def cleanup_stray_stage1_music():
    eal = unreal.EditorAssetLibrary
    canonical = f"{AUDIO_ROOT}/Music/MSS_AdaptiveMusic"
    stray = f"{AUDIO_ROOT}/MSS_AdaptiveMusic"
    if eal.does_asset_exist(canonical) and eal.does_asset_exist(stray):
        refs = eal.find_package_referencers_for_asset(stray, False)
        if not refs:
            eal.delete_asset(stray)
            unreal.log(f"[setup_audio_stage2a] Cleaned stray duplicate: {stray}")
        else:
            unreal.log_warning(f"[setup_audio_stage2a] Skip deleting {stray}, referenced by: {refs}")


def _resolve_physical_surface(idx: int, aliases=()):
    ps_cls = unreal.PhysicalSurface
    try:
        return ps_cls.cast(idx)
    except Exception:
        pass

    candidates = [f"SURFACE_TYPE{idx}", f"SURFACE_TYPE_{idx}"] + list(aliases)
    for attr_name in candidates:
        val = getattr(ps_cls, attr_name, None)
        if val is not None:
            return val

    for attr_name in dir(ps_cls):
        if attr_name.startswith("_"):
            continue
        val = getattr(ps_cls, attr_name, None)
        if getattr(val, "value", None) == idx:
            return val

    raise RuntimeError(
        f"[setup_audio_stage2a] PhysicalSurface index {idx} is not exposed in unreal.PhysicalSurface yet. "
        "Please make sure Config/DefaultEngine.ini has PhysicalSurfaces SurfaceType1..4 and restart Unreal Editor once."
    )


def build_physical_materials():
    unreal.log("[setup_audio_stage2a] === Step 1: Creating Physical Materials ===")
    specs = [
        ("PM_Concrete", _resolve_physical_surface(1, ("CONCRETE",))),
        ("PM_Metal", _resolve_physical_surface(2, ("METAL",))),
        ("PM_Water", _resolve_physical_surface(3, ("WATER",))),
        ("PM_EnemyArmor", _resolve_physical_surface(4, ("ENEMY_ARMOR", "ENEMYARMOR"))),
    ]
    mats = {}
    for name, surf_enum in specs:
        pm = _get_or_create_asset(PHYS_MAT_PKG, name, unreal.PhysicalMaterial, unreal.PhysicalMaterialFactoryNew())
        pm.set_editor_property("surface_type", surf_enum)
        _save_asset(pm)
        mats[name] = pm
    return mats


def build_attenuations_and_concurrencies():
    unreal.log("[setup_audio_stage2a] === Step 2: Creating Attenuation & Concurrency Presets ===")
    atten_specs = [
        ("SA_Footstep", 240.0, 1800.0),
        ("SA_Weapon", 550.0, 5500.0),
        ("SA_Explosion", 950.0, 9000.0),
        ("SA_Ambience3D", 200.0, 1500.0),
    ]
    attens = {}
    for name, inner_r, falloff in atten_specs:
        sa = _get_or_create_asset(MIX_PKG, name, unreal.SoundAttenuation, unreal.SoundAttenuationFactory())
        att = sa.get_editor_property("attenuation")
        att.set_editor_property("attenuate", True)
        att.set_editor_property("spatialize", True)
        att.set_editor_property("attenuate_with_lpf", True)
        try:
            att.set_editor_property("attenuation_shape_extents", unreal.Vector(inner_r, 0.0, 0.0))
            att.set_editor_property("falloff_distance", falloff)
        except Exception as exc:
            unreal.log_warning(f"[setup_audio_stage2a] Attenuation extents fallback on {name}: {exc}")
        sa.set_editor_property("attenuation", att)
        _save_asset(sa)
        attens[name] = sa

    conc_specs = [
        ("SConc_HitMarker", 2, unreal.MaxConcurrentResolutionRule.STOP_OLDEST),
        ("SConc_Footstep", 4, unreal.MaxConcurrentResolutionRule.STOP_FARTHEST_THEN_OLDEST),
        ("SConc_CombatWorld", 8, unreal.MaxConcurrentResolutionRule.STOP_FARTHEST_THEN_OLDEST),
    ]
    concs = {}
    for name, max_cnt, rule in conc_specs:
        sc = _get_or_create_asset(MIX_PKG, name, unreal.SoundConcurrency, unreal.SoundConcurrencyFactory())
        cfg = sc.get_editor_property("concurrency")
        cfg.set_editor_property("max_count", max_cnt)
        cfg.set_editor_property("resolution_rule", rule)
        sc.set_editor_property("concurrency", cfg)
        _save_asset(sc)
        concs[name] = sc

    return attens, concs


def import_processed_wavs():
    unreal.log("[setup_audio_stage2a] === Step 3: Importing 21 Processed SFX WAVs ===")
    sc_feedback = unreal.load_asset(f"{MIX_PKG}/SC_SFX_Feedback")
    sc_weapon = unreal.load_asset(f"{MIX_PKG}/SC_SFX_PlayerWeapon")
    sc_world = unreal.load_asset(f"{MIX_PKG}/SC_SFX_CombatWorld")
    sc_amb = unreal.load_asset(f"{MIX_PKG}/SC_Ambience")

    # (filename, dest_subpkg, sound_class, is_loop)
    specs = [
        ("SFX_HitMarker_Crit_01.wav", "UI", sc_feedback, False),
        ("SFX_Player_Dash_01.wav", "UI", sc_feedback, False),
        ("SFX_Combat_Alarm_01.wav", "UI", sc_feedback, False),
        ("SFX_Fire_Light_01.wav", "Weapons", sc_weapon, False),
        ("SFX_Fire_Light_02.wav", "Weapons", sc_weapon, False),
        ("SFX_Fire_Med_01.wav", "Weapons", sc_weapon, False),
        ("SFX_Fire_Heavy_01.wav", "Weapons", sc_weapon, False),
        ("SFX_Fire_Heavy_02.wav", "Weapons", sc_weapon, False),
        ("SFX_ChargeUp_01.wav", "Weapons", sc_weapon, False),
        ("SFX_ChargeUp_02.wav", "Weapons", sc_weapon, False),
        ("SFX_Explosion_01.wav", "Weapons", sc_weapon, False),
        ("SFX_Explosion_02.wav", "Weapons", sc_weapon, False),
        ("SFX_Step_Concrete_01.wav", "Surface", sc_world, False),
        ("SFX_Step_Concrete_02.wav", "Surface", sc_world, False),
        ("SFX_Step_Concrete_03.wav", "Surface", sc_world, False),
        ("SFX_Step_Concrete_04.wav", "Surface", sc_world, False),
        ("SFX_Step_Metal_01.wav", "Surface", sc_world, False),
        ("SFX_Land_Metal_01.wav", "Surface", sc_world, False),
        ("SFX_Land_Water_01.wav", "Surface", sc_world, False),
        ("SFX_Env_NeonHum_Loop.wav", "Ambience3D", sc_amb, True),
        ("SFX_Env_SteamPipe_Loop.wav", "Ambience3D", sc_amb, True),
    ]

    eal = unreal.EditorAssetLibrary
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    tasks = []
    meta_by_path = {}

    for fname, subpkg, sc_obj, is_loop in specs:
        src = os.path.join(PROC_ROOT, fname)
        if not os.path.isfile(src):
            raise FileNotFoundError(f"[setup_audio_stage2a] Missing processed WAV: {src}. Run preprocess_raw_sfx.py first.")
        asset_name = os.path.splitext(fname)[0]
        dest_pkg = f"{SFX_ROOT}/{subpkg}"
        dest_path = f"{dest_pkg}/{asset_name}"
        meta_by_path[asset_name] = (dest_path, sc_obj, is_loop)

        if FORCE_REIMPORT or not eal.does_asset_exist(dest_path):
            eal.make_directory(dest_pkg)
            t = unreal.AssetImportTask()
            t.set_editor_property("filename", src)
            t.set_editor_property("destination_path", dest_pkg)
            t.set_editor_property("destination_name", asset_name)
            t.set_editor_property("replace_existing", True)
            t.set_editor_property("automated", True)
            t.set_editor_property("save", False)
            tasks.append(t)

    if tasks:
        asset_tools.import_asset_tasks(tasks)

    waves = {}
    for asset_name, (dest_path, sc_obj, is_loop) in meta_by_path.items():
        sw = unreal.load_asset(dest_path)
        if not sw or not isinstance(sw, unreal.SoundWave):
            raise RuntimeError(f"[setup_audio_stage2a] Failed loading imported SoundWave: {dest_path}")
        sw.set_editor_property("looping", bool(is_loop))
        if is_loop:
            sw.set_editor_property("virtualization_mode", unreal.VirtualizationMode.PLAY_WHEN_SILENT)
        if sc_obj:
            sw.set_editor_property("sound_class_object", sc_obj)
        _save_asset(sw)
        waves[asset_name] = sw

    unreal.log(f"[setup_audio_stage2a] Ready {len(waves)} SFX SoundWaves under {SFX_ROOT}")
    return waves


def _make_feedback_row(
    event_type,
    surface_type,
    sounds,
    atten=None,
    conc=None,
    vol=1.0,
    pmin=0.95,
    pmax=1.05,
    is_2d=False,
    pending_hint="",
):
    entry = unreal.GASFeedbackEntry()
    entry.set_editor_property("sound_variations", list(sounds))
    if atten:
        entry.set_editor_property("attenuation_override", atten)
    if conc:
        entry.set_editor_property("concurrency_override", conc)
    entry.set_editor_property("volume_multiplier", vol)
    entry.set_editor_property("pitch_min", pmin)
    entry.set_editor_property("pitch_max", pmax)
    for prop_name in ("is2d", "is_2d"):
        try:
            entry.set_editor_property(prop_name, bool(is_2d))
            break
        except Exception:
            pass

    row = unreal.GASSurfaceFeedbackRow()
    row.set_editor_property("event_type", event_type)
    row.set_editor_property("surface_type", surface_type)
    row.set_editor_property("entry", entry)
    row.set_editor_property("pending_hint", pending_hint)
    return row


def populate_feedback_library_and_settings(waves, attens, concs):
    unreal.log("[setup_audio_stage2a] === Step 4: Populating DA_Feedback_Master & Settings ===")
    lib_cls = getattr(unreal, "GASFeedbackLibraryData", None)
    settings_cls = getattr(unreal, "GASAudioSettings", None)
    ev_enum = getattr(unreal, "GASFeedbackEvent", None)
    if not lib_cls or not settings_cls or not ev_enum:
        raise RuntimeError(
            "[setup_audio_stage2a] Missing GASFeedbackLibraryData / GASAudioSettings / GASFeedbackEvent in Editor Python! "
            "Please build GASEditor and trigger Live Coding (Ctrl+Alt+F11) or restart UnrealEditor once."
        )

    factory = unreal.DataAssetFactory()
    factory.set_editor_property("data_asset_class", lib_cls)
    da_lib = _get_or_create_asset(AUDIO_ROOT, "DA_Feedback_Master", lib_cls, factory)

    surf_default = unreal.PhysicalSurface.SURFACE_TYPE_DEFAULT
    surf_concrete = _resolve_physical_surface(1, ("CONCRETE",))
    surf_metal = _resolve_physical_surface(2, ("METAL",))
    surf_water = _resolve_physical_surface(3, ("WATER",))
    surf_armor = _resolve_physical_surface(4, ("ENEMY_ARMOR", "ENEMYARMOR"))

    rows = [
        # --- Populated Footsteps & Landings ---
        _make_feedback_row(
            ev_enum.FOOTSTEP,
            surf_concrete,
            [waves["SFX_Step_Concrete_01"], waves["SFX_Step_Concrete_02"], waves["SFX_Step_Concrete_03"], waves["SFX_Step_Concrete_04"]],
            atten=attens["SA_Footstep"],
            conc=concs["SConc_Footstep"],
            vol=0.85,
            pmin=0.92,
            pmax=1.08,
        ),
        _make_feedback_row(
            ev_enum.FOOTSTEP,
            surf_default,
            [waves["SFX_Step_Concrete_01"], waves["SFX_Step_Concrete_02"], waves["SFX_Step_Concrete_03"], waves["SFX_Step_Concrete_04"]],
            atten=attens["SA_Footstep"],
            conc=concs["SConc_Footstep"],
            vol=0.80,
            pmin=0.92,
            pmax=1.08,
        ),
        _make_feedback_row(
            ev_enum.FOOTSTEP,
            surf_metal,
            [waves["SFX_Step_Metal_01"]],
            atten=attens["SA_Footstep"],
            conc=concs["SConc_Footstep"],
            vol=0.90,
            pmin=0.94,
            pmax=1.06,
        ),
        _make_feedback_row(
            ev_enum.LAND,
            surf_metal,
            [waves["SFX_Land_Metal_01"]],
            atten=attens["SA_Footstep"],
            conc=concs["SConc_Footstep"],
            vol=1.0,
            pmin=0.94,
            pmax=1.04,
        ),
        _make_feedback_row(
            ev_enum.LAND,
            surf_water,
            [waves["SFX_Land_Water_01"]],
            atten=attens["SA_Footstep"],
            conc=concs["SConc_Footstep"],
            vol=1.0,
            pmin=0.94,
            pmax=1.06,
        ),

        # --- Populated Player 2D / Alert ---
        _make_feedback_row(
            ev_enum.HIT_MARKER_CRIT,
            surf_default,
            [waves["SFX_HitMarker_Crit_01"]],
            conc=concs["SConc_HitMarker"],
            vol=0.95,
            pmin=0.97,
            pmax=1.03,
            is_2d=True,
        ),
        _make_feedback_row(
            ev_enum.DASH,
            surf_default,
            [waves["SFX_Player_Dash_01"]],
            conc=concs["SConc_HitMarker"],
            vol=0.90,
            pmin=0.96,
            pmax=1.06,
            is_2d=True,
        ),
        _make_feedback_row(
            ev_enum.COMBAT_WARNING,
            surf_default,
            [waves["SFX_Combat_Alarm_01"]],
            conc=concs["SConc_HitMarker"],
            vol=0.85,
            pmin=1.0,
            pmax=1.0,
            is_2d=True,
        ),

        # --- Populated Weapons & Explosions ---
        _make_feedback_row(
            ev_enum.WEAPON_FIRE_LIGHT,
            surf_default,
            [waves["SFX_Fire_Light_01"], waves["SFX_Fire_Light_02"]],
            atten=attens["SA_Weapon"],
            conc=concs["SConc_CombatWorld"],
            vol=0.95,
            pmin=0.95,
            pmax=1.05,
        ),
        _make_feedback_row(
            ev_enum.WEAPON_FIRE_MED,
            surf_default,
            [waves["SFX_Fire_Med_01"]],
            atten=attens["SA_Weapon"],
            conc=concs["SConc_CombatWorld"],
            vol=1.0,
            pmin=0.96,
            pmax=1.04,
        ),
        _make_feedback_row(
            ev_enum.WEAPON_FIRE_HEAVY,
            surf_default,
            [waves["SFX_Fire_Heavy_01"], waves["SFX_Fire_Heavy_02"]],
            atten=attens["SA_Weapon"],
            conc=concs["SConc_CombatWorld"],
            vol=1.05,
            pmin=0.96,
            pmax=1.03,
        ),
        _make_feedback_row(
            ev_enum.WEAPON_CHARGE,
            surf_default,
            [waves["SFX_ChargeUp_01"], waves["SFX_ChargeUp_02"]],
            atten=attens["SA_Weapon"],
            conc=concs["SConc_CombatWorld"],
            vol=0.90,
            pmin=0.97,
            pmax=1.03,
        ),
        _make_feedback_row(
            ev_enum.EXPLOSION,
            surf_default,
            [waves["SFX_Explosion_01"], waves["SFX_Explosion_02"]],
            atten=attens["SA_Explosion"],
            conc=concs["SConc_CombatWorld"],
            vol=1.15,
            pmin=0.93,
            pmax=1.04,
        ),

        # --- Populated 3D Looping Ambience ---
        _make_feedback_row(
            ev_enum.ENV_NEON_HUM,
            surf_default,
            [waves["SFX_Env_NeonHum_Loop"]],
            atten=attens["SA_Ambience3D"],
            conc=concs["SConc_CombatWorld"],
            vol=0.45,
            pmin=0.97,
            pmax=1.03,
        ),
        _make_feedback_row(
            ev_enum.ENV_STEAM_PIPE,
            surf_default,
            [waves["SFX_Env_SteamPipe_Loop"]],
            atten=attens["SA_Ambience3D"],
            conc=concs["SConc_CombatWorld"],
            vol=0.55,
            pmin=0.96,
            pmax=1.04,
        ),

        # --- Empty Stub Rows (print [FeedbackStub] cleanly until user drops in final WAV/VFX) ---
        _make_feedback_row(ev_enum.FOOTSTEP, surf_water, [], pending_hint="Need water footstep SFX + puddle ripple VFX"),
        _make_feedback_row(ev_enum.LAND, surf_default, [], pending_hint="Need Concrete/Generic heavy land SFX + dust burst VFX"),
        _make_feedback_row(ev_enum.IMPACT, surf_default, [], pending_hint="Need Generic bullet impact SFX + spark/dust VFX"),
        _make_feedback_row(ev_enum.IMPACT, surf_concrete, [], pending_hint="Need Concrete bullet impact SFX + stone chip VFX"),
        _make_feedback_row(ev_enum.IMPACT, surf_metal, [], pending_hint="Need Metal ricochet ping SFX + spark VFX"),
        _make_feedback_row(ev_enum.IMPACT, surf_armor, [], pending_hint="Need EnemyArmor hit feedback SFX + blood/spark VFX"),
        _make_feedback_row(ev_enum.HIT_MARKER_NORMAL, surf_default, [], is_2d=True, pending_hint="Need Normal 2D HitMarker tick SFX"),
        _make_feedback_row(ev_enum.KILL_CONFIRM, surf_default, [], is_2d=True, pending_hint="Need 2D Kill Confirm chime SFX"),
        _make_feedback_row(ev_enum.PLAYER_HURT, surf_default, [], is_2d=True, pending_hint="Need 2D Player Hurt grunt/impact SFX"),
        _make_feedback_row(ev_enum.HEAVY_DOOR, surf_default, [], pending_hint="Convert 重型门.opus -> WAV & assign here"),
        _make_feedback_row(ev_enum.ENEMY_ROAR, surf_default, [], pending_hint="Stage 2B Enemy Roar/Aggro SFX + VFX"),
        _make_feedback_row(ev_enum.WEAPON_RELOAD, surf_default, [], pending_hint="Stage 2B Weapon Reload mechanical SFX"),
        _make_feedback_row(ev_enum.SLIDE_LOOP, surf_concrete, [], pending_hint="混凝土滑铲持续摩擦循环音 + 扬尘/火星 VFX"),
        _make_feedback_row(ev_enum.SLIDE_LOOP, surf_metal, [], pending_hint="铁板滑铲高频金属刮擦循环音 + 电火花 VFX"),
        _make_feedback_row(ev_enum.SLIDE_LOOP, surf_water, [], pending_hint="水洼滑铲水花持续循环音 + 水花 VFX"),
        _make_feedback_row(ev_enum.SLIDE_LOOP, surf_default, [], pending_hint="通用滑铲持续循环音（未标材质地面回退）"),
        _make_feedback_row(ev_enum.WALL_SLIDE_LOOP, surf_default, [], pending_hint="贴墙滑行持续摩擦循环音"),
    ]

    da_lib.set_editor_property("rows", rows)
    try:
        da_lib.refresh_row_titles()
    except Exception:
        pass
    _save_asset(da_lib)

    settings = unreal.get_default_object(settings_cls)
    settings.set_editor_property("default_feedback_library", da_lib)
    settings.set_editor_property("log_missing_feedback_stubs", True)
    try:
        settings.try_update_default_config_file()
    except Exception:
        settings.save_config()
    unreal.log(f"[setup_audio_stage2a] Saved {len(rows)} rows into /Game/Core/Audio/DA_Feedback_Master and wired DefaultFeedbackLibrary.")


def run():
    cleanup_stray_stage1_music()
    build_physical_materials()
    attens, concs = build_attenuations_and_concurrencies()
    waves = import_processed_wavs()
    populate_feedback_library_and_settings(waves, attens, concs)
    unreal.log("[setup_audio_stage2a] === Stage 2A Asset Pipeline Complete ===")


if __name__ == "__main__":
    run()
