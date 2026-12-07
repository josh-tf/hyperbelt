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
    blueprint("Research_HyperbeltMk%d" % tier, unreal.load_class(None, "/Script/Hyperbelt.HyperbeltSchematic"))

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
                            for tier in TIERS for part in ("Hyperbelt", "Hyperlift")]
                         + [import_task("icons/Icon_HyperbeltResearch.png", destination="/Hyperbelt/Icons")])


def load(name):
    asset = unreal.EditorAssetLibrary.load_asset("/Hyperbelt/" + name)
    if asset is None:
        raise RuntimeError("Import failed: " + name)
    return asset


def ui_icon(name):
    icon = load(name)
    icon.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
    icon.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
    icon.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
    unreal.EditorAssetLibrary.save_loaded_asset(icon)
    return icon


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
        icon = ui_icon("Icons/Icon_%sMk%d" % (part, tier))
        descriptor = unreal.EditorAssetLibrary.load_asset("/Hyperbelt/Desc_%sMk%d" % (part, tier))
        defaults = unreal.get_default_object(descriptor.generated_class())
        defaults.set_editor_property("mSmallIcon", icon)
        defaults.set_editor_property("mPersistentBigIcon", icon)
        unreal.BlueprintEditorLibrary.compile_blueprint(descriptor)
        if not unreal.EditorAssetLibrary.save_loaded_asset(descriptor):
            raise RuntimeError("Could not save " + descriptor.get_name())
        if unreal.get_default_object(descriptor.generated_class()).get_editor_property("mSmallIcon") != icon:
            raise RuntimeError(descriptor.get_name() + " did not keep its icon")

# Lifts keep the vanilla Mk.6 meshes; each tier swaps in recoloured copies of its materials at runtime
# (Hyperbelt.cpp, LoadLiftMaterials). Glow colours match the belts: Mk.1 cyan, Mk.2 amber, Mk.3 magenta.
LIFT_GLOW = {1: (0.1, 1.4, 2.0), 2: (2.0, 0.8, 0.05), 3: (2.0, 0.1, 1.6)}
for tier in TIERS:
    for kind, vanilla, scale in (("Mid", base + "ConveyorLiftMk6/Material/MI_ConveyorLiftMid_Mk6", 1.0 + 0.5 * tier),
                                 ("End", base + "ConveyorLiftMk1/Material/MI_ConveyorLift", 0.6 + 0.2 * tier)):
        material = tools.create_asset("MI_Hyperlift%sMk%d" % (kind, tier), "/Hyperbelt", unreal.MaterialInstanceConstant,
                                      unreal.MaterialInstanceConstantFactoryNew())
        L.set_material_instance_parent(material, unreal.EditorAssetLibrary.load_asset(vanilla))
        r, g, b = (c * scale for c in LIFT_GLOW[tier])
        L.set_material_instance_vector_parameter_value(material, "Emissive Color", unreal.LinearColor(r, g, b, 1.0))
        L.update_material_instance(material)
        if not unreal.EditorAssetLibrary.save_loaded_asset(material):
            raise RuntimeError("Could not save " + material.get_name())

# Lift trim (collars and rails, scripts/make-model.py), added around each lift section at runtime. Its material is the
# tier's lift material with the trim's own textures, so it glows in the same colour and takes the lift's paint.
tools.import_asset_tasks([import_task("SM_HyperliftTrimMk%d.obj" % tier, options, unreal.FbxFactory()) for tier in TIERS]
                         + [import_task("T_HyperliftTrim_%s_Mk%d.png" % (kind, tier)) for tier in TIERS
                            for kind in ("BC", "Refl", "AOMasks")]
                         + [import_task("T_HyperliftTrim_N.png")])
