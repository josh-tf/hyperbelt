"""Builds each Hyperlift tier's bottom housing, tube section and top housing from the game's Mk.6 lift parts. Stdlib only.

Input: the Mk.6 parts exported from the game with FModel as glTF binary (see docs/lift-models.md) in vanilla/:
    SM_ConveyorLift_Bottom_01.glb, ConveyorLiftMid_Mk6_static_LOD0.glb, SM_ConveyorLift_Top_01.glb
    and, for the icons only (scripts/make-icons.py), ConveyorLift_Connector.glb
They are Coffee Stain's models, so vanilla/ and the derived meshes in assets/derived/ stay out of git.
Output per tier: assets/derived/SM_Hyperlift{Bottom,Mid,Top}MkN.obj with two materials, "Vanilla" (the game's lift
material, recoloured per tier in scripts/make-assets.py) and "Light" (the tier's added lights).

Positions below are Unreal cm (X forward, Y right, Z up), probed from the real meshes:
  housings: the opening faces +X; flat rim around it at X = 100 (|Y| 86..91 beside it), and a flat face on the
            tube's side of it, clear of the connector that fills the opening: bottom housing Z 140..186 above it,
            top housing Z -78..-30 below it (|Y| < 76 on both);
            flat back panel at X = -92.4, |Y| < 30, split by raised slats; main recess Z 36..108 (bottom housing),
            Z 0..76 (top housing)
  tube:     flat panels at |Y| = 80.1 for |X| < 45, its texture prints a white arrow at Z 93..128 (replaced, see remove_arrows); ridges at |X| = 94.8 for |Y| 45..60 and |Y| = 85 for |X| 57..66
"""
import json
import struct
import sys
from array import array
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
root = Path(__file__).resolve().parents[1]
vanilla, out = root / "vanilla", root / "assets" / "derived"
LIT, BEZEL = 0.6, 0.35  # U of the light and dark metal bands in the lift texture (scripts/make-model.py, write_lift_textures)
PROUD = 0.4  # how far added lights stand off the surface they sit on, cm
PARTS = {"Bottom": "SM_ConveyorLift_Bottom_01", "Mid": "ConveyorLiftMid_Mk6_static_LOD0", "Top": "SM_ConveyorLift_Top_01"}
TYPES = {5126: "f", 5125: "I", 5123: "H", 5121: "B"}
SIZES = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}


def read_glb(path, primitive=0):
    """Positions, normals (both Unreal cm/axes) and uv0 per vertex, and triangles, of one primitive."""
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

    primitive = gltf["meshes"][0]["primitives"][primitive]
    # glTF is metres, Y up; FModel writes Unreal (X, Y, Z) as (X, Z, Y). Bounds checked against the game's own.
    ue = lambda v, scale: (v[0] * scale, v[2] * scale, v[1] * scale)
    positions = [ue(v, 100) for v in accessor(primitive["attributes"]["POSITION"])]
    normals = [ue(v, 1) for v in accessor(primitive["attributes"]["NORMAL"])]
    uvs = accessor(primitive["attributes"]["TEXCOORD_0"])
    flat = [i[0] for i in accessor(primitive["indices"])]
    return positions, normals, uvs, [flat[i:i + 3] for i in range(0, len(flat), 3)]


def box(faces, x0, x1, y0, y1, z0, z1, front):
    """An axis-aligned light box; faces wound anticlockwise seen from outside, in OBJ space. Only the face whose
    normal is front glows; the others are a dark metal bezel."""
    c = [(x, y, z) for x in (x0, x1) for y in (y0, y1) for z in (z0, z1)]
    for quad, n in (((0, 1, 3, 2), (-1, 0, 0)), ((4, 6, 7, 5), (1, 0, 0)), ((0, 4, 5, 1), (0, -1, 0)),
                    ((2, 3, 7, 6), (0, 1, 0)), ((0, 2, 6, 4), (0, 0, -1)), ((1, 5, 7, 3), (0, 0, 1))):
        faces.append(([c[i] for i in quad], n, n == front))


def plate(faces, points, n):
    """A flat polygon facing n (points in either order)."""
    (ax, ay, az), (bx, by, bz), (cx, cy, cz) = points[:3]
    g = ((by - ay) * (cz - az) - (bz - az) * (cy - ay), (bz - az) * (cx - ax) - (bx - ax) * (cz - az),
         (bx - ax) * (cy - ay) - (by - ay) * (cx - ax))
    faces.append((points if sum(i * j for i, j in zip(g, n)) > 0 else points[::-1], n, True))


