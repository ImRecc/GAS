"""
UE 5.8 纯材质相机雨幕与贴地流动雾着色器重建脚本 (rebuild_rain_and_mist_materials.py)

用途：
- 修复 UE 5.8 MaterialExpressionSaturate/OneMinus/Abs/SquareRoot/ComponentMask (空引脚名 "")
  以及 MaterialExpressionNoise ("World Position" 引脚名) 的连线，确保 PCD3D_SM6 零报错编译。
- 不触碰 M_SoftMist_Base / NS_CyberMotes，完整保留受光变色小方块浮尘效果。
- 更新 MI_RainCurtain_Inner、MI_RainCurtain_Outer、MI_FloorMist_Default 实例参数，并刷新视口。

运行方式（UE5 编辑器底部 Output Log 左侧切到 "Python"）：
exec(open(r"D:/UE5/GAS/Scripts/rebuild_rain_and_mist_materials.py", encoding="utf-8").read())
"""

import unreal


mel = unreal.MaterialEditingLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()


def _wire(src, src_out, dst, dst_in):
    ok = mel.connect_material_expressions(src, src_out, dst, dst_in)
    if not ok:
        raise RuntimeError(
            f"材质连线失败: {type(src).__name__}.{src_out!r} -> {type(dst).__name__}.{dst_in!r}"
        )


def _wire_prop(src, src_out, mat_prop):
    ok = mel.connect_material_property(src, src_out, mat_prop)
    if not ok:
        raise RuntimeError(f"材质主节点连线失败: {type(src).__name__}.{src_out!r} -> {mat_prop}")


def _get_or_create_material(pkg_path, name):
    full = f"{pkg_path}/{name}"
    if unreal.EditorAssetLibrary.does_asset_exist(full):
        mat = unreal.EditorAssetLibrary.load_asset(full)
        mel.delete_all_material_expressions(mat)
    else:
        mat = asset_tools.create_asset(name, pkg_path, unreal.Material, unreal.MaterialFactoryNew())
    return mat, full


def _get_or_create_mi(pkg_path, name, parent_mat, scalars, vectors):
    full = f"{pkg_path}/{name}"
    if unreal.EditorAssetLibrary.does_asset_exist(full):
        mi = unreal.EditorAssetLibrary.load_asset(full)
    else:
        mi = asset_tools.create_asset(
            name, pkg_path, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew()
        )
    mel.set_material_instance_parent(mi, parent_mat)
    for k, v in scalars.items():
        mel.set_material_instance_scalar_parameter_value(mi, k, v)
    for k, v in vectors.items():
        mel.set_material_instance_vector_parameter_value(mi, k, v)
    mel.update_material_instance(mi)
    unreal.EditorAssetLibrary.save_loaded_asset(mi, only_if_is_dirty=False)
    return mi


def _scalar(mat, name, val, x, y):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, x, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", val)
    return e


def _vector(mat, name, val, x, y):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, x, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", val)
    return e


def _const(mat, val, x, y):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, x, y)
    e.set_editor_property("r", val)
    return e


def _const2(mat, r, g, x, y):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionConstant2Vector, x, y)
    e.set_editor_property("r", r)
    e.set_editor_property("g", g)
    return e


