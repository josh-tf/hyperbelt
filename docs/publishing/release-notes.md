Six tiers, the Flux, and belts that keep their speed. Beta: keep a backup of your saves.

## What's new

- **Mk.4, Mk.5 and Mk.6:** three more tiers, 60,000, 90,000 and 120,000 a minute by default, each with its own slider in Session Settings.
- **Hyperbelt Flux and Hyperlift Flux:** no slider. Use a placed one and type a speed, up to 240,000 a minute; every Flux joined to it takes that speed, and a piece built onto a run takes the run's speed.
- **Belts keep the speed they were placed with:** a new toggle in Session Settings. With it on, a slider change only applies to belts built afterwards.
- **Speed on hover:** looking at a Hyperbelt or Hyperlift shows its speed.
- **Native prompt on the Flux:** it reads "Press [E] to configure" with your bound key, like the game's own buildings, and the same key (or Esc) closes its window.
- **Own build menu sections:** Hyperbelts and Hyperlifts each have a section, straight after Conveyor Belts and Conveyor Lifts.
- **Sliders apply straight away**, without reloading the save.
- **New lights:** each tier shows its number as dashes on the belt rails and the lift housings, and as chevrons on the lift; the Flux has diamonds.
- **Lower cost per belt:** each fast belt is stepped only as often as its own speed needs, and an empty or backed-up belt is checked once a frame instead of stepped. On a test server where every belt in a large factory was a 240,000 Flux, Hyperbelt's share of each frame fell from 83 ms to 5 ms and the server went from 11 to a steady 30 ticks a second.

| Tier | Default speed | Research (MAM) | Belt (lift costs double) |
| --- | --- | --- | --- |
| Mk.4 | 60,000 / min | 100 SAM Fluctuator, 100 Time Crystal, 50 Cooling System | 1 Ficsite Trigon, 1 Time Crystal, 1 SAM Fluctuator |
| Mk.5 | 90,000 / min | 100 Dark Matter Crystal, 25 Pressure Conversion Cube, 25 Neural-Quantum Processor | 2 Ficsite Trigon, 1 Time Crystal, 1 Dark Matter Crystal |
| Mk.6 | 120,000 / min | 50 Singularity Cell, 50 Neural-Quantum Processor, 100 Fused Modular Frame | 2 Ficsite Trigon, 2 Time Crystal, 1 Singularity Cell |
| Flux | typed in, per run | 200 Time Crystal, 100 Dark Matter Crystal, 50 Superposition Oscillator | 2 Ficsite Trigon, 2 Time Crystal, 2 SAM Fluctuator |

Mk.1 to Mk.3 are unchanged. Items can't be picked off a Flux by hand: the interact key opens its speed window, and E or Esc closes it.

In multiplayer, clients draw up to 2,000 belts at a speed other than their tier's; past that the rest are drawn at their tier's speed (items still move at the right speed on the host).

## Install

Use [Satisfactory Mod Manager](https://smm.ficsit.app/) and search for Hyperbelt. For a manual install, download the zip for your platform (`Hyperbelt-0.10.0-Windows.zip`, `-WindowsServer.zip` or `-LinuxServer.zip`) and extract it into `FactoryGame/Mods/Hyperbelt`. `Hyperbelt-0.10.0.zip` holds all three and is the one mod managers use.

Built for Satisfactory 1.2.6 with SML 3.12.1. Use the same mod version on the server and every client. Joining a dedicated server works through Server Manager, not the session browser.
