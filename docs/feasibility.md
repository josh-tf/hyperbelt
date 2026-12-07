# Can a belt carry 30,000 items/min? Feasibility from the headers

Source: SML v3.12.1 headers for game CL 520140 (`FGBuildableConveyorBase.h`, `FGBuildableConveyorBelt.h`,
`FGConveyorChainActor.h`, `FGConveyorChainTypes.h`, `FGConveyorItem.h`, `FGBuildable.h`). The `.cpp` files in
the SML project are empty stubs, so anything about *how* a function behaves is inferred and marked so.

## Short answer

A stock belt with `mSpeed` raised to 60,000 cm/s is unlikely to be reliable, and a mod cannot fix that by
subclassing the belt, because the belt does not move its own items. A reliable 30k link is still feasible,
but it means either hooking the game's chain code or not using the chain at all. Decide after the test run.

## How items move (from the headers)

- Fact: a belt is data. `mSpeed` (cm/s, `EditDefaultsOnly`) and a spline. Items sit `ITEM_SPACING = 120 cm`
  apart (`static constexpr`, compiled into the game, a mod cannot change it). So items/min = `mSpeed / 2`:
  Mk.1 is 120 cm/s, Mk.6 is 2,400 cm/s, 30,000/min is 60,000 cm/s.
- Fact: connected belts and lifts are merged into one `AFGConveyorChainActor`. The chain owns the items
  (`mConveyorChainItems`, "set on initialization of the chain and will never resize", addressed as a ring by
  `mLeadItemIndex` / `mTailItemIndex`). Each belt is only a `FConveyorChainSplineSegment` with a first and last
  index and a `Speed` copied from the belt. The belt's own `mItems` is only used while no chain exists.
- Fact: movement, enqueue and dequeue are `AFGConveyorChainActor::Factory_Tick`, `Factory_EnqueueItem`,
  `Factory_GrabOutput`. All three are non-virtual, and the chain actor class is chosen by the game from the
  chain's length. A belt subclass never gets a say.
- Fact: a consumer takes one item per `Factory_GrabOutput` call and gets an `out_OffsetBeyond` (how far past
  the belt end the item had travelled). `MaxNumGrab(dt)` returns "the maximum amounts of grabs this building
  can make this frame" as a `uint8`.

## Per-tick limits

At 30,000/min a belt must hand over 500 items/s: 8.3 per frame at 60 fps, 3.4 at 145 fps. Items move
1,000 cm per frame at 60 fps, so a 10 m belt is crossed in a single tick.

- `uint8` is not the limit: 255 grabs per frame is far above 8.3. It would only bite below 2 fps.
- Inferred: `MaxNumGrab` is a whole number of items per frame (about `mSpeed * dt / 120`, truncated). Josh's
  earlier bamfp reading (about 24,000/min allowed at 145 fps) fits: 3 grabs x 145 fps x 60 = 26,100. If so,
  throughput is quantised to `floor(500 / fps) * fps * 60`: 28,800 at 60 fps, 26,100 at 145 fps. That is a
  shortfall, not a loss, but it means a plain belt cannot promise exactly 30,000 at any frame rate.
- Inferred, the likely loss point: the chain's item array is fixed-size, presumably `length / 120` slots.
  A short belt has only a handful of slots (a 5 m belt: about 4) while 8 items try to pass through per tick.
  Vanilla never moves an item more than a third of a slot per tick (Mk.6 at 60 fps: 40 cm), so the code has
  no reason to handle "several items enter and leave in one tick" or "an item overshoots the whole belt".
  If that is the cause, loss should start near the speed where an item moves more than one slot per tick
  (120 cm x fps: 3,600/min at 60 fps, 8,700/min at 145 fps) and get worse on shorter belts and lower fps.
- Not a cause of real loss: the replication arrays (`uint16` rolling removal/addition lists, six
  `RepFrameMultiplierTiers`) only affect what multiplayer clients see.

## What a mod can and cannot do

