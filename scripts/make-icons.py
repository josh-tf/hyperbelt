"""Renders the build menu icons, the mod icon and preview images from the generated models. Needs numpy and Pillow
(uv run --with numpy --with pillow scripts/make-icons.py).

A small software rasteriser, because the build box has no GPU or Blender. Lighting is flat and lights are drawn
at full brightness without bloom, so previews only show shape, pattern and colour. Run scripts/make-model.py and scripts/make-lift.py first.
Usage: make-icons.py [--previews]   (icons go to assets/icons and Hyperbelt/Resources, previews to preview/)
"""
import importlib.util
import json
import struct
import sys
import zlib
from pathlib import Path

import numpy as np

root = Path(__file__).resolve().parents[1]
assets = root / "assets"


def load_png(path):
    data, i, idat = path.read_bytes(), 8, b""
    while i < len(data):
        n, kind = struct.unpack(">I4s", data[i:i + 8])
        if kind == b"IHDR":
            w, h = struct.unpack(">II", data[i + 8:i + 16])
        if kind == b"IDAT":
            idat += data[i + 8:i + 8 + n]
        i += 12 + n
    return np.frombuffer(zlib.decompress(idat), np.uint8).reshape(h, 1 + w * 4)[:, 1:].reshape(h, w, 4).astype(np.float32) / 255


def save_png(path, image):  # image: float RGBA 0..1
    h, w, _ = image.shape
    rows = b"".join(b"\0" + row.tobytes() for row in (np.clip(image, 0, 1) * 255).astype(np.uint8))

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def load_obj(name):
    """A model from scripts/make-lift.py: positions, per-vertex UVs and triangles per material, with the lights' dark
    bezel faces (the last UV) as "Bezel"."""
    v, vt, tris, material = [], [], {}, None
    for line in open(assets / "derived" / name):
        p = line.split()
        if p[:1] == ["v"]:
            v.append([float(x) for x in p[1:]])
        elif p[:1] == ["vt"]:
            vt.append([float(x) for x in p[1:]])
        elif p[:1] == ["usemtl"]:
            material = p[1]
        elif p[:1] == ["f"]:
            q = [int(x.split("/")[0]) - 1 for x in p[1:]]
            kind = "Bezel" if material == "Light" and int(p[1].split("/")[1]) == len(vt) else material
            tris.setdefault(kind, []).extend((q[0], q[i], q[i + 1]) for i in range(1, len(q) - 1))
    v = np.array(v)
    uv = np.zeros((len(v), 2))
    uv[:len(vt) - 2] = vt[:-2]  # the game's vertices share their index with their UV; the last two are the lights'
    return v, uv, tris


def vanilla_png(name):
    from PIL import Image
    return np.asarray(Image.open(root / "vanilla" / "textures" / (name + ".png")).convert("RGBA"), np.float32) / 255


BEZEL = np.array([[[24 / 255, 25 / 255, 28 / 255, 1]]], np.float32), np.array([[[1, 0.47, 0, 1]]], np.float32)


def load_belt(tier):
    """A Hyperbelt segment: the game's Mk.6 belt (its textures, vanilla/textures) with the light slot and the power
    strip in the tier's colour, and our lights."""
    v, uv, tris = load_obj("SM_HyperbeltMk%d.obj" % tier)
    base, masks = vanilla_png("TX_ConveyorBelt_MK6_BC"), vanilla_png("TX_ConveyorBelt_MK6_Refl")
    base = base.copy()
    lit = masks[..., 2] > 0.5
    base[lit, :3] = np.array(TIER_LIGHTS[tier - 1]) / 255  # the game multiplies the slot by EmissiveColour
    # The strip is translucent and glows; drawn opaque here, as in the game's icon: near white by the rails, deepening
    # to the tier colour mid-belt, streaked along the belt by the game's NoiseStorm (which its material pans).
    # U is how far across the belt a vertex is, V how far along.
    strip_tris = tris.get("Strip", [])
    uv = uv.copy()
    for i in {i for t in strip_tris for i in t}:
        uv[i] = min(abs(v[i, 1]) / 79.1, 1), v[i, 0] / 200
    across = np.linspace(0, 1, 128)[None, :, None]
    colour = np.array(TIER_LIGHTS[tier - 1]) / 255
    noise = np.repeat(vanilla_png("NoiseStorm")[:64, ::4, :1], 4, axis=0)  # stretched 16:1 into streaks along the belt
    streaks = 1 + 0.35 * (noise - noise.mean())
    strip = np.dstack([np.clip((colour + (1 - colour) * (0.3 + 0.6 * across ** 2)) * streaks, 0, 1), np.ones((256, 128, 1))])
    strip_masks = np.zeros((256, 128, 4), np.float32)
    strip_masks[..., 1:3] = 0.2, 0.65  # smooth, and only partly self-lit so the light still shapes it
    return [(v, uv, tris.get("Belt", []), base, masks), (v, uv, strip_tris, strip.astype(np.float32), strip_masks),
            (v, uv, tris.get("Light", []), *glow(TIER_LIGHTS[tier - 1])), (v, uv, tris.get("Bezel", []), *BEZEL)]


