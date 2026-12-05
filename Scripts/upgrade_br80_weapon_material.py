"""
UE 5.8 武器材质升级脚本 (upgrade_br80_weapon_material.py)

针对 /Game/customMaterials/weapon_heavyAuto/heavyAuto_noUpGrip/StaticMeshes/SKM_heavyAuto_noUpGrip
执行“贴图防糊锐化 + 微金属细节增强 + 自动抠青色散热窗 & 动态越射越亮 (HeatGlow / OverchargeProgress)”升级：
1. 贴图防糊与显存保护：
   - BaseColor / Normal：NeverStream=True，MipGenSettings=TMGS_Sharpen3，超过 2048 分辨率限制为 MaxTextureSize=2048。
   - RM（glTF R=AO / G=Roughness / B=Metallic）：NeverStream=True，MaxTextureSize=2048（不做锐化，避免金属度/粗糙度边缘振铃）。
2. 无损新建专用母材质 M_HeavyAuto_WeaponMaster：
   - 完整保留原 glTF PBR 贴图通路（BaseColor / Metallic / Roughness / Normal / AO）。
   - 接入平铺微磨砂法线 T_Base_Tile_DetailNormal（暴露 MicroDetailStrength=0.25, MicroDetailTiling=32.0），
     通过 BlendAngleCorrectedNormals 叠加微法线，并驱动轻微粗糙度起伏消除近景发软。
   - 从 BaseColor 提取 (B - R) -> SmoothStep(VentMaskMin=0.035, VentMaskMax=0.14) 自动抠出青色散热窗遮罩。
   - 自发光强度 = Max(0, HeatGlow + Saturate(OverchargeProgress) * OverchargeGlowBoost)，
     乘以 OverheatColor(0.05, 0.85, 1.0) 与散热窗遮罩接入 Emissive Color。
3. 将原材质实例 tripo_material_d4e4e79f-ee39-405f-b365-f61ffa22faa7 的 Parent 重定向到
   M_HeavyAuto_WeaponMaster，回填原 3 张 PBR 贴图与可调参数，不改动网格与蓝图引用路径。

运行方式（UE 5.8 Output Log 切到 Python）：
exec(open(r"D:/UE5/GAS/Scripts/upgrade_br80_weapon_material.py", encoding="utf-8").read())
"""

import unreal


mel = unreal.MaterialEditingLibrary
eal = unreal.EditorAssetLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()

SKM_PATH = "/Game/customMaterials/weapon_heavyAuto/heavyAuto_noUpGrip/StaticMeshes/SKM_heavyAuto_noUpGrip"
MAT_PKG = "/Game/customMaterials/weapon_heavyAuto/heavyAuto_noUpGrip/Materials"
MASTER_MAT_NAME = "M_HeavyAuto_WeaponMaster"
MASTER_MAT_PATH = f"{MAT_PKG}/{MASTER_MAT_NAME}"
WEAPON_MI_PATH = f"{MAT_PKG}/tripo_material_d4e4e79f-ee39-405f-b365-f61ffa22faa7"

DEFAULT_BASECOLOR_PATH = "/Game/customMaterials/weapon_heavyAuto/heavyAuto_noUpGrip/Textures/7671b202-0ecf-4560-9f04-7c1178aa0ec6_basecolor"
DEFAULT_NORMAL_PATH = "/Game/customMaterials/weapon_heavyAuto/heavyAuto_noUpGrip/Textures/7671b202-0ecf-4560-9f04-7c1178aa0ec6_normal"
DEFAULT_RM_PATH = "/Game/customMaterials/weapon_heavyAuto/heavyAuto_noUpGrip/Textures/7671b202-0ecf-4560-9f04-7c1178aa0ec6_rm"

DETAIL_NORMAL_PATH = "/Engine/Engine_MI_Shaders/T_Base_Tile_DetailNormal"
BLEND_NORMAL_MF_PATH = "/Engine/Functions/Engine_MaterialFunctions02/Utility/BlendAngleCorrectedNormals"


def _resolve_enum(enum_cls, target_name):
    key = target_name.replace("_", "").lower()
    for attr in dir(enum_cls):
        if attr.replace("_", "").lower() == key:
            return getattr(enum_cls, attr)
    raise AttributeError(f"{enum_cls.__name__} 中未找到枚举项: {target_name}")


def _wire(src, src_out, dst, dst_in):
    ok = mel.connect_material_expressions(src, src_out, dst, dst_in)
    if not ok:
        raise RuntimeError(
            f"材质连线失败: {type(src).__name__}.{src_out!r} -> {type(dst).__name__}.{dst_in!r}"
        )


