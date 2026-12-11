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


# The lift parts' own metallic/roughness maps aren't exported: painted metal, moderately rough, all over.
PAINTED_METAL = np.array([[[0.6, 0.45, 0, 1]]], np.float32)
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
    streaks = 1 + 0.12 * (noise - noise.mean())
    strip = np.dstack([np.clip((colour + (1 - colour) * (0.68 + 0.3 * across ** 2)) * streaks, 0, 1), np.ones((256, 128, 1))])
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
    lit = lambda t: all(i < len(red) and red[i] for i in t) or (part == "Mid" and glass(v[list(t)].mean(0)))
    glowing = [t for t in tris.get("Vanilla", []) if lit(t)]
    plain = [t for t in tris.get("Vanilla", []) if not lit(t)]
    # In game the stock lights take the tier's colour too (scripts/make-assets.py, LIFT_GLOW).
    # Lit glass reads pale in the game's icon, so the stock lights get the tier colour washed towards white.
    pale = [255 - (255 - c) * 0.45 for c in TIER_LIGHTS[tier - 1]]
    return [(v, uv, plain, base, PAINTED_METAL), (v, uv, glowing, *glow(pale)),
            (v, uv, tris.get("Light", []), *glow(TIER_LIGHTS[tier - 1])), (v, uv, tris.get("Bezel", []), *BEZEL)]


def glass(centre):
    """The tube's light stripe: the curved glass down the middle of its two narrow sides (|x| 87..90, |y| < 12). Its
    vertex colour doesn't mark it, but it is the light in the game's icon."""
    return abs(centre[0]) > 86 and abs(centre[1]) < 12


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


def load_lift(tier, height=800):
    """A whole Hyperlift posed like the game's lift icons: bottom housing opening to +X, tube sections every 200 cm,
    top housing at height turned a quarter (game part origins)."""
    meshes = []
    turn = TOP_TURN
    for part, zs, rotation in (("Bottom", [0], FLAT), ("Mid", range(200, height - 100, 200), MID_TURN), ("Top", [height], turn)):
        for mesh in load_lift_part(part, tier):
            meshes += [(mesh[0] @ rotation.T + [0, 0, z], *mesh[1:]) for z in zs]
    # The bellows connector the game puts in each opening (x 0..100 from the opening's rim at x = 100).
    # Inside, the game fades it to black so the opening looks dark; a black cap just behind its mouth (last rib at
    # 88 cm, inner opening |y| < 72, z -14..124) does the same here.
    cap = (np.array([[188, -76, -18], [188, 76, -18], [188, 76, 128], [188, -76, 128]], float), np.zeros((4, 2)),
           [(0, 1, 2), (0, 2, 3), (0, 2, 1), (0, 3, 2)], np.array([[[0, 0, 0, 1]]], np.float32),
           np.array([[[0, 1, 1, 1]]], np.float32))  # unlit, so it stays black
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
            base, PAINTED_METAL)


TIER_LIGHTS = [(40, 215, 255), (255, 170, 30), (255, 50, 200), (70, 255, 90), (255, 60, 45), (150, 90, 255), (255, 255, 255)]  # scripts/make-model.py TIER_COLOURS
FLAT = np.eye(3)
# As in the game's lift icon: the top housing turned a quarter round, so both openings face the camera (top one to its
# left, bottom one to its right). The half turn fits the silhouette as well but shows the openings facing away.
TOP_TURN = np.array([[0.0, -1.0, 0.0], [1.0, 0.0, 0.0], [0.0, 0.0, 1.0]])
# The tube turned a quarter too, so its chevron panels face the camera's right and its light stripe its left.
MID_TURN = np.array([[0.0, 1.0, 0.0], [-1.0, 0.0, 0.0], [0.0, 0.0, 1.0]])
TIERS = {tier: load_belt(tier) for tier in range(1, 8)}  # 7 is the Flux
CONNECTOR = load_connector()
LIFTS = {tier: load_lift(tier) for tier in TIERS}


def blur(a, r):
    """Box blur of radius r, twice (close to a Gaussian)."""
    for _ in range(2):
        for axis in (0, 1):
            c = np.cumsum(np.pad(a, [(r + 1, r) if i == axis else (0, 0) for i in (0, 1)], mode="edge"), axis=axis)
            a = (np.take(c, range(2 * r + 1, c.shape[axis]), axis) - np.take(c, range(0, c.shape[axis] - 2 * r - 1), axis)) / (2 * r + 1)
    return a


