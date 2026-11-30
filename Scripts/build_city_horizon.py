"""
UE 5.8 环形广场地平线三件套一键生成脚本 (build_city_horizon.py)

组成（极低 Draw Call，GTX 1660S 友好）：
1. EnvHorizon_GroundSkirt：2000m x 2000m 深暗哑光底盘裙边（位于广场基准面下 50cm），彻底消除浮空岛感。
2. EnvHorizon_Skyline_Actor：单个 Actor 挂载 InstancedStaticMeshComponent 合批渲染：
   - 中圈（60m–145m，30 栋，高 35m–95m，宽 14m–28m）：封闭地面视角楼间缝隙；
   - 远圈（155m–420m，65 栋，高 70m–220m，宽 20m–45m）：拉出高低起伏的城市天际线轮廓。

运行方式（任选其一）：
1. UE5 编辑器底部 Output Log 左侧下拉框切到 "Python"，粘贴执行：
   exec(open(r"D:/UE5/GAS/Scripts/build_city_horizon.py", encoding="utf-8").read())
2. 或下拉框保持 "Cmd"，直接输入：
   py "D:/UE5/GAS/Scripts/build_city_horizon.py"
"""

import math
import random
import unreal


HORIZON_FOLDER = "EnvHorizon_Auto"
HORIZON_TAG = "EnvHorizon_Auto"

CUBE_PATH = "/Engine/BasicShapes/Cube"
PLANE_PATH = "/Engine/BasicShapes/Plane"
DISTANT_SKY_MAT_PATH = "/Game/customMaterials/LevelEnv/MI_CyberSkyscraper_Distant"
SKIRT_MAT_PATH = "/Game/customMaterials/LevelEnv/MI_Horizon_DarkMatte"

RANDOM_SEED = 20261128

# 广场尺寸参考 build_ring_plaza.py：54m x 54m（对角半径 ~38.2m）
PLAZA_SAFE_CLEARANCE_CM = 4000.0
SKIRT_SIZE_CM = 200000.0  # 2000m x 2000m (BasicShapes/Plane 为 100cm x 100cm)
SKIRT_Z_CM = -50.0

MIDDLE_RING_COUNT = 30
MIDDLE_RADIUS_RANGE_CM = (6000.0, 14500.0)
MIDDLE_WIDTH_RANGE_CM = (1400.0, 2800.0)
MIDDLE_HEIGHT_RANGE_CM = (3500.0, 9500.0)

FAR_RING_COUNT = 65
FAR_RADIUS_RANGE_CM = (15500.0, 42000.0)
FAR_WIDTH_RANGE_CM = (2000.0, 4500.0)
FAR_HEIGHT_RANGE_CM = (7000.0, 22000.0)

BUILDING_BASE_Z_CM = -200.0  # 沉入裙边下方 150cm，杜绝楼底漏缝


def _tag_and_organize(actor, label):
    actor.set_actor_label(label)
    actor.set_folder_path(HORIZON_FOLDER)
    tags = list(actor.tags)
    if HORIZON_TAG not in tags:
        tags.append(HORIZON_TAG)
        actor.tags = tags
    return actor


def _cleanup_previous_horizon(editor_sub):
    removed = 0
    for actor in list(editor_sub.get_all_level_actors()):
        if not actor:
            continue
        label = actor.get_actor_label()
        folder = str(actor.get_folder_path())
        if actor.actor_has_tag(HORIZON_TAG) or folder == HORIZON_FOLDER or label.startswith("EnvHorizon_"):
            editor_sub.destroy_actor(actor)
            removed += 1
    if removed > 0:
        unreal.log(f"[CityHorizon] 已清理旧的 EnvHorizon_ Actor: {removed} 个")

    legacy_count = sum(
        1 for a in editor_sub.get_all_level_actors()
        if a and str(a.get_folder_path()) == "Skyline_Auto"
    )
    if legacy_count > 0:
        unreal.log_warning(
            f"[CityHorizon] 检测到旧版 Skyline_Auto 建筑 {legacy_count} 栋，"
            f"如出现重影可手动删除 Skyline_Auto 文件夹。"
        )


def _spawn_ground_skirt(editor_sub, plane_mesh, skirt_mat):
    actor = editor_sub.spawn_actor_from_class(
        unreal.StaticMeshActor,
        unreal.Vector(0.0, 0.0, SKIRT_Z_CM),
        unreal.Rotator(0.0, 0.0, 0.0),
    )
    _tag_and_organize(actor, "EnvHorizon_GroundSkirt")

    scale_xy = SKIRT_SIZE_CM / 100.0
    actor.set_actor_scale3d(unreal.Vector(scale_xy, scale_xy, 1.0))

    smc = actor.static_mesh_component
    smc.set_static_mesh(plane_mesh)
    if skirt_mat:
        smc.set_material(0, skirt_mat)
    smc.set_collision_profile_name("NoCollision")
    smc.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    smc.set_cast_shadow(False)
    smc.set_editor_property("generate_overlap_events", False)
    return actor


