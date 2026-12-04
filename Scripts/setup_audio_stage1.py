"""
UE 5.8 音频系统 Stage 1 一键导入、混音总线搭建、MetaSound 生成与蓝图巡检脚本
(Scripts/setup_audio_stage1.py)

功能：
1. 在 /Game/Core/Audio/Mix/ 创建 SC_Master + 5 条子 SoundClass 与对应 SoundSubmix 骨架；
2. 从 D:/UE5/GAS/rawAssets/ 规范化批量导入 6 个音乐分轨 WAV（自动跳过纯静音 vocals）与 2 个风声底床 WAV，
   自动配置 Looping=True、VirtualizationMode=PlayWhenSilent 及对应 SoundClass；
3. 使用 UMetaSoundBuilderSubsystem + UMetaSoundEditorSubsystem 程序化搭建并保存：
   - /Game/Core/Audio/Music/MSS_AdaptiveMusic（4 路 Wave Player 同步循环 + InterpTo 平滑推子 + 立体声混音 + 低通滤波）
   - /Game/Core/Audio/Ambience/MSS_Ambience_Wind（双风声错相无缝循环底床）
4. 自动填充 UGASAudioSettings（Project Settings -> Game -> GAS Audio Director）默认曲库与状态参数并持久化至 DefaultGame.ini；
5. 只读巡检 BP_EncounterManager / W_WeaponWheel_4Slot / bp_playerController，打印精确的蓝图接线函数清单。

用法：
- UE5 编辑器内运行：Tools -> Execute Python Script... -> 选择本脚本，或通过 UE MCP 执行。
"""

import os
import unreal


AUDIO_ROOT = "/Game/Core/Audio"
MIX_PKG = f"{AUDIO_ROOT}/Mix"
MUSIC_PKG = f"{AUDIO_ROOT}/Music"
AMBIENCE_PKG = f"{AUDIO_ROOT}/Ambience"

FORCE_REIMPORT_AND_REBUILD = False  # True=强制重新导入 WAV 并重建 MetaSound；False=已存在则秒速跳过

RAW_ROOT = r"D:\UE5\GAS\rawAssets"

MUSIC_IMPORT_SPECS = [
    # Track 1: normal (less distorted dark oppression)
    (
        os.path.join(RAW_ROOT, "music", "less distorted dark oppression version_tracks", "normal_.bass.wav"),
        MUSIC_PKG,
        "SW_Music_Normal_Bass",
    ),
    (
        os.path.join(RAW_ROOT, "music", "less distorted dark oppression version_tracks", "normal_.drums.wav"),
        MUSIC_PKG,
        "SW_Music_Normal_Drums",
    ),
    (
        os.path.join(RAW_ROOT, "music", "less distorted dark oppression version_tracks", "normal_.other.wav"),
        MUSIC_PKG,
        "SW_Music_Normal_Other",
    ),
    # Track 2: combat
    (
        os.path.join(RAW_ROOT, "music", "combat", "combat_.bass.wav"),
        MUSIC_PKG,
        "SW_Music_Combat_Bass",
    ),
    (
        os.path.join(RAW_ROOT, "music", "combat", "combat__drums.wav"),
        MUSIC_PKG,
        "SW_Music_Combat_Drums",
    ),
    (
        os.path.join(RAW_ROOT, "music", "combat", "combat_.other.wav"),
        MUSIC_PKG,
        "SW_Music_Combat_Other",
    ),
]

AMBIENCE_IMPORT_SPECS = [
    (os.path.join(RAW_ROOT, "ambience", "风声.wav"), AMBIENCE_PKG, "SW_Amb_Wind_01"),
    (os.path.join(RAW_ROOT, "ambience", "风声2.wav"), AMBIENCE_PKG, "SW_Amb_Wind_02"),
]

SUBMIX_BUS_NAMES = [
    "Music",
    "Ambience",
    "PlayerWeapon",
    "Feedback",
    "CombatWorld",
]

SOUND_CLASS_BUS_MAP = {
    "Music": "SC_Music",
    "Ambience": "SC_Ambience",
    "PlayerWeapon": "SC_SFX_PlayerWeapon",
    "Feedback": "SC_SFX_Feedback",
    "CombatWorld": "SC_SFX_CombatWorld",
}


def _check_ms(res, label):
    if res != unreal.MetaSoundBuilderResult.SUCCEEDED:
        raise RuntimeError(f"[setup_audio_stage1] MetaSound 操作失败: {label} (result={res})")