| Lever | Possible? |
| --- | --- |
| Set `mSpeed` on a belt class | Yes, plain data (what bamfp and the test mod do) |
| Override belt virtuals (`MaxNumGrab`, `Factory_Tick`, `Factory_GrabOutput_Implementation`, `Factory_QuickPullConveyorToConveyor`) | Compiles, but the chain actor bypasses the belt for item movement, so it changes little (inferred) |
| Subclass or replace `AFGConveyorChainActor` | No, the game spawns it |
| Hook the chain's non-virtual functions with SML | Yes in principle (exported, non-inline), but it means re-implementing the tick against private state, and it breaks whenever CSS changes the chain |
| Change `ITEM_SPACING` | No, compile-time constant inlined in the game |
| A custom buildable that moves items itself between two connections | Yes, fully in mod code, no chain involved |

## What the test decides

`BeltSpeedTest` sets the vanilla belts to 2,400 / 4,800 / 9,600 / 15,000 / 24,000 / 30,000 items/min.
- Loss at every tier, worse when faster: the chain cannot be driven past about one slot per tick. A reliable
  30k link must bypass the chain.
- Clean up to some tier X: a plain belt is safe to X, and only the gap above X needs new code.
- No loss at all with vanilla belt classes: the bamfp loss is specific to that mod's belt, and a plain
  speed belt may be enough.

## Test result (2026-12-07, BeltSpeedTest 0.0.2, Josh, CL 523335)

Two industrial containers, one belt one foundation long (8 m, about 6 slots), 500 screws in, 140 fps.

| Items/min | Arrived of 500 | Lost | Slots moved per tick at 140 fps |
| --- | --- | --- | --- |
| 2,400 | 500 | 0% | 0.29 |
| 4,800 | 500 | 0% | 0.57 |
| 9,600 | 480 | 4% | 1.14 |
| 15,000 | 450 | 10% | 1.79 |
| 24,000 | 330 | 34% | 2.86 |
| 30,000 | 220 | 56% | 3.57 |

Loss starts between 4,800 and 9,600, which brackets the predicted threshold of one slot per tick
(120 cm x 140 fps = 8,400/min), and grows with speed. The 30,000 result matches bamfp's Mk.12 (224 of 500),
so the loss is the game's chain code, not that mod. The threshold scales with fps (predicted 3,600/min at
60 fps, not yet tested), so no fixed speed above vanilla is safe on every machine. Not yet tested: a long
belt, and a lower frame rate.

## Sub-stepping result (2026-12-08, BeltSpeedV2 0.0.3, Josh, CL 523335)

BeltSpeedV2 hooks `AFGConveyorChainActor::Factory_Tick` with SML and, for chains faster than a vanilla
Mk.6, calls the game's original tick several times per frame with a smaller time step so no item moves
more than 100 cm per call. Same test as above (one-foundation belt, 500 screws, about 140 fps), this time
with other mods loaded (MkPlus, Teleport Logistics and others).

All six tiers, 2,400 to 30,000 items/min, delivered 500 of 500. The log confirms the hook installed and
fired, with no crash or conveyor errors.

So the loss is in the chain's movement step when an item moves more than one slot per call, and a real
belt can be made lossless with this one small hook. Not yet measured: actual throughput (expected to be
rounded down to whole items per frame at the receiving end), a long belt, low fps, belts feeding
splitters or machines, and multiplayer clients.

## Factory tick result (2026-12-08, BeltSpeedV2 0.0.6, Josh, CL 523335)

Two dead ends first: with only the chain hook (0.0.4) throughput was exactly one item per frame, because
the game puts one item per frame onto a chain; pulling extra items from the hook (0.0.5) made it worse
(about 55 items/s, items invisible), so that code is off.

0.0.6 sets the game's own `UFGFactoryTickSettings` (`mMaxFactoryDeltaTime` = 1/600 s, `mMaxSubsteps` = 32),
found by inspecting the bamfp author's mods, which expose the same two settings. Result on the Mk.6 test
belt: throughput monitor flat at 30,000/min and all 500 screws arrived. The chain hook was still on.

Open: fps cost in a large save, whether the chain hook is still needed, behaviour below about 19 fps,
other mods that hook factory ticks, multiplayer and dedicated servers.
