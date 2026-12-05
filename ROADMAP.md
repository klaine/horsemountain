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

- **Automated checks:** done. `npm run check` (`tools/check.mjs`) opens both games in Chrome without a window and asks them through
  `__slope`: the demo run on every piste for every skier, gold had tucked down each, the gates taken, nothing thrown and nothing
  refused by the graphics; `.github/workflows/check.yml` runs it with typecheck and build on every push. It found Black Tooth's gold
  out of reach by fifteen seconds, since put right. Still owed: the workflow has not yet run on GitHub.
- **`game/slope.ts`:** it is 11,264 lines. Split it along seams as they are touched (menu, input, run's end, scoring) rather than in
  one rewrite.

## 2. The first ten minutes

- **What a new player sees:** done. The map of the runs, the page the game opens on, asks first how it is to be played: *Free ski*
  or *Adventure*, with a line saying what each is; the same choice as *Orcs & weapons* in the menu, which had been the unmarked
  door to the dungeon fights, the loot and the weapon ladder.
- **Sound:** done. The snow is heard (`game/slopeSnow.ts`): skis on it by speed, the edge in a skid, wind, powder, stone, the
  take-off and the landing, a fall, footsteps on snow, floor and ice, a hearth indoors; and sound is on as the game opens. Made by
  measuring it, not by ear: its levels want listening to.
- **Tricks by hand:** done, as a choice (*Tricks*: *Done for you*, as it opens, or *By hand*). The stance at the lip is the trick, a
  spin or a flip goes on while it is held, and it pays half as much again. Barrel rolls (a straight air leaned hard to a side) and double corks (a cork kept tucked) are by hand
  too, each begun only if the air has the time for it. Still owed: a go at it on a phone's stick, and whether it should be how the game opens.

## 3. A reason to come back

- **Progress that lasts:** done. A season is what is kept: the arm carried, the trick meter, the great ones laid to rest under each
  piste and whether the season is won (`slope.season`), beside the pack, medals and village memory, which were kept already. *Season*
  in the menu begins it again, and after one won the next one's great ones are stronger.
- **An arc with an end:** done. One shard of the crown under each piste, the first time its great one falls; three open the crypt;
  the Frost King laid to rest brings the season's last, a great yeti, out below the summit on The Spire (`horde.due`); beaten, the
  season is won. Not done: the last one has no arena or fight of its own, only a name and three times the strength, and beating it
  was tested by script only as far as its coming and the win's paying (`__slope.season('win')`), not by a fight played through.
- **Goals on the village board:** done in part. The board says how far the season has come, and pays for each piste's medals and a
  captive freed, beside the dungeon's chest, great one and escape, which are now each piste's own (all six had shared The Spire's).
  Still owed: more worth spending the gold on.

## 4. The rest of the mountain

- **One resort:** done, and further than this asked. The mountain is one land of six pistes, 1.4 to 3.8 km, all down to one village,
  Threewaters, whose lift goes to the top of any of them; the ten runs and Ashbridge are out of the game's list. Threewaters has its tarn, with
  the bridge, the rink, the ice-fishers and the lodge Ashbridge had. For a phone
  there is now a light game beside it (`light.html`: six of the old runs, no village, a third of the memory), and the site opens on a
  page that offers the two. Still owed: the resort itself on a real phone (it holds some 600 MB once its land is laid, see *Reach*),
  and the north-east cirque, which has no piste.
- **A second village:** not yet. A piste to another valley would want one.
- **Weather and time of day per run:** done. Snowfall, a whiteout and a night run by torchlight, chosen in the menu (*Weather*) or as
  it comes, each run its own (`WEATHER` in `game/slope.ts`, the snow falling in `game/slopeAir.ts`). Seen only: it does not change
  the ride. Looked at in the preview on the resort; not on the light game's runs nor on a phone, and the wind is not yet heard.

## 5. Reach

- **Gamepad support:** done (`stepPad` in `game/slope.ts`: the stick or the d-pad steers, A attacks, B or the left trigger brakes, X
  the 180, Y skates, the bumpers change the foe locked on, Start pauses). Tried only with a made-up pad in the preview, down a whole
  piste and begun again with A: not yet with one held in the hand.
- **An installable, offline page:** done (`sw.js`, `manifest.webmanifest`, the icons). What a game fetches is kept as it is fetched,
  and the game opens from what was kept when there is no network. Tried on the light game with the server stopped; the worker is
  registered over https only, so not yet from GitHub Pages itself, and installing it from a phone's browser is not yet tried.
- **Load weight:** `play.js` is 2.7 MB (0.8 as it comes) and the resort's land 7.3 MB (4.7 as it comes), which matters on phones. The
  resort's memory was 1.3 GB and is 600 MB: each of its six caves had kept the whole mountain's snow as it was before its hole was
  cut (`carve` in `game/slopeDungeon.ts`, now a patch about the hole), 570 MB of it, and the village's bridge its builders, 80 MB.
  `npm run check -- --heap` says what holds the rest. Still owed, of that 600: the snow at a metre is kept as one lattice over the
  whole box the six pistes lie in (`readGrid` in `src/core/skiSlice.ts`), 95 MB of which one point in eighteen has snow, and every
  shape drawn is kept beside what the graphics card was given of it, some 250 MB. The first is the dungeons project's file too, and
  everything that asks the snow's height reads the lattice by its rows; the second is three's, and some of it is read again (tracks
  settling, what is walked on). The light game holds some 240 MB.
- **Competition without a server:** done. A ghost of your own best run down each piste (`game/slopeGhost.ts`, *Ghost* in the menu),
  and the dungeons of the day, seeded from the date (*Dungeons* in the menu, `?daily`). No table of anyone else's times: that wants
  somewhere to keep them, or the peer-to-peer play below.

## What to leave alone

More ways back to the top, more props and more kinds of foe: these are already the deepest parts of the game.
