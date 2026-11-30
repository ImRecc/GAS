"""
UE 5.8 参数化 CS 式三线非对称立体战斗房间生成器 (build_cs_arena_template.py)

将 metricTesting1.umap 的三线战斗模板（左路高危直道 / 中路共享掩体 / 右路视觉引导上高 + U 型二楼）
抽离为可一键调参、可多房间拼接复制的白盒生成器。

==================== 四大核心暴露参数（可直接修改后运行） ====================
- COVER_DENSITY   : 掩体密度 (0.5 稀疏快打 / 1.0 标准 / 1.5 密集巷战，支持 0.0~2.0)
- LANE_WIDTH_MULT : 通道宽窄倍率 (0.85 更压迫 / 1.0 标准 / 1.3 适合 1300cm/s 飙车)
- VERTICAL_ACCESS : 上高偏好 ("balanced" | "jumppad_heavy" | "ramp_heavy")
- HAS_ENTRY_CEILING: 是否生成入口压缩顶棚 (True 室内出口压迫感 / False 露天高架)
=============================================================================

使用方式 1（直接改上方参数后，在 UE5 底部 Output Log 切到 Python 模式粘贴）：
  exec(open(r"D:/UE5/GAS/Scripts/build_cs_arena_template.py", encoding="utf-8").read())

使用方式 2（不改文件，直接在 Output Log 一行传参覆盖 / 多房间拼接）：
  import sys; sys.path.append(r"D:/UE5/GAS/Scripts"); import build_cs_arena_template as cs
  cs.build_arena(cover_density=1.5, lane_width_mult=1.25, vertical_access="ramp_heavy", has_entry_ceiling=False)
"""

import math
import unreal


# =============================================================================
# 快捷可调主控参数（修改后保存，执行本脚本即自动按 folder_name 幂等重建）
# =============================================================================
COVER_DENSITY = 1.0          # 0.5 稀疏快打 | 1.0 标准 | 1.5 密集巷战
LANE_WIDTH_MULT = 1.0        # 0.85~1.30 通道宽窄倍率
VERTICAL_ACCESS = "balanced" # "balanced" | "jumppad_heavy" | "ramp_heavy"
HAS_ENTRY_CEILING = True     # True 生成入口压缩顶棚 | False 纯露天视角

# 可选辅助控制项（支持在同一关卡中摆多间互不冲突的战斗区）
FOLDER_NAME = "CS_Arena_Auto"
ORIGIN_OFFSET = (0.0, 0.0, 0.0)
YAW_OFFSET_DEG = 0.0
SPAWN_BASE_FLOOR = True
SPAWN_GUIDING_NEON = True
SPAWN_LEFT_SPEED_REWARD = True
SPAWN_TELEMETRY = True
SPAWN_PLAYER_START = True
SHOW_DASH_RULERS = False

# =============================================================================
# 资产引用路径
# =============================================================================
KIT_BASE = "/Game/bps/levelMap/MetricKit"
LEVEL_MAP_BASE = "/Game/bps/levelMap"

ASSET_PATHS = {
    "single_jump": f"{KIT_BASE}/BP_Kit_SingleJump_95cm",
    "double_jump": f"{KIT_BASE}/BP_Kit_DoubleJump_195cm",
    "cover_wall": f"{KIT_BASE}/BP_Kit_CoverWall_120cm",
    "dash_ruler": f"{KIT_BASE}/BP_Kit_DashRuler_350cm",
    "ramp": f"{KIT_BASE}/BP_Kit_MomentumRamp",
    "turret_perch": f"{KIT_BASE}/BP_Kit_TurretPerch_340cm",
    "overlook": f"{KIT_BASE}/BP_Kit_OverlookDeck_580cm",
    "floor_slab": f"{KIT_BASE}/BP_Kit_FloorSlab_50cm",
    "jump_pad": f"{LEVEL_MAP_BASE}/BP_JumpPad",
    "speed_pad": f"{LEVEL_MAP_BASE}/BP_SpeedBoostPad",
    "boost_pad": f"{LEVEL_MAP_BASE}/BP_BoostPad",
    "neon_strip": f"{LEVEL_MAP_BASE}/BP_NeonLightStrip",
    "telemetry": f"{LEVEL_MAP_BASE}/BP_PlaytestTelemetry",
}