def _wire_any(src, src_out, dst, candidate_inputs):
    for pin_name in candidate_inputs:
        if mel.connect_material_expressions(src, src_out, dst, pin_name):
            return
    raise RuntimeError(
        f"材质连线失败: {type(src).__name__}.{src_out!r} -> {type(dst).__name__}.{candidate_inputs!r}"
    )


def _wire_prop(src, src_out, mat_prop):
    ok = mel.connect_material_property(src, src_out, mat_prop)
    if not ok:
        raise RuntimeError(
            f"材质主节点连线失败: {type(src).__name__}.{src_out!r} -> {mat_prop}"
        )


def _scalar(mat, name, val, x, y, group=""):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, x, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", float(val))
    if group:
        e.set_editor_property("group", group)
    return e


def _vector(mat, name, rgba, x, y, group=""):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, x, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", unreal.LinearColor(*rgba))
    if group:
        e.set_editor_property("group", group)
    return e


def _const(mat, val, x, y):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, x, y)
    e.set_editor_property("r", float(val))
    return e


def _const3(mat, r, g, b, x, y):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, x, y)
    e.set_editor_property("constant", unreal.LinearColor(float(r), float(g), float(b), 1.0))
    return e


def _tex_param(mat, name, tex_obj, sampler_type, x, y, group=""):
    e = mel.create_material_expression(
        mat, unreal.MaterialExpressionTextureSampleParameter2D, x, y
    )
    e.set_editor_property("parameter_name", name)
    if tex_obj:
        e.set_editor_property("texture", tex_obj)
    if sampler_type is not None:
        e.set_editor_property("sampler_type", sampler_type)
    if group:
        e.set_editor_property("group", group)
    return e


def _bin_op(mat, expr_cls, node_a, node_b, x, y, out_a="", out_b=""):
    n = mel.create_material_expression(mat, expr_cls, x, y)
    _wire(node_a, out_a, n, "A")
    _wire(node_b, out_b, n, "B")
    return n


def _load_or_raise(asset_path, expected_cls=None):
    obj = eal.load_asset(asset_path)
    if not obj:
        raise RuntimeError(f"无法加载资产: {asset_path}")
    if expected_cls and not isinstance(obj, expected_cls):
        raise TypeError(f"资产类型不匹配 {asset_path}: 期望 {expected_cls.__name__}, 实际 {type(obj).__name__}")
    return obj


def resolve_weapon_textures(mi):
    def _pick(param_name, fallback_path):
        tex = None
        try:
            tex = mel.get_material_instance_texture_parameter_value(mi, param_name)
        except Exception:
            tex = None
        if tex and isinstance(tex, unreal.Texture2D):
            return tex
        return _load_or_raise(fallback_path, unreal.Texture2D)

    return {
        "BaseColorTexture": _pick("BaseColorTexture", DEFAULT_BASECOLOR_PATH),
        "NormalTexture": _pick("NormalTexture", DEFAULT_NORMAL_PATH),
        "MetallicRoughnessTexture": _pick("MetallicRoughnessTexture", DEFAULT_RM_PATH),
    }


def optimize_weapon_textures(textures):
    sharpen3 = _resolve_enum(unreal.TextureMipGenSettings, "TMGS_SHARPEN3")
    for key, tex in textures.items():
        tex.set_editor_property("never_stream", True)
        if key in ("BaseColorTexture", "NormalTexture"):
            tex.set_editor_property("mip_gen_settings", sharpen3)

        size_x = int(tex.blueprint_get_size_x())
        size_y = int(tex.blueprint_get_size_y())
        cur_max = int(tex.get_editor_property("max_texture_size"))
        if max(size_x, size_y) > 2048 and (cur_max == 0 or cur_max > 2048):
            tex.set_editor_property("max_texture_size", 2048)

        tex.post_edit_change()
        eal.save_loaded_asset(tex, only_if_is_dirty=False)
        unreal.log(
            f"[BR80] 贴图优化已保存: {tex.get_path_name()} | {size_x}x{size_y} -> "
            f"NeverStream={tex.get_editor_property('never_stream')}, "
            f"MaxTextureSize={tex.get_editor_property('max_texture_size')}, "
            f"MipGen={tex.get_editor_property('mip_gen_settings')}"
        )


