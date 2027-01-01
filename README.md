# Grand Horse Mountain

A horse and its rider skiing down a mountain in winter: watched, or ridden. Play it at
**https://horsemountain.klaine.net** (GitHub Pages, from `main`).

It opens on its title over the showcase, and then on the map of the runs: an old map in ink of the mountains about them, as the
world's map is drawn in klaine/dungeons, the hachures heavier the steeper, woods as little trees, rivers, lakes, roads, villages and
the great peaks, and over it, as a ski resort's map has them, the six pistes of the resort in the inks of their grades (blue, red, black, each with
a mark of its own), numbered and named, a flag at each top, under a cartouche with the range's name and a compass rose. Beside it, how it is to be played, *Free ski* (the piste to yourself: kickers and tricks, gates, medals) or *Adventure* (arms in
hand, orcs up the run, the dungeon in the cave and what is found there; the same choice as *Orcs & weapons* in the menu), and
*Watch the showcase*, *Watch the demo run* or *Watch the orc hunt*; or a run, clicked on the map or in the list, opens its card: its grade, how long it is,
how far it falls, how steep it is on the whole and at its steepest, its profile from top to foot (the pointer over it says how far
down, how high and how steep there), how broad its path is, and the best won on it; and *Ride* it, from its top. (Or the groomed
slope, under the list.) Until then, while it loads, a screen says how far it has got: a bar that fills as its files come in (all
fetched at once, some 8 MB for the resort: its land, the map, the figures' clips, the rider's body), and as the run is made, stage
by stage (painting the snow and rock, laying the snow, teaching the rider to ski, dressing the rider and saddling the horse, flying the
demo run, inking the map, lighting the mountain), with what is being done and how much has come under it.

## The two games, and the resort

**Two games.** The site opens on a page of a few kilobytes that offers two, and fetches nothing of either until one is chosen: *The
Resort*, the whole mountain (some 8 MB to fetch, and some 600 MB of memory once its land is laid), and *The Old Runs*, the light
game: six of the runs there were before the resort (Silent Warden, Pale Crown, Carndale, Warden's Spur, Balestead and Warden's Fall,
0.8 to 1.8 km), each fetched as it is chosen, with the same riding, tricks, caves and dungeons and no village (some 4 MB, a third of
the memory, open in a third of the time). The page marks the one that suits what it is opened on (the light one on a phone, or with
little memory) and the one played last, and *Mountain* in the game's menu changes one for the other. They are one program
(`play.js`) run by two pages, `resort.html` and `light.html`; an address the game was given while it was the opening page
(`#g2-3`, `?world=w2-8`) is sent on to it.