def stock_texture(glb, name):
    """A texture embedded in one of the game's exported lift parts (vanilla/, see docs/lift-models.md), as float RGBA.
    The game paints a lift's near-white areas orange through a mask we don't have, so those become paint (alpha 0)."""
    import io
    from PIL import Image
    data = (root / "vanilla" / glb).read_bytes()
    length = struct.unpack_from("<I", data, 12)[0]
    gltf, blob = json.loads(data[20:20 + length]), 20 + length + 8
    image = next(i for i in gltf["images"] if i["name"] == name)
    view = gltf["bufferViews"][image["bufferView"]]
    start = blob + view.get("byteOffset", 0)
    rgba = np.asarray(Image.open(io.BytesIO(data[start:start + view["byteLength"]])).convert("RGBA"), np.float32) / 255
    rgb = rgba[..., :3]
    paint = (rgb.min(-1) > 0.72) & (rgb.max(-1) - rgb.min(-1) < 0.08)
    rgba[..., 3] = np.where(paint, 0, 1)
    return rgba


def load_lift_part(part, tier):
    """A Hyperlift part from scripts/make-lift.py as two meshes: the game's lift with its texture, and our lights."""
    glb, texture = {"Bottom": ("SM_ConveyorLift_Bottom_01.glb", "TX_ConveyorLift_Albedo"),
                    "Mid": ("ConveyorLiftMid_Mk6_static_LOD0.glb", "TX_ConveyorLift_Mk6_BC"),
                    "Top": ("SM_ConveyorLift_Top_01.glb", "TX_ConveyorLift_Albedo")}[part]
    v, uv, tris = load_obj("SM_Hyperlift%sMk%d.obj" % (part, tier))
    base = stock_texture(glb, texture)
    # The game's own lights (the tube's centre stripe) are the vertices its material reads as red.
    red = vertex_red(glb)
    glowing = [t for t in tris.get("Vanilla", []) if all(i < len(red) and red[i] for i in t)]
    plain = [t for t in tris.get("Vanilla", []) if not all(i < len(red) and red[i] for i in t)]
    # In game the stock lights take the tier's colour too (scripts/make-assets.py, LIFT_GLOW).
    return [(v, uv, plain, base, np.zeros_like(base)), (v, uv, glowing, *glow(TIER_LIGHTS[tier - 1])),
            (v, uv, tris.get("Light", []), *glow(TIER_LIGHTS[tier - 1])), (v, uv, tris.get("Bezel", []), *BEZEL)]


def glow(rgb):
    """A 1 px texture and mask for a lit surface."""
    texel = np.ones((1, 1, 4), np.float32)
    texel[..., :3] = np.array(rgb) / 255
    return texel, np.array([[[0, 1, 1, 1]]], np.float32)  # emissive


def vertex_red(glb):
    """Per vertex: is its vertex colour pure red (how the game's lift material marks lit parts)."""
    data = (root / "vanilla" / glb).read_bytes()
    length = struct.unpack_from("<I", data, 12)[0]
    gltf, blob = json.loads(data[20:20 + length]), 20 + length + 8
    accessor = gltf["accessors"][gltf["meshes"][0]["primitives"][0]["attributes"]["_UE_COLOR_0"]]
    view = gltf["bufferViews"][accessor["bufferView"]]
    start, stride = blob + view.get("byteOffset", 0) + accessor.get("byteOffset", 0), view.get("byteStride") or 4
    return [data[start + i * stride] > 200 and data[start + i * stride + 1] < 50 for i in range(accessor["count"])]


