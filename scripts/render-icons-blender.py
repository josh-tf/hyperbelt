"""Renders the build menu icons, 512 px on transparent like the game's, in Blender (4.3, headless):
    blender -b --factory-startup --python scripts/render-icons-blender.py -- <out folder> [--media] [--samples=768] [--only=HyperliftMk3]
--media renders the large pictures for the banner, logo and lineups instead. scripts/make-icons.py and
scripts/make-media.py run this. Needs scripts/make-model.py and scripts/make-lift.py run first, and the game's parts and
textures in vanilla/ (docs/lift-models.md): the models are the game's with our lights, and are drawn with its textures.
"""
import math
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Quaternion, Vector

root = Path(__file__).resolve().parents[1]
assets, vanilla = root / "assets", root / "vanilla"
TIER_LIGHTS = [(40, 215, 255), (255, 170, 30), (255, 50, 200), (70, 255, 90), (255, 60, 45), (150, 90, 255), (255, 255, 255)]  # scripts/make-model.py TIER_COLOURS
BELT_PAINT = (0.40, 0.21, 0.10)   # the game's belt icon shows its painted rail tops as a muted bronze
LIFT_PAINT = (1.0, 0.42, 0.06)
LIFT_HEIGHT = 700
# The game's Mk.6 icons' cameras, found by fitting its meshes to the icons' outlines (under 1 px off): degrees round, up and rolled, and the width of
# the view. The part fills the icon's width or height, whichever is tighter.
SHOTS = {"belt": (220.7, 29.5, 0, 26.2), "lift": (315.1, 14.3, 0, 58.3)}
# Sun lights: energy, size in radians, colour, and where from (towards the camera, its left, up), matched by eye to the
# light in the game's icons.
LIGHTS = ((3.4, 0.6, (1, 0.97, 0.93), (0.7, -0.8, 1.0)), (2.2, 0.8, (0.85, 0.9, 1), (0.7, 1, 0.5)),
          (2.0, 0.5, (0.85, 0.92, 1), (-1, 0.3, 0.9)), (0.8, 1.0, (0.9, 0.92, 1), (1, 0.2, 0.35)))


def linear(rgb):
    return tuple((c / 255) ** 2.2 for c in rgb)


class Nodes:
    """A material's node tree, with short names for the few things these need."""

    def __init__(self, name):
        self.material = bpy.data.materials.new(name)
        self.material.use_nodes = True
        self.nodes, self.links = self.material.node_tree.nodes, self.material.node_tree.links
        self.shader = self.nodes["Principled BSDF"]

    def put(self, value, socket):
        if isinstance(value, bpy.types.NodeSocket):
            self.links.new(value, socket)
        else:
            socket.default_value = (*value, 1) if isinstance(value, tuple) and len(socket.default_value) == 4 else value

    def set(self, **inputs):
        for name, value in inputs.items():
            self.put(value, self.shader.inputs[name.replace("_", " ")])

    def image(self, image, colour=False):
        node = self.nodes.new("ShaderNodeTexImage")
        node.image = image if isinstance(image, bpy.types.Image) else bpy.data.images.load(str(image), check_existing=True)
        node.image.alpha_mode = "CHANNEL_PACKED"
        node.image.colorspace_settings.name = "sRGB" if colour else "Non-Color"
        return node

    def split(self, socket, mode="RGB"):
        node = self.nodes.new("ShaderNodeSeparateColor")
        node.mode = mode
        self.put(socket, node.inputs[0])
        return node.outputs

    def maths(self, operation, *values):
        node = self.nodes.new("ShaderNodeMath")
        node.operation = operation
        for value, socket in zip(values, node.inputs):
            self.put(value, socket)
        return node.outputs[0]

    def mix(self, factor, a, b, blend="MIX"):
        node = self.nodes.new("ShaderNodeMix")
        node.data_type, node.blend_type = "RGBA", blend
        for value, socket in ((factor, node.inputs[0]), (a, node.inputs[6]), (b, node.inputs[7])):
            self.put(value, socket)
        return node.outputs[2]

    def normal(self, image):  # Unreal's normal maps have green pointing the other way
        parts, flipped, bump = self.split(self.image(image).outputs[0]), self.nodes.new("ShaderNodeCombineColor"), self.nodes.new("ShaderNodeNormalMap")
        for socket, value in zip(flipped.inputs, (parts[0], self.maths("SUBTRACT", 1.0, parts[1]), 1.0)):
            self.put(value, socket)
        self.put(flipped.outputs[0], bump.inputs["Color"])
        self.set(Normal=bump.outputs[0])


def glowing(name, colour, strength=1.0):
    m = Nodes(name)
    m.set(Base_Color=(0.0, 0.0, 0.0), Emission_Color=colour, Emission_Strength=strength)
    return m.material


