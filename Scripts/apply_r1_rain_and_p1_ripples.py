"""
UE 5.8 雨夜细雨丝 (R1) + 水洼涟漪 (P1) 一键救援与实装脚本 (apply_r1_rain_and_p1_ripples.py)

关键修复说明：
1. 移除了导致 UE5 Output Log 静默不执行的 `if __name__ == "__main__":` 门禁，粘贴即刻执行 `run()`！
2. 解决 T_Flare 亮斑过小被 TAA 抹除导致“看不见雨”的问题：
   - 重建 M_RainStreak_Sprite 为满铺软胶囊程序化渐变（TwoSided + Unlit + Translucent，亮度 0.78 < 0.8 不泛白）；
   - 将 NS_RainStreaks 调为 2.8cm x 85cm、SpawnRate=1600，并在中庭/天桥霓虹光区额外布置 3 处环境雨区（站暗处往外看也能看到霓虹光柱里的雨丝！）。
3. 解决水洼没涟漪问题：
   - 强化 MF_RainPuddleRipples 波纹法线斜率并将 MPC_RainWeather 默认强度提至 0.90；
   - 幂等接入 M_CyberCleanAsphalt_v5（仅乘水洼遮罩 Multiply_33）与 M_Decal_Puddle_v2 并强制重编译。

运行方式（UE5 编辑器底部 Output Log 左侧切到 "Python"）：
exec(open(r"D:/UE5/GAS/Scripts/apply_r1_rain_and_p1_ripples.py", encoding="utf-8").read())
"""

import json
import unreal


mel = unreal.MaterialEditingLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
nts = unreal.get_default_object(unreal.NiagaraToolset_System)

ENV_FOLDER = "EnvAtmo_Auto"
ENV_TAG = "EnvAtmo_Auto"

PLAYER_BP_PATH = "/Game/bps/BP_PlayerCharacter"
PROFILE_DA_PATH = "/Game/bps/levelMap/DA_RainNight_Profile_V2"
RAIN_STREAKS_NS_PATH = "/Game/Core/VFX/NS_RainStreaks"
CYBER_MOTES_NS_PATH = "/Game/Core/VFX/NS_CyberMotes"
MPC_PATH = "/Game/Core/VFX/MPC_RainWeather"
RIPPLE_MF_PATH = "/Game/Core/VFX/MF_RainPuddleRipples"
ASPHALT_MAT_PATH = "/Game/customMaterials/CleanGround/v5/M_CyberCleanAsphalt_v5"
PUDDLE_DECAL_MAT_PATH = "/Game/customMaterials/Decals/M_Decal_Puddle_v2"

TYPE_FLOAT = '(ClassStructOrEnum="/Script/CoreUObject.ScriptStruct\'/Script/Niagara.NiagaraFloat\'",UnderlyingType=2)'
TYPE_VEC2 = '(ClassStructOrEnum="/Script/CoreUObject.ScriptStruct\'/Script/CoreUObject.Vector2f\'",UnderlyingType=2)'
TYPE_VEC3 = '(ClassStructOrEnum="/Script/CoreUObject.ScriptStruct\'/Script/CoreUObject.Vector3f\'",UnderlyingType=2)'
TYPE_COLOR = '(ClassStructOrEnum="/Script/CoreUObject.ScriptStruct\'/Script/CoreUObject.LinearColor\'",UnderlyingType=2)'


def _wire(src, src_out, dst, dst_in):
    if not mel.connect_material_expressions(src, src_out, dst, dst_in):
        raise RuntimeError(f"材质连线失败: {type(src).__name__}.{src_out!r} -> {type(dst).__name__}.{dst_in!r}")


def _wire_prop(src, src_out, prop):
    if not mel.connect_material_property(src, src_out, prop):
        raise RuntimeError(f"材质主节点连线失败: {type(src).__name__}.{src_out!r} -> {prop}")


def _const(mat, val, x, y):
    e = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, x, y)
    e.set_editor_property("r", val)
    return e


