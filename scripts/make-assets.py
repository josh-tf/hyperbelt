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

# The belt's own model (scripts/make-model.py writes the sources into assets/).
from pathlib import Path

assets = Path(__file__).resolve().parents[1] / "assets"


def import_task(name, options=None, factory=None):
    task = unreal.AssetImportTask()
    task.filename = str(assets / name)
    task.destination_path = "/Hyperbelt"
    task.automated = True
    task.replace_existing = True
    task.save = True
    if options:
        task.options, task.factory = options, factory
    return task


options = unreal.FbxImportUI()
options.import_mesh = True
options.import_as_skeletal = False
options.mesh_type_to_import = unreal.FBXImportType.FBXIT_STATIC_MESH
options.import_materials = False
options.import_textures = False
options.static_mesh_import_data.combine_meshes = True
options.static_mesh_import_data.auto_generate_collision = False  # the belt has its own collision proxy
options.static_mesh_import_data.generate_lightmap_u_vs = False
tools.import_asset_tasks([import_task("SM_Hyperbelt.obj", options, unreal.FbxFactory()),
                          import_task("T_Hyperbelt_BC.png"), import_task("T_Hyperbelt_MREO.png")])


def load(name):
    asset = unreal.EditorAssetLibrary.load_asset("/Hyperbelt/" + name)
    if asset is None:
        raise RuntimeError("Import failed: " + name)
    return asset


mesh, colour, masks = load("SM_Hyperbelt"), load("T_Hyperbelt_BC"), load("T_Hyperbelt_MREO")
bounds = mesh.get_bounds()
unreal.log("Hyperbelt: mesh origin %s extent %s" % (bounds.origin, bounds.box_extent))
# The spline deform reads distance along the belt from local X, so a rotated import would bend wrongly.
if abs(bounds.origin.x - 100) > 1 or abs(bounds.box_extent.x - 100) > 1 or abs(bounds.box_extent.y - 95) > 1:
    raise RuntimeError("SM_Hyperbelt was imported with the wrong axes")
masks.set_editor_property("srgb", False)
masks.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
unreal.EditorAssetLibrary.save_loaded_asset(masks)

L = unreal.MaterialEditingLibrary
material = tools.create_asset("MI_Hyperbelt", "/Hyperbelt", unreal.MaterialInstanceConstant,
                              unreal.MaterialInstanceConstantFactoryNew())
L.set_material_instance_parent(material, unreal.EditorAssetLibrary.load_asset(
    "/Game/FactoryGame/MasterMaterials/MM_ConveyorBelt"))
L.set_material_instance_texture_parameter_value(material, "BaseColour", colour)
L.set_material_instance_texture_parameter_value(material, "Relf", masks)
L.set_material_instance_scalar_parameter_value(material, "EmissiveStrength", 5.0)
L.set_material_instance_scalar_parameter_value(material, "DefaultOffset", 20.0)  # as Mk.6: where the spline data starts
L.set_material_instance_vector_parameter_value(material, "EmissiveColour", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))
L.update_material_instance(material)
unreal.EditorAssetLibrary.save_loaded_asset(material)
mesh.set_material(0, material)
unreal.EditorAssetLibrary.save_loaded_asset(mesh)

belt = unreal.EditorAssetLibrary.load_asset("/Hyperbelt/Build_Hyperbelt")
unreal.get_default_object(belt.generated_class()).set_editor_property("mMesh", mesh)
unreal.BlueprintEditorLibrary.compile_blueprint(belt)
if not unreal.EditorAssetLibrary.save_loaded_asset(belt):
    raise RuntimeError("Could not save Build_Hyperbelt")
got = unreal.get_default_object(belt.generated_class()).get_editor_property("mMesh")
if got != mesh:
    raise RuntimeError("Build_Hyperbelt did not keep the new mesh")
unreal.log("Hyperbelt: belt model attached")
