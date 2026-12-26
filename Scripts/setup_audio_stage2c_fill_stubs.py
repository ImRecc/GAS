"""
UE 5.8 Audio Stub Fill Script (Scripts/setup_audio_stage2c_fill_stubs.py)

Imports all 24 preprocessed mono 48kHz WAV files from D:/UE5/GAS/rawAssets/_processed/
and merges them into /Game/Core/Audio/DA_Feedback_Master (preserving existing sounds
on Land|Metal and Land|Water, attaching NS_ImpactSparks_Armor to Impact|Metal & EnemyArmor).

Run inside Unreal Editor Python console:
exec(open(r"D:/UE5/GAS/Scripts/setup_audio_stage2c_fill_stubs.py", encoding="utf-8").read())
"""

import os
import unreal


PROC_ROOT = r"D:\UE5\GAS\rawAssets\_processed"
AUDIO_ROOT = "/Game/Core/Audio"
MIX_PKG = f"{AUDIO_ROOT}/Mix"
SFX_ROOT = f"{AUDIO_ROOT}/SFX"
DA_PATH = f"{AUDIO_ROOT}/DA_Feedback_Master"
VFX_ARMOR_SPARKS = "/Game/Core/VFX/NS_ImpactSparks_Armor"


def _save_asset(obj_or_path):
    path = obj_or_path if isinstance(obj_or_path, str) else obj_or_path.get_path_name().split(".")[0]
    unreal.EditorAssetLibrary.save_asset(path, only_if_is_dirty=False)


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
    raise RuntimeError(f"[audio_stage2c] 未找到 PhysicalSurface 索引 {idx}")


def import_stage2c_wavs():
    sc_feedback = unreal.load_asset(f"{MIX_PKG}/SC_SFX_Feedback")
    sc_weapon = unreal.load_asset(f"{MIX_PKG}/SC_SFX_PlayerWeapon")
    sc_world = unreal.load_asset(f"{MIX_PKG}/SC_SFX_CombatWorld")

    specs = [
        # Surface
        ("SFX_Footstep_Water_01.wav", "Surface", sc_world),
        ("SFX_Footstep_Water_02.wav", "Surface", sc_world),
        ("SFX_Footstep_Water_03.wav", "Surface", sc_world),
        ("SFX_Footstep_Water_04.wav", "Surface", sc_world),
        ("SFX_Land_Concrete_01.wav", "Surface", sc_world),
        ("SFX_Land_Metal_02.wav", "Surface", sc_world),
        ("SFX_Land_Metal_03.wav", "Surface", sc_world),
        ("SFX_Land_Water_02.wav", "Surface", sc_world),
        # Combat Impacts
        ("SFX_Impact_Default_01.wav", "Combat", sc_world),
        ("SFX_Impact_Concrete_01.wav", "Combat", sc_world),
        ("SFX_Impact_Concrete_02.wav", "Combat", sc_world),
        ("SFX_Impact_Metal_01.wav", "Combat", sc_world),
        ("SFX_Impact_Metal_02.wav", "Combat", sc_world),
        ("SFX_Impact_Metal_03.wav", "Combat", sc_world),
        ("SFX_Impact_EnemyArmor_01.wav", "Combat", sc_world),
        ("SFX_Impact_EnemyArmor_02.wav", "Combat", sc_world),
        ("SFX_Enemy_Roar_01.wav", "Combat", sc_world),
        ("SFX_Enemy_Roar_02.wav", "Combat", sc_world),
        # UI / Player Feedback
        ("SFX_PlayerHurt_01.wav", "UI", sc_feedback),
        ("SFX_PlayerHurt_02.wav", "UI", sc_feedback),
        ("SFX_Pickup_Ammo_01.wav", "UI", sc_feedback),
        # Weapons
        ("SFX_Weapon_DryFire_01.wav", "Weapons", sc_weapon),
        ("SFX_Weapon_DryFire_02.wav", "Weapons", sc_weapon),
        # World
        ("SFX_HeavyDoor_01.wav", "World", sc_world),
    ]

    eal = unreal.EditorAssetLibrary
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    tasks = []
    meta = {}

    for fname, subpkg, sc_obj in specs:
        src = os.path.join(PROC_ROOT, fname)
        if not os.path.isfile(src):
            raise FileNotFoundError(
                f"[audio_stage2c] 缺少预处理 WAV: {src}，请先运行 Scripts/preprocess_raw_sfx_stage2c.py"
            )
        asset_name = os.path.splitext(fname)[0]
        dest_pkg = f"{SFX_ROOT}/{subpkg}"
        dest_path = f"{dest_pkg}/{asset_name}"
        meta[asset_name] = (dest_path, sc_obj)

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
    for asset_name, (dest_path, sc_obj) in meta.items():
        sw = unreal.load_asset(dest_path)
        if not sw or not isinstance(sw, unreal.SoundWave):
            raise RuntimeError(f"[audio_stage2c] 加载导入后的 SoundWave 失败: {dest_path}")
        sw.set_editor_property("looping", False)
        if sc_obj:
            sw.set_editor_property("sound_class_object", sc_obj)
        _save_asset(sw)
        waves[asset_name] = sw

    unreal.log(f"[audio_stage2c] 已导入并保存 {len(waves)} 个 SoundWave 资产")
    return waves


