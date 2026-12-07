# Roadmap: Grand Horse Mountain

Written 2026-12-04, from the README, the commit history and the code as they stood then. Brought up to date 2026-12-05, after the
resort: what is done is marked so, and left in place.

The game has grown very wide very fast: nine runs, dungeons with plots, the deeps, loot, a walked village, gates and medals, most of
it in the two weeks before this was written. The recommendation is to stop widening for a while and spend the next stretch on what
ties it together. The stages are in the order they should be taken.

## 0. Land what is in flight

- **Rock relief:** done and committed, and a second round made (asked: "an extra round of material/shader/displacement design for
  the rock faces and cliffs realism"). On a steep face the snow now keeps to its gullies and leaves its ribs bare, where it had lain
  in blotches (`faceForm` in `src/render/siteMaterial.ts`, the same rule in `snowLiesAt` for the skis); a face is broken into blocks
  some ten and thirty metres across, with dark joints between the lesser (`facetsBoth`, `FACETS`), the far land's faces too, and the
  snow lying smooth over them (`broad`); snow lies along the far faces' ledges; the light the snow throws up lifts the rock's shaded
  faces (`uBounce`; `?bounce=0` none). And where the rock stands out of the snow off the pistes, the land about them is laid higher,
  a metre and up to some four more on its ribs (`rockRiseAt`, `risenUp` in `game/slopeLand.ts`; `?rise=0` none): as it is laid, not
  on the graphics card, where the motion blur took the rise for movement and smeared it, and ridden as it is drawn, so that a skier
  off the piste is not inside the rock. Still owed: a check on a phone, and what the blocks cost one.
- **README:** done. Set under headings (the two games and the resort; watching and riding, the riding in its parts; under the
  mountain; the village; weather, a season and company; the screen; the address), with the village walked, a dungeon's plot, the
  tea-tray goblins and the tutorial written in, and what it said of the ten old runs brought to what is so now. It is still long:
  it is the game's whole description, and nothing was cut from it.

## 1. A safety net

- **Automated checks:** done. `npm run check` (`tools/check.mjs`) opens both games in Chrome without a window and asks them through
  `__slope`: the demo run on every piste for every skier, gold had tucked down each, the gates taken, the season's last fought
  through, nothing thrown and nothing refused by the graphics; `.github/workflows/check.yml` runs it with typecheck and build on every
  push. It found Black Tooth's gold out of reach by fifteen seconds, since put right. On GitHub it takes some thirty minutes (its first
  run was stopped at the forty it was allowed, which is now an hour).
