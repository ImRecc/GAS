"""
UE 5.8 整体式战术模块化预制件 + 三平面世界坐标 PBR 材质构建脚本 (build_tactical_prefabs.py)

生成资产：
1. /Game/bps/levelMap/Prefabs/Materials/
   - M_Prefab_WorldAligned_Master (Zero-stretch World-Aligned Triplanar PBR Master)
   - MI_Prefab_CyberConcrete_WA   (湿冷赛博混凝土墙体/立柱)
   - MI_Prefab_CyberCrate_WA      (工业战备箱/掩体材质)
   - MI_Prefab_CyberMetal_WA      (深铁枪灰钢构/斜坡/支架)
2. /Game/bps/levelMap/Prefabs/
   - BP_Mod_SkylightRoom   (天井小黑屋：可进+头顶破洞+内角垫脚箱)
   - BP_Mod_CollapsedRuin  (破败塌房：斜塌楼板天然上高+断壁)
   - BP_Mod_AntiCampSpire  (防挂机信号尖塔：底部280cm架空不卡怪+52°防站斜顶)
   - BP_Mod_CantileverPad  (外悬停机坪高台：H标志+衔接缓坡+悬挑钢构)
   - BP_Mod_LCover90       (90° L型双面转角掩体)
   - BP_Mod_Crate_Step40   (直接踩踏矮箱 40cm，适配 MaxStepHeight=45cm 零减速迈上)
   - BP_Mod_Crate_Vault110 (标准单跳/GA_vault 翻越箱 110cm)
   - BP_Mod_CrateCluster   (巷战战术箱堆：内置 6 种经典阵型一键切换)
"""

import unreal

PREFAB_PKG = "/Game/bps/levelMap/Prefabs"
MAT_PKG = f"{PREFAB_PKG}/Materials"

mel = unreal.MaterialEditingLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()


def _wire(src, src_out, dst, dst_in):
    if not mel.connect_material_expressions(src, src_out, dst, dst_in):
        raise RuntimeError(f"材质连线失败: {type(src).__name__}.{src_out!r} -> {type(dst).__name__}.{dst_in!r}")


def _enum(enum_cls, target_name: str):
    key = target_name.replace("_", "").lower()
    for attr in dir(enum_cls):
        if attr.startswith("_"):
            continue
        if attr.replace("_", "").lower() == key:
            return getattr(enum_cls, attr)
    raise AttributeError(f"{enum_cls.__name__} 中未找到枚举项: {target_name}")


def _wire_uv(uv_node, tex_node):
    for pin_name in ("UVs", "Coordinates"):
        if mel.connect_material_expressions(uv_node, "", tex_node, pin_name):
            return
    raise RuntimeError(f"TextureSample UV 连线失败: {tex_node}")


def _wire_prop(src, src_out, prop):
    if not mel.connect_material_property(src, src_out, prop):
        raise RuntimeError(f"材质主节点连线失败: {type(src).__name__}.{src_out!r} -> {prop}")


def _scalar(mat, name, val, x, y):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, x, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", float(val))
    return e


def _vector(mat, name, rgba, x, y):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, x, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", unreal.LinearColor(*rgba))
    return e


def _const(mat, val, x, y):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, x, y)
    e.set_editor_property("r", float(val))
    return e


def _mask(mat, src, r, g, b, x, y):
    m = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, x, y)
    m.set_editor_property("r", bool(r))
    m.set_editor_property("g", bool(g))
    m.set_editor_property("b", bool(b))
    m.set_editor_property("a", False)
    _wire(src, "", m, "")
    return m


def _tex_param(mat, name, tex_path, sampler_type, x, y):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, x, y)
    e.set_editor_property("parameter_name", name)
    tex = unreal.load_asset(tex_path)
    if tex:
        e.set_editor_property("texture", tex)
    if sampler_type is not None:
        e.set_editor_property("sampler_type", sampler_type)
    return e


