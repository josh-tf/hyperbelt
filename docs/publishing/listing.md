<img alt="Hyperbelt" src="https://raw.githubusercontent.com/josh-tf/hyperbelt/main/docs/media/banner.png" width="860">

**Belts and lifts as fast as your factory needs.**

Six new tiers of conveyor belt and lift, built on the game's Mk.6 with their own lights, plus the Flux, whose speed you type into each run. You set how fast each tier runs in every save, from 1,200 up to 120,000 items a minute (240,000 on the Flux), and nothing gets lost on the way.

<img alt="A Hyperbelt Flux running at 240,000 items a minute" src="https://raw.githubusercontent.com/josh-tf/hyperbelt/main/docs/media/flux-240k.jpg" width="860">

## What you get

### Hyperbelts

<img alt="Hyperbelt Mk.1 to Mk.6 and the Flux, with their default speeds: 2,400, 10,000, 30,000, 60,000, 90,000 and 120,000 a minute, and up to 240,000 on the Flux" src="https://raw.githubusercontent.com/josh-tf/hyperbelt/main/docs/media/lineup-belts.png" width="860">

### Hyperlifts

<img alt="Hyperlift Mk.1 to Mk.6 and the Flux, at the same speeds as the belts" src="https://raw.githubusercontent.com/josh-tf/hyperbelt/main/docs/media/lineup-lifts.png" width="860">

- **Six tiers of belt and lift**, each with its own speed slider in pause menu > Mod Savegame Settings, kept per save.
- **The Flux:** use a placed one and type in a speed, up to 240,000 a minute, for its whole run.
- **Hyperlifts up to 1,000 m tall** in a single piece. The game's own lifts stop at about 48 m.
- **Change a tier's speed at any time.** Every belt of that tier follows, unless you turn on **Belts keep the speed they were placed with**.

Unlocks through the **Hyperbelt** research tree in the MAM.

**Costs too high for where you are?** Each save can switch to **Early game** or **Free** costs with **Research and build costs**, in pause menu > Mod Savegame Settings.

## How it's different

Most belt-speed mods raise a belt's speed and let the game cope. At high speeds it can't: items skip, vanish or jam. Some mods tick the whole factory faster instead, which costs frame rate across the entire save.

Hyperbelt does neither. It steps only the fast belts and the buildings on their ends several times a frame, using the game's own belt code, so each step moves items no further than a vanilla Mk.6 does. You get:

- **No lost items**, even at 240,000 a minute.
- **Performance that scales with your fast belts**, not your factory size. Belts at vanilla speeds cost nothing extra.
- **Vanilla behaviour everywhere else.** Splitters, mergers and machines work as normal.

## Quick start

1. Research **Hyperbelt Mk.1** in the MAM.
2. Build a Hyperbelt or Hyperlift from the build menu's **Hyperbelts** and **Hyperlifts** sections.
3. Turn a tier up or down in pause menu > **Mod Savegame Settings**.

Prefer one place for them all? Turn on **Show in the Hyper build menu tab** in pause menu > **Mods** > **Hyperbelt**. It's shared with Hyperpipes and Hyperspawner.

## Speeds and costs

