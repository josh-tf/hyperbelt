An AWESOME Sink that is switched off no longer takes items from a fast belt.

## Fixed

- **Sinks on standby or without power kept sinking:** an AWESOME Sink at the end of a fast belt still took items and scored points. It now stops, as it does on a vanilla belt. The same goes for any machine on standby or without power at a fast belt's end.
- **Fast belts drawn at the wrong speed in multiplayer:** the host sends players the speeds of up to 2,000 belts, and since 0.12.4 every Flux counted, even at its starting 2,400 a minute. In a big base, other players could see fast Flux belts moving at 2,400. A Flux at 2,400 no longer counts.
- **Decimals in the speed window:** 2500.5 was read as 25,005 and set 25,000. It now sets 2,500. Thousands separators still work, as a comma, a dot or a space, and text that isn't a number is ignored.

## Install

Use [Satisfactory Mod Manager](https://smm.ficsit.app/) and search for Hyperbelt. For a manual install, download the zip for your platform (`Hyperbelt-0.12.5-Windows.zip`, `-WindowsServer.zip` or `-LinuxServer.zip`) and extract it into `FactoryGame/Mods/Hyperbelt`. `Hyperbelt-0.12.5.zip` holds all three and is the one mod managers use.

Built for Satisfactory 1.2.6 with SML 3.12.1. Use the same mod version on the server and every client. Joining a dedicated server works through Server Manager, not the session browser.