def _rebuild_rain_streak_material():
    rmat_path = "/Game/Core/VFX/M_RainStreak_Sprite"
    if unreal.EditorAssetLibrary.does_asset_exist(rmat_path):
        rmat = unreal.EditorAssetLibrary.load_asset(rmat_path)
        mel.delete_all_material_expressions(rmat)
    else:
        rmat = asset_tools.create_asset("M_RainStreak_Sprite", "/Game/Core/VFX", unreal.Material, unreal.MaterialFactoryNew())

    rmat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    rmat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    rmat.set_editor_property("two_sided", True)
    mel.set_material_usage(rmat, unreal.MaterialUsage.MATUSAGE_NIAGARA_SPRITES)

    # 满铺软胶囊遮罩（不依赖外部小亮点贴图，杜绝 sub-pixel 被 TAA 抹掉）
    uv = mel.create_material_expression(rmat, unreal.MaterialExpressionTextureCoordinate, -1000, 0)

    def _axis_profile(is_u, exp_val, y_off):
        cm = mel.create_material_expression(rmat, unreal.MaterialExpressionComponentMask, -820, y_off)
        cm.set_editor_property("r", is_u)
        cm.set_editor_property("g", not is_u)
        _wire(uv, "", cm, "")

        sub = mel.create_material_expression(rmat, unreal.MaterialExpressionSubtract, -660, y_off)
        _wire(cm, "", sub, "A")
        _wire(_const(rmat, 0.5, -820, y_off + 70), "", sub, "B")

        ab = mel.create_material_expression(rmat, unreal.MaterialExpressionAbs, -520, y_off)
        _wire(sub, "", ab, "")

        mul2 = mel.create_material_expression(rmat, unreal.MaterialExpressionMultiply, -380, y_off)
        _wire(ab, "", mul2, "A")
        _wire(_const(rmat, 2.0, -520, y_off + 70), "", mul2, "B")

        om = mel.create_material_expression(rmat, unreal.MaterialExpressionOneMinus, -240, y_off)
        _wire(mul2, "", om, "")

        sat = mel.create_material_expression(rmat, unreal.MaterialExpressionSaturate, -100, y_off)
        _wire(om, "", sat, "")

        pw = mel.create_material_expression(rmat, unreal.MaterialExpressionPower, 40, y_off)
        _wire(sat, "", pw, "Base")
        _wire(_const(rmat, exp_val, -100, y_off + 70), "", pw, "Exp")
        return pw

    prof_u = _axis_profile(True, 1.4, -80)
    prof_v = _axis_profile(False, 1.1, 140)
    capsule = mel.create_material_expression(rmat, unreal.MaterialExpressionMultiply, 200, 20)
    _wire(prof_u, "", capsule, "A")
    _wire(prof_v, "", capsule, "B")

    pcol = mel.create_material_expression(rmat, unreal.MaterialExpressionParticleColor, 40, -280)

    tint = mel.create_material_expression(rmat, unreal.MaterialExpressionVectorParameter, 40, -440)
    tint.set_editor_property("parameter_name", "RainTint")
    tint.set_editor_property("default_value", unreal.LinearColor(0.65, 0.88, 1.0, 1.0))

    bright = mel.create_material_expression(rmat, unreal.MaterialExpressionScalarParameter, 240, -400)
    bright.set_editor_property("parameter_name", "RainBrightness")
    bright.set_editor_property("default_value", 0.78)  # 压在 < 0.8 防泛白，同时保证暗部清晰可见

    alpha_p = mel.create_material_expression(rmat, unreal.MaterialExpressionScalarParameter, 240, 220)
    alpha_p.set_editor_property("parameter_name", "RainAlpha")
    alpha_p.set_editor_property("default_value", 0.85)

    em1 = mel.create_material_expression(rmat, unreal.MaterialExpressionMultiply, 260, -280)
    _wire(pcol, "RGB", em1, "A")
    _wire(tint, "RGB", em1, "B")

    em2 = mel.create_material_expression(rmat, unreal.MaterialExpressionMultiply, 440, -280)
    _wire(em1, "", em2, "A")
    _wire(bright, "", em2, "B")

    op1 = mel.create_material_expression(rmat, unreal.MaterialExpressionMultiply, 360, 40)
    _wire(capsule, "", op1, "A")
    _wire(pcol, "A", op1, "B")

    op2 = mel.create_material_expression(rmat, unreal.MaterialExpressionMultiply, 520, 80)
    _wire(op1, "", op2, "A")
    _wire(alpha_p, "", op2, "B")

    _wire_prop(em2, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    _wire_prop(op2, "", unreal.MaterialProperty.MP_OPACITY)
    mel.recompile_material(rmat)
    unreal.EditorAssetLibrary.save_loaded_asset(rmat, only_if_is_dirty=False)

    mi_path = "/Game/Core/VFX/MI_RainStreak_Default"
    mi = unreal.EditorAssetLibrary.load_asset(mi_path)
    if mi:
        mel.set_material_instance_parent(mi, rmat)
        mel.set_material_instance_scalar_parameter_value(mi, "RainBrightness", 0.78)
        mel.set_material_instance_scalar_parameter_value(mi, "RainAlpha", 0.85)
        mel.set_material_instance_vector_parameter_value(mi, "RainTint", unreal.LinearColor(0.65, 0.88, 1.0, 1.0))
        mel.update_material_instance(mi)
        unreal.EditorAssetLibrary.save_loaded_asset(mi, only_if_is_dirty=False)
    unreal.log("[Rescue] 已重建满铺软胶囊雨丝材质 M_RainStreak_Sprite + MI_RainStreak_Default")


def _tune_rain_niagara_and_spawn_plaza_rain():
    rain_sys = unreal.EditorAssetLibrary.load_asset(RAIN_STREAKS_NS_PATH)
    if not rain_sys:
        raise RuntimeError(f"未找到 {RAIN_STREAKS_NS_PATH}")

    def _uv(name, t_str, v_str):
        u = unreal.NiagaraExt_UserVariable()
        u.import_text(f'(Name="{name}",Type={t_str},DefaultValue={v_str})')
        return u

    nts.call_method("AddUserVariables", args=(rain_sys, [
        _uv("SpawnRate", TYPE_FLOAT, "(/Script/Niagara.NiagaraFloat=(Value=1600.0))"),
        _uv("RainColor", TYPE_COLOR, "(/Script/CoreUObject.LinearColor=(R=0.68,G=0.90,B=1.0,A=0.78))"),
        _uv("BoxSize", TYPE_VEC3, "(/Script/CoreUObject.Vector3f=(X=1600.0,Y=1600.0,Z=950.0))"),
        _uv("RainVelocity", TYPE_VEC3, "(/Script/CoreUObject.Vector3f=(X=260.0,Y=0.0,Z=-2100.0))"),
        _uv("Lifetime", TYPE_FLOAT, "(/Script/Niagara.NiagaraFloat=(Value=0.80))"),
        _uv("StreakSize", TYPE_VEC2, "(/Script/CoreUObject.Vector2f=(X=2.8,Y=85.0))"),
    ]))
    unreal.EditorAssetLibrary.save_loaded_asset(rain_sys, only_if_is_dirty=False)

    # 在当前关卡中庭/天桥霓虹区布置 3 处环境雨幕粒子（让你站在屋檐暗处往外看也能看到光柱里的雨！）
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if world:
        editor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
        for a in list(editor_sub.get_all_level_actors()):
            if a and a.get_actor_label().startswith("EnvAtmo_RainZone_"):
                editor_sub.destroy_actor(a)

        zones = [
            ("EnvAtmo_RainZone_01_Center", unreal.Vector(0.0, 0.0, 520.0)),
            ("EnvAtmo_RainZone_02_EastNeon", unreal.Vector(900.0, -100.0, 520.0)),
            ("EnvAtmo_RainZone_03_WestPlaza", unreal.Vector(-800.0, 200.0, 520.0)),
        ]
        for label, loc in zones:
            actor = editor_sub.spawn_actor_from_class(unreal.NiagaraActor, loc, unreal.Rotator(0.0, 0.0, 0.0))
            actor.set_actor_label(label)
            actor.set_folder_path(ENV_FOLDER)
            tags = list(actor.tags)
            if ENV_TAG not in tags:
                tags.append(ENV_TAG)
                actor.tags = tags
            nc = actor.get_component_by_class(unreal.NiagaraComponent)
            if nc:
                nc.set_asset(rain_sys)
                nc.set_cast_shadow(False)
                nc.set_variable_float("SpawnRate", 1400.0)
                nc.set_variable_vec3("BoxSize", unreal.Vector(2400.0, 2400.0, 1000.0))
                nc.set_variable_vec2("StreakSize", unreal.Vector2D(3.0, 90.0))
                nc.activate(True)
        unreal.log("[Rescue] 已在中庭与霓虹区布置 3 处 EnvAtmo_RainZone_* 环境雨区")


def _boost_mpc_and_ripples():
    mpc = unreal.EditorAssetLibrary.load_asset(MPC_PATH)
    if mpc:
        def _sp(name, val):
            p = unreal.CollectionScalarParameter()
            p.set_editor_property("parameter_name", name)
            p.set_editor_property("default_value", val)
            return p

        mpc.set_editor_property("scalar_parameters", [
            _sp("RainRippleEnable", 1.0),
            _sp("RainRippleIntensity", 0.90),
            _sp("RainRippleSpeed", 2.0),
            _sp("RainRippleDensity", 0.022),
        ])
        unreal.EditorAssetLibrary.save_loaded_asset(mpc, only_if_is_dirty=False)

    mf = unreal.EditorAssetLibrary.load_asset(RIPPLE_MF_PATH)
    if mf:
        for e in mel.get_material_function_expressions(mf):
            if isinstance(e, unreal.MaterialExpressionCustom):
                e.set_editor_property("code", """
if (Enable < 0.01 || PuddleMask < 0.01 || Intensity < 0.001)
{
    return BaseNormal;
}
float2 uvBase = WorldPosXY * max(Density, 0.001);
float2 accumN = float2(0.0, 0.0);
for (int layer = 0; layer < 2; ++layer)
{
    float2 offset = (layer == 0) ? float2(0.0, 0.0) : float2(37.4, 19.8);
    float scaleL = (layer == 0) ? 1.0 : 1.45;
    float2 p = uvBase * scaleL + offset;
    float2 cell = floor(p);
    float2 f = frac(p);
    float h1 = frac(sin(dot(cell, float2(127.1, 311.7))) * 43758.5453);
    float h2 = frac(sin(dot(cell, float2(269.5, 183.3))) * 43758.5453);
    float h3 = frac(sin(dot(cell, float2(419.2, 371.9))) * 43758.5453);
    float2 center = float2(0.22, 0.22) + 0.56 * float2(h1, h2);
    float t = frac(Time * Speed * (0.85 + 0.3 * h3) + h3);
    float2 diff = f - center;
    float d = length(diff);
    float radius = t * 0.46;
    float env = (1.0 - t) * smoothstep(0.0, 0.06, t);
    float wave = cos((d - radius) * 48.0) * exp(-abs(d - radius) * 14.0) * env * 2.4;
    float2 dir = diff / max(d, 0.0005);
    accumN += dir * wave;
}
float weight = saturate(PuddleMask) * saturate(Enable) * Intensity;
return normalize(BaseNormal + float3(accumN * weight, 0.0));
""".strip())
        mel.update_material_function(mf)
        unreal.EditorAssetLibrary.save_loaded_asset(mf, only_if_is_dirty=False)
    return mf


def _has_ripple_call(mat, mf):
    for e in mel.get_material_expressions(mat):
        if isinstance(e, unreal.MaterialExpressionMaterialFunctionCall):
            if e.get_editor_property("material_function") == mf:
                return True
    return False


def _splice_ripples_into_material(mat_path, mf, mask_expr_name=None):
    mat = unreal.EditorAssetLibrary.load_asset(mat_path)
    if not mat:
        raise RuntimeError(f"无法加载材质: {mat_path}")

    if _has_ripple_call(mat, mf):
        mel.recompile_material(mat)
        unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
        unreal.log(f"[Rescue] 已重编译更新水洼涟漪材质: {mat_path}")
        return

    norm_src = mel.get_material_property_input_node(mat, unreal.MaterialProperty.MP_NORMAL)
    norm_out = mel.get_material_property_input_node_output_name(mat, unreal.MaterialProperty.MP_NORMAL)
    if not norm_src:
        raise RuntimeError(f"{mat_path} 的 MP_NORMAL 未连接源节点！")

    call_node = mel.create_material_expression(mat, unreal.MaterialExpressionMaterialFunctionCall, 520, 260)
    call_node.set_material_function(mf)
    _wire(norm_src, norm_out, call_node, "BaseNormal")

    if mask_expr_name:
        mask_node = None
        for e in mel.get_material_expressions(mat):
            if e.get_name() == mask_expr_name:
                mask_node = e
                break
        if not mask_node:
            raise RuntimeError(f"在 {mat_path} 中未找到水洼遮罩节点 {mask_expr_name}")
        _wire(mask_node, "", call_node, "PuddleMask")
    else:
        c1 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 340, 340)
        c1.set_editor_property("r", 1.0)
        _wire(c1, "", call_node, "PuddleMask")

    _wire_prop(call_node, "Result", unreal.MaterialProperty.MP_NORMAL)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
    unreal.log(f"[Rescue] 已将 MF_RainPuddleRipples 接入并编译保存: {mat_path}")


