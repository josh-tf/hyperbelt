# Hyperbelt

![Hyperbelt](docs/media/banner.png)

[![Get it on ficsit.app](https://img.shields.io/badge/Get%20it%20on-ficsit.app-f28a1e?style=for-the-badge)](https://ficsit.app/mod/Hyperbelt)

An unofficial [Satisfactory](https://www.satisfactorygame.com/) mod: faster belts and lifts in seven additional tiers. You set the speed of Mk.1 to Mk.6 per save and type the Flux's into each run: from 1,200 up to 120,000 items a minute (240,000 on the Flux), without losing items. Get it on [ficsit.app](https://ficsit.app/mod/Hyperbelt) or from [GitHub releases](https://github.com/josh-tf/hyperbelt/releases/latest).

![A Hyperbelt Flux running at 240,000 items a minute](docs/media/flux-240k.jpg)

Built for Satisfactory 1.2.6 (CL520140) with SML 3.12.1. Windows client, plus Windows and Linux dedicated servers. Compatible with [Teleport Logistics](https://ficsit.app/mod/TeleportLogistics).

**Why it doesn't lose items.** Most faster-belt mods just raise the belt's speed value. Past a few thousand items a minute, an item can then jump further in one frame than the game's belt code expects, so items go missing, belts jam, or machines at the end can't keep up. Hyperbelt keeps the speed in range instead: it splits each frame into small steps, but only for the fast belts and the buildings on their ends, and runs the game's own belt code for each step. No item ever moves further per step than on a vanilla Mk.6, and the rest of your factory ticks exactly as it does in vanilla, so the cost depends on how many fast belts you have, not how big your factory is.

## Get started

1. Research the **Hyperbelt** tree in the MAM, one tier at a time.
2. Build a **Hyperbelt** or **Hyperlift** from the build menu: they have their own **Hyperbelts** and **Hyperlifts** sections, after Conveyor Belts and Conveyor Lifts. Prefer them in one place? Pause menu > **Mods** > **Hyperbelt** > **Show in the Hyper build menu tab** moves them to their own **Hyper** tab, shared with the other Hyper mods when installed.
3. To change a tier's speed, open pause menu > **Mod Savegame Settings**.
4. Look at a placed Hyperbelt or Hyperlift to see its speed.

![Hyperbelt Mk.1 to Mk.6 and the Flux, with their default speeds: 2,400, 10,000, 30,000, 60,000, 90,000 and 120,000 a minute, and up to 240,000 on the Flux](docs/media/lineup-belts.png)

![Hyperlift Mk.1 to Mk.6 and the Flux, at the same speeds as the belts](docs/media/lineup-lifts.png)

| Tier | Default speed | Research (MAM) | Belt (lift costs double) |
| --- | --- | --- | --- |
| Mk.1 | 2,400 / min | 100 Alclad Aluminum Sheet, 100 Aluminum Casing, 50 Computer | 2 Alclad Aluminum Sheet |
| Mk.2 | 10,000 / min | 50 Supercomputer, 50 Turbo Motor, 50 Fused Modular Frame | 2 Alclad Aluminum Sheet, 1 Heat Sink |
| Mk.3 | 30,000 / min | 100 Ficsite Trigon, 50 Time Crystal, 25 Superposition Oscillator | 1 Ficsite Trigon, 1 Time Crystal, 1 Heat Sink |
| Mk.4 | 60,000 / min | 100 SAM Fluctuator, 100 Time Crystal, 50 Cooling System | 1 Ficsite Trigon, 1 Time Crystal, 1 SAM Fluctuator |
| Mk.5 | 90,000 / min | 100 Dark Matter Crystal, 25 Pressure Conversion Cube, 25 Neural-Quantum Processor | 2 Ficsite Trigon, 1 Time Crystal, 1 Dark Matter Crystal |
| Mk.6 | 120,000 / min | 50 Singularity Cell, 50 Neural-Quantum Processor, 100 Fused Modular Frame | 2 Ficsite Trigon, 2 Time Crystal, 1 Singularity Cell |
| Flux | typed in, per run | 200 Time Crystal, 100 Dark Matter Crystal, 50 Superposition Oscillator | 2 Ficsite Trigon, 2 Time Crystal, 2 SAM Fluctuator |

Each tier's slider runs from 1,200 to 120,000 items a minute, and the save keeps its settings. Changing a slider changes every belt of that tier, unless **Belts keep the speed they were placed with** is on (same menu): then each belt keeps the speed its tier had when it was built, and a new speed only applies to belts built afterwards. Belts already built keep the speed they have when you turn it on. Sliders and the toggle apply straight away.

**Costs.** The save has one more setting, **Research and build costs**, under pause menu > **Mod Savegame Settings**. It applies straight away, to every player:

- **Standard:** the costs above. Changes other mods make to them, such as ContentLib patches, are kept.
- **Early game:** parts you can make much sooner, in the table below.
- **Free:** no parts needed. Research is still done in order.

| Early game | Research (MAM) | Belt (lift costs double) |
| --- | --- | --- |
| Mk.1 | 50 Reinforced Iron Plate | 1 Reinforced Iron Plate |
| Mk.2 | 100 Steel Beam | 1 Steel Beam |
| Mk.3 | 50 Encased Industrial Beam | 1 Encased Industrial Beam |
| Mk.4 | 100 Alclad Aluminum Sheet | 1 Alclad Aluminum Sheet |
| Mk.5 | 200 Alclad Aluminum Sheet | 2 Alclad Aluminum Sheet |
| Mk.6 | 200 Alclad Aluminum Sheet, 50 Heat Sink | 2 Alclad Aluminum Sheet, 1 Heat Sink |
| Flux | 200 Alclad Aluminum Sheet, 50 Heat Sink | 2 Alclad Aluminum Sheet, 1 Heat Sink |

Dismantling gives back what a building costs at the time, not what you paid.

**Hyperbelt Flux and Hyperlift Flux** have no slider. Use a placed one (the interact key) and type a speed, up to 240,000 a minute: every Flux belt and lift joined to it takes that speed. Your interact key or Esc closes the window. Tab moves between its buttons and fields, and Enter or Space presses the button with the white outline. A Flux built onto a run takes that run's speed; one built on its own starts at the last speed you typed in (each player has their own). Blueprints keep the speed of the Flux belts and lifts in them. Items can't be picked off a Flux by hand.

A belt chain at or below the vanilla Mk.6's 1,200 a minute runs exactly as the game runs it, and so does a faster one on a frame where it moves less than a metre (a Mk.1 above about 48 fps). A faster chain costs the host a little CPU, in proportion to its own speed, while items are moving on it; an empty or backed-up chain costs almost nothing. That work stops at 25 ms a frame: in a very large factory the fastest belts then deliver less than their set speed, and no items are lost. The rest of the factory is untouched.

**[How it works](https://github.com/josh-tf/hyperbelt/wiki/How-it-works)** · [Report a problem](https://github.com/josh-tf/hyperbelt/issues)

Use the same mod version on host and clients, and keep a backup of saves you test with.

## Works with

None of these are needed, but they work well together:

- **[Hypermachines](https://github.com/josh-tf/hypermachines)**: one belt feeds a machine of the same tier.
- **[Teleport Logistics](https://github.com/josh-tf/teleport-logistics)**: one Item Teleporter takes a Flux at its full 240,000 items a minute.
- **[Hypermonitors](https://github.com/josh-tf/hypermonitors)**: monitors show the real rate of every Hyperbelt.
- **[Hyperspawner](https://github.com/josh-tf/hyperspawner)**: fills a Flux to test a line before you build the factory behind it.
- **[Hypertweaks](https://github.com/josh-tf/hypertweaks)**: its longer belts and lifts, and belts without poles, work with Hyperbelts and Hyperlifts too.

## Help translate

Versions after 0.11.0 follow your game's language. Hyperbelt comes in English, German, French, Italian, Spanish, Brazilian Portuguese, Polish, Russian, Ukrainian, Japanese, Korean, and Simplified and Traditional Chinese.

The translations are AI-made, so some lines may sound wrong. Fixes and new languages are welcome:

- **On GitHub:** edit your language's file in [translations](https://github.com/josh-tf/hyperbelt/tree/main/translations) and open a pull request. For a new language, copy `en.po` and fill in each `msgstr`.
- **By email:** send the English line and your better version to `satisfactory (at) josh.tf`.

## See also

Hyperbelt is part of **[the Hyper series](https://github.com/josh-tf/hyper-series)**. That page shows all the mods and how they work together.

- **[Hyperpipes](https://ficsit.app/mod/Hyperpipes)** ([GitHub](https://github.com/josh-tf/hyperpipes)): six tiers of pipe plus the Flux, up to 60,000 m³ of fluid a minute.
- **[Hypermachines](https://ficsit.app/mod/Hypermachines)** ([GitHub](https://github.com/josh-tf/hypermachines)): every production machine, extractor and generator in six tiers plus the Flux, up to 240,000 items a minute.
- **[Hyperdrones](https://github.com/josh-tf/hyperdrones)**: drone ports and drones in six tiers plus the Flux, with routes of many stops.
- **[Hypermonitors](https://github.com/josh-tf/hypermonitors)**: monitors for belts, pipes, machines, power and drone ports, and screens that list them all.
- **[Teleport Logistics](https://ficsit.app/mod/TeleportLogistics)** ([GitHub](https://github.com/josh-tf/teleport-logistics)): send items and fluids between distant factories, and travel between your outposts.
- **[Hypertweaks](https://ficsit.app/mod/Hypertweaks)** ([GitHub](https://github.com/josh-tf/hypertweaks)): 27 quality of life settings, all off until you change one.
- **[Hyperdepot](https://ficsit.app/mod/Hyperdepot)** ([GitHub](https://github.com/josh-tf/hyperdepot)): put items from the Dimensional Depot onto belts, and upload or restock with a key.
- **[Hyperspawner](https://ficsit.app/mod/Hyperspawner)** ([GitHub](https://github.com/josh-tf/hyperspawner)): item and fluid spawners and sinks, for testing.

## Development

```sh
bash scripts/build.sh
```

The banner and logo in `docs/media` come from `scripts/make-media.py` (renders) and `node scripts/make-banner.mjs` (layout).

[Belt and lift models](docs/lift-models.md) · [Research notes](research/README.md)

`translations/` holds the text of the mod, one `.po` file per language. English comes from the source, so change it there and run `python3 scripts/localize.py`. To add a language, copy `en.po` to its code (`de.po`, `pt-BR.po`) and translate each `msgstr`. The build compiles them into the mod.

## Credits

Belt and lift models are the game's own Mk.6 parts with per-tier lights. The Flux speed window uses [SFUIKIT](https://github.com/deantendo/sfuikit) artwork by Deantendo and Treelo (CC BY-SA 4.0, [notice](Hyperbelt/Resources/SFUIKIT-NOTICE.md)). Satisfactory and FICSIT belong to Coffee Stain.
