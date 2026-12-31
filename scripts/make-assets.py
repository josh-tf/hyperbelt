"""Run inside the CSS Unreal Editor: creates Hyperbelt's Blueprint classes and belt models.

Per tier: a belt and a lift (empty children of the vanilla Mk.6, so they inherit hologram and behaviour), plus a
build menu descriptor and a recipe for each. Speeds, names and recipe products are set at runtime from the settings.
"""
from pathlib import Path

import unreal

TIERS = (1, 2, 3, 4, 5, 6, 7)  # Mk.1 to Mk.6, then the Flux as 7 (named at runtime)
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

# The belt and lift models: the game's Mk.6 ones with our lights (scripts/make-lift.py writes them into
# assets/derived), and the small textures for those lights (scripts/make-model.py).

def table_text(key):
    """Translatable text from the string table Hyperbelt.cpp registers; a plain Python string would stay English."""
    text = unreal.TextLibrary.text_from_string_table("Hyperbelt", key)
    if not text.is_from_string_table() or "MISSING" in str(text):
        raise RuntimeError("No string table entry " + key)
    return text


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
options.static_mesh_import_data.normal_import_method = unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS
tools.import_asset_tasks([import_task("derived/SM_HyperbeltMk%d.obj" % tier, options, unreal.FbxFactory()) for tier in TIERS]
                         + [import_task("T_Hyperbelt_%s_Mk%d.png" % (kind, tier)) for tier in TIERS for kind in ("BC", "MREO")]
                         + [import_task("derived/T_HyperbeltFrame_BC_Mk%d.png" % tier) for tier in TIERS]
                         + [import_task("icons/Icon_%sMk%d.png" % (part, tier), destination="/Hyperbelt/Icons")
                            for tier in TIERS for part in ("Hyperbelt", "Hyperlift")]
                         + [import_task("icons/Icon_HyperbeltResearch.png", destination="/Hyperbelt/Icons"),
                            import_task("icons/T_HyperCategory_128.png", destination="/Hyperbelt/Icons"),
                            import_task("T_HyperbeltUI_Plate.png", destination="/Hyperbelt/UI")])


def load(name):
    asset = unreal.EditorAssetLibrary.load_asset("/Hyperbelt/" + name)
    if asset is None:
        raise RuntimeError("Import failed: " + name)
    return asset


def ui_icon(name):
    icon = load(name)
    icon.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
    icon.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
    # Mips, as the game's own icons have: the build menu draws them at about 85 px, and without mips they look jagged.
    icon.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
    icon.set_editor_property("never_stream", True)
    unreal.EditorAssetLibrary.save_loaded_asset(icon)
    return icon


ui_icon("Icons/T_HyperCategory_128")  # the shared Hyper build menu tab
ui_icon("UI/T_HyperbeltUI_Plate")  # the Flux speed window's panel (Hyperbelt/Resources/SFUIKIT-NOTICE.md)
L = unreal.MaterialEditingLibrary
parent = unreal.EditorAssetLibrary.load_asset("/Game/FactoryGame/MasterMaterials/MM_ConveyorBelt")
# The game's Mk.6 belt materials, recoloured per tier: the frame's light slot (EmissiveColour, and its colour texture
# from scripts/make-frame.py) and the translucent power strip's BeltColor (blue on the game's).
BELT_FRAME = base + "ConveyorBeltMk6/Material/MI_ConveyorBelt_Mk6_01"
BELT_STRIP = base + "ConveyorBeltMk6/Material/MI_ConveyorBelt_PowerStrip_MK6_01"
LIFT_GLOW = {1: (0.03, 0.65, 1.0), 2: (1.0, 0.38, 0.02), 3: (1.0, 0.02, 0.7), 4: (0.06, 1.0, 0.1), 5: (1.0, 0.045, 0.027),
             6: (0.3, 0.1, 1.0), 7: (0.8, 0.8, 0.8)}  # linear; the sRGB tier colours


