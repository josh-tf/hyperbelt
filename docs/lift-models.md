# Belt and lift models

Each Hyperbelt and Hyperlift tier uses the game's Mk.6 belt and lift parts with that tier's lights added
(`scripts/make-lift.py`), and the game's own materials recoloured per tier (`scripts/make-assets.py`).
The game's models are not in this repo: export them once into `vanilla/` (git-ignored) before building.

1. Install [FModel](https://fmodel.app). Settings > General: archive directory `<Satisfactory>/FactoryGame/Content/Paks`,
   UE version `GAME_UE5_6`, Custom Versions = contents of `<Satisfactory>/CommunityResources/CustomVersions.json`,
   Local Mapping File = `<Satisfactory>/CommunityResources/FactoryGame.usmap`. Restart FModel.
2. Settings > Export: Mesh Format `glTF 2.0 (binary)`, Nanite Format `Only Normal LODs`.
3. Export Model on each of these, and put the `.glb` files in `vanilla/`:
   - `FactoryGame/Buildable/Factory/ConveyorLiftMk1/Mesh/SM_ConveyorLift_Bottom_01`
   - `FactoryGame/Buildable/Factory/ConveyorLiftMk1/Mesh/SM_ConveyorLift_Top_01`
   - `FactoryGame/Buildable/Factory/ConveyorLiftMk6/Mesh/ConveyorLiftMid_Mk6_static_LOD0`
   - `FactoryGame/Buildable/Factory/ConveyorBeltMk6/Mesh/SM_ConveyorBelt_Mk6`
   - `ConveyorLift_Connector`, the bellows in a lift's opening (icons only; search for it in FModel)
4. Put these textures in `vanilla/textures/` as `.png`. The build needs the first two (`scripts/make-frame.py` tints
   the belt's light slot per tier); the icons (`scripts/make-icons.py`) need all of them:
   `ConveyorBeltMk6/Texture/TX_ConveyorBelt_MK6_BC`, `TX_ConveyorBelt_MK6_Refl`, `-Shared/Texture/Noise/NoiseStorm`,
   and the game's icons `ConveyorBeltMk6/UI/ConveyorMk6_512` and `ConveyorLiftMk6/UI/ConveyorLiftMk6_512` (to check
   our framing against).

The light positions in `make-lift.py` were probed from these meshes; if the game changes them, re-probe.
