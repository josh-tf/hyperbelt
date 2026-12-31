# How it works

## Why fast belts usually break

Satisfactory spaces items 120 cm apart on a belt, so a belt's speed in items a minute is fixed by how far it moves each frame. The game moves belt items once per factory tick, and its belt code expects an item to move only a fraction of a slot per tick. A vanilla Mk.6 at 60 fps moves items about 40 cm per tick.

Raise a belt's speed far enough and an item can jump a whole slot, or a whole short belt, in one tick. The game's belt code doesn't expect that, so items go missing or the belt jams. The building at the end of a belt also takes at most one item per tick, so even a belt that moves items fast enough can't hand them over fast enough.

## What Hyperbelt does

Hyperbelt keeps every step in the range the game expects. Each frame, on the host:

1. The rest of the factory ticks exactly as it does in vanilla.
2. Right after, each fast belt chain is stepped several times in small rounds, using the game's own belt code. Each round moves items no further than a vanilla Mk.6 would.
3. After each round, the buildings on that chain's ends (machines, splitters, mergers, storage) take their next item. A merger takes one item at a time, so it gets the rounds of all its input belts added together, and another try after each step of a belt joined to it.

How many rounds a chain gets depends on its speed and the frame time. A belt at 2,400 a minute or slower gets no extra rounds and runs exactly as vanilla.

## What it costs

The extra work is per fast belt chain, not per factory. A save with three 30,000-a-minute belts costs the same whether the rest of the factory is ten machines or ten thousand. The faster a belt runs, the more rounds it needs: 120,000 a minute takes about four times the work of 30,000. Each chain only gets the rounds its own speed needs, so a slow belt beside a fast one stays cheap.

Rounds are capped at 256 a frame, enough for a 240,000 Flux on a 30 Hz dedicated server. A frame that needs more (a 240,000 Flux below about 19 fps, or a hitch) steps what it can, and the next frames make up the rest, so throughput still averages out at the setting. Only if the game stays that slow for long does the belt deliver less, rather than slowing the game further.

All that work together also stops at 25 ms a frame. Only very large factories, with thousands of busy fast belts, reach that. The fastest belts then get fewer rounds and deliver less than their setting, and no items are lost. The server log's "Fast pass" line counts the frames at the limit.

## Multiplayer

All of this runs on the host. A Flux speed typed in on a client is sent to the host, which sets it. Clients are sent the speeds of up to 2,000 belts that run at a speed other than their tier's; past that, a client draws the rest at their tier's speed, while the host still moves their items at the right speed. Use the same mod version on the host and every client.

## Mod compatibility

Modded buildings on the end of a Hyperbelt work if they take items the way vanilla buildings do. A building that grabs from its belt in its own tick takes one item per frame, the same as on a vanilla belt.