VALID_VERTICAL_MODES = ("balanced", "jumppad_heavy", "ramp_heavy")


def _load_bp_classes():
    classes = {}
    for key, path in ASSET_PATHS.items():
        cls = unreal.EditorAssetLibrary.load_blueprint_class(path)
        if not cls:
            raise RuntimeError(f"[CSArena] 无法加载蓝图类: {path}（请先确认已生成 MetricKit 与关卡机关资产）")
        classes[key] = cls
    return classes


def _clear_folder_actors(editor_sub, folder_name):
    removed = 0
    for actor in list(editor_sub.get_all_level_actors()):
        if not actor:
            continue
        folder = str(actor.get_folder_path())
        tags = [str(t) for t in actor.tags]
        if folder == folder_name or folder_name in tags:
            editor_sub.destroy_actor(actor)
            removed += 1
    return removed


def _make_transform_fn(origin_offset, yaw_offset_deg):
    ox, oy, oz = origin_offset
    rad = math.radians(yaw_offset_deg)
    c = math.cos(rad)
    s = math.sin(rad)

    def _to_world(lx, ly, lz, lyaw=0.0):
        wx = ox + lx * c - ly * s
        wy = oy + lx * s + ly * c
        wz = oz + lz
        # UE5 Python Rotator 构造参数顺序: (roll, pitch, yaw)
        rot = unreal.Rotator(0.0, 0.0, yaw_offset_deg + lyaw)
        return unreal.Vector(wx, wy, wz), rot

    return _to_world


def _spawn_actor(editor_sub, cls_or_type, label, folder_name, to_world_fn, lx, ly, lz, lyaw=0.0, scale=(1.0, 1.0, 1.0)):
    loc, rot = to_world_fn(lx, ly, lz, lyaw)
    actor = editor_sub.spawn_actor_from_class(cls_or_type, loc, rot)
    if not actor:
        raise RuntimeError(f"[CSArena] 生成 Actor 失败: {label} ({cls_or_type})")
    actor.set_actor_label(label)
    actor.set_folder_path(folder_name)
    tags = list(actor.tags)
    if folder_name not in tags:
        tags.append(folder_name)
        actor.tags = tags
    actor.set_actor_scale3d(unreal.Vector(scale[0], scale[1], scale[2]))
    return actor


def _spawn_neon(editor_sub, neon_cls, label, folder_name, to_world_fn, lx, ly, lz, lyaw, preset, color, length_cm, light_int=1600.0, pitch_offset=-30.0):
    actor = _spawn_actor(editor_sub, neon_cls, label, folder_name, to_world_fn, lx, ly, lz, lyaw)
    actor.set_editor_property("color_preset", preset)
    actor.set_editor_property("neon_color", color)
    actor.set_editor_property("emissive_intensity", 15.0)
    actor.set_editor_property("light_intensity", light_int)
    actor.set_editor_property("light_attenuation_radius", 1100.0)
    actor.set_editor_property("strip_length_cm", length_cm)
    actor.set_editor_property("light_source_height_scale", 2.5)
    actor.set_editor_property("cast_light_shadows", False)
    actor.set_editor_property("cast_volumetric_shadow", False)
    actor.set_editor_property("volumetric_scattering_intensity", 2.5)
    actor.set_editor_property("enable_light", True)
    actor.set_editor_property("light_pitch_offset_deg", pitch_offset)
    actor.apply_visual_settings()
    return actor


