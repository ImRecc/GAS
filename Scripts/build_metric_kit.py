"""
UE 5.8 阶段 2：6 色尺规积木套装 (MetricKit) + PIE 遥测记录蓝图构建脚本 (build_metric_kit.py)

生成资产路径：
1. /Game/bps/levelMap/MetricKit/Materials/
   - M_MetricKit_Opaque, M_MetricKit_Translucent
   - 6 个材质实例 (MI_Kit_Green_95, MI_Kit_Blue_195, MI_Kit_Yellow_120,
                  MI_Kit_Orange_Dash350, MI_Kit_Red_Ramp, MI_Kit_Purple_340)
2. /Game/bps/levelMap/MetricKit/
   - BP_Kit_SingleJump_95cm   (绿色，高95 x 宽200 x 深200，底面Z=0，BlockAll)
   - BP_Kit_DoubleJump_195cm  (蓝色，高195 x 宽250 x 深250，底面Z=0，BlockAll)
   - BP_Kit_CoverWall_120cm   (黄色，高120 x 宽220 x 厚60，底面Z=0，BlockAll)
   - BP_Kit_DashRuler_350cm   (橙色半透明，长350 x 宽120 x 厚10，底面Z=0，NoCollision)
   - BP_Kit_MomentumRamp      (红色斜坡，宽400 x 坡度25°，斜长800爬升约338cm，入口Z=0，BlockAll)
   - BP_Kit_TurretPerch_340cm (紫色，高340 x 宽350 x 深350，底面Z=0，BlockAll)
   - BP_Kit_OverlookDeck_580cm(青紫色，高580 x 宽450 x 深450，底面Z=0，BlockAll，自由非等比缩放)
   - BP_Kit_FloorSlab_50cm    (工业浅灰，长400 x 宽400 x 厚50，顶面Z=0用于高台扩展楼层/地板，BlockAll)
3. /Game/bps/levelMap/BP_PlaytestTelemetry (继承自 C++ APlaytestTelemetryRecorder)
"""

import math
import unreal

mel = unreal.MaterialEditingLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
sds = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)

KIT_PKG = "/Game/bps/levelMap/MetricKit"
MAT_PKG = f"{KIT_PKG}/Materials"
LEVEL_MAP_PKG = "/Game/bps/levelMap"


def _wire(src, src_out, dst, dst_in):
    if not mel.connect_material_expressions(src, src_out, dst, dst_in):
        raise RuntimeError(f"材质连线失败: {src} -> {dst}.{dst_in}")


def _wire_prop(src, src_out, prop):
    if not mel.connect_material_property(src, src_out, prop):
        raise RuntimeError(f"材质主节点连线失败: {src} -> {prop}")