| Tier | Default speed | Research (MAM) | Belt (lift costs double) |
| --- | --- | --- | --- |
| Mk.1 | 2,400 / min | 100 Alclad Aluminum Sheet, 100 Aluminum Casing, 50 Computer | 2 Alclad Aluminum Sheet |
| Mk.2 | 10,000 / min | 50 Supercomputer, 50 Turbo Motor, 50 Fused Modular Frame | 2 Alclad Aluminum Sheet, 1 Heat Sink |
| Mk.3 | 30,000 / min | 100 Ficsite Trigon, 50 Time Crystal, 25 Superposition Oscillator | 1 Ficsite Trigon, 1 Time Crystal, 1 Heat Sink |
| Mk.4 | 60,000 / min | 100 SAM Fluctuator, 100 Time Crystal, 50 Cooling System | 1 Ficsite Trigon, 1 Time Crystal, 1 SAM Fluctuator |
| Mk.5 | 90,000 / min | 100 Dark Matter Crystal, 25 Pressure Conversion Cube, 25 Neural-Quantum Processor | 2 Ficsite Trigon, 1 Time Crystal, 1 Dark Matter Crystal |
| Mk.6 | 120,000 / min | 50 Singularity Cell, 50 Neural-Quantum Processor, 100 Fused Modular Frame | 2 Ficsite Trigon, 2 Time Crystal, 1 Singularity Cell |
| Flux | typed in, per run | 200 Time Crystal, 100 Dark Matter Crystal, 50 Superposition Oscillator | 2 Ficsite Trigon, 2 Time Crystal, 2 SAM Fluctuator |

Belts at or below the vanilla Mk.6's 1,200 a minute run exactly as the game runs them. Faster belts cost the host a little CPU while items move on them, more the faster they run; empty or backed-up belts cost almost nothing, and the rest of the factory is untouched.

## Compatibility

Built for Satisfactory 1.2.6 (CL520140) with SML 3.12.1. Windows client, plus Windows and Linux dedicated servers; use the same mod version on host and clients. Compatible with [Teleport Logistics](https://ficsit.app/mod/TeleportLogistics). Beta: keep a backup of your saves.

## Learn more

**[How it works](https://github.com/josh-tf/hyperbelt/wiki/How-it-works)** · [Source](https://github.com/josh-tf/hyperbelt) · [Report a problem](https://github.com/josh-tf/hyperbelt/issues)

Got an idea for a mod? Email me at `satisfactory (at) josh.tf` and I'll look into it.

## Help translate

Versions after 0.11.0 follow your game's language. Hyperbelt comes in English, German, French, Italian, Spanish, Brazilian Portuguese, Polish, Russian, Ukrainian, Japanese, Korean, and Simplified and Traditional Chinese.

The translations are AI-made, so some lines may sound wrong. Fixes and new languages are welcome:

- **On GitHub:** edit your language's file in [translations](https://github.com/josh-tf/hyperbelt/tree/main/translations) and open a pull request. For a new language, copy `en.po` and fill in each `msgstr`.
- **By email:** send the English line and your better version to `satisfactory (at) josh.tf`.

## See also

- **[Hyperpipes](https://ficsit.app/mod/Hyperpipes)**: six tiers of pipe plus the Flux, up to 60,000 m³ of fluid a minute.
- **[Hypermachines](https://ficsit.app/mod/Hypermachines)**: every production machine, extractor and generator in six tiers plus the Flux, up to 240,000 items a minute.
- **[Hyperdrones](https://github.com/josh-tf/hyperdrones)**: drone ports and drones in six tiers plus the Flux, with routes of many stops.
- **[Hypermonitors](https://github.com/josh-tf/hypermonitors)**: monitors for belts, pipes, machines, power and drone ports, and screens that list them all.
- **[Teleport Logistics](https://ficsit.app/mod/TeleportLogistics)**: send items and fluids between distant factories, and travel between your outposts.
- **[Hypertweaks](https://ficsit.app/mod/Hypertweaks)**: 27 quality of life settings, all off until you change one.
- **[Hyperdepot](https://ficsit.app/mod/Hyperdepot)**: put items from the Dimensional Depot onto belts, and upload or restock with a key.
- **[Hyperspawner](https://ficsit.app/mod/Hyperspawner)**: item and fluid spawners and sinks, for testing.

## Credits

Belt and lift models are the game's own Mk.6 parts with per-tier lights. The Flux speed window uses [SFUIKIT](https://github.com/deantendo/sfuikit) artwork by Deantendo and Treelo (CC BY-SA 4.0). Satisfactory and FICSIT belong to Coffee Stain; this is an unofficial mod.
