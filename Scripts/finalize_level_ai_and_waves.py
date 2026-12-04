"""
UE 5.8 一键关卡收尾、智能跳跃桥扫描与【按高度分层刷怪】自动布波工具 (finalize_level_ai_and_waves.py)

适用关卡（任意正在打开的关卡均可一键复用）：
- /Game/maps/testMap/t_起伏坡谷_摆件底盘（含 BP_Mod_* 摆件与坡谷地形）
- /Game/maps/testMap/t_回字型1
- 未来通过 UE5 Landscape Sculpting 雕出的任意流畅起伏地形关卡

核心流程：
1. 清理辅助规划标注 (DesignPins_DeleteAfterBuild)，不改动玩家已摆好的地形与 BP_Mod_* 建筑；
2. 驱动 BP_NavLinkAutoBuilder 自动扫描全图高低差边缘与 330cm 断口，批量铺设 BP_SmartNavLink；
3. 自动扫描 RecastNavMesh/场景表面可站立点与头顶净空 (>=245cm 兼容精英怪)，按相对海拔分层：
   - High 高台：高概率出 炮台 / 远程游走；
   - Mid  中台：远程 / 近战 / 少量精英混合；
   - Low  低谷：高概率出 近战追击 / 精英先锋；
4. 按 3 波次递进节奏自动装配 SP_High_* / SP_Mid_* / SP_Low_* 与 BP_EncounterManager。

用法：
- 编辑器一键运行：Tools -> Execute Python Script -> 选择本脚本，随后 Ctrl+S 保存即可开战！
- 无头只读验证：设置环境变量 DRY_RUN_NO_SAVE=1（可选 TARGET_MAP=/Game/...）运行，绝不覆盖磁盘地图。
"""

import math
import os
import random
import sys
import unreal

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
if SCRIPT_DIR not in sys.path:
    sys.path.append(SCRIPT_DIR)

from setup_rooftop1_encounter import (
    BP_ELITE,
    BP_MELEE,
    BP_RANGED,
    BP_TURRET,
    configure_encounter_in_world,
)

# =============================================================================
# 设计师可调参数面板 (按需微调，默认已对齐当前项目手感与 22 怪节奏)
# =============================================================================
CLEANUP_DESIGN_PINS = True
REBUILD_SMART_NAVLINKS = True
DEBUG_DRAW_NAVLINKS = False          # True=运行时显示青色跳跃弧线，False=干净实战画面（编辑器按 P 随时可见）
NAVLINK_MAX_CLIMB_CM = 350.0         # 允许 AI 向上爬跳的最大高差（高于此值留给精英 3D 跳砸 / 跳板，保住制高点价值）
REBUILD_HEIGHT_AWARE_ENCOUNTER = True

RANDOM_SEED = 2026                   # 固定整数可复现；设为 None 则每次运行抽取新的高低点组合与波次配比
TARGET_SPAWN_COUNTS = {
    "High": 3,
    "Mid": 3,
    "Low": 4,
}

# 按高低分层的刷怪权重表：高点出炮台/远程，矮处出近战/精英
TIER_ENEMY_WEIGHTS = {
    "High": [(BP_TURRET, 0.55), (BP_RANGED, 0.45)],
    "Mid":  [(BP_RANGED, 0.45), (BP_MELEE, 0.35), (BP_ELITE, 0.20)],
    "Low":  [(BP_MELEE, 0.65), (BP_ELITE, 0.25), (BP_RANGED, 0.10)],
}

ENCOUNTER_FOLDER = "AutoEncounter_HeightAware"
OLD_ENCOUNTER_FOLDERS = ("SandboxEncounter_Auto", "RooftopEncounter_Auto", ENCOUNTER_FOLDER)

EXCLUDE_ACTOR_KEYWORDS = (
    "border_",
    "guide_",
    "pin_",
    "neon_",
    "floormist",
    "jumppad",
    "boostpad",
    "speedboost",
    "telemetry",
    "horizon",
    "sky",
    "atmo_",
    "envatmo",
    "encountermanager",
)