def _make_ms_class_name(ns: str, name: str, variant: str = ""):
    cn = unreal.MetasoundFrontendClassName()
    cn.set_editor_property("namespace", unreal.Name(ns))
    cn.set_editor_property("name", unreal.Name(name))
    cn.set_editor_property("variant", unreal.Name(variant) if variant else unreal.Name())
    return cn


def _get_or_create_asset(pkg_path: str, asset_name: str, asset_class, factory_cls):
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    eal = unreal.EditorAssetLibrary
    full_path = f"{pkg_path}/{asset_name}"
    if eal.does_asset_exist(full_path):
        loaded = unreal.load_asset(full_path)
        if loaded:
            return loaded
    eal.make_directory(pkg_path)
    factory = factory_cls()
    created = asset_tools.create_asset(asset_name, pkg_path, asset_class, factory)
    if not created:
        raise RuntimeError(f"[setup_audio_stage1] 创建资产失败: {full_path}")
    return created


def _save_asset(asset_obj_or_path):
    if isinstance(asset_obj_or_path, str):
        path = asset_obj_or_path
    else:
        path = asset_obj_or_path.get_path_name().split(".")[0]
    unreal.EditorAssetLibrary.save_asset(path, only_if_is_dirty=False)


# =============================================================================
# 1. 创建 /Game/Core/Audio/Mix/ 5 条 SoundClass + SoundSubmix 总线骨架
# =============================================================================
def build_mix_hierarchy():
    unreal.log("[setup_audio_stage1] === Step 1: 构建混音总线骨架 ===")
    submix_master = _get_or_create_asset(MIX_PKG, "Submix_Master", unreal.SoundSubmix, unreal.SoundSubmixFactory)
    sc_master = _get_or_create_asset(MIX_PKG, "SC_Master", unreal.SoundClass, unreal.SoundClassFactory)

    submixes = {"Master": submix_master}
    sound_classes = {"Master": sc_master}
    child_submix_list = []
    child_sc_list = []

    for bus in SUBMIX_BUS_NAMES:
        submix_name = f"Submix_{bus}"
        sc_name = SOUND_CLASS_BUS_MAP[bus]

        submix = _get_or_create_asset(MIX_PKG, submix_name, unreal.SoundSubmix, unreal.SoundSubmixFactory)
        sc = _get_or_create_asset(MIX_PKG, sc_name, unreal.SoundClass, unreal.SoundClassFactory)

        # 挂载 Submix 父子层级
        try:
            submix.set_editor_property("parent_submix", submix_master)
        except Exception as exc:
            unreal.log_warning(f"[setup_audio_stage1] 设置 {submix_name}.parent_submix 跳过（可在编辑器手动拖拽）: {exc}")

        # 挂载 SoundClass 父子层级与默认 Submix
        try:
            sc.set_editor_property("parent_class", sc_master)
        except Exception:
            pass

        props = sc.get_editor_property("properties")
        props.set_editor_property("default_submix", submix)
        if bus == "Music":
            props.set_editor_property("is_music", True)
        sc.set_editor_property("properties", props)

        submixes[bus] = submix
        sound_classes[bus] = sc
        child_submix_list.append(submix)
        child_sc_list.append(sc)

    try:
        submix_master.set_editor_property("child_submixes", child_submix_list)
    except Exception as exc:
        unreal.log_warning(f"[setup_audio_stage1] 设置 Submix_Master.child_submixes 跳过: {exc}")

    try:
        sc_master.set_editor_property("child_classes", child_sc_list)
    except Exception as exc:
        unreal.log_warning(f"[setup_audio_stage1] 设置 SC_Master.child_classes 跳过: {exc}")

    for asset in [submix_master, sc_master] + child_submix_list + child_sc_list:
        _save_asset(asset)

    unreal.log(f"[setup_audio_stage1] Mix 总线骨架已就绪: {len(sound_classes)} SoundClasses, {len(submixes)} Submixes")
    return sound_classes, submixes


