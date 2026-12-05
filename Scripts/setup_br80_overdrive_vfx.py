"""
UE 5.8 武器右键 Overdrive 视觉特效脚本 (setup_br80_overdrive_vfx.py)

包含两部分（均不破坏现有 PBR、微金属细节与蓝色散热窗射速/过载呼吸发光）：
A. 枪身电弧边缘附魔升级（M_HeavyAuto_WeaponMaster + tripo_material_...）：
   - 新增开关 EnableOverdriveArc（默认 1.0；设为 0.0 即一键关闭，免重编译）
   - 新增动态驱动参数 OverdriveArcAlpha（默认 0.0，由蓝图 Timeline 0->1 驱动）
   - 仅在窄 Fresnel(5.0) 轮廓边缘叠加双层反向 Panner 滚动噪波（SmoothStep 抠出极细高压电弧丝）
   - 通过 Add 叠接入 MP_EMISSIVE_COLOR
B. 枪口双全息加速环资产（统一放在 /Game/customMaterials/weapon_heavyAuto/）：
   - 新建母材质 M_OverdriveHoloRing（Additive + Unlit + TwoSided，极坐标分段圆环 + 扫描线 + 着色器自转）
   - 新建材质实例 MI_OverdriveHoloRing_Inner（内环正向快转，12 细密刻度）
   - 新建材质实例 MI_OverdriveHoloRing_Outer（外环反向慢转，4 分段准星框）

运行方式（UE 5.8 编辑器底部 Output Log 切到 Python）：
exec(open(r"D:/UE5/GAS/Scripts/setup_br80_overdrive_vfx.py", encoding="utf-8").read())
"""

import unreal


mel = unreal.MaterialEditingLibrary
eal = unreal.EditorAssetLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()

MASTER_MAT_PATH = "/Game/customMaterials/weapon_heavyAuto/heavyAuto_noUpGrip/Materials/M_HeavyAuto_WeaponMaster"
WEAPON_MI_PATH = "/Game/customMaterials/weapon_heavyAuto/heavyAuto_noUpGrip/Materials/tripo_material_d4e4e79f-ee39-405f-b365-f61ffa22faa7"
NOISE_TEX_PATH = "/Game/MixedVFX/Textures/T_Noise_05"

HOLO_PKG = "/Game/customMaterials/weapon_heavyAuto"
HOLO_MAT_NAME = "M_OverdriveHoloRing"
HOLO_MAT_PATH = f"{HOLO_PKG}/{HOLO_MAT_NAME}"
HOLO_MI_INNER_NAME = "MI_OverdriveHoloRing_Inner"
HOLO_MI_OUTER_NAME = "MI_OverdriveHoloRing_Outer"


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


def _const2(mat, r, g, x, y):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionConstant2Vector, x, y)
    e.set_editor_property("r", float(r))
    e.set_editor_property("g", float(g))
    return e


def _mask(mat, src, r, g, b, x, y):
    m = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, x, y)
    m.set_editor_property("r", bool(r))
    m.set_editor_property("g", bool(g))
    m.set_editor_property("b", bool(b))
    m.set_editor_property("a", False)
    _wire(src, "", m, "")
    return m


def _bin_op(mat, expr_cls, a, b, x, y, out_a="", out_b=""):
    e = mel.create_material_expression(mat, expr_cls, x, y)
    _wire(a, out_a, e, "A")
    _wire(b, out_b, e, "B")
    return e


def _unary(mat, expr_cls, src, x, y, out_src="", pin_in=""):
    e = mel.create_material_expression(mat, expr_cls, x, y)
    _wire(src, out_src, e, pin_in)
    return e