def our_lights(tier, part="belt"):
    """Our light strips: their texture, lit where its mask's blue is (elsewhere is the dark bezel)."""
    m = Nodes("light%d" % tier)
    colour = m.image(assets / ("T_Hyper%s_BC_Mk%d.png" % (part, tier)), True).outputs[0]
    masks = m.split(m.image(assets / ("T_Hyper%s_%s_Mk%d.png" % (part, "MREO" if part == "belt" else "Refl", tier))).outputs[0])
    m.set(Base_Color=colour, Roughness=0.5, Emission_Color=linear(TIER_LIGHTS[tier - 1]), Emission_Strength=masks[2])
    return m.material


def belt_frame(tier):
    m = Nodes("belt%d" % tier)
    texture, masks = m.image(vanilla / "textures/TX_ConveyorBelt_MK6_BC.png", True), m.split(m.image(vanilla / "textures/TX_ConveyorBelt_MK6_Refl.png").outputs[0])
    painted = m.maths("LESS_THAN", texture.outputs["Alpha"], 0.5)
    m.set(Base_Color=m.mix(painted, texture.outputs[0], BELT_PAINT, "MULTIPLY"), Metallic=m.maths("MAXIMUM", masks[0], m.maths("MULTIPLY", painted, 0.6)),
          Roughness=m.maths("MAXIMUM", masks[1], 0.25), Emission_Color=linear(TIER_LIGHTS[tier - 1]), Emission_Strength=m.maths("GREATER_THAN", masks[2], 0.5))
    m.normal(vanilla / "textures/TX_ConveyorBelt_MK6_N.png")
    return m.material


def belt_strip(tier):
    """The power strip: translucent and glowing in the game, whose icon shows it near white with soft darker bands."""
    m = Nodes("strip%d" % tier)
    where = m.nodes.new("ShaderNodeSeparateXYZ")
    m.put(m.nodes.new("ShaderNodeTexCoord").outputs["Object"], where.inputs[0])
    run = m.nodes.new("ShaderNodeSeparateXYZ")  # along the whole run, so the bands carry over from one length to the next
    m.put(m.nodes.new("ShaderNodeNewGeometry").outputs["Position"], run.inputs[0])
    across = m.maths("DIVIDE", m.maths("ABSOLUTE", where.outputs[1]), 79.0)
    along = m.maths("ADD", m.maths("DIVIDE", run.outputs[0], 260.0), m.maths("DIVIDE", where.outputs[1], 95.0))
    bands = m.maths("ADD", 0.5, m.maths("MULTIPLY", m.maths("SINE", m.maths("MULTIPLY", along, math.tau)), 0.5))
    middle = m.maths("SUBTRACT", 1.0, m.maths("POWER", across, 4.0))
    depth = m.maths("MULTIPLY", middle, m.maths("ADD", 0.30, m.maths("MULTIPLY", bands, 0.42)))
    # The Flux's light is white, so its bands are the cool grey of the game's own icon.
    tint = linear(TIER_LIGHTS[tier - 1]) if tier < 7 else (0.30, 0.36, 0.55)
    m.set(Base_Color=(0.0, 0.0, 0.0), Roughness=0.3, Emission_Color=m.mix(depth, (1.0, 1.0, 1.0), tint), Emission_Strength=1.0)
    return m.material


def lift_metal(name, albedo, normal, paint=LIFT_PAINT):
    """The game's lift: its near-white areas are painted through a mask that isn't exported, so those become paint."""
    m = Nodes(name)
    texture = m.image(bpy.data.images[albedo], True).outputs[0]
    tone = m.split(texture, "HSV")
    painted = m.maths("MULTIPLY", m.maths("GREATER_THAN", tone[2], 0.48), m.maths("LESS_THAN", tone[1], 0.12))
    m.set(Base_Color=m.mix(painted, texture, paint, "MULTIPLY"), Metallic=m.maths("SUBTRACT", 0.75, m.maths("MULTIPLY", painted, 0.45)), Roughness=0.42)
    m.normal(bpy.data.images[normal])
    return m.material


def load(name):
    """One of our models: the game's cm with Y negated, as Blender's glTF importer gives the game's (in metres)."""
    bpy.ops.wm.obj_import(filepath=str(assets / "derived" / (name + ".obj")), forward_axis="Y", up_axis="Z")
    return bpy.context.selected_objects[0]


def load_game(glb):
    bpy.ops.import_scene.gltf(filepath=str(vanilla / (glb + ".glb")))
    o = next(o for o in bpy.context.selected_objects if o.type == "MESH")
    o.data.transform(Matrix.Scale(100, 4) @ o.matrix_world)
    o.matrix_world = Matrix()
    return o