def _dist2d(a: unreal.Vector, b: unreal.Vector) -> float:
    return math.hypot(a.x - b.x, a.y - b.y)


def _dist3d(a: unreal.Vector, b: unreal.Vector) -> float:
    return math.sqrt((a.x - b.x) ** 2 + (a.y - b.y) ** 2 + (a.z - b.z) ** 2)


def _short_bp_name(bp_path: str) -> str:
    return bp_path.rsplit("/", 1)[-1]


def _get_trace_channel():
    if hasattr(unreal.TraceTypeQuery, "ECC_VISIBILITY"):
        return unreal.TraceTypeQuery.ECC_VISIBILITY
    return unreal.TraceTypeQuery.TRACE_TYPE_QUERY1


def _cleanup_design_pins(actor_sub) -> int:
    removed = 0
    for act in list(actor_sub.get_all_level_actors()):
        if not act:
            continue
        fld = str(act.get_folder_path())
        lbl = act.get_actor_label()
        if fld == "DesignPins_DeleteAfterBuild" or (
            lbl.startswith("Pin_") and (lbl.endswith("_Footprint") or lbl.endswith("_Label"))
        ):
            actor_sub.destroy_actor(act)
            removed += 1
    return removed


def _find_nav_bounds_center_extent(actor_sub):
    nav_vol = None
    for act in actor_sub.get_all_level_actors():
        if isinstance(act, unreal.NavMeshBoundsVolume):
            nav_vol = act
            break
    if nav_vol:
        orig, ext = nav_vol.get_actor_bounds(False)
        return nav_vol, orig, ext

    # 兜底：无 NavMeshBoundsVolume 时统计实体 StaticMesh / Landscape 的包围盒
    min_x = min_y = min_z = 1e9
    max_x = max_y = max_z = -1e9
    found = False
    for act in actor_sub.get_all_level_actors():
        if not act:
            continue
        lbl = act.get_actor_label().lower()
        if any(k in lbl for k in EXCLUDE_ACTOR_KEYWORDS):
            continue
        cls_name = act.get_class().get_name()
        if "Landscape" in cls_name or isinstance(act, (unreal.StaticMeshActor, unreal.TacticalPrefabBase)):
            o, e = act.get_actor_bounds(False)
            if e.x > 6000.0 or e.y > 6000.0:
                continue
            min_x = min(min_x, o.x - e.x)
            max_x = max(max_x, o.x + e.x)
            min_y = min(min_y, o.y - e.y)
            max_y = max(max_y, o.y + e.y)
            min_z = min(min_z, o.z - e.z)
            max_z = max(max_z, o.z + e.z)
            found = True
    if found:
        orig = unreal.Vector((min_x + max_x) * 0.5, (min_y + max_y) * 0.5, (min_z + max_z) * 0.5)
        ext = unreal.Vector(max(600.0, (max_x - min_x) * 0.5), max(600.0, (max_y - min_y) * 0.5), max(400.0, (max_z - min_z) * 0.5 + 200.0))
        return None, orig, ext
    return None, unreal.Vector(0.0, 0.0, 200.0), unreal.Vector(2400.0, 2400.0, 900.0)


