"""
UE 5.8 龙息喷/重炮 (SKM_能量炮) 武器材质升级脚本 (Scripts/upgrade_dragonbreath_material.py)

针对 /Game/customMaterials/weapon_plasm/能量炮/StaticMeshes/SKM_能量炮：
1. 贴图防糊与显存保护：
   - BaseColor / Normal：never_stream=True，mip_gen_settings=TMGS_SHARPEN3，超过 2048 限制 MaxTextureSize=2048。
   - RM（glTF R=AO / G=Roughness / B=Metallic）：never_stream=True，MaxTextureSize=2048（不做锐化）。
2. 新建专用母材质 /Game/customMaterials/weapon_plasm/M_DragonBreath_WeaponMaster：
   - 保留原生 PBR（BaseColor / Metallic / Roughness / Normal / AO）并叠加 T_Base_Tile_DetailNormal 微磨砂（MicroDetailStrength=0.25）。
   - 用 Subtract(B, R) -> SmoothStep(0.10, 0.28) 精确抠出原贴图中的能量反应舱 CoreMask；
   - BaseColor 通道通过 Lerp(原BaseColor, CoreColor, CoreMask * CoreTintStrength) 染成灼热龙息橙 (1.0, 0.32, 0.04)，改 CoreColor 换色时不露原蓝底。
   - Emissive 通道叠加：
     * 常态缓慢呼吸：HeatGlow (默认 3.5) * (1 + Sin(Time * IdleBreathSpeed) * IdleBreathDepth)
     * 射击瞬时闪爆：FireFlashAlpha (0->1) 驱动 +FireFlashBoost (默认 28.0) 并向高温白橙偏移
     * 右键重炮待发脉冲：AltChargeAlpha (0->1) 驱动急促呼吸脉冲 +AltChargeGlowBoost (默认 22.0) 并偏移至亮橙红
3. 将现役材质实例 /Game/weapon_plasm/能量炮/Materials/tripo_material_adfcd276-4bc5-4e89-b60e-e8a21b5f8648
   重绑到 M_DragonBreath_WeaponMaster 并保存，不破坏模型引用。

运行方式（UE 5.8 编辑器底部 Output Log 切到 Python）：
exec(open(r"D:/UE5/GAS/Scripts/upgrade_dragonbreath_material.py", encoding="utf-8").read())
"""

import unreal


mel = unreal.MaterialEditingLibrary
eal = unreal.EditorAssetLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()

SKM_PATH = "/Game/customMaterials/weapon_plasm/能量炮/StaticMeshes/SKM_能量炮"
MAT_PKG = "/Game/customMaterials/weapon_plasm"
MASTER_MAT_NAME = "M_DragonBreath_WeaponMaster"
MASTER_MAT_PATH = f"{MAT_PKG}/{MASTER_MAT_NAME}"
WEAPON_MI_PATH = "/Game/weapon_plasm/能量炮/Materials/tripo_material_adfcd276-4bc5-4e89-b60e-e8a21b5f8648"

DEFAULT_BASECOLOR_PATH = "/Game/weapon_plasm/能量炮/Textures/d282a7fe-1edc-471a-a1cb-767622d8a145_basecolor_jpg"
DEFAULT_NORMAL_PATH = "/Game/weapon_plasm/能量炮/Textures/d282a7fe-1edc-471a-a1cb-767622d8a145_normal_png"
DEFAULT_RM_PATH = "/Game/weapon_plasm/能量炮/Textures/d282a7fe-1edc-471a-a1cb-767622d8a145_rm_jpg"

DETAIL_NORMAL_PATH = "/Engine/Engine_MI_Shaders/T_Base_Tile_DetailNormal"
BLEND_NORMAL_MF_PATH = "/Engine/Functions/Engine_MaterialFunctions02/Utility/BlendAngleCorrectedNormals"
FLOW_TEX_PATH = "/Game/MixedVFX/Textures/T_Flow_Tile_01"

CORE_COLOR = unreal.LinearColor(1.0, 0.24, 0.01, 1.0)
FLOW_COLOR = unreal.LinearColor(1.0, 0.62, 0.10, 1.0)
FIRE_FLASH_COLOR = unreal.LinearColor(1.0, 0.82, 0.42, 1.0)
ALT_CHARGE_COLOR = unreal.LinearColor(1.0, 0.52, 0.06, 1.0)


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


