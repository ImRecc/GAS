"""
UE 5.8 武器右键 Overdrive 视觉特效脚本 (setup_br80_overdrive_vfx.py)

重构版（已移除枪口双全息环，保留并细化枪身电弧与裂纹层级，独立调参互不干扰）：
1. 收紧散热窗抠图阈值（VentMaskMin=0.055, VentMaskMax=0.16），避免高射速下暗部冷色调缝隙误发光。
2. 枪身电弧边缘附魔（OverdriveArc 组）：
   - 开关 EnableOverdriveArc（默认 1.0；设为 0.0 即一键关闭）与动态渐变 OverdriveArcAlpha（默认 0.0）。
   - Layer A — 极细高对比稀疏深电蓝弧丝（OverdriveArc*）：
     以 VertexNormalWS 驱动宏观 Fresnel(4.0) 轮廓遮罩，并用 1 - SmoothStep(0, LineWidth, Abs(tex_a.R - 0.5))
     抠出细丝脊线，再乘高阈值稀疏门控（OverdriveArcThreshold=0.56）。
   - Layer B — 压暗深蓝机体裂纹（OverdriveCrack*）：
     通过 Saturate(Fresnel(PixelNormalWS) - Fresnel(VertexNormalWS)) 精准分离法线贴图凹凸缝隙，
     以极低 HDR 强度（OverdriveCrackIntensity=2.4）温和渲染深蓝暗裂纹，杜绝过曝。
3. 同步更新活跃实例 tripo_material_d4e4e79f-ee39-405f-b365-f61ffa22faa7（保持 OverdriveArcAlpha=0.0），
   并创建/同步存档预设 MI_HeavyAuto_ArcCrack_Archive（OverdriveArcAlpha=1.0 便于在编辑器直接预览与复用）。

运行方式（UE 5.8 编辑器底部 Output Log 切到 Python）：
exec(open(r"D:/UE5/GAS/Scripts/setup_br80_overdrive_vfx.py", encoding="utf-8").read())
"""

import unreal


mel = unreal.MaterialEditingLibrary
eal = unreal.EditorAssetLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()

MAT_PKG = "/Game/customMaterials/weapon_heavyAuto/heavyAuto_noUpGrip/Materials"
MASTER_MAT_PATH = f"{MAT_PKG}/M_HeavyAuto_WeaponMaster"
WEAPON_MI_PATH = f"{MAT_PKG}/tripo_material_d4e4e79f-ee39-405f-b365-f61ffa22faa7"
ARCHIVE_MI_NAME = "MI_HeavyAuto_ArcCrack_Archive"
ARCHIVE_MI_PATH = f"{MAT_PKG}/{ARCHIVE_MI_NAME}"

NOISE_TEX_PATH = "/Game/MixedVFX/Textures/T_Noise_05"
DEFAULT_BASECOLOR_PATH = "/Game/customMaterials/weapon_heavyAuto/heavyAuto_noUpGrip/Textures/7671b202-0ecf-4560-9f04-7c1178aa0ec6_basecolor"
DEFAULT_NORMAL_PATH = "/Game/customMaterials/weapon_heavyAuto/heavyAuto_noUpGrip/Textures/7671b202-0ecf-4560-9f04-7c1178aa0ec6_normal"
DEFAULT_RM_PATH = "/Game/customMaterials/weapon_heavyAuto/heavyAuto_noUpGrip/Textures/7671b202-0ecf-4560-9f04-7c1178aa0ec6_rm"

OVERDRIVE_SCALARS = {
    "VentMaskMin": 0.055,
    "VentMaskMax": 0.16,
    "EnableOverdriveArc": 1.0,
    "OverdriveArcLineWidth": 0.028,
    "OverdriveArcThreshold": 0.56,
    "OverdriveArcIntensity": 24.0,
    "OverdriveCrackIntensity": 2.4,
}
ARC_COLOR = unreal.LinearColor(0.03, 0.35, 1.0, 1.0)
CRACK_COLOR = unreal.LinearColor(0.02, 0.24, 1.0, 1.0)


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


def _load_or_raise(asset_path, expected_cls=None):
    obj = eal.load_asset(asset_path)
    if not obj:
        raise RuntimeError(f"无法加载资产: {asset_path}")
    if expected_cls and not isinstance(obj, expected_cls):
        raise TypeError(
            f"资产类型不匹配 {asset_path}: 期望 {expected_cls.__name__}, 实际 {type(obj).__name__}"
        )
    return obj


def _scalar(mat, name, val, x, y, group="OverdriveArc"):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, x, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", float(val))
    if group:
        e.set_editor_property("group", group)
    return e


def _vector(mat, name, rgba_color, x, y, group="OverdriveArc"):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, x, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", rgba_color)
    if group:
        e.set_editor_property("group", group)
    return e


