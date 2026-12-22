# Tick only the fast belts, not the whole factory (design, 2026-12-08)

Trigger: issue #5 on teleport-logistics. A multiplayer host dropped to 5–20 fps with three Mk.3 belts at 90k.

## Why the current approach costs so much

Since 0.5.3, `SetFactoryTick` lowers `UFGFactoryTickSettings::mMaxFactoryDeltaTime`, so the whole factory
ticks often enough for the fastest Hyperbelt: about `items/min × 120 / 60 / 95` ticks per second.

| Fastest belt | Factory ticks/s | vs vanilla at 60 fps |
| --- | --- | --- |
| 30,000 | ~630 | ~10× |
| 90,000 | ~1,900 | ~30× |
| 120,000 | ~2,500 | ~40× |

Every sub-step ticks every machine, belt, splitter and generator in the save, with three blocking
`ParallelFor` dispatches each time. The cost is therefore (fastest belt) × (size of the factory). It does
not depend on how many fast belts exist. It falls only on the host, because clients do not run the
factory. `mMaxSubsteps` is sized to hold the rate down to 15 fps, so a slow frame runs even more
sub-steps. That feedback loop explains 5–20 fps.

## What the game binary shows (CL 523335, Steam, disassembled with the shipped PDB)

The binary is `FactoryGameSteam-FactoryGame-Win64-Shipping.dll` plus its `.pdb` from Josh's install (a
copy is in `~/scratch/hyperbelt/gamebin/`). It was read with the MSVC toolchain's `dumpbin /disasm`.

1. **`AFGBuildableSubsystem::TickFactory(dt)`** works out the number of sub-steps,
   `n = clamp(ceil(dt / mMaxFactoryDeltaTime), 1, mMaxSubsteps)`. It clamps `dt` to `n × maxDelta` (so
   below the floor, factory time runs slower than real time) and calls `TickFactoryActors(dt/n)` n times.
   Before each call it sets `mCurrentSubStep` and `mCurrentSubStepMax`.
2. **`TickFactoryActors`** does its work through three `ParallelFor` calls, and those block. By the time
   `TickFactory` returns, all factory work for the frame is done. So code hooked after `TickFactory`
   runs on the game thread with nothing else touching buildings.
3. **`AFGConveyorChainActor::Factory_Tick(dt)`** pulls from its source itself. On the server it loops
   `Factory_GrabOutput` on the source connection, then `Factory_EnqueueItem`, while the free space at the
   start is over 120 cm. Then it moves the items. **The source end is not limited to one item per tick.**
   It reads `mCurrentSubStep == 0` (a first-sub-step flag) and `mCurrentSubStep == mCurrentSubStepMax`.
   The second check gates a radioactivity update.
4. **`AFGBuildableConveyorBase::Factory_Tick`** does not tick the chain. It only fills the belt's own
   `mItems`, which are used before a chain exists. The header comment about chains being ticked "via the
   lead conveyor" is out of date or refers to the subsystem's lambda.
5. **`AFGConveyorChainActor::Factory_PeekOutput`** returns only the lead item, and only once it has
   reached the end. **The sink end is the limit:** a building gets at most one item per input per call,
   and the next item is 120 cm back until the chain moves again.
6. **`Factory_CollectInput` on storage and manufacturers** loops: for each input it calls
   `Factory_PeekOutput`, checks for space, then `Factory_GrabOutput` and `AddItem`. With point 5, that is
   one item per input per call. It adds no production time (`Factory_TickProducing(dt)` is separate).
   The docking station, drone station, cargo platform, space elevator, AWESOME Sink, portal and power
   booster all have their own `Factory_CollectInput_Implementation`.
7. `mCurrentSubStep` and `mCurrentSubStepMax` are exported data symbols, so a mod can read and set them.

So a fast belt needs exactly this, repeated: move the chain a little (which also pulls from the source),
then let whatever is at the end take one item. The rest of the factory does not need to run.

## Design: a fast pass after the vanilla factory tick

Leave `UFGFactoryTickSettings` at the game's values (delete `SetFactoryTick`). Then:

1. **Vanilla pass.** The existing hook on `AFGConveyorChainActor::Factory_Tick` changes behaviour on
   the server. For a chain faster than a Mk.6, it records the chain and cancels the call. On clients it
   keeps today's sub-splitting, which only affects visuals.
2. **Fast pass.** A hook after `AFGBuildableSubsystem::TickFactory(dt)`, on the server. Use the frame's
   `dt`, clamped the same way the game clamps it. Run `K = ceil(fastest recorded speed × dt / 100 cm)`
   rounds. In each round:
   - call `Chain->Factory_Tick(dt/K)` for every recorded chain. The hook lets it through, because a
     thread-local flag says we are in the fast pass.
   - for each chain's sink (`mConnection1` → `GetConnection()` → `GetOuterBuildable()`), do one of these:
     - an `AFGBuildableFactory` gets `Factory_CollectInput()`.
     - a conveyor attachment (splitter or merger) gets `Factory_Tick(dt/K)`. Optionally, cancel its
       vanilla tick the same way, so its time is not counted twice.
   - set `mCurrentSubStep` and `mCurrentSubStepMax` so only round 0 counts as the first and only round
     K-1 as the last. This matches what a vanilla sub-step sees, and the radioactivity update then runs
     once, not K times.
3. The recorded set is rebuilt every frame during the vanilla pass, so built, dismantled and upgraded
   belts need no extra bookkeeping. Hold weak pointers between the two passes.