def build_world_aligned_master():
    full_path = f"{MAT_PKG}/M_Prefab_WorldAligned_Master"
    if unreal.EditorAssetLibrary.does_asset_exist(full_path):
        mat = unreal.EditorAssetLibrary.load_asset(full_path)
        mel.delete_all_material_expressions(mat)
    else:
        mat = asset_tools.create_asset(
            "M_Prefab_WorldAligned_Master",
            MAT_PKG,
            unreal.Material,
            unreal.MaterialFactoryNew(),
        )

    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property("two_sided", False)

    # 1. 三平面世界坐标 UV 选择器：WorldPos / TileSizeCm + 按 VertexNormalWS 主轴选取 XY / XZ / YZ
    wpos = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1450, -180)
    tile_cm = _scalar(mat, "TileSizeCm", 240.0, -1450, -20)
    div_uv = mel.create_material_expression(mat, unreal.MaterialExpressionDivide, -1220, -140)
    _wire(wpos, "", div_uv, "A")
    _wire(tile_cm, "", div_uv, "B")

    uv_xy = _mask(mat, div_uv, True, True, False, -1000, -260)
    uv_xz = _mask(mat, div_uv, True, False, True, -1000, -140)
    uv_yz = _mask(mat, div_uv, False, True, True, -1000, -20)

    nws = mel.create_material_expression(mat, unreal.MaterialExpressionVertexNormalWS, -1450, 200)
    nabs = mel.create_material_expression(mat, unreal.MaterialExpressionAbs, -1240, 200)
    _wire(nws, "", nabs, "")
    nx = _mask(mat, nabs, True, False, False, -1040, 140)
    nz = _mask(mat, nabs, False, False, True, -1040, 260)

    def _sharp_mask(val_node, y_pos):
        sub_half = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -900, y_pos)
        _wire(val_node, "", sub_half, "A")
        _wire(_const(mat, 0.5, -1040, y_pos + 60), "", sub_half, "B")
        mul_gain = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -760, y_pos)
        _wire(sub_half, "", mul_gain, "A")
        _wire(_const(mat, 100.0, -900, y_pos + 70), "", mul_gain, "B")
        sat = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -620, y_pos)
        _wire(mul_gain, "", sat, "")
        return sat

    alpha_x = _sharp_mask(nx, 140)
    alpha_z = _sharp_mask(nz, 290)

    # 墙面插值：|Nx| > 0.5 用 YZ，否则用 XZ
    lerp_wall = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -460, 20)
    _wire(uv_xz, "", lerp_wall, "A")
    _wire(uv_yz, "", lerp_wall, "B")
    _wire(alpha_x, "", lerp_wall, "Alpha")

    # 顶底面插值：|Nz| > 0.5 用 XY，否则用 WallUV
    lerp_tri = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -320, -100)
    _wire(lerp_wall, "", lerp_tri, "A")
    _wire(uv_xy, "", lerp_tri, "B")
    _wire(alpha_z, "", lerp_tri, "Alpha")

    # 2. 采样 Asphalt031 PBR 三贴图（受世界坐标驱动，缩放建筑完全不拉丝）
    diff_tex = _tex_param(
        mat,
        "AlbedoTex",
        "/Game/customMaterials/Textures/Asphalt031/T_Asphalt031_Diff",
        unreal.MaterialSamplerType.SAMPLERTYPE_COLOR,
        -120,
        -260,
    )
    _wire_uv(lerp_tri, diff_tex)

    rough_tex = _tex_param(
        mat,
        "RoughTex",
        "/Game/customMaterials/Textures/Asphalt031/T_Asphalt031_Rough",
        unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE,
        -120,
        20,
    )
    _wire_uv(lerp_tri, rough_tex)

    norm_tex = _tex_param(
        mat,
        "NormalTex",
        "/Game/customMaterials/Textures/Asphalt031/T_Asphalt031_Nor",
        unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL,
        -120,
        280,
    )
    _wire_uv(lerp_tri, norm_tex)

    # 3. 调色与潮湿金属参数
    tint = _vector(mat, "BaseTint", (0.28, 0.31, 0.36, 1.0), -320, -420)
    mul_col = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -40, -280)
    _wire(diff_tex, "RGB", mul_col, "A")
    _wire(tint, "RGB", mul_col, "B")

    metallic = _scalar(mat, "Metallic", 0.08, -80, -80)

    rough_mult = _scalar(mat, "RoughnessMult", 0.72, -320, 170)
    mul_rough = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -80, 40)
    _wire(rough_tex, "R", mul_rough, "A")
    _wire(rough_mult, "", mul_rough, "B")
    sat_rough = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, 100, 40)
    _wire(mul_rough, "", sat_rough, "")

    spec = _scalar(mat, "WetSpecularity", 0.62, -80, 160)

    _wire_prop(mul_col, "", unreal.MaterialProperty.MP_BASE_COLOR)
    _wire_prop(metallic, "", unreal.MaterialProperty.MP_METALLIC)
    _wire_prop(spec, "", unreal.MaterialProperty.MP_SPECULAR)
    _wire_prop(sat_rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    _wire_prop(norm_tex, "RGB", unreal.MaterialProperty.MP_NORMAL)

    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
    unreal.log(f"[Prefabs] 已编译并保存世界坐标三平面母材质: {full_path}")
    return mat


def _ensure_mi(name, parent_mat, scalars, vectors):
    full_path = f"{MAT_PKG}/{name}"
    if unreal.EditorAssetLibrary.does_asset_exist(full_path):
        mi = unreal.EditorAssetLibrary.load_asset(full_path)
    else:
        mi = asset_tools.create_asset(
            name,
            MAT_PKG,
            unreal.MaterialInstanceConstant,
            unreal.MaterialInstanceConstantFactoryNew(),
        )
    mel.set_material_instance_parent(mi, parent_mat)
    for k, v in scalars.items():
        mel.set_material_instance_scalar_parameter_value(mi, k, float(v))
    for k, v in vectors.items():
        mel.set_material_instance_vector_parameter_value(mi, k, unreal.LinearColor(*v))
    mel.update_material_instance(mi)
    unreal.EditorAssetLibrary.save_loaded_asset(mi, only_if_is_dirty=False)
    unreal.log(f"[Prefabs] 已更新材质实例: {full_path}")
    return mi


def _ensure_prefab_bp(bp_name, prefab_type, size_xyz, **extra_props):
    full_path = f"{PREFAB_PKG}/{bp_name}"
    if unreal.EditorAssetLibrary.does_asset_exist(full_path):
        bp = unreal.EditorAssetLibrary.load_asset(full_path)
    else:
        factory = unreal.BlueprintFactory()
        factory.set_editor_property("parent_class", unreal.TacticalPrefabBase)
        bp = asset_tools.create_asset(bp_name, PREFAB_PKG, unreal.Blueprint, factory)
        if not bp:
            raise RuntimeError(f"无法创建预制件蓝图: {full_path}")

    cdo = unreal.get_default_object(bp.generated_class())
    cdo.set_editor_property("prefab_type", prefab_type)
    cdo.set_editor_property("prefab_size_cm", unreal.Vector(*size_xyz))
    cdo.set_editor_property("size_corner_handle", unreal.Vector(size_xyz[0] * 0.5, size_xyz[1] * 0.5, size_xyz[2]))
    for k, v in extra_props.items():
        cdo.set_editor_property(k, v)

    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    unreal.EditorAssetLibrary.save_loaded_asset(bp, only_if_is_dirty=False)
    unreal.log(f"[Prefabs] 已创建并保存蓝图预制件: {full_path}")
    return bp


def run():
    master = build_world_aligned_master()

    _ensure_mi(
        "MI_Prefab_CyberConcrete_WA",
        master,
        {"TileSizeCm": 280.0, "Metallic": 0.05, "RoughnessMult": 0.72, "WetSpecularity": 0.60},
        {"BaseTint": (0.28, 0.31, 0.36, 1.0)},
    )
    _ensure_mi(
        "MI_Prefab_CyberCrate_WA",
        master,
        {"TileSizeCm": 140.0, "Metallic": 0.25, "RoughnessMult": 0.62, "WetSpecularity": 0.65},
        {"BaseTint": (0.34, 0.30, 0.20, 1.0)},
    )
    _ensure_mi(
        "MI_Prefab_CyberMetal_WA",
        master,
        {"TileSizeCm": 180.0, "Metallic": 0.78, "RoughnessMult": 0.42, "WetSpecularity": 0.78},
        {"BaseTint": (0.16, 0.19, 0.24, 1.0)},
    )

    T = unreal.TacticalPrefabType
    F = unreal.CrateFormation

    _ensure_prefab_bp(
        "BP_Mod_SkylightRoom",
        _enum(T, "SkylightRoom"),
        (650.0, 650.0, 290.0),
        door_layout=_enum(unreal.PrefabDoorLayout, "CornerTwoDoors"),
        enable_roof_skylight=True,
        enable_slide_vent=True,
        include_interior_step_crate=True,
    )
    _ensure_prefab_bp(
        "BP_Mod_CollapsedRuin",
        _enum(T, "CollapsedRuin"),
        (800.0, 700.0, 300.0),
    )
    _ensure_prefab_bp(
        "BP_Mod_AntiCampSpire",
        _enum(T, "AntiCampSpire"),
        (420.0, 420.0, 660.0),
    )
    _ensure_prefab_bp(
        "BP_Mod_CantileverPad",
        _enum(T, "CantileverPad"),
        (1100.0, 900.0, 210.0),
        stair_side=_enum(unreal.PrefabSide, "FrontNegX"),
        add_corner_cover_on_pad=True,
    )
    _ensure_prefab_bp(
        "BP_Mod_LCover90",
        _enum(T, "LCover90"),
        (240.0, 200.0, 120.0),
    )
    _ensure_prefab_bp(
        "BP_Mod_Crate_Step40",
        _enum(T, "Crate_Step40"),
        (100.0, 100.0, 40.0),
        crate_step_height_cm=40.0,
    )
    _ensure_prefab_bp(
        "BP_Mod_Crate_Vault110",
        _enum(T, "Crate_Vault110"),
        (120.0, 120.0, 110.0),
        crate_unit_height_cm=110.0,
    )
    _ensure_prefab_bp(
        "BP_Mod_CrateCluster",
        _enum(T, "Crate_Cluster"),
        (420.0, 340.0, 220.0),
        crate_formation=_enum(F, "Pyramid_Triangle"),
        crate_step_height_cm=40.0,
        crate_unit_height_cm=110.0,
        natural_crate_jitter=True,
    )

    unreal.log("[Prefabs] 全部 3 套世界坐标 PBR 材质与 8 大整体预制件蓝图构建完毕！")


run()
