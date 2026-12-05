# Roadmap: Grand Horse Mountain

Written 2026-12-04, from the README, the commit history and the code as they stood then. Brought up to date 2026-12-05, after the
resort: what is done is marked so, and left in place.

The game has grown very wide very fast: nine runs, dungeons with plots, the deeps, loot, a walked village, gates and medals, most of
it in the two weeks before this was written. The recommendation is to stop widening for a while and spend the next stretch on what
ties it together. The stages are in the order they should be taken.

## 0. Land what is in flight

- **Rock relief:** done and committed. Still owed: a check on a phone.
- **README:** it has fallen behind. It says nothing of the tea-tray goblins or the tutorial, and most of its body is of the ten
  runs the resort replaced.

## 1. A safety net

- **Automated checks:** `CLAUDE.md` asks for manual checks after every ride change (the demo landing every trick for every skier,
  gates still rideable, gold still reachable). Script these through `__slope` in a headless browser and run them with typecheck and
  build on every push. There are no tests or CI today.
- **`game/slope.ts`:** it is 11,264 lines. Split it along seams as they are touched (menu, input, run's end, scoring) rather than in
  one rewrite.

## 2. The first ten minutes

- **What a new player sees:** *Orcs & weapons* is off at first, and the dungeon fights, loot and weapon ladder all sit behind it.
  Offer the choice on the title: *Adventure* or *Free ski*.
- **Sound:** it defaults to "with arms", and there is sound only for weapons, gates and caves. Skis on snow, wind by speed, landings
  and the village would do more for feel than any further graphics pass.
- **Tricks by hand:** done, as a choice (*Tricks*: *Done for you*, as it opens, or *By hand*). The stance at the lip is the trick, a
  spin or a flip goes on while it is held, and it pays half as much again. Still owed: barrel rolls and double corks by hand, a go at
  it on a phone's stick, and whether it should be how the game opens.

## 3. A reason to come back

- **Progress that lasts:** the weapon ladder and the trick meter reset when the page closes, while the pack, medals and village memory
  persist. Decide what a "season" is and keep all of it.
- **An arc with an end:** shards opening the crypt is the seed. Extend it across the mountain, with one great one per run and a finale
  at the summit.
- **Goals on the village board:** medals to beat, dungeons to clear, captives to free, with gold as the reward and things worth
  spending it on.

## 4. The rest of the mountain

- **One resort:** done, and further than this asked. The mountain is one land of six pistes, 1.4 to 3.8 km, all down to one village,
  Threewaters, whose lift goes to the top of any of them; the ten runs and Ashbridge are out of the game's list. Threewaters has its tarn, with
  the bridge, the rink, the ice-fishers and the lodge Ashbridge had. Still owed: a look
  at it on a phone, where a 7.3 MB land weighs most (and some 1.4 GB of memory once it is laid), and the north-east cirque, which has no piste.
- **A second village:** not yet. A piste to another valley would want one.
- **Weather and time of day per run:** a night run by torchlight, snowfall, a whiteout. This is cheap variety on top of the light work
  already done.

## 5. Reach

- **Gamepad support and an installable, offline page:** neither exists yet.
- **Load weight:** `index.html` is 2.7 MB and the resort's land 7.3 MB (4.7 as it comes), which matters on phones.
- **Competition without a server:** a ghost of your own best run, and a dungeon of the day seeded from the date.

## What to leave alone

More ways back to the top, more props and more kinds of foe: these are already the deepest parts of the game.