def load_lift(tier, height=600):
    """A whole Hyperlift posed like the game's lift icons: bottom housing opening to +X, tube sections every 200 cm,
    top housing at height turned to open to -Y (game part origins)."""
    meshes = []
    turn = np.array([[0, 1, 0], [-1, 0, 0], [0, 0, 1]], float)  # +X to -Y
    for part, zs, rotation in (("Bottom", [0], FLAT), ("Mid", range(200, height - 100, 200), FLAT), ("Top", [height], turn)):
        for mesh in load_lift_part(part, tier):
            meshes += [(mesh[0] @ rotation.T + [0, 0, z], *mesh[1:]) for z in zs]
    # The bellows connector the game puts in each opening (x 0..100 from the opening's rim at x = 100).
    # Inside, the game fades it to black so the opening looks dark; a black cap just behind its mouth (last rib at
    # 88 cm, inner opening |y| < 72, z -14..124) does the same here.
    cap = (np.array([[188, -76, -18], [188, 76, -18], [188, 76, 128], [188, -76, 128]], float), np.zeros((4, 2)),
           [(0, 1, 2), (0, 2, 3), (0, 2, 1), (0, 3, 2)], np.array([[[0, 0, 0, 1]]], np.float32), np.zeros((1, 1, 4), np.float32))
    for z, rotation in ((0, FLAT), (height, turn)):
        meshes.append(((CONNECTOR[0] + [100, 0, 0]) @ rotation.T + [0, 0, z], *CONNECTOR[1:]))
        meshes.append((cap[0] @ rotation.T + [0, 0, z], *cap[1:]))
    return meshes


def load_connector():
    spec = importlib.util.spec_from_file_location("make_lift", root / "scripts" / "make-lift.py")
    make_lift = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(make_lift)
    positions, _, uvs, tris = make_lift.read_glb(root / "vanilla" / "ConveyorLift_Connector.glb")
    base = stock_texture("ConveyorLift_Connector.glb", "TX_ConveyorConnectior_Albedo")
    # Into the OBJ axes the other parts use (Y negated, which flips winding), and OBJ's flipped V.
    return (np.array(positions) * [1, -1, 1], np.array([(u, 1 - v) for u, v in uvs]), [(a, c, b) for a, b, c in tris],
            base, np.zeros_like(base))


TIER_LIGHTS = [(40, 215, 255), (255, 170, 30), (255, 50, 200)]  # scripts/make-model.py TIER_COLOURS
FLAT = np.eye(3)
TIERS = {tier: load_belt(tier) for tier in (1, 2, 3)}
CONNECTOR = load_connector()
LIFTS = {tier: load_lift(tier) for tier in TIERS}