def _ensure_opaque_master(force_rebuild=False):
    path = f"{MAT_PKG}/M_MetricKit_Opaque"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        mat = unreal.EditorAssetLibrary.load_asset(path)
        if not force_rebuild:
            return mat
        mel.delete_all_material_expressions(mat)
    else:
        mat = asset_tools.create_asset("M_MetricKit_Opaque", MAT_PKG, unreal.Material, unreal.MaterialFactoryNew())

    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property("two_sided", False)

    col = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -320, -80)
    col.set_editor_property("parameter_name", "BlockColor")
    col.set_editor_property("default_value", unreal.LinearColor(0.2, 0.8, 0.3, 1.0))

    rough = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -320, 120)
    rough.set_editor_property("parameter_name", "Roughness")
    rough.set_editor_property("default_value", 0.58)

    glow_amt = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -320, 240)
    glow_amt.set_editor_property("parameter_name", "SubtleGlow")
    glow_amt.set_editor_property("default_value", 0.08)

    em_mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -80, 180)
    _wire(col, "RGB", em_mul, "A")
    _wire(glow_amt, "", em_mul, "B")

    _wire_prop(col, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
    _wire_prop(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    _wire_prop(em_mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
    return mat


def _ensure_translucent_master(force_rebuild=False):
    path = f"{MAT_PKG}/M_MetricKit_Translucent"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        mat = unreal.EditorAssetLibrary.load_asset(path)
        if not force_rebuild:
            return mat
        mel.delete_all_material_expressions(mat)
    else:
        mat = asset_tools.create_asset("M_MetricKit_Translucent", MAT_PKG, unreal.Material, unreal.MaterialFactoryNew())

    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)

    col = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -320, -60)
    col.set_editor_property("parameter_name", "BlockColor")
    col.set_editor_property("default_value", unreal.LinearColor(1.0, 0.45, 0.05, 1.0))

    bright = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -320, 100)
    bright.set_editor_property("parameter_name", "Brightness")
    bright.set_editor_property("default_value", 0.75)

    op = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -320, 220)
    op.set_editor_property("parameter_name", "Opacity")
    op.set_editor_property("default_value", 0.45)

    em_mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -80, 0)
    _wire(col, "RGB", em_mul, "A")
    _wire(bright, "", em_mul, "B")

    _wire_prop(em_mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    _wire_prop(op, "", unreal.MaterialProperty.MP_OPACITY)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
    return mat


def _ensure_mi(name, parent_mat, color, extra_scalars=None, force_rebuild=False):
    path = f"{MAT_PKG}/{name}"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        mi = unreal.EditorAssetLibrary.load_asset(path)
        if not force_rebuild:
            return mi
    else:
        mi = asset_tools.create_asset(name, MAT_PKG, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())

    mel.set_material_instance_parent(mi, parent_mat)
    mel.set_material_instance_vector_parameter_value(mi, "BlockColor", color)
    if extra_scalars:
        for k, v in extra_scalars.items():
            mel.set_material_instance_scalar_parameter_value(mi, k, v)
    mel.update_material_instance(mi)
    unreal.EditorAssetLibrary.save_loaded_asset(mi, only_if_is_dirty=False)
    return mi


def _find_or_create_blueprint(pkg_path, bp_name, parent_class):
    full_path = f"{pkg_path}/{bp_name}"
    if unreal.EditorAssetLibrary.does_asset_exist(full_path):
        bp = unreal.EditorAssetLibrary.load_asset(full_path)
    else:
        factory = unreal.BlueprintFactory()
        factory.set_editor_property("parent_class", parent_class)
        bp = asset_tools.create_asset(bp_name, pkg_path, unreal.Blueprint, factory)
    if not bp:
        raise RuntimeError(f"无法创建蓝图: {full_path}")
    return bp


def _get_subobject_map(bp):
    handles = sds.k2_gather_subobject_data_for_blueprint(bp)
    root_handle = handles[0] if handles else None
    found = {}
    for h in handles:
        data = sds.k2_find_subobject_data_from_handle(h)
        obj = unreal.SubobjectDataBlueprintFunctionLibrary.get_object(data)
        if obj:
            found[obj.get_name()] = (h, obj)
            if "DefaultSceneRoot" in obj.get_name():
                root_handle = h
    return root_handle, found


def _find_comp_obj(found_map, prefix):
    for name, (h, obj) in found_map.items():
        if name == prefix or name.startswith(prefix + "_GEN_VARIABLE"):
            return h, obj
    return None, None


def _add_component(bp, parent_handle, comp_cls):
    params = unreal.AddNewSubobjectParams()
    params.set_editor_property("parent_handle", parent_handle)
    params.set_editor_property("new_class", comp_cls)
    params.set_editor_property("blueprint_context", bp)
    new_handle, fail_reason = sds.add_new_subobject(params)
    if not new_handle or not unreal.SubobjectDataBlueprintFunctionLibrary.is_handle_valid(new_handle):
        raise RuntimeError(f"添加组件失败 ({comp_cls.get_name()}): {fail_reason}")
    data = sds.k2_find_subobject_data_from_handle(new_handle)
    return new_handle, unreal.SubobjectDataBlueprintFunctionLibrary.get_object(data)


def _create_kit_piece(spec, cube_mesh, mat_inst, force_rebuild=False):
    bp_name = spec["name"]
    full_path = f"{KIT_PKG}/{bp_name}"
    if unreal.EditorAssetLibrary.does_asset_exist(full_path) and not force_rebuild:
        unreal.log(f"[MetricKit] 跳过已存在积木（防锁冲突）: {full_path}")
        return
    bp = _find_or_create_blueprint(KIT_PKG, bp_name, unreal.Actor)
    root_handle, found_map = _get_subobject_map(bp)

    _, mesh_comp = _find_comp_obj(found_map, "KitMesh")
    if not mesh_comp:
        _, mesh_comp = _add_component(bp, root_handle, unreal.StaticMeshComponent)
        sds.rename_subobject(
            _find_comp_obj(_get_subobject_map(bp)[1], mesh_comp.get_name().replace("_GEN_VARIABLE", ""))[0]
            if False else _get_subobject_map(bp)[1][mesh_comp.get_name()][0],
            unreal.Text("KitMesh")
        )
        # Re-fetch after rename
        _, found_map = _get_subobject_map(bp)
        _, mesh_comp = _find_comp_obj(found_map, "KitMesh")

    mesh_comp.set_static_mesh(cube_mesh)
    mesh_comp.set_material(0, mat_inst)
    mesh_comp.set_editor_property("relative_location", spec["mesh_loc"])
    mesh_comp.set_editor_property("relative_rotation", spec["mesh_rot"])
    mesh_comp.set_editor_property("relative_scale3d", spec["mesh_scale"])

    if spec["collision"] == "NoCollision":
        mesh_comp.set_collision_profile_name("NoCollision")
        mesh_comp.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
        mesh_comp.set_editor_property("generate_overlap_events", False)
        mesh_comp.set_cast_shadow(False)
    else:
        mesh_comp.set_collision_profile_name("BlockAll")
        mesh_comp.set_collision_enabled(unreal.CollisionEnabled.QUERY_AND_PHYSICS)

    _, found_map = _get_subobject_map(bp)
    _, text_comp = _find_comp_obj(found_map, "MetricLabel")
    if not text_comp:
        _, text_comp = _add_component(bp, root_handle, unreal.TextRenderComponent)
        sds.rename_subobject(_get_subobject_map(bp)[1][text_comp.get_name()][0], unreal.Text("MetricLabel"))
        _, found_map = _get_subobject_map(bp)
        _, text_comp = _find_comp_obj(found_map, "MetricLabel")

    text_comp.set_editor_property("relative_location", spec["text_loc"])
    text_comp.set_text(unreal.Text(spec["label"]))
    text_comp.set_horizontal_alignment(unreal.HorizTextAligment.EHTA_CENTER)
    text_comp.set_vertical_alignment(unreal.VerticalTextAligment.EVRTA_TEXT_CENTER)
    text_comp.set_world_size(28.0)
    text_comp.set_text_render_color(spec["text_color"])
    text_comp.set_hidden_in_game(True)
    text_comp.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    text_comp.set_cast_shadow(False)

    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    unreal.EditorAssetLibrary.save_loaded_asset(bp, only_if_is_dirty=False)
    unreal.log(f"[MetricKit] 已构建蓝图积木: {KIT_PKG}/{bp_name}")


def run():
    cube_mesh = unreal.EditorAssetLibrary.load_asset("/Engine/BasicShapes/Cube")
    if not cube_mesh:
        raise RuntimeError("无法加载 /Engine/BasicShapes/Cube")

    m_opaque = _ensure_opaque_master()
    m_trans = _ensure_translucent_master()

    mi_green = _ensure_mi("MI_Kit_Green_95", m_opaque, unreal.LinearColor(0.08, 0.85, 0.22, 1.0))
    mi_blue = _ensure_mi("MI_Kit_Blue_195", m_opaque, unreal.LinearColor(0.10, 0.45, 0.96, 1.0))
    mi_yellow = _ensure_mi("MI_Kit_Yellow_120", m_opaque, unreal.LinearColor(0.96, 0.78, 0.08, 1.0))
    mi_orange = _ensure_mi("MI_Kit_Orange_Dash350", m_trans, unreal.LinearColor(1.0, 0.45, 0.05, 1.0), {"Brightness": 0.75, "Opacity": 0.45})
    mi_red = _ensure_mi("MI_Kit_Red_Ramp", m_opaque, unreal.LinearColor(0.92, 0.14, 0.14, 1.0))
    mi_purple = _ensure_mi("MI_Kit_Purple_340", m_opaque, unreal.LinearColor(0.62, 0.18, 0.94, 1.0))
    mi_cyan_violet = _ensure_mi("MI_Kit_CyanViolet_580", m_opaque, unreal.LinearColor(0.50, 0.68, 1.0, 1.0), {"SubtleGlow": 0.10})
    mi_floor_grey = _ensure_mi("MI_Kit_FloorGrey_50", m_opaque, unreal.LinearColor(0.42, 0.45, 0.50, 1.0), {"Roughness": 0.72, "SubtleGlow": 0.04})

    # 斜坡精确几何计算：长800cm x 宽400cm x 厚40cm，Pitch=+25°
    # 使顶面入口前沿严格落在 Z=0（无绊脚台阶），出口高度约 338cm 衔接 340cm 高台
    ramp_len = 800.0
    ramp_thick = 40.0
    slope_deg = 25.0
    rad = math.radians(slope_deg)
    ramp_z_offset = (ramp_len * 0.5) * math.sin(rad) - (ramp_thick * 0.5) * math.cos(rad)

    specs = [
        {
            "name": "BP_Kit_SingleJump_95cm",
            "mat": mi_green,
            "mesh_loc": unreal.Vector(0.0, 0.0, 47.5),
            "mesh_rot": unreal.Rotator(0.0, 0.0, 0.0),
            "mesh_scale": unreal.Vector(2.0, 2.0, 0.95),
            "collision": "BlockAll",
            "text_loc": unreal.Vector(0.0, 0.0, 125.0),
            "label": "SingleJump\n95cm H x 200 x 200",
            "text_color": unreal.Color(120, 255, 140, 255),
        },
        {
            "name": "BP_Kit_DoubleJump_195cm",
            "mat": mi_blue,
            "mesh_loc": unreal.Vector(0.0, 0.0, 97.5),
            "mesh_rot": unreal.Rotator(0.0, 0.0, 0.0),
            "mesh_scale": unreal.Vector(2.5, 2.5, 1.95),
            "collision": "BlockAll",
            "text_loc": unreal.Vector(0.0, 0.0, 225.0),
            "label": "DoubleJump\n195cm H x 250 x 250",
            "text_color": unreal.Color(120, 195, 255, 255),
        },
        {
            "name": "BP_Kit_CoverWall_120cm",
            "mat": mi_yellow,
            "mesh_loc": unreal.Vector(0.0, 0.0, 60.0),
            "mesh_rot": unreal.Rotator(0.0, 0.0, 0.0),
            "mesh_scale": unreal.Vector(0.6, 2.2, 1.2),
            "collision": "BlockAll",
            "text_loc": unreal.Vector(0.0, 0.0, 150.0),
            "label": "CoverWall\n120cm H x 220W x 60T",
            "text_color": unreal.Color(255, 230, 100, 255),
        },
        {
            "name": "BP_Kit_DashRuler_350cm",
            "mat": mi_orange,
            "mesh_loc": unreal.Vector(0.0, 0.0, 5.0),
            "mesh_rot": unreal.Rotator(0.0, 0.0, 0.0),
            "mesh_scale": unreal.Vector(3.5, 1.2, 0.10),
            "collision": "NoCollision",
            "text_loc": unreal.Vector(0.0, 0.0, 42.0),
            "label": "DashRuler (NoCollision)\n350cm L x 120W x 10H",
            "text_color": unreal.Color(255, 175, 80, 255),
        },
        {
            "name": "BP_Kit_MomentumRamp",
            "mat": mi_red,
            "mesh_loc": unreal.Vector(0.0, 0.0, ramp_z_offset),
            "mesh_rot": unreal.Rotator(0.0, slope_deg, 0.0),  # Pitch=+25 deg (+X 向上爬升)
            "mesh_scale": unreal.Vector(8.0, 4.0, 0.40),
            "collision": "BlockAll",
            "text_loc": unreal.Vector(0.0, 0.0, 260.0),
            "label": "MomentumRamp (25 deg)\n400cm W | Climb ~338cm",
            "text_color": unreal.Color(255, 120, 120, 255),
        },
        {
            "name": "BP_Kit_TurretPerch_340cm",
            "mat": mi_purple,
            "mesh_loc": unreal.Vector(0.0, 0.0, 170.0),
            "mesh_rot": unreal.Rotator(0.0, 0.0, 0.0),
            "mesh_scale": unreal.Vector(3.5, 3.5, 3.40),
            "collision": "BlockAll",
            "text_loc": unreal.Vector(0.0, 0.0, 370.0),
            "label": "TurretPerch\n340cm H x 350 x 350",
            "text_color": unreal.Color(210, 150, 255, 255),
        },
        {
            "name": "BP_Kit_OverlookDeck_580cm",
            "mat": mi_cyan_violet,
            "mesh_loc": unreal.Vector(0.0, 0.0, 290.0),
            "mesh_rot": unreal.Rotator(0.0, 0.0, 0.0),
            "mesh_scale": unreal.Vector(4.5, 4.5, 5.80),
            "collision": "BlockAll",
            "text_loc": unreal.Vector(0.0, 0.0, 615.0),
            "label": "OverlookDeck 580cm (Multi-Jump / JumpPad Only)",
            "text_color": unreal.Color(175, 220, 255, 255),
        },
        {
            "name": "BP_Kit_FloorSlab_50cm",
            "mat": mi_floor_grey,
            "mesh_loc": unreal.Vector(0.0, 0.0, -25.0),  # 顶面严格落在 Z=0，直接对齐高台顶面延展楼层
            "mesh_rot": unreal.Rotator(0.0, 0.0, 0.0),
            "mesh_scale": unreal.Vector(4.0, 4.0, 0.50),
            "collision": "BlockAll",
            "text_loc": unreal.Vector(0.0, 0.0, 32.0),
            "label": "FloorSlab 50cm (Top Z=0)\n400 x 400 x 50T | Deck Extension",
            "text_color": unreal.Color(220, 230, 240, 255),
        },
    ]

    for s in specs:
        _create_kit_piece(s, cube_mesh, s["mat"])

    # 创建 PIE 遥测记录器蓝图 BP_PlaytestTelemetry（继承 C++ APlaytestTelemetryRecorder）
    tel_path = f"{LEVEL_MAP_PKG}/BP_PlaytestTelemetry"
    if not unreal.EditorAssetLibrary.does_asset_exist(tel_path):
        telemetry_cls = unreal.PlaytestTelemetryRecorder
        bp_tel = _find_or_create_blueprint(LEVEL_MAP_PKG, "BP_PlaytestTelemetry", telemetry_cls)
        unreal.BlueprintEditorLibrary.compile_blueprint(bp_tel)
        unreal.EditorAssetLibrary.save_loaded_asset(bp_tel, only_if_is_dirty=False)
        unreal.log(f"[MetricKit] 已构建 PIE 遥测记录蓝图: {tel_path}")
    unreal.log("[MetricKit] 全部 6 色尺规积木与遥测蓝图构建完毕！")


run()
