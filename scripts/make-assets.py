"""Run inside the CSS Unreal Editor: creates Hyperbelt's Blueprint classes and belt models.

Per tier: a belt and a lift (empty children of the vanilla Mk.6, so they inherit hologram and behaviour), plus a
build menu descriptor and a recipe for each. Speeds, names and recipe products are set at runtime from the settings.
"""
import unreal

TIERS = (1, 2, 3)
tools = unreal.AssetToolsHelpers.get_asset_tools()
base = "/Game/FactoryGame/Buildable/Factory/"


def blueprint(name, parent_class):
    if parent_class is None:
        raise RuntimeError("Missing parent class for " + name)
    factory = unreal.BlueprintFactory()
    factory.set_editor_property("parent_class", parent_class)
    asset = tools.create_asset(name, "/Hyperbelt", unreal.Blueprint, factory)
    if asset is None:
        raise RuntimeError("Could not create " + name)
    unreal.BlueprintEditorLibrary.compile_blueprint(asset)
    if not unreal.EditorAssetLibrary.save_loaded_asset(asset):
        raise RuntimeError("Could not save " + name)
    return asset


for tier in TIERS:
    for part, parent in (("Hyperbelt", "ConveyorBeltMk6/Build_ConveyorBeltMk6"), ("Hyperlift", "ConveyorLiftMk6/Build_ConveyorLiftMk6")):
        blueprint("Build_%sMk%d" % (part, tier), unreal.EditorAssetLibrary.load_blueprint_class(base + parent))
        blueprint("Desc_%sMk%d" % (part, tier), unreal.load_class(None, "/Script/Hyperbelt.HyperbeltDescriptor"))
        blueprint("Recipe_%sMk%d" % (part, tier), unreal.load_class(None, "/Script/Hyperbelt.HyperbeltRecipe"))

# The belt's own model (scripts/make-model.py writes the sources into assets/).
from pathlib import Path

assets = Path(__file__).resolve().parents[1] / "assets"


def import_task(name, options=None, factory=None, destination="/Hyperbelt"):
    task = unreal.AssetImportTask()
    task.filename = str(assets / name)
    task.destination_path = destination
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
tools.import_asset_tasks([import_task("SM_HyperbeltMk%d.obj" % tier, options, unreal.FbxFactory()) for tier in TIERS]
                         + [import_task("T_Hyperbelt_%s_Mk%d.png" % (kind, tier)) for tier in TIERS for kind in ("BC", "MREO")]
                         + [import_task("icons/Icon_%sMk%d.png" % (part, tier), destination="/Hyperbelt/Icons")
                            for tier in TIERS for part in ("Hyperbelt", "Hyperlift")])


def load(name):
    asset = unreal.EditorAssetLibrary.load_asset("/Hyperbelt/" + name)
    if asset is None:
        raise RuntimeError("Import failed: " + name)
    return asset


L = unreal.MaterialEditingLibrary
parent = unreal.EditorAssetLibrary.load_asset("/Game/FactoryGame/MasterMaterials/MM_ConveyorBelt")
for tier in TIERS:
    tier_mesh, masks = load("SM_HyperbeltMk%d" % tier), load("T_Hyperbelt_MREO_Mk%d" % tier)
    bounds = tier_mesh.get_bounds()
    # The spline deform reads distance along the belt from local X, so a rotated import would bend wrongly.
    if abs(bounds.origin.x - 100) > 1 or abs(bounds.box_extent.x - 100) > 1 or not 94 < bounds.box_extent.y < 100:
        raise RuntimeError("SM_HyperbeltMk%d was imported with the wrong axes" % tier)
    masks.set_editor_property("srgb", False)
    masks.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
    unreal.EditorAssetLibrary.save_loaded_asset(masks)
    material = tools.create_asset("MI_HyperbeltMk%d" % tier, "/Hyperbelt", unreal.MaterialInstanceConstant,
                                  unreal.MaterialInstanceConstantFactoryNew())
    L.set_material_instance_parent(material, parent)
    L.set_material_instance_texture_parameter_value(material, "BaseColour", load("T_Hyperbelt_BC_Mk%d" % tier))
    L.set_material_instance_texture_parameter_value(material, "Relf", masks)
    L.set_material_instance_scalar_parameter_value(material, "EmissiveStrength", 5.0)
    L.set_material_instance_scalar_parameter_value(material, "DefaultOffset", 20.0)  # as Mk.6: where the spline data starts
    L.set_material_instance_vector_parameter_value(material, "EmissiveColour", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))
    # The light pattern scrolls faster on higher tiers (the game's Mk.6 uses -0.5).
    L.set_material_instance_vector_parameter_value(material, "ConveyorSpeed", unreal.LinearColor(0.0, -0.5 * tier, 0.0, 1.0))
    L.update_material_instance(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    tier_mesh.set_material(0, material)
    unreal.EditorAssetLibrary.save_loaded_asset(tier_mesh)

    belt = unreal.EditorAssetLibrary.load_asset("/Hyperbelt/Build_HyperbeltMk%d" % tier)
    unreal.get_default_object(belt.generated_class()).set_editor_property("mMesh", tier_mesh)
    unreal.BlueprintEditorLibrary.compile_blueprint(belt)
    if not unreal.EditorAssetLibrary.save_loaded_asset(belt):
        raise RuntimeError("Could not save " + belt.get_name())
    if unreal.get_default_object(belt.generated_class()).get_editor_property("mMesh") != tier_mesh:
        raise RuntimeError(belt.get_name() + " did not keep the new mesh")

    # Build menu icons, rendered by scripts/make-icons.py.
    for part in ("Hyperbelt", "Hyperlift"):
        icon = load("Icons/Icon_%sMk%d" % (part, tier))
        icon.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
        icon.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
        icon.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
        unreal.EditorAssetLibrary.save_loaded_asset(icon)
        descriptor = unreal.EditorAssetLibrary.load_asset("/Hyperbelt/Desc_%sMk%d" % (part, tier))
        defaults = unreal.get_default_object(descriptor.generated_class())
        defaults.set_editor_property("mSmallIcon", icon)
        defaults.set_editor_property("mPersistentBigIcon", icon)
        unreal.BlueprintEditorLibrary.compile_blueprint(descriptor)
        if not unreal.EditorAssetLibrary.save_loaded_asset(descriptor):
            raise RuntimeError("Could not save " + descriptor.get_name())
        if unreal.get_default_object(descriptor.generated_class()).get_editor_property("mSmallIcon") != icon:
            raise RuntimeError(descriptor.get_name() + " did not keep its icon")
unreal.log("Hyperbelt: belt models and icons attached")