# =============================================================================
# 2. 批量导入 8 个有效 WAV 并统一配置 Looping / PlayWhenSilent / SoundClass
# =============================================================================
def _import_wav_list(specs, sound_class):
    eal = unreal.EditorAssetLibrary
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    tasks = []
    expected_paths = []

    for src_file, dest_pkg, dest_name in specs:
        dest_path = f"{dest_pkg}/{dest_name}"
        expected_paths.append(dest_path)
        if not FORCE_REIMPORT_AND_REBUILD and eal.does_asset_exist(dest_path):
            continue
        if not os.path.isfile(src_file):
            raise FileNotFoundError(f"[setup_audio_stage1] 找不到源音频文件: {src_file}")
        eal.make_directory(dest_pkg)

        task = unreal.AssetImportTask()
        task.set_editor_property("filename", src_file)
        task.set_editor_property("destination_path", dest_pkg)
        task.set_editor_property("destination_name", dest_name)
        task.set_editor_property("replace_existing", True)
        task.set_editor_property("automated", True)
        task.set_editor_property("save", False)
        tasks.append(task)

    if tasks:
        asset_tools.import_asset_tasks(tasks)

    imported_waves = {}
    for path in expected_paths:
        sw = unreal.load_asset(path)
        if not sw or not isinstance(sw, unreal.SoundWave):
            raise RuntimeError(f"[setup_audio_stage1] 导入后加载 SoundWave 失败: {path}")
        need_save = (
            not bool(sw.get_editor_property("looping"))
            or sw.get_editor_property("virtualization_mode") != unreal.VirtualizationMode.PLAY_WHEN_SILENT
            or sw.get_editor_property("sound_class_object") != sound_class
        )
        if need_save:
            sw.set_editor_property("looping", True)
            sw.set_editor_property("virtualization_mode", unreal.VirtualizationMode.PLAY_WHEN_SILENT)
            sw.set_editor_property("sound_class_object", sound_class)
            _save_asset(sw)
        imported_waves[path.split("/")[-1]] = sw
        unreal.log(f"[setup_audio_stage1] 已就绪: {path}")

    return imported_waves


def import_all_audio(sound_classes):
    unreal.log("[setup_audio_stage1] === Step 2: 批量导入音乐分轨与环境风声 ===")
    music_waves = _import_wav_list(MUSIC_IMPORT_SPECS, sound_classes["Music"])
    amb_waves = _import_wav_list(AMBIENCE_IMPORT_SPECS, sound_classes["Ambience"])
    return music_waves, amb_waves


# =============================================================================
# 3. 程序化构建 MetaSound Source 资产
# =============================================================================
def _set_node_loc(ms_editor, builder, node_handle, x: float, y: float):
    try:
        res = ms_editor.set_node_location(builder, node_handle, unreal.Vector2D(x, y))
        _check_ms(res, f"set_node_location({x}, {y})")
    except Exception:
        pass


def _add_float_input_with_interp(builder, ms_builder_sub, ms_editor, name: str, default_val: float, time_out_handle, y_pos: float):
    lit_val, data_type = ms_builder_sub.create_float_meta_sound_literal(default_val)
    in_out_handle, res = builder.add_graph_input_node(unreal.Name(name), data_type, lit_val, False)
    _check_ms(res, f"add_graph_input_node({name})")

    in_node, res_find = builder.find_node_output_parent(in_out_handle)
    if res_find == unreal.MetaSoundBuilderResult.SUCCEEDED:
        _set_node_loc(ms_editor, builder, in_node, -950.0, y_pos)

    interp_node, res = builder.add_node_by_class_name(_make_ms_class_name("UE", "InterpTo", "Audio"), 1)
    _check_ms(res, f"add_node InterpTo for {name}")
    _set_node_loc(ms_editor, builder, interp_node, -620.0, y_pos)

    target_in, res = builder.find_node_input_by_name(interp_node, unreal.Name("Target"))
    _check_ms(res, f"InterpTo.Target ({name})")
    res = builder.connect_nodes(in_out_handle, target_in)
    _check_ms(res, f"connect {name} -> InterpTo.Target")

    time_in, res = builder.find_node_input_by_name(interp_node, unreal.Name("Interp Time"))
    _check_ms(res, f"InterpTo.Interp Time ({name})")
    res = builder.connect_nodes(time_out_handle, time_in)
    _check_ms(res, f"connect FadeTime -> InterpTo.Interp Time ({name})")

    val_out, res = builder.find_node_output_by_name(interp_node, unreal.Name("Value"))
    _check_ms(res, f"InterpTo.Value ({name})")
    return val_out


