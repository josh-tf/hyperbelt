"""Builds each Hyperlift tier's bottom housing, tube section and top housing from the game's Mk.6 lift parts. Stdlib only.

Input: the Mk.6 parts exported from the game with FModel as glTF binary (see docs/lift-models.md) in vanilla/:
    SM_ConveyorLift_Bottom_01.glb, ConveyorLiftMid_Mk6_static_LOD0.glb, SM_ConveyorLift_Top_01.glb
They are Coffee Stain's models, so vanilla/ and the derived meshes in assets/derived/ stay out of git.
Output per tier: assets/derived/SM_Hyperlift{Bottom,Mid,Top}MkN.obj with two materials, "Vanilla" (the game's lift
material, recoloured per tier in scripts/make-assets.py) and "Light" (the tier's added lights).

Positions below are Unreal cm (X forward, Y right, Z up), probed from the real meshes:
  housings: the opening faces +X; flat rim around it at X = 100 (|Y| 86..92 beside it, Z 140..160 above it);
            flat back panel at X = -92.4, |Y| < 30, split by raised slats; main recess Z 36..108 (bottom housing),
            Z 0..76 (top housing)
  tube:     flat panels at |Y| = 80.1 for |X| < 45, each with the game's white arrow (in its texture) at Z 93..128; ridges at |X| = 94.8 for |Y| 45..60 and |Y| = 85 for |X| 57..66
"""
import json
import struct
import sys
from array import array
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
root = Path(__file__).resolve().parents[1]
vanilla, out = root / "vanilla", root / "assets" / "derived"
LIT = 0.6  # U of the light band in the lift texture (scripts/make-model.py, write_lift)
PROUD = 0.4  # how far added lights stand off the surface they sit on, cm
PARTS = {"Bottom": "SM_ConveyorLift_Bottom_01", "Mid": "ConveyorLiftMid_Mk6_static_LOD0", "Top": "SM_ConveyorLift_Top_01"}
TYPES = {5126: "f", 5125: "I", 5123: "H", 5121: "B"}
SIZES = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}


def read_glb(path):
    """Positions, normals (both Unreal cm/axes) and uv0 per vertex, and triangles, of the first primitive."""
    data = path.read_bytes()
    length = struct.unpack_from("<I", data, 12)[0]
    gltf, blob = json.loads(data[20:20 + length]), 20 + length + 8

    def accessor(index):
        a = gltf["accessors"][index]
        view = gltf["bufferViews"][a["bufferView"]]
        kind, size = TYPES[a["componentType"]], SIZES[a["type"]]
        width = struct.calcsize(kind) * size
        stride, start = view.get("byteStride") or width, blob + view.get("byteOffset", 0) + a.get("byteOffset", 0)
        return [struct.unpack_from("<%d%s" % (size, kind), data, start + i * stride) for i in range(a["count"])]

    primitive = gltf["meshes"][0]["primitives"][0]
    # glTF is metres, Y up; FModel writes Unreal (X, Y, Z) as (X, Z, Y). Bounds checked against the game's own.
    ue = lambda v, scale: (v[0] * scale, v[2] * scale, v[1] * scale)
    positions = [ue(v, 100) for v in accessor(primitive["attributes"]["POSITION"])]
    normals = [ue(v, 1) for v in accessor(primitive["attributes"]["NORMAL"])]
    uvs = accessor(primitive["attributes"]["TEXCOORD_0"])
    flat = [i[0] for i in accessor(primitive["indices"])]
    return positions, normals, uvs, [flat[i:i + 3] for i in range(0, len(flat), 3)]


def box(faces, x0, x1, y0, y1, z0, z1):
    """An axis-aligned light box; faces wound anticlockwise seen from outside, in OBJ space."""
    c = [(x, y, z) for x in (x0, x1) for y in (y0, y1) for z in (z0, z1)]
    for quad, n in (((0, 1, 3, 2), (-1, 0, 0)), ((4, 6, 7, 5), (1, 0, 0)), ((0, 4, 5, 1), (0, -1, 0)),
                    ((2, 3, 7, 6), (0, 1, 0)), ((0, 2, 6, 4), (0, 0, -1)), ((1, 5, 7, 3), (0, 0, 1))):
        faces.append(([c[i] for i in quad], n))


def plate(faces, points, n):
    """A flat polygon facing n (points in either order)."""
    (ax, ay, az), (bx, by, bz), (cx, cy, cz) = points[:3]
    g = ((by - ay) * (cz - az) - (bz - az) * (cy - ay), (bz - az) * (cx - ax) - (bx - ax) * (cz - az),
         (bx - ax) * (cy - ay) - (by - ay) * (cx - ax))
    faces.append((points if sum(i * j for i, j in zip(g, n)) > 0 else points[::-1], n))


def chevron(faces, at, outward, z, w, h, leg, tip):
    """One upward chevron (^): bottom at z, half-width w, apex h above it, legs leg wide at the bottom and tip thick at
    the apex; at(u, z) places it on its face."""
    for s in (-1, 1):
        plate(faces, [at(s * w, z), at(s * (w - leg), z), at(0, z + h - tip), at(0, z + h)], outward)