def add_length_uv(mesh, name):
    """The second UV set: U runs 0 to 1 along the segment and V across it, as on the game's belt. The build effect reads
    how far along the belt a pixel is from it; without it a belt appears a whole segment at a time. OBJ holds only one set."""
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem) or unreal.new_object(unreal.StaticMeshEditorSubsystem)
    box = mesh.get_bounding_box()
    height = box.max.z - box.min.z
    # The planar mapping takes U from Z after the rotation (pitch 90 turns X into Z) and divides by the mesh's own size.
    if not editor.add_uv_channel(mesh, 0) or not editor.generate_planar_uv_channel(
            mesh, 0, 1, unreal.Vector(0, 0, height / 2), unreal.Rotator(roll=0, pitch=90, yaw=0), unreal.Vector2D(height / 200, 1)):
        raise RuntimeError("Could not add the second UV set to " + name)
    description = mesh.get_static_mesh_description(0)
    for index in range(description.get_vertex_instance_count()):
        corner = unreal.VertexInstanceID(index)
        x = description.get_vertex_position(description.get_vertex_instance_vertex(corner)).x
        if abs(description.get_vertex_instance_uv(corner, 1).x - x / 200) > 0.01:
            raise RuntimeError("%s: the second UV set does not run along the belt" % name)


for tier in TIERS:
    tier_mesh, masks = load("SM_HyperbeltMk%d" % tier), load("T_Hyperbelt_MREO_Mk%d" % tier)
    bounds = tier_mesh.get_bounds()
    # The spline deform reads distance along the belt from local X, so a rotated import would bend wrongly.
    if abs(bounds.origin.x - 100) > 1 or abs(bounds.box_extent.x - 100) > 1 or not 94 < bounds.box_extent.y < 100:
        raise RuntimeError("SM_HyperbeltMk%d was imported with the wrong axes" % tier)
    add_length_uv(tier_mesh, "SM_HyperbeltMk%d" % tier)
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
    L.set_material_instance_vector_parameter_value(material, "ConveyorSpeed", unreal.LinearColor(0.0, -0.5 * min(tier, 6), 0.0, 1.0))
    L.update_material_instance(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    glow = LIFT_GLOW[tier]
    frame = tools.create_asset("MI_HyperbeltFrameMk%d" % tier, "/Hyperbelt", unreal.MaterialInstanceConstant,
                               unreal.MaterialInstanceConstantFactoryNew())
    L.set_material_instance_parent(frame, unreal.EditorAssetLibrary.load_asset(BELT_FRAME))
    L.set_material_instance_vector_parameter_value(frame, "EmissiveColour", unreal.LinearColor(*glow, 1.0))
    # The light slot is white paint that only glows faintly by day, so its colour texture carries the tier colour too.
    for name in ("BaseColour", "PM_Diffuse"):
        L.set_material_instance_texture_parameter_value(frame, name, load("T_HyperbeltFrame_BC_Mk%d" % tier))
    strip = tools.create_asset("MI_HyperbeltStripMk%d" % tier, "/Hyperbelt", unreal.MaterialInstanceConstant,
                               unreal.MaterialInstanceConstantFactoryNew())
    L.set_material_instance_parent(strip, unreal.EditorAssetLibrary.load_asset(BELT_STRIP))
    L.set_material_instance_vector_parameter_value(strip, "BeltColor", unreal.LinearColor(*glow, 1.0))
    for instance in (frame, strip):
        L.update_material_instance(instance)
        if not unreal.EditorAssetLibrary.save_loaded_asset(instance):
            raise RuntimeError("Could not save " + instance.get_name())
    slots = {"Belt": frame, "Strip": strip, "Light": material}
    names = [str(slot.material_slot_name) for slot in tier_mesh.static_materials]
    if sorted(n.split("_")[0] for n in names) != sorted(slots):
        raise RuntimeError("SM_HyperbeltMk%d has material slots %s, expected %s" % (tier, names, sorted(slots)))
    for index, name in enumerate(names):
        tier_mesh.set_material(index, slots[name.split("_")[0]])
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

# Lifts: each tier's bottom housing, tube section and top housing are the game's Mk.6 parts with the tier's lights
# (scripts/make-lift.py, into assets/derived). Hyperbelt.cpp gives each Hyperlift class a parts list with these.
# Two materials per part: "Vanilla" is the game's own lift material with its glow in the tier colour, "Light" is ours
# (the game's lift material with our 16 px textures). Glow kept at or below 1: brighter washed out to lavender (0.6.0).
VANILLA_LIFT = {"Bottom": "ConveyorLiftMk1/Material/MI_ConveyorLift", "Mid": "ConveyorLiftMk6/Material/MI_ConveyorLiftMid_Mk6",
                "Top": "ConveyorLiftMk1/Material/MI_ConveyorLift"}
# The game's Mk.6 tube material glows in the building's secondary paint colour (bUseSeccondaryAsEmissiveColor), not its
# Emissive Color, and a switch can't be changed here: the modding project's master material is a stub. The storage
# shelf's material has the same switches otherwise, so our lights and tube are children of that, with the tube's textures.
TIER_GLOW_LIFT = "StoragePlayer/Material/MI_StorageShelf"
MID_TEXTURES = {"Albedo": "BC", "ReflectionMap": "Refl", "AOMasks": "AOMasks", "Normal": "N"}
lift_options = unreal.FbxImportUI()
lift_options.import_mesh = True
lift_options.import_as_skeletal = False
lift_options.mesh_type_to_import = unreal.FBXImportType.FBXIT_STATIC_MESH
lift_options.import_materials = False
lift_options.import_textures = False
lift_options.static_mesh_import_data.combine_meshes = True
lift_options.static_mesh_import_data.auto_generate_collision = True  # lifts block the player, as vanilla ones do
lift_options.static_mesh_import_data.generate_lightmap_u_vs = False
lift_options.static_mesh_import_data.normal_import_method = unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS
PARTS = ("Bottom", "Mid", "Top")
tools.import_asset_tasks([import_task("derived/SM_Hyperlift%sMk%d.obj" % (part, tier), lift_options, unreal.FbxFactory())
                          for tier in TIERS for part in PARTS]
                         + [import_task("T_Hyperlift_%s_Mk%d.png" % (kind, tier)) for tier in TIERS
                            for kind in ("BC", "Refl", "AOMasks")]
                         + [import_task("T_Hyperlift_N.png")])
normal = load("T_Hyperlift_N")
normal.set_editor_property("srgb", False)
normal.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
unreal.EditorAssetLibrary.save_loaded_asset(normal)


def add_lods(mesh, name):
    """Half the triangles from 15% of the screen and a fifth from 5% (sooner, their edges visibly bend), so distant lifts cost what distant vanilla ones
    do (they were full detail at any range). Not on belts: their mesh bends along the spline, and a reduced one kinks."""
    options = unreal.StaticMeshReductionOptions()
    options.set_editor_property("auto_compute_lod_screen_size", False)
    levels = []
    for triangles, screen in ((1.0, 1.0), (0.5, 0.15), (0.2, 0.05)):
        level = unreal.StaticMeshReductionSettings()
        level.set_editor_property("percent_triangles", triangles)
        level.set_editor_property("screen_size", screen)
        levels.append(level)
    options.set_editor_property("reduction_settings", levels)
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem) or unreal.new_object(unreal.StaticMeshEditorSubsystem)  # as Teleport Logistics: none in a commandlet
    if editor.set_lods(mesh, options) != 3:
        raise RuntimeError("Could not make LODs for " + name)


