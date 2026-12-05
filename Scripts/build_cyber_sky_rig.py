r"""
UE 5.8 赛博雨夜双层天空盒一键构建与部署脚本 (build_cyber_sky_rig.py)

功能：
1. 导入预处理后的 4K 天空球、4K 真 360° 全景城市环 (Pano360)、2K 航拍夜景海岸底盘及旧版备选贴图至 /Game/customMaterials/LevelEnv/SkyRig/
2. M_SkyDome_StormNight：保留 4K 暴风云地平线青紫辉光 + 天顶改用 Planar 平面双层直线平推云（零圆盘、零极点漩涡）
3. 自动探测 SM_OpenCylinder UV 范围并归一化，默认挂载零重复 360° 环 MI_SkylineRing_Pano360（HorizontalRepeats=1.0）
4. M_CityAbyssFloor 升级为 2K 真实航拍夜景海港底盘 + 缓慢飘动低空雾斑 + 外缘浓雾淡出（彻底替换电子棋盘）
5. 构建 3 层复合蓝图 /Game/bps/levelMap/BP_CyberSkyRig（SkyDomeMesh 3.5km + SkylineRingMesh 2.0km×2.7km + CityAbyssFloorMesh -180m）并自动设置 ExponentialHeightFog.FogCutoffDistance = 250000.0

编辑器内一键运行（Output Log 切到 Cmd）：
   py "D:/UE5/GAS/Scripts/build_cyber_sky_rig.py"

无头干跑验证（绝不写盘）：
   $env:DRY_RUN_NO_SAVE="1"
"""

import os
import unreal

DRY_RUN = os.environ.get("DRY_RUN_NO_SAVE", "0") == "1"
DRY_RUN_MAP = os.environ.get("DRY_RUN_MAP", "/Game/maps/testMap/t_起伏坡谷_摆件底盘")

PROC_DIR = r"D:\UE5\GAS\rawAssets\ambience\skybox\_processed"
SKYRIG_PKG = "/Game/customMaterials/LevelEnv/SkyRig"
BP_PKG = "/Game/bps/levelMap"
BP_NAME = "BP_CyberSkyRig"
BP_PATH = f"{BP_PKG}/{BP_NAME}"

OPEN_CYLINDER_PATH = "/Game/Core/VFX/SM_OpenCylinder"
PLANE_MESH_PATH = "/Engine/BasicShapes/Plane"
SKY_SPHERE_CANDIDATES = (
    "/Engine/BasicShapes/Sphere",
    "/Engine/EngineSky/SM_SkySphere",
)

ENV_SKY_FOLDER = "EnvSky_Auto"
ENV_SKY_TAG = "EnvSky_Auto"

TARGET_DOME_RADIUS_CM = 350000.0
TARGET_RING_RADIUS_CM = 200000.0
TARGET_RING_HEIGHT_CM = 270000.0
TARGET_RING_Z_OFFSET_CM = 27400.0
TARGET_FLOOR_SIZE_CM = 500000.0
TARGET_FLOOR_Z_CM = -18000.0
HEIGHT_FOG_CUTOFF_CM = 250000.0

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
sds = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)


def _save_if_live(asset):
    if not DRY_RUN and asset is not None:
        eal.save_loaded_asset(asset, only_if_is_dirty=False)


def _wire(src, src_out, dst, dst_in):
    if not mel.connect_material_expressions(src, src_out, dst, dst_in):
        raise RuntimeError(
            f"材质连线失败: {type(src).__name__}.{src_out!r} -> {type(dst).__name__}.{dst_in!r}"
        )


def _wire_any(src, src_out, dst, candidate_pins):
    for pin in candidate_pins:
        if mel.connect_material_expressions(src, src_out, dst, pin):
            return pin
    raise RuntimeError(
        f"材质连线失败: {type(src).__name__}.{src_out!r} -> {type(dst).__name__}.{candidate_pins!r}"
    )


def _wire_prop(src, src_out, prop):
    if not mel.connect_material_property(src, src_out, prop):
        raise RuntimeError(
            f"材质主节点连线失败: {type(src).__name__}.{src_out!r} -> {prop}"
        )


def _scalar(mat, name, val, x, y, group="SkyRig"):
    e = mel.create_material_expression(
        mat, unreal.MaterialExpressionScalarParameter, x, y
    )
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", float(val))
    try:
        e.set_editor_property("group", group)
    except Exception:
        pass
    return e


def _vector(mat, name, rgba, x, y, group="SkyRig"):
    e = mel.create_material_expression(
        mat, unreal.MaterialExpressionVectorParameter, x, y
    )
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", unreal.LinearColor(*rgba))
    try:
        e.set_editor_property("group", group)
    except Exception:
        pass
    return e


def _const(mat, val, x, y):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, x, y)
    e.set_editor_property("r", float(val))
    return e


def _const2(mat, r, g, x, y):
    e = mel.create_material_expression(
        mat, unreal.MaterialExpressionConstant2Vector, x, y
    )
    e.set_editor_property("r", float(r))
    e.set_editor_property("g", float(g))
    return e


def _const3(mat, r, g, b, x, y):
    e = mel.create_material_expression(
        mat, unreal.MaterialExpressionConstant3Vector, x, y
    )
    e.set_editor_property("constant", unreal.LinearColor(float(r), float(g), float(b), 1.0))
    return e


def _mask(mat, src, r, g, b, x, y):
    m = mel.create_material_expression(
        mat, unreal.MaterialExpressionComponentMask, x, y
    )
    m.set_editor_property("r", bool(r))
    m.set_editor_property("g", bool(g))
    m.set_editor_property("b", bool(b))
    m.set_editor_property("a", False)
    _wire(src, "", m, "")
    return m


def _bin_op(mat, cls, a_node, b_node, x, y, a_out="", b_out=""):
    n = mel.create_material_expression(mat, cls, x, y)
    _wire(a_node, a_out, n, "A")
    _wire(b_node, b_out, n, "B")
    return n


def _lerp(mat, a_node, b_node, alpha_node, x, y, a_out="", b_out="", alpha_out=""):
    n = mel.create_material_expression(
        mat, unreal.MaterialExpressionLinearInterpolate, x, y
    )
    _wire(a_node, a_out, n, "A")
    _wire(b_node, b_out, n, "B")
    _wire(alpha_node, alpha_out, n, "Alpha")
    return n


def _smoothstep(mat, min_node, max_node, val_node, x, y, min_out="", max_out="", val_out=""):
    n = mel.create_material_expression(mat, unreal.MaterialExpressionSmoothStep, x, y)
    _wire(min_node, min_out, n, "Min")
    _wire(max_node, max_out, n, "Max")
    _wire(val_node, val_out, n, "Value")
    return n


def _saturate(mat, src_node, x, y, src_out=""):
    n = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, x, y)
    _wire(src_node, src_out, n, "")
    return n


def _tex_param(mat, name, tex_obj, sampler_type, x, y, group="SkyRig"):
    e = mel.create_material_expression(
        mat, unreal.MaterialExpressionTextureSampleParameter2D, x, y
    )
    e.set_editor_property("parameter_name", name)
    if tex_obj:
        e.set_editor_property("texture", tex_obj)
    if sampler_type is not None:
        e.set_editor_property("sampler_type", sampler_type)
    try:
        e.set_editor_property("group", group)
    except Exception:
        pass
    return e


def _get_or_create_material(pkg_path, mat_name):
    full_path = f"{pkg_path}/{mat_name}"
    if eal.does_asset_exist(full_path):
        mat = eal.load_asset(full_path)
        mel.delete_all_material_expressions(mat)
    else:
        eal.make_directory(pkg_path)
        mat = asset_tools.create_asset(
            mat_name, pkg_path, unreal.Material, unreal.MaterialFactoryNew()
        )
    return mat, full_path