def build_master_material(textures):
    if eal.does_asset_exist(MASTER_MAT_PATH):
        mat = _load_or_raise(MASTER_MAT_PATH, unreal.Material)
        mel.delete_all_material_expressions(mat)
    else:
        mat = asset_tools.create_asset(
            MASTER_MAT_NAME, MAT_PKG, unreal.Material, unreal.MaterialFactoryNew()
        )
        if not mat:
            raise RuntimeError(f"创建母材质失败: {MASTER_MAT_PATH}")

    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property("two_sided", False)
    mat.set_editor_property("used_with_skeletal_mesh", True)

    detail_norm_tex = _load_or_raise(DETAIL_NORMAL_PATH, unreal.Texture2D)
    blend_norm_mf = _load_or_raise(BLEND_NORMAL_MF_PATH, unreal.MaterialFunction)

    # 1. 原生 PBR 贴图通道（严格保留 BaseColor / Metallic / Roughness / Normal / AO）
    tex_base = _tex_param(
        mat,
        "BaseColorTexture",
        textures["BaseColorTexture"],
        unreal.MaterialSamplerType.SAMPLERTYPE_COLOR,
        -1200,
        -420,
        group="PBR",
    )
    base_factor = _vector(mat, "BaseColorFactor", (1.0, 1.0, 1.0, 1.0), -1200, -180, group="PBR")
    base_col = _bin_op(
        mat, unreal.MaterialExpressionMultiply, tex_base, base_factor, -860, -340, out_a="RGB", out_b="RGB"
    )
    _wire_prop(base_col, "", unreal.MaterialProperty.MP_BASE_COLOR)

    tex_rm = _tex_param(
        mat,
        "MetallicRoughnessTexture",
        textures["MetallicRoughnessTexture"],
        unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR,
        -1200,
        120,
        group="PBR",
    )
    _wire_prop(tex_rm, "R", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)

    metal_factor = _scalar(mat, "MetallicFactor", 1.0, -1200, 360, group="PBR")
    metal_mul = _bin_op(
        mat, unreal.MaterialExpressionMultiply, tex_rm, metal_factor, -920, 260, out_a="B", out_b=""
    )
    metal_sat = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -720, 260)
    _wire(metal_mul, "", metal_sat, "")
    _wire_prop(metal_sat, "", unreal.MaterialProperty.MP_METALLIC)

    rough_factor = _scalar(mat, "RoughnessFactor", 1.0, -1200, 480, group="PBR")
    rough_base = _bin_op(
        mat, unreal.MaterialExpressionMultiply, tex_rm, rough_factor, -920, 420, out_a="G", out_b=""
    )

    tex_norm = _tex_param(
        mat,
        "NormalTexture",
        textures["NormalTexture"],
        unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL,
        -1200,
        700,
        group="PBR",
    )

    # 2. 微金属细节增强（T_Base_Tile_DetailNormal + BlendAngleCorrectedNormals + 极轻粗糙度起伏）
    uv0 = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1620, 960)
    micro_tiling = _scalar(mat, "MicroDetailTiling", 32.0, -1620, 1080, group="MicroDetail")
    micro_uv = _bin_op(mat, unreal.MaterialExpressionMultiply, uv0, micro_tiling, -1400, 1000)

    tex_micro = _tex_param(
        mat,
        "MicroDetailNormalTexture",
        detail_norm_tex,
        unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL,
        -1200,
        960,
        group="MicroDetail",
    )
    _wire_any(micro_uv, "", tex_micro, ("UVs", "Coordinates"))

    micro_strength = _scalar(mat, "MicroDetailStrength", 0.25, -1200, 1200, group="MicroDetail")
    flat_n = _const3(mat, 0.0, 0.0, 1.0, -1000, 860)

    micro_n_lerp = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -780, 940)
    _wire(flat_n, "", micro_n_lerp, "A")
    _wire(tex_micro, "RGB", micro_n_lerp, "B")
    _wire(micro_strength, "", micro_n_lerp, "Alpha")

    micro_n_norm = mel.create_material_expression(mat, unreal.MaterialExpressionNormalize, -560, 940)
    _wire_any(micro_n_lerp, "", micro_n_norm, ("VectorInput", ""))

    blend_norm = mel.create_material_expression(mat, unreal.MaterialExpressionMaterialFunctionCall, -340, 740)
    blend_norm.set_material_function(blend_norm_mf)
    _wire(tex_norm, "RGB", blend_norm, "BaseNormal")
    _wire(micro_n_norm, "", blend_norm, "AdditionalNormal")
    _wire_prop(blend_norm, "Result", unreal.MaterialProperty.MP_NORMAL)

    micro_r_scale = _bin_op(
        mat,
        unreal.MaterialExpressionMultiply,
        tex_micro,
        _const(mat, 0.35, -1000, 620),
        -780,
        560,
        out_a="R",
        out_b="",
    )
    micro_r_delta = _bin_op(mat, unreal.MaterialExpressionMultiply, micro_r_scale, micro_strength, -560, 560)
    rough_add = _bin_op(mat, unreal.MaterialExpressionAdd, rough_base, micro_r_delta, -360, 440)
    rough_clamp = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, -160, 440)
    _wire_any(rough_add, "", rough_clamp, ("", "Input"))
    _wire(_const(mat, 0.08, -360, 540), "", rough_clamp, "Min")
    _wire(_const(mat, 0.96, -360, 620), "", rough_clamp, "Max")
    _wire_prop(rough_clamp, "", unreal.MaterialProperty.MP_ROUGHNESS)

    # 3. 仅青色散热窗自动抠图 (B - R -> SmoothStep(0.035, 0.14)) + 待机轻呼吸 + 射速驱动 (RPMProgress) + 过载加速呼吸 (OverchargeProgress)
    sub_br = _bin_op(
        mat, unreal.MaterialExpressionSubtract, tex_base, tex_base, -860, -640, out_a="B", out_b="R"
    )
    vent_min = _scalar(mat, "VentMaskMin", 0.035, -860, -760, group="HeatGlow")
    vent_max = _scalar(mat, "VentMaskMax", 0.14, -860, -680, group="HeatGlow")
    vent_mask = mel.create_material_expression(mat, unreal.MaterialExpressionSmoothStep, -620, -680)
    _wire(vent_min, "", vent_mask, "Min")
    _wire(vent_max, "", vent_mask, "Max")
    _wire(sub_br, "", vent_mask, "Value")

    t_node = mel.create_material_expression(mat, unreal.MaterialExpressionTime, -1360, -980)

    # 3a. 待机微弱常亮 + 轻缓呼吸
    idle_spd = _scalar(mat, "IdleBreathSpeed", 0.45, -1360, -880, group="HeatGlow")
    idle_depth = _scalar(mat, "IdleBreathDepth", 0.38, -1180, -800, group="HeatGlow")
    idle_t = _bin_op(mat, unreal.MaterialExpressionMultiply, t_node, idle_spd, -1160, -940)
    idle_sin = mel.create_material_expression(mat, unreal.MaterialExpressionSine, -980, -940)
    _wire(idle_t, "", idle_sin, "")
    idle_delta = _bin_op(mat, unreal.MaterialExpressionMultiply, idle_sin, idle_depth, -820, -900)
    idle_breath = _bin_op(
        mat, unreal.MaterialExpressionAdd, _const(mat, 1.0, -820, -1000), idle_delta, -640, -920
    )
    heat_glow = _scalar(mat, "HeatGlow", 1.5, -820, -780, group="HeatGlow")
    idle_glow = _bin_op(mat, unreal.MaterialExpressionMultiply, heat_glow, idle_breath, -440, -860)

    # 3b. 射速进度驱动亮度 (RPMProgress 0->1 -> 0~160 HDR)
    rpm_prog = _scalar(mat, "RPMProgress", 0.0, -1360, -480, group="HeatGlow")
    rpm_sat = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -1140, -480)
    _wire(rpm_prog, "", rpm_sat, "")
    rpm_pow = mel.create_material_expression(mat, unreal.MaterialExpressionPower, -960, -480)
    _wire(rpm_sat, "", rpm_pow, "Base")
    _wire(_const(mat, 1.4, -1140, -380), "", rpm_pow, "Exp")
    rpm_boost = _scalar(mat, "RPMGlowBoost", 160.0, -960, -360, group="HeatGlow")
    rpm_glow = _bin_op(mat, unreal.MaterialExpressionMultiply, rpm_pow, rpm_boost, -740, -440)

    # 3c. 满速过载蓄能额外增益 + 急促警告呼吸 (仅限蓝色散热窗)
    oc_prog = _scalar(mat, "OverchargeProgress", 0.0, -1360, -1180, group="HeatGlow")
    oc_sat = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -1140, -1180)
    _wire(oc_prog, "", oc_sat, "")
    oc_boost = _scalar(mat, "OverchargeGlowBoost", 120.0, -1140, -1080, group="HeatGlow")
    oc_term = _bin_op(mat, unreal.MaterialExpressionMultiply, oc_sat, oc_boost, -900, -1140)

    oc_spd = _scalar(mat, "OverchargeBreathSpeed", 4.5, -1360, -1300, group="HeatGlow")
    fast_t = _bin_op(mat, unreal.MaterialExpressionMultiply, t_node, oc_spd, -1160, -1300)
    fast_sin = mel.create_material_expression(mat, unreal.MaterialExpressionSine, -980, -1300)
    _wire(fast_t, "", fast_sin, "")
    fast_half = _bin_op(
        mat, unreal.MaterialExpressionMultiply, fast_sin, _const(mat, 0.5, -980, -1200), -800, -1300
    )
    fast_01 = _bin_op(
        mat, unreal.MaterialExpressionAdd, _const(mat, 0.5, -800, -1380), fast_half, -640, -1300
    )
    fast_span = _bin_op(
        mat, unreal.MaterialExpressionMultiply, fast_01, _const(mat, 1.60, -640, -1200), -480, -1300
    )
    fast_wave = _bin_op(
        mat, unreal.MaterialExpressionAdd, _const(mat, 0.40, -480, -1380), fast_span, -320, -1300
    )

    fast_mult = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -140, -1240)
    _wire(_const(mat, 1.0, -320, -1160), "", fast_mult, "A")
    _wire(fast_wave, "", fast_mult, "B")
    _wire(oc_sat, "", fast_mult, "Alpha")

    # 3d. 汇总并严格限定在 VentMask 内输出到 Emissive Color（枪身本体 0 自发光）
    base_plus_rpm = _bin_op(mat, unreal.MaterialExpressionAdd, idle_glow, rpm_glow, -280, -620)
    with_oc = _bin_op(mat, unreal.MaterialExpressionAdd, base_plus_rpm, oc_term, -120, -660)
    pulsed = _bin_op(mat, unreal.MaterialExpressionMultiply, with_oc, fast_mult, 40, -700)
    total_intensity = _bin_op(
        mat, unreal.MaterialExpressionMax, pulsed, _const(mat, 0.0, -120, -560), 200, -660
    )

    overheat_color = _vector(
        mat, "OverheatColor", (0.05, 0.85, 1.0, 1.0), 20, -460, group="HeatGlow"
    )
    em_col = _bin_op(
        mat, unreal.MaterialExpressionMultiply, overheat_color, total_intensity, 360, -580, out_a="RGB", out_b=""
    )
    em_final = _bin_op(mat, unreal.MaterialExpressionMultiply, vent_mask, em_col, 520, -640)
    _wire_prop(em_final, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    mel.layout_material_expressions(mat)
    mel.recompile_material(mat)
    eal.save_loaded_asset(mat, only_if_is_dirty=False)
    unreal.log(f"[BR80] 母材质已编译并保存: {MASTER_MAT_PATH}")
    return mat


def update_weapon_mi(mi, master_mat, textures):
    mel.set_material_instance_parent(mi, master_mat)

    for param_name, tex_obj in textures.items():
        mel.set_material_instance_texture_parameter_value(mi, param_name, tex_obj)

    scalars = {
        "MicroDetailStrength": 0.25,
        "MicroDetailTiling": 32.0,
        "VentMaskMin": 0.035,
        "VentMaskMax": 0.14,
        "HeatGlow": 1.5,
        "IdleBreathSpeed": 0.45,
        "IdleBreathDepth": 0.38,
        "RPMProgress": 0.0,
        "RPMGlowBoost": 160.0,
        "OverchargeProgress": 0.0,
        "OverchargeGlowBoost": 120.0,
        "OverchargeBreathSpeed": 4.5,
    }
    for k, v in scalars.items():
        mel.set_material_instance_scalar_parameter_value(mi, k, float(v))

    mel.set_material_instance_vector_parameter_value(
        mi, "OverheatColor", unreal.LinearColor(0.05, 0.85, 1.0, 1.0)
    )

    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, only_if_is_dirty=False)
    unreal.log(f"[BR80] 武器材质实例已重绑并保存: {WEAPON_MI_PATH}")


def verify_skeletal_mesh():
    skm = _load_or_raise(SKM_PATH, unreal.SkeletalMesh)
    mats = skm.get_editor_property("materials")
    slot_paths = [
        m.get_editor_property("material_interface").get_path_name()
        if m.get_editor_property("material_interface")
        else None
        for m in mats
    ]
    unreal.log(f"[BR80] SKM 材质槽校验 ({SKM_PATH}): {slot_paths}")


def run():
    mi = _load_or_raise(WEAPON_MI_PATH, unreal.MaterialInstanceConstant)
    textures = resolve_weapon_textures(mi)
    optimize_weapon_textures(textures)
    master_mat = build_master_material(textures)
    update_weapon_mi(mi, master_mat, textures)
    verify_skeletal_mesh()
    unreal.log("[BR80] 全部升级完成！")


# UE 5.8 Python 规范：末尾直接调用 run()
run()