def material_instance(name, parent):
    material = tools.create_asset(name, "/Hyperbelt", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    L.set_material_instance_parent(material, parent)
    return material


def finish(material):
    L.update_material_instance(material)
    for switch, wanted in (("UseEmissive", True), ("bShouldReactToPower", False), ("bUseSeccondaryAsEmissiveColor", False)):
        if L.get_material_instance_static_switch_parameter_value(material, switch) != wanted:
            raise RuntimeError("%s would not glow in its tier colour: %s is not %s" % (material.get_name(), switch, wanted))
    if not unreal.EditorAssetLibrary.save_loaded_asset(material):
        raise RuntimeError("Could not save " + material.get_name())
    return material


for tier in TIERS:
    glow = unreal.LinearColor(*LIFT_GLOW[tier], 1.0)
    textures = {"Albedo": load("T_Hyperlift_BC_Mk%d" % tier), "ReflectionMap": load("T_Hyperlift_Refl_Mk%d" % tier),
                "AOMasks": load("T_Hyperlift_AOMasks_Mk%d" % tier), "Normal": normal}
    for name in ("ReflectionMap", "AOMasks"):
        textures[name].set_editor_property("srgb", False)
        textures[name].set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
    for texture in textures.values():
        texture.set_editor_property("filter", unreal.TextureFilter.TF_NEAREST)
        unreal.EditorAssetLibrary.save_loaded_asset(texture)
    lights = material_instance("MI_HyperliftMk%d" % tier, unreal.EditorAssetLibrary.load_asset(base + TIER_GLOW_LIFT))
    for name, texture in textures.items():
        L.set_material_instance_texture_parameter_value(lights, name, texture)
    L.set_material_instance_vector_parameter_value(lights, "Emissive Color", glow)
    L.set_material_instance_scalar_parameter_value(lights, "Emissive Strenght", 3.0)  # as the game's Mk.6 tube
    finish(lights)
    recoloured = {}
    for part in PARTS:
        path = VANILLA_LIFT[part]
        if path not in recoloured:
            kind = "Mid" if part == "Mid" else "Housing"
            recoloured[path] = material_instance("MI_Hyperlift%sMk%d" % (kind, tier), unreal.EditorAssetLibrary.load_asset(base + (TIER_GLOW_LIFT if part == "Mid" else path)))
            if part == "Mid":
                for name, suffix in MID_TEXTURES.items():
                    texture = unreal.EditorAssetLibrary.load_asset(base + "ConveyorLiftMk6/Texture/TX_ConveyorLift_Mk6_" + suffix)
                    L.set_material_instance_texture_parameter_value(recoloured[path], name, texture)
                    if texture is None or L.get_material_instance_texture_parameter_value(recoloured[path], name) != texture:
                        raise RuntimeError("MI_HyperliftMidMk%d did not take %s" % (tier, name))
                L.set_material_instance_scalar_parameter_value(recoloured[path], "Emissive Strenght", 3.0)
            L.set_material_instance_vector_parameter_value(recoloured[path], "Emissive Color", glow)
            finish(recoloured[path])
        mesh = load("SM_Hyperlift%sMk%d" % (part, tier))
        extent = mesh.get_bounds().box_extent
        if not (90 < extent.x < 115 and 85 < extent.y < 115 and extent.z > 100):
            raise RuntimeError("SM_Hyperlift%sMk%d was imported with the wrong size or axes: %s" % (part, tier, extent))
        slots = [str(slot.material_slot_name) for slot in mesh.static_materials]
        for index, slot in enumerate(slots):
            mesh.set_material(index, lights if slot.startswith("Light") else recoloured[path])
        if len(slots) != 2:
            raise RuntimeError("SM_Hyperlift%sMk%d has material slots %s, expected Vanilla and Light" % (part, tier, slots))
        add_lods(mesh, "SM_Hyperlift%sMk%d" % (part, tier))
        if not unreal.EditorAssetLibrary.save_loaded_asset(mesh):
            raise RuntimeError("Could not save SM_Hyperlift%sMk%d" % (part, tier))

# The MAM research tree: one node per kind in a column, Mk.1 at the top, each leading to the next, the Flux last.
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
for name, key in (("mDisplayName", "ResearchTree"), ("mPreUnlockDisplayName", "ResearchTree"),
                  ("mPreUnlockDescription", "ResearchTreeBefore"), ("mPostUnlockDescription", "ResearchTreeAfter")):
    tree_defaults.set_editor_property(name, table_text(key))
unreal.BlueprintEditorLibrary.compile_blueprint(tree)
if not unreal.EditorAssetLibrary.save_loaded_asset(tree):
    raise RuntimeError("Could not save the research tree")
if len(unreal.FGResearchTree.get_nodes(tree.generated_class())) != len(TIERS):
    raise RuntimeError("The research tree lost its nodes")
# World textures load whole: streamed ones show dark, blurry low mips for a moment where a building is first placed.
for path in unreal.EditorAssetLibrary.list_assets("/Hyperbelt", recursive=True):
    texture = unreal.EditorAssetLibrary.load_asset(path)
    if isinstance(texture, unreal.Texture2D) and texture.get_editor_property("lod_group") != unreal.TextureGroup.TEXTUREGROUP_UI:
        texture.set_editor_property("never_stream", True)
        unreal.EditorAssetLibrary.save_loaded_asset(texture)
unreal.log("Hyperbelt: belt models, icons and research tree attached")