def chevron(faces, at, outward, z, w, h, leg, tip):
    """One upward chevron (^): bottom at z, half-width w, apex h above it, legs leg wide at the bottom and tip thick at
    the apex; at(u, z) places it on its face."""
    for s in (-1, 1):
        plate(faces, [at(s * w, z), at(s * (w - leg), z), at(0, z + h - tip), at(0, z + h)], outward)


def marks(tier):
    """Mk.4 to Mk.6 and the Flux (7) repeat the 1, 2, 3 bar and strip patterns in their own colours."""
    return (tier - 1) % 3 + 1


def stack(n, span, size, pitch, thick):
    """Size, pitch and thickness of n nested chevrons that fit in span: past three they close up, and thin to keep a gap."""
    pitch = min(pitch, (span - size) / max(n - 1, 1))
    return size, pitch, min(thick, pitch * 0.55)


def diamond(faces, at, outward, z, w, h):
    """A solid diamond centred at z, half-width w and half-height h; at(u, z) places it on its face."""
    plate(faces, [at(-w, z), at(0, z - h), at(w, z), at(0, z + h)], outward)


def emblem(faces, at, outward, tier, z0, z1, size, pitch, thick):
    """A panel's mark, centred between z0 and z1: one nested chevron per mark number, or a diamond on the Flux (7)."""
    mid = (z0 + z1) / 2
    if tier == 7:  # an outlined diamond (an up chevron and its mirror image) around a solid one, a small one above and below
        half, t = min(size * 0.9, (z1 - z0) / 3.6), thick * 0.8
        chevron(faces, at, outward, mid, half, half, t, t)
        chevron(faces, lambda u, z: at(u, 2 * mid - z), outward, mid, half, half, t, t)
        diamond(faces, at, outward, mid, half * 0.32, half * 0.32)
        for s in (-1, 1):
            diamond(faces, at, outward, mid + s * half * 1.5, half * 0.3, half * 0.3)
        return
    size, pitch, thick = stack(tier, z1 - z0, size, pitch, thick)
    bottom = mid - (size + (tier - 1) * pitch) / 2
    for i in range(tier):
        chevron(faces, at, outward, bottom + i * pitch, size, size, thick, thick)


def housing_lights(faces, tier, recess_z0, recess_z1, row_z):
    x = 100.0
    for side in (-1, 1):  # strips beside the opening
        box(faces, x - 1, x + PROUD + 0.6, *sorted((side * 87.5, side * 91.5)), 0, 120, (1, 0, 0))
    # The belt's row, on the face between the opening and the tube (row_z), where the connector doesn't hide it:
    # one dash per mark number, or the Flux's diamonds.
    n = tier if tier <= 6 else 0
    for i in range(n):
        y = (i - (n - 1) / 2) * 20.0
        box(faces, x - 1, x + PROUD + 0.6, y - 7, y + 7, row_z - 2.5, row_z + 2.5, (1, 0, 0))
    if tier == 7:
        for y, w in ((0, 15.0), (-24, 5.0), (24, 5.0), (-38, 5.0), (38, 5.0)):
            diamond(faces, lambda u, z, y=y: (x + PROUD + 0.6, y + u, z), (1, 0, 0), row_z, w, 4.5)
    # One nested 45-degree chevron per mark number, centred in the back panel's main recess.
    xs = -92.4 - PROUD
    emblem(faces, lambda u, z: (xs, u, z), (-1, 0, 0), tier, recess_z0 + 2, recess_z1 - 2, 20.0, 14.0, 7.0)


# Where the game's white arrow is printed on the tube's side panels (TX_ConveyorLift_Mk6_BC, through the panel UVs:
# z 93.3..128.0, |x| < 34.7). remove_arrows() gives this patch a plain bit of the same panel instead.
ARROW_PATCH = dict(x=38.0, z0=84.0, z1=138.0)


def winding(positions, tri):
    """Which way a triangle on a tube side panel faces along Y (+1 or -1)."""
    (ax, ay, az), (bx, by, bz), (cx, cy, cz) = (positions[i] for i in tri)
    return 1 if (bz - az) * (cx - ax) - (bx - ax) * (cz - az) > 0 else -1