def housing_lights(faces, tier, recess_z0, recess_z1):
    x = 100.0
    for side in (-1, 1):  # strips beside the opening
        box(faces, x - 1, x + PROUD + 0.6, *sorted((side * 87.5, side * 91.5)), 0, 120)
    for i in range(tier):  # 1, 2 or 3 bars above it
        z = 143 + i * 6
        box(faces, x - 1, x + PROUD + 0.6, -70, 70, z, z + 3)
    # 1, 2 or 3 nested 45-degree chevrons at a fixed pitch, centred in the back panel's main recess.
    size, pitch = 20.0, 14.0
    bottom = (recess_z0 + recess_z1 - size - (tier - 1) * pitch) / 2
    xs = -92.4 - PROUD
    for i in range(tier):
        chevron(faces, lambda u, z: (xs, u, z), (-1, 0, 0), bottom + i * pitch, size, size, 7.0, 7.0)


def tube_lights(faces, tier):
    for side in (-1, 1):
        # Laid over the game's white arrow on the side panel, 1 cm larger all round so none of the white shows: the
        # arrow itself glows in the tier's colour. Measured from TX_ConveyorLift_Mk6_BC through the panel's UVs:
        # z 93.3..128.0, half-width 34.7, legs 16.9 wide at the bottom, notch apex at z 117.1.
        ys = side * (80.1 + PROUD)
        chevron(faces, lambda u, z: (u, ys, z), (0, side, 0), 92.3, 35.7, 36.7, 18.9, 12.9)
        if tier >= 2:  # Mk.2+: strips along the side ridges
            for ys2 in (-1, 1):
                box(faces, *sorted((side * 94.0, side * (94.8 + PROUD + 0.6))), *sorted((ys2 * 49.5, ys2 * 55.5)), 12, 188)
        if tier == 3:  # Mk.3: and along the front and back ridges
            for xs in (-1, 1):
                box(faces, *sorted((xs * 59.0, xs * 64.0)), *sorted((side * 84.2, side * (85.0 + PROUD + 0.6))), 12, 188)


# Back panel recesses between the raised slats, probed: bottom housing z 35..109, top housing z -1..77.
LIGHTS = {"Bottom": lambda f, t: housing_lights(f, t, 36, 108), "Mid": tube_lights,
          "Top": lambda f, t: housing_lights(f, t, 0, 76)}


def write(path, part, tier):
    positions, normals, uvs, tris = read_glb(vanilla / (PARTS[part] + ".glb"))
    lights = []
    LIGHTS[part](lights, tier)
    # OBJ: the importer turns Unreal's left-handed axes into its right-handed ones by negating Y.
    lines = ["# generated by scripts/make-lift.py from the game's %s\n" % PARTS[part], "mtllib Hyperlift.mtl\n"]
    lines += ["v %.4f %.4f %.4f\n" % (x, -y, z) for x, y, z in positions]
    lines += ["vt %.6f %.6f\n" % (u, 1 - v) for u, v in uvs]  # the importer flips V back
    lines += ["vn %.5f %.5f %.5f\n" % (x, -y, z) for x, y, z in normals]
    lines.append("usemtl Vanilla\n")
    # glTF to these OBJ axes, (x, y, z) -> (x, -z, y), is a rotation, so glTF's winding carries over unchanged.
    lines += ["f %d/%d/%d %d/%d/%d %d/%d/%d\n" % tuple(i + 1 for v in (a, b, c) for i in (v, v, v)) for a, b, c in tris]
    count, normal_count = len(positions), len(normals)
    lines.append("vt %.4f 0.5\n" % LIT)
    lines.append("usemtl Light\n")
    for points, n in lights:  # lights are written straight in OBJ space: all are mirror-symmetric in Y
        lines += ["v %.4f %.4f %.4f\n" % p for p in points]
        lines.append("vn %d %d %d\n" % n)
        normal_count += 1
        lines.append("f " + " ".join("%d/%d/%d" % (count + k + 1, len(uvs) + 1, normal_count) for k in range(len(points))) + "\n")
        count += len(points)
    path.write_text("".join(lines))
    return len(tris), len(lights)


if __name__ == "__main__":
    missing = [name for name in PARTS.values() if not (vanilla / (name + ".glb")).exists()]
    if missing:
        sys.exit("make-lift.py: export these from the game into %s first (docs/lift-models.md): %s" % (vanilla, ", ".join(missing)))
    out.mkdir(parents=True, exist_ok=True)
    (out / "Hyperlift.mtl").write_text("newmtl Vanilla\nKd 1 1 1\nnewmtl Light\nKd 1 1 1\n")  # names the two slots
    for tier in (1, 2, 3):
        for part in PARTS:
            tris, lights = write(out / ("SM_Hyperlift%sMk%d.obj" % (part, tier)), part, tier)
            print("Hyperlift Mk.%d %s: %d game triangles, %d light faces" % (tier, part, tris, lights))
