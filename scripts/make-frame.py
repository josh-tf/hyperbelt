"""Writes each tier's copy of the game's Mk.6 belt colour texture with its light slot in the tier colour
(assets/derived/T_HyperbeltFrame_BC_MkN.png): by day the slot shows its white paint, not its glow.
Needs numpy and Pillow (build.sh runs it with uv) and the textures in vanilla/textures (docs/lift-models.md).
The slot is where the game's Relf texture marks emission (its blue channel)."""
from pathlib import Path

import numpy as np
from PIL import Image

root = Path(__file__).resolve().parents[1]
TIER_COLOURS = [(40, 215, 255), (255, 170, 30), (255, 50, 200), (70, 255, 90), (255, 60, 45), (150, 90, 255), (255, 255, 255)]  # scripts/make-model.py

base = np.asarray(Image.open(root / "vanilla/textures/TX_ConveyorBelt_MK6_BC.png").convert("RGBA"), np.float32)
glow = np.asarray(Image.open(root / "vanilla/textures/TX_ConveyorBelt_MK6_Refl.png").convert("RGBA"), np.float32)[..., 2:3] / 255
assert base.shape[:2] == glow.shape[:2] and 0.002 < (glow > 0.5).mean() < 0.05, "the Mk.6 belt textures changed"
for tier, colour in enumerate(TIER_COLOURS, 1):
    tinted = base.copy()
    tinted[..., :3] = base[..., :3] * (1 - glow) + np.array(colour, np.float32) * glow
    Image.fromarray(tinted.round().astype(np.uint8)).save(root / "assets/derived" / ("T_HyperbeltFrame_BC_Mk%d.png" % tier))
print("Hyperbelt frame textures: light slot is %.1f%% of the texture" % (100 * (glow > 0.5).mean()))
