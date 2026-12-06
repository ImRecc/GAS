"""
UE 5.8 音频库增量扩展脚本 (Scripts/setup_audio_stage2b_expansion.py)

基于现有 Stage 1 / Stage 2A 音频架构（SC_Master / SC_SFX_PlayerWeapon / SC_SFX_Feedback / DA_Feedback_Master），
完成以下增量落地：
1. 新建 4 路并发上限预设 /Game/Core/Audio/Mix/SConc_PlayerWeapon（StopQuietest），防止连发/切模式爆音。
2. 批量导入 Scripts/preprocess_raw_sfx.py 生成的 10 个新洗好的 48kHz WAV：
   - Weapons/: SFX_Fire_Shotgun_01（龙息喷）, SFX_Fire_Rocket_01（右键追踪重炮）
   - UI/:      SFX_HitMarker_Normal_01, SFX_KillConfirm_01..04, SFX_Dash_Ready_01
   - Surface/: SFX_Slide_Concrete_Loop, SFX_Slide_Default_Loop
3. 无损合并更新 /Game/Core/Audio/DA_Feedback_Master：
   - 保留现有已配置的脚步/落地/暴击/轻中重开火/蓄力/爆炸/3D环境音；
   - 补全 HIT_MARKER_NORMAL、KILL_CONFIRM（4变体）、SLIDE_LOOP（Concrete/Default）、WALL_SLIDE_LOOP；
   - 为原有 WEAPON_FIRE_LIGHT/MED/HEAVY 挂上 SConc_PlayerWeapon；
   - 若 C++ Live Coding 已编译出新枚举（WeaponFire_Shotgun / WeaponFire_Rocket / DashReady），自动写入对应反馈行。

运行方式（UE 5.8 编辑器底部 Output Log 切到 Python；建议先按 Ctrl+Alt+F11 完成 C++ Live Coding）：
exec(open(r"D:/UE5/GAS/Scripts/setup_audio_stage2b_expansion.py", encoding="utf-8").read())
"""

import os
import unreal


PROC_ROOT = r"D:\UE5\GAS\rawAssets\_processed"
AUDIO_ROOT = "/Game/Core/Audio"
MIX_PKG = f"{AUDIO_ROOT}/Mix"
SFX_ROOT = f"{AUDIO_ROOT}/SFX"
DA_PATH = f"{AUDIO_ROOT}/DA_Feedback_Master"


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
        raise RuntimeError(f"[audio_stage2b] 创建资产失败: {full_path}")
    return created


def _resolve_physical_surface(idx: int, aliases=()):
    ps_cls = unreal.PhysicalSurface
    try:
        return ps_cls.cast(idx)
    except Exception:
        pass
    for attr_name in [f"SURFACE_TYPE{idx}", f"SURFACE_TYPE_{idx}"] + list(aliases):
        val = getattr(ps_cls, attr_name, None)
        if val is not None:
            return val
    for attr_name in dir(ps_cls):
        if attr_name.startswith("_"):
            continue
        val = getattr(ps_cls, attr_name, None)
        if getattr(val, "value", None) == idx:
            return val
    raise RuntimeError(f"[audio_stage2b] 未找到 PhysicalSurface 索引 {idx}")


def ensure_player_weapon_concurrency():
    sc = _get_or_create_asset(
        MIX_PKG, "SConc_PlayerWeapon", unreal.SoundConcurrency, unreal.SoundConcurrencyFactory()
    )
    cfg = sc.get_editor_property("concurrency")
    cfg.set_editor_property("max_count", 4)
    stop_quietest = getattr(
        unreal.MaxConcurrentResolutionRule,
        "STOP_QUIETEST",
        unreal.MaxConcurrentResolutionRule.STOP_OLDEST,
    )
    cfg.set_editor_property("resolution_rule", stop_quietest)
    sc.set_editor_property("concurrency", cfg)
    _save_asset(sc)
    unreal.log("[audio_stage2b] SConc_PlayerWeapon 已保存 (max_count=4)")
    return sc