def upgrade_weapon_master_with_overdrive_arc():
    mat = _load_or_raise(MASTER_MAT_PATH, unreal.Material)
    noise_tex = _load_or_raise(NOISE_TEX_PATH, unreal.Texture2D)

    already_upgraded = False
    for expr in mel.get_material_expressions(mat):
        if isinstance(expr, unreal.MaterialExpressionScalarParameter):
            if str(expr.get_editor_property("parameter_name")) == "OverdriveArcAlpha":
                already_upgraded = True
                break

    if not already_upgraded:
        existing_em = mel.get_material_property_input_node(
            mat, unreal.MaterialProperty.MP_EMISSIVE_COLOR
        )
        existing_em_out = mel.get_material_property_input_node_output_name(
            mat, unreal.MaterialProperty.MP_EMISSIVE_COLOR
        )
        if not existing_em:
            raise RuntimeError(f"{MASTER_MAT_PATH} 的 MP_EMISSIVE_COLOR 未连接源节点！")

        enable_arc = _scalar(mat, "EnableOverdriveArc", 1.0, -1380, -1580, group="OverdriveArc")
        arc_alpha = _scalar(mat, "OverdriveArcAlpha", 0.0, -1380, -1480, group="OverdriveArc")
        enable_sat = _unary(mat, unreal.MaterialExpressionSaturate, enable_arc, -1180, -1580)
        alpha_sat = _unary(mat, unreal.MaterialExpressionSaturate, arc_alpha, -1180, -1480)
        arc_gate = _bin_op(mat, unreal.MaterialExpressionMultiply, enable_sat, alpha_sat, -960, -1530)

        fresnel = mel.create_material_expression(mat, unreal.MaterialExpressionFresnel, -960, -1720)
        fresnel.set_editor_property("exponent", 5.0)
        fresnel.set_editor_property("base_reflect_fraction", 0.01)

        uv_node = mel.create_material_expression(
            mat, unreal.MaterialExpressionTextureCoordinate, -1620, -1860
        )

        uv_a = _bin_op(
            mat,
            unreal.MaterialExpressionMultiply,
            uv_node,
            _const(mat, 4.0, -1620, -1760),
            -1420,
            -1860,
        )
        pan_a = mel.create_material_expression(mat, unreal.MaterialExpressionPanner, -1220, -1860)
        pan_a.set_editor_property("speed_x", 1.6)
        pan_a.set_editor_property("speed_y", 0.25)
        _wire(uv_a, "", pan_a, "Coordinate")

        tex_a = mel.create_material_expression(
            mat, unreal.MaterialExpressionTextureSampleParameter2D, -1000, -1960
        )
        tex_a.set_editor_property("parameter_name", "OverdriveArcNoiseTexture")
        tex_a.set_editor_property("texture", noise_tex)
        tex_a.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
        tex_a.set_editor_property("group", "OverdriveArc")
        _wire_any(pan_a, "", tex_a, ("UVs", "Coordinates"))

        uv_b = _bin_op(
            mat,
            unreal.MaterialExpressionMultiply,
            uv_node,
            _const(mat, 7.5, -1620, -1680),
            -1420,
            -1700,
        )
        pan_b = mel.create_material_expression(mat, unreal.MaterialExpressionPanner, -1220, -1700)
        pan_b.set_editor_property("speed_x", -2.2)
        pan_b.set_editor_property("speed_y", 0.65)
        _wire(uv_b, "", pan_b, "Coordinate")

        tex_b = mel.create_material_expression(
            mat, unreal.MaterialExpressionTextureSample, -1000, -1720
        )
        tex_b.set_editor_property("texture", noise_tex)
        tex_b.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
        _wire_any(pan_b, "", tex_b, ("UVs", "Coordinates"))

        arc_raw = _bin_op(
            mat,
            unreal.MaterialExpressionMultiply,
            tex_a,
            tex_b,
            -760,
            -1840,
            out_a="R",
            out_b="R",
        )

        arc_thr = _scalar(mat, "OverdriveArcThreshold", 0.48, -960, -1960, group="OverdriveArc")
        arc_max = _bin_op(
            mat,
            unreal.MaterialExpressionAdd,
            arc_thr,
            _const(mat, 0.14, -960, -1860),
            -760,
            -1960,
        )
        arc_filament = mel.create_material_expression(
            mat, unreal.MaterialExpressionSmoothStep, -540, -1860
        )
        _wire(arc_thr, "", arc_filament, "Min")
        _wire(arc_max, "", arc_filament, "Max")
        _wire(arc_raw, "", arc_filament, "Value")

        arc_edge = _bin_op(mat, unreal.MaterialExpressionMultiply, fresnel, arc_filament, -360, -1740)
        arc_mask = _bin_op(mat, unreal.MaterialExpressionMultiply, arc_edge, arc_gate, -180, -1640)

        arc_color = _vector(
            mat, "OverdriveArcColor", (0.08, 0.90, 1.0, 1.0), -360, -1520, group="OverdriveArc"
        )
        arc_intensity = _scalar(
            mat, "OverdriveArcIntensity", 45.0, -360, -1380, group="OverdriveArc"
        )
        arc_hdr = _bin_op(
            mat,
            unreal.MaterialExpressionMultiply,
            arc_color,
            arc_intensity,
            -160,
            -1460,
            out_a="RGB",
            out_b="",
        )
        arc_em = _bin_op(mat, unreal.MaterialExpressionMultiply, arc_hdr, arc_mask, 40, -1540)

        final_em = _bin_op(
            mat,
            unreal.MaterialExpressionAdd,
            existing_em,
            arc_em,
            560,
            -900,
            out_a=existing_em_out,
            out_b="",
        )
        _wire_prop(final_em, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

        mel.recompile_material(mat)
        eal.save_loaded_asset(mat, only_if_is_dirty=False)
        unreal.log(f"[BR80_VFX] 已将 OverdriveArc 叠加接入并保存: {MASTER_MAT_PATH}")
    else:
        unreal.log(f"[BR80_VFX] 检测到 {MASTER_MAT_PATH} 已含 OverdriveArcAlpha，跳过重复连线。")

    mi = _load_or_raise(WEAPON_MI_PATH, unreal.MaterialInstanceConstant)
    mel.set_material_instance_texture_parameter_value(mi, "OverdriveArcNoiseTexture", noise_tex)
    for k, v in {
        "EnableOverdriveArc": 1.0,
        "OverdriveArcAlpha": 0.0,
        "OverdriveArcThreshold": 0.48,
        "OverdriveArcIntensity": 45.0,
    }.items():
        mel.set_material_instance_scalar_parameter_value(mi, k, float(v))
    mel.set_material_instance_vector_parameter_value(
        mi, "OverdriveArcColor", unreal.LinearColor(0.08, 0.90, 1.0, 1.0)
    )
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, only_if_is_dirty=False)
    unreal.log(f"[BR80_VFX] 武器材质实例 OverdriveArc 参数已同步保存: {WEAPON_MI_PATH}")