def build_adaptive_music_metasound(music_waves, sound_classes):
    eal = unreal.EditorAssetLibrary
    target_path = f"{MUSIC_PKG}/MSS_AdaptiveMusic"
    if not FORCE_REIMPORT_AND_REBUILD and eal.does_asset_exist(target_path):
        existing = unreal.load_asset(target_path)
        if existing:
            unreal.log(f"[setup_audio_stage1] === Step 3A: 复用已有 MSS_AdaptiveMusic ===")
            return existing

    unreal.log("[setup_audio_stage1] === Step 3A: 生成 MSS_AdaptiveMusic ===")
    if eal.does_asset_exist(target_path):
        eal.delete_asset(target_path)

    ms_builder_sub = unreal.get_engine_subsystem(unreal.MetaSoundBuilderSubsystem)
    ms_editor = unreal.get_editor_subsystem(unreal.MetaSoundEditorSubsystem)

    builder, on_play_out, on_finished_in, audio_out_inputs, res = ms_builder_sub.create_source_builder(
        unreal.Name("Builder_MSS_AdaptiveMusic"),
        unreal.MetaSoundOutputAudioFormat.STEREO,
        False,  # bIsOneShot = False (持续循环配乐)
    )
    _check_ms(res, "create_source_builder MSS_AdaptiveMusic")

    # 1) FadeTimeSec (Float) -> ConversionFloatToTime
    fade_lit, float_dt = ms_builder_sub.create_float_meta_sound_literal(1.5)
    fade_out, res = builder.add_graph_input_node(unreal.Name("FadeTimeSec"), float_dt, fade_lit, False)
    _check_ms(res, "add_graph_input FadeTimeSec")

    conv_node, res = builder.add_node_by_class_name(_make_ms_class_name("UE", "ConversionFloatToTime", ""), 1)
    _check_ms(res, "add_node ConversionFloatToTime")
    _set_node_loc(ms_editor, builder, conv_node, -780.0, 720.0)

    conv_in, res = builder.find_node_input_by_name(conv_node, unreal.Name("In"))
    _check_ms(res, "ConversionFloatToTime.In")
    res = builder.connect_nodes(fade_out, conv_in)
    _check_ms(res, "connect FadeTimeSec -> ConversionFloatToTime.In")

    conv_out, res = builder.find_node_output_by_name(conv_node, unreal.Name("Out"))
    _check_ms(res, "ConversionFloatToTime.Out")

    # 2) 4 个 Gain 与 LowPassCutoffHz 各自经过 InterpTo
    bass_gain_out = _add_float_input_with_interp(builder, ms_builder_sub, ms_editor, "BassGain", 1.0, conv_out, 180.0)
    drums_gain_out = _add_float_input_with_interp(builder, ms_builder_sub, ms_editor, "DrumsGain", 1.0, conv_out, 320.0)
    other_gain_out = _add_float_input_with_interp(builder, ms_builder_sub, ms_editor, "OtherGain", 1.0, conv_out, 460.0)
    lead_gain_out = _add_float_input_with_interp(builder, ms_builder_sub, ms_editor, "LeadGain", 0.0, conv_out, 600.0)
    lpf_cutoff_out = _add_float_input_with_interp(builder, ms_builder_sub, ms_editor, "LowPassCutoffHz", 20000.0, conv_out, 760.0)

    gain_outputs = [bass_gain_out, drums_gain_out, other_gain_out, lead_gain_out]

    # 3) Stereo Mixer (4)
    mixer_node, res = builder.add_node_by_class_name(_make_ms_class_name("AudioMixer", "Audio Mixer (Stereo, 4)", ""), 1)
    _check_ms(res, "add_node Stereo Mixer (4)")
    _set_node_loc(ms_editor, builder, mixer_node, 160.0, 80.0)

    # 4) 4 个 Wave Player (Stereo) 全部共享 On Play + Loop = True + Maintain Audio Sync = True
    stem_defs = [
        ("Wave_Bass", music_waves["SW_Music_Normal_Bass"], -420.0),
        ("Wave_Drums", music_waves["SW_Music_Normal_Drums"], -180.0),
        ("Wave_Other", music_waves["SW_Music_Normal_Other"], 60.0),
        ("Wave_Lead", None, 300.0),
    ]

    true_lit, _ = ms_builder_sub.create_bool_meta_sound_literal(True)

    for idx, (input_name, default_wave, y_pos) in enumerate(stem_defs):
        wave_lit = ms_builder_sub.create_object_meta_sound_literal(default_wave)
        wave_graph_out, res = builder.add_graph_input_node(unreal.Name(input_name), unreal.Name("WaveAsset"), wave_lit, False)
        _check_ms(res, f"add_graph_input {input_name}")

        wp_node, res = builder.add_node_by_class_name(_make_ms_class_name("UE", "Wave Player", "Stereo"), 1)
        _check_ms(res, f"add_node Wave Player ({input_name})")
        _set_node_loc(ms_editor, builder, wp_node, -280.0, y_pos)

        wp_play_in, res = builder.find_node_input_by_name(wp_node, unreal.Name("Play"))
        _check_ms(res, f"WavePlayer.Play ({idx})")
        res = builder.connect_nodes(on_play_out, wp_play_in)
        _check_ms(res, f"OnPlay -> WavePlayer[{idx}].Play")

        wp_wave_in, res = builder.find_node_input_by_name(wp_node, unreal.Name("Wave Asset"))
        _check_ms(res, f"WavePlayer.Wave Asset ({idx})")
        res = builder.connect_nodes(wave_graph_out, wp_wave_in)
        _check_ms(res, f"{input_name} -> WavePlayer[{idx}].Wave Asset")

        wp_loop_in, res = builder.find_node_input_by_name(wp_node, unreal.Name("Loop"))
        _check_ms(res, f"WavePlayer.Loop ({idx})")
        res = builder.set_node_input_default(wp_loop_in, true_lit)
        _check_ms(res, f"WavePlayer[{idx}].Loop = True")

        wp_sync_in, res = builder.find_node_input_by_name(wp_node, unreal.Name("Maintain Audio Sync"))
        if res == unreal.MetaSoundBuilderResult.SUCCEEDED:
            builder.set_node_input_default(wp_sync_in, true_lit)

        wp_out_l, res = builder.find_node_output_by_name(wp_node, unreal.Name("Out Left"))
        _check_ms(res, f"WavePlayer.Out Left ({idx})")
        wp_out_r, res = builder.find_node_output_by_name(wp_node, unreal.Name("Out Right"))
        _check_ms(res, f"WavePlayer.Out Right ({idx})")

        mix_in_l, res = builder.find_node_input_by_name(mixer_node, unreal.Name(f"In {idx} L"))
        _check_ms(res, f"Mixer.In {idx} L")
        mix_in_r, res = builder.find_node_input_by_name(mixer_node, unreal.Name(f"In {idx} R"))
        _check_ms(res, f"Mixer.In {idx} R")
        mix_gain_in, res = builder.find_node_input_by_name(mixer_node, unreal.Name(f"Gain {idx}"))
        _check_ms(res, f"Mixer.Gain {idx}")

        _check_ms(builder.connect_nodes(wp_out_l, mix_in_l), f"WP[{idx}].L -> Mixer")
        _check_ms(builder.connect_nodes(wp_out_r, mix_in_r), f"WP[{idx}].R -> Mixer")
        _check_ms(builder.connect_nodes(gain_outputs[idx], mix_gain_in), f"Gain[{idx}] -> Mixer")

    # 5) 2 个 One-Pole Low Pass Filter (Left / Right) -> Audio Out
    mix_out_l, res = builder.find_node_output_by_name(mixer_node, unreal.Name("Out L"))
    _check_ms(res, "Mixer.Out L")
    mix_out_r, res = builder.find_node_output_by_name(mixer_node, unreal.Name("Out R"))
    _check_ms(res, "Mixer.Out R")

    for ch_idx, (mix_out_handle, ch_label, lpf_y) in enumerate(
        [(mix_out_l, "L", -20.0), (mix_out_r, "R", 220.0)]
    ):
        lpf_node, res = builder.add_node_by_class_name(_make_ms_class_name("UE", "One-Pole Low Pass Filter", "Audio"), 1)
        _check_ms(res, f"add_node LPF_{ch_label}")
        _set_node_loc(ms_editor, builder, lpf_node, 520.0, lpf_y)

        lpf_in, res = builder.find_node_input_by_name(lpf_node, unreal.Name("In"))
        _check_ms(res, f"LPF_{ch_label}.In")
        lpf_freq, res = builder.find_node_input_by_name(lpf_node, unreal.Name("Cutoff Frequency"))
        _check_ms(res, f"LPF_{ch_label}.Cutoff Frequency")
        lpf_out, res = builder.find_node_output_by_name(lpf_node, unreal.Name("Out"))
        _check_ms(res, f"LPF_{ch_label}.Out")

        _check_ms(builder.connect_nodes(mix_out_handle, lpf_in), f"Mixer.Out {ch_label} -> LPF")
        _check_ms(builder.connect_nodes(lpf_cutoff_out, lpf_freq), f"Cutoff -> LPF_{ch_label}")
        _check_ms(builder.connect_nodes(lpf_out, audio_out_inputs[ch_idx]), f"LPF_{ch_label} -> AudioOut[{ch_idx}]")

    built_obj, res = ms_editor.build_to_asset(builder, "GAS", "MSS_AdaptiveMusic", MUSIC_PKG, None)
    _check_ms(res, "build_to_asset MSS_AdaptiveMusic")

    ms_asset = unreal.load_asset(target_path)
    if ms_asset:
        ms_asset.set_editor_property("sound_class_object", sound_classes["Music"])
        ms_asset.set_editor_property("virtualization_mode", unreal.VirtualizationMode.PLAY_WHEN_SILENT)
        _save_asset(ms_asset)

    unreal.log(f"[setup_audio_stage1] 已生成并保存: {target_path}")
    return ms_asset