def _make_row(
    event_type,
    surface_type,
    sounds,
    atten=None,
    conc=None,
    vfx=None,
    vol=1.0,
    pmin=0.95,
    pmax=1.05,
    is_2d=False,
    hint="",
):
    entry = unreal.GASFeedbackEntry()
    entry.set_editor_property("sound_variations", list(sounds))
    if atten:
        entry.set_editor_property("attenuation_override", atten)
    if conc:
        entry.set_editor_property("concurrency_override", conc)
    if vfx:
        entry.set_editor_property("vfx", vfx)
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


def _merge_unique_sounds(existing_row, new_sounds):
    merged = []
    seen = set()
    if existing_row is not None:
        old_entry = existing_row.get_editor_property("entry")
        for s in list(old_entry.get_editor_property("sound_variations") or []):
            if s:
                p = s.get_path_name()
                if p not in seen:
                    merged.append(s)
                    seen.add(p)
    for s in new_sounds:
        if s:
            p = s.get_path_name()
            if p not in seen:
                merged.append(s)
                seen.add(p)
    return merged


def update_feedback_master(waves):
    da_lib = unreal.load_asset(DA_PATH)
    if not da_lib:
        raise RuntimeError(f"[audio_stage2c] 未找到 {DA_PATH}，请先确认 Stage 2A 已执行。")

    ev_enum = getattr(unreal, "GASFeedbackEvent", None)
    if not ev_enum:
        raise RuntimeError("[audio_stage2c] 缺少 GASFeedbackEvent 枚举反射，请先 Live Coding 编译 C++。")

    sa_weapon = unreal.load_asset(f"{MIX_PKG}/SA_Weapon")
    sa_footstep = unreal.load_asset(f"{MIX_PKG}/SA_Footstep")
    sconc_hit = unreal.load_asset(f"{MIX_PKG}/SConc_HitMarker")
    sconc_foot = unreal.load_asset(f"{MIX_PKG}/SConc_Footstep")
    sconc_world = unreal.load_asset(f"{MIX_PKG}/SConc_CombatWorld")
    vfx_armor = unreal.load_asset(VFX_ARMOR_SPARKS)

    surf_default = unreal.PhysicalSurface.SURFACE_TYPE_DEFAULT
    surf_concrete = _resolve_physical_surface(1, ("CONCRETE",))
    surf_metal = _resolve_physical_surface(2, ("METAL",))
    surf_water = _resolve_physical_surface(3, ("WATER",))
    surf_armor = _resolve_physical_surface(4, ("ENEMY_ARMOR", "ENEMYARMOR"))

    existing_rows = list(da_lib.get_editor_property("rows") or [])
    existing_by_key = {_row_key(r): r for r in existing_rows}

    upserts = []
    missing_enums = []

    def get_ev(name):
        return getattr(ev_enum, name, None)

    ev_footstep = get_ev("FOOTSTEP")
    ev_land = get_ev("LAND")
    ev_impact = get_ev("IMPACT")
    ev_hurt = get_ev("PLAYER_HURT")
    ev_dry_fire = get_ev("WEAPON_DRY_FIRE")
    ev_pickup_ammo = get_ev("PICKUP_AMMO")
    ev_roar = get_ev("ENEMY_ROAR")
    ev_heavy_door = get_ev("HEAVY_DOOR")

    if ev_footstep is not None:
        upserts.append(_make_row(
            ev_footstep,
            surf_water,
            [waves[f"SFX_Footstep_Water_0{i}"] for i in range(1, 5)],
            atten=sa_footstep,
            conc=sconc_foot,
            vol=0.95,
            pmin=0.92,
            pmax=1.08,
        ))

    if ev_land is not None:
        upserts.append(_make_row(
            ev_land,
            surf_default,
            [waves["SFX_Land_Concrete_01"]],
            atten=sa_footstep,
            conc=sconc_foot,
            vol=1.0,
            pmin=0.92,
            pmax=1.06,
        ))
        upserts.append(_make_row(
            ev_land,
            surf_concrete,
            [waves["SFX_Land_Concrete_01"]],
            atten=sa_footstep,
            conc=sconc_foot,
            vol=1.0,
            pmin=0.92,
            pmax=1.06,
        ))
        land_metal_key = (int(ev_land.value), int(surf_metal.value))
        upserts.append(_make_row(
            ev_land,
            surf_metal,
            _merge_unique_sounds(
                existing_by_key.get(land_metal_key),
                [waves["SFX_Land_Metal_02"], waves["SFX_Land_Metal_03"]],
            ),
            atten=sa_footstep,
            conc=sconc_foot,
            vol=1.0,
            pmin=0.92,
            pmax=1.06,
        ))
        land_water_key = (int(ev_land.value), int(surf_water.value))
        upserts.append(_make_row(
            ev_land,
            surf_water,
            _merge_unique_sounds(
                existing_by_key.get(land_water_key),
                [waves["SFX_Land_Water_02"]],
            ),
            atten=sa_footstep,
            conc=sconc_foot,
            vol=1.0,
            pmin=0.92,
            pmax=1.06,
        ))

    if ev_impact is not None:
        upserts.append(_make_row(
            ev_impact,
            surf_default,
            [waves["SFX_Impact_Default_01"]],
            atten=sa_weapon,
            conc=sconc_world,
            vol=0.95,
            pmin=0.90,
            pmax=1.10,
        ))
        upserts.append(_make_row(
            ev_impact,
            surf_concrete,
            [waves["SFX_Impact_Concrete_01"], waves["SFX_Impact_Concrete_02"]],
            atten=sa_weapon,
            conc=sconc_world,
            vol=0.95,
            pmin=0.90,
            pmax=1.10,
        ))
        upserts.append(_make_row(
            ev_impact,
            surf_metal,
            [waves["SFX_Impact_Metal_01"], waves["SFX_Impact_Metal_02"], waves["SFX_Impact_Metal_03"]],
            atten=sa_weapon,
            conc=sconc_world,
            vfx=vfx_armor,
            vol=0.95,
            pmin=0.90,
            pmax=1.10,
        ))
        upserts.append(_make_row(
            ev_impact,
            surf_armor,
            [waves["SFX_Impact_EnemyArmor_01"], waves["SFX_Impact_EnemyArmor_02"]],
            atten=sa_weapon,
            conc=sconc_world,
            vfx=vfx_armor,
            vol=0.95,
            pmin=0.90,
            pmax=1.10,
        ))

    if ev_hurt is not None:
        upserts.append(_make_row(
            ev_hurt,
            surf_default,
            [waves["SFX_PlayerHurt_01"], waves["SFX_PlayerHurt_02"]],
            conc=sconc_hit,
            vol=0.95,
            pmin=0.95,
            pmax=1.05,
            is_2d=True,
        ))

    if ev_dry_fire is not None:
        upserts.append(_make_row(
            ev_dry_fire,
            surf_default,
            [waves["SFX_Weapon_DryFire_01"], waves["SFX_Weapon_DryFire_02"]],
            conc=sconc_hit,
            vol=0.90,
            pmin=0.96,
            pmax=1.04,
            is_2d=True,
        ))
    else:
        missing_enums.append("WeaponDryFire")

    if ev_pickup_ammo is not None:
        upserts.append(_make_row(
            ev_pickup_ammo,
            surf_default,
            [waves["SFX_Pickup_Ammo_01"]],
            conc=sconc_hit,
            vol=0.95,
            pmin=0.98,
            pmax=1.03,
            is_2d=True,
        ))
    else:
        missing_enums.append("PickupAmmo")

    if ev_roar is not None:
        upserts.append(_make_row(
            ev_roar,
            surf_default,
            [waves["SFX_Enemy_Roar_01"], waves["SFX_Enemy_Roar_02"]],
            atten=sa_weapon,
            conc=sconc_world,
            vol=0.85,
            pmin=0.92,
            pmax=1.08,
        ))

    if ev_heavy_door is not None:
        upserts.append(_make_row(
            ev_heavy_door,
            surf_default,
            [waves["SFX_HeavyDoor_01"]],
            atten=sa_weapon,
            conc=sconc_world,
            vol=1.0,
            pmin=0.96,
            pmax=1.04,
        ))

    ev_slide_loop = get_ev("SLIDE_LOOP")
    upsert_map = {_row_key(r): r for r in upserts}
    merged = []
    seen_keys = set()
    for r in existing_rows:
        rk = _row_key(r)
        if rk in upsert_map:
            merged.append(upsert_map[rk])
            seen_keys.add(rk)
        else:
            if (
                ev_slide_loop is not None
                and int(r.get_editor_property("event_type").value) == int(ev_slide_loop.value)
                and int(r.get_editor_property("surface_type").value) != int(surf_default.value)
            ):
                ent = r.get_editor_property("entry")
                snds = list(ent.get_editor_property("sound_variations") or [])
                vfx_obj = ent.get_editor_property("vfx")
                if not any(snds) and not vfx_obj:
                    continue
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
    unreal.log(f"[audio_stage2c] 已更新并保存 {DA_PATH}（共 {len(merged)} 行，本次写入 {len(upsert_map)} 行）")

    if missing_enums:
        unreal.log_warning(
            f"[audio_stage2c] 以下枚举尚未通过 Live Coding 生效，暂未写入 DA_Feedback_Master：{missing_enums}。"
            "请按 Ctrl+Alt+F11 完成 C++ Live Coding 后再次运行本脚本。"
        )


def run():
    waves = import_stage2c_wavs()
    update_feedback_master(waves)
    unreal.log("[audio_stage2c] Stage 2C 音频与粒子闭环配置完成！")


run()