def _ensure_mi(pkg_path, mi_name, parent_mat, scalars, vectors, textures):
    full_path = f"{pkg_path}/{mi_name}"
    if eal.does_asset_exist(full_path):
        mi = eal.load_asset(full_path)
    else:
        eal.make_directory(pkg_path)
        mi = asset_tools.create_asset(
            mi_name,
            pkg_path,
            unreal.MaterialInstanceConstant,
            unreal.MaterialInstanceConstantFactoryNew(),
        )
    mel.set_material_instance_parent(mi, parent_mat)
    for k, v in scalars.items():
        mel.set_material_instance_scalar_parameter_value(mi, k, float(v))
    for k, v in vectors.items():
        mel.set_material_instance_vector_parameter_value(mi, k, unreal.LinearColor(*v))
    for k, tex_obj in textures.items():
        if tex_obj is not None:
            mel.set_material_instance_texture_parameter_value(mi, k, tex_obj)
    mel.update_material_instance(mi)
    _save_if_live(mi)
    unreal.log(f"[CyberSkyRig] 已配置材质实例: {full_path}")
    return mi


def import_processed_textures():
    specs = [
        (os.path.join(PROC_DIR, "T_SkyDome_StormNight_4K.png"), SKYRIG_PKG, "T_SkyDome_StormNight_4K", unreal.TextureAddress.TA_CLAMP),
        (os.path.join(PROC_DIR, "T_SkylineRing_Pano360_RGBA.png"), SKYRIG_PKG, "T_SkylineRing_Pano360", unreal.TextureAddress.TA_CLAMP),
        (os.path.join(PROC_DIR, "T_CityAbyssFloor_Aerial_2K.png"), SKYRIG_PKG, "T_CityAbyssFloor_Aerial_2K", unreal.TextureAddress.TA_WRAP),
        (os.path.join(PROC_DIR, "T_SkylineRing_NightCity_RGBA.png"), SKYRIG_PKG, "T_SkylineRing_NightCity", unreal.TextureAddress.TA_CLAMP),
        (os.path.join(PROC_DIR, "T_SkylineRing_Silhouette_RGBA.png"), SKYRIG_PKG, "T_SkylineRing_Silhouette", unreal.TextureAddress.TA_CLAMP),
        (os.path.join(PROC_DIR, "T_SkylineRing_RainyCity_RGBA.png"), SKYRIG_PKG, "T_SkylineRing_RainyCity", unreal.TextureAddress.TA_CLAMP),
    ]
    eal.make_directory(SKYRIG_PKG)
    tasks = []
    dest_paths = {}
    addr_y_map = {}
    for src_file, dest_pkg, dest_name, addr_y in specs:
        if not os.path.isfile(src_file):
            raise FileNotFoundError(
                f"找不到预处理贴图: {src_file}。请先运行 D:/UE5/GAS/Scripts/preprocess_skybox_assets.py"
            )
        dest_path = f"{dest_pkg}/{dest_name}"
        dest_paths[dest_name] = dest_path
        addr_y_map[dest_name] = addr_y
        t = unreal.AssetImportTask()
        t.set_editor_property("filename", src_file)
        t.set_editor_property("destination_path", dest_pkg)
        t.set_editor_property("destination_name", dest_name)
        t.set_editor_property("replace_existing", True)
        t.set_editor_property("replace_existing_settings", True)
        t.set_editor_property("automated", True)
        t.set_editor_property("save", False)
        tasks.append(t)

    asset_tools.import_asset_tasks(tasks)

    textures = {}
    for dest_name, dest_path in dest_paths.items():
        tex = unreal.load_asset(dest_path)
        if not tex or not isinstance(tex, unreal.Texture2D):
            raise RuntimeError(f"导入贴图失败: {dest_path}")
        tex.set_editor_property("address_x", unreal.TextureAddress.TA_WRAP)
        tex.set_editor_property("address_y", addr_y_map[dest_name])
        tex.set_editor_property("srgb", True)
        tex.set_editor_property(
            "compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT
        )
        try:
            tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_SKYBOX)
        except Exception:
            pass
        try:
            tex.post_edit_change()
        except Exception:
            pass
        _save_if_live(tex)
        textures[dest_name] = tex
        unreal.log(f"[CyberSkyRig] 已就绪贴图资产: {dest_path}")

    return textures


