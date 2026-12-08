# Hyperlift models

Each Hyperlift tier uses the game's Mk.6 lift parts with that tier's lights added (`scripts/make-lift.py`).
The game's models are not in this repo: export them once into `vanilla/` (git-ignored) before building.

1. Install [FModel](https://fmodel.app). Settings > General: archive directory `<Satisfactory>/FactoryGame/Content/Paks`,
   UE version `GAME_UE5_6`, Custom Versions = contents of `<Satisfactory>/CommunityResources/CustomVersions.json`,
   Local Mapping File = `<Satisfactory>/CommunityResources/FactoryGame.usmap`. Restart FModel.
2. Settings > Export: Mesh Format `glTF 2.0 (binary)`, Nanite Format `Only Normal LODs`.
3. Export Model on each of these, and put the `.glb` files in `vanilla/`:
   - `FactoryGame/Buildable/Factory/ConveyorLiftMk1/Mesh/SM_ConveyorLift_Bottom_01`
   - `FactoryGame/Buildable/Factory/ConveyorLiftMk1/Mesh/SM_ConveyorLift_Top_01`
   - `FactoryGame/Buildable/Factory/ConveyorLiftMk6/Mesh/ConveyorLiftMid_Mk6_static_LOD0`

The light positions in `make-lift.py` were probed from these meshes; if the game changes them, re-probe.