normal = load("T_HyperliftTrim_N")
normal.set_editor_property("srgb", False)
normal.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
unreal.EditorAssetLibrary.save_loaded_asset(normal)
for tier in TIERS:
    textures = {"Albedo": load("T_HyperliftTrim_BC_Mk%d" % tier), "ReflectionMap": load("T_HyperliftTrim_Refl_Mk%d" % tier),
                "AOMasks": load("T_HyperliftTrim_AOMasks_Mk%d" % tier), "Normal": normal}
    for name in ("ReflectionMap", "AOMasks"):
        textures[name].set_editor_property("srgb", False)
        textures[name].set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
    for texture in textures.values():
        texture.set_editor_property("filter", unreal.TextureFilter.TF_NEAREST)
        unreal.EditorAssetLibrary.save_loaded_asset(texture)
    material = tools.create_asset("MI_HyperliftTrimMk%d" % tier, "/Hyperbelt", unreal.MaterialInstanceConstant,
                                  unreal.MaterialInstanceConstantFactoryNew())
    L.set_material_instance_parent(material, load("MI_HyperliftMidMk%d" % tier))
    for name, texture in textures.items():
        L.set_material_instance_texture_parameter_value(material, name, texture)
    L.update_material_instance(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    trim = load("SM_HyperliftTrimMk%d" % tier)
    extent = trim.get_bounds().box_extent
    if not (0.5 < extent.x < 0.6 and 0.5 < extent.y < 0.6):
        raise RuntimeError("SM_HyperliftTrimMk%d was imported with the wrong size or axes: %s" % (tier, extent))
    trim.set_material(0, material)
    if not unreal.EditorAssetLibrary.save_loaded_asset(trim):
        raise RuntimeError("Could not save SM_HyperliftTrimMk%d" % tier)

# The MAM research tree: three nodes in a column, Mk.1 at the top, each leading to the next.
# The node data is a Blueprint struct, so it is filled in from text with the game's own field names.
X, Y = "X_2_3FF107F84D30EB52DD50898C7D2CAD67", "Y_4_F18C5B824136D7759146338CAA496F0A"


def coordinate(row):
    return "(%s=3,%s=%d)" % (X, Y, row)


tree = blueprint("ResearchTree_Hyperbelt", unreal.FGResearchTree)
tree_class = tree.generated_class()
tree_defaults = unreal.get_default_object(tree_class)
node_class = unreal.EditorAssetLibrary.load_blueprint_class("/Game/FactoryGame/Schematics/Research/BPD_ResearchTreeNode")
nodes = []
for tier in TIERS:
    row = tier - 1
    data = ["Schematic_27_3663A42446FDB4387D0C81AFC23E225B=\"/Script/Engine.BlueprintGeneratedClass'/Hyperbelt/Research_HyperbeltMk%d.Research_HyperbeltMk%d_C'\"" % (tier, tier),
            "Coordinates_23_5A3DE6C040C7026EDEA49E9CE8612292=" + coordinate(row)]
    if row > 0:
        data.append("Parents_20_7A099B96409362536B743BA1CC77C234=(%s)" % coordinate(row - 1))
    if tier < len(TIERS):
        data.append("ChildrenAndRoads_34_758C9E0D4F09DAF4BBAD309358952A0A=((%s, (Points_10_9533B9104470D8E053E7ACA5C4C9F865=(%s))))"
                    % (coordinate(row + 1), coordinate(row + 1)))
    node = unreal.new_object(node_class, outer=tree_defaults, name="HyperbeltNodeMk%d" % tier)
    struct = node.get_editor_property("mNodeDataStruct")
    struct.import_text("(" + ",".join(data) + ")")
    node.set_editor_property("mNodeDataStruct", struct)
    if "Research_HyperbeltMk%d" % tier not in node.get_editor_property("mNodeDataStruct").export_text():
        raise RuntimeError("Research node Mk.%d did not take its data" % tier)
    nodes.append(node)
unreal.FGResearchTree.set_nodes(tree_class, nodes)
brush = unreal.SlateBrush()
brush.set_editor_property("resource_object", ui_icon("Icons/Icon_HyperbeltResearch"))
size = unreal.DeprecateSlateVector2D()
size.set_editor_property("x", 256.0)
size.set_editor_property("y", 256.0)
brush.set_editor_property("image_size", size)
tree_defaults.set_editor_property("mResearchTreeIcon", brush)
for name, text in (("mDisplayName", "Hyperbelt"), ("mPreUnlockDisplayName", "Hyperbelt"),
                   ("mPreUnlockDescription", "Conveyor belts and lifts far faster than Mk.6."),
                   ("mPostUnlockDescription", "Conveyor belts and lifts far faster than Mk.6. Speeds are set per save under Session Settings in the pause menu.")):
    tree_defaults.set_editor_property(name, text)
unreal.BlueprintEditorLibrary.compile_blueprint(tree)
if not unreal.EditorAssetLibrary.save_loaded_asset(tree):
    raise RuntimeError("Could not save the research tree")
if len(unreal.FGResearchTree.get_nodes(tree.generated_class())) != len(TIERS):
    raise RuntimeError("The research tree lost its nodes")
unreal.log("Hyperbelt: belt models, icons and research tree attached")
