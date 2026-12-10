"""Writes the small textures for Hyperbelt's added lights. Stdlib only. The belt and lift models themselves are the
game's Mk.6 ones with our lights (scripts/make-lift.py).

Belt lights use the game's belt material (MM_ConveyorBelt), so the spline bends them with the belt: U below 0.4975 is
static frame, BaseColour alpha above 0.5 is unpainted, Relf is R metallic, G roughness, B emissive mask, A AO.
"""
import struct
import zlib
from pathlib import Path

out = Path(__file__).resolve().parents[1] / "assets"
out.mkdir(exist_ok=True)


def png(path, pixel, size=512):
    rows = b"".join(b"\0" + bytes(c for x in range(size) for c in pixel(x / size, y / size)) for y in range(size))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


TIER_COLOURS = [(40, 215, 255), (255, 170, 30), (255, 50, 200), (70, 255, 90), (255, 60, 45), (150, 90, 255), (255, 255, 255)]
# Mk.1 cyan, Mk.2 amber, Mk.3 magenta, Mk.4 green, Mk.5 red, Mk.6 violet, Flux (7) white


def write_belt_textures(tier):
    """U 0..0.25 the tier's light, 0.25..0.5 dark metal (the lights' bezels); scripts/make-lift.py BELT_LIT, BELT_BEZEL."""
    def texel(u):  # (rgb, metallic, roughness, emissive)
        return (TIER_COLOURS[tier - 1], 0, 128, 255) if u < 0.25 else ((24, 25, 28), 255, 120, 0)
    png(out / ("T_Hyperbelt_BC_Mk%d.png" % tier), lambda u, v: (*texel(u)[0], 255), size=16)
    png(out / ("T_Hyperbelt_MREO_Mk%d.png" % tier), lambda u, v: (*texel(u)[1:], 255), size=16)


# The Hyperlift's added lights (scripts/make-lift.py adds them to the game's Mk.6 parts) use a 16 px texture whose
# 0.5..0.75 U band is the tier's light; the rest is unused by them.
def write_lift_textures(tier):
    def texel(u):  # (rgb, paint alpha, metallic, roughness, emissive, paint mask)
        if u < 0.25:
            return (205, 205, 205), 96, 255, 110, 0, 255
        if u < 0.5:
            return (24, 25, 28), 255, 255, 120, 0, 0
        if u < 0.75:
            return TIER_COLOURS[tier - 1], 255, 0, 128, 255, 0
        return (120, 124, 130), 255, 255, 90, 0, 0
    # For the game's factory material (MM_FactoryBaked): albedo, ReflectionMap (metal, rough, emissive), AOMasks
    # (AO, primary paint, secondary paint).
    png(out / ("T_Hyperlift_BC_Mk%d.png" % tier), lambda u, v: (*texel(u)[0], 255), size=16)
    png(out / ("T_Hyperlift_Refl_Mk%d.png" % tier), lambda u, v: (*texel(u)[2:5], 255), size=16)
    png(out / ("T_Hyperlift_AOMasks_Mk%d.png" % tier), lambda u, v: (255, texel(u)[5], 0, 255), size=16)


if __name__ == "__main__":
    for tier in range(1, len(TIER_COLOURS) + 1):
        write_belt_textures(tier)
        write_lift_textures(tier)
    png(out / "T_Hyperlift_N.png", lambda u, v: (128, 128, 255, 255), size=16)