def build_ambience_wind_metasound(amb_waves, sound_classes):
    eal = unreal.EditorAssetLibrary
    target_path = f"{AMBIENCE_PKG}/MSS_Ambience_Wind"
    if not FORCE_REIMPORT_AND_REBUILD and eal.does_asset_exist(target_path):
        existing = unreal.load_asset(target_path)
        if existing:
            unreal.log(f"[setup_audio_stage1] === Step 3B: 复用已有 MSS_Ambience_Wind ===")
            return existing

    unreal.log("[setup_audio_stage1] === Step 3B: 生成 MSS_Ambience_Wind ===")
    if eal.does_asset_exist(target_path):
        eal.delete_asset(target_path)

    ms_builder_sub = unreal.get_engine_subsystem(unreal.MetaSoundBuilderSubsystem)
    ms_editor = unreal.get_editor_subsystem(unreal.MetaSoundEditorSubsystem)

    builder, on_play_out, on_finished_in, audio_out_inputs, res = ms_builder_sub.create_source_builder(
        unreal.Name("Builder_MSS_Ambience_Wind"),
        unreal.MetaSoundOutputAudioFormat.STEREO,
        False,
    )
    _check_ms(res, "create_source_builder MSS_Ambience_Wind")

    mixer_node, res = builder.add_node_by_class_name(_make_ms_class_name("AudioMixer", "Audio Mixer (Stereo, 2)", ""), 1)
    _check_ms(res, "add_node Stereo Mixer (2)")
    _set_node_loc(ms_editor, builder, mixer_node, 220.0, 0.0)

    true_lit, _ = ms_builder_sub.create_bool_meta_sound_literal(True)

    layers = [
        (amb_waves["SW_Amb_Wind_01"], 0.0, 0.85, -140.0),
        (amb_waves["SW_Amb_Wind_02"], -1.25, 0.70, 140.0),  # 降调 -1.25 半音拉长周期，与主风声永久错相
    ]

    for idx, (wave, pitch_shift, gain_val, y_pos) in enumerate(layers):
        wp_node, res = builder.add_node_by_class_name(_make_ms_class_name("UE", "Wave Player", "Stereo"), 1)
        _check_ms(res, f"add_node Amb WavePlayer {idx}")
        _set_node_loc(ms_editor, builder, wp_node, -220.0, y_pos)

        wp_play_in, _ = builder.find_node_input_by_name(wp_node, unreal.Name("Play"))
        _check_ms(builder.connect_nodes(on_play_out, wp_play_in), f"OnPlay -> AmbWP[{idx}]")

        wp_wave_in, _ = builder.find_node_input_by_name(wp_node, unreal.Name("Wave Asset"))
        _check_ms(builder.set_node_input_default(wp_wave_in, ms_builder_sub.create_object_meta_sound_literal(wave)), f"AmbWP[{idx}].Wave")

        wp_loop_in, _ = builder.find_node_input_by_name(wp_node, unreal.Name("Loop"))
        _check_ms(builder.set_node_input_default(wp_loop_in, true_lit), f"AmbWP[{idx}].Loop")

        pitch_lit, _ = ms_builder_sub.create_float_meta_sound_literal(pitch_shift)
        wp_pitch_in, _ = builder.find_node_input_by_name(wp_node, unreal.Name("Pitch Shift"))
        _check_ms(builder.set_node_input_default(wp_pitch_in, pitch_lit), f"AmbWP[{idx}].Pitch")

        wp_out_l, _ = builder.find_node_output_by_name(wp_node, unreal.Name("Out Left"))
        wp_out_r, _ = builder.find_node_output_by_name(wp_node, unreal.Name("Out Right"))

        mix_in_l, _ = builder.find_node_input_by_name(mixer_node, unreal.Name(f"In {idx} L"))
        mix_in_r, _ = builder.find_node_input_by_name(mixer_node, unreal.Name(f"In {idx} R"))
        mix_gain, _ = builder.find_node_input_by_name(mixer_node, unreal.Name(f"Gain {idx}"))

        gain_lit, _ = ms_builder_sub.create_float_meta_sound_literal(gain_val)
        _check_ms(builder.set_node_input_default(mix_gain, gain_lit), f"AmbMixer.Gain {idx}")
        _check_ms(builder.connect_nodes(wp_out_l, mix_in_l), f"AmbWP[{idx}].L -> Mixer")
        _check_ms(builder.connect_nodes(wp_out_r, mix_in_r), f"AmbWP[{idx}].R -> Mixer")

    mix_out_l, _ = builder.find_node_output_by_name(mixer_node, unreal.Name("Out L"))
    mix_out_r, _ = builder.find_node_output_by_name(mixer_node, unreal.Name("Out R"))
    _check_ms(builder.connect_nodes(mix_out_l, audio_out_inputs[0]), "AmbMixer.Out L -> AudioOut[0]")
    _check_ms(builder.connect_nodes(mix_out_r, audio_out_inputs[1]), "AmbMixer.Out R -> AudioOut[1]")

    built_obj, res = ms_editor.build_to_asset(builder, "GAS", "MSS_Ambience_Wind", AMBIENCE_PKG, None)
    _check_ms(res, "build_to_asset MSS_Ambience_Wind")

    amb_asset = unreal.load_asset(target_path)
    if amb_asset:
        amb_asset.set_editor_property("sound_class_object", sound_classes["Ambience"])
        amb_asset.set_editor_property("virtualization_mode", unreal.VirtualizationMode.PLAY_WHEN_SILENT)
        _save_asset(amb_asset)

    unreal.log(f"[setup_audio_stage1] 已生成并保存: {target_path}")
    return amb_asset