def render(objects, eye, target, fov, w, h, background=None, paint=(1.0, 0.42, 0.08), ss=3):
    """objects: (tier, rotation, offset, segments). Returns float RGBA; transparent unless a background is given."""
    W, H = w * ss, h * ss
    eye, target = np.array(eye, float), np.array(target, float)
    f = (target - eye) / np.linalg.norm(target - eye)
    right = np.cross(f, [0, 0, 1]) if abs(f[2]) < 0.99 else np.array([0.0, -1.0, 0.0])
    right /= np.linalg.norm(right)
    camera = np.stack([right, np.cross(right, f), f]).T
    colour, alpha, depth = np.zeros((H, W, 3), np.float32), np.zeros((H, W), np.float32), np.full((H, W), np.inf, np.float32)
    focal = (H / 2) / np.tan(np.radians(fov) / 2)
    light = np.array([0.35, -0.45, 0.82]) / np.linalg.norm([0.35, -0.45, 0.82])
    for tier, rotation, offset, segments in objects:
        for verts, uv, tris, base, masks, segment in (
                [(*m, i) for m in TIERS[tier] for i in range(segments)] if isinstance(tier, int) else [(*m, 0) for m in LIFTS[tier[1]]]):
            th, tw = base.shape[:2]
            P = (verts + [200 * segment, 0, 0]) @ rotation.T + offset
            C = (P - eye) @ camera
            sx, sy = W / 2 + C[:, 0] / C[:, 2] * focal, H / 2 - C[:, 1] / C[:, 2] * focal
            for a, b, c in tris:
                if min(C[a, 2], C[b, 2], C[c, 2]) < 1:
                    continue
                n = np.cross(P[b] - P[a], P[c] - P[a])
                n /= np.linalg.norm(n)
                if np.dot(n, P[a] - eye) > 0:
                    continue  # facing away
                x0, x1 = int(max(0, min(sx[[a, b, c]]))), int(min(W - 1, max(sx[[a, b, c]]) + 1))
                y0, y1 = int(max(0, min(sy[[a, b, c]]))), int(min(H - 1, max(sy[[a, b, c]]) + 1))
                den = (sy[b] - sy[c]) * (sx[a] - sx[c]) + (sx[c] - sx[b]) * (sy[a] - sy[c])
                if x0 >= x1 or y0 >= y1 or abs(den) < 1e-9:
                    continue
                gx, gy = np.meshgrid(np.arange(x0, x1 + 1) + .5, np.arange(y0, y1 + 1) + .5)
                wa = ((sy[b] - sy[c]) * (gx - sx[c]) + (sx[c] - sx[b]) * (gy - sy[c])) / den
                wb = ((sy[c] - sy[a]) * (gx - sx[c]) + (sx[a] - sx[c]) * (gy - sy[c])) / den
                wc = 1 - wa - wb
                z = 1 / np.maximum(wa / C[a, 2] + wb / C[b, 2] + wc / C[c, 2], 1e-9)
                hit = (wa >= 0) & (wb >= 0) & (wc >= 0) & (z < depth[y0:y1 + 1, x0:x1 + 1])
                if not hit.any():
                    continue
                u = (wa * uv[a, 0] / C[a, 2] + wb * uv[b, 0] / C[b, 2] + wc * uv[c, 0] / C[c, 2]) * z
                v = 1 - (wa * uv[a, 1] / C[a, 2] + wb * uv[b, 1] / C[b, 2] + wc * uv[c, 1] / C[c, 2]) * z
                tx, ty = np.clip((u * tw).astype(int), 0, tw - 1), (v * th).astype(int) % th
                texel, mask = base[ty, tx], masks[ty, tx]
                albedo = texel[..., :3] ** 2.2
                albedo = np.where(texel[..., 3:4] < 0.5, albedo * np.array(paint), albedo)
                facing = max(np.dot(n, light), 0)
                shine = mask[..., 0:1] * (1 - mask[..., 1:2]) * 0.12 * facing ** 6
                # Lights are unshaded and as bright as their hue allows, so amber stays amber instead of clipping
                # to yellow.
                emit = mask[..., 2:3]
                shaded = (albedo * (0.30 + 0.75 * facing) + shine) * (1 - emit) \
                    + albedo / np.maximum(albedo.max(-1, keepdims=True), 1e-6) * emit
                colour[y0:y1 + 1, x0:x1 + 1][hit] = shaded[hit]
                alpha[y0:y1 + 1, x0:x1 + 1][hit] = 1
                depth[y0:y1 + 1, x0:x1 + 1][hit] = z[hit]
    colour = np.clip(colour, 0, 1) ** (1 / 2.2)
    if background is not None:
        colour = np.where(alpha[..., None] > 0, colour, np.array(background, np.float32))
        alpha[:] = 1
    image = np.dstack([colour * alpha[..., None], alpha]).reshape(h, ss, w, ss, 4).mean((1, 3))
    image[..., :3] /= np.maximum(image[..., 3:4], 1e-6)  # undo the premultiply used for clean edges
    return image


