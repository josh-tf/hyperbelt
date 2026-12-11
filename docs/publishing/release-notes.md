Smoother frame rate when you join a server, a Hyper build menu tab, and fixes.

## New

- **Hyper build menu tab, optional.** Pause menu > **Mods** > **Hyperbelt** > **Show in the Hyper build menu tab** moves Hyperbelts and Hyperlifts to their own **Hyper** tab, shared with Hyperpipes and Hyperspawner when they're installed. Off by default, so nothing moves unless you turn it on. It's a per-player setting and takes effect without a restart.

## Faster

- **Joining a server:** your game used to run every fast belt's extra movement steps every frame, even for belts that were empty or backed up. Idle belts now skip them, as the host already did. In a test base, Hyperbelt's cost on a joined player's machine went from several hundred belt steps a frame to well under a millisecond.
- **Hyperlifts** switch to simpler models at a distance, like vanilla lifts. Up close they look the same.
- **Busy factories:** a cheaper belt speed check on every belt chain, and pasting a large blueprint no longer stalls the host when **Keep placed speed** is on.

## Fixed

- Items behind a stopped item on a fast belt could crawl until the front item moved. They now close up at full speed.
- A possible crash for joined players after dismantling a Flux belt and then changing another Flux belt's speed.

## For players reporting performance

Two console commands (open the console with the `` ` `` key):

- `Hyperbelt.Stats 1` writes what Hyperbelt costs your machine to `FactoryGame.log` every 10 seconds.
- `Hyperbelt.ClientMaxSteps N` caps the belt steps a joined player's machine runs per belt per frame (default 256). This affects display only; the host still moves every item.

## Install

Use [Satisfactory Mod Manager](https://smm.ficsit.app/) and search for Hyperbelt. For a manual install, download the zip for your platform (`Hyperbelt-0.10.2-Windows.zip`, `-WindowsServer.zip` or `-LinuxServer.zip`) and extract it into `FactoryGame/Mods/Hyperbelt`. `Hyperbelt-0.10.2.zip` holds all three and is the one mod managers use.

Built for Satisfactory 1.2.6 with SML 3.12.1. Use the same mod version on the server and every client. Joining a dedicated server works through Server Manager, not the session browser.