def _const(mat, val, x, y):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, x, y)
    e.set_editor_property("r", float(val))
    return e


def _bin_op(mat, expr_cls, a, b, x, y, out_a="", out_b=""):
    e = mel.create_material_expression(mat, expr_cls, x, y)
    _wire(a, out_a, e, "A")
    _wire(b, out_b, e, "B")
    return e


def _unary(mat, expr_cls, src, x, y, out_src="", pin_in=""):
    e = mel.create_material_expression(mat, expr_cls, x, y)
    _wire(src, out_src, e, pin_in)
    return e


def _strip_existing_overdrive_branch(mat):
    """在重建电弧分支前，安全拆回原散热窗 Emissive 主干（保留 PBR 与 HeatGlow 节点）。"""
    exprs = mel.get_material_expressions(mat)
    vent_out_expr = None
    for expr in exprs:
        if isinstance(expr, unreal.MaterialExpressionScalarParameter):
            pname = str(expr.get_editor_property("parameter_name"))
            if pname == "VentMaskMin":
                expr.set_editor_property("default_value", OVERDRIVE_SCALARS["VentMaskMin"])
            elif pname == "VentMaskMax":
                expr.set_editor_property("default_value", OVERDRIVE_SCALARS["VentMaskMax"])

    # 若 MP_EmissiveColor 已外接了 Add(vent_em, overdrive_gated)，则沿 A 端回退一步并清理孤立节点
    em_node = mel.get_material_property_input_node(mat, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    em_out = mel.get_material_property_input_node_output_name(mat, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    has_overdrive = any(
        isinstance(e, unreal.MaterialExpressionScalarParameter)
        and str(e.get_editor_property("parameter_name")) == "OverdriveArcAlpha"
        for e in exprs
    )
    if has_overdrive and isinstance(em_node, unreal.MaterialExpressionAdd):
        a_src = mel.get_material_expression_input_node(em_node, "A") if hasattr(mel, "get_material_expression_input_node") else None
        if a_src:
            vent_out_expr = a_src
            _wire_prop(vent_out_expr, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
            mel.delete_unused_material_expressions(mat) if hasattr(mel, "delete_unused_material_expressions") else None
            return vent_out_expr, ""

    if not em_node:
        raise RuntimeError(f"{MASTER_MAT_PATH} 的 MP_EMISSIVE_COLOR 未连接源节点！")
    return em_node, em_out


def upgrade_weapon_master_with_overdrive_arc():
    mat = _load_or_raise(MASTER_MAT_PATH, unreal.Material)
    noise_tex = _load_or_raise(NOISE_TEX_PATH, unreal.Texture2D)

    already_upgraded = any(
        isinstance(e, unreal.MaterialExpressionScalarParameter)
        and str(e.get_editor_property("parameter_name")) == "OverdriveCrackIntensity"
        for e in mel.get_material_expressions(mat)
    )

    if not already_upgraded:
        existing_em, existing_em_out = _strip_existing_overdrive_branch(mat)

        # 开关与动画 Alpha 门控
        enable_arc = _scalar(mat, "EnableOverdriveArc", 1.0, -1480, -1580)
        arc_alpha = _scalar(mat, "OverdriveArcAlpha", 0.0, -1480, -1480)
        enable_sat = _unary(mat, unreal.MaterialExpressionSaturate, enable_arc, -1280, -1580)
        alpha_sat = _unary(mat, unreal.MaterialExpressionSaturate, arc_alpha, -1280, -1480)
        arc_gate = _bin_op(mat, unreal.MaterialExpressionMultiply, enable_sat, alpha_sat, -1080, -1530)

        # 宏观顶点法线 Fresnel vs 像素法线 Fresnel（分离轮廓电弧与表面法线裂纹）
        vnorm = mel.create_material_expression(mat, unreal.MaterialExpressionVertexNormalWS, -1280, -1720)
        fresnel_macro = mel.create_material_expression(mat, unreal.MaterialExpressionFresnel, -1040, -1720)
        fresnel_macro.set_editor_property("exponent", 4.0)
        fresnel_macro.set_editor_property("base_reflect_fraction", 0.0)
        _wire(vnorm, "", fresnel_macro, "Normal")

        fresnel_pixel = mel.create_material_expression(mat, unreal.MaterialExpressionFresnel, -1040, -1340)
        fresnel_pixel.set_editor_property("exponent", 5.0)
        fresnel_pixel.set_editor_property("base_reflect_fraction", 0.0)
        sub_crack = _bin_op(mat, unreal.MaterialExpressionSubtract, fresnel_pixel, fresnel_macro, -820, -1380)
        crack_mask = _unary(mat, unreal.MaterialExpressionSaturate, sub_crack, -640, -1380)

        # Layer A: 极细稀疏深电蓝轮廓电弧丝
        uv_node = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1820, -1920)
        uv_a = _bin_op(mat, unreal.MaterialExpressionMultiply, uv_node, _const(mat, 6.5, -1820, -1820), -1620, -1920)
        pan_a = mel.create_material_expression(mat, unreal.MaterialExpressionPanner, -1420, -1920)
        pan_a.set_editor_property("speed_x", 1.8)
        pan_a.set_editor_property("speed_y", 0.30)
        _wire(uv_a, "", pan_a, "Coordinate")

        tex_a = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -1200, -1960)
        tex_a.set_editor_property("parameter_name", "OverdriveArcNoiseTexture")
        tex_a.set_editor_property("texture", noise_tex)
        tex_a.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
        tex_a.set_editor_property("group", "OverdriveArc")
        _wire_any(pan_a, "", tex_a, ("UVs", "Coordinates"))

        centered_a = _bin_op(
            mat, unreal.MaterialExpressionSubtract, tex_a, _const(mat, 0.5, -1180, -1820), -980, -1940, out_a="R"
        )
        dist_a = _unary(mat, unreal.MaterialExpressionAbs, centered_a, -800, -1940)
        line_w = _scalar(mat, "OverdriveArcLineWidth", OVERDRIVE_SCALARS["OverdriveArcLineWidth"], -980, -2060)
        ss_line = mel.create_material_expression(mat, unreal.MaterialExpressionSmoothStep, -620, -1960)
        _wire(_const(mat, 0.0, -800, -2040), "", ss_line, "Min")
        _wire(line_w, "", ss_line, "Max")
        _wire(dist_a, "", ss_line, "Value")
        vein_line = _unary(mat, unreal.MaterialExpressionOneMinus, ss_line, -440, -1960)

        uv_b = _bin_op(mat, unreal.MaterialExpressionMultiply, uv_node, _const(mat, 3.8, -1820, -1720), -1620, -1760)
        pan_b = mel.create_material_expression(mat, unreal.MaterialExpressionPanner, -1420, -1760)
        pan_b.set_editor_property("speed_x", -1.3)
        pan_b.set_editor_property("speed_y", 0.45)
        _wire(uv_b, "", pan_b, "Coordinate")

        tex_b = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -1200, -1780)
        tex_b.set_editor_property("texture", noise_tex)
        tex_b.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
        _wire_any(pan_b, "", tex_b, ("UVs", "Coordinates"))

        arc_thr = _scalar(mat, "OverdriveArcThreshold", OVERDRIVE_SCALARS["OverdriveArcThreshold"], -980, -1820)
        arc_thr_hi = _bin_op(mat, unreal.MaterialExpressionAdd, arc_thr, _const(mat, 0.12, -980, -1720), -780, -1780)
        sparse_gate = mel.create_material_expression(mat, unreal.MaterialExpressionSmoothStep, -600, -1800)
        _wire(arc_thr, "", sparse_gate, "Min")
        _wire(arc_thr_hi, "", sparse_gate, "Max")
        _wire(tex_b, "R", sparse_gate, "Value")

        arc_pattern = _bin_op(mat, unreal.MaterialExpressionMultiply, vein_line, sparse_gate, -260, -1880)
        arc_mask = _bin_op(mat, unreal.MaterialExpressionMultiply, fresnel_macro, arc_pattern, -80, -1780)

        arc_color = _vector(mat, "OverdriveArcColor", ARC_COLOR, -260, -1660)
        arc_intensity = _scalar(mat, "OverdriveArcIntensity", OVERDRIVE_SCALARS["OverdriveArcIntensity"], -260, -1520)
        arc_hdr = _bin_op(mat, unreal.MaterialExpressionMultiply, arc_color, arc_intensity, -60, -1600, out_a="RGB")
        arc_em = _bin_op(mat, unreal.MaterialExpressionMultiply, arc_hdr, arc_mask, 120, -1680)

        # Layer B: 温和压暗的深蓝缝隙裂纹
        crack_noise = _bin_op(
            mat,
            unreal.MaterialExpressionAdd,
            _const(mat, 0.55, -640, -1260),
            _bin_op(mat, unreal.MaterialExpressionMultiply, tex_b, _const(mat, 0.45, -820, -1240), -640, -1180, out_a="R"),
            -460,
            -1240,
        )
        crack_shaped = _bin_op(mat, unreal.MaterialExpressionMultiply, crack_mask, crack_noise, -280, -1320)
        crack_color = _vector(mat, "OverdriveCrackColor", CRACK_COLOR, -280, -1180)
        crack_intensity = _scalar(mat, "OverdriveCrackIntensity", OVERDRIVE_SCALARS["OverdriveCrackIntensity"], -280, -1040)
        crack_hdr = _bin_op(mat, unreal.MaterialExpressionMultiply, crack_color, crack_intensity, -60, -1120, out_a="RGB")
        crack_em = _bin_op(mat, unreal.MaterialExpressionMultiply, crack_hdr, crack_shaped, 120, -1220)

        overdrive_sum = _bin_op(mat, unreal.MaterialExpressionAdd, arc_em, crack_em, 300, -1460)
        overdrive_gated = _bin_op(mat, unreal.MaterialExpressionMultiply, overdrive_sum, arc_gate, 480, -1480)
        final_em = _bin_op(
            mat, unreal.MaterialExpressionAdd, existing_em, overdrive_gated, 680, -900, out_a=existing_em_out
        )
        _wire_prop(final_em, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

        mel.recompile_material(mat)
        eal.save_loaded_asset(mat, only_if_is_dirty=False)
        unreal.log(f"[BR80_VFX] 已重构并保存 OverdriveArc/Crack 母材质: {MASTER_MAT_PATH}")
    else:
        unreal.log(f"[BR80_VFX] 检测到 {MASTER_MAT_PATH} 已包含重构后的 OverdriveCrackIntensity，跳过重复连线。")

    return mat, noise_tex


def _sync_mi(mi_path, master_mat, noise_tex, alpha_value, include_base_pbr=False):
    mi = _load_or_raise(mi_path, unreal.MaterialInstanceConstant)
    mel.set_material_instance_parent(mi, master_mat)
    if include_base_pbr:
        mel.set_material_instance_texture_parameter_value(
            mi, "BaseColorTexture", _load_or_raise(DEFAULT_BASECOLOR_PATH, unreal.Texture2D)
        )
        mel.set_material_instance_texture_parameter_value(
            mi, "NormalTexture", _load_or_raise(DEFAULT_NORMAL_PATH, unreal.Texture2D)
        )
        mel.set_material_instance_texture_parameter_value(
            mi, "MetallicRoughnessTexture", _load_or_raise(DEFAULT_RM_PATH, unreal.Texture2D)
        )
        for k, v in {
            "MicroDetailStrength": 0.25,
            "MicroDetailTiling": 32.0,
            "HeatGlow": 1.2,
            "IdleBreathSpeed": 0.45,
            "IdleBreathDepth": 0.38,
            "RPMProgress": 0.0,
            "RPMGlowBoost": 160.0,
            "OverchargeProgress": 0.0,
            "OverchargeGlowBoost": 120.0,
            "OverchargeBreathSpeed": 4.5,
        }.items():
            mel.set_material_instance_scalar_parameter_value(mi, k, float(v))
        mel.set_material_instance_vector_parameter_value(
            mi, "OverheatColor", unreal.LinearColor(0.05, 0.85, 1.0, 1.0)
        )

    mel.set_material_instance_texture_parameter_value(mi, "OverdriveArcNoiseTexture", noise_tex)
    for k, v in OVERDRIVE_SCALARS.items():
        mel.set_material_instance_scalar_parameter_value(mi, k, float(v))
    mel.set_material_instance_scalar_parameter_value(mi, "OverdriveArcAlpha", float(alpha_value))
    mel.set_material_instance_vector_parameter_value(mi, "OverdriveArcColor", ARC_COLOR)
    mel.set_material_instance_vector_parameter_value(mi, "OverdriveCrackColor", CRACK_COLOR)
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, only_if_is_dirty=False)
    return mi