Chains between attachments are all fast chains, so splitter and merger networks are covered round by
round. Items flow chain → splitter → chain within one round, in whatever order the recorded list has.
Any leftover bunching clears in the next round.

**Cost:** K × (fast chains + their sinks) light calls per frame, serially on the game thread. For 50 fast
chains at 90k and 60 fps, that is about 32 × 100 ≈ 3,200 calls per frame. Today the same case runs
32 extra ticks of the whole factory. Factory size stops mattering, and there is no feedback loop.
K is capped (64, as today), so below about 15 fps a 120k belt delivers less instead of costing more.

**Why it should hold where 0.0.5 failed:** 0.0.5 hand-enqueued items with a guessed offset and lost them.
This design only calls the game's own `Factory_Tick` and `Factory_CollectInput`, in the order a vanilla
sub-step uses, just for fewer actors.

## Remaining risks

1. **Buildings that pull outside `Factory_CollectInput`.** Teleport Logistics endpoints grab in
   `Factory_Tick`, so they would stay at one item per frame. Fix it in TL: move the belt grab into a
   `Factory_CollectInput_Implementation` override, and the fast pass covers it with no coupling between
   the mods. Other modded buildings fall back to one item per frame, the same as vanilla.
2. **Blueprint `Factory_CollectInput`.** It is a BlueprintNativeEvent. Calling it from C++ goes through
   `ProcessEvent` when a Blueprint overrides it (`mHasFactory_CollectInput`). That is fine for correctness,
   but slower. Measure it.
3. **Machines fed by two fast belts** get collected once per round per chain, which means more than once
   per round. That is harmless: each call takes at most one item per input.
4. **Throughput monitors.** The chain tick calls `UpdateAttachedMonitors(dt)`, which now happens with the
   smaller `dt/K`. That should be fine, but needs checking on the monitor UI.
5. **Dedicated servers.** The same code path applies (server authority check), but it has not been tested.

## Test plan

1. Two containers and one 120k belt, 500 screws: all arrive, and throughput matches today's build.
2. A splitter/merger manifold into manufacturers at 30k: no losses, and machines stay full.
3. A big save with 3 × Mk.3 at 90k: compare fps against 0.7.0. This is the issue #5 case.
4. Multiplayer client: belts still look right.

## Mergers and the idle check (0.12.2, 2026-12-22)

Found through [hypermachines#3](https://github.com/josh-tf/hypermachines/issues/3): refineries backed up behind a merger while
the smelter after it stood empty.

- **A merger holds one item and takes one a step.** It was stepped at its fastest input chain's speed, so it passed about
  120 / 100 (item spacing over `MaxStepDistance`) = 1.2 times one input. It now gets its input chains' steps added up.
- **A chain was idle if its state matched the last frame's end.** A short belt after a merger can pass items on and end every
  frame empty, which looks the same. As an idle chain it got all its steps in the first round, before the merger's, and passed
  one item a frame: 1,800 a minute at 30 fps, for good. A chain that changed after any step is no longer idle (`bMoved`).

Scrap a minute into a smelter over a 190,000 belt (dedicated server, 30 fps, two 30 s windows, the second shown):

| Into the merger | Smelter | Most possible | 0.12.1 | 0.12.2 |
| --- | --- | --- | --- | --- |
| No merger | Mk.6 | 90,000 | 90,002 | 90,008 |
| 1 refinery, 190,000 (7 rigs, all alike) | Mk.6 | 90,000 | 1,795 | 90,008 |
| 2 x 60,000 | Mk.6 | 120,000 | 74,810 | 119,543 |
| 2 x 90,000 | Mk.6 | 120,000 | 110,814 | 119,998 |
| 2 x 90,000 | Flux | 180,000 | 110,778 | 177,685 |
| 2 x 120,000 | Flux | 180,000 | 146,750 | 180,008 |
| 3 x 60,000 | Flux | 180,000 | 75,194 | 179,048 |
| 2 x 190,000 | Flux | 180,000 | 180,004 | 180,012 |

Inputs that add up to just what the machine wants still lose up to 1.5% (2 x 90,000 into 180,000).

### Belts set to exactly the rate needed (0.12.3, 2026-12-22)

That loss, and 3% with the belt after the merger exact too, came from when the merger was stepped, not how often. From the game's code
(CL 520140 Linux server): a merger with an item does nothing in its tick; a belt pulls while more than 120 cm is free at its start and
places a late item at most one step in; the front item stops once past the end. So an item that waits over a step is lost time for good. The
merger was often full when the second input's item came, or empty when the output had room. It now also gets a try (`Factory_Tick(0)`)
after every step of a chain on it (`FFast::Mergers`). Dedicated server, 30 fps, windows without a server stall:

| Into the merger | Out of it | 0.12.2 | 0.12.3 |
| --- | --- | --- | --- |
| 2 x 30,000 (belt or 2 lifts after it) | 60,000 | 96.7-96.9% | 99.6-99.7% |
| 2 x 90,000 | 190,000, 180,000 wanted | 98.5-98.7% | 100% |
| 3 x 60,000 | 190,000, 180,000 wanted | 99.6% | 100% |

Cost with 57 fast chains: 2.4-2.7 ms a frame before, 2.6-3.0 after. Uneven inputs that add up exactly (60,000 + 30,000 into 90,000) were only
simulated: 94% before, 98-99.5% now, as the merger still holds one item.