def build_floor_mist_material(pkg_path="/Game/Core/VFX", mat_name="M_FloorMist_Scroll"):
    mat, full_path = _get_or_create_material(pkg_path, mat_name)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)

    uv = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1400, 0)

    # 1. 椭圆软边缘遮罩：saturate(1 - length(UV - 0.5) * 2) ^ EdgeSoftness
    sub_uv = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -1200, -140)
    _wire(uv, "", sub_uv, "A")
    _wire(_const2(mat, 0.5, 0.5, -1400, -160), "", sub_uv, "B")

    dot_uv = mel.create_material_expression(mat, unreal.MaterialExpressionDotProduct, -1040, -140)
    _wire(sub_uv, "", dot_uv, "A")
    _wire(sub_uv, "", dot_uv, "B")

    sqrt_uv = mel.create_material_expression(mat, unreal.MaterialExpressionSquareRoot, -900, -140)
    _wire(dot_uv, "", sqrt_uv, "")

    mul_2 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -760, -140)
    _wire(sqrt_uv, "", mul_2, "A")
    _wire(_const(mat, 2.0, -900, -40), "", mul_2, "B")

    om_uv = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -620, -140)
    _wire(mul_2, "", om_uv, "")

    sat_uv = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -480, -140)
    _wire(om_uv, "", sat_uv, "")

    pow_uv = mel.create_material_expression(mat, unreal.MaterialExpressionPower, -320, -140)
    _wire(sat_uv, "", pow_uv, "Base")
    _wire(_scalar(mat, "EdgeSoftness", 2.0, -480, -40), "", pow_uv, "Exp")

    # 2. 双层不同速滚动噪波
    time_e = mel.create_material_expression(mat, unreal.MaterialExpressionTime, -1400, 320)
    uv_scaled = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1200, 120)
    _wire(uv, "", uv_scaled, "A")
    _wire(_scalar(mat, "NoiseScale", 2.6, -1400, 140), "", uv_scaled, "B")

    def _noise_layer(su_name, su_val, sv_name, sv_val, scale_mult, y_base):
        app_spd = mel.create_material_expression(mat, unreal.MaterialExpressionAppendVector, -1060, y_base + 20)
        _wire(_scalar(mat, su_name, su_val, -1220, y_base), "", app_spd, "A")
        _wire(_scalar(mat, sv_name, sv_val, -1220, y_base + 80), "", app_spd, "B")

        mul_t = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -900, y_base + 40)
        _wire(app_spd, "", mul_t, "A")
        _wire(time_e, "", mul_t, "B")

        uv_layer = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -900, y_base - 60)
        _wire(uv_scaled, "", uv_layer, "A")
        _wire(_const(mat, scale_mult, -1060, y_base - 60), "", uv_layer, "B")

        add_uv = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -740, y_base)
        _wire(uv_layer, "", add_uv, "A")
        _wire(mul_t, "", add_uv, "B")

        app3 = mel.create_material_expression(mat, unreal.MaterialExpressionAppendVector, -600, y_base)
        _wire(add_uv, "", app3, "A")
        _wire(_const(mat, 0.0, -740, y_base + 80), "", app3, "B")

        nz = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -440, y_base)
        nz.set_editor_property("noise_function", unreal.NoiseFunction.NOISEFUNCTION_VALUE_ALU)
        nz.set_editor_property("scale", 1.0)
        nz.set_editor_property("levels", 2)
        nz.set_editor_property("output_min", 0.25)
        nz.set_editor_property("output_max", 1.0)
        _wire(app3, "", nz, "World Position")
        return nz

    n1 = _noise_layer("ScrollSpeedAU", 0.045, "ScrollSpeedAV", 0.015, 1.0, 220)
    n2 = _noise_layer("ScrollSpeedBU", -0.028, "ScrollSpeedBV", 0.022, 1.45, 440)
    n_mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -240, 300)
    _wire(n1, "", n_mul, "A")
    _wire(n2, "", n_mul, "B")

    mask_comb = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -80, 120)
    _wire(pow_uv, "", mask_comb, "A")
    _wire(n_mul, "", mask_comb, "B")

    op_mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 80, 160)
    _wire(mask_comb, "", op_mul, "A")
    _wire(_scalar(mat, "MistOpacity", 0.24, -80, 260), "", op_mul, "B")

    # 3. DepthFade 消硬边
    df = mel.create_material_expression(mat, unreal.MaterialExpressionDepthFade, 260, 180)
    _wire(op_mul, "", df, "Opacity")
    _wire(_scalar(mat, "FadeDistance", 150.0, 80, 320), "", df, "FadeDistance")

    # 4. 自发光颜色 * 亮度
    em_mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 260, -200)
    _wire(_vector(mat, "MistColor", unreal.LinearColor(0.38, 0.68, 0.84, 1.0), 40, -240), "RGB", em_mul, "A")
    _wire(_scalar(mat, "MistBrightness", 1.25, 60, -100), "", em_mul, "B")

    _wire_prop(em_mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    _wire_prop(df, "", unreal.MaterialProperty.MP_OPACITY)

    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
    return mat, full_path


def build_rain_curtain_material(pkg_path="/Game/Core/VFX", mat_name="M_RainCurtain_Scroll"):
    mat, full_path = _get_or_create_material(pkg_path, mat_name)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)

    uv = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1450, 0)

    ru = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1250, -80)
    ru.set_editor_property("r", True)
    ru.set_editor_property("g", False)
    _wire(uv, "", ru, "")

    rv = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1250, 120)
    rv.set_editor_property("r", False)
    rv.set_editor_property("g", True)
    _wire(uv, "", rv, "")

    rtime = mel.create_material_expression(mat, unreal.MaterialExpressionTime, -1250, 480)

    # 1. 高频横向 + 斜向拉伸 + 高速向下滚动 UV
    u_mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1000, -120)
    _wire(ru, "", u_mul, "A")
    _wire(_scalar(mat, "HorizontalTiling", 96.0, -1250, -220), "", u_mul, "B")

    v_slant = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1000, 40)
    _wire(rv, "", v_slant, "A")
    _wire(_scalar(mat, "SlantFactor", 8.0, -1250, 240), "", v_slant, "B")

    u_comb = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -820, -40)
    _wire(u_mul, "", u_comb, "A")
    _wire(v_slant, "", u_comb, "B")

    v_mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1000, 260)
    _wire(rv, "", v_mul, "A")
    _wire(_scalar(mat, "VerticalTiling", 6.0, -1250, 340), "", v_mul, "B")

    t_fall = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1000, 420)
    _wire(rtime, "", t_fall, "A")
    _wire(_scalar(mat, "FallSpeed", 9.0, -1250, 580), "", t_fall, "B")

    v_comb = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -820, 320)
    _wire(v_mul, "", v_comb, "A")
    _wire(t_fall, "", v_comb, "B")

    app2 = mel.create_material_expression(mat, unreal.MaterialExpressionAppendVector, -660, 120)
    _wire(u_comb, "", app2, "A")
    _wire(v_comb, "", app2, "B")

    app3 = mel.create_material_expression(mat, unreal.MaterialExpressionAppendVector, -500, 120)
    _wire(app2, "", app3, "A")
    _wire(_const(mat, 0.0, -660, 240), "", app3, "B")

    # 2. VALUE_ALU 程序化高频噪波并锐化成清晰细长雨丝
    r_noise = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -340, 120)
    r_noise.set_editor_property("noise_function", unreal.NoiseFunction.NOISEFUNCTION_VALUE_ALU)
    r_noise.set_editor_property("scale", 1.0)
    r_noise.set_editor_property("levels", 1)
    r_noise.set_editor_property("output_min", 0.0)
    r_noise.set_editor_property("output_max", 1.0)
    _wire(app3, "", r_noise, "World Position")

    sub_th = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -160, 120)
    _wire(r_noise, "", sub_th, "A")
    _wire(_scalar(mat, "StreakThreshold", 0.72, -340, 280), "", sub_th, "B")

    mul_sh = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 0, 120)
    _wire(sub_th, "", mul_sh, "A")
    _wire(_scalar(mat, "StreakSharpness", 6.0, -160, 280), "", mul_sh, "B")

    sat_st = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, 160, 120)
    _wire(mul_sh, "", sat_st, "")

    # 3. 顶部/底部边缘淡出（中间 72% 保持全亮，极端看天/看地 14% 柔和淡出防穿帮）
    sub_v = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -560, 520)
    _wire(rv, "", sub_v, "A")
    _wire(_const(mat, 0.5, -720, 580), "", sub_v, "B")

    abs_v = mel.create_material_expression(mat, unreal.MaterialExpressionAbs, -420, 520)
    _wire(sub_v, "", abs_v, "")

    mul_v2 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -280, 520)
    _wire(abs_v, "", mul_v2, "A")
    _wire(_const(mat, 2.0, -420, 620), "", mul_v2, "B")

    om_v = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -140, 520)
    _wire(mul_v2, "", om_v, "")

    mul_fade = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 20, 520)
    _wire(om_v, "", mul_fade, "A")
    _wire(_scalar(mat, "EdgeFadeSharpness", 3.5, -140, 620), "", mul_fade, "B")

    sat_v = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, 180, 520)
    _wire(mul_fade, "", sat_v, "")

    streak_faded = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 340, 240)
    _wire(sat_st, "", streak_faded, "A")
    _wire(sat_v, "", streak_faded, "B")

    final_op = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 500, 260)
    _wire(streak_faded, "", final_op, "A")
    _wire(_scalar(mat, "RainOpacity", 0.65, 340, 400), "", final_op, "B")

    # 4. 霓虹冷青雨丝自发光颜色 * 亮度
    em_mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 420, -180)
    _wire(_vector(mat, "RainColor", unreal.LinearColor(0.62, 0.90, 1.0, 1.0), 180, -240), "RGB", em_mul, "A")
    _wire(_scalar(mat, "RainBrightness", 2.6, 220, -80), "", em_mul, "B")

    _wire_prop(em_mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    _wire_prop(final_op, "", unreal.MaterialProperty.MP_OPACITY)

    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
    return mat, full_path


def run():
    fm_mat, _ = build_floor_mist_material()
    _get_or_create_mi(
        "/Game/Core/VFX",
        "MI_FloorMist_Default",
        fm_mat,
        scalars={
            "MistOpacity": 0.24,
            "MistBrightness": 1.25,
            "FadeDistance": 150.0,
            "EdgeSoftness": 2.0,
            "NoiseScale": 2.6,
            "ScrollSpeedAU": 0.045,
            "ScrollSpeedAV": 0.015,
            "ScrollSpeedBU": -0.028,
            "ScrollSpeedBV": 0.022,
        },
        vectors={"MistColor": unreal.LinearColor(0.38, 0.68, 0.84, 1.0)},
    )

    rc_mat, _ = build_rain_curtain_material()
    _get_or_create_mi(
        "/Game/Core/VFX",
        "MI_RainCurtain_Inner",
        rc_mat,
        scalars={
            "HorizontalTiling": 96.0,
            "VerticalTiling": 6.0,
            "SlantFactor": 8.0,
            "FallSpeed": 9.0,
            "StreakThreshold": 0.72,
            "StreakSharpness": 6.0,
            "EdgeFadeSharpness": 3.5,
            "RainOpacity": 0.65,
            "RainBrightness": 2.6,
        },
        vectors={"RainColor": unreal.LinearColor(0.62, 0.90, 1.0, 1.0)},
    )
    _get_or_create_mi(
        "/Game/Core/VFX",
        "MI_RainCurtain_Outer",
        rc_mat,
        scalars={
            "HorizontalTiling": 160.0,
            "VerticalTiling": 7.0,
            "SlantFactor": 11.0,
            "FallSpeed": 6.5,
            "StreakThreshold": 0.74,
            "StreakSharpness": 5.5,
            "EdgeFadeSharpness": 3.5,
            "RainOpacity": 0.42,
            "RainBrightness": 1.8,
        },
        vectors={"RainColor": unreal.LinearColor(0.45, 0.78, 0.96, 1.0)},
    )

    unreal.log("[RainMistFix] 已重建并编译 M_FloorMist_Scroll / M_RainCurtain_Scroll 及全部材质实例（未改动 NS_CyberMotes）！")


# 直接调用 run()，兼容 UE5 Output Log Python 执行环境
run()
