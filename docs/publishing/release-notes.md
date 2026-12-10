Fixes a crash in 0.10.0. Update if you're on 0.10.0.

## Fixed

- **Crash after changing belts:** building, splitting or merging belts, or changing a speed, could leave the game ticking a deleted belt chain. It crashed later, often when the game freed memory, for example when opening a menu that loads many icons. Belt chains with mixed speeds are now rebuilt after the factory tick, not straight away.

For everything new in 0.10.0 (Mk.4 to Mk.6, the Flux, speed on hover), see the [0.10.0 release](https://github.com/josh-tf/hyperbelt/releases/tag/v0.10.0).

## Install

Use [Satisfactory Mod Manager](https://smm.ficsit.app/) and search for Hyperbelt. For a manual install, download the zip for your platform (`Hyperbelt-0.10.1-Windows.zip`, `-WindowsServer.zip` or `-LinuxServer.zip`) and extract it into `FactoryGame/Mods/Hyperbelt`. `Hyperbelt-0.10.1.zip` holds all three and is the one mod managers use.

Built for Satisfactory 1.2.6 with SML 3.12.1. Use the same mod version on the server and every client. Joining a dedicated server works through Server Manager, not the session browser.