def remove_arrows(positions, normals, uvs, tris):
    """Splits each tube side panel (one quad, |x| < 48.9, z 11.7..188.3) into 3 x 3 cells and maps the middle cell,
    where the arrow is printed, to the plain panel below it (|x| < 30, z 40..85), so our chevrons replace the arrow."""
    panel = [t for t in tris if all(abs(abs(positions[i][1]) - 80.1) < 0.05 and 11 < positions[i][2] < 189 for i in t)
             and max(positions[i][2] for i in t) - min(positions[i][2] for i in t) > 100]
    assert len(panel) == 4, "the tube's side panels changed shape (%d triangles)" % len(panel)
    keep = [t for t in tris if t not in panel]
    positions, normals, uvs = list(positions), list(normals), list(uvs)
    for side in (-1, 1):
        corners = sorted({i for t in panel for i in t if positions[i][1] * side > 0})
        # The panel's UVs are linear in x and z: fit u = a + b x and v = c + d z from its corners.
        stock_winding = winding(positions, next(t for t in panel if positions[t[0]][1] * side > 0))
        lo, hi = min(corners, key=lambda i: positions[i][0]), max(corners, key=lambda i: positions[i][0])
        (x0, u0), (x1, u1) = (positions[lo][0], uvs[lo][0]), (positions[hi][0], uvs[hi][0])
        lo, hi = min(corners, key=lambda i: positions[i][2]), max(corners, key=lambda i: positions[i][2])
        (z0, v0), (z1, v1) = (positions[lo][2], uvs[lo][1]), (positions[hi][2], uvs[hi][1])
        uv_at = lambda x, z: (u0 + (x - x0) * (u1 - u0) / (x1 - x0), v0 + (z - z0) * (v1 - v0) / (z1 - z0))
        p = ARROW_PATCH
        xs, zs = [-48.9, -p["x"], p["x"], 48.9], [11.7, p["z0"], p["z1"], 188.3]
        for i in range(3):
            for j in range(3):
                cell = [(xs[a], zs[b]) for a, b in ((i, j), (i + 1, j), (i + 1, j + 1), (i, j + 1))]
                if (i, j) == (1, 1):  # the arrow: plain panel from lower down, slightly squeezed
                    texture = [uv_at(x * 30 / p["x"], 40 + (z - p["z0"]) * 45 / (p["z1"] - p["z0"])) for x, z in cell]
                else:
                    texture = [uv_at(x, z) for x, z in cell]
                first = len(positions)
                positions += [(x, side * 80.1, z) for x, z in cell]
                normals += [(0.0, float(side), 0.0)] * 4
                uvs += texture
                quad = [first, first + 1, first + 2, first + 3]
                if winding(positions, quad[:3]) != stock_winding:  # wound like the game's triangles it replaces
                    quad = quad[::-1]
                keep += [quad[:3], [quad[0], quad[2], quad[3]]]
    return positions, normals, uvs, keep


def tube_lights(faces, tier):
    for side in (-1, 1):
        # One nested chevron per mark number where the game's arrow was, the same style as on the housings.
        ys = side * (80.1 + PROUD)
        # Up to 40 cm either side of the patch's middle: past the arrow the panel is plain anyway.
        mid = (ARROW_PATCH["z0"] + ARROW_PATCH["z1"]) / 2
        emblem(faces, lambda u, z: (u, ys, z), (0, side, 0), tier, mid - 40, mid + 40, 24.0, 13.0, 8.0)
        # Strips along the ridges either side of the front and back faces (flat at |x| = 94.8 for |y| 45..60):
        # Mk.2 one per ridge, Mk.3 a double line.
        strips = {1: [], 2: [(49.5, 55.5)], 3: [(46.5, 50.5), (54.5, 58.5)]}[marks(tier)]
        for y0, y1 in strips:
            for ys2 in (-1, 1):
                box(faces, *sorted((side * 94.0, side * (94.8 + PROUD + 0.6))), *sorted((ys2 * y0, ys2 * y1)), 12, 188, (side, 0, 0))
        if marks(tier) == 3 or tier == 7:  # Mk.3, Mk.6 and the Flux: along the front and back ridges
            for xs in (-1, 1):
                box(faces, *sorted((xs * 59.0, xs * 64.0)), *sorted((side * 84.2, side * (85.0 + PROUD + 0.6))), 12, 188, (0, side, 0))


# Back panel recesses between the raised slats, probed: bottom housing z 35..109, top housing z -1..77.
LIGHTS = {"Bottom": lambda f, t: housing_lights(f, t, 36, 108, 168), "Mid": tube_lights,
          "Top": lambda f, t: housing_lights(f, t, 0, 76, -52)}