def import_new_sfx_wavs():
    sc_feedback = unreal.load_asset(f"{MIX_PKG}/SC_SFX_Feedback")
    sc_weapon = unreal.load_asset(f"{MIX_PKG}/SC_SFX_PlayerWeapon")
    sc_world = unreal.load_asset(f"{MIX_PKG}/SC_SFX_CombatWorld")

    specs = [
        ("SFX_Fire_Shotgun_01.wav", "Weapons", sc_weapon, False),
        ("SFX_Fire_Rocket_01.wav", "Weapons", sc_weapon, False),
        ("SFX_HitMarker_Normal_01.wav", "UI", sc_feedback, False),
        ("SFX_KillConfirm_01.wav", "UI", sc_feedback, False),
        ("SFX_KillConfirm_02.wav", "UI", sc_feedback, False),
        ("SFX_KillConfirm_03.wav", "UI", sc_feedback, False),
        ("SFX_KillConfirm_04.wav", "UI", sc_feedback, False),
        ("SFX_Dash_Ready_01.wav", "UI", sc_feedback, False),
        ("SFX_Slide_Concrete_Loop.wav", "Surface", sc_world, True),
        ("SFX_Slide_Default_Loop.wav", "Surface", sc_world, True),
    ]

    eal = unreal.EditorAssetLibrary
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    tasks = []
    meta = {}

    for fname, subpkg, sc_obj, is_loop in specs:
        src = os.path.join(PROC_ROOT, fname)
        if not os.path.isfile(src):
            raise FileNotFoundError(
                f"[audio_stage2b] 缺少预处理 WAV: {src}，请先运行 Scripts/preprocess_raw_sfx.py"
            )
        asset_name = os.path.splitext(fname)[0]
        dest_pkg = f"{SFX_ROOT}/{subpkg}"
        dest_path = f"{dest_pkg}/{asset_name}"
        meta[asset_name] = (dest_path, sc_obj, is_loop)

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
    for asset_name, (dest_path, sc_obj, is_loop) in meta.items():
        sw = unreal.load_asset(dest_path)
        if not sw or not isinstance(sw, unreal.SoundWave):
            raise RuntimeError(f"[audio_stage2b] 加载导入后的 SoundWave 失败: {dest_path}")
        sw.set_editor_property("looping", bool(is_loop))
        if is_loop:
            sw.set_editor_property("virtualization_mode", unreal.VirtualizationMode.PLAY_WHEN_SILENT)
        if sc_obj:
            sw.set_editor_property("sound_class_object", sc_obj)
        _save_asset(sw)
        waves[asset_name] = sw

    unreal.log(f"[audio_stage2b] 已导入并配置 {len(waves)} 个新 SoundWave 资产")
    return waves


def _make_row(event_type, surface_type, sounds, atten=None, conc=None, vol=1.0, pmin=0.95, pmax=1.05, is_2d=False, hint=""):
    entry = unreal.GASFeedbackEntry()
    entry.set_editor_property("sound_variations", list(sounds))
    if atten:
        entry.set_editor_property("attenuation_override", atten)
    if conc:
        entry.set_editor_property("concurrency_override", conc)
    entry.set_editor_property("volume_multiplier", float(vol))
    entry.set_editor_property("pitch_min", float(pmin))
    entry.set_editor_property("pitch_max", float(pmax))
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
    row.set_editor_property("pending_hint", hint)
    return row


def _row_key(row):
    ev = row.get_editor_property("event_type")
    sf = row.get_editor_property("surface_type")
    return (int(ev.value), int(sf.value))