def _update_profile_and_player():
    da = unreal.EditorAssetLibrary.load_asset(PROFILE_DA_PATH)
    if da:
        da.set_editor_property("enable_rain_curtain", False)
        da.set_editor_property("enable_rain_streaks", True)
        da.set_editor_property("enable_cyber_motes", True)
        da.set_editor_property("rain_streaks_spawn_rate", 1600.0)
        da.set_editor_property("rain_streaks_color", unreal.LinearColor(0.68, 0.90, 1.0, 0.78))
        unreal.EditorAssetLibrary.save_loaded_asset(da, only_if_is_dirty=False)

    bp_pc = unreal.EditorAssetLibrary.load_asset(PLAYER_BP_PATH)
    rain_ns = unreal.EditorAssetLibrary.load_asset(RAIN_STREAKS_NS_PATH)
    motes_ns = unreal.EditorAssetLibrary.load_asset(CYBER_MOTES_NS_PATH)
    if not bp_pc or not rain_ns:
        raise RuntimeError(f"缺少资产: bp_pc={bp_pc}, rain_ns={rain_ns}")

    gen_cls = bp_pc.generated_class()
    cdo = unreal.get_default_object(gen_cls)
    cdo.set_editor_property("enable_rain_curtain", False)
    cdo.set_editor_property("enable_cyber_motes", True)
    cdo.set_editor_property("enable_rain_streaks", True)
    if da:
        cdo.set_editor_property("rain_night_profile", da)

    rain_comp = cdo.get_editor_property("rain_streaks_vfx")
    if rain_comp:
        rain_comp.set_asset(rain_ns)
        rain_comp.set_editor_property("auto_activate", False)
        rain_comp.set_cast_shadow(False)
        rain_comp.set_relative_location(unreal.Vector(220.0, 0.0, 240.0), False, False)

    motes_comp = cdo.get_editor_property("cyber_motes_vfx")
    if motes_comp and motes_ns:
        motes_comp.set_asset(motes_ns)

    for curtain_prop in ["rain_curtain_inner_mesh", "rain_curtain_outer_mesh"]:
        mc = cdo.get_editor_property(curtain_prop)
        if mc:
            mc.set_visibility(False)
            mc.set_hidden_in_game(True)

    unreal.BlueprintEditorLibrary.compile_blueprint(bp_pc)
    unreal.EditorAssetLibrary.save_loaded_asset(bp_pc, only_if_is_dirty=False)
    unreal.log("[Rescue] BP_PlayerCharacter 已更新保存：随身雨丝 + 保留小方块浮尘！")


def run():
    _rebuild_rain_streak_material()
    _tune_rain_niagara_and_spawn_plaza_rain()
    mf = _boost_mpc_and_ripples()
    _update_profile_and_player()
    _splice_ripples_into_material(ASPHALT_MAT_PATH, mf, mask_expr_name="MaterialExpressionMultiply_33")
    _splice_ripples_into_material(PUDDLE_DECAL_MAT_PATH, mf, mask_expr_name=None)
    unreal.log("[Rescue] 一键救援全部完成！直接进 PIE 即可看到细雨丝与水洼涟漪！")


# 注意：直接调用 run()，不要写 if __name__ == "__main__":（UE5 Output Log 中 __name__ 不是 __main__）
run()
