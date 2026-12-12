"""Renders the build menu icons (scripts/render-icons-blender.py, in Blender) into assets/icons, and draws the mod icon
(Hyperbelt/Resources) and the shared Hyper tab icon. Run scripts/make-model.py and scripts/make-lift.py first, then:
    uv run --with numpy --with pillow scripts/make-icons.py
"""
import struct
import subprocess
import zlib
from pathlib import Path

import numpy as np

root = Path(__file__).resolve().parents[1]
assets = root / "assets"


def save_png(path, image):  # image: float RGBA 0..1
    h, w, _ = image.shape
    rows = b"".join(b"\0" + row.tobytes() for row in (np.clip(image, 0, 1) * 255).astype(np.uint8))

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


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


subprocess.run(["blender", "-b", "--factory-startup", "--python", str(root / "scripts/render-icons-blender.py"), "--", str(assets / "icons")],
               check=True, stdout=subprocess.DEVNULL)
save_png(root / "Hyperbelt" / "Resources" / "Icon128.png", flat_icon())
save_png(assets / "icons" / "T_HyperCategory_128.png", hyper_tab_icon())
print("Hyperbelt icons written to", assets / "icons")
