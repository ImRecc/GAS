"""
UE 5.8 创建/同步 Buildify 式战术区域刷子蓝图 /Game/bps/levelMap/BP_TacticalZoneBrush
继承自 C++ 类 ATacticalZoneBrush
"""

import unreal

LEVEL_MAP_PKG = "/Game/bps/levelMap"
BP_NAME = "BP_TacticalZoneBrush"
BP_PATH = f"{LEVEL_MAP_PKG}/{BP_NAME}"


def run():
    if unreal.EditorAssetLibrary.does_asset_exist(BP_PATH):
        bp = unreal.EditorAssetLibrary.load_asset(BP_PATH)
        unreal.log(f"[ZoneBrush] 蓝图已存在，跳过覆盖防文件锁: {BP_PATH}")
        return bp

    factory = unreal.BlueprintFactory()
    factory.set_editor_property("parent_class", unreal.TacticalZoneBrush)
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    bp = asset_tools.create_asset(BP_NAME, LEVEL_MAP_PKG, unreal.Blueprint, factory)
    if not bp:
        raise RuntimeError(f"无法创建蓝图: {BP_PATH}")

    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    unreal.EditorAssetLibrary.save_loaded_asset(bp, only_if_is_dirty=False)
    unreal.log(f"[ZoneBrush] 已创建并编译保存蓝图刷子: {BP_PATH}")
    return bp


run()