def game_lights(glb):
    """Per vertex: is its colour pure red, which is how the game's lift material marks its own lights."""
    import json
    import struct
    data = (vanilla / (glb + ".glb")).read_bytes()
    length = struct.unpack_from("<I", data, 12)[0]
    gltf, blob = json.loads(data[20:20 + length]), 20 + length + 8
    accessor = gltf["accessors"][gltf["meshes"][0]["primitives"][0]["attributes"]["_UE_COLOR_0"]]
    view = gltf["bufferViews"][accessor["bufferView"]]
    start, stride = blob + view.get("byteOffset", 0) + accessor.get("byteOffset", 0), view.get("byteStride") or 4
    return [data[start + i * stride] > 200 and data[start + i * stride + 1] < 50 for i in range(accessor["count"])]


PARTS = {"Bottom": ("SM_ConveyorLift_Bottom_01", "TX_ConveyorLift_Albedo", "TX_ConveyorLift_Normal"),
         "Mid": ("ConveyorLiftMid_Mk6_static_LOD0", "TX_ConveyorLift_Mk6_BC", "TX_ConveyorLift_Mk6_N"),
         "Top": ("SM_ConveyorLift_Top_01", "TX_ConveyorLift_Albedo", "TX_ConveyorLift_Normal")}


def dress(o, materials):
    for index, slot in enumerate(o.material_slots):
        slot.material = materials[slot.material.name.split(".")[0]]


def belt(tier, at=(0, 0, 0)):
    o = load("SM_HyperbeltMk%d" % tier)
    dress(o, {"Belt": belt_frame(tier), "Strip": belt_strip(tier), "Light": our_lights(tier)})
    o.location = at
    return [o]


def lift(tier):
    """A whole lift posed as in the game's icon: the top housing a quarter round so both openings face the camera, and
    the tube too, its chevrons to the camera's right and its light stripe to the left."""
    objects, quarter = [], math.pi / 2
    for part, turn, heights in (("Bottom", 0, [0]), ("Mid", -quarter, (200, 400)), ("Top", -quarter, [LIFT_HEIGHT])):
        glb, albedo, normal = PARTS[part]
        bpy.data.objects.remove(load_game(glb))  # for the textures inside it
        o = load("SM_Hyperlift%sMk%d" % (part, tier))
        dress(o, {"Vanilla": lift_metal(part, albedo, normal), "Light": our_lights(tier, "lift")})
        # The game's own lights take the tier's colour too; lit glass reads pale, so washed towards white.
        o.data.materials.append(glowing("glass", linear(tuple(255 - (255 - c) * 0.4 for c in TIER_LIGHTS[tier - 1]))))
        red, v = game_lights(glb), o.data.vertices
        vanilla_slot = next(i for i, m in enumerate(o.data.materials) if m.name.startswith(part))
        for face in o.data.polygons:
            if face.material_index != vanilla_slot:
                continue
            middle = sum((v[i].co for i in face.vertices), Vector()) / len(face.vertices)
            # The tube's stripe is the curved glass down its two narrow sides; its vertex colour doesn't mark it.
            stripe = part == "Mid" and abs(middle.x) > 86 and abs(middle.y) < 12
            if stripe or all(i < len(red) and red[i] for i in face.vertices):
                face.material_index = len(o.data.materials) - 1
        for z in heights:
            copy = o if z == heights[-1] else o.copy()
            if copy is not o:
                bpy.context.scene.collection.objects.link(copy)
            copy.matrix_world = Matrix.Translation((0, 0, z)) @ Matrix.Rotation(turn, 4, "Z")
            objects.append(copy)
        if part != "Mid":  # the bellows the game puts in the opening, black inside
            bellows = load_game("ConveyorLift_Connector")
            bellows.data.materials[0] = lift_metal("bellows", "TX_ConveyorConnectior_Albedo", "TX_ConveyorConnectior_Normal", (0.5, 0.5, 0.52))
            cap = bpy.data.meshes.new("cap")
            cap.from_pydata([(188, -76, -18), (188, 76, -18), (188, 76, 128), (188, -76, 128)], [], [(0, 1, 2, 3)])
            cap.materials.append(glowing("dark", (0.0, 0.0, 0.0), 0.0))
            cap = bpy.data.objects.new("cap", cap)
            bpy.context.scene.collection.objects.link(cap)
            place = Matrix.Translation((0, 0, heights[0])) @ Matrix.Rotation(turn, 4, "Z")
            bellows.matrix_world, cap.matrix_world = place @ Matrix.Translation((100, 0, 0)), place
            objects += [bellows, cap]
    return objects