def ensure_archive_mi(master_mat, noise_tex):
    if not eal.does_asset_exist(ARCHIVE_MI_PATH):
        mi = asset_tools.create_asset(
            ARCHIVE_MI_NAME,
            MAT_PKG,
            unreal.MaterialInstanceConstant,
            unreal.MaterialInstanceConstantFactoryNew(),
        )
        if not mi:
            raise RuntimeError(f"创建存档材质实例失败: {ARCHIVE_MI_PATH}")
    _sync_mi(ARCHIVE_MI_PATH, master_mat, noise_tex, alpha_value=1.0, include_base_pbr=True)
    unreal.log(f"[BR80_VFX] 弧丝与暗裂纹存档实例已保存: {ARCHIVE_MI_PATH}")


def run():
    master_mat, noise_tex = upgrade_weapon_master_with_overdrive_arc()
    _sync_mi(WEAPON_MI_PATH, master_mat, noise_tex, alpha_value=0.0, include_base_pbr=False)
    unreal.log(f"[BR80_VFX] 现役武器材质实例已同步保存: {WEAPON_MI_PATH}")
    ensure_archive_mi(master_mat, noise_tex)
    unreal.log("[BR80_VFX] 全部更新与存档完成！")


# UE 5.8 Python 规范：末尾直接调用 run()
run()