# =============================================================================
# 4. 填充 UGASAudioSettings 并持久化至 DefaultGame.ini
# =============================================================================
def configure_audio_settings(music_waves, ms_music, ms_amb):
    unreal.log("[setup_audio_stage1] === Step 4: 写入 GAS Audio Director 项目设置 ===")
    settings_cls = getattr(unreal, "GASAudioSettings", None)
    if not settings_cls:
        unreal.log_warning(
            "[setup_audio_stage1] 未检测到 unreal.GASAudioSettings！请先保存当前资产并重启一次 UE 编辑器以加载最新 UnrealEditor-GAS 模块，然后再重跑本脚本或直接在 Project Settings 中填写。"
        )
        return False

    settings = unreal.get_default_object(settings_cls)
    settings.set_editor_property("default_music_template", ms_music)
    settings.set_editor_property("default_ambience_bed", ms_amb)
    settings.set_editor_property("auto_play_default_music_on_begin_play", True)
    settings.set_editor_property("auto_play_ambience_on_begin_play", True)
    settings.set_editor_property("default_track_index", 0)
    settings.set_editor_property("initial_music_state", unreal.GASMusicState.EXPLORE)
    settings.set_editor_property("default_ambience_volume", 0.65)
    settings.set_editor_property("default_crossfade_seconds", 2.0)

    # 针对 normal 前奏 (0~18s) 轻柔且无鼓点的特点，微调 Explore 混音确保开局清晰可闻
    explore_mix = settings.get_editor_property("explore_mix")
    explore_mix.set_editor_property("bass_gain", 0.85)
    explore_mix.set_editor_property("drums_gain", 0.0)
    explore_mix.set_editor_property("other_gain", 0.85)
    explore_mix.set_editor_property("lead_gain", 0.0)
    explore_mix.set_editor_property("low_pass_cutoff_hz", 3200.0)
    explore_mix.set_editor_property("master_volume", 0.95)
    explore_mix.set_editor_property("transition_time_sec", 2.0)
    settings.set_editor_property("explore_mix", explore_mix)

    track_normal = unreal.GASMusicTrackEntry()
    track_normal.set_editor_property("track_id", unreal.Name("Track_Normal"))
    track_normal.set_editor_property("bass_wave", music_waves["SW_Music_Normal_Bass"])
    track_normal.set_editor_property("drums_wave", music_waves["SW_Music_Normal_Drums"])
    track_normal.set_editor_property("other_wave", music_waves["SW_Music_Normal_Other"])
    track_normal.set_editor_property("has_lead_stem", False)
    track_normal.set_editor_property("track_volume_multiplier", 0.85)

    track_combat = unreal.GASMusicTrackEntry()
    track_combat.set_editor_property("track_id", unreal.Name("Track_Combat"))
    track_combat.set_editor_property("bass_wave", music_waves["SW_Music_Combat_Bass"])
    track_combat.set_editor_property("drums_wave", music_waves["SW_Music_Combat_Drums"])
    track_combat.set_editor_property("other_wave", music_waves["SW_Music_Combat_Other"])
    track_combat.set_editor_property("has_lead_stem", False)
    track_combat.set_editor_property("track_volume_multiplier", 0.85)

    settings.set_editor_property("music_tracks", [track_normal, track_combat])

    saved_ini = False
    for method_name in ("try_update_default_config_file", "save_config"):
        fn = getattr(settings, method_name, None)
        if callable(fn):
            try:
                fn()
                saved_ini = True
            except Exception as exc:
                unreal.log_warning(f"[setup_audio_stage1] {method_name} 调用异常: {exc}")

    unreal.log(f"[setup_audio_stage1] GAS Audio Director 配置已应用 (saved_ini={saved_ini})。")
    return True