def _vector(mat, name, color_val, x, y, group=""):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, x, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", color_val)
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


def _unary(mat, expr_cls, src, x, y, out_src="", pin_in=""):
    n = mel.create_material_expression(mat, expr_cls, x, y)
    _wire(src, out_src, n, pin_in)
    return n


def _load_or_raise(asset_path, expected_cls=None):
    obj = eal.load_asset(asset_path)
    if not obj:
        raise RuntimeError(f"无法加载资产: {asset_path}")
    if expected_cls and not isinstance(obj, expected_cls):
        raise TypeError(
            f"资产类型不匹配 {asset_path}: 期望 {expected_cls.__name__}, 实际 {type(obj).__name__}"
        )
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

        if hasattr(tex, "post_edit_change"):
            tex.post_edit_change()
        elif hasattr(tex, "update_resource"):
            tex.modify()
            tex.update_resource()
        eal.save_loaded_asset(tex, only_if_is_dirty=False)
        unreal.log(
            f"[DragonBreath] 贴图优化已保存: {tex.get_path_name()} | {size_x}x{size_y} -> "
            f"NeverStream={tex.get_editor_property('never_stream')}, "
            f"MaxTextureSize={tex.get_editor_property('max_texture_size')}"
        )


def build_master_material(textures):
    eal.make_directory(MAT_PKG)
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
    flow_tex = _load_or_raise(FLOW_TEX_PATH, unreal.Texture2D)

    # 1. 原生 PBR（BaseColor / Metallic / Roughness / Normal / AO）
    tex_base = _tex_param(
        mat,
        "BaseColorTexture",
        textures["BaseColorTexture"],
        unreal.MaterialSamplerType.SAMPLERTYPE_COLOR,
        -1280,
        -420,
        group="PBR",
    )
    base_factor = _vector(
        mat, "BaseColorFactor", unreal.LinearColor(1.0, 1.0, 1.0, 1.0), -1280, -180, group="PBR"
    )
    base_raw = _bin_op(
        mat, unreal.MaterialExpressionMultiply, tex_base, base_factor, -960, -340, out_a="RGB", out_b="RGB"
    )

    tex_rm = _tex_param(
        mat,
        "MetallicRoughnessTexture",
        textures["MetallicRoughnessTexture"],
        unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR,
        -1280,
        120,
        group="PBR",
    )
    _wire_prop(tex_rm, "R", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)

    metal_factor = _scalar(mat, "MetallicFactor", 1.0, -1280, 360, group="PBR")
    metal_mul = _bin_op(
        mat, unreal.MaterialExpressionMultiply, tex_rm, metal_factor, -960, 260, out_a="B", out_b=""
    )
    metal_sat = _unary(mat, unreal.MaterialExpressionSaturate, metal_mul, -760, 260)
    _wire_prop(metal_sat, "", unreal.MaterialProperty.MP_METALLIC)

    rough_factor = _scalar(mat, "RoughnessFactor", 1.0, -1280, 480, group="PBR")
    rough_base = _bin_op(
        mat, unreal.MaterialExpressionMultiply, tex_rm, rough_factor, -960, 420, out_a="G", out_b=""
    )

    tex_norm = _tex_param(
        mat,
        "NormalTexture",
        textures["NormalTexture"],
        unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL,
        -1280,
        700,
        group="PBR",
    )

    # 2. 微磨砂法线细节（消除近景塑料感）
    uv0 = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1680, 960)
    micro_tiling = _scalar(mat, "MicroDetailTiling", 32.0, -1680, 1080, group="MicroDetail")
    micro_uv = _bin_op(mat, unreal.MaterialExpressionMultiply, uv0, micro_tiling, -1460, 1000)

    tex_micro = _tex_param(
        mat,
        "MicroDetailNormalTexture",
        detail_norm_tex,
        unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL,
        -1280,
        960,
        group="MicroDetail",
    )
    _wire_any(micro_uv, "", tex_micro, ("UVs", "Coordinates"))

    micro_strength = _scalar(mat, "MicroDetailStrength", 0.25, -1280, 1200, group="MicroDetail")
    flat_n = _const3(mat, 0.0, 0.0, 1.0, -1040, 860)

    micro_n_lerp = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -820, 940)
    _wire(flat_n, "", micro_n_lerp, "A")
    _wire(tex_micro, "RGB", micro_n_lerp, "B")
    _wire(micro_strength, "", micro_n_lerp, "Alpha")

    micro_n_norm = mel.create_material_expression(mat, unreal.MaterialExpressionNormalize, -600, 940)
    _wire_any(micro_n_lerp, "", micro_n_norm, ("VectorInput", ""))

    blend_norm = mel.create_material_expression(mat, unreal.MaterialExpressionMaterialFunctionCall, -360, 740)
    blend_norm.set_material_function(blend_norm_mf)
    _wire(tex_norm, "RGB", blend_norm, "BaseNormal")
    _wire(micro_n_norm, "", blend_norm, "AdditionalNormal")
    _wire_prop(blend_norm, "Result", unreal.MaterialProperty.MP_NORMAL)

    micro_r_scale = _bin_op(
        mat, unreal.MaterialExpressionMultiply, tex_micro, _const(mat, 0.35, -1040, 620), -820, 560, out_a="R"
    )
    micro_r_delta = _bin_op(mat, unreal.MaterialExpressionMultiply, micro_r_scale, micro_strength, -600, 560)
    rough_add = _bin_op(mat, unreal.MaterialExpressionAdd, rough_base, micro_r_delta, -380, 440)
    rough_clamp = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, -180, 440)
    _wire_any(rough_add, "", rough_clamp, ("", "Input"))
    _wire(_const(mat, 0.08, -380, 540), "", rough_clamp, "Min")
    _wire(_const(mat, 0.96, -380, 620), "", rough_clamp, "Max")
    _wire_prop(rough_clamp, "", unreal.MaterialProperty.MP_ROUGHNESS)

    # 3. 仅反应舱内部抠图 (R - B -> SmoothStep(0.10, 0.35)) + 可换色 CoreColor + 内部双层流光/呼吸/开火闪爆/右键脉动
    sub_rb = _bin_op(
        mat, unreal.MaterialExpressionSubtract, tex_base, tex_base, -920, -640, out_a="R", out_b="B"
    )
    core_min = _scalar(mat, "CoreMaskMin", 0.10, -920, -760, group="DragonCore")
    core_max = _scalar(mat, "CoreMaskMax", 0.35, -920, -680, group="DragonCore")
    core_mask = mel.create_material_expression(mat, unreal.MaterialExpressionSmoothStep, -680, -680)
    _wire(core_min, "", core_mask, "Min")
    _wire(core_max, "", core_mask, "Max")
    _wire(sub_rb, "", core_mask, "Value")

    core_color = _vector(mat, "CoreColor", CORE_COLOR, -920, -480, group="DragonCore")
    flow_color = _vector(mat, "FlowColor", FLOW_COLOR, -920, -340, group="DragonFlow")
    core_tint = _scalar(mat, "CoreTintStrength", 1.0, -920, -560, group="DragonCore")
    tint_alpha = _unary(
        mat,
        unreal.MaterialExpressionSaturate,
        _bin_op(mat, unreal.MaterialExpressionMultiply, core_mask, core_tint, -500, -580),
        -320,
        -580,
    )

    # 3x. 反应舱内部双层熔融流光（T_Flow_Tile_01 双速 Panner 相乘，严格只在 CoreMask 内生效）
    uv_flow = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -2100, -1040)
    flow_tiling = _scalar(mat, "FlowTiling", 3.5, -2100, -920, group="DragonFlow")
    flow_uv1 = _bin_op(mat, unreal.MaterialExpressionMultiply, uv_flow, flow_tiling, -1900, -1020)
    pan1 = mel.create_material_expression(mat, unreal.MaterialExpressionPanner, -1720, -1040)
    pan1.set_editor_property("speed_x", -0.35)
    pan1.set_editor_property("speed_y", 0.12)
    _wire(flow_uv1, "", pan1, "Coordinate")

    flow_sampler_type = (
        unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
        if bool(flow_tex.get_editor_property("srgb"))
        else unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR
    )
    tex_flow1 = _tex_param(mat, "FlowTexture", flow_tex, flow_sampler_type, -1520, -1060, group="DragonFlow")
    _wire_any(pan1, "", tex_flow1, ("UVs", "Coordinates"))

    flow_uv2 = _bin_op(
        mat,
        unreal.MaterialExpressionMultiply,
        uv_flow,
        _bin_op(mat, unreal.MaterialExpressionMultiply, flow_tiling, _const(mat, 1.65, -2100, -780), -1900, -820),
        -1900,
        -880,
    )
    pan2 = mel.create_material_expression(mat, unreal.MaterialExpressionPanner, -1720, -860)
    pan2.set_editor_property("speed_x", -0.62)
    pan2.set_editor_property("speed_y", -0.18)
    _wire(flow_uv2, "", pan2, "Coordinate")

    tex_flow2 = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -1520, -860)
    tex_flow2.set_editor_property("texture", flow_tex)
    tex_flow2.set_editor_property("sampler_type", flow_sampler_type)
    _wire_any(pan2, "", tex_flow2, ("UVs", "Coordinates"))

    flow_mul = _bin_op(
        mat, unreal.MaterialExpressionMultiply, tex_flow1, tex_flow2, -1300, -960, out_a="R", out_b="R"
    )
    flow_smooth = mel.create_material_expression(mat, unreal.MaterialExpressionSmoothStep, -1120, -960)
    _wire(_const(mat, 0.06, -1300, -1060), "", flow_smooth, "Min")
    _wire(_const(mat, 0.58, -1300, -1000), "", flow_smooth, "Max")
    _wire(flow_mul, "", flow_smooth, "Value")
    flow_pattern = mel.create_material_expression(mat, unreal.MaterialExpressionPower, -960, -940)
    _wire(flow_smooth, "", flow_pattern, "Base")
    _wire_any(_const(mat, 1.5, -1120, -840), "", flow_pattern, ("Exp", "Exponent"))

    base_flow_col = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -620, -420)
    _wire(core_color, "RGB", base_flow_col, "A")
    _wire(flow_color, "RGB", base_flow_col, "B")
    _wire(flow_pattern, "", base_flow_col, "Alpha")

    base_recolored = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -140, -420)
    _wire(base_raw, "", base_recolored, "A")
    _wire(base_flow_col, "", base_recolored, "B")
    _wire(tint_alpha, "", base_recolored, "Alpha")
    _wire_prop(base_recolored, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # 3a. 常态流光 + 轻呼吸
    t_node = mel.create_material_expression(mat, unreal.MaterialExpressionTime, -1440, -1240)
    idle_spd = _scalar(mat, "IdleBreathSpeed", 0.65, -1440, -1140, group="DragonCore")
    idle_depth = _scalar(mat, "IdleBreathDepth", 0.22, -1240, -1080, group="DragonCore")
    idle_t = _bin_op(mat, unreal.MaterialExpressionMultiply, t_node, idle_spd, -1240, -1200)
    idle_sin = _unary(mat, unreal.MaterialExpressionSine, idle_t, -1060, -1200)
    idle_delta = _bin_op(mat, unreal.MaterialExpressionMultiply, idle_sin, idle_depth, -880, -1160)
    idle_breath = _bin_op(mat, unreal.MaterialExpressionAdd, _const(mat, 1.0, -880, -1240), idle_delta, -700, -1180)
    idle_base_glow = _scalar(mat, "IdleBaseGlow", 6.0, -880, -1060, group="DragonFlow")
    flow_glow = _scalar(mat, "FlowGlow", 26.0, -880, -980, group="DragonFlow")
    idle_flow_sum = _bin_op(
        mat,
        unreal.MaterialExpressionAdd,
        idle_base_glow,
        _bin_op(mat, unreal.MaterialExpressionMultiply, flow_pattern, flow_glow, -700, -980),
        -540,
        -1040,
    )
    idle_glow = _bin_op(mat, unreal.MaterialExpressionMultiply, idle_flow_sum, idle_breath, -380, -1080)

    # 3b. 开火瞬时内部闪爆（蓝图驱动 FireFlashAlpha: 1.0 -> 0.0）
    fire_alpha = _scalar(mat, "FireFlashAlpha", 0.0, -1440, -1380, group="DragonCore")
    fire_sat = _unary(mat, unreal.MaterialExpressionSaturate, fire_alpha, -1240, -1380)
    fire_boost = _scalar(mat, "FireFlashBoost", 90.0, -1240, -1300, group="DragonCore")
    fire_flow_w = _bin_op(
        mat,
        unreal.MaterialExpressionAdd,
        _const(mat, 0.50, -1020, -1260),
        _bin_op(mat, unreal.MaterialExpressionMultiply, flow_pattern, _const(mat, 0.50, -1020, -1180), -860, -1240),
        -700,
        -1280,
    )
    fire_term = _bin_op(
        mat,
        unreal.MaterialExpressionMultiply,
        _bin_op(mat, unreal.MaterialExpressionMultiply, fire_sat, fire_boost, -1020, -1360),
        fire_flow_w,
        -520,
        -1340,
    )
    fire_col = _vector(mat, "FireFlashColor", FIRE_FLASH_COLOR, -920, -1080, group="DragonCore")

    # 3c. 右键重炮待发充能脉冲（蓝图驱动 AltChargeAlpha: 0 -> 1）
    alt_alpha = _scalar(mat, "AltChargeAlpha", 0.0, -1440, -1520, group="DragonCore")
    alt_sat = _unary(mat, unreal.MaterialExpressionSaturate, alt_alpha, -1240, -1520)
    alt_spd = _scalar(mat, "AltChargeBreathSpeed", 3.8, -1440, -1620, group="DragonCore")
    alt_t = _bin_op(mat, unreal.MaterialExpressionMultiply, t_node, alt_spd, -1240, -1620)
    alt_sin = _unary(mat, unreal.MaterialExpressionSine, alt_t, -1060, -1620)
    alt_01 = _bin_op(
        mat,
        unreal.MaterialExpressionAdd,
        _const(mat, 0.5, -880, -1700),
        _bin_op(mat, unreal.MaterialExpressionMultiply, alt_sin, _const(mat, 0.5, -1060, -1540), -880, -1620),
        -700,
        -1620,
    )
    alt_wave = _bin_op(
        mat,
        unreal.MaterialExpressionAdd,
        _const(mat, 0.55, -520, -1700),
        _bin_op(mat, unreal.MaterialExpressionMultiply, alt_01, _const(mat, 0.45, -700, -1540), -520, -1620),
        -340,
        -1620,
    )
    alt_boost = _scalar(mat, "AltChargeGlowBoost", 50.0, -1240, -1420, group="DragonCore")
    alt_flow_w = _bin_op(
        mat,
        unreal.MaterialExpressionAdd,
        _const(mat, 0.45, -1020, -1440),
        _bin_op(mat, unreal.MaterialExpressionMultiply, flow_pattern, _const(mat, 0.55, -1020, -1380), -840, -1440),
        -680,
        -1460,
    )
    alt_term = _bin_op(
        mat,
        unreal.MaterialExpressionMultiply,
        _bin_op(
            mat,
            unreal.MaterialExpressionMultiply,
            _bin_op(mat, unreal.MaterialExpressionMultiply, alt_sat, alt_boost, -1020, -1520),
            alt_flow_w,
            -460,
            -1520,
        ),
        alt_wave,
        -140,
        -1520,
    )
    alt_col = _vector(mat, "AltChargeColor", ALT_CHARGE_COLOR, -920, -1360, group="DragonCore")

    # 3d. 颜色混合与强度汇总 -> 严格限定在 CoreMask 内输出 MP_EmissiveColor（枪身金属部分 0 自发光）
    tint_alt = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -420, -1220)
    _wire(base_flow_col, "", tint_alt, "A")
    _wire(alt_col, "RGB", tint_alt, "B")
    _wire(
        _bin_op(mat, unreal.MaterialExpressionMultiply, alt_sat, _const(mat, 0.45, -620, -1180), -620, -1280),
        "",
        tint_alt,
        "Alpha",
    )

    tint_fire = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -200, -1120)
    _wire(tint_alt, "", tint_fire, "A")
    _wire(fire_col, "RGB", tint_fire, "B")
    _wire(
        _bin_op(mat, unreal.MaterialExpressionMultiply, fire_sat, _const(mat, 0.55, -420, -1040), -420, -1100),
        "",
        tint_fire,
        "Alpha",
    )

    sum_intensity = _bin_op(
        mat,
        unreal.MaterialExpressionAdd,
        _bin_op(mat, unreal.MaterialExpressionAdd, idle_glow, fire_term, -240, -920),
        alt_term,
        20,
        -960,
    )
    safe_intensity = _bin_op(mat, unreal.MaterialExpressionMax, sum_intensity, _const(mat, 0.0, 20, -820), 200, -920)
    em_col = _bin_op(mat, unreal.MaterialExpressionMultiply, tint_fire, safe_intensity, 380, -960)
    em_final = _bin_op(mat, unreal.MaterialExpressionMultiply, core_mask, em_col, 560, -820)
    _wire_prop(em_final, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    mel.layout_material_expressions(mat)
    mel.recompile_material(mat)
    eal.save_loaded_asset(mat, only_if_is_dirty=False)
    unreal.log(f"[DragonBreath] 母材质已编译并保存: {MASTER_MAT_PATH}")
    return mat


def update_weapon_mi(mi, master_mat, textures):
    mel.set_material_instance_parent(mi, master_mat)
    for param_name, tex_obj in textures.items():
        mel.set_material_instance_texture_parameter_value(mi, param_name, tex_obj)
    mel.set_material_instance_texture_parameter_value(
        mi, "FlowTexture", _load_or_raise(FLOW_TEX_PATH, unreal.Texture2D)
    )

    scalars = {
        "MicroDetailStrength": 0.25,
        "MicroDetailTiling": 32.0,
        "CoreMaskMin": 0.10,
        "CoreMaskMax": 0.35,
        "CoreTintStrength": 1.0,
        "FlowTiling": 3.5,
        "IdleBaseGlow": 6.0,
        "FlowGlow": 26.0,
        "IdleBreathSpeed": 0.65,
        "IdleBreathDepth": 0.22,
        "FireFlashAlpha": 0.0,
        "FireFlashBoost": 90.0,
        "AltChargeAlpha": 0.0,
        "AltChargeGlowBoost": 50.0,
        "AltChargeBreathSpeed": 3.8,
    }
    for k, v in scalars.items():
        mel.set_material_instance_scalar_parameter_value(mi, k, float(v))

    mel.set_material_instance_vector_parameter_value(mi, "CoreColor", CORE_COLOR)
    mel.set_material_instance_vector_parameter_value(mi, "FlowColor", FLOW_COLOR)
    mel.set_material_instance_vector_parameter_value(mi, "FireFlashColor", FIRE_FLASH_COLOR)
    mel.set_material_instance_vector_parameter_value(mi, "AltChargeColor", ALT_CHARGE_COLOR)

    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, only_if_is_dirty=False)
    unreal.log(f"[DragonBreath] 现役材质实例已重绑并保存: {WEAPON_MI_PATH}")


def verify_skeletal_mesh():
    skm = _load_or_raise(SKM_PATH, unreal.SkeletalMesh)
    mats = skm.get_editor_property("materials")
    slot_paths = [
        m.get_editor_property("material_interface").get_path_name()
        if m.get_editor_property("material_interface")
        else None
        for m in mats
    ]
    unreal.log(f"[DragonBreath] SKM 材质槽校验 ({SKM_PATH}): {slot_paths}")


def run():
    mi = _load_or_raise(WEAPON_MI_PATH, unreal.MaterialInstanceConstant)
    textures = resolve_weapon_textures(mi)
    optimize_weapon_textures(textures)
    master_mat = build_master_material(textures)
    update_weapon_mi(mi, master_mat, textures)
    verify_skeletal_mesh()
    unreal.log("[DragonBreath] 武器材质升级全部完成！")


# UE 5.8 Python 规范：末尾直接调用 run()
run()
