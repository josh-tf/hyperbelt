"""Run inside the CSS Unreal Editor: creates Hyperbelt's two Blueprint classes.

They are empty children of the vanilla Mk.6 belt and lift, so they inherit the game's mesh,
hologram and behaviour. Speed and names are set at runtime from the mod settings.
"""
import unreal

tools = unreal.AssetToolsHelpers.get_asset_tools()
base = "/Game/FactoryGame/Buildable/Factory/"
for name, parent in (
    ("Build_Hyperbelt", base + "ConveyorBeltMk6/Build_ConveyorBeltMk6"),
    ("Build_Hyperlift", base + "ConveyorLiftMk6/Build_ConveyorLiftMk6"),
):
    parent_class = unreal.EditorAssetLibrary.load_blueprint_class(parent)
    if parent_class is None:
        raise RuntimeError("Missing parent Blueprint: " + parent)
    factory = unreal.BlueprintFactory()
    factory.set_editor_property("parent_class", parent_class)
    blueprint = tools.create_asset(name, "/Hyperbelt", unreal.Blueprint, factory)
    if blueprint is None:
        raise RuntimeError("Could not create " + name)
    unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
    if not unreal.EditorAssetLibrary.save_loaded_asset(blueprint):
        raise RuntimeError("Could not save " + name)
    unreal.log("Hyperbelt: created " + name)