# =============================================================================
# 5. 只读巡检蓝图结构（为下一步接线提供精确函数/事件名）
# =============================================================================
def inspect_target_blueprints():
    unreal.log("[setup_audio_stage1] === Step 5: 只读巡检关键蓝图事件/函数 ===")
    bp_paths = [
        "/Game/bps/levelMap/BP_EncounterManager",
        "/Game/Core/UI/WeaponWheel/W_WeaponWheel_4Slot",
        "/Game/Core/UI/oldWeaponWheel/oldW_weaponWheel_v2",
        "/Game/bps/bp_playerController",
    ]
    for path in bp_paths:
        if not unreal.EditorAssetLibrary.does_asset_exist(path):
            unreal.log(f"[BP_INSPECT] 未找到: {path}")
            continue
        bp = unreal.load_asset(path)
        gen_cls = bp.generated_class() if hasattr(bp, "generated_class") else None
        unreal.log(f"[BP_INSPECT] === {path} (class={bp.get_class().get_name()}, gen={gen_cls.get_name() if gen_cls else 'None'}) ===")
        if gen_cls:
            try:
                cdo = unreal.get_default_object(gen_cls)
                callables = [
                    name for name in dir(cdo)
                    if not name.startswith("_")
                    and any(k in name.lower() for k in ("wave", "encounter", "wheel", "open", "close", "start", "clear", "victory", "music", "audio", "toggle"))
                ]
                unreal.log(f"  匹配字段/方法: {callables[:40]}")
            except Exception as exc:
                unreal.log_warning(f"  读取 CDO 失败: {exc}")

        for graph_prop in ("ubergraph_pages", "function_graphs"):
            try:
                graphs = bp.get_editor_property(graph_prop) or []
                for g in graphs:
                    g_name = g.get_name() if hasattr(g, "get_name") else str(g)
                    nodes = []
                    try:
                        nodes = g.get_editor_property("nodes") or []
                    except Exception:
                        pass
                    node_summaries = []
                    for n in nodes:
                        cls_name = n.get_class().get_name()
                        if any(t in cls_name for t in ("CustomEvent", "FunctionEntry", "Event", "CallFunction")):
                            try:
                                title = n.get_editor_property("custom_function_name")
                            except Exception:
                                title = None
                            if not title:
                                title = n.get_name()
                            node_summaries.append(f"{cls_name}:{title}")
                    unreal.log(f"  Graph[{graph_prop}]: {g_name} -> {node_summaries[:30]}")
            except Exception:
                pass


def run():
    sound_classes, _ = build_mix_hierarchy()
    music_waves, amb_waves = import_all_audio(sound_classes)
    ms_music = build_adaptive_music_metasound(music_waves, sound_classes)
    ms_amb = build_ambience_wind_metasound(amb_waves, sound_classes)
    configure_audio_settings(music_waves, ms_music, ms_amb)
    inspect_target_blueprints()
    unreal.log("[setup_audio_stage1] 全部执行完成！可直接进 PIE 试听 Explore + 双风声底床，并在 Output Log 查看蓝图巡检结果。")


if __name__ == "__main__":
    run()