def write_obj(path, source, meshes, lights, lit, bezel):
    """meshes: (material, (positions, normals, uvs, tris)) from the game; lights: our faces, in the "Light" material,
    using U lit for their glowing faces and U bezel for the rest."""
    # OBJ: the importer turns Unreal's left-handed axes into its right-handed ones by negating Y.
    lines, count = ["# generated by scripts/make-lift.py from the game's %s\n" % source, "mtllib Hyperbelt.mtl\n"], 0
    for material, (positions, normals, uvs, tris) in meshes:
        lines += ["v %.4f %.4f %.4f\n" % (x, -y, z) for x, y, z in positions]
        lines += ["vt %.6f %.6f\n" % (u, 1 - v) for u, v in uvs]  # the importer flips V back
        lines += ["vn %.5f %.5f %.5f\n" % (x, -y, z) for x, y, z in normals]
        lines.append("usemtl %s\n" % material)
        # glTF to these OBJ axes, (x, y, z) -> (x, -z, y), is a rotation, so glTF's winding carries over unchanged.
        lines += ["f %d/%d/%d %d/%d/%d %d/%d/%d\n" % tuple(count + i + 1 for v in (a, b, c) for i in (v, v, v)) for a, b, c in tris]
        count += len(positions)
    normal_count = uv_count = count  # the game's vertices share one index for position, UV and normal
    lines += ["vt %.4f 0.5\n" % lit, "vt %.4f 0.5\n" % bezel]
    lines.append("usemtl Light\n")
    for points, n, glows in lights:  # lights are written straight in OBJ space: all are mirror-symmetric in Y
        lines += ["v %.4f %.4f %.4f\n" % p for p in points]
        lines.append("vn %d %d %d\n" % n)
        normal_count += 1
        uv = uv_count + (1 if glows else 2)
        lines.append("f " + " ".join("%d/%d/%d" % (count + k + 1, uv, normal_count) for k in range(len(points))) + "\n")
        count += len(points)
    path.write_text("".join(lines))


def write(path, part, tier):
    mesh = read_glb(vanilla / (PARTS[part] + ".glb"))
    if part == "Mid":
        mesh = remove_arrows(*mesh)
    lights = []
    LIGHTS[part](lights, tier)
    write_obj(path, PARTS[part], [("Vanilla", mesh)], lights, LIT, BEZEL)
    return len(mesh[3]), len(lights)


# The belt: the game's Mk.6 segment (its frame "Belt" and translucent power strip "Strip", both recoloured per tier
# in scripts/make-assets.py) plus 1, 2 or 3 short light bars on the outside of each rail. Probed: the rails' outer
# faces are at |Y| = 97.8 for Z -20.8..17.7, a ridge stands out to 99.2 at Z -3.9..0.8, the tops are at Z = 17.7.
BELT = "SM_ConveyorBelt_Mk6"
BELT_LIT, BELT_BEZEL = 0.12, 0.37  # U of the light and dark metal bands in T_Hyperbelt_* (scripts/make-model.py)


BELT_PROUD = 0.15


def belt_lights(faces, tier):
    # One dash per mark number. They stand only BELT_PROUD off the rail: a belt's end sits inside a lift's housing,
    # which clears the rail by under a centimetre, and anything prouder pokes through its wall.
    n = tier if tier <= 6 else 0
    length, gap, face = 14.0, 6.0, 97.8 + BELT_PROUD
    start = 100 - (n * length + (n - 1) * gap) / 2
    for side in (-1, 1):
        if tier == 7:  # the Flux: a row of diamonds, the middle one long, below the rail's own light
            y = side * face
            for x, w in ((100, 10.0), (83, 3.5), (117, 3.5), (73, 3.5), (127, 3.5)):
                diamond(faces, lambda u, z, x=x: (x + u, y, z), (0, side, 0), 6.5, w, 3.2)
        for i in range(n):
            x = start + i * (length + gap)
            box(faces, x, x + length, *sorted((side * 97.0, side * face)), 4.5, 8.5, (0, side, 0))


def write_belt(path, tier):
    meshes = [("Belt", read_glb(vanilla / (BELT + ".glb"), 1)), ("Strip", read_glb(vanilla / (BELT + ".glb"), 0))]
    lights = []
    belt_lights(lights, tier)
    write_obj(path, BELT, meshes, lights, BELT_LIT, BELT_BEZEL)
    return sum(len(m[1][3]) for m in meshes), len(lights)


if __name__ == "__main__":
    missing = [name for name in [*PARTS.values(), BELT] if not (vanilla / (name + ".glb")).exists()]
    if missing:
        sys.exit("make-lift.py: export these from the game into %s first (docs/lift-models.md): %s" % (vanilla, ", ".join(missing)))
    out.mkdir(parents=True, exist_ok=True)
    (out / "Hyperbelt.mtl").write_text("".join("newmtl %s\nKd 1 1 1\n" % m for m in ("Vanilla", "Belt", "Strip", "Light")))
    for tier in range(1, 8):  # Mk.1 to Mk.6, then the Flux as 7
        for part in PARTS:
            tris, lights = write(out / ("SM_Hyperlift%sMk%d.obj" % (part, tier)), part, tier)
            print("Hyperlift Mk.%d %s: %d game triangles, %d light faces" % (tier, part, tris, lights))
        tris, lights = write_belt(out / ("SM_HyperbeltMk%d.obj" % tier), tier)
        print("Hyperbelt Mk.%d: %d game triangles, %d light faces" % (tier, tris, lights))