def _generate_ring_transforms(rng, count, radius_range, width_range, height_range, angle_jitter):
    transforms = []
    step = (2.0 * math.pi) / count
    for idx in range(count):
        angle = idx * step + rng.uniform(-angle_jitter, angle_jitter)
        width_x = rng.uniform(*width_range)
        width_y = rng.uniform(*width_range)
        height_z = rng.uniform(*height_range)

        half_diag = 0.5 * math.hypot(width_x, width_y)
        min_safe_r = max(radius_range[0], PLAZA_SAFE_CLEARANCE_CM + half_diag)
        radius = rng.uniform(min_safe_r, max(min_safe_r, radius_range[1]))

        x = math.cos(angle) * radius
        y = math.sin(angle) * radius
        center_z = BUILDING_BASE_Z_CM + height_z * 0.5

        rot = unreal.Rotator(0.0, 0.0, rng.uniform(0.0, 360.0))
        scale = unreal.Vector(width_x / 100.0, width_y / 100.0, height_z / 100.0)
        transforms.append(unreal.Transform(unreal.Vector(x, y, center_z), rot, scale))
    return transforms


def _spawn_skyline_ism(editor_sub, cube_mesh, distant_mat):
    actor = editor_sub.spawn_actor_from_class(
        unreal.Actor, unreal.Vector(0.0, 0.0, 0.0), unreal.Rotator(0.0, 0.0, 0.0)
    )
    _tag_and_organize(actor, "EnvHorizon_Skyline_Actor")

    sds = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    handles = sds.k2_gather_subobject_data_for_instance(actor)
    parent_handle = handles[-1] if handles else unreal.SubobjectDataHandle()

    params = unreal.AddNewSubobjectParams()
    params.parent_handle = parent_handle
    params.new_class = unreal.InstancedStaticMeshComponent
    new_handle, fail_reason = sds.add_new_subobject(params)
    if str(fail_reason):
        raise RuntimeError(f"添加 InstancedStaticMeshComponent 失败: {fail_reason}")

    ism = actor.get_component_by_class(unreal.InstancedStaticMeshComponent)
    if not ism:
        sub_data = sds.k2_find_subobject_data_from_handle(new_handle)
        ism = unreal.SubobjectDataBlueprintFunctionLibrary.get_object(sub_data)
    if not ism:
        raise RuntimeError("无法获取新建的 InstancedStaticMeshComponent")

    ism.set_static_mesh(cube_mesh)
    ism.set_material(0, distant_mat)
    ism.set_collision_profile_name("NoCollision")
    ism.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    ism.set_cast_shadow(False)
    ism.set_editor_property("generate_overlap_events", False)
    ism.set_cull_distances(0, 0)

    rng = random.Random(RANDOM_SEED)
    mid_transforms = _generate_ring_transforms(
        rng, MIDDLE_RING_COUNT, MIDDLE_RADIUS_RANGE_CM, MIDDLE_WIDTH_RANGE_CM, MIDDLE_HEIGHT_RANGE_CM, 0.08
    )
    far_transforms = _generate_ring_transforms(
        rng, FAR_RING_COUNT, FAR_RADIUS_RANGE_CM, FAR_WIDTH_RANGE_CM, FAR_HEIGHT_RANGE_CM, 0.05
    )

    all_transforms = mid_transforms + far_transforms
    ism.add_instances(all_transforms, False, False, False)
    return actor, len(mid_transforms), len(far_transforms)


def run():
    unreal_editor_sub = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    editor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    world = unreal_editor_sub.get_editor_world()
    if not world:
        raise RuntimeError("未检测到当前打开的编辑器关卡！")

    cube_mesh = unreal.EditorAssetLibrary.load_asset(CUBE_PATH)
    plane_mesh = unreal.EditorAssetLibrary.load_asset(PLANE_PATH)
    distant_mat = unreal.EditorAssetLibrary.load_asset(DISTANT_SKY_MAT_PATH)
    skirt_mat = unreal.EditorAssetLibrary.load_asset(SKIRT_MAT_PATH)

    if not cube_mesh or not plane_mesh or not distant_mat:
        raise RuntimeError(
            f"缺少必要资产: cube={cube_mesh}, plane={plane_mesh}, distant_mat={distant_mat}"
        )

    with unreal.ScopedEditorTransaction("Build City Horizon"):
        _cleanup_previous_horizon(editor_sub)
        _spawn_ground_skirt(editor_sub, plane_mesh, skirt_mat)
        _, mid_cnt, far_cnt = _spawn_skyline_ism(editor_sub, cube_mesh, distant_mat)

    unreal.log(
        f"[CityHorizon] 地平线三件套已部署至关卡 '{world.get_name()}'："
        f"GroundSkirt (2000m x 2000m) + 合批天际线 (中圈 {mid_cnt} 栋 + 远圈 {far_cnt} 栋)"
    )


run()