def shoot(shot, objects):
    """Lights the objects and slides the camera until their outline just fills the icon, as the game's icons do."""
    azimuth, up, roll, width = (math.radians(v) for v in shot)
    direction = Vector((math.cos(up) * math.cos(azimuth), math.cos(up) * math.sin(azimuth), math.sin(up)))
    front = Vector((direction.x, direction.y, 0)).normalized()
    left = Vector((front.y, -front.x, 0))  # as the camera sees it
    for energy, angle, colour, at in LIGHTS:
        light = bpy.data.objects.new("sun", bpy.data.lights.new("sun", "SUN"))
        light.data.energy, light.data.angle, light.data.color = energy, angle, colour
        light.rotation_euler = (front * at[0] + left * at[1] + Vector((0, 0, at[2]))).to_track_quat("Z", "Y").to_euler()
        bpy.context.scene.collection.objects.link(light)
    turn = direction.to_track_quat("Z", "Y") @ Quaternion((0, 0, 1), -roll)
    back, half = turn.inverted(), math.tan(width / 2)
    bpy.context.view_layer.update()
    seen = [back @ (o.matrix_world @ v.co) for o in objects for v in o.data.vertices]
    reach = [(max(p[a] + half * p.z for p in seen), max(-p[a] + half * p.z for p in seen)) for a in (0, 1)]
    z = max((high + low) / (2 * half) for high, low in reach)

    def middle(axis):  # centred in the icon from that distance
        low, high = min(p[axis] for p in seen), max(p[axis] for p in seen)
        for _ in range(60):
            at = (low + high) / 2
            edges = [(p[axis] - at) / (z - p.z) for p in seen]
            low, high = (at, high) if max(edges) + min(edges) > 0 else (low, at)
        return at
    camera = bpy.data.objects.new("camera", bpy.data.cameras.new("camera"))
    camera.data.sensor_width, camera.data.angle, camera.data.clip_end = 36, width, 100000
    camera.location, camera.rotation_euler = turn @ Vector((middle(0), middle(1), z)), turn.to_euler()
    bpy.context.scene.collection.objects.link(camera)
    bpy.context.scene.camera = camera


ICONS = {"HyperbeltMk%d" % t: ("belt", lambda t=t: belt(t)) for t in range(1, 8)}
ICONS.update({"HyperliftMk%d" % t: ("lift", lambda t=t: lift(t)) for t in range(1, 8)})
# The research tree's icon in the MAM: the first three tiers side by side.
ICONS["HyperbeltResearch"] = ("belt", lambda: [o for i, t in enumerate((1, 2, 3)) for o in belt(t, (0, (1 - i) * 215, 0))])


SHOTS["runs"] = (249.0, 37.0, 0, 24.0)


def lengths(tier, count, y=0):
    return [o for i in range(count) for o in belt(tier, (200 * i, y, 0))]


# For docs/media: each belt two lengths long, the lifts, and the Mk.1, Mk.6 and Flux three lengths long side by side.
MEDIA = {"hyperbelt-mk%d" % t: ("belt", lambda t=t: lengths(t, 2)) for t in range(1, 8)}
MEDIA.update({"hyperlift-mk%d" % t: ("lift", lambda t=t: lift(t)) for t in range(1, 8)})
MEDIA["hyperbelt-runs"] = ("runs", lambda: [o for i, t in enumerate((1, 6, 7)) for o in lengths(t, 3, (i - 1) * 215)])


def option(name, default):
    return next((a.split("=")[1] for a in sys.argv if a.startswith("--%s=" % name)), default)


if __name__ == "__main__":
    out, only = Path(sys.argv[sys.argv.index("--") + 1]), option("only", "")
    out.mkdir(parents=True, exist_ok=True)
    media = "--media" in sys.argv
    for name, (shot, build) in (MEDIA if media else ICONS).items():
        if only and name not in only.split(","):
            continue
        bpy.ops.wm.read_factory_settings(use_empty=True)
        shoot(SHOTS[shot], build())
        scene = bpy.context.scene
        scene.render.engine, scene.cycles.device, scene.cycles.use_denoising = "CYCLES", "CPU", False  # Debian's has no denoiser
        scene.cycles.samples, scene.render.film_transparent = int(option("samples", 768)), True
        scene.render.resolution_x = scene.render.resolution_y = 1600 if name == "hyperbelt-runs" else 1024 if media else 512
        scene.view_settings.view_transform = "Standard"  # AgX washes the paint and the lights out
        scene.world = bpy.data.worlds.new("world")
        scene.world.use_nodes = True
        scene.world.node_tree.nodes["Background"].inputs[0].default_value = (0.10, 0.12, 0.19, 1)
        scene.render.filepath = str(out / (("render-%s.png" if media else "Icon_%s.png") % name))
        bpy.ops.render.render(write_still=True)
        print("Rendered", name)