icons = assets / "icons"
# The game's Mk.6 belt icon's camera, fitted to its silhouette (IoU 0.94 against vanilla/textures/ConveyorMk6_512):
# azimuth -139.8, elevation 31.7, fov 12.6, 1304 cm from a point just off the segment's centre.
CORNER = dict(eye=(-734.4, -703.8, 659.1), target=(112.5, 13.1, -25.8), fov=12.62)
THREE = [(tier, FLAT, (0, (2 - tier) * 215, 0), 1) for tier in TIERS]  # Mk.1 nearest the camera
for tier in TIERS:
    save_png(icons / ("Icon_HyperbeltMk%d.png" % tier), render([(tier, FLAT, (0, 0, 0), 1)], w=256, h=256, **CORNER))
    # The game's Mk.6 lift icon's camera, fitted the same way (IoU 0.91 against vanilla/textures/ConveyorLiftMk6_512):
    # azimuth -21.7, elevation 13.3, fov 20.4, 2512 cm from the lift's middle.
    save_png(icons / ("Icon_HyperliftMk%d.png" % tier),
             render([(("lift", tier), FLAT, (0, 0, 0), 1)], (2292.7, -929.9, 923.4), (21.8, -24.9, 344.3), 20.44, 256, 256))
# The research tree's icon in the MAM, and the mod icon: all three tiers together.
save_png(icons / "Icon_HyperbeltResearch.png", render(THREE, (100 - 700, -700, 560), (100, 0, -5), 33, 256, 256))


def flat_icon(size=128, ss=4):
    """The mod icon: a gauge with its needle in the top zone, sitting on a belt. Flat white on transparent."""
    g = (np.arange(size * ss) + .5) / (size * ss)
    X, Y = np.meshgrid(g, g)

    def mask(polygons):
        m = np.zeros_like(X, bool)
        for p in polygons:
            inside = np.zeros_like(X, bool)
            for (x0, y0), (x1, y1) in zip(p, p[1:] + p[:1]):
                if y0 != y1:
                    inside ^= (((y0 <= Y) & (Y < y1)) | ((y1 <= Y) & (Y < y0))) & (X < x0 + (Y - y0) * (x1 - x0) / (y1 - y0))
            m |= inside
        return m

    cx, cy = .5, .56

    def at(r, a):
        return cx + r * np.cos(np.radians(a)), cy - r * np.sin(np.radians(a))

    def arc(r0, r1, a0, a1, n=40):
        angles = [a0 + (a1 - a0) * i / n for i in range(n + 1)]
        return [at(r1, a) for a in angles] + [at(r0, a) for a in reversed(angles)]

    def chevron(x, y0=.715, y1=.865, t=.07, d=.075):
        mid = (y0 + y1) / 2
        return [(x, y0), (x + t, y0), (x + t + d, mid), (x + t, y1), (x, y1), (x + d, mid)]

    white = mask([arc(.33, .40, 180, 48), arc(.29, .44, 40, 0),                                # dial and its top zone
                  [at(.035, 104), at(.31, 14), at(.035, -76), at(.056, 194)],                   # needle at max
                  [at(.06, a) for a in range(0, 360, 6)]]                                       # hub
                 + [arc(.25, .31, a - 2.2, a + 2.2, 4) for a in (180, 147, 114, 81)]            # ticks
                 + [[(.08, .68), (.92, .68), (.92, .90), (.08, .90)]])                          # belt
    white &= ~mask([chevron(x) for x in (.16, .36, .56, .76)])
    rgba = np.dstack([np.ones(white.shape + (3,)), white.astype(float)])
    return rgba.reshape(size, ss, size, ss, 4).mean((1, 3))


save_png(root / "Hyperbelt" / "Resources" / "Icon128.png", flat_icon())
if "--previews" in sys.argv:
    dark = (0.16, 0.17, 0.19)
    for tier in TIERS:
        save_png(root / "preview" / ("hyperbelt-mk%d.png" % tier),
                 render([(tier, FLAT, (0, 0, 0), 4)], (-260, -330, 230), (330, 0, -10), 38, 1400, 800, dark, ss=2))
    save_png(root / "preview" / "hyperbelt-tiers.png",
             render([(tier, FLAT, (0, (tier - 2) * 230, 0), 3) for tier in TIERS], (-280, -520, 330), (300, 0, 0), 42, 1400, 800, dark, ss=2))
print("Hyperbelt icons written to", icons)