def _get_or_create_mi(pkg_path, name, parent_mat, scalars, vectors):
    full = f"{pkg_path}/{name}"
    if eal.does_asset_exist(full):
        mi = _load_or_raise(full, unreal.MaterialInstanceConstant)
    else:
        mi = asset_tools.create_asset(
            name,
            pkg_path,
            unreal.MaterialInstanceConstant,
            unreal.MaterialInstanceConstantFactoryNew(),
        )
        if not mi:
            raise RuntimeError(f"创建材质实例失败: {full}")
    mel.set_material_instance_parent(mi, parent_mat)
    for k, v in scalars.items():
        mel.set_material_instance_scalar_parameter_value(mi, k, float(v))
    for k, v in vectors.items():
        mel.set_material_instance_vector_parameter_value(mi, k, v)
    mel.update_material_instance(mi)
    eal.save_loaded_asset(mi, only_if_is_dirty=False)
    unreal.log(f"[BR80_VFX] 全息环材质实例已保存: {full}")
    return mi


def build_overdrive_holo_ring_assets():
    if eal.does_asset_exist(HOLO_MAT_PATH):
        mat = _load_or_raise(HOLO_MAT_PATH, unreal.Material)
        mel.delete_all_material_expressions(mat)
    else:
        mat = asset_tools.create_asset(
            HOLO_MAT_NAME, HOLO_PKG, unreal.Material, unreal.MaterialFactoryNew()
        )
        if not mat:
            raise RuntimeError(f"创建全息环母材质失败: {HOLO_MAT_PATH}")

    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)

    uv = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1800, 0)
    uv_c = _bin_op(
        mat,
        unreal.MaterialExpressionSubtract,
        uv,
        _const2(mat, 0.5, 0.5, -1800, 120),
        -1580,
        20,
    )
    dx = _mask(mat, uv_c, True, False, False, -1380, -120)
    dy = _mask(mat, uv_c, False, True, False, -1380, 20)

    dot_uv = _bin_op(mat, unreal.MaterialExpressionDotProduct, uv_c, uv_c, -1380, 180)
    r = _unary(mat, unreal.MaterialExpressionSquareRoot, dot_uv, -1200, 180)

    atan2_n = mel.create_material_expression(mat, unreal.MaterialExpressionArctangent2, -1180, -80)
    _wire(dy, "", atan2_n, "Y")
    _wire(dx, "", atan2_n, "X")
    theta_norm = _bin_op(
        mat,
        unreal.MaterialExpressionMultiply,
        atan2_n,
        _const(mat, 0.15915494, -1180, 40),
        -980,
        -60,
    )

    time_n = mel.create_material_expression(mat, unreal.MaterialExpressionTime, -1380, -340)
    spin_speed = _scalar(mat, "SpinSpeed", 1.2, -1380, -480, group="HoloRing")
    rpm_prog = _scalar(mat, "RPMProgress", 0.0, -1580, -580, group="HoloRing")
    rpm_sat = _unary(mat, unreal.MaterialExpressionSaturate, rpm_prog, -1380, -580)
    rpm_mult = _bin_op(
        mat,
        unreal.MaterialExpressionAdd,
        _const(mat, 1.0, -1200, -640),
        _bin_op(
            mat,
            unreal.MaterialExpressionMultiply,
            rpm_sat,
            _const(mat, 1.2, -1200, -560),
            -1040,
            -580,
        ),
        -880,
        -600,
    )
    spin_rate = _bin_op(mat, unreal.MaterialExpressionMultiply, spin_speed, rpm_mult, -720, -480)
    spin_off = _bin_op(mat, unreal.MaterialExpressionMultiply, time_n, spin_rate, -560, -380)
    angle_rot = _bin_op(mat, unreal.MaterialExpressionAdd, theta_norm, spin_off, -400, -180)

    ring_radius = _scalar(mat, "RingRadius", 0.38, -1200, 320, group="HoloRing")
    ring_thick = _scalar(mat, "RingThickness", 0.022, -1200, 440, group="HoloRing")
    dist_main = _unary(
        mat,
        unreal.MaterialExpressionAbs,
        _bin_op(mat, unreal.MaterialExpressionSubtract, r, ring_radius, -980, 260),
        -800,
        260,
    )
    thick_min = _bin_op(
        mat,
        unreal.MaterialExpressionMultiply,
        ring_thick,
        _const(mat, 0.35, -980, 440),
        -800,
        400,
    )
    ss_main = mel.create_material_expression(mat, unreal.MaterialExpressionSmoothStep, -600, 280)
    _wire(thick_min, "", ss_main, "Min")
    _wire(ring_thick, "", ss_main, "Max")
    _wire(dist_main, "", ss_main, "Value")
    main_ring = _unary(mat, unreal.MaterialExpressionOneMinus, ss_main, -420, 280)

    seg_count = _scalar(mat, "SegmentCount", 6.0, -400, -340, group="HoloRing")
    seg_duty = _scalar(mat, "SegmentDuty", 0.15, -240, -340, group="HoloRing")
    seg_wave = _unary(
        mat,
        unreal.MaterialExpressionSine,
        _bin_op(mat, unreal.MaterialExpressionMultiply, angle_rot, seg_count, -220, -200),
        -60,
        -200,
    )
    seg_max = _bin_op(
        mat,
        unreal.MaterialExpressionAdd,
        seg_duty,
        _const(mat, 0.12, -240, -440),
        -60,
        -380,
    )
    seg_mask = mel.create_material_expression(mat, unreal.MaterialExpressionSmoothStep, 120, -240)
    _wire(seg_duty, "", seg_mask, "Min")
    _wire(seg_max, "", seg_mask, "Max")
    _wire(seg_wave, "", seg_mask, "Value")

    rail_r = _bin_op(
        mat,
        unreal.MaterialExpressionSubtract,
        ring_radius,
        _const(mat, 0.045, -1200, 560),
        -980,
        540,
    )
    rail_dist = _unary(
        mat,
        unreal.MaterialExpressionAbs,
        _bin_op(mat, unreal.MaterialExpressionSubtract, r, rail_r, -800, 540),
        -640,
        540,
    )
    ss_rail = mel.create_material_expression(mat, unreal.MaterialExpressionSmoothStep, -460, 540)
    _wire(_const(mat, 0.002, -640, 620), "", ss_rail, "Min")
    _wire(_const(mat, 0.009, -640, 700), "", ss_rail, "Max")
    _wire(rail_dist, "", ss_rail, "Value")
    thin_rail = _bin_op(
        mat,
        unreal.MaterialExpressionMultiply,
        _unary(mat, unreal.MaterialExpressionOneMinus, ss_rail, -280, 540),
        _const(mat, 0.45, -280, 640),
        -100,
        540,
    )

    ring_shape = _bin_op(
        mat,
        unreal.MaterialExpressionAdd,
        _bin_op(mat, unreal.MaterialExpressionMultiply, main_ring, seg_mask, 280, 80),
        thin_rail,
        440,
        220,
    )

    scan_in = _bin_op(
        mat,
        unreal.MaterialExpressionAdd,
        _bin_op(
            mat,
            unreal.MaterialExpressionMultiply,
            dy,
            _const(mat, 48.0, -1180, -220),
            -980,
            -220,
        ),
        _bin_op(
            mat,
            unreal.MaterialExpressionMultiply,
            time_n,
            _const(mat, 2.5, -1180, -320),
            -980,
            -320,
        ),
        -760,
        -260,
    )
    scan_sin = _unary(mat, unreal.MaterialExpressionSine, scan_in, -580, -260)
    scan_factor = _bin_op(
        mat,
        unreal.MaterialExpressionAdd,
        _const(mat, 0.78, -580, -160),
        _bin_op(
            mat,
            unreal.MaterialExpressionMultiply,
            scan_sin,
            _const(mat, 0.22, -580, -80),
            -380,
            -120,
        ),
        -180,
        -120,
    )

    ss_edge = mel.create_material_expression(mat, unreal.MaterialExpressionSmoothStep, -600, 120)
    _wire(_const(mat, 0.45, -800, 120), "", ss_edge, "Min")
    _wire(_const(mat, 0.495, -800, 200), "", ss_edge, "Max")
    _wire(r, "", ss_edge, "Value")
    edge_fade = _unary(mat, unreal.MaterialExpressionOneMinus, ss_edge, -420, 120)

    ring_color = _vector(mat, "RingColor", (0.05, 0.88, 1.0, 1.0), 280, -220, group="HoloRing")
    ring_intensity = _scalar(mat, "RingIntensity", 14.0, 280, -60, group="HoloRing")
    ring_opacity = _scalar(mat, "RingOpacity", 1.0, 280, 40, group="HoloRing")
    op_sat = _unary(mat, unreal.MaterialExpressionSaturate, ring_opacity, 440, 40)

    hdr_col = _bin_op(
        mat,
        unreal.MaterialExpressionMultiply,
        ring_color,
        ring_intensity,
        480,
        -140,
        out_a="RGB",
        out_b="",
    )
    shape_scan = _bin_op(mat, unreal.MaterialExpressionMultiply, ring_shape, scan_factor, 600, 180)
    vis_mask = _bin_op(mat, unreal.MaterialExpressionMultiply, edge_fade, op_sat, 600, 60)
    em_final = _bin_op(
        mat,
        unreal.MaterialExpressionMultiply,
        _bin_op(mat, unreal.MaterialExpressionMultiply, hdr_col, shape_scan, 760, 20),
        vis_mask,
        920,
        40,
    )
    _wire_prop(em_final, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    mel.layout_material_expressions(mat)
    mel.recompile_material(mat)
    eal.save_loaded_asset(mat, only_if_is_dirty=False)
    unreal.log(f"[BR80_VFX] 全息环母材质已编译并保存: {HOLO_MAT_PATH}")

    _get_or_create_mi(
        HOLO_PKG,
        HOLO_MI_INNER_NAME,
        mat,
        scalars={
            "RingRadius": 0.36,
            "RingThickness": 0.024,
            "SegmentCount": 12.0,
            "SegmentDuty": 0.15,
            "SpinSpeed": 1.35,
            "RPMProgress": 0.0,
            "RingIntensity": 18.0,
            "RingOpacity": 1.0,
        },
        vectors={"RingColor": unreal.LinearColor(0.10, 0.92, 1.0, 1.0)},
    )
    _get_or_create_mi(
        HOLO_PKG,
        HOLO_MI_OUTER_NAME,
        mat,
        scalars={
            "RingRadius": 0.40,
            "RingThickness": 0.020,
            "SegmentCount": 4.0,
            "SegmentDuty": 0.20,
            "SpinSpeed": -0.85,
            "RPMProgress": 0.0,
            "RingIntensity": 14.0,
            "RingOpacity": 1.0,
        },
        vectors={"RingColor": unreal.LinearColor(0.02, 0.68, 1.0, 1.0)},
    )


def run():
    upgrade_weapon_master_with_overdrive_arc()
    build_overdrive_holo_ring_assets()
    unreal.log("[BR80_VFX] Part A 与 Part B 全部执行完毕！")


# UE 5.8 Python 规范：末尾直接调用 run()
run()