def _rebuild_smart_navlinks(actor_sub, nav_orig: unreal.Vector, nav_ext: unreal.Vector) -> int:
    builder = None
    for act in actor_sub.get_all_level_actors():
        if isinstance(act, unreal.DoomNavLinkAutoBuilder):
            builder = act
            break

    if not builder:
        builder_bp = unreal.load_asset("/Game/bps/levelMap/BP_NavLinkAutoBuilder")
        spawn_cls = builder_bp.generated_class() if builder_bp else unreal.DoomNavLinkAutoBuilder
        builder = actor_sub.spawn_actor_from_class(
            spawn_cls,
            nav_orig,
            unreal.Rotator(roll=0.0, pitch=0.0, yaw=0.0),
        )
        builder.set_actor_label("BP_NavLinkAutoBuilder_Auto")

    scan_ext = unreal.Vector(
        max(2400.0, nav_ext.x + 150.0),
        max(2400.0, nav_ext.y + 150.0),
        max(900.0, nav_ext.z + 200.0),
    )
    builder.set_actor_location(nav_orig, False, False)
    builder.set_editor_property("scan_extent", scan_ext)
    builder.set_editor_property("min_climb_height_cm", 70.0)
    builder.set_editor_property("max_climb_height_cm", float(NAVLINK_MAX_CLIMB_CM))
    builder.set_editor_property("max_drop_only_height_cm", 560.0)
    builder.set_editor_property("max_gap_span_cm", 370.0)
    builder.set_editor_property("grid_step_cm", 140.0)
    builder.set_editor_property("min_link_spacing_cm", 280.0)
    builder.auto_scan_and_build_links()

    links = builder.get_editor_property("generated_links")
    for act in actor_sub.get_all_level_actors():
        if isinstance(act, unreal.DoomSmartNavLink):
            act.set_editor_property("draw_debug_runtime", bool(DEBUG_DRAW_NAVLINKS))
    return len(links)


def _is_valid_floor_actor(hit_actor) -> bool:
    if not hit_actor:
        return False
    if isinstance(
        hit_actor,
        (
            unreal.Pawn,
            unreal.DoomSmartNavLink,
            unreal.DoomNavLinkAutoBuilder,
            unreal.TextRenderActor,
            unreal.TargetPoint,
            unreal.Volume,
        ),
    ):
        return False
    lbl = hit_actor.get_actor_label().lower()
    if any(k in lbl for k in EXCLUDE_ACTOR_KEYWORDS):
        return False
    return True