def build_skydome_material(sky_tex):
    mat, full_path = _get_or_create_material(SKYRIG_PKG, "M_SkyDome_StormNight")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("is_sky", True)

    # 1. 解析球面方向向量: Dir = Normalize(WorldPosition - ObjectPositionWS)
    wpos = mel.create_material_expression(
        mat, unreal.MaterialExpressionWorldPosition, -1850, -140
    )
    opos = mel.create_material_expression(
        mat, unreal.MaterialExpressionObjectPositionWS, -1850, 40
    )
    delta = _bin_op(mat, unreal.MaterialExpressionSubtract, wpos, opos, -1620, -60)
    dir_ws = mel.create_material_expression(
        mat, unreal.MaterialExpressionNormalize, -1440, -60
    )
    _wire(delta, "", dir_ws, "VectorInput")

    dx = _mask(mat, dir_ws, True, False, False, -1240, -240)
    dy = _mask(mat, dir_ws, False, True, False, -1240, -120)
    dz = _mask(mat, dir_ws, False, False, True, -1240, 20)

    # 2. U_base = atan2(Dy, Dx) / (2*pi) + 0.5 + YawOffset（静止不绕天顶转圈，彻底消除极点漩涡）
    atan2_node = mel.create_material_expression(
        mat, unreal.MaterialExpressionArctangent2, -1020, -200
    )
    _wire(dy, "", atan2_node, "Y")
    _wire(dx, "", atan2_node, "X")

    inv_2pi = _const(mat, 0.15915494, -1020, -60)
    u_norm = _bin_op(mat, unreal.MaterialExpressionMultiply, atan2_node, inv_2pi, -840, -180)
    u_plus_half = _bin_op(
        mat,
        unreal.MaterialExpressionAdd,
        u_norm,
        _const(mat, 0.5, -1020, 20),
        -680,
        -180,
    )

    yaw_off = _scalar(mat, "YawOffset", 0.0, -840, -340)
    u_final = _bin_op(mat, unreal.MaterialExpressionAdd, u_plus_half, yaw_off, -500, -220)
    time_node = mel.create_material_expression(
        mat, unreal.MaterialExpressionTime, -1240, 460
    )

    # 3. V_base = Saturate(1.0 - (Elev * VerticalScale + HorizonOffset)), VerticalScale+HorizonOffset=1.00 不截断天顶
    dz_clamp = mel.create_material_expression(
        mat, unreal.MaterialExpressionClamp, -1020, 120
    )
    _wire_any(dz, "", dz_clamp, ("", "Input"))
    _wire(_const(mat, -0.9999, -1200, 180), "", dz_clamp, "Min")
    _wire(_const(mat, 0.9999, -1200, 260), "", dz_clamp, "Max")

    asin_node = mel.create_material_expression(
        mat, unreal.MaterialExpressionArcsine, -840, 120
    )
    _wire_any(dz_clamp, "", asin_node, ("", "Input"))

    elev = _bin_op(
        mat,
        unreal.MaterialExpressionMultiply,
        asin_node,
        _const(mat, 0.63661977, -840, 240),
        -680,
        120,
    )
    v_scale = _scalar(mat, "VerticalScale", 0.86, -680, 260)
    h_off = _scalar(mat, "HorizonOffset", 0.14, -520, 260)

    elev_scaled = _bin_op(mat, unreal.MaterialExpressionMultiply, elev, v_scale, -520, 120)
    elev_shifted = _bin_op(mat, unreal.MaterialExpressionAdd, elev_scaled, h_off, -360, 120)
    one_minus_v = _bin_op(
        mat,
        unreal.MaterialExpressionSubtract,
        _const(mat, 1.0, -360, 240),
        elev_shifted,
        -220,
        120,
    )
    v_final = _saturate(mat, one_minus_v, -80, 120)

    uv_node = mel.create_material_expression(
        mat, unreal.MaterialExpressionAppendVector, -60, -80
    )
    _wire(u_final, "", uv_node, "A")
    _wire(v_final, "", uv_node, "B")

    # 4. Mip0 采样（彻底消除 atan2 背面 1px Mipmap 接缝）
    tex_node = _tex_param(
        mat,
        "SkyTexture",
        sky_tex,
        unreal.MaterialSamplerType.SAMPLERTYPE_COLOR,
        120,
        -120,
    )
    tex_node.set_editor_property("mip_value_mode", unreal.TextureMipValueMode.TMVM_MIP_LEVEL)
    tex_node.set_editor_property("const_mip_value", 0)
    _wire_any(uv_node, "", tex_node, ("Coordinates", "UVs"))

    # 5. Planar Sky-Plane 头顶双层直线平推暴风云（正头顶 90° 无任何极点与圆盘）
    dir_xy = _mask(mat, dir_ws, True, True, False, -1040, 480)
    max_dz = _bin_op(
        mat,
        unreal.MaterialExpressionMax,
        dz,
        _const(mat, 0.0, -1040, 600),
        -880,
        560,
    )
    dome_curv = _scalar(mat, "CloudDomeCurvature", 0.28, -880, 680)
    plane_denom = _bin_op(mat, unreal.MaterialExpressionAdd, max_dz, dome_curv, -720, 600)
    plane_uv = _bin_op(mat, unreal.MaterialExpressionDivide, dir_xy, plane_denom, -560, 520)

    wind_speed = _scalar(mat, "CloudWindSpeed", 0.045, -1040, 760)
    wt = _bin_op(mat, unreal.MaterialExpressionMultiply, time_node, wind_speed, -860, 760)

    def _build_planar_cloud_layer(uv_scale_name, uv_scale_val, vx, vy, z_slice, levels, y_off):
        l_scale = _scalar(mat, uv_scale_name, uv_scale_val, -400, y_off - 80)
        uv_scaled = _bin_op(mat, unreal.MaterialExpressionMultiply, plane_uv, l_scale, -240, y_off - 40)
        wx = _bin_op(
            mat, unreal.MaterialExpressionMultiply, wt, _const(mat, vx, -700, y_off + 60), -520, y_off + 40
        )
        wy = _bin_op(
            mat, unreal.MaterialExpressionMultiply, wt, _const(mat, vy, -700, y_off + 140), -520, y_off + 120
        )
        w_vec2 = mel.create_material_expression(mat, unreal.MaterialExpressionAppendVector, -360, y_off + 60)
        _wire(wx, "", w_vec2, "A")
        _wire(wy, "", w_vec2, "B")
        uv_moved = _bin_op(mat, unreal.MaterialExpressionAdd, uv_scaled, w_vec2, -100, y_off)
        p_3d = mel.create_material_expression(mat, unreal.MaterialExpressionAppendVector, 60, y_off)
        _wire(uv_moved, "", p_3d, "A")
        _wire(_const(mat, z_slice, -100, y_off + 120), "", p_3d, "B")

        n = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, 240, y_off)
        n.set_editor_property("noise_function", unreal.NoiseFunction.NOISEFUNCTION_VALUE_ALU)
        n.set_editor_property("scale", 1.0)
        n.set_editor_property("levels", int(levels))
        n.set_editor_property("output_min", 0.0)
        n.set_editor_property("output_max", 1.0)
        _wire(p_3d, "", n, "World Position")
        return n

    n1 = _build_planar_cloud_layer("CloudLayer1Scale", 1.35, 1.0, 0.35, 0.0, 4, 520)
    n2 = _build_planar_cloud_layer("CloudLayer2Scale", 2.90, 1.40, -0.86, 3.7, 3, 780)

    n1_w = _bin_op(mat, unreal.MaterialExpressionMultiply, n1, _const(mat, 0.65, 240, 640), 420, 540)
    n2_w = _bin_op(mat, unreal.MaterialExpressionMultiply, n2, _const(mat, 0.35, 240, 900), 420, 760)
    n_mix = _bin_op(mat, unreal.MaterialExpressionAdd, n1_w, n2_w, 580, 640)
    n_shift = _bin_op(
        mat, unreal.MaterialExpressionSubtract, n_mix, _const(mat, 0.24, 580, 760), 740, 640
    )
    n_gain = _bin_op(
        mat, unreal.MaterialExpressionMultiply, n_shift, _const(mat, 1.45, 740, 760), 900, 640
    )
    cloud_density = _saturate(mat, n_gain, 1060, 640)

    z_dark = _vector(mat, "ZenithDarkColor", (0.010, 0.022, 0.042, 1.0), 900, 860)
    z_light = _vector(mat, "ZenithLightColor", (0.048, 0.140, 0.225, 1.0), 900, 1020)
    planar_raw = _lerp(
        mat, z_dark, z_light, cloud_density, 1220, 820, a_out="RGB", b_out="RGB"
    )

    # 6. 地平线青紫辉光选择性提亮（围绕 V ∈ [0.62..0.92]）
    h_in = _smoothstep(
        mat,
        _const(mat, 0.62, -60, 260),
        _const(mat, 0.88, -60, 340),
        v_final,
        140,
        240,
    )
    h_out_ss = _smoothstep(
        mat,
        _const(mat, 0.92, -60, 420),
        _const(mat, 1.00, -60, 500),
        v_final,
        140,
        380,
    )
    h_out = _bin_op(
        mat,
        unreal.MaterialExpressionSubtract,
        _const(mat, 1.0, 140, 480),
        h_out_ss,
        300,
        380,
    )
    horizon_mask = _bin_op(mat, unreal.MaterialExpressionMultiply, h_in, h_out, 440, 300)
    glow_boost = _scalar(mat, "HorizonGlowBoost", 1.35, 300, 200)
    glow_mult = _lerp(
        mat,
        _const(mat, 1.0, 440, 180),
        glow_boost,
        horizon_mask,
        600,
        240,
    )

    # 7. 4K 底图色调整形 + 中高空平推云融合
    tex_safe = _bin_op(
        mat,
        unreal.MaterialExpressionMax,
        tex_node,
        _const3(mat, 0.0001, 0.0001, 0.0001, 260, -240),
        420,
        -120,
        a_out="RGB",
    )
    sky_contrast = _scalar(mat, "SkyContrast", 1.06, 420, 20)
    sky_pow = mel.create_material_expression(
        mat, unreal.MaterialExpressionPower, 580, -100
    )
    _wire(tex_safe, "", sky_pow, "Base")
    _wire_any(sky_contrast, "", sky_pow, ("Exp", "Exponent"))

    sky_bright = _scalar(mat, "SkyBrightness", 1.25, 580, 60)
    sky_tint = _vector(mat, "SkyTint", (1.0, 1.0, 1.0, 1.0), 580, -260)

    c1 = _bin_op(mat, unreal.MaterialExpressionMultiply, sky_pow, sky_bright, 740, -60)
    c2 = _bin_op(mat, unreal.MaterialExpressionMultiply, c1, glow_mult, 880, 20)
    base_sky_col = _bin_op(
        mat, unreal.MaterialExpressionMultiply, c2, sky_tint, 1040, 0, b_out="RGB"
    )
    planar_cloud_col = _bin_op(
        mat, unreal.MaterialExpressionMultiply, planar_raw, sky_bright, 1380, 820
    )

    zb_start = _scalar(mat, "ZenithBlendStart", 0.28, 740, 320)
    zb_end = _scalar(mat, "ZenithBlendEnd", 0.66, 740, 420)
    zenith_blend = _smoothstep(mat, zb_start, zb_end, elev, 940, 360)

    # 中空渐入平推云细节：MidMask = SmoothStep(0.08, 0.34, Elev) * (1.0 - ZenithBlend)
    mid_in = _smoothstep(
        mat, _const(mat, 0.08, 740, 180), _const(mat, 0.34, 740, 260), elev, 940, 180
    )
    one_minus_zb = _bin_op(
        mat, unreal.MaterialExpressionSubtract, _const(mat, 1.0, 940, 480), zenith_blend, 1100, 440
    )
    mid_mask = _bin_op(mat, unreal.MaterialExpressionMultiply, mid_in, one_minus_zb, 1240, 280)
    mid_mod_strength = _scalar(mat, "MidCloudModStrength", 0.42, 1240, 420)
    mid_alpha = _bin_op(
        mat, unreal.MaterialExpressionMultiply, mid_mask, mid_mod_strength, 1400, 360
    )
    cd_scaled = _bin_op(
        mat, unreal.MaterialExpressionMultiply, cloud_density, _const(mat, 0.34, 1220, 560), 1380, 540
    )
    mod_raw = _bin_op(
        mat, unreal.MaterialExpressionAdd, _const(mat, 0.84, 1380, 640), cd_scaled, 1520, 540
    )
    mod_factor = _lerp(
        mat, _const(mat, 1.0, 1400, 460), mod_raw, mid_alpha, 1660, 420
    )
    base_mod = _bin_op(
        mat, unreal.MaterialExpressionMultiply, base_sky_col, mod_factor, 1780, 120
    )
    upper_sky_col = _lerp(
        mat, base_mod, planar_cloud_col, zenith_blend, 1940, 240
    )

    # 8. 下半球紧致深渊淡出（彻底消灭 V=1.0 底行竖向拉伸条纹）
    abyss_num = _bin_op(
        mat,
        unreal.MaterialExpressionSubtract,
        _const(mat, 0.02, -340, 1020),
        elev,
        -160,
        1020,
    )
    abyss_div = _bin_op(
        mat,
        unreal.MaterialExpressionDivide,
        abyss_num,
        _const(mat, 0.16, -160, 1140),
        20,
        1020,
    )
    abyss_sat = _saturate(mat, abyss_div, 180, 1020)
    abyss_strength = _scalar(mat, "LowerAbyssFadeStrength", 1.0, 180, 1140)
    abyss_alpha = _bin_op(
        mat, unreal.MaterialExpressionMultiply, abyss_sat, abyss_strength, 360, 1040
    )
    nadir_col = _vector(mat, "NadirMistColor", (0.010, 0.022, 0.040, 1.0), 1600, 940)

    final_emissive = _lerp(
        mat, upper_sky_col, nadir_col, abyss_alpha, 2120, 320, b_out="RGB"
    )
    _wire_prop(final_emissive, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    mel.recompile_material(mat)
    _save_if_live(mat)
    unreal.log(f"[CyberSkyRig] 已编译并就绪天空球母材质（Planar 无极点平推云版）: {full_path}")
    return mat


def probe_open_cylinder_uv(cyl_mesh):
    """
    探测 SM_OpenCylinder 的 UV0.U 与 UV0.V 实际范围和极性：
    - 测量 U=[u_min..u_max], V=[v_min..v_max] 用于归一化到 [0, 1]（解决世界比例贴图只映射 0..0.159 问题）。
    - 若 V_min 在顶部 (+Z) 且 V_max 在底部 (-Z)，则 FlipV = 0.0；否则 FlipV = 1.0。
    """
    try:
        smd = cyl_mesh.get_static_mesh_description(0)
        if smd:
            def _make_vi_id(idx):
                try:
                    return unreal.VertexInstanceID(idx)
                except TypeError:
                    vi = unreal.VertexInstanceID()
                    vi.import_text(f"(IDValue={idx})")
                    return vi

            count = smd.get_vertex_instance_count()
            u_min, u_max = 1e9, -1e9
            v_min, v_max = 1e9, -1e9
            z_at_vmin, z_at_vmax = [], []
            for idx in range(count):
                vi_id = _make_vi_id(idx)
                if not smd.is_vertex_instance_valid(vi_id):
                    continue
                v_id = smd.get_vertex_instance_vertex(vi_id)
                pos = smd.get_vertex_position(v_id)
                uv = smd.get_vertex_instance_uv(vi_id, 0)
                if uv.x < u_min:
                    u_min = float(uv.x)
                if uv.x > u_max:
                    u_max = float(uv.x)
                if uv.y < v_min - 1e-4:
                    v_min = float(uv.y)
                    z_at_vmin = [float(pos.z)]
                elif abs(uv.y - v_min) <= 1e-4:
                    z_at_vmin.append(float(pos.z))
                if uv.y > v_max + 1e-4:
                    v_max = float(uv.y)
                    z_at_vmax = [float(pos.z)]
                elif abs(uv.y - v_max) <= 1e-4:
                    z_at_vmax.append(float(pos.z))
            if z_at_vmin and z_at_vmax:
                avg_z_vmin = sum(z_at_vmin) / len(z_at_vmin)
                avg_z_vmax = sum(z_at_vmax) / len(z_at_vmax)
                flip_v = 0.0 if avg_z_vmin > avg_z_vmax else 1.0
                u_span = max(u_max - u_min, 1e-4)
                v_span = max(v_max - v_min, 1e-4)
                unreal.log(
                    f"[CyberSkyRig] 探测 SM_OpenCylinder UV0 范围: "
                    f"U=[{u_min:.4f}..{u_max:.4f}] (span={u_span:.4f}), "
                    f"V=[{v_min:.4f} (avg Z={avg_z_vmin:.2f})..{v_max:.4f} (avg Z={avg_z_vmax:.2f})] (span={v_span:.4f}) -> FlipV={flip_v}"
                )
                return {
                    "u_min": u_min,
                    "u_span": u_span,
                    "v_min": v_min,
                    "v_span": v_span,
                    "flip_v": flip_v,
                }
    except Exception as exc:
        unreal.log_warning(f"[CyberSkyRig] StaticMeshDescription UV 探测回退: {exc}")

    fallback = {"u_min": 0.0, "u_span": 1.0, "v_min": 0.0, "v_span": 0.159155, "flip_v": 0.0}
    unreal.log_warning(f"[CyberSkyRig] 使用默认 SM_OpenCylinder UV 归一化参数: {fallback}")
    return fallback


def build_skyline_ring_material(sil_tex, uv_info):
    mat, full_path = _get_or_create_material(SKYRIG_PKG, "M_SkylineRing_Silhouette")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("use_translucency_vertex_fog", False)

    tc = mel.create_material_expression(
        mat, unreal.MaterialExpressionTextureCoordinate, -1850, 0
    )
    raw_u = _mask(mat, tc, True, False, False, -1650, -140)
    raw_v = _mask(mat, tc, False, True, False, -1650, 140)

    # 先将网格自带 UV 归一化到标准 [0, 1] 区间
    u_sub = _bin_op(
        mat,
        unreal.MaterialExpressionSubtract,
        raw_u,
        _const(mat, uv_info["u_min"], -1650, -260),
        -1460,
        -140,
    )
    u_norm = _bin_op(
        mat,
        unreal.MaterialExpressionDivide,
        u_sub,
        _const(mat, uv_info["u_span"], -1460, -260),
        -1280,
        -140,
    )

    # U = u_norm * HorizontalRepeats + YawOffset
    h_repeats = _scalar(mat, "HorizontalRepeats", 3.0, -1280, -320)
    yaw_off = _scalar(mat, "YawOffset", 0.0, -1040, -320)
    u_scaled = _bin_op(mat, unreal.MaterialExpressionMultiply, u_norm, h_repeats, -1040, -140)
    u_final = _bin_op(mat, unreal.MaterialExpressionAdd, u_scaled, yaw_off, -820, -180)

    v_sub_min = _bin_op(
        mat,
        unreal.MaterialExpressionSubtract,
        raw_v,
        _const(mat, uv_info["v_min"], -1650, 260),
        -1460,
        140,
    )
    v_div_span = _bin_op(
        mat,
        unreal.MaterialExpressionDivide,
        v_sub_min,
        _const(mat, uv_info["v_span"], -1460, 260),
        -1280,
        140,
    )
    v_norm = _saturate(mat, v_div_span, -1120, 140)

    # V_oriented = Lerp(v_norm, 1.0 - v_norm, FlipV) -> 0 恒为顶端天空，1 恒为底部城市地基
    one_minus_vn = _bin_op(
        mat,
        unreal.MaterialExpressionSubtract,
        _const(mat, 1.0, -1120, 280),
        v_norm,
        -980,
        240,
    )
    flip_v = _scalar(mat, "FlipV", uv_info["flip_v"], -980, 360)
    v_oriented = _lerp(mat, v_norm, one_minus_vn, flip_v, -820, 140)

    # V_final = Saturate((V_oriented - VerticalOffset) / Max(VerticalScale, 0.05))
    v_off = _scalar(mat, "VerticalOffset", 0.0, -880, 320)
    v_scale = _scalar(mat, "VerticalScale", 1.0, -880, 440)
    v_sub = _bin_op(mat, unreal.MaterialExpressionSubtract, v_oriented, v_off, -680, 140)
    v_scale_safe = _bin_op(
        mat,
        unreal.MaterialExpressionMax,
        v_scale,
        _const(mat, 0.05, -880, 560),
        -680,
        440,
    )
    v_div = _bin_op(mat, unreal.MaterialExpressionDivide, v_sub, v_scale_safe, -500, 180)
    v_final = _saturate(mat, v_div, -340, 180)

    uv_node = mel.create_material_expression(
        mat, unreal.MaterialExpressionAppendVector, -180, 20
    )
    _wire(u_final, "", uv_node, "A")
    _wire(v_final, "", uv_node, "B")

    tex_node = _tex_param(
        mat,
        "SkylineTex",
        sil_tex,
        unreal.MaterialSamplerType.SAMPLERTYPE_COLOR,
        20,
        0,
    )
    _wire_any(uv_node, "", tex_node, ("Coordinates", "UVs"))

    # 色彩与底部高度雾融色（让 1.5km 高剪影底部无缝融进 #1E354A 大气雾中）
    tint = _vector(mat, "SkylineTint", (0.82, 0.92, 1.05, 1.0), 20, -240)
    bright = _scalar(mat, "SkylineBrightness", 0.90, 20, -100)
    base_col = _bin_op(
        mat, unreal.MaterialExpressionMultiply, tex_node, tint, 240, -140, a_out="RGB", b_out="RGB"
    )
    base_lit = _bin_op(mat, unreal.MaterialExpressionMultiply, base_col, bright, 420, -140)

    mist_h = _scalar(mat, "BottomMistHeight", 0.22, -340, 420)
    mist_start = _bin_op(
        mat,
        unreal.MaterialExpressionSubtract,
        _const(mat, 1.0, -340, 340),
        mist_h,
        -160,
        400,
    )
    mist_ss = _smoothstep(
        mat,
        mist_start,
        _const(mat, 1.0, -160, 500),
        v_oriented,
        40,
        400,
    )
    mist_strength = _scalar(mat, "BottomMistStrength", 0.72, 40, 540)
    mist_weight = _bin_op(
        mat, unreal.MaterialExpressionMultiply, mist_ss, mist_strength, 240, 440
    )
    mist_col = _vector(mat, "BottomMistColor", (0.015, 0.038, 0.072, 1.0), 420, 260)

    final_emissive = _lerp(
        mat, base_lit, mist_col, mist_weight, 640, -60, b_out="RGB"
    )
    _wire_prop(final_emissive, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    # 透明通道 = Tex.A * OpacityScale * BottomAlphaFade
    alpha_fade_h = _scalar(mat, "BottomAlphaFade", 0.08, -340, 680)
    alpha_fade_safe = _bin_op(
        mat,
        unreal.MaterialExpressionMax,
        alpha_fade_h,
        _const(mat, 0.001, -340, 780),
        -160,
        700,
    )
    alpha_fade_start = _bin_op(
        mat,
        unreal.MaterialExpressionSubtract,
        _const(mat, 1.0, -160, 620),
        alpha_fade_safe,
        20,
        660,
    )
    bot_fade_ss = _smoothstep(
        mat,
        alpha_fade_start,
        _const(mat, 1.0, 20, 760),
        v_oriented,
        200,
        680,
    )
    bot_fade = _bin_op(
        mat,
        unreal.MaterialExpressionSubtract,
        _const(mat, 1.0, 200, 800),
        bot_fade_ss,
        360,
        700,
    )
    op_scale = _scalar(mat, "OpacityScale", 1.0, 240, 140)
    op1 = _bin_op(
        mat, unreal.MaterialExpressionMultiply, tex_node, op_scale, 420, 100, a_out="A"
    )
    op2 = _bin_op(mat, unreal.MaterialExpressionMultiply, op1, bot_fade, 580, 260)
    final_opacity = _saturate(mat, op2, 740, 260)
    _wire_prop(final_opacity, "", unreal.MaterialProperty.MP_OPACITY)

    mel.recompile_material(mat)
    _save_if_live(mat)
    unreal.log(f"[CyberSkyRig] 已编译并就绪剪影环母材质: {full_path}")
    return mat


def build_city_abyss_floor_material(aerial_tex):
    """
    2K 真实航拍夜景海港深渊底盘材质（无棋盘网格、无高度雾洗白）：
    WorldPosition.xy 居中映射 3.2km 航拍海港岛贴图，暗夜曝光压暗调色并叠加
    大尺度缓慢飘动低空雾斑，外缘平滑淡出进 4:1 全景海湾迷雾。
    """
    mat, full_path = _get_or_create_material(SKYRIG_PKG, "M_CityAbyssFloor")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", False)
    mat.set_editor_property("use_translucency_vertex_fog", False)

    wpos = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1850, 0)
    opos = mel.create_material_expression(mat, unreal.MaterialExpressionObjectPositionWS, -1850, 180)
    wpos_xy = _mask(mat, wpos, True, True, False, -1620, -40)
    opos_xy = _mask(mat, opos, True, True, False, -1620, 140)
    time_node = mel.create_material_expression(mat, unreal.MaterialExpressionTime, -1620, 520)

    # 1. 世界坐标居中 UV = (WorldPosXY - ObjectPosXY) / FloorTileSizeCm + (0.5, 0.5) + (OffsetU, OffsetV)
    delta_xy = _bin_op(mat, unreal.MaterialExpressionSubtract, wpos_xy, opos_xy, -1420, 0)
    tile_cm = _scalar(mat, "FloorTileSizeCm", 320000.0, -1420, -160, group="CityAbyss")
    uv_scaled = _bin_op(mat, unreal.MaterialExpressionDivide, delta_xy, tile_cm, -1220, -40)
    uv_centered = _bin_op(
        mat,
        unreal.MaterialExpressionAdd,
        uv_scaled,
        _const2(mat, 0.5, 0.5, -1220, -180),
        -1040,
        -60,
    )
    off_u = _scalar(mat, "FloorOffsetU", 0.0, -1220, -340, group="CityAbyss")
    off_v = _scalar(mat, "FloorOffsetV", 0.0, -1220, -260, group="CityAbyss")
    off_uv = mel.create_material_expression(mat, unreal.MaterialExpressionAppendVector, -1040, -280)
    _wire(off_u, "", off_uv, "A")
    _wire(off_v, "", off_uv, "B")
    floor_uv = _bin_op(mat, unreal.MaterialExpressionAdd, uv_centered, off_uv, -840, -120)

    # 2. 采样 2K 航拍夜景海港贴图 + 暗夜曝光校准
    tex_node = _tex_param(
        mat,
        "FloorTexture",
        aerial_tex,
        unreal.MaterialSamplerType.SAMPLERTYPE_COLOR,
        -620,
        -160,
        group="CityAbyss",
    )
    _wire_any(floor_uv, "", tex_node, ("Coordinates", "UVs"))

    tex_safe = _bin_op(
        mat,
        unreal.MaterialExpressionMax,
        tex_node,
        _const3(mat, 0.0001, 0.0001, 0.0001, -420, -280),
        -260,
        -160,
        a_out="RGB",
    )
    contrast = _scalar(mat, "FloorContrast", 1.28, -260, -20, group="CityAbyss")
    floor_pow = mel.create_material_expression(mat, unreal.MaterialExpressionPower, -80, -140)
    _wire(tex_safe, "", floor_pow, "Base")
    _wire_any(contrast, "", floor_pow, ("Exp", "Exponent"))

    bright = _scalar(mat, "FloorBrightness", 0.52, -80, 20, group="CityAbyss")
    tint = _vector(mat, "FloorTint", (0.72, 0.88, 1.08, 1.0), -80, -340, group="CityAbyss")
    c_lit = _bin_op(mat, unreal.MaterialExpressionMultiply, floor_pow, bright, 120, -120)
    aerial_col = _bin_op(mat, unreal.MaterialExpressionMultiply, c_lit, tint, 320, -160, b_out="RGB")

    # 3. 大尺度缓慢飘动低空雾斑（打散远景平坦感，融入冷蓝夜雾）
    fog_scale = _scalar(mat, "FogPatchScaleCm", 55000.0, -1620, 360, group="CityAbyss")
    fog_speed = _scalar(mat, "FogDriftSpeed", 0.012, -1620, 620, group="CityAbyss")
    w_div = _bin_op(mat, unreal.MaterialExpressionDivide, wpos, fog_scale, -1380, 320)

    ft = _bin_op(mat, unreal.MaterialExpressionMultiply, time_node, fog_speed, -1380, 560)
    ft_y = _bin_op(
        mat, unreal.MaterialExpressionMultiply, ft, _const(mat, 0.4, -1380, 680), -1180, 620
    )
    f_xy = mel.create_material_expression(mat, unreal.MaterialExpressionAppendVector, -1000, 560)
    _wire(ft, "", f_xy, "A")
    _wire(ft_y, "", f_xy, "B")
    f_xyz = mel.create_material_expression(mat, unreal.MaterialExpressionAppendVector, -820, 560)
    _wire(f_xy, "", f_xyz, "A")
    _wire(_const(mat, 0.0, -1000, 680), "", f_xyz, "B")

    fog_pos = _bin_op(mat, unreal.MaterialExpressionAdd, w_div, f_xyz, -640, 400)
    fog_noise = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -440, 400)
    fog_noise.set_editor_property("noise_function", unreal.NoiseFunction.NOISEFUNCTION_VALUE_ALU)
    fog_noise.set_editor_property("scale", 1.0)
    fog_noise.set_editor_property("levels", 3)
    fog_noise.set_editor_property("output_min", 0.0)
    fog_noise.set_editor_property("output_max", 1.0)
    _wire(fog_pos, "", fog_noise, "World Position")

    fog_ss = _smoothstep(
        mat, _const(mat, 0.32, -440, 560), _const(mat, 0.82, -440, 640), fog_noise, -240, 420
    )
    fog_strength = _scalar(mat, "FogPatchStrength", 0.42, -240, 580, group="CityAbyss")
    fog_patch = _bin_op(mat, unreal.MaterialExpressionMultiply, fog_ss, fog_strength, -40, 440)

    # 4. 径向深渊浓雾与平滑外缘淡出
    d_xy = mel.create_material_expression(mat, unreal.MaterialExpressionDistance, -1220, 140)
    _wire(wpos_xy, "", d_xy, "A")
    _wire(opos_xy, "", d_xy, "B")

    fade_start = _scalar(mat, "FadeStartRadiusCm", 55000.0, -1220, 740, group="CityAbyss")
    fade_end = _scalar(mat, "FadeEndRadiusCm", 175000.0, -1220, 860, group="CityAbyss")
    radial_haze = _smoothstep(mat, fade_start, fade_end, d_xy, -840, 780)

    haze_sum = _bin_op(mat, unreal.MaterialExpressionAdd, fog_patch, radial_haze, 160, 520)
    base_haze = _scalar(mat, "BaseDepthHaze", 0.22, 0, 740, group="CityAbyss")
    one_minus_bh = _bin_op(
        mat, unreal.MaterialExpressionSubtract, _const(mat, 1.0, 0, 860), base_haze, 180, 760
    )
    haze_scaled = _bin_op(mat, unreal.MaterialExpressionMultiply, haze_sum, one_minus_bh, 360, 580)
    total_haze = _saturate(
        mat, _bin_op(mat, unreal.MaterialExpressionAdd, base_haze, haze_scaled, 520, 640), 680, 640
    )

    abyss_fog_col = _vector(mat, "AbyssFogColor", (0.010, 0.025, 0.046, 1.0), 520, 140, group="CityAbyss")
    final_emissive = _lerp(
        mat, aerial_col, abyss_fog_col, total_haze, 860, 120, b_out="RGB"
    )
    _wire_prop(final_emissive, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    edge_ss = _smoothstep(
        mat, _const(mat, 155000.0, -840, 960), _const(mat, 205000.0, -840, 1060), d_xy, -620, 960
    )
    edge_opacity = _bin_op(
        mat, unreal.MaterialExpressionSubtract, _const(mat, 1.0, -620, 1080), edge_ss, -420, 960
    )
    _wire_prop(edge_opacity, "", unreal.MaterialProperty.MP_OPACITY)

    mel.recompile_material(mat)
    _save_if_live(mat)
    unreal.log(f"[CyberSkyRig] 已编译并就绪 2K 航拍海港深渊底盘母材质: {full_path}")
    return mat


def _find_or_create_bp(pkg_path, bp_name):
    full_path = f"{pkg_path}/{bp_name}"
    if eal.does_asset_exist(full_path):
        bp = eal.load_asset(full_path)
    else:
        eal.make_directory(pkg_path)
        factory = unreal.BlueprintFactory()
        factory.set_editor_property("parent_class", unreal.Actor)
        bp = asset_tools.create_asset(bp_name, pkg_path, unreal.Blueprint, factory)
    if not bp:
        raise RuntimeError(f"无法创建或加载蓝图: {full_path}")
    return bp


def _get_subobj_assoc(data):
    fn = getattr(
        unreal.SubobjectDataBlueprintFunctionLibrary,
        "get_associated_object",
        unreal.SubobjectDataBlueprintFunctionLibrary.get_object,
    )
    return fn(data)


def _get_bp_subobject_map(bp):
    handles = sds.k2_gather_subobject_data_for_blueprint(bp)
    root_handle = handles[0] if handles else None
    found = {}
    for h in handles:
        data = sds.k2_find_subobject_data_from_handle(h)
        obj = _get_subobj_assoc(data)
        if obj:
            found[obj.get_name()] = (h, obj)
            if "DefaultSceneRoot" in obj.get_name():
                root_handle = h
    return root_handle, found


def _find_comp_in_map(found_map, prefix):
    for name, (h, obj) in found_map.items():
        if name == prefix or name.startswith(prefix + "_GEN_VARIABLE"):
            return h, obj
    return None, None


def _ensure_static_mesh_subobject(bp, root_handle, comp_name):
    _, found_map = _get_bp_subobject_map(bp)
    _, existing = _find_comp_in_map(found_map, comp_name)
    if existing:
        return existing

    params = unreal.AddNewSubobjectParams()
    params.set_editor_property("parent_handle", root_handle)
    params.set_editor_property("new_class", unreal.StaticMeshComponent)
    params.set_editor_property("blueprint_context", bp)
    new_handle, fail_reason = sds.add_new_subobject(params)
    if not new_handle or not unreal.SubobjectDataBlueprintFunctionLibrary.is_handle_valid(
        new_handle
    ):
        raise RuntimeError(f"添加组件 {comp_name} 失败: {fail_reason}")

    sds.rename_subobject(new_handle, unreal.Text(comp_name))
    _, found_map = _get_bp_subobject_map(bp)
    _, created = _find_comp_in_map(found_map, comp_name)
    if not created:
        data = sds.k2_find_subobject_data_from_handle(new_handle)
        created = _get_subobj_assoc(data)
    return created


def _load_sky_dome_mesh():
    for path in SKY_SPHERE_CANDIDATES:
        if eal.does_asset_exist(path):
            mesh = eal.load_asset(path)
            if mesh:
                return mesh, path
    raise RuntimeError(f"无法加载天空球基础网格，已尝试: {SKY_SPHERE_CANDIDATES}")


def build_cyber_sky_rig_bp(mi_dome, mi_ring, mi_floor):
    sky_mesh, sky_mesh_path = _load_sky_dome_mesh()
    cyl_mesh = eal.load_asset(OPEN_CYLINDER_PATH)
    if not cyl_mesh:
        raise RuntimeError(f"无法加载开放圆柱网格: {OPEN_CYLINDER_PATH}")
    plane_mesh = eal.load_asset(PLANE_MESH_PATH)
    if not plane_mesh:
        raise RuntimeError(f"无法加载平面网格: {PLANE_MESH_PATH}")

    dome_bbox = sky_mesh.get_bounding_box()
    dome_ext = (dome_bbox.max - dome_bbox.min) * 0.5
    dome_raw_r = max(float(dome_ext.x), float(dome_ext.y), float(dome_ext.z))
    dome_scale = TARGET_DOME_RADIUS_CM / max(dome_raw_r, 1.0)

    cyl_bbox = cyl_mesh.get_bounding_box()
    cyl_ext = (cyl_bbox.max - cyl_bbox.min) * 0.5
    cyl_center = (cyl_bbox.max + cyl_bbox.min) * 0.5
    cyl_raw_r = max(float(cyl_ext.x), float(cyl_ext.y))
    cyl_raw_h = max(float(cyl_bbox.max.z - cyl_bbox.min.z), 1.0)
    ring_scale_xy = TARGET_RING_RADIUS_CM / max(cyl_raw_r, 1.0)
    ring_scale_z = TARGET_RING_HEIGHT_CM / cyl_raw_h
    ring_rel_z = TARGET_RING_Z_OFFSET_CM - float(cyl_center.z) * ring_scale_z

    plane_bbox = plane_mesh.get_bounding_box()
    plane_raw_w = max(float(plane_bbox.max.x - plane_bbox.min.x), float(plane_bbox.max.y - plane_bbox.min.y), 1.0)
    floor_scale_xy = TARGET_FLOOR_SIZE_CM / plane_raw_w

    unreal.log(
        f"[CyberSkyRig] 几何尺寸校准: SkyDome={sky_mesh_path} (rawR={dome_raw_r:.2f} -> scale={dome_scale:.2f}, 直径={2*TARGET_DOME_RADIUS_CM:.0f}cm) | "
        f"SkylineRing={OPEN_CYLINDER_PATH} (scaleXY={ring_scale_xy:.2f}, scaleZ={ring_scale_z:.2f}, Z={ring_rel_z:.1f}cm) | "
        f"CityAbyssFloor={PLANE_MESH_PATH} (rawW={plane_raw_w:.1f} -> scaleXY={floor_scale_xy:.1f}, Z={TARGET_FLOOR_Z_CM:.1f}cm)"
    )

    bp = _find_or_create_bp(BP_PKG, BP_NAME)
    root_handle, _ = _get_bp_subobject_map(bp)

    dome_comp = _ensure_static_mesh_subobject(bp, root_handle, "SkyDomeMesh")
    dome_comp.set_static_mesh(sky_mesh)
    dome_comp.set_material(0, mi_dome)
    dome_comp.set_editor_property("relative_location", unreal.Vector(0.0, 0.0, 0.0))
    dome_comp.set_editor_property("relative_rotation", unreal.Rotator(0.0, 0.0, 0.0))
    dome_comp.set_editor_property(
        "relative_scale3d", unreal.Vector(dome_scale, dome_scale, dome_scale)
    )
    dome_comp.set_collision_profile_name("NoCollision")
    dome_comp.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    dome_comp.set_editor_property("cast_shadow", False)
    dome_comp.set_editor_property("generate_overlap_events", False)
    dome_comp.set_editor_property("bounds_scale", 2.0)

    ring_comp = _ensure_static_mesh_subobject(bp, root_handle, "SkylineRingMesh")
    ring_comp.set_static_mesh(cyl_mesh)
    ring_comp.set_material(0, mi_ring)
    ring_comp.set_editor_property(
        "relative_location", unreal.Vector(0.0, 0.0, ring_rel_z)
    )
    ring_comp.set_editor_property("relative_rotation", unreal.Rotator(0.0, 0.0, 0.0))
    ring_comp.set_editor_property(
        "relative_scale3d", unreal.Vector(ring_scale_xy, ring_scale_xy, ring_scale_z)
    )
    ring_comp.set_collision_profile_name("NoCollision")
    ring_comp.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    ring_comp.set_editor_property("cast_shadow", False)
    ring_comp.set_editor_property("generate_overlap_events", False)
    ring_comp.set_editor_property("bounds_scale", 2.0)
    ring_comp.set_editor_property("translucency_sort_priority", -100)

    floor_comp = _ensure_static_mesh_subobject(bp, root_handle, "CityAbyssFloorMesh")
    floor_comp.set_static_mesh(plane_mesh)
    floor_comp.set_material(0, mi_floor)
    floor_comp.set_editor_property(
        "relative_location", unreal.Vector(0.0, 0.0, TARGET_FLOOR_Z_CM)
    )
    floor_comp.set_editor_property("relative_rotation", unreal.Rotator(0.0, 0.0, 0.0))
    floor_comp.set_editor_property(
        "relative_scale3d", unreal.Vector(floor_scale_xy, floor_scale_xy, 1.0)
    )
    floor_comp.set_collision_profile_name("NoCollision")
    floor_comp.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    floor_comp.set_editor_property("cast_shadow", False)
    floor_comp.set_editor_property("generate_overlap_events", False)
    floor_comp.set_editor_property("bounds_scale", 2.0)
    floor_comp.set_editor_property("translucency_sort_priority", -90)

    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    _save_if_live(bp)
    unreal.log(f"[CyberSkyRig] 已编译并就绪 3 层复合蓝图: {BP_PATH}")
    return bp


def _resolve_target_world():
    level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    unreal_editor_sub = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    world = unreal_editor_sub.get_editor_world()
    if DRY_RUN and (not world or world.get_name() == "Untitled"):
        if eal.does_asset_exist(DRY_RUN_MAP):
            level_sub.load_level(DRY_RUN_MAP)
            world = unreal_editor_sub.get_editor_world()
    if not world:
        raise RuntimeError("未检测到当前打开的关卡！")
    return world


def _cleanup_previous_sky_rig(actor_sub):
    removed = 0
    for act in list(actor_sub.get_all_level_actors()):
        if not act:
            continue
        label = act.get_actor_label()
        folder = str(act.get_folder_path())
        if (
            act.actor_has_tag(ENV_SKY_TAG)
            or folder == ENV_SKY_FOLDER
            or label.startswith("EnvSky_")
        ):
            actor_sub.destroy_actor(act)
            removed += 1
    if removed > 0:
        unreal.log(f"[CyberSkyRig] 已清理旧的 EnvSky_ Actor: {removed} 个")


def _configure_level_height_fog_and_notices(actor_sub):
    for act in actor_sub.get_all_level_actors():
        if not act:
            continue
        if isinstance(act, unreal.ExponentialHeightFog):
            fc = act.get_component_by_class(unreal.ExponentialHeightFogComponent)
            if fc:
                old_cutoff = float(fc.get_editor_property("fog_cutoff_distance"))
                if old_cutoff == 0.0 or old_cutoff > 280000.0:
                    fc.set_editor_property("fog_cutoff_distance", HEIGHT_FOG_CUTOFF_CM)
                    unreal.log(
                        f"[CyberSkyRig] 更新 {act.get_actor_label()} FogCutoffDistance: "
                        f"{old_cutoff:.1f} -> {HEIGHT_FOG_CUTOFF_CM:.1f} cm（保留战斗区体积雾，不洗白 3.5km 天空球）"
                    )
        elif isinstance(act, unreal.SkyLight):
            sc = act.get_component_by_class(unreal.SkyLightComponent)
            if sc:
                sc.recapture_sky()
                unreal.log(f"[CyberSkyRig] 已触发 SkyLight 重捕获: {act.get_actor_label()}")
        else:
            cls_name = act.get_class().get_name()
            if "SkyAtmosphere" in cls_name or "BP_Sky_Sphere" in cls_name:
                unreal.log(
                    f"[CyberSkyRig] 提示: 关卡内存在旧天空组件 '{act.get_actor_label()}' ({cls_name})，"
                    f"若发现颜色叠加冲突可按需隐藏或删除。"
                )


def deploy_to_current_level(bp):
    world = _resolve_target_world()
    actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    gen_cls = bp.generated_class()

    with unreal.ScopedEditorTransaction("Deploy Cyber Sky Rig"):
        _cleanup_previous_sky_rig(actor_sub)
        rig_actor = actor_sub.spawn_actor_from_class(
            gen_cls,
            unreal.Vector(0.0, 0.0, 0.0),
            unreal.Rotator(roll=0.0, pitch=0.0, yaw=0.0),
        )
        rig_actor.set_actor_label("EnvSky_CyberSkyRig")
        rig_actor.set_folder_path(ENV_SKY_FOLDER)
        tags = list(rig_actor.tags)
        if ENV_SKY_TAG not in tags:
            tags.append(ENV_SKY_TAG)
            rig_actor.tags = tags

        _configure_level_height_fog_and_notices(actor_sub)

    # 验证生成后组件的世界包围盒
    for comp in rig_actor.get_components_by_class(unreal.StaticMeshComponent):
        ws_origin, ws_extent, ws_radius = unreal.SystemLibrary.get_component_bounds(comp)
        unreal.log(
            f"[CyberSkyRig] 实例组件 {comp.get_name()} 世界包围盒中心={ws_origin}, 半径={ws_extent}, 球半径={ws_radius:.0f}"
        )

    mode_str = "DRY_RUN（未写盘）" if DRY_RUN else "LIVE_EDITOR（请 Ctrl+S 保存关卡）"
    unreal.log(
        f"[CyberSkyRig] 已部署 BP_CyberSkyRig 至 '{world.get_name()}' ({mode_str})！"
    )


def run():
    unreal.log(f"[CyberSkyRig] 启动构建流程... DRY_RUN={DRY_RUN}")
    textures = import_processed_textures()

    m_dome = build_skydome_material(textures["T_SkyDome_StormNight_4K"])
    mi_dome = _ensure_mi(
        SKYRIG_PKG,
        "MI_SkyDome_StormNight",
        m_dome,
        scalars={
            "YawOffset": 0.0,
            "VerticalScale": 0.86,
            "HorizonOffset": 0.14,
            "SkyBrightness": 1.25,
            "SkyContrast": 1.06,
            "HorizonGlowBoost": 1.35,
            "CloudDomeCurvature": 0.28,
            "CloudWindSpeed": 0.045,
            "CloudLayer1Scale": 1.35,
            "CloudLayer2Scale": 2.90,
            "ZenithBlendStart": 0.28,
            "ZenithBlendEnd": 0.66,
            "MidCloudModStrength": 0.42,
            "LowerAbyssFadeStrength": 1.0,
        },
        vectors={
            "SkyTint": (1.0, 1.0, 1.0, 1.0),
            "ZenithDarkColor": (0.010, 0.022, 0.042, 1.0),
            "ZenithLightColor": (0.048, 0.140, 0.225, 1.0),
            "NadirMistColor": (0.010, 0.022, 0.040, 1.0),
        },
        textures={"SkyTexture": textures["T_SkyDome_StormNight_4K"]},
    )

    cyl_mesh = eal.load_asset(OPEN_CYLINDER_PATH)
    if not cyl_mesh:
        raise RuntimeError(f"无法加载开放圆柱网格: {OPEN_CYLINDER_PATH}")
    uv_info = probe_open_cylinder_uv(cyl_mesh)

    m_ring = build_skyline_ring_material(textures["T_SkylineRing_Pano360"], uv_info)
    mi_pano360 = _ensure_mi(
        SKYRIG_PKG,
        "MI_SkylineRing_Pano360",
        m_ring,
        scalars={
            "HorizontalRepeats": 1.0,
            "YawOffset": 0.0,
            "FlipV": uv_info["flip_v"],
            "VerticalScale": 1.0,
            "VerticalOffset": 0.0,
            "SkylineBrightness": 1.20,
            "OpacityScale": 1.0,
            "BottomMistHeight": 0.22,
            "BottomMistStrength": 0.42,
            "BottomAlphaFade": 0.04,
        },
        vectors={
            "SkylineTint": (0.96, 1.00, 1.06, 1.0),
            "BottomMistColor": (0.010, 0.025, 0.046, 1.0),
        },
        textures={"SkylineTex": textures["T_SkylineRing_Pano360"]},
    )
    _ensure_mi(
        SKYRIG_PKG,
        "MI_SkylineRing_NightCity",
        m_ring,
        scalars={
            "HorizontalRepeats": 3.0,
            "YawOffset": 0.0,
            "FlipV": uv_info["flip_v"],
            "VerticalScale": 1.0,
            "VerticalOffset": 0.0,
            "SkylineBrightness": 1.15,
            "OpacityScale": 1.0,
            "BottomMistHeight": 0.24,
            "BottomMistStrength": 0.45,
            "BottomAlphaFade": 0.04,
        },
        vectors={
            "SkylineTint": (0.95, 1.0, 1.06, 1.0),
            "BottomMistColor": (0.014, 0.032, 0.056, 1.0),
        },
        textures={"SkylineTex": textures["T_SkylineRing_NightCity"]},
    )
    _ensure_mi(
        SKYRIG_PKG,
        "MI_SkylineRing_Silhouette",
        m_ring,
        scalars={
            "HorizontalRepeats": 3.0,
            "YawOffset": 0.0,
            "FlipV": uv_info["flip_v"],
            "VerticalScale": 1.0,
            "VerticalOffset": 0.0,
            "SkylineBrightness": 0.90,
            "OpacityScale": 1.0,
            "BottomMistHeight": 0.22,
            "BottomMistStrength": 0.72,
            "BottomAlphaFade": 0.08,
        },
        vectors={
            "SkylineTint": (0.82, 0.92, 1.05, 1.0),
            "BottomMistColor": (0.015, 0.038, 0.072, 1.0),
        },
        textures={"SkylineTex": textures["T_SkylineRing_Silhouette"]},
    )
    _ensure_mi(
        SKYRIG_PKG,
        "MI_SkylineRing_RainyCity",
        m_ring,
        scalars={
            "HorizontalRepeats": 3.0,
            "YawOffset": 0.0,
            "FlipV": uv_info["flip_v"],
            "VerticalScale": 1.0,
            "VerticalOffset": 0.0,
            "SkylineBrightness": 1.05,
            "OpacityScale": 1.0,
            "BottomMistHeight": 0.25,
            "BottomMistStrength": 0.65,
            "BottomAlphaFade": 0.10,
        },
        vectors={
            "SkylineTint": (0.82, 0.92, 1.05, 1.0),
            "BottomMistColor": (0.015, 0.038, 0.072, 1.0),
        },
        textures={"SkylineTex": textures["T_SkylineRing_RainyCity"]},
    )

    m_floor = build_city_abyss_floor_material(textures["T_CityAbyssFloor_Aerial_2K"])
    mi_floor = _ensure_mi(
        SKYRIG_PKG,
        "MI_CityAbyssFloor",
        m_floor,
        scalars={
            "FloorTileSizeCm": 320000.0,
            "FloorOffsetU": 0.0,
            "FloorOffsetV": 0.0,
            "FloorContrast": 1.28,
            "FloorBrightness": 0.52,
            "FogPatchScaleCm": 55000.0,
            "FogDriftSpeed": 0.012,
            "FogPatchStrength": 0.42,
            "FadeStartRadiusCm": 55000.0,
            "FadeEndRadiusCm": 175000.0,
            "BaseDepthHaze": 0.22,
        },
        vectors={
            "FloorTint": (0.72, 0.88, 1.08, 1.0),
            "AbyssFogColor": (0.010, 0.025, 0.046, 1.0),
        },
        textures={"FloorTexture": textures["T_CityAbyssFloor_Aerial_2K"]},
    )

    bp = build_cyber_sky_rig_bp(mi_dome, mi_pano360, mi_floor)
    deploy_to_current_level(bp)


if __name__ == "__main__":
    run()
elif __name__ == "builtins" or "unreal" in globals():
    # 兼容 UE5 Output Log exec(open(...).read()) 方式执行
    run()