- **`game/slope.ts`:** it is some 12,000 lines. Split it along seams as they are touched (menu, input, run's end, scoring) rather
  than in one rewrite. So far what has been added since is in files of its own (`slopeGates.ts`, `slopeAir.ts`, `slopeSnow.ts`,
  `slopeGhost.ts`, `slopePeers.ts`), each given what it needs and knowing nothing of the rest; nothing that was in it has been
  taken out of it yet. The weather and the gamepad, added inside it, are the next that could come out whole.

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
  season is won. It has a fight of its own (`LAST` in `game/slopeOrcs.ts`): larger, it throws ice at where the rider will be, the
  snow marked where it will land, and a strike slows the rider and gives it some strength back; it calls wolves at three fifths and
  rages, throwing two at a time, at three tenths; its arena is ringed with spires of ice (`Spires` in `game/slopeArena.ts`), snow falls
  while it is fought under a clear sky, and stops as it is beaten. Fought through by script to the season won, on the resort and the
  light game, and in `npm run check` (`finale`). Not yet played by hand, nor on a phone: whether its ice is too often or too seldom
  dodged by a rider steering is a matter of feel, and its numbers (`LAST`) are first guesses.
- **Goals on the village board:** done in part. The board says how far the season has come, and pays for each piste's medals and a
  captive freed, beside the dungeon's chest, great one and escape, which are now each piste's own (all six had shared The Spire's).
  Still owed: more worth spending the gold on.

## 4. The rest of the mountain

- **One resort:** done, and further than this asked. The mountain is one land of six pistes, 1.4 to 3.8 km, all down to one village,
  Threewaters, whose lift goes to the top of any of them; the ten runs and Ashbridge are out of the game's list. Threewaters has its tarn, with
  the bridge, the rink, the ice-fishers and the lodge Ashbridge had. For a phone
  there is now a light game beside it (`light.html`: six of the old runs, no village, a third of the memory), and the site opens on a
  page that offers the two. Still owed: the resort itself on a real phone (it holds some 600 MB once its land is laid, see *Reach*),
  and the north-east cirque, which has no piste. The land about the pistes at four metres lies in a box about each piste, not in all of
  the box the six share, of which it is some half: the far land is now drawn wherever it does not lie (`nearIn` in `game/slopeLand.ts`).
  It had been left out under the whole box, and the rest of the box drawn by nothing, the sky seen through the mountainsides between
  the pistes, most of all from the air on the way back to a top (seen on an iPad, and the same in every browser; Lake Wall, whose land
  is two runs' boxes, had it too). And where it ends it no longer ends in a line: across the last hundred metres inside its edge it is
  let go of in ragged patches into the far land, laid just under it there (`snowEdge` and `farSunk` in `game/slopeLand.ts`,
  `nearEdgeCut` in `src/render/siteMaterial.ts`; `?edge=0` as it had been). Close to the eye only the outer sixth of that is let go
  of, so that the rock it has is not lost to the far land's smooth sixteen-metre triangles where a skier comes near the edge.
  And the far land's snow is now the near ground's, in colour and sheen (`snow` in `makeFarMaterial`; `?farsnow=own` as it had been):
  its own was whiter than white and matt, and on the same ground in the same light came out brighter by some twenty to forty of the
  picture's 255 levels, the most on slopes turned from the sun. Measured on a sheet of snow drawn with each: now within one.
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
- **Load time:** the resort's land took nine seconds to lay and takes six. Four of the nine were finding a place for each piste's cave
  and levelling the village's ground, and three of those four were one question asked the slow way, how far a point is from a piste's
  line or a lane's, every length of every line for every point: the lines are now asked by stretches with a box about each (`lineOf`
  and `villageClear` in `game/slopeVillage.ts`), and a place for a cave that cannot be the best yet is given up before the land over
  its dungeon is measured (`trySite` in `game/slopeDungeon.ts`). What they find is what they found, to the bit, on the resort and on
  every old run. Considered and not done: working both out ahead and sending them (a kilobyte of sites, and 25 kB of levelled ground
  as it comes), which would take the last second of the four, at the price of files to be remade whenever the land, the village, the
  kickers or the cave's rules change. Of what is left, the land itself is three seconds (`sliceLand`), the six caves one, and the
  shaders, compiled after it, as long again as all of it.
- **Competition without a server:** done. A ghost of your own best run down each piste (`game/slopeGhost.ts`, *Ghost* in the menu),
  and the dungeons of the day, seeded from the date (*Dungeons* in the menu, `?daily`). No table of anyone else's times: that wants
  somewhere to keep them, or the peer-to-peer play below.

## 6. Riding together

Asked: "figure out how to make peer to peer multiplayer possible for this with still hosting on github pages".

**How it is possible.** GitHub Pages serves files and runs nothing, so it cannot pass one browser's word to another; but two
browsers can be linked straight to each other (WebRTC, a data channel), once each has been told how the other is reached, an offer
and an answer of some six hundred characters each. Something has to carry those two messages. There are three ways, and the first
is built:

1. **The riders carry them** (built: `game/slopePeers.ts`, *Riding together* in the menu). The one who invites is given a link,
   `resort.html#with=…`, to send by whatever they already talk through; the page it opens answers it and shows a code to send back;
   pasted into the inviter's menu, the two are linked. Nothing of ours, and no one else's service, stands between them. Its cost is
   the code sent back: one message more than a room's name would be.
2. **A public broker carries them:** both browsers join a room by its name on a service that is already there and asks no account
   (the trackers WebTorrent uses, a Nostr relay, an MQTT broker; the library Trystero wraps them), and the offer and the answer pass
   through it. A link alone would then join, with no code back. Its cost is that the game would lean on servers that are not ours and
   may go away, and that they see who joins which room. Not built: it is a choice to be made, not a default.
3. **A small server of our own carries them** (a Cloudflare Worker or the like, free at this size): a dozen lines that hold an offer
   under a room's name until it is answered. The pages stay on GitHub Pages; the server is one more thing to keep, and wants an
   account. Not built.

Whichever carries them, a browser has to learn how it is reached from outside its own network, for which it asks a public STUN
server (Cloudflare's and Google's, `PEERS.stun`; `?stun=0` asks none, and then only riders on one network are linked). Two riders
both behind the strictest routers (some mobile networks, some offices) cannot be linked without a relay (TURN), which is a server
with real traffic through it and is not free: they will see the link fail, and the game says so.

**What is built.** More than two ride as a star: the inviter is its middle, with a link to each of up to three others, and passes
on what each says. Each says where it is ten times a second, and the others see it on their own mountain as a figure in its colour
under its name, anywhere on the resort (on the old runs, on the same run). A run come down is told to the others with its time. The
host's *Start together* puts everyone at the top of the host's piste and counts them in, three, two, one. Each rider's mountain is
otherwise its own: its foes, its weather, its dungeons and what it finds are not shared (the dungeons of the day make them the same
dungeons, at least).

**Tried:** two pages of the game in one browser, linked by an invitation's code and by its link, each seeing the other's figure
move, begun together and counted in, a run's time told across, a rider leaving noticed. **Not tried:** two machines, two networks,
a phone, three or four riders at once; nor how it holds over a poor connection.

**Next, if it is wanted:** the others drawn as what they ride (a horse and rider, or a skier, posed from what they send) and not
as a plain figure; a finish order and a board for a run begun together; gates and medals raced; and then the harder thing, foes
and a dungeon shared, which wants one browser to be the one that decides and the rest to follow it.

## What to leave alone

More ways back to the top, more props and more kinds of foe: these are already the deepest parts of the game.