def _is_physics_scene_active(world, actor_sub, sample_pts=None) -> bool:
    trace_chan = _get_trace_channel()
    probe_locs = []
    if sample_pts:
        step_pick = max(1, len(sample_pts) // 8)
        probe_locs.extend(sample_pts[::step_pick][:8])
    for act in actor_sub.get_all_level_actors():
        if len(probe_locs) >= 10:
            break
        if act and isinstance(act, unreal.StaticMeshActor) and _is_valid_floor_actor(act):
            orig, ext = act.get_actor_bounds(False)
            if 50.0 < ext.x < 5000.0:
                probe_locs.append(unreal.Vector(orig.x, orig.y, orig.z + ext.z))

    for pt in probe_locs:
        hit = unreal.SystemLibrary.line_trace_single(
            world,
            unreal.Vector(pt.x, pt.y, pt.z + 120.0),
            unreal.Vector(pt.x, pt.y, pt.z - 120.0),
            trace_chan,
            False,
            [],
            unreal.DrawDebugTrace.NONE,
            True,
        )
        if hit and hit.to_dict().get("blocking_hit", False):
            return True
    return False


def _sample_walkable_from_navmesh(world, actor_sub, nav_orig: unreal.Vector, nav_ext: unreal.Vector, player_start_loc):
    margin_x = min(180.0, nav_ext.x * 0.15)
    margin_y = min(180.0, nav_ext.y * 0.15)
    min_x = nav_orig.x - nav_ext.x + margin_x
    max_x = nav_orig.x + nav_ext.x - margin_x
    min_y = nav_orig.y - nav_ext.y + margin_y
    max_y = nav_orig.y + nav_ext.y - margin_y
    min_z = nav_orig.z - nav_ext.z - 100.0
    max_z = nav_orig.z + nav_ext.z + 250.0

    query_ext = unreal.Vector(90.0, 90.0, 110.0)
    edge_ext = unreal.Vector(25.0, 25.0, 50.0)
    cardinal_offsets = ((55.0, 0.0), (-55.0, 0.0), (0.0, 55.0), (0.0, -55.0))
    seen_buckets = set()
    raw_nav_pts = []

    x = min_x + 80.0
    while x <= max_x - 80.0:
        y = min_y + 80.0
        while y <= max_y - 80.0:
            z = min_z + 100.0
            while z <= max_z:
                proj = unreal.NavigationSystemV1.project_point_to_navigation(
                    world,
                    unreal.Vector(x, y, z),
                    None,
                    None,
                    query_ext,
                )
                if proj is not None:
                    if min_x <= proj.x <= max_x and min_y <= proj.y <= max_y:
                        if not player_start_loc or _dist2d(proj, player_start_loc) >= 750.0:
                            bucket = (int(round(proj.x / 80.0)), int(round(proj.y / 80.0)), int(round(proj.z / 60.0)))
                            if bucket not in seen_buckets:
                                seen_buckets.add(bucket)
                                raw_nav_pts.append(proj)
                z += 200.0
            y += 220.0
        x += 220.0

    # 四向 55cm NavMesh 边缘安全性校验（避开薄墙顶/悬崖刀锋边缘）
    safe_pts = []
    for pt in raw_nav_pts:
        edge_ok = True
        for ox, oy in cardinal_offsets:
            probe = unreal.Vector(pt.x + ox, pt.y + oy, pt.z)
            eproj = unreal.NavigationSystemV1.project_point_to_navigation(world, probe, None, None, edge_ext)
            if eproj is None or _dist2d(eproj, probe) > 35.0 or abs(eproj.z - pt.z) > 45.0:
                edge_ok = False
                break
        if edge_ok:
            safe_pts.append(pt)

    physics_active = _is_physics_scene_active(world, actor_sub, safe_pts)
    if not physics_active:
        unreal.log(f"[FinalizeLevel] NavMesh 主采样就绪：{len(safe_pts)} 个安全点（无头 Commandlet 跳过向上物理净空检测）")
        return safe_pts, False

    trace_chan = _get_trace_channel()
    ignore_actors = [
        act
        for act in actor_sub.get_all_level_actors()
        if act and isinstance(act, (unreal.Pawn, unreal.DoomSmartNavLink, unreal.DoomNavLinkAutoBuilder, unreal.TextRenderActor))
    ]
    filtered = []
    for pt in safe_pts:
        head_hit = unreal.SystemLibrary.line_trace_single(
            world,
            unreal.Vector(pt.x, pt.y, pt.z + 20.0),
            unreal.Vector(pt.x, pt.y, pt.z + 245.0),
            trace_chan,
            False,
            ignore_actors,
            unreal.DrawDebugTrace.NONE,
            True,
        )
        if not (head_hit and head_hit.to_dict().get("blocking_hit", False)):
            filtered.append(pt)

    unreal.log(f"[FinalizeLevel] NavMesh+物理净空采样就绪：{len(filtered)} / {len(safe_pts)} 个有效点")
    return filtered, True


def _sample_walkable_candidates(world, actor_sub, nav_orig: unreal.Vector, nav_ext: unreal.Vector, player_start_loc):
    nav_candidates, physics_active = _sample_walkable_from_navmesh(world, actor_sub, nav_orig, nav_ext, player_start_loc)
    if len(nav_candidates) >= 6:
        return nav_candidates, physics_active

    # 兜底：若新关卡尚未烘焙 NavMesh，则走纯物理射线多层采样
    trace_chan = _get_trace_channel()
    ignore_actors = [
        act
        for act in actor_sub.get_all_level_actors()
        if act and isinstance(act, (unreal.Pawn, unreal.DoomSmartNavLink, unreal.DoomNavLinkAutoBuilder, unreal.TextRenderActor))
    ]

    margin_x = min(180.0, nav_ext.x * 0.15)
    margin_y = min(180.0, nav_ext.y * 0.15)
    min_x = nav_orig.x - nav_ext.x + margin_x
    max_x = nav_orig.x + nav_ext.x - margin_x
    min_y = nav_orig.y - nav_ext.y + margin_y
    max_y = nav_orig.y + nav_ext.y - margin_y
    min_z = nav_orig.z - nav_ext.z - 150.0
    max_z = nav_orig.z + nav_ext.z + 350.0

    step = 240.0
    cardinal_offsets = ((55.0, 0.0), (-55.0, 0.0), (0.0, 55.0), (0.0, -55.0))
    candidates = []

    x = min_x + 80.0
    while x <= max_x - 80.0:
        y = min_y + 80.0
        while y <= max_y - 80.0:
            cur_top_z = max_z
            for _layer in range(4):
                if cur_top_z <= min_z + 120.0:
                    break
                hit = unreal.SystemLibrary.line_trace_single(
                    world,
                    unreal.Vector(x, y, cur_top_z),
                    unreal.Vector(x, y, min_z),
                    trace_chan,
                    False,
                    ignore_actors,
                    unreal.DrawDebugTrace.NONE,
                    True,
                )
                if not hit:
                    break

                hd = hit.to_dict()
                if not hd.get("blocking_hit", False):
                    break

                pt = hd["impact_point"]
                nrm = hd["impact_normal"]
                hit_act = hd.get("hit_actor")
                cur_top_z = pt.z - 75.0

                if nrm.z < 0.78 or not _is_valid_floor_actor(hit_act):
                    continue

                if player_start_loc and _dist2d(pt, player_start_loc) < 750.0:
                    continue

                # 头顶 245cm 净空验证（确保 237.6cm 精英怪出生不卡头/不穿天花板）
                head_hit = unreal.SystemLibrary.line_trace_single(
                    world,
                    unreal.Vector(pt.x, pt.y, pt.z + 20.0),
                    unreal.Vector(pt.x, pt.y, pt.z + 245.0),
                    trace_chan,
                    False,
                    ignore_actors,
                    unreal.DrawDebugTrace.NONE,
                    True,
                )
                if head_hit and head_hit.to_dict().get("blocking_hit", False):
                    continue

                # 四向 55cm 脚底支撑验证（避免把刷怪点塞在薄墙顶或悬崖刀锋边缘）
                edge_safe = True
                for ox, oy in cardinal_offsets:
                    edge_hit = unreal.SystemLibrary.line_trace_single(
                        world,
                        unreal.Vector(pt.x + ox, pt.y + oy, pt.z + 45.0),
                        unreal.Vector(pt.x + ox, pt.y + oy, pt.z - 55.0),
                        trace_chan,
                        False,
                        ignore_actors,
                        unreal.DrawDebugTrace.NONE,
                        True,
                    )
                    if not edge_hit:
                        edge_safe = False
                        break
                    ehd = edge_hit.to_dict()
                    if not ehd.get("blocking_hit", False):
                        edge_safe = False
                        break
                    ept = ehd["impact_point"]
                    enrm = ehd["impact_normal"]
                    if enrm.z < 0.72 or abs(ept.z - pt.z) > 45.0:
                        edge_safe = False
                        break

                if edge_safe:
                    candidates.append(pt)
            y += step
        x += step

    return candidates, physics_active


def _classify_by_elevation(candidates, ref_loc: unreal.Vector):
    zs = sorted(pt.z for pt in candidates)
    n = len(zs)
    base_z = zs[max(0, int(n * 0.20))]
    max_z = zs[min(n - 1, int(n * 0.95))]
    span_z = max_z - base_z

    tiers = {"High": [], "Mid": [], "Low": []}
    if span_z >= 120.0:
        high_cut = base_z + max(170.0, span_z * 0.62)
        mid_cut = base_z + max(65.0, span_z * 0.25)
        for pt in candidates:
            if pt.z >= high_cut:
                tiers["High"].append(pt)
            elif pt.z >= mid_cut:
                tiers["Mid"].append(pt)
            else:
                tiers["Low"].append(pt)
        return tiers, (base_z, max_z, mid_cut, high_cut)

    # 纯平地关卡降级：按距玩家出生点远近切分为前/中/后梯次
    ordered = sorted(candidates, key=lambda p: _dist2d(p, ref_loc))
    k1 = max(1, n // 3)
    k2 = max(k1 + 1, (n * 2) // 3)
    tiers["Low"] = ordered[:k1]
    tiers["Mid"] = ordered[k1:k2]
    tiers["High"] = ordered[k2:]
    return tiers, (base_z, max_z, base_z, base_z)


def _pick_spaced_points(tier_pts, desired_count: int, existing_pts, ref_loc: unreal.Vector, rng: random.Random):
    if not tier_pts or desired_count <= 0:
        return []

    chosen = []
    pool = list(tier_pts)
    rng.shuffle(pool)

    for min_spacing in (420.0, 320.0, 220.0):
        while len(chosen) < desired_count:
            best_pt = None
            best_score = -1e9
            for pt in pool:
                if any(_dist3d(pt, ex) < min_spacing for ex in existing_pts):
                    continue
                if any(_dist3d(pt, c) < min_spacing for c in chosen):
                    continue
                # 优先选择与已选点间距大、且略分散于玩家正面弧区的点
                min_d = min(
                    [_dist3d(pt, ex) for ex in existing_pts]
                    + [_dist3d(pt, c) for c in chosen]
                    + [2000.0]
                )
                score = min(min_d, 1600.0) + rng.uniform(0.0, 180.0) + min(_dist2d(pt, ref_loc), 2800.0) * 0.08
                if score > best_score:
                    best_score = score
                    best_pt = pt
            if not best_pt:
                break
            chosen.append(best_pt)
            pool.remove(best_pt)
        if len(chosen) >= desired_count:
            break

    return chosen


def _weighted_choice(rng: random.Random, weighted_items):
    total = sum(w for _, w in weighted_items)
    r = rng.uniform(0.0, total)
    acc = 0.0
    for item, weight in weighted_items:
        acc += weight
        if r <= acc:
            return item
    return weighted_items[-1][0]


def _pick_tier_fallback(preferred_tier: str, tier_indices: dict):
    fallback_order = {
        "High": ("High", "Mid", "Low"),
        "Mid": ("Mid", "Low", "High"),
        "Low": ("Low", "Mid", "High"),
    }
    for t in fallback_order[preferred_tier]:
        if tier_indices.get(t):
            return t
    return None


def _build_height_aware_waves(tier_indices: dict, rng: random.Random):
    """
    依据高低分层权重表构建 3 波次 22 怪节奏：
    - Wave 1 (6 怪)：低谷/中台热身（禁用精英）
    - Wave 2 (7 怪)：高台炮台/远程压制 + 中低近战包抄
    - Wave 3 (9 怪)：双精英先锋压阵（优先低/中台）+ 高台火力网 + 杂兵群
    """
    wave_specs = [
        {
            "threshold": 2,
            "forced": [],
            "slots": [("Low", False)] * 4 + [("Mid", False)] * 2,
        },
        {
            "threshold": 2,
            "forced": [],
            "slots": [("High", True)] * 3 + [("Mid", True)] * 2 + [("Low", False)] * 2,
        },
        {
            "threshold": 0,
            "forced": [(BP_ELITE, "Low"), (BP_ELITE, "Low")],
            "slots": [("High", True)] * 3 + [("Mid", True)] * 1 + [("Low", False)] * 3,
        },
    ]

    waves_out = []
    summaries = []

    for w_idx, spec in enumerate(wave_specs):
        # 按 (bp_path, actual_tier) 聚合，保证每波内高台权重出的远程/炮台严格刷在高点，绝不串台
        bucket_indices = {}
        bucket_counts = {}

        def _add_unit(bp_path: str, req_tier: str):
            actual_tier = _pick_tier_fallback(req_tier, tier_indices)
            if not actual_tier:
                return
            idx = rng.choice(tier_indices[actual_tier])
            key = (bp_path, actual_tier)
            bucket_counts[key] = bucket_counts.get(key, 0) + 1
            idxs = bucket_indices.setdefault(key, [])
            if idx not in idxs:
                idxs.append(idx)

        for bp_path, req_tier in spec["forced"]:
            _add_unit(bp_path, req_tier)

        for req_tier, allow_elite in spec["slots"]:
            actual_tier = _pick_tier_fallback(req_tier, tier_indices)
            if not actual_tier:
                continue
            weights = [
                (bp, w)
                for bp, w in TIER_ENEMY_WEIGHTS[actual_tier]
                if allow_elite or bp != BP_ELITE
            ]
            if not weights:
                weights = [(BP_MELEE, 1.0)]
            chosen_bp = _weighted_choice(rng, weights)
            _add_unit(chosen_bp, actual_tier)

        groups = []
        tier_rank = {"Low": 0, "Mid": 1, "High": 2}
        summary_parts = []
        for (bp_path, t_name) in sorted(bucket_counts.keys(), key=lambda k: (tier_rank[k[1]], k[0])):
            cnt = bucket_counts[(bp_path, t_name)]
            sp_list = sorted(bucket_indices[(bp_path, t_name)])
            groups.append((bp_path, cnt, sp_list))
            summary_parts.append(f"{_short_bp_name(bp_path)}x{cnt}@{t_name}{sp_list}")

        waves_out.append((spec["threshold"], groups))
        summaries.append(f"Wave{w_idx}: " + ", ".join(summary_parts))

    return waves_out, summaries


def run():
    editor_sub = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

    world = editor_sub.get_editor_world()
    target_map = os.environ.get("TARGET_MAP", "").strip()
    if target_map and (not world or target_map.rsplit("/", 1)[-1] not in world.get_name()):
        unreal.log(f"[FinalizeLevel] 加载目标关卡: {target_map}")
        level_sub.load_level(target_map)
        world = editor_sub.get_editor_world()

    if not world:
        raise RuntimeError("未找到打开中的编辑器 World，请在编辑器打开目标关卡后运行。")

    level_name = world.get_name()
    unreal.log(f"[FinalizeLevel] 开始收尾处理关卡: {level_name}")

    # Stage A: 清理辅助规划标注框
    pins_removed = 0
    if CLEANUP_DESIGN_PINS:
        pins_removed = _cleanup_design_pins(actor_sub)
        unreal.log(f"[FinalizeLevel] Stage A 完成：清理规划标注 Actor = {pins_removed}")

    # 定位边界与玩家出生点
    nav_vol, nav_orig, nav_ext = _find_nav_bounds_center_extent(actor_sub)
    player_start = None
    for act in actor_sub.get_all_level_actors():
        if isinstance(act, unreal.PlayerStart):
            player_start = act
            break
    ps_loc = player_start.get_actor_location() if player_start else nav_orig

    # 提前探测物理场景是否激活（编辑器运行恒为 True；-run=pythonscript 无头 Commandlet 不构建 Chaos 物理体）
    physics_active = _is_physics_scene_active(world, actor_sub)

    # Stage B: 自动扫描并铺设 BP_SmartNavLink
    navlink_count = 0
    if REBUILD_SMART_NAVLINKS:
        navlink_count = _rebuild_smart_navlinks(actor_sub, nav_orig, nav_ext)
        if navlink_count == 0 and not physics_active:
            unreal.log(
                "[FinalizeLevel] Stage B 提示：当前处于无头 Commandlet 模式（Chaos 物理碰撞未初始化），"
                "BP_SmartNavLink 生成数为 0 属正常现象；在 UE5 编辑器 Tools -> Execute Python Script 运行本脚本时将自动扫出全部跳跃桥。"
            )
        else:
            unreal.log(f"[FinalizeLevel] Stage B 完成：自动铺设 BP_SmartNavLink = {navlink_count} 条")

    # Stage C: 按相对高度自动扫描并构建 3 层高低权重遭遇战
    if REBUILD_HEIGHT_AWARE_ENCOUNTER:
        candidates, _ = _sample_walkable_candidates(world, actor_sub, nav_orig, nav_ext, ps_loc if player_start else None)
        if len(candidates) < 3:
            raise RuntimeError(f"扫描到的有效可站立表面过少 ({len(candidates)})，请检查 NavMeshBoundsVolume 覆盖范围与地面碰撞。")

        tiers, z_stats = _classify_by_elevation(candidates, ps_loc)
        base_z, max_z, mid_cut, high_cut = z_stats
        unreal.log(
            f"[FinalizeLevel] Stage C 表面采样={len(candidates)} | BaseZ={base_z:.1f} MidCut={mid_cut:.1f} HighCut={high_cut:.1f} MaxZ={max_z:.1f} | "
            f"候选池 High={len(tiers['High'])} Mid={len(tiers['Mid'])} Low={len(tiers['Low'])}"
        )

        rng = random.Random(RANDOM_SEED) if RANDOM_SEED is not None else random.Random()
        selected_all = []
        tier_indices = {"High": [], "Mid": [], "Low": []}
        spawn_defs = []

        for tier_name in ("High", "Mid", "Low"):
            picks = _pick_spaced_points(
                tiers[tier_name],
                TARGET_SPAWN_COUNTS.get(tier_name, 3),
                selected_all,
                ps_loc,
                rng,
            )
            for idx_in_tier, pt in enumerate(picks):
                yaw_to_player = math.degrees(math.atan2(ps_loc.y - pt.y, ps_loc.x - pt.x))
                spawn_loc = (pt.x, pt.y, pt.z + 95.0)
                label = f"SP_{tier_name}_{idx_in_tier:02d}"
                global_idx = len(spawn_defs)
                spawn_defs.append((label, spawn_loc, yaw_to_player))
                tier_indices[tier_name].append(global_idx)
                selected_all.append(pt)

        waves_cfg, wave_summaries = _build_height_aware_waves(tier_indices, rng)

        # 触发盒居中覆盖除 PlayerStart 贴身 250cm 外的战斗主区域
        trig_ext = (
            max(650.0, nav_ext.x - 280.0),
            max(650.0, nav_ext.y - 120.0),
            max(450.0, nav_ext.z),
        )
        mgr_loc = (nav_orig.x + (220.0 if ps_loc.x < nav_orig.x - 600.0 else 0.0), nav_orig.y, nav_orig.z)

        mgr, sps = configure_encounter_in_world(
            actor_sub=actor_sub,
            spawn_defs=spawn_defs,
            mgr_loc=mgr_loc,
            trigger_extent=trig_ext,
            wave_texts=waves_cfg,
            folder_name=ENCOUNTER_FOLDER,
            remove_static_bots=False,
            extra_cleanup_folders=OLD_ENCOUNTER_FOLDERS,
        )

        out_waves = mgr.get_editor_property("Waves")
        out_sps = mgr.get_editor_property("SpawnPoints")
        unreal.log(
            f"[FinalizeLevel] Stage C 完成：生成 {len(out_sps)} 个高度分级刷怪点 "
            f"(High={len(tier_indices['High'])}, Mid={len(tier_indices['Mid'])}, Low={len(tier_indices['Low'])}), "
            f"波次数={len(out_waves)}"
        )
        for sp in out_sps:
            sl = sp.get_actor_location()
            sr = sp.get_actor_rotation()
            unreal.log(
                f"[FinalizeLevel]   {sp.get_actor_label():12s} loc=({sl.x:7.1f}, {sl.y:7.1f}, {sl.z:6.1f}) rot=(R={sr.roll:.1f}, P={sr.pitch:.1f}, Y={sr.yaw:.1f})"
            )
        for line in wave_summaries:
            unreal.log(f"[FinalizeLevel]   {line}")
        for idx, w in enumerate(out_waves):
            unreal.log(f"[FinalizeLevel]   Serialize Wave[{idx}] = {w.export_text()}")

    if os.environ.get("DRY_RUN_NO_SAVE") == "1":
        unreal.log("[FinalizeLevel] DRY_RUN_NO_SAVE=1，只读验证完成，未修改磁盘关卡文件。")
        return

    try:
        saved = level_sub.save_current_level()
        unreal.log(f"[FinalizeLevel] 已自动保存当前关卡 ({level_name}) -> {saved}")
    except Exception as exc:
        unreal.log_warning(f"[FinalizeLevel] 自动保存跳过（请在编辑器内按 Ctrl+S 保存）: {exc}")


if __name__ == "__main__":
    run()
