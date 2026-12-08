Dedicated servers and rebalanced costs. Beta: keep a backup of your saves.

## What's new

- **Dedicated servers:** the zip now has Windows and Linux server builds next to the Windows client. Tested on a Linux server with Teleport Logistics: 120,000 items a minute, under 0.1 ms per server frame.
- **120k on servers:** a server ticks 30 times a second, which capped belts at about 96,000 a minute. It now reaches 120,000.
- **Costs placed against vanilla belts:** Mk.1 comes after the Mk.5 belt, Mk.2 at Tier 8, Mk.3 after the Mk.6 belt. Lifts cost double a belt, as in vanilla.

| Tier | Research (MAM) | Belt (lift costs double) |
| --- | --- | --- |
| Mk.1 | 100 Alclad Aluminum Sheet, 100 Aluminum Casing, 50 Computer | 2 Alclad Aluminum Sheet |
| Mk.2 | 50 Supercomputer, 50 Turbo Motor, 50 Fused Modular Frame | 2 Alclad Aluminum Sheet, 1 Heat Sink |
| Mk.3 | 100 Ficsite Trigon, 50 Time Crystal, 25 Superposition Oscillator | 1 Ficsite Trigon, 1 Time Crystal, 1 Heat Sink |

Pieces you already built stay; new costs apply to the next ones you build.

## Install

Use [Satisfactory Mod Manager](https://smm.ficsit.app/) and search for Hyperbelt. For a manual install, download the zip for your platform (`Hyperbelt-0.9.5-Windows.zip`, `-WindowsServer.zip` or `-LinuxServer.zip`) and extract it into `FactoryGame/Mods/Hyperbelt`. `Hyperbelt-0.9.5.zip` holds all three and is the one mod managers use.

Built for Satisfactory 1.2.6 with SML 3.12.1. Use the same mod version on the server and every client. Joining a dedicated server works through Server Manager, not the session browser.