def build_arena(
    cover_density=COVER_DENSITY,
    lane_width_mult=LANE_WIDTH_MULT,
    vertical_access=VERTICAL_ACCESS,
    has_entry_ceiling=HAS_ENTRY_CEILING,
    folder_name=FOLDER_NAME,
    origin_offset=ORIGIN_OFFSET,
    yaw_offset_deg=YAW_OFFSET_DEG,
    spawn_base_floor=SPAWN_BASE_FLOOR,
    spawn_guiding_neon=SPAWN_GUIDING_NEON,
    spawn_left_speed_reward=SPAWN_LEFT_SPEED_REWARD,
    spawn_telemetry=SPAWN_TELEMETRY,
    spawn_player_start=SPAWN_PLAYER_START,
    show_dash_rulers=SHOW_DASH_RULERS,
):
    mode = str(vertical_access).strip().lower()
    if mode not in VALID_VERTICAL_MODES:
        raise ValueError(f"[CSArena] vertical_access 必须为 {VALID_VERTICAL_MODES} 之一，收到: {vertical_access!r}")

    w = max(0.75, min(1.50, float(lane_width_mult)))
    d = max(0.0, min(2.0, float(cover_density)))
    has_ceil = bool(has_entry_ceiling)

    classes = _load_bp_classes()
    editor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    removed = _clear_folder_actors(editor_sub, folder_name)
    to_world = _make_transform_fn(origin_offset, yaw_offset_deg)

    spawned = []

    def put(key_or_cls, label, lx, ly, lz, lyaw=0.0, scale=(1.0, 1.0, 1.0)):
        cls_obj = classes[key_or_cls] if isinstance(key_or_cls, str) else key_or_cls
        a = _spawn_actor(editor_sub, cls_obj, label, folder_name, to_world, lx, ly, lz, lyaw, scale)
        spawned.append(a)
        return a

    # =========================================================================
    # 1. 核心参数化空间尺度计算（全部相对房间局部坐标系）
    #    +X: 纵深推进 | -Y: 左路(高危直道) | +Y: 右路(视觉引导上高)
    # =========================================================================
    mid_half = 675.0 * w                      # 中路半宽（标准 675cm -> 全宽 1350cm）
    div_width = 380.0                         # 左/中隔断小建筑厚度
    y_div = -mid_half - div_width * 0.5       # 隔断中心 Y
    left_width = 570.0 * w                    # 左路净宽（标准 570cm）
    y_left_lane = -mid_half - div_width - left_width * 0.5
    y_left_wall = -mid_half - div_width - left_width - 175.0  # 左外墙(350cm厚)中心 Y

    y_right_perch = mid_half + 175.0          # 右路主干高台(350cm宽)中心 Y
    right_2f_width = 850.0                    # 2楼右翼外廊宽
    y_right_2f = mid_half + 350.0 + right_2f_width * 0.5

    # =========================================================================
    # 2. 底座地板（可选，Z=0 顶面对齐）
    # =========================================================================
    if spawn_base_floor:
        floor_min_x, floor_max_x = -2600.0, 2900.0
        floor_min_y = y_left_wall - 500.0
        floor_max_y = y_right_2f + right_2f_width * 0.5 + 400.0
        put(
            "floor_slab",
            "CSArena_BaseFloor",
            (floor_min_x + floor_max_x) * 0.5,
            (floor_min_y + floor_max_y) * 0.5,
            0.0,
            scale=((floor_max_x - floor_min_x) / 400.0, (floor_max_y - floor_min_y) / 400.0, 1.0),
        )

    # =========================================================================
    # 3. 宏观骨架（左/中/右三线界定 + 580cm 高台与 U 型 2 楼）
    # =========================================================================
    # 左路外边界壁 (340cm)
    put("turret_perch", "Left_OuterWall_340cm", 120.0, y_left_wall, 0.0, scale=(8.50, 1.00, 1.00))

    # 左/中隔断体 (580cm)
    put("overlook", "LeftMid_Divider_580cm", 60.0, y_div, 0.0, scale=(1.20, div_width / 450.0, 1.00))

    # 左路尽头架枪高台 (580cm)
    far_left_w = left_width + 520.0
    put("overlook", "Left_FarOverlook_580cm", 1880.0, y_left_lane + 100.0, 0.0, scale=(1.10, far_left_w / 450.0, 1.00))

    # 中后高台远程核心 (580cm)
    put("overlook", "Mid_CenterOverlook_580cm", 960.0, -120.0 * w, 0.0, scale=(1.45, 1.45, 1.00))

    # 右路主干高台 (Z=-50 下沉使顶面=290cm；X 跨度 [-997.5, +1347.5])
    put("turret_perch", "Right_MainPerch_290cm", 175.0, y_right_perch, -50.0, scale=(6.70, 1.00, 1.00))

    # 2楼 右翼外廊 (Z=580，X 跨度 [-2100, +1450])
    put(
        "floor_slab",
        "Deck2F_RightRim_580cm",
        -325.0,
        y_right_2f,
        580.0,
        scale=(3550.0 / 400.0, right_2f_width / 400.0, 1.00),
    )

    # 2楼 远端外廊 (Z=580，X 跨度 [+1450, +2550])
    far_min_y = y_div - div_width * 0.5
    far_max_y = y_right_2f + right_2f_width * 0.5
    put(
        "floor_slab",
        "Deck2F_FarRim_580cm",
        2000.0,
        (far_min_y + far_max_y) * 0.5,
        580.0,
        scale=(1100.0 / 400.0, (far_max_y - far_min_y) / 400.0, 1.00),
    )

    # 入口压缩顶棚（由 HAS_ENTRY_CEILING 控制）
    if has_ceil:
        ceil_min_y = y_left_wall - 175.0
        ceil_max_y = y_right_2f - right_2f_width * 0.5
        put(
            "floor_slab",
            "Entry_Ceiling_580cm",
            -1625.0,
            (ceil_min_y + ceil_max_y) * 0.5,
            580.0,
            scale=(950.0 / 400.0, (ceil_max_y - ceil_min_y) / 400.0, 1.00),
        )

    # =========================================================================
    # 4. COVER_DENSITY 控制的中路与象限 120cm 黄块掩体群
    # =========================================================================
    # 入口斜向引导掩体始终保留（负责“第一眼流向右侧推荐线”的结构语法）
    put("cover_wall", "Right_GuideCover_120cm", -1180.0, 120.0 * w, 0.0, lyaw=-20.0, scale=(0.80, 2.20, 1.00))

    # 8 槽战术掩体池：d=0.5->2个, d=1.0->4个, d=1.5->6个, d=2.0->8个
    cover_pool = [
        ("Mid_Cover_01_Center",       -310.0, -240.0 * w, 0.0,   0.0,  (1.00, 2.10, 1.00)),
        ("Mid_Cover_02_RightFlank",    -70.0,  160.0 * w, 0.0, -90.0,  (1.00, 1.32, 1.00)),
        ("Mid_Cover_03_LeftFront",    -360.0, -490.0 * w, 0.0,   0.0,  (1.00, 1.25, 1.00)),
        ("Quad_Cover_04_BackRight",    460.0,  220.0 * w, 0.0, -35.0,  (1.00, 1.40, 1.00)),
        ("Quad_Cover_05_AdvLeft",      240.0, -420.0 * w, 0.0,  15.0,  (1.00, 1.35, 1.00)),
        ("Quad_Cover_06_AdvMid",       380.0, -110.0 * w, 0.0, -85.0,  (1.00, 1.25, 1.00)),
        ("Quad_Cover_07_BackMid",     1380.0, -160.0 * w, 0.0,  90.0,  (1.00, 1.50, 1.00)),
        ("Deck2F_Cover_08_RightRim",  -120.0, y_right_2f, 580.0, 90.0, (0.90, 1.30, 1.00)),
    ]
    num_tactical_covers = max(0, min(len(cover_pool), int(round(4.0 * d))))
    for label, cx, cy, cz, cyaw, cscale in cover_pool[:num_tactical_covers]:
        put("cover_wall", label, cx, cy, cz, lyaw=cyaw, scale=cscale)

    # =========================================================================
    # 5. VERTICAL_ACCESS 控制的上高方式 & 左路高危赌博收益机关
    #    斜坡几何基准：native rise=338.1cm, entry=-371cm, exit=+354cm
    #    爬升 290cm 缩放比 s = 290 / 338.1 = 0.8577 (entry=-318.2, exit=+303.6)
    # =========================================================================
    s_290 = 290.0 / 338.1
    ramp_half_w = 0.85

    if spawn_left_speed_reward:
        # 左路高速突进跳板：将“送死长道”变成可配合滑铲秒穿的高风险赌博线
        put("speed_pad", "Left_SpeedReward_Pad", -750.0, y_left_lane, 2.0)

    if mode == "balanced":
        # 右路上高：95cm 引导跳台 -> (~342cm + 195cm) -> 290cm 长台 -> 蓝色踏台/跳板 -> 580cm 二楼
        put("single_jump", "Right_GuideStep_95cm", -1360.0, mid_half - 20.0, 0.0)
        if show_dash_rulers:
            put("dash_ruler", "Debug_DashRuler_RightGap", -1150.0, mid_half + 70.0, 95.0, lyaw=25.0)
        # 290cm -> 580cm 双选：中段踏脚台 + 末段弹射跳板
        put("double_jump", "Right_DeckStep_Halfway", 450.0, y_right_perch, 290.0, scale=(1.0, 0.90, 0.75))
        put("jump_pad", "Right_To2F_JumpPad", 1050.0, y_right_perch, 292.0)
        # 远端给 AI 留 1 条慢速追击斜坡 (0 -> 290cm 从远端回升)
        put("ramp", "AI_PursuitRamp_ToPerch290", 1651.1, y_right_perch, 0.0, lyaw=180.0, scale=(s_290, 0.80, s_290))
        # 左中衔接二段跳台 + 左路尽头脱困跳板
        put("double_jump", "LeftMid_Step_195cm", 680.0, y_div + 320.0, 0.0, scale=(1.10, 0.75, 1.00))
        put("jump_pad", "Left_ExitJumpPad", 1320.0, y_left_lane, 2.0)

    elif mode == "jumppad_heavy":
        # 全弹射高机动流：零红色斜坡，地面重近战/精英怪无法徒步追上二楼
        put("single_jump", "Right_GuideStep_95cm", -1360.0, mid_half - 20.0, 0.0)
        put("jump_pad", "Right_EntryJumpPad", -1120.0, mid_half - 180.0, 2.0)
        put("jump_pad", "Right_To2F_JumpPad", 1050.0, y_right_perch, 292.0)
        put("jump_pad", "Mid_FlankJumpPad", 680.0, y_div + 320.0, 2.0)
        put("boost_pad", "Left_ForwardBoostPad", 220.0, y_left_lane, 2.0)
        put("jump_pad", "Left_ExitJumpPad", 1320.0, y_left_lane, 2.0)

    elif mode == "ramp_heavy":
        # 全斜坡连续跑酷流（无 JumpPad，AI 可全层跨高低强追）
        # 右路 0 -> 290cm 入口斜坡（严丝合缝对接 Right_Perch 前沿 X=-997.5）
        put("ramp", "Right_Ramp_0To290", -1301.1, y_right_perch, 0.0, lyaw=0.0, scale=(s_290, ramp_half_w, s_290))
        # 右路 290 -> 580cm 上二楼斜坡（严丝合缝对接 Far_2F_Rim 前沿 X=+1450.0）
        put("ramp", "Right_Ramp_290To580", 1146.4, y_right_perch, 290.0, lyaw=0.0, scale=(s_290, ramp_half_w, s_290))
        # 左路 0 -> 290 -> 580cm 两段斜坡衔接左端视野高台（前沿 X=+1632.5）
        put("ramp", "Left_Ramp1_0To290", 406.4, y_left_lane, 0.0, lyaw=0.0, scale=(s_290, ramp_half_w, s_290))
        put("floor_slab", "Left_MidLanding_290cm", 860.0, y_left_lane, 290.0, scale=(0.76, 0.90, 1.00))
        put("ramp", "Left_Ramp2_290To580", 1328.9, y_left_lane, 290.0, lyaw=0.0, scale=(s_290, ramp_half_w, s_290))
        # 左中二段跳快穿块保留
        put("double_jump", "LeftMid_Step_195cm", 680.0, y_div + 320.0, 0.0, scale=(1.10, 0.75, 1.00))

    # =========================================================================
    # 6. 视觉引导霓虹灯（冷暖对比：左路警戒暖橙 vs 右路推荐品红/冷青）
    # =========================================================================
    if spawn_guiding_neon:
        amber = unreal.LinearColor(1.0, 0.45, 0.08, 1.0)
        magenta = unreal.LinearColor(1.0, 0.12, 0.58, 1.0)
        cyan = unreal.LinearColor(0.10, 0.85, 1.0, 1.0)

        spawned.append(_spawn_neon(
            editor_sub, classes["neon_strip"], "Neon_LeftDanger_Amber", folder_name, to_world,
            -950.0, y_left_wall + 185.0, 240.0, 90.0,
            unreal.NeonColorPreset.NEON_AMBER, amber, 420.0, light_int=1650.0, pitch_offset=-30.0
        ))
        spawned.append(_spawn_neon(
            editor_sub, classes["neon_strip"], "Neon_RightGuide_Magenta", folder_name, to_world,
            -980.0, y_right_perch - 185.0, 220.0, -90.0,
            unreal.NeonColorPreset.HOT_MAGENTA, magenta, 420.0, light_int=1800.0, pitch_offset=-25.0
        ))
        spawned.append(_spawn_neon(
            editor_sub, classes["neon_strip"], "Neon_RightDeck_Cyan", folder_name, to_world,
            950.0, y_right_2f - right_2f_width * 0.45, 510.0, -90.0,
            unreal.NeonColorPreset.CYBER_CYAN, cyan, 480.0, light_int=1700.0, pitch_offset=-35.0
        ))

    # =========================================================================
    # 7. PlayerStart 与遥测记录器检查
    # =========================================================================
    if spawn_player_start:
        put(unreal.PlayerStart, "CSArena_PlayerStart", -2060.0, -240.0 * w, 92.0, lyaw=15.0)

    if spawn_telemetry:
        has_tel = any(
            a and "BP_PlaytestTelemetry" in a.get_class().get_name()
            for a in editor_sub.get_all_level_actors()
        )
        if not has_tel:
            put("telemetry", "CSArena_PlaytestTelemetry", -1950.0, -600.0 * w, 80.0)

    unreal.log(
        f"[CSArena] 参数化战斗房间生成完毕 ({folder_name}): "
        f"清除旧物体={removed} | 新生成={len(spawned)} | "
        f"COVER_DENSITY={d:.2f} (战术掩体={num_tactical_covers}+1引导) | "
        f"LANE_WIDTH_MULT={w:.2f} (左路净宽={left_width:.0f}cm, 中路宽={mid_width_val(mid_half):.0f}cm) | "
        f"VERTICAL_ACCESS={mode} | HAS_ENTRY_CEILING={has_ceil}"
    )
    return spawned


def mid_width_val(mid_half):
    return mid_half * 2.0


def run():
    build_arena()


# UE5 Output Log 执行时 __name__ 为 "builtins" 或 "__main__"，均自动执行；
# 若外部脚本通过 `import build_cs_arena_template as cs` 导入调参，则不触发默认 run()
if __name__ != "build_cs_arena_template":
    run()