**The resort.** The mountain is one land, loaded once: six pistes, 1.4 to 3.8 km long and falling 430 to 600 m, planned down a
larger world whose mountains grow toward its inland edge, all coming down to one village, Threewaters: *The Spire* from beside the
highest summit, *The Long Blue* along the ridge east of the village and down the valley under it, falling
all the way so that it keeps its speed, *Black Tooth*, which comes onto The Spire a kilometre down,
*Ridgeway* along a ridge, and *South Face* and *South Wall* down the face south of the village onto Ridgeway's last stretch.
Choosing another piste, or taking the lift from the village to its top, loads nothing; where two pistes meet they are one from
there down, and a skier can cross from one onto another. Each has its cave and its dungeon, its gates and its medals; the village
at their foot is walked (*The village*, below). Six of the ten runs there were before the resort are the light game's; the slices of
all ten are still in `slopes/`, and `?world=w2-8` and the like opens any of them (Ashbridge's four with the village they had).

**The Lyngen Alps.** A third game, at [/lyngen/](https://horsemountain.klaine.net/lyngen/) and in a folder of its own (`lyngen/`), has
a real mountain: Rørnestinden, above Lyngseidet in the far north of Norway, one run of 4.6 km from its summit to the fjord, falling
1,000 m, on the land as it was surveyed. There is no village yet. It is not groomed: loose snow lies on it, trodden firmer before each
kicker, and mountain birches, low and crooked toward the treeline, stand out onto it, with a line kept open between them.

The whole Lyngen peninsula about the run may be ridden, from its northern tip to south of Jiehkkevárri, its highest mountain, and down
to the sea: its ground comes in tiles at four metres as you near it. Out there deep snow, trees, stones and landings are more forgiving
than by the run, and a fall only holds you up a moment: you get up where you fell. *Sled* (`G`) calls a rocket sled down to you, to
drive anywhere, up as well as down, and hop off again; *Fly* (`V`) a helicopter, to fly over all of it (the pointer steers it, the mouse's left button climbs, the right sinks, the wheel sets the throttle; or *Up* and *Down*, `W` and `S`) and step off or jump out of; *Quad* (`J`) a quad, made for the roads: 160 horsepower from a turbo, an
automatic with five gears, near 150 km/h on asphalt, 110 on packed snow, some 40 in deep snow, following the road by itself while you are not steering (*Road help* in the menu), its horse left behind meanwhile (the left button or the up arrow is its gas, the right or the down arrow its brake, `Space`
its handbrake, for sliding); and a
click anywhere on the map drops you there by parachute. A run left for more than half a minute, or begun or helped in any of those
ways, is not timed. The real roads are there, asphalt or packed snow, with their tunnels, and the marked footpaths trodden in the snow. Its forest stands where
the real one does: spruce, pine or broadleaved, as tall and as thick as it is mapped, birch for the most part, with alder, aspen, rowan and willow in it.
(On a phone the land is drawn simply, all of it there to be ridden, driven and flown over; `?snow=game&trees=game` asks for it in full.)

Terrain and footpaths: contains data from [Kartverket](https://www.kartverket.no),
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/), smoothed and cut for the piste. Roads: contains data under
[NLOD](https://data.norge.no/nlod/en/2.0) made available by Statens vegvesen. Forest and farmland: contains data under NLOD made available by [NIBIO](https://www.nibio.no). Glaciers: contains data under NLOD made available by [NVE](https://www.nve.no). Buildings: contains data from Kartverket's Matrikkelen, CC BY 4.0
(SR16). How it is made: [`lyngen/README.md`](lyngen/README.md).

**The Ahr valley.** A sixth game, at [/ahr/](https://horsemountain.klaine.net/ahr/) and in a folder of its own (`ahr/`), has real land too: eight kilometres of the
Ahr's hills about Mayschoß, Rech and Kesseling, in the west of Germany, with two ways down the Steinerberg, 2.3 km to Rech and 1.4 km to Kesseling. Its woods, vineyards
and buildings stand where they do; which kind of tree stands where is a guess by the ground. The Ahr runs
through it, with the valley's roads, tracks and railway, their bridges and tunnels; two trains go up and down the line and stop at its seven stations. All of it is open, as Lyngen's mountain is: ridden off the poles, by rocket sled,
helicopter or quad, or dropped into by parachute from the map; the river is not gone into. `npm run ahr` writes the land.
Terrain: ©GeoBasis-DE / LVermGeoRP 2026, [dl-de/by-2-0](https://www.govdata.de/dl-de/by-2-0), smoothed and cut for the pistes; 3D building models, changed. River, roads, railway, woods, vineyards and ruins: ©
[OpenStreetMap](https://www.openstreetmap.org/copyright) contributors, ODbL. The hills beyond: [Terrain Tiles](https://registry.opendata.aws/terrain-tiles/), from EU-DEM,
produced using Copernicus data, and SRTM, courtesy of the U.S. Geological Survey.

**Kilpisjärvi.** A fifth game, at [/kilpisjarvi/](https://horsemountain.klaine.net/kilpisjarvi/) and in a folder of its own (`kilpisjarvi/`): the fells about Saana, in the far north-west of
Finland, twenty-five kilometres each way, with what of Norway and Sweden lies in them, to where the three countries meet. One run, of 3.2 km, goes from the summit of Saana along its back and down through the
birches to the road by the lake, falling 500 m. The lakes are frozen and may be ridden over. All that may be done out on the open mountain in Lyngen may be done here.

Terrain: contains data from [Kartverket](https://www.kartverket.no), the [National Land Survey of Finland](https://www.maanmittauslaitos.fi/en) (elevation model 2 m, 12/2026) and ArcticDEM ([Polar Geospatial Center](https://www.pgc.umn.edu/data/arcticdem/)), all CC BY 4.0,
joined, smoothed and cut for the piste. Woods: © ESA WorldCover project 2021, contains modified Copernicus Sentinel data, CC BY 4.0. Roads, paths, buildings and lakes: © [OpenStreetMap](https://www.openstreetmap.org/copyright) contributors, Microsoft and
Overture Maps Foundation, [ODbL](https://opendatacommons.org/licenses/odbl/). How it is made: [`kilpisjarvi/README.md`](kilpisjarvi/README.md).

**Senja.** A fourth game, at [/senja/](https://horsemountain.klaine.net/senja/) and in a folder of its own (`senja/`): Norway's second largest
island, all of it, from the mountains that stand out of the sea on its outer side to the woods on its inner. One run, of 3.7 km, goes from the summit of
Keipen to the shore of Øyfjorden, where no road comes, falling 900 m. There is no village to walk in, and the snow is loose, as in Lyngen. All that may be done out on the open mountain in Lyngen may be done here, over the whole island: its roads
and their tunnels are the real ones, and so are its villages, each building as long and as broad as it is.

Terrain: contains data from [Kartverket](https://www.kartverket.no), CC BY 4.0, joined, smoothed and cut for the
piste. Woods: © ESA WorldCover project 2021, contains modified Copernicus Sentinel data, CC BY 4.0. Roads, paths, buildings and fields: © [OpenStreetMap](https://www.openstreetmap.org/copyright) contributors, Microsoft and Overture Maps
Foundation, [ODbL](https://opendatacommons.org/licenses/odbl/). How it is made, and what it lacks beside Lyngen: [`senja/README.md`](senja/README.md).

The last minute ridden can be seen again at any time (`L`, or *Replay* in the menu): from the cinematic view, as it was played, from
behind, beside or freely about it, slowed down or not. Pull the handles at the ends of the bar to cut it, and save what is between them as
a video, 720p (4 Mbit/s) or 1080p (20 Mbit/s), without sound. *Report a problem* copies where you were and what happened in that stretch, with
what you write about it, as text to paste to whoever works on the game (`npm run report` reads it).

## Watching and riding

**Sound.** The game is heard from the first click, tap or key (*Sound* in the menu under *Settings*: *Always*, as it opens, *With
arms*, only while the arms are carried, or *Never*; kept): the skis' hiss on the snow, higher and louder the faster you go and
sharper on an edge, duller in deep snow and grating over stone; the wind, rising with your speed; a jump's hush, and the snow struck
as it ends, harder the longer the flight; a fall; on foot, your steps in the snow and on the boards, skates on the rink and a fire
in the inn; with the caves' drips, the smith's hammer, the church's bell and the arms as before. All of it is made of noise and
tones as it is wanted; there are no sound files.

- **The showcase**, the opening's (*Showcase* in the menu too), down The Spire: the horse and its rider (or the skier alone)
  taking a trick off six of its kickers, each coming down facing the way it went (a cork 720, a backflip 360, a 720, a barrel roll
  with a superman whip, a double cork 1080, a double backflip), and passing the sixth by off the piste, out in the deep powder beside it on whichever side no
  stones show and no tree stands; orcs coming up the run all the while (whether or not *Orcs & weapons* is on), met with every arm in
  turn, the sword to the bazooka, changing at the camera's cuts, the flamethrower pouring the whole while it is carried; and at the
  foot the robot arm coming up out of the snow, throwing it back to the top under the parachute, and the showcase again from there.
  Rendered too (in `recordings/`, which git keeps out): its whole, an edit of a minute, one of forty seconds and highlights of
  twenty, at 2 Mbps with sound and without.
- **The demo run** goes down the mountain from beside its highest summit, carving between seven kickers built on the snow and taking a
  trick off each (a 720, a backflip, a backflip 360, a ski jumper's flight, a cork 540 that lands it switch, a switch 540 that brings
  it round again, a superman whip), with turns on the snow to switch and back on the way to the foot; filmed by a cinematic camera
  that cuts from shot to shot, cameras set down by each kicker for its jump.
- **The orc hunt**, once *Orcs & weapons* is on in the menu (*Orc hunt* there, or `O`): a second demo run, the horse
  and its rider, the wildest trick each kicker will give them (a cork 720, a double backflip, a 900 and a switch 900, a superman whip
  backflip 360, a double cork 1080...), and the rider shooting down the orcs coming up the run with a tommy gun as they go.
- **Riding it yourself**, seen from behind. The first time a run is ridden, a card says how in six lines (steering, braking and
  turning round, kickers, gates and flow, the run's end, the menu), the ride held while it is up; *How to ride* in the menu shows it
  again (`?tutorial=0`, none). **Steering:** on a phone or a tablet, once *Tilt* is chosen under *Steering* in the menu (the stick at first), tipping it steers, from however it is held as each run begins:
  its right edge lowered (as a wheel is turned, or tipped lying flat) to turn right, further to skid; its top tipped away to tuck,
  toward you to stand straight; held still a few seconds a little off level, it
  takes that as level again by itself. The stick at the lower left steers too, and
  takes over while a thumb is on it: to either side to turn (carved, or skidded out at its rim), up to tuck, down to stand straight
  (an iPhone asks, as *Tilt* is chosen, whether the game may read how it is held). With a mouse or a touchpad, the pointer steers from wherever it is over
  the picture, no button held: to either side of the middle to turn (skidded out at the sides of the guide that can be drawn about the skier, wide and faint, hidden at first: *Mouse steering guide* in the menu under *Settings*, kept in the browser, `?guide=1`; hidden, the pointer is a cross),
  above it to tuck, below to stand straight; it takes the skier once it is brought within the guide, and lets it go, running straight,
  when it leaves the picture. Held down, its button brakes; a right click (a tap with two fingers) turns you round; scrolled or
  pinched, the view comes nearer or goes further off. The arrow keys too, and Shift to brake.

  **Off the piste.** You may ride out past the poles, off the marked piste, as far as you like over the land about the run (all of it
  drawn finely, short of its edge; on the groomed slope, anywhere): back between them within thirty seconds, counted down on the picture from the moment you leave them (large over the last five), or you are brought to a stop and
  the run's end (the way back you chose) throws you onto the nearest snow of the marked piste, the run going on from there
  (*Off piste* in the menu, *Allowed* or *Not allowed*, kept in the browser; `?offpiste=0`). Beyond the poles the snow gives way here and there to the mountain's stones, where it is too
  steep for it to lie: the skis grate over them, held back and jarred, and taken onto them fast, over 47 km/h, an edge is caught and
  you are thrown. Off the groomed piste the snow is deep and loose, unlined: you sink into it (less the faster), the tips of your
  skis planing up out of it (a horse carried a little nose up), throw powder up, leave a broad trench behind, and gather speed slowly, some 55 km/h at the most where the piste runs to 85. Off the piste stand trees too: glance
  off one and you go on along it, slowed; run into one and you are slowed and turned round it, thrown only straight into one at some 70 km/h (or flying low into one as fast); the skier also steers clear of them by itself, as much as *Tree avoidance* in the menu says, 0 (not at all) to 5, 3 unless chosen; pass one close at speed, within a metre and a half of its boughs at 32 km/h and more, and not touch it, and it is worth 60 points, *close shave* (once for each tree in a run). You steer freely, all the way round, and
  can go back up the run the way you came. The skis are twin tips, their tails turned up as their tips are, and riding switch the
  ski on the outside of a turn goes a little ahead. Each run begins with a push off the poles, and slowed below 10 km/h on the snow (not braking)
  you skate, a stride with each leg in turn (the horse a side at a time), until you are going 25 km/h again; uphill too, or in deep
  snow, pushing the harder, climbing at a walk, so that nowhere leaves you stuck.

  **Kickers and tricks.** The kickers are of many sizes, from a lip a metre high to one of three and a half at the end
  of a ramp of thirteen: each as big as the land after it gives room to come down on softly at some 72 km/h. Lined up on one
  faster than it is safe to take (a big one at the foot of a steep stretch, as the Silent Warden's fifth), a little over you absorb
  its lip and fly a little less far; well over, some 11 km/h and more, your skis are thrown across to check your speed just before it,
  *Speed check* said over the picture, before the trick off it is chosen. And taken fast over a
  crest that rounds over sharply, you spring off it into the air as a skier does off a roller (not often: at 70 km/h and more, where
  the snow falls away nearly as fast as you would fall). The tricks are done for you, unless you choose to make them (*Tricks* in the
  menu: *Done for you* or *By hand*, kept; `?tricks=hand`). By hand a jump is what you hold it to be, and pays half as much again:
  how you stand as you leave the lip is the trick (turning, a spin that way; tucked, a ski-jump flight, and turning with it a cork;
  stood straight, a backflip; none of them, a straight air), said over the picture as you come up to the kicker; in the air a spin
  goes on by another half turn for as long as the turn is held, and a backflip by another turn while you hold a tuck (two at the
  most, three once a guidebook has taught them); a cork kept tucked a third of a second off the lip is a double cork, if the air
  has the time for it; a flight pulled down hard as it straightens off the lip is thrown over forwards, a front flip, and with a side
  as well a misty 540; a grab is held with up and a side (held on, it is pulled into shape), a spread or a layout with down, a daffy
  with down and left, a truck driver with down and right (the horse's a flying gallop and a levade, its rider saluting); stood up out
  of a tuck over the last of the ramp, you spring off its lip and fly a little higher; a straight air leaned hard to a side,
  neither up nor down, is rolled over that way, a barrel roll, if there is time to come round; and let go
  in time it comes round to land. Held too long, or let go too late, it lands short, and well short you
  fall. Between the two are how well it was landed: *stomped*, softly and all the way round, it pays 15% more; *sketchy*, short of round or
  too hard, it is saved, just: thrown to one side, an arm flung up, the skis slow to answer for a second, with some speed gone, 60% of
  the points and nothing added to the flow. Done for you: line up on a kicker
  and one is chosen at random among those that should come round in the time that jump will keep you in the air at your
  speed (from a straight air, a grab or a daffy, through 180s to 1080s, corks, backflips, front flips, misties and barrel rolls, rolled over sideways, to double
  backflips and double corks at the wildest), milder or wilder as the upright slider at the lower right says, *Wild* at its top and *Mild* at its foot. Each trick's turns are paced
  to the time the jump gives it, to come round about a third of a second before the snow. Over the slider, *180* (`X`; lit
  while you ride switch) turns you round on the snow, to switch or back, each time the next of a pop 180, a nose butter, a smooth 180 and a tail butter, at any speed, going up a rise or an arena's wall, or stood (not on a kicker, nor braking hard at speed). And over that, *Skate* (held, or `Z`) skates you on, a stride
  with each leg in turn, at any speed: a little more speed, the less the faster you go, none past some 86 km/h. A jump come down much too hard is a fall; off a drop of the land's own, which no one chose to jump, it takes a good deal harder, and short of that is a heavy landing that costs speed.

  **A run's end, and the ways back to the top.** A run ends after a fall (a body sliding on down steep snow dug in after a second and a half, and soon stopped) or at
  the foot of the run, and you are asked how to get back to the top: one of nine ways, or *Random*. Tick *Remember my choice* and
  you are not asked again; *Back to the top* in the menu changes it (or sets it to be asked again). By chance, each way comes once
  in every round of them, in an order shuffled afresh. A huge robot arm rises out of
  the snow, takes the skier up in its claw (a horse and its rider together, the rider put back in the saddle), swings round and throws
  it back up the mountain in a great arch. Or, coming down the last stretch of the run, a whirl of snow rises at its foot and grows as
  you come down to it into a tornado under a dark turning cloud, the light going grey; stopped at the foot it comes over to you,
  ridden into it takes you there and then, and after a fall one forms beside you and comes for you; it carries the skier round and
  up its funnel, tumbling, and flings it out toward the top of the run. Or cracks run out glowing through the snow beside you, and
  the ground blows up, a fireball, smoke and slabs of snow and rock, throwing you up out of it. Or a snowman twenty metres high rises
  out of the snow beside you with a fir pulled up by the roots, and drives you back up the mountain like a golf ball. Whichever,
  over the top of the run a parachute opens and lets the skier down onto its skis there, and the next run begins, in the view it was
  ridden in. Or a flying saucer comes down out of the sky and takes you up in its beam, and carries you back in it, climbing away
  over the mountain between, to hover over the top of the run and let you down its beam onto your skis there; and off it goes up
  into the sky, and the next run begins. Or a shock goes
  through the ground and the land turns inside out about you, folding over in a wave that rolls away across the mountains: where you
  stand is now the height of the land and the peaks are pits. You are turned round to ride the run back down to its top; there (or
  wherever you fall on the way) the land folds back the right way up, and the next run begins. Or a rocket cart comes down beside
  you under a parachute; you get on, its engine lights, and you drive it back up the run, tucked for more push, to the top, where the
  next run begins (fall off, and another comes down). (Neither of the last two on the groomed slope, which has no top to come back
  to.) Or a small high-winged plane comes in low over the snow, a hook trailing on a line under it, and snatches you up as it passes;
  it climbs away over the mountain with you hanging from it, kicking, and lets you go short of the top, so that you fall, your
  parachute opens and lets you down onto your skis there. Or the ground cracks and a tower of ice rises out of it under you, a ski
  jump's in-run of ice and snow falling from its top toward the top of the run; you drop in, crouched as a ski jumper is, take off
  from its table and fly all the way back as a ski jumper flies, laid out over your skis, and your parachute lets you down at the top.
  And choosing another run while you ride one (on the map, `M`), you are taken there the same way: the new run is made while you ride
  on, *Off to* it said over the picture (on a phone, where making it holds the page for seconds, the ride is held meanwhile under a card
with a turning wheel, saying what is being done, until the new run and its shaders are ready; on a computer the card is said as you
ride on), and then one of the ways that carry you through the air (the one you keep, if it is one, or
  one by chance) takes you to its top where it lies in the world, kilometres off, over the country between; the old run is let go of
  once you are down. The tornado gathers at the foot of the run as you come down to it only when the way back is known as the run begins
  (remembered, or dealt by chance); asked at the end, it forms beside you then. All of it is filmed as a film is, whatever the view;
  The sheet at the foot of the picture says what the run came to: the points, the time to the foot (the best time on each run kept in
  the browser too) and the medal it won, how far down it got, the top speed, the tricks landed and the best of them, the foes brought down by kind, what was
  found, the chest, the blows taken. Enter (once the run is over; mid-run, twice within two seconds), a click, or on a phone *Next run* on the sheet at the foot (a tap on the picture is a thumb steering), begins the next run at once.

  **Gates, flow and medals.** Between its kickers a run is set with gates (`game/slopeGates.ts`; `?gates=0` for none), as a race course is: pairs of poles across the piste in the stretches the kickers leave free, red and blue in turn, never nearer one another than a hundred and forty metres, a flag on each pole and a line of dye on the snow between them, set to one side of the line and then the other so that taking them all is a string of turns that still comes onto each kicker. One ridden through turns gold and pays 50 points, 10 more for each taken before it without a miss, 150 at the most; one missed turns grey and costs only what it was worth; every gate of a run taken, a clean sweep, 1,000 at its foot. Nothing is run into: a pole is clipped as a racer clips one. (On the way ridden of a run that parts; none where an arena has the snow, on the groomed slope, or on the way back up.) And what is done well in a row builds *flow*, a multiplier on every point won riding, shown at the left while it is up: a trick landed adds half to it, a gate, a foe brought down or a close shave a tenth, up to four times; ten seconds with none of them and it is gone, as it is at a fall. Each run has three times to beat, tucked straight down it from the top, for a gold, a silver and a bronze medal, from its length and how steep it is; the best won on each is kept in the browser, and said on the run's card on the map with its times. Riding wins points, thrown up over the picture where
  they are won: a jump landed is worth what was made of it (each half turn of spin, each flip, a cork, a grab, switch), the more the
  longer in the air, and its length; the most won in one run on each slope is kept in the browser, and shown beside them.

  **Arms.** With *Orcs & weapons* on in the menu (off at first), the skier alone or the
  horse's rider carries a weapon in place of its poles, and takes up a better one as it brings orcs down, counted over every run
  until the page is opened again: first the sword, a long one for both hands drawn from its back (its scabbard left empty there),
  a cut at a click (or a tap), a second and a half to each, drawn up quickly over a shoulder and down past that side at once (the side the orcs within reach will be on as it
  comes down, else the right and the left in turn), then brought back slowly; held, the blade waits drawn up, a ring filling about the guide's mark, and cuts as it is let
  go, a whole one (0.8 seconds) reaching near half as far again and over twice and a half as hard, a yeti cleft at a blow more often than not (200 points, *cleaved*); each blow struck home felt, a chop,
  the view jolted, the blade's sweep turned red; and you can ride them down too; ten more down, a pistol, held out in both hands on straight arms, a shot a click; fifteen more, a shotgun, put to the shoulder, a spread
  of shot a click; twenty more, a flamethrower, held, a jet of burning fuel thrown some twenty metres that splashes over the snow and
  leaves it burning; twenty-five more, the tommy gun, put to the shoulder, held to fire; thirty more, a lightning gun, held, a bolt every
  half second, which leaps from orc to orc, four at the most: white-hot and wrapped in a blue glow, forking and forking again, striking,
  dimming and striking again as lightning does, the picture flashing blue-white with it, arcs crawling over each it struck and sparks
  thrown off it, small arcs crackling about the gun's mouth while it is held, and a bolt out of the sky onto each it brings down; thirty-five more, a bazooka, laid on the shoulder, a rocket a click, which blows up all within seven metres of where it strikes, the run's end's
  explosion made small.

  **Aiming, and the dice.** How they are aimed is chosen in the menu, *Aiming* (kept in the browser; `?aim=free`): *Auto*, at first, the
  arms aim themselves, locked on a foe (the nearest they can reach and see ahead, the sword's at either side; kept until it falls or is
  lost, given up for one come much nearer), brackets about it and a thin bar of its strength under them; *Attack* strikes at it (Space,
  or the mouse button; held, firing on, or the sword held drawn up), and ◀ ▶ beside it lock on the next foe to the left or the right
  across the picture (Q and E, or Tab), as does a click or a touch on one; by them, its name, its hit points, and the last roll made at
  it. The arms do not snap to it (asked: "Autotargeting is now like a aimbot robot that just snaps from a target to target in a
  millisecond"): a moment after a foe is taken up they swing round to it, no quicker than the arm turns (the sword 400 degrees a second,
  the pistol 240, the lightning gun 200, the shotgun 190, the flamethrower 160, the tommy gun 120, the bazooka 80, quicker for what is
  worn), the brackets about the foe wide and dim until the gun is on it, closing in as it comes; what is fired before then goes where
  the gun points. On a computer they lie at the lower left, where the stick is not; by touch, *Attack* large in the lower right corner, ◀ ▶ beside
  it, the 180 and *Skate* over it. Each attack at the foe locked on is rolled (`game/slopeDice.ts`), as a tabletop game rolls it: a
  twenty-sided die and the arm's skill (and the accuracy worn; less in the air, for each seven metres past where it strikes true, for
  the foe going fast across the view, a point for each 25 degrees a second, for the gun not yet quite on it, and for the rounds just
  fired, the tommy gun held down some two points) against how hard the foe
  is to strike, its guard (a goblin's and a wolf's higher than an orc's, the draugr's lower); a natural twenty always strikes and strikes
  hard, a critical, its damage dice thrown twice (the sword's on 18 and over, the pistol's, the lightning gun's and the bazooka's on 19),
  a natural one always misses; and what is not rolled to strike (aimed by hand, a blast, fire, a leap of lightning, a ward) strikes hard
  as often. A critical's number is thrown up large and gilt, *critical* under it, with a burst of golden sparks, a ring and a jolt. What strikes rolls its damage (the sword 4d6+14, the
  pistol 2d6+7, each of the shotgun's nine pellets 1d6+2, the tommy gun 1d8+3, the flamethrower 2d6+4 for each fifth of a second a foe
  is kept in its fire, lightning 2d8+13 and seven tenths as much at each leap, a rocket 8d8+50 at the heart of its blast; a round's,
  the pistol's, a pellet's or the tommy gun's, less past where it strikes true, down to two fifths at three times as far), thrown up over
  the foe as it is done (gold, a critical; *miss* where it missed); a round that misses goes wide of it, a rocket into the snow a few
  metres off, whose blast may catch it all the same. *Free*: each is aimed at the guide's mark, the button firing it (and Shift
  braking); on a phone or a tablet, a finger on the picture fires it there, an orc near the finger aimed at itself, while tilting or
  the stick steers; what is aimed true strikes, and only its damage is rolled. (Fewer orcs at a time on a phone or a tablet.) What is carried is said beside the count, and a card at the lower right, beside the tricks' meter and drawn as it is, fills
  toward the next, a block for every five brought down, the arm named at its head and how many more at its foot, gilt as it is taken up.
  With *Orcs & weapons* on, how wild the tricks are is earned, not chosen: the slider becomes a meter of eight blocks, empty as the page
  opens, filled by each trick landed (the more it is worth the more of a block, up to a whole one) and each foe brought down (a tenth of
  a block for an orc, half a block for a yeti, a block and a half more for a great one), emptied by a fall (three blocks) and by a blow
  taken in the dungeon (one, more for a harder one); it is kept over the runs until the page is closed, and each block won or lost is
  said beside it. Only full, at *Wild 8/8*, do the guidebooks' tricks come up off the kickers, and then as often as the wildest.

  **Foes.** Orcs come up the
  run in hordes to be brought down, red blood on the snow (none from the burnt or the struck by lightning), how many counted with
  the info; each shot, burnt or struck down a hundred points and a white cross where a round struck, each run down or cut down a
  hundred and fifty, and a double, a triple, for each downed hard on the last. Each foe has so many hit points: an orc 24, a goblin 16,
  a wolf 20, the draugr 36, a yeti 100, a barrow-king 160; run down, one takes 30. Not only orcs: each horde is of one kind
  (`game/slopeFoes.ts`): orcs, crouched; goblins, small and quick, running in packs of up to ten; wolves, galloping up faster
  than anything and cutting across towards the skier's line (half as much again); further down, the draugr, the frozen dead,
  shambling, pale and iced, who take a blow more than an orc and do not bleed (half as much again); and yetis, twice a man's height in
  shaggy white fur, one or two at a time, who take many (a cut held full, or a rocket's heart, near enough; fire kept on them near
  two seconds), worth five times an orc. One
  struck and not brought down reels a moment, and a white cross shows where it was struck. A yeti comes with a name, and met (within
  fifty-five metres, or struck) its strength shows in a long thin bar across the foot of the picture, what a blow takes left pale a
  moment before it drains; brought down, a *Felled* banner.

  **The arena.** Where yetis come, riding, an arena is laid for the fight
  (`game/slopeArena.ts`): a quarter-pipe across the run some way below them, its face curving up to near upright at a blue lip with a
  flag at either end. Ridden into, it carries the skier up its face and throws it straight up off the lip, as a halfpipe's wall does
  (spins and flips can be made up there), and it comes down onto the face again going back up the run, to the yeti; up there
  you steer and skate as anywhere (only on the pipe's face, its speed run out, are you turned back down it). The yeti is kept between the pipe and some fifty
  metres above where it came, coming after the skier; four boosters, amber crystals over the snow, lie up the run from the pipe's foot,
  each a push of some thirteen metres a second taken by riding through it (and back nine seconds later). Kickers are taken away about
  it while it stands. A yeti beaten does not fall: it goes down on its knees, its name pulsing gold on its bar, and the next blow, of
  whatever kind, sends it off into the far lands by one of the run's ends that wants no steering, drawn by chance (not the land turned
  inside out, the rocket cart or the ice jump): the robot arm comes up beside it, takes it in its claw and throws it; a whirlwind comes
  over and carries it round and up; a blast goes off under the snow at its side; the saucer draws it up into its beam and flies off
  with it; the snowman drives it off with its fir; or the plane snatches it on its hook and climbs away. Thrown, it goes on up and away
  over the far valleys, tumbling, and is gone with a glint; then the fight is won, *Felled*. (A second beaten while one is being sent
  off is knocked off by the blow itself, in a burst of snow.) Its yetis gone (or the pipe ridden round, and the skier gone on past it),
  the pipe sinks back into the snow. Not in the demo runs, which never meet it.

## Under the mountain

**The caves.** Halfway down every run, a cave opens beside the piste in a face of rock under a mound of snow: in a bank that rises
beside it where there is one (Silent Warden, Warden's Spur, Balestead), elsewhere in a knoll raised for it near the edge of the run's
snow, the piste drawn in beside it so that the knoll and its camp stand off the run. Two torches at its mouth and a camp before it: a fire in a ring of stones smoking, logs to sit on, a rack, wood
stacked. Ride into the camp and the skier brakes to a stop and takes its skis off, leaving them (and the poles) on the rack; the horse's
rider gets down and leaves the horse standing by the rack. Drive the rocket cart up into the camp and it is left there, put away, and you get off and go on foot as from skis. On foot the view is from above, as a dungeon game's is (Diablo, Minecraft
Dungeons), and the controls are its own: W A S D (or the arrows) go up, down, left and right across the picture, running (Shift,
walking); the mouse aims, and a click attacks (with nothing carried, walks to where it is; the right button always walks there, held, after
the pointer); by touch, the stick goes, and a tap attacks there (or walks there); the wheel, or *Distance*, brings the view nearer or
further. Into the mouth and down a tunnel of rough rock to a gate of dressed stone, the camp and the snow about still drawn over its first metres (where only the mound lies over it), then the snow over it all no longer drawn, the dark about,
and the cave cut away over a height above its floors, its roofs and the tops of its walls, the cut stone capped dark, each wall's top edged pale. Behind the gate, a dungeon made afresh each time the page is
opened (the same while it stays open; its seed is in `__slope.cave()`, and `?dungeon=` a given one brings it back), grown as watabou's
One Page Dungeon grows one, by tags dealt with it (`?tags=` names any): its size (*small*, most often, *medium* or *large*: five to
thirteen rooms), its layout (*ordered*, regular rooms straight on from each other; *winding*, long corridors, a chain; *chaotic*, any size,
branching, with ways round; *compact*, rooms close together), its levels (*flat*, or *multi-level*: a stair down, two in a large one),
and what it is (*tomb*: crypts, an ossuary, a shrine, the tomb itself with its great coffin on a dais; *temple*: shrines, libraries,
a pillared hall, the sanctum; *prison*: cells, guardrooms, the warden's room; *vault*: vaults, stores, the hoard). Each room is grown
off an earlier one down a short corridor, its doorway an open arch, a door standing open or a portcullis drawn up, and furnished as
its kind is from the props made for it: barrels, crates, sacks, tables, a desk, stools, benches, bookcases of books, scrolls,
candlesticks and candelabra, altars, statues, coffins, a dais, urns, braziers burning, banners, skulls, bones and skeletons, shackles,
bedrolls, buckets, a rack of spears, heaps of gold, cobwebs. Furthest from the gate, behind a portcullis, the last room and its chest
(5,000 points, once a run). It is lit by its torches, candles and braziers and the light carried in, darker where its walls meet its floors and in its corners, and what stands in it lit from the side its light comes from; the place is named as you come in
at the gate, and each room said as you come into it. What has not been seen of it is dark: its halls and rooms come out of the dark as
they come into sight (within eighteen metres, nothing solid between, through doorways too), and stay; foes in it are seen only while in
sight. On foot in it, the minimap shows its plan as far as it has been seen, turned as the view is, you at its middle. With *Orcs & weapons* on, what you carry comes in with you, held as on skis on the walk (aimed with the pointer), and foes come at you in the dungeon: out of rooms some way off and out of sight, a pack at a time, of orcs (two to four), goblins (three
to five, quick, striking light) or the draugr (two to four, slow, striking hard), finding their way to you round the walls, through the
doorways and up and down the stairs, striking at you as they come up to you, each blow rolled as yours are: its d20 and its skill against your guard of 12 (a goblin's
+4, an orc's +3, the dead's +2, the barrow-king's +5), *dodged* when it misses; struck home, its damage rolled (an orc 1d8+2, a goblin
1d6, one of the dead 1d10+4, the barrow-king 2d8+7; a natural twenty a crushing blow, its dice thrown twice, the picture reddening at
its edges), said in red over you, thirty points lost for each hit point of it, the meter's blocks as hard as it was against an orc's,
and you are thrown back as far; and as many hit points of your health lost, in a bar at the foot of the picture (sixty of them, coming
back slowly once no blow has come for four seconds, and all of them as you leave the cave; all gone, you are beaten, and a new run
begins from the top); and now and then, alone and no sooner than a minute and a half after the
last, a barrow-king, a crowned draugr half as tall again as a man, named, its strength in the bar across the foot of the picture,
of 160 hit points, striking two and a half times as hard as an orc; shot, cut, burnt and blown up as on the run, your rounds stopped by the walls. Walk out of the camp, and the skis go back on (the rider back in the saddle) and
you ride on down from there (come in on the cart, too: down, the run carried on as before the cart came).

**A dungeon's plot.** Each dungeon is laid with a small story of its own (`plotDungeon` in `game/slopeDungeon.ts`), told by what is
found in it, and may have any of: its last room locked, and the key somewhere else in it; a door barred from one side, to be come
round to; a room hidden behind a cracked wall; darts from traps in a hall; a room flooded; a crack that lets the day in; a chasm
crossed by a bridge; three braziers to be lit in the right order; a captive to be freed; a hermit at the camp, who says what he knows
of it; and a ghost, who rises as the last room's great one. Opening the last chest brings the place down, and the way out is an ice
tunnel, laid toward the piste below the camp as the cave is dug: slid down ahead of the collapse, leaning in its bends, and at its end
flown out of the bank off a kicker of ice with a trick, slowed and seen from beside, back onto the piste.

**The deeps.** On a run that parts, the two dungeons, one on each way, are joined under the mountain: in a lowest room of each, a
door, and through it the deeps, a way of some two to five hundred metres from the one to the other, laid afresh with the dungeons
(from their seed, so the same for the same `?dungeon=`). Down from the first door by one of seven ways (a stair round a shaft, a stair
tower turning square, a stair back and forth across a tall hall, a great stair, a slope of scree, a ledge along a wall, or an old
lift of planks on chains, called to you and ridden down standing on it), long ones broken by a room to rest in (a guardroom, a
cistern, a shrine); then two to five chambers under the mountain (a pillared hall, a chasm crossed by a bridge, a cleft, a grotto
with a still pool, a hall fallen in), each named as you come into it; and up the same way to the other door. Off the way, some
side ways (two to four, as many as fit) out of the walls of its passages and chambers, each a passage to a room at its end (an armoury, an ossuary, barracks,
a storeroom, a wellhouse, a forge, a sunken chapel, a hermit's cell…), sometimes a second room beyond: where the chests most often
are, and foes waiting in barracks and bone pits. They are a little to find the way through: a side way's passage is as broad and as
high as the way's own, half of them leave at a slant as a fork in the way does, some part again to a room of their own, and most
crossings have a way round, out of one wall and back in further on through a room of its own, either way leading on. Some have a
great chasm, round and forty metres deep, crossed on a narrow bridge and crossed again square to it on a second bridge some seven
metres over or under the first: half the time by the way through itself, which goes round outside the chasm's wall after the first
bridge, rising or falling, and over the second; else by a side way to a lookout room beyond. The deeps are laid between any number of doors, not only two: a run
that parted three ways or more would have a door in each dungeon, the way through joining the first two and each other door's own way
down joined into it where it comes nearest, each door the way out to its own dungeon and its own way down the run
(`__slope.deeps(seed, 3)` lays them with doors made up for the look of it, walled, where a run has fewer dungeons). They are laid out as the run is made, and built (and their shaders made) only as the skis first come off at one of its caves, behind the loading screen a moment, so that a run that parts opens as quickly as any other. Each passage is cut its own way, as the seed has it: a natural tube of rough rock, its walls in and out, its floor uneven; a hewn
gallery, straight walls and a flat roof, some propped with old timbers; a masonry barrel vault; the rooms and halls dressed stone, tiled;
from one to the next over a few metres. Rubble lies at the foot of the natural walls, stalagmites stand in the grottos and the clefts, water
lies in hollows, crystals in the grottos and down a great chasm's wall light the rock about them cold; each room is furnished as its
name has it (crates, barrels and sacks in a storeroom, weapon racks in an armoury, skulls and urns in an ossuary, an altar and candles in a
chapel, an anvil, grindstone and tool rack in a smithy, a well and trough in a wellhouse, a throne in a throne room, an alchemist's table, jar
shelves and a cauldron in a den, a cooking fire and firewood in a kitchen, wine racks in a cellar, egg sacs in a spider's nest, glowing
mushrooms and moss in a fungus garden, rails, ore and a mine cart at a mine head, gems in a treasury), and filled past those few pieces by its size: about each table stools or benches and on it what was being
done there, barrels and crates two and three together and crates stacked, the rest of its walls lined with its own goods (a second row
out from them where it keeps goods), a stack, a table or an anvil out on its floor, litter about it and cobwebs in its corners, all
clear of the way through it and of any way leading off it; the hewn galleries that are propped
have rails laid down them, a cart or ore left on them, picks and lanterns; the grottos grow mushrooms and moss, a fallen hall keeps a
broken column or a giant's stone head, a chasm has cages and chains hung over it. `__slope.propGallery()` lays every prop on the snow
ahead, to look them over; embers go up from the braziers, dust hangs in the air, mist drifts low in the chasms, and what is any way off goes into the dark. The stairs and bridges
are solid stone, the halls tall, a way passing over another where it turns; lit by torches and braziers, the light worked out as
the dungeon's is; laid to keep well under the land, the straight ways down turning at their rooms toward where it stands higher. Foes come out of dens in its halls and guardrooms (each lets out
so many packs, and is then empty), find their way along it to you and are seen only through its open space; its chests open as a
dungeon's does, with gold and something more. On foot in it, the minimap shows as much of it as you have come near, the map of the
runs the same, dashed, as a tunnel is. Come out at the other dungeon and walk out of its mouth, and your horse comes round to its
camp riderless on its skis, or your skis on their own, sliding down from above the camp to the rack, watched from the camp; and
you ride on down the other way.

**Loot.** Riding, the chest at a dungeon's end gives something besides its gold, and every great one felled leaves something
behind (`game/slopeLoot.ts`): thrown up glowing out of where it was found, a gem in its rarity's colour (*Common*, *Fine*, *Rare*,
*Ancient*) under a beam of light, it waits there a moment and is then drawn to you, nothing found ever lost, and a card high in the
picture says what it is and what it does. What is found is kept in the browser, worn at once if nothing is worn in its place, and
changed in the menu under *Pack*, a card for each thing, clicked to wear it. *Skis*, each better at one thing and a little worse at
another: slalom skis turn sharper and run a little slower, downhill skis run faster at the top and turn wider, powder skis float in
the deep snow off the piste, skating skis push on from slow, iron-edged skis run faster over the stones before an edge catches.
*Boots*: padded boots take a harder landing, spring boots pop higher off a kicker's lip (the trick chosen off it chosen for the longer
air), masters' boots land a spin or a flip come up some degrees short, hobnailed boots grip the stones and take a little harder
landing. *Wards*, about you while you carry arms, a ring on the snow as far as each reaches, flaring as it acts: an ember ward burns
every foe within it, a storm ward calls lightning down out of the sky on the nearest every couple of seconds, a barrow ward turns
aside the blows of the orcs in the dungeon, a magpie's charm adds to the points won for tricks and foes. *Weapons*: an arm of the foes' ladder made
better, striking harder and (what fires) firing quicker, carried in place of the arm the foes have given while it is worn, but only
once the foes have given the last of theirs, the bazooka: until then it waits in the pack, said so there and as it is found; better
balanced too, the heavy ones quicker to swing round, the pistol and the lightning gun truer, the shotgun true further. *Gloves*, a
*ring* and a *necklace* make the arms aim themselves better: shooting gloves swing them round quicker, gauntlets hold them steadier on
a foe going fast across the view (and strike a little harder, but swing slower), kidskin gloves both quicker and truer; a hawk's ring
truer, a ring of far sight true further, a quicksilver ring much quicker and a little less true; an owl's-eye pendant truer and true
further, a hunter's torc steadier and quicker, a necklace of wolf teeth quicker and a little harder. Without *Orcs & weapons*, or
riding the horse alone, none of these is found. And
*guidebooks*, read as they are found and learned for good: *The Rodeo Scrolls* (a rodeo 540 and 900), *The Barrelwright's Almanac*
(the double barrel roll), the *Codex of the Three Turnings* (the triple backflip) and the *Treatise on the Triple Cork* (triple corks
of 1440 and 1800), the trick chosen off a kicker then sometimes theirs, when the air it gives is long enough and the slider wild
enough (with *Orcs & weapons* on, only with the meter full, at *Wild 8/8*). Touring skis and touring boots keep you off the piste
some seconds longer before you are sent back. And *maps*, *Notes on a Forgotten Slope* of a run (the one ridden as often as not, else
another on the mountain), kept in the pack under *Maps* (`game/slopeTrail.ts`): ridden, that run is laid with an old way down off the
piste, found from a seed of the map's own as the land is made, out across the land to a cave of its own in a clearing some way off,
never climbing nor too steep, the woods keeping off it; its old tracks glow on the snow, a light running down them, and a beam of
light stands where they leave the piste's edge. On them the off-piste clock does not run (and they may be ridden with *Off piste* not
allowed). Its cave, raised in a knoll turned into the rising ground, has its own camp and dungeon; walked out of it, skis on, the
plane comes and lets you down onto the piste across from where the way ended, the run going on. A map of the run ridden lays its
slope out when the run begins again. Nothing worn alters the demo runs. `?pack=0` rides with nothing found, without forgetting what is kept.

## The village

**Threewaters.** All six pistes end in one village, in the valley where they meet (`game/slopeVillage.ts`, laid out by `npm run
village`): a street up from the foot to a square, the inn, the shop and the smithy facing it and the church across its head; houses of
timber and of boards along the street and the pistes' edges; and a tarn in the gully south-west of the square, sixty metres long, with
a bridge over its bay by the street, a jetty, a rink, the ice-fishers' huts, a boathouse, and at its far end the lodge. Ridden into at
the foot of a run, it is walked: you are set down on foot in its forecourt, the skis on the rack and the horse waiting by it, and go
about it as in a dungeon, seen from above, villagers walking its street. Its keepers stand at their doors or behind their counters,
each walked up to (`game/slopeTown.ts`):

- the **inn**, walked into: a bed and a hot meal (15 gold: health in full, and blows a quarter softer in the next dungeon), the talk
  of the mountain (2), or a room till dusk (10), slept through to the lamps lit and the village gathered at its brazier;
- the **smith**, at his anvil: what is worn tempered, each thing three times at the most, for gold;
- the **trader**, in the shop: three things for sale, and what is in the pack and not worn bought for a third of its price;
- the **church**: a blessing (10 gold: one blow in five turned aside in the next dungeon); the crown's shards laid on its altar, and
  with three laid the stair down to the crypt, a dungeon of its own, where the Frost King lies;
- the **notice board** in the square: how the season stands at its head, and under it what the village pays for, in gold: each
  piste's dungeon (its chest, its captive, its great one, its escape) and each piste's medals;
- the **lift**, at the rack: up to the top of any of the six pistes, nothing loaded; or the map of the runs; or skis on, and back up
  by the way chosen as at the foot of any run;
- the **lodge**, across the tarn: a mug of hot cider (4 gold: health in full), an hour at a fishing hole through the ice (5, three
  times a visit: a fish to sell, and now and then something the lake took), and what the ice-fishers say.

The village remembers the dungeons: a captive freed comes to live in it, a great one's trophy hangs in the inn, and more of its
windows are lit the more dungeons are cleared. A raid may come on it at dusk, fought in its street. And once a great one has fallen
under the mountain, goblins on tea trays are sent down the run after you as you ride: they snatch gold and make off with it, and drop
it when they are brought down. (The light game has no village: its runs end at the foot, and the way back up is asked there.)

## Weather, a season, and company

**Weather.** A run has its weather and its hour. *Weather* in the menu chooses one, or leaves it *As it comes*, when each run
begun has its own: clear half the time, and the first always; or snow falling out of a grey sky, the light flat and the far slopes gone
into it; or a whiteout, a gale of snow with nothing seen past a hundred metres; or evening, the sun low and gold and the ridges' shadows long over the snow; or a night run, the moon where the sun was, stars, the
village's windows and lamps lit, and a torch carried that lights the snow some tens of metres about. It changes what is seen, not how
the snow rides (`?weather=clear`, `evening`, `snow`, `white`, `night` or `any`). In Lyngen it is clear unless the menu is asked for something else.

**A gamepad, a ghost, the day's dungeons, and no network.** A gamepad is taken up as it is plugged in: its left stick (or its
cross) steers as the stick on the picture does, riding and on foot; A or the right trigger attacks, and begins a run again once it is
over; B or the left trigger brakes (on foot, B dodges); X turns round, Y skates, the shoulders lock on the foe to the left or the right,
Start pauses and the button beside it opens the menu. The fastest run kept for a piste leaves a ghost, a pale figure that rides the
piste again beside you from the top, where that run was at the same moment (*Ghost* in the menu hides it). *Dungeons* in the menu
chooses between dungeons dug afresh each time the game is opened and the dungeons of the day, dug from the date, the same all that
day for everyone (`?daily`). And the site can be installed and played with no network: what a game fetches is kept as it is fetched
(`sw.js`), so each of the two opens offline once it has been opened online, the light game with the runs that were chosen.

**Riding together.** Others can ride the mountain with you, with no server between: your browsers are linked straight to each
other (`game/slopePeers.ts`). *Riding together* in the menu, under *Play*: give yourself a name, and *Invite* makes a link to send to
a rider by whatever you talk through. Opened, it shows them a code to send back; paste that into your menu, *Let them in*, and the
two of you are linked (up to three others, each invited the same way, all through the one who invited). Each sees the others on the
mountain where they are, a figure in a colour of its own under its name, and is told as one of them comes down a piste and in what
time. *Start together*, the inviter's, puts everyone at the top of the piste the inviter is on and counts them in. What is shared is
only that: each rider's foes, weather and finds are its own. A browser asks a public server how it is reached from outside its own
network (`?stun=0` asks none: riders on one network only), and two riders both behind very strict routers cannot be linked at all.

**The season.** What is won is kept in the browser as a season: the arm carried (how many foes have been brought down), how
full the trick meter is, and the great ones laid to rest under each piste, beside the pack, the gold, the medals and what the village
remembers, which were kept already. The mountain's story has an end. The first great one felled under a piste carries a shard of the
Frost Court's crown, one to a piste; three laid on the altar in Threewaters open the crypt under the church; the Frost King laid to
rest there, the last of them, The Old Man of the Mountain, waits below the summit, a great yeti three times as strong, met riding The
Spire from its top with *Adventure* chosen (in the light game, which has no village, he comes once the great one under each of its
six runs is laid to rest). He fights as no other: he rises out of the snow with his name across the picture, larger than any yeti
before him, in an arena ringed with spires of ice, and under a clear sky snow begins to fall. He lifts boulders of ice over his head
and throws them at where you will be, the snow there marked red until each comes down: struck, you are slowed hard, your flow is lost,
and he has some of his strength back, so keep moving. At three fifths of his strength he calls a pack of wolves down into the arena,
between you and him; at three tenths he rages, quicker, throwing two at a time. His bar is marked where each part begins. Brought to
his knees and struck once more, he is sent off into the far lands, the snow stops, and the season is won. The notice board in the village says how far the season has come and what is
next in it, and pays for more than it did: each piste's medals (bronze 30 gold, silver 60, gold 120, each once), and a captive brought
out of a piste's dungeon (50), beside its chest, its great one and its escape, each piste's dungeon now its own on the board. *Season*
in the menu says where it stands and begins it again: the arms, the meter, the crown and the bounties are taken back, the pack, the
gold and the medals kept, and after a season won the next one's great ones are a quarter as strong again.

## On the screen

**On a phone or a tablet**, held either way, what is read sits in one slim strip across the top: the arm carried and how many more
to the next over a thin bar, how wild the tricks are (eight pips, earned with *Orcs & weapons* on; else a *Mild*–*Wild* slider), and
the menu as a square button of its own. What has just happened is said under the strip (a great one's bar and what is found under
that); the run is a slim rail at the right, its top, its kickers in brass, the cave and its foot along it and an arrow for how far down
you are, tapped for the minimap (tapped again, the rail). The bottom is left to the thumbs: the stick, its *Tuck* and *Straight*
inside its ring (or wherever the left thumb comes down on the left of the picture, under the strip: the stick comes to it there, and
goes back to its corner as it is let go; a finger on the rest of the picture fires what is carried), and *Skate* and *180* as two round buttons at the lower right, *Brake* (held) over the stick. Leaving the window while riding pauses
the ride. The run's end is a sheet at the foot (a card held
sideways): what became of it, its points, how far down and how long, the tricks landed, what was brought down and found, and *Map of
the runs* or *Next run*. On a computer the same, held as a phone held sideways is (larger on a screen of a good height), the minimap kept
whole at the right rather than the rail, and no stick.

*Menu* (or `H`), at the top right, opens everything else: beside the picture on a computer or a phone held sideways, as a sheet from
the foot on a phone held upright, the picture sliding aside so that the skier stays in sight. At its head a card names the run and
what you are doing, with *Resume*, *Restart run* (riding) and *Map of the runs*; under it four tabs, one part shown at a time and the
last chosen kept: *Play* (the demos or riding, the orcs and weapons, off piste, steering, the way back, the runs), *Pack*, *Skier & view*
(the skier, the skis, the camera, slow motion) and *Settings* (the minimap, the info, the snow, resolution and blur, the keys). In
more detail: *Play* (watch the demo or ride; watching, pause, its speed and its timeline, which names its parts and can be dragged along;
riding is held while the menu is open), *Slope* (*Map of the runs*, the map the game opens on, or `M`; the resort's six pistes, all down to Threewaters: *The Spire*, from beside the highest summit down the side of its valley; *The Long
Blue*, the longest, along the ridge east of the village and down the valley under it, never so flat that it is skated; *Black Tooth*, onto
The Spire a kilometre down; *Ridgeway*, along a ridge's crest and down its end; *South Face* and *South Wall*, down the face south of the
village and onto Ridgeway's last stretch. They are one land: where two meet a skier is on the one steered onto, a run counts as the
piste it was begun on, and each has a cave and its dungeon. The light game's list is its six runs, each fetched as it is chosen; where a run parts, a sign says which way goes where and a run counts as the one it is come down; or a groomed slope
going on for ever: one run is held at a time, the one left let go of), *Skier* (the horse with its
rider, the horse alone, or a person on skis, an adventurer with a sword on its back; the horse's skis, two long or four short),
*Camera* (*Cinema*, *Behind*, *Beside*, *Iso* (isometric: high, looking down across the slope at forty-five degrees, as on foot in the
cave), or *Free*, turned by hand; `C`, `B`, `S`, `A`, `F`, as they are pressed and not as they repeat held; watching begins in *Cinema* and
riding from behind, and each keeps the one it was last left in, on foot in the cave too (where the view is always isometric); and its distance; from behind on a phone held upright, twice as far
off to begin with) and *Picture* (the snow detailed or plain, the minimap shown or
hidden, how finely the picture is drawn, *Auto* going on, past half as finely, to drawing without the blur and the glare, then with softer shadows, and then (on a computer, with the game's own trees) with the trees painted from nearer
while frames still come slowly, and kept for next time; the blur). Escape or `H` opens and closes it. `M` opens the map of the runs (riding, the ride held while it is open; the dungeon under the run ridden marked at its mouth, an arch,
and its plan as far as it has been seen drawn in ink in a box of its own in a corner, walls inked, rooms paper, halls hatched, stairs
ruled, a red dot where you stand in it). `R` switches between watching and riding; `Space` pauses, the demo or the ride (*Paused* in the middle of the picture, clicked or tapped to go on; riding with arms, it attacks).

The light: a sun low across the mountain and the sky's blue light, the sun's shadows sharp about the skier; and beyond them the
mountains' own shadows, each ridge and peak shading the slopes and the valley floors below it from the sun as it stands over each run,
worked out once as the run is laid (some tens of milliseconds) and lighting all that the sun lights, the snow, the trees, the houses,
the skier riding into a spur's shadow; a haze lying in the low ground, so that the valleys and the lowlands go pale with distance
while the ridges over them stand clear; and a glare about what is brighter than sunlit snow, the sun's disc, glints, fire, flashes,
taken from the picture at a quarter of its size (a few hundredths of a frame), let go with the blur where *Auto* finds frames slow.
The shadows of clouds drift over all of it on the wind, broad and soft, dimming the sun by a third where they pass (`?clouds=0`), so that a long run is ridden through light and shade and the far slopes are dappled. And the air is not empty (`game/slopeAir.ts`; `?air=0`): fine crystals of ice hang in it about the eye and drift on the wind, each flashing as it turns to the sun, streaming past as you ride, the nearer the faster; and ravens wheel over the run, one about every two hundred metres of it, banked into their turns, their wings beating slowly.
And the snow throws light back up onto what stands on it, the skier and what comes up the run, as bright snow does, so that seen
against the sun they are not black shapes on the white.

Where the ground is too steep for snow to hold, the mountain's rock shows (`cragOf` in `src/render/siteMaterial.ts`), the same rock
under the skis and a mile off. Near the eye it has depth: a picture of a crag (the `crag` recipe in `src/render/textures.ts`: blocks at
four sizes, tilted, stepping from one to the next, meeting in clefts) is read as how high the stone stands, and the line of sight is
followed down into it until it meets stone, so that the blocks stand out of their clefts and hide what is behind them, and the sun is
followed back out, so that the clefts lie in shadow; on a steep face it steps in ledges besides. At every distance it is bedded, each
bed its own shade, gullied and ribbed down its faces, stained where water runs off it, and snow lodges where it turns its face up.
`?rock=coarse` leaves out the depth (as a phone or a tablet does), `?rock=fine` has it anywhere, and `?rock=plain` draws the far
land's rock as it had been, in level beds.

The info at the top left (what the skier is doing, how fast, how far down, the points and the orcs brought down) is hidden at
first, the picture clear: *Info at the top left* in the menu under *Picture* shows it (`I`; `?info=1`), kept in the browser.

The minimap, at the right under *Menu* (`N` shows or hides it; `?minimap=0`): the whole run small, turned so that the way down it
points up, as the way ahead does in the picture seen from behind; its marked piste pale, its kickers in brass, its top a green dot
and its foot a dark bar; and the skier on it, an arrow the way it goes, gold while off the piste and hollow at the map's edge when
further out than it shows. Light to draw: the run is drawn once for each run, and each frame only the arrow set over it. (None on
the groomed slope, which has no foot.)

## In the address

For this visit only (none of these is kept, as a choice made in the menu is): `?nointro` (no title, no map), `?pack=0` (nothing found worn), `?offpiste=0` (kept between the poles), `?skier=person` or `?skier=horse`, `?skis=four`, `#g2-3` (a piste of the resort: `#g2`, The Spire, and `#g2-2` to `#g2-6`; in the light game `#w2`, `#w2-3`, `#w2-10`, `#w2-2`, `#w2-17` and `#w2-41`), `?world=w2-8` (any of the ten old runs, by its slice), `?land=groomed`, `?weather=night` (or `clear`, `snow`, `white`, `any`), `?daily` (the dungeons of the day), `?tricks=hand`, `?stun=0` (riding together on one network only), `?snow=plain`, `?orcs=1` (*Orcs & tommy gun* on), `?coat=plain` (the horse's coat as it is drawn on a phone; `?coat=hair`, as on a computer), `?trees=plain` (the snowy firs, as on a phone; `?trees=game`, the game's own trees, as on a computer),
`?dungeon=` (the cave's dungeon from a given seed, rather than a new one), `?tags=` (its tags: `?tags=prison,large,winding`), `?view=behind` (or `beside`, `above`; watching), `?rideView=cinema` (or another; riding), `?menus=1` (the menu open), `?blur=0` to `2`, `?res=1` (or `0.75`, `0.5`; otherwise drawn finer or coarser as
frames come), `?glare=0`, `?ridge=0` and `?haze=0` (no glare, no mountains' shadows, no haze in the low ground), `?clouds=0`, `?air=0` and `?gates=0` (no clouds' shadows, nothing in the air, no gates), `?rock=coarse`, `fine` or `plain` (the rock without its depth, with it anywhere, or the far land's as it had been), `?bounce=` (how much light the
snow throws back up, 1.8 otherwise, 1 as it had been), `?tone=agx` or
`neutral` and `?exposure=` (another curve for the picture's tones, or more light; 0.92 otherwise), `?webgl` (WebGL 2 rather than WebGPU). Where the graphics report that they could not draw something as the page opens, it opens
again drawn more simply (the plain snow; then by WebGL 2) and keeps to it in that browser, said in the menu under *Picture* with a way
to try the full picture again; `?safe=0` forgets it, `?safe=1` or `?safe=2` asks for it.

## Working on it

```bash
npm install
```

```bash
npm run dev
```

serves `game.html`, the page the game is written in, with its figures and its slice of the mountain from `figures/` and `slopes/`.

```bash
npm run typecheck
```

```bash
npm run build
```

writes the game as it is served: `play.js`, its program with three.js, and six pages that run it, `resort.html`, `light.html`, `lyngen/index.html`, `senja/index.html`, `kilpisjarvi/index.html` and `ahr/index.html`,
finding `figures/` and `slopes/` beside them. GitHub Pages serves them from the top of `main` (with `.nojekyll`, and `CNAME` for the
domain), so rebuild them and commit them with any change to the game. `index.html`, the page the site opens on, is written by hand
and not built.

```bash
npm run check
```

opens the built page in Chrome without a window and asks the game itself, on every piste: that the demo run lands every trick for
every skier, that gold can be had tucked straight down, that the gates can be taken, and that nothing was thrown or refused by the
graphics (`tools/check.mjs`; `--quick`, `--only demo,medals,gates`, `--lands g2-3`, `--say`; some ten minutes, and no package to
install: it talks to Chrome over its debugging port). GitHub runs it on every push, with the types and the build
(`.github/workflows/check.yml`).

```bash
npm run skirun -- w2 8 10 --picture runs
```

makes the world `w2` again (in some seconds) and looks for runs down it (in some minutes), lists every run it keeps, best first: where
each starts and ends, how far it falls, how steep it is, how much of it keeps to a crest, the nearest of the world's great peaks and
the nearest village or town to its foot; and writes the slices of those named by their place in that list, `slopes/w2.json` for the
first and `slopes/w2-<n>.json` for the `n`th (here the eighth and the tenth, the slices of *Ashbridge* and *Carndale*, made again as they are). With no runs named it only lists them. With
`--picture`, it also draws the search into that folder, over the whole world and about each run written. A run written is offered
in the game once it is added to the runs in `game/slope.ts` (or at once, with `?world=w2-5` in the address, for the fifth).

```bash
npm run skirun -- g2 1 --map 1,2,3,4,5,6
```

writes the resort: the world `g2` made again (`WORLDS` in `tools/skiRun.ts`), its six pistes planned from their tops to the hub
(`PISTES` there, `tools/piste.ts`), and the one land that carries them all, `slopes/g2.json` (7.3 MB, 4.7 as it comes), with its
map, in some six minutes; `npm run village -- g2` then lays out Threewaters at their foot. With no run named, `npm run skirun -- g2`
only lists the pistes, in half a minute.

```bash
npm run skirun -- w2 --map 1,3,8,10,2,14,17,25
```

writes the map of the runs named (`slopes/w2-map.json`): what the world's ink map needs of the world about them, five kilometres
and more across, on a lattice of sixteen metres (`--cell` another), its rivers and ways thinned to what the map can show; and each
run's line, its profile and what it is like, from its slice. The game draws the map from it as it opens.

## What is here

- `game.html`, `game/slope.ts`: the page and its program (the loading screen, the opening, watching and riding, the demo run's pilot, the tricks given a
  rider, the views, the sky and the light, the picture's blur, grade and resolution); `game/slopeLand.ts`: the land it goes down, the slice of the mountain or the
  groomed slope, its snow, firs, piste poles and the country round about; `game/slopeTrees.ts`: on a computer, the woods of the land
  about the run as the game grows them (its walk over the world's `treesIn` and `growTrees`, in winter, and spruce where it would grow
  oaks and ashes), whole near the eye, more simply further off and painted beyond, grown in blocks about the eye as it goes;
  `game/slopeArm.ts`, the robot arm at the run's end, the parachute, and the throw's flight; `game/slopeStorm.ts`, the tornado,
  `game/slopeBlast.ts`, the blast, `game/slopeSaucer.ts`, the flying saucer, `game/slopeSnowman.ts`, the snowman, `game/slopePlane.ts`, the airplane, `game/slopeIce.ts`, the ice jump, and
  `game/slopeInvert.ts`, the land turned inside out, and `game/slopeCart.ts`, the rocket cart, the run's other ends; `game/slopeGun.ts`, the tommy gun, its
  tracers, flash and sound; `game/slopeSnow.ts`, the run's own sound, the skis, the wind and the steps; `game/slopeGates.ts`, the gates set down a run; `game/slopeGhost.ts`, the ghost of the best run; `game/slopePeers.ts`, riding together (the links between browsers, and the others' figures); `game/slopeAir.ts`, the ice in the air and the birds over it; `game/slopeArms.ts`, the weapons taken up in turn, the flamethrower's fire and the lightning's bolts; `game/slopeOrcs.ts`, the hordes coming up the run; `game/slopeFoes.ts`, what they are made of (orcs, goblins, wolves, the draugr and yetis, their hit points and guard); `game/slopeDice.ts`, the dice the fight is rolled with; `game/slopeArena.ts`, the arena laid where yetis come (the quarter-pipe and the boosters); `game/slopeLoot.ts`, the loot (what may be found, drawn, kept, worn and shown);
  `game/slopeSplatter.ts`, their blood on the snow; `game/slopeDungeon.ts`, the cave beside each run, its camp and the dungeon in it (where it is, the snow levelled and cut for it, the rooms grown, the torches' light worked out); `game/slopeFoot.ts`, on foot there, the person by the packs' walk and jog and the horse's walk and trot made here; `game/slopeProps.ts`, the props the dungeon is furnished with; `game/slopeDeeps.ts`, the deeps between two dungeons (laid out from their seed, built, lit, walked, and their foes' dens and chests); `game/slopeSign.ts`, the sign where a run parts; `game/slopeMap.ts`, the map of the runs, the runs over it, their cards and profiles.
- `src/maps/inkWorld.ts`: the world's ink map, as klaine/dungeons draws it (the map of the runs is a stretch of it).
- `src/figures/`: the figures: the person (`alpine.ts`, posed by a handful of numbers, on the ground and in the air), the horse
  (`horse.ts`, made in code on a skeleton of its own; `horseBody.ts`, `horseSculpt.ts`, how it looks; `horseCoat.ts`, its coat as hair, on a computer), the adventurer's clothes and
  sword (`outfit.ts`), skis and poles (`gear.ts`), a body gone limp (`ragdoll.ts`), posing (`posing.ts`), and the figures' files
  (`library.ts`).
- `src/render/`: the game's materials for snow, rock and the far country (`siteMaterial.ts`), the textures they are painted from
  (`textures.ts`), meshes (`geom/meshBuilder.ts`); the game's trees, grown (`planting.ts`) and drawn as cards in levels
  (`vegetation.ts`); `scene.ts` holds only the two types those name.
- `src/core/`: the slice of the mountain as it is kept and read (`skiSlice.ts`), the map of the runs (`runMap.ts`), and the seeded
  random numbers (`rng.ts`); and, for finding runs (the game takes of it only the little the ink map reads), the generated world (`world.ts` and what it is made with: its land
  `terrain.ts`, `worldLand.ts`, `stream.ts`, its places `site.ts`, `valley.ts`, `highlands.ts`, `castle.ts`, `archipelago.ts`,
  `coastland.ts`, `fit.ts`, its ways `way.ts`, its names `names.ts`) and the runs found down it and sliced (`skiRun.ts`).
- `tools/skiRun.ts`: finds runs down the world, or plans a resort's pistes down it (`tools/piste.ts`), and writes their slices and their map (`npm run skirun`); `tools/village.ts`, a village laid out at their foot (`npm run village`); `tools/build.mjs`, the game built;
  `tools/trimClips.mjs`, `figures/clips.glb` cut down to the clips the game names (to play another, take the whole file from
  klaine/dungeons again, name the clip in the program, and run it).
- `figures/`: the figures, by Quaternius, CC0 (see `figures/LICENSE.txt`): `clips.glb` (the mannequin and the clips it plays), and
  `superhero-male.glb` (the body the adventurer is dressed on).
- `slopes/g2.json`, the resort's one land, with all six pistes; `slopes/g2-map.json`, its map (fetched as the page opens); `slopes/g2-threewaters.json`, its village.
- `slopes/w2.json`, `slopes/w2-3.json` and eight more (`w2-8`, `w2-10`, `w2-2`, `w2-14`, `w2-17`, `w2-25`, `w2-40`, `w2-41`): the slices of the mountain:
  ten runs found in a generated world, by their place among those its search kept, or laid by hand (`npm run skirun`; *Lake Wall* carried further up its
  spur than the search began it, `RAISED` there; its foot, and the whole of *Ashbridge Bend*, laid by hand to end where *Ashbridge*
  does, and *Lake Wall East* from Lake Wall's top, `LAID`, as *Warden's Fall* is from where it leaves *Warden's Spur* to a point on the floor of its glen; Lake Wall East's stretch out on its own across the far side of the spur
  terraced, `TERRACED`: its snow cut and filled into a bench along a hillside it had crossed tilted twenty to forty-five degrees, six
  now, banks above and below it, none of it where it runs beside Lake Wall), and the land about each, a metre apart
  near the run (each fetched only when it is skied, about a megabyte, some 0.6 to 0.7 of it as it comes); `slopes/w2-map.json`, the
  map of them (fetched as the page opens).

## Where it came from

Split from [klaine/dungeons](https://github.com/klaine/dungeons), where it is `lab/slope.html` and grew alongside the game: these
are the files that page needs, as they were at its commit `4137fd8`, with `lab/` as `game/`. The world the runs are found in, and
the finding of them (`src/core/`), and the world's ink map (`src/maps/inkWorld.ts`), are as they are there at its commit `6754077`, so
that the slices made here are those made there;
`tools/skiRun.ts` is this repository's own, writing here and listing every run kept. The whole story of how it was built, asked for step by step, is in
that repository's `docs/03-plan.md` (items 64 to 83). The titles are set in Cinzel and Cormorant Garamond, from Google Fonts (SIL Open
Font License).