def update_feedback_master(waves, sconc_player_weapon):
    da_lib = unreal.load_asset(DA_PATH)
    if not da_lib:
        raise RuntimeError(f"[audio_stage2b] 未找到 {DA_PATH}，请先运行 setup_audio_stage2a.py")

    ev_enum = getattr(unreal, "GASFeedbackEvent", None)
    if not ev_enum:
        raise RuntimeError("[audio_stage2b] 缺少 GASFeedbackEvent C++ 枚举反射，请先编译 GASEditor。")

    sa_weapon = unreal.load_asset(f"{MIX_PKG}/SA_Weapon")
    sa_footstep = unreal.load_asset(f"{MIX_PKG}/SA_Footstep")
    sconc_hit = unreal.load_asset(f"{MIX_PKG}/SConc_HitMarker")
    sconc_foot = unreal.load_asset(f"{MIX_PKG}/SConc_Footstep")

    surf_default = unreal.PhysicalSurface.SURFACE_TYPE_DEFAULT
    surf_concrete = _resolve_physical_surface(1, ("CONCRETE",))

    existing_rows = list(da_lib.get_editor_property("rows"))

    # 为现有玩家武器开火行挂载 4 路并发限制
    weapon_fire_vals = {
        int(ev_enum.WEAPON_FIRE_LIGHT.value),
        int(ev_enum.WEAPON_FIRE_MED.value),
        int(ev_enum.WEAPON_FIRE_HEAVY.value),
    }
    for row in existing_rows:
        if int(row.get_editor_property("event_type").value) in weapon_fire_vals:
            ent = row.get_editor_property("entry")
            ent.set_editor_property("concurrency_override", sconc_player_weapon)
            row.set_editor_property("entry", ent)

    upserts = [
        _make_row(
            ev_enum.HIT_MARKER_NORMAL,
            surf_default,
            [waves["SFX_HitMarker_Normal_01"]],
            conc=sconc_hit,
            vol=0.90,
            pmin=0.96,
            pmax=1.04,
            is_2d=True,
        ),
        _make_row(
            ev_enum.KILL_CONFIRM,
            surf_default,
            [
                waves["SFX_KillConfirm_01"],
                waves["SFX_KillConfirm_02"],
                waves["SFX_KillConfirm_03"],
                waves["SFX_KillConfirm_04"],
            ],
            conc=sconc_hit,
            vol=1.0,
            pmin=0.97,
            pmax=1.03,
            is_2d=True,
        ),
        _make_row(
            ev_enum.SLIDE_LOOP,
            surf_concrete,
            [waves["SFX_Slide_Concrete_Loop"]],
            atten=sa_footstep,
            conc=sconc_foot,
            vol=0.80,
            pmin=0.96,
            pmax=1.04,
        ),
        _make_row(
            ev_enum.SLIDE_LOOP,
            surf_default,
            [waves["SFX_Slide_Default_Loop"]],
            atten=sa_footstep,
            conc=sconc_foot,
            vol=0.75,
            pmin=0.96,
            pmax=1.04,
        ),
        _make_row(
            ev_enum.WALL_SLIDE_LOOP,
            surf_default,
            [waves["SFX_Slide_Concrete_Loop"]],
            atten=sa_footstep,
            conc=sconc_foot,
            vol=0.70,
            pmin=1.02,
            pmax=1.08,
        ),
    ]

    # 检测新增 C++ 枚举项（需已执行 Live Coding Ctrl+Alt+F11）
    ev_shotgun = getattr(ev_enum, "WEAPON_FIRE_SHOTGUN", None)
    ev_rocket = getattr(ev_enum, "WEAPON_FIRE_ROCKET", None)
    ev_dash_ready = getattr(ev_enum, "DASH_READY", None)

    missing_enums = []
    if ev_shotgun is not None:
        upserts.append(
            _make_row(
                ev_shotgun,
                surf_default,
                [waves["SFX_Fire_Shotgun_01"]],
                atten=sa_weapon,
                conc=sconc_player_weapon,
                vol=1.05,
                pmin=0.94,
                pmax=1.06,
            )
        )
    else:
        missing_enums.append("WeaponFire_Shotgun")

    if ev_rocket is not None:
        upserts.append(
            _make_row(
                ev_rocket,
                surf_default,
                [waves["SFX_Fire_Rocket_01"]],
                atten=sa_weapon,
                conc=sconc_player_weapon,
                vol=1.10,
                pmin=0.95,
                pmax=1.04,
            )
        )
    else:
        missing_enums.append("WeaponFire_Rocket")

    if ev_dash_ready is not None:
        upserts.append(
            _make_row(
                ev_dash_ready,
                surf_default,
                [waves["SFX_Dash_Ready_01"]],
                conc=sconc_hit,
                vol=0.85,
                pmin=0.98,
                pmax=1.02,
                is_2d=True,
            )
        )
    else:
        missing_enums.append("DashReady")

    upsert_map = {_row_key(r): r for r in upserts}
    merged = []
    seen_keys = set()
    for r in existing_rows:
        rk = _row_key(r)
        if rk in upsert_map:
            merged.append(upsert_map[rk])
            seen_keys.add(rk)
        else:
            merged.append(r)
    for rk, r in upsert_map.items():
        if rk not in seen_keys:
            merged.append(r)

    da_lib.set_editor_property("rows", merged)
    try:
        da_lib.refresh_row_titles()
    except Exception:
        pass
    _save_asset(da_lib)
    unreal.log(f"[audio_stage2b] 已更新并保存 {DA_PATH}（共 {len(merged)} 行）")

    if missing_enums:
        unreal.log_warning(
            f"[audio_stage2b] 以下新增枚举尚未通过 Live Coding 生效，暂未写入 DA_Feedback_Master：{missing_enums}。"
            "请在编辑器按 Ctrl+Alt+F11 编译 C++ 后重新执行一次本脚本即可自动补齐！"
        )


def run():
    sconc_weapon = ensure_player_weapon_concurrency()
    waves = import_new_sfx_wavs()
    update_feedback_master(waves, sconc_weapon)
    unreal.log("[audio_stage2b] 全部新音频导入与配置完成！")


# UE 5.8 Python 规范：末尾直接调用 run()
run()
