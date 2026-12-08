# Hyperbelt

![Hyperbelt](docs/media/banner.png)

An unofficial [Satisfactory](https://www.satisfactorygame.com/) mod. Three tiers of conveyor belt and lift, with the speed of each tier set per save, from 1,200 up to 120,000 items a minute, without losing items. Get it on [ficsit.app](https://ficsit.app/mod/Hyperbelt) or from [GitHub releases](https://github.com/josh-tf/hyperbelt/releases/latest).

Built for Satisfactory 1.2.6 (CL520140) with SML 3.12.1. Windows client, plus Windows and Linux dedicated servers (servers untested so far). Compatible with [Teleport Logistics](https://ficsit.app/mod/TeleportLogistics).

**Why it doesn't lose items.** Most faster-belt mods just raise the belt's speed value. Past a few thousand items a minute, an item can then jump further in one frame than the game's belt code expects, so items go missing, belts jam, or machines at the end can't keep up. Hyperbelt keeps the speed in range instead: it splits each frame into small steps, but only for the fast belts and the buildings on their ends, and runs the game's own belt code for each step. No item ever moves further per step than on a vanilla Mk.6, and the rest of your factory ticks exactly as it does in vanilla, so the cost depends on how many fast belts you have, not how big your factory is.

## Get started

1. Research the **Hyperbelt** tree in the MAM, one tier at a time.
2. Build a **Hyperbelt** or **Hyperlift** from the build menu, next to the Mk.6 belt and lift.
3. To change a tier's speed, open pause menu > **Session Settings**.

| Tier | Default speed | Research (MAM) | Belt (lift costs double) |
| --- | --- | --- | --- |
| Mk.1 | 2,400 / min | 100 Alclad Aluminum Sheet, 100 Aluminum Casing, 50 Computer | 2 Alclad Aluminum Sheet |
| Mk.2 | 10,000 / min | 50 Supercomputer, 50 Turbo Motor, 50 Fused Modular Frame | 2 Alclad Aluminum Sheet, 1 Heat Sink |
| Mk.3 | 30,000 / min | 100 Ficsite Trigon, 50 Time Crystal, 25 Superposition Oscillator | 1 Ficsite Trigon, 1 Time Crystal, 1 Heat Sink |

Each tier's slider runs from 1,200 to 120,000 items a minute, and the save keeps its settings. A belt chain at or below 2,400 a minute runs exactly as the game runs it. A faster chain costs the host a little CPU per belt, more the faster it runs; the rest of the factory is untouched.

**[How it works](https://github.com/josh-tf/hyperbelt/wiki/How-it-works)** · [Report a problem](https://github.com/josh-tf/hyperbelt/issues)

Use the same mod version on host and clients, and keep a backup of saves you test with.

## See also

**[Teleport Logistics](https://ficsit.app/mod/TeleportLogistics)** ([GitHub](https://github.com/josh-tf/teleport-logistics)): send items and fluids between distant factories over named routes, and travel between your outposts.

## Development

```sh
bash scripts/build.sh
```

[Belt and lift models](docs/lift-models.md) · [Research notes](research/README.md)

## Credits

Belt and lift models are the game's own Mk.6 parts with per-tier lights. Satisfactory and FICSIT belong to Coffee Stain.