def occlusion(depth, alpha, r):
    """Screen-space ambient occlusion: pixels lying deeper than their surroundings (crevices, inside corners) darken,
    like the contact shadows in the game's icons. 1 = open, down to 0.45 in deep recesses."""
    d = np.where(alpha > 0, depth, np.nan)
    d = np.where(np.isnan(d), np.nanmax(d) + 1000, d)
    deeper = np.clip((d - blur(d, r)) / 12, 0, 1) + 0.5 * np.clip((d - blur(d, r // 3 + 1)) / 4, 0, 1)
    return 1 - 0.55 * np.clip(deeper, 0, 1)


def render(objects, eye, target, fov, w, h, background=None, paint=(1.0, 0.42, 0.08), ss=3):
    """objects: (tier, rotation, offset, segments). Returns float RGBA; transparent unless a background is given."""
    W, H = w * ss, h * ss
    eye, target = np.array(eye, float), np.array(target, float)
    f = (target - eye) / np.linalg.norm(target - eye)
    right = np.cross(f, [0, 0, 1]) if abs(f[2]) < 0.99 else np.array([0.0, -1.0, 0.0])
    right /= np.linalg.norm(right)
    camera = np.stack([right, np.cross(right, f), f]).T
    colour, alpha, depth = np.zeros((H, W, 3), np.float32), np.zeros((H, W), np.float32), np.full((H, W), np.inf, np.float32)
    glowing = np.zeros((H, W), np.float32)
    focal = (H / 2) / np.tan(np.radians(fov) / 2)
    # Studio lighting like the game's icons: a soft environment (bright above, dark below) that metal reflects, a key
    # light from above the camera's right and a weaker fill from its left.
    back = -f
    key = right * 0.55 + np.array([0, 0, 0.75]) + back * 0.45
    key /= np.linalg.norm(key)
    reach = np.linalg.norm(target - eye)
    lamp = target + key * 600  # the key is a lamp 6 m off, so surfaces darken away from it as in the game's icons
    fill = right * -0.8 + np.array([0, 0, 0.15]) + back * 0.4
    fill /= np.linalg.norm(fill)
    for tier, rotation, offset, segments in objects:
        for verts, uv, tris, base, masks, segment in (
                [(*m, i) for m in TIERS[tier] for i in range(segments)] if isinstance(tier, int) else [(*m, 0) for m in LIFTS[tier[1]]]):
            th, tw = base.shape[:2]
            # The models are in OBJ axes (Unreal's Y negated); back to Unreal's, which mirrors, so normals flip below.
            P = ((verts + [200 * segment, 0, 0]) @ rotation.T + offset) * [1, -1, 1]
            C = (P - eye) @ camera
            sx, sy = W / 2 + C[:, 0] / C[:, 2] * focal, H / 2 - C[:, 1] / C[:, 2] * focal
            for a, b, c in tris:
                if min(C[a, 2], C[b, 2], C[c, 2]) < 1:
                    continue
                n = np.cross(P[c] - P[a], P[b] - P[a])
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
                mh, mw = masks.shape[:2]
                texel, mask = base[ty, tx], masks[ty * mh // th, tx * mw // tw]  # masks may be smaller (one texel)
                albedo = texel[..., :3] ** 2.2
                albedo = np.where(texel[..., 3:4] < 0.5, albedo * np.array(paint), albedo)
                # Per pixel: where it is, which way the camera sees it, and what it mirrors.
                world = (wa[..., None] * P[a] / C[a, 2] + wb[..., None] * P[b] / C[b, 2] + wc[..., None] * P[c] / C[c, 2]) * z[..., None]
                view = eye - world
                view /= np.linalg.norm(view, axis=-1, keepdims=True)
                ndv = np.clip(view @ n, 0, 1)[..., None]
                r = 2 * ndv * n - view
                painted = texel[..., 3:4] < 0.5  # FICSIT paint is a metallic finish
                metal = np.where(painted, 0.85, mask[..., 0:1])
                rough = np.clip(np.where(painted, 0.35, mask[..., 1:2]), 0.08, 1)
                gloss = 1 - rough
                sky = 0.18 + 1.0 * (0.5 + 0.5 * r[..., 2:3]) ** 1.3
                to_lamp = lamp - world
                near = np.minimum((600 / np.linalg.norm(to_lamp, axis=-1, keepdims=True)) ** 2, 1.2)  # no hot spot next to it
                to_lamp /= np.linalg.norm(to_lamp, axis=-1, keepdims=True)
                highlight = 1.6 * near * np.clip((r * to_lamp).sum(-1, keepdims=True), 0, 1) ** (4 + 160 * gloss ** 2) \
                    + 0.5 * np.clip(r @ fill, 0, 1)[..., None] ** (4 + 80 * gloss ** 2)
                f0 = 0.04 + (albedo - 0.04) * metal
                fresnel = f0 + (1 - f0) * (1 - ndv) ** 5 * gloss
                reflected = (sky * (0.35 + 0.65 * gloss) * (0.55 + 0.45 * near) + highlight * gloss) * fresnel
                diffuse = albedo * (1 - metal * 0.85) * (0.16 + 0.2 * (0.5 + 0.5 * n[2])
                                                        + 0.95 * near * np.clip(to_lamp @ n, 0, 1)[..., None]
                                                        + 0.3 * max(np.dot(n, fill), 0))
                # Lights are unshaded and as bright as their hue allows, so amber stays amber instead of clipping
                # to yellow.
                emit = mask[..., 2:3]
                # The game's icons fall off into the distance: nearer surfaces are brighter.
                depth_light = np.clip(1 + 2.4 * (reach - np.linalg.norm(world - eye, axis=-1, keepdims=True)) / reach, 0.6, 1.25)
                shaded = (diffuse + reflected) * depth_light * (1 - emit) + albedo / np.maximum(albedo.max(-1, keepdims=True), 1e-6) * emit
                colour[y0:y1 + 1, x0:x1 + 1][hit] = shaded[hit]
                alpha[y0:y1 + 1, x0:x1 + 1][hit] = 1
                depth[y0:y1 + 1, x0:x1 + 1][hit] = z[hit]
                glowing[y0:y1 + 1, x0:x1 + 1][hit] = emit[..., 0][hit]
    colour *= (1 - (1 - occlusion(depth, alpha, 6 * ss)) * (1 - glowing))[..., None]
    colour = np.clip(colour, 0, 1) ** (1 / 2.2)
    if background is not None:
        colour = np.where(alpha[..., None] > 0, colour, np.array(background, np.float32))
        alpha[:] = 1
    image = np.dstack([colour * alpha[..., None], alpha]).reshape(h, ss, w, ss, 4).mean((1, 3))
    image[..., :3] /= np.maximum(image[..., 3:4], 1e-6)  # undo the premultiply used for clean edges
    return image


icons = assets / "icons"
# The game's Mk.6 belt icon's camera, fitted to its silhouette (IoU 0.94 against vanilla/textures/ConveyorMk6_512):
# azimuth -139.8, elevation 31.7, fov 12.6, 1304 cm from a point just off the segment's centre (the belt is symmetric,
# so this was fitted before the renderer stopped mirroring and still holds).
# The game's belt icon shows its painted rail tops as a muted bronze, not the bright orange of the lifts.
BELT_PAINT = (0.5, 0.27, 0.13)
CORNER = dict(eye=(-734.4, -703.8, 659.1), target=(112.5, 13.1, -25.8), fov=12.62)
THREE = [(tier, FLAT, (0, (2 - tier) * 215, 0), 1) for tier in (1, 2, 3)]  # Mk.1 nearest the camera
for tier in TIERS:
    save_png(icons / ("Icon_HyperbeltMk%d.png" % tier), render([(tier, FLAT, (0, 0, 0), 1)], w=256, h=256, paint=BELT_PAINT, **CORNER))
    # The game's Mk.6 lift icon's camera, fitted to an 8 m lift's silhouette and its two dark openings (score 0.80 against
    # vanilla/textures/ConveyorLiftMk6_512): azimuth -41.0, elevation 29.9, fov 19.4, 2970 cm from its middle.
    save_png(icons / ("Icon_HyperliftMk%d.png" % tier),
             render([(("lift", tier), FLAT, (0, 0, 0), 1)], (1931.1, -1714.3, 1910.1), (-10.8, -23.7, 429.0), 19.43, 256, 256))
# The research tree's icon in the MAM: the first three tiers together.
save_png(icons / "Icon_HyperbeltResearch.png", render(THREE, (100 - 700, -700, 560), (100, 0, -5), 33, 256, 256, paint=BELT_PAINT))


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


def hyper_tab_icon(size=128, ss=8):
    """The shared Hyper build menu tab: a white italic H with speed lines, solid like the game's own tab icons.
    Hyperpipes and Hyperspawner draw the same one; keep the three copies alike."""
    from PIL import Image, ImageDraw
    n = size * ss
    image = Image.new("L", (n, n), 0)
    draw = ImageDraw.Draw(image)
    lean = 0.22  # italic slant, x per unit of height

    def bar(x0, y0, x1, y1):  # a slanted box in a 0..100 square, 4 units of margin
        k = n * 0.92 / 100

        def at(x, y):
            return (n * 0.04 + (x + lean * (100 - y) - 12) * k, n * 0.04 + y * k)
        draw.polygon([at(x0, y0), at(x1, y0), at(x1, y1), at(x0, y1)], fill=255)
    bar(34, 10, 52, 90), bar(70, 10, 88, 90), bar(40, 41, 82, 59)  # the H
    for y, length in ((22, 22), (48, 30), (74, 22)):                 # speed lines
        bar(30 - length, y, 26, y + 7)
    alpha = np.asarray(image.resize((size, size), Image.Resampling.LANCZOS), np.float32) / 255
    return np.dstack([np.full(alpha.shape + (3,), 245 / 255), alpha])


save_png(root / "Hyperbelt" / "Resources" / "Icon128.png", flat_icon())
save_png(assets / "icons" / "T_HyperCategory_128.png", hyper_tab_icon())
if "--previews" in sys.argv:
    dark = (0.16, 0.17, 0.19)
    for tier in TIERS:
        save_png(root / "preview" / ("hyperbelt-mk%d.png" % tier),
                 render([(tier, FLAT, (0, 0, 0), 4)], (-260, -330, 230), (330, 0, -10), 38, 1400, 800, dark, ss=2))
    save_png(root / "preview" / "hyperbelt-tiers.png",
             render([(tier, FLAT, (0, (tier - 2) * 230, 0), 3) for tier in TIERS], (-280, -520, 330), (300, 0, 0), 42, 1400, 800, dark, ss=2))
print("Hyperbelt icons written to", icons)
