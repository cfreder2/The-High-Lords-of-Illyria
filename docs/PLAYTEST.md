# Playing a script: `--play`

`Illyria --play script.txt` plays the game from a text script, with no one at the keyboard and no need for the window
to be in front, focused or even uncovered. It exists so an automated reviewer can fight a battle and write down how it
felt, instead of only looking at `--shot` pictures.

It is a developer hook: only a build made with `-DILLYRIA_DEV_HOOKS=ON` has it (the same switch as `--paths-demo`
and `--garrison-demo`). A normal build has none of this code.

## How it works

Every key, click, drag and wheel turn in a script is an SDL event handed to `Input::handle`, the function the window's own
events go to (`game/native/input.cpp`). So the game does exactly what it would for a hand on the mouse: the HUD gets the
first look at a click, the gestures tell a tap from a box, the key map is the real one. The simulation is not touched;
the harness reads the same JSON the HUD reads (`illyria_hud`, `illyria_conquest_state`) for `stats` and the log.

- **Real input is ignored while a script runs.** A stray keystroke is not a second player.
- **The window takes no focus.** The app runs without a Dock icon and its window cannot become key, so starting a
  script does not pull typing away from whatever you were doing. The GL context still renders into the window.
- **No sound** (with `ILLYRIA_CUE_LOG=1` or `--log-cues` the mixer runs on SDL's dummy driver, still silent, and every sound cue, voice cue and ambience change is written to stderr: `cue <id> gain pan dist delay prio -> played`), and **no saved game or settings are read or written** (a played conquest never overwrites yours).
- **Modifiers are the script's.** `key shift down` sets the keyboard modifier state the game reads, whatever the real
  keyboard holds.
- **Coordinates are window points, the units the game's own input uses** (a 1600 x 900 window is 1600 x 900 points,
  3200 x 1800 pixels on a Retina display). No conversion is needed, in either direction. The origin is the window's top left.
- **Shots are in the same points** (a 1600 x 900 PNG); add `full` for the drawable's own pixels.

## Running

```
cmake -S . -B build-play -DILLYRIA_BUILD_APP=ON -DILLYRIA_DEV_HOOKS=ON -DILLYRIA_BUILD_TESTS=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build-play --target illyria_app -j 8

# macOS: the program inside the bundle
build-play/game/native/Illyria.app/Contents/MacOS/Illyria --play tools/playtest/ford.txt \
    --play-out ~/Desktop/playtest/ford --play-log ~/Desktop/playtest/ford/ford.log
```

| option | |
| --- | --- |
| `--play FILE` | the script. A bad line is named (`line 7: no key called 'f1'`) and nothing runs (exit 2). |
| `--play-out DIR` | where `shot` writes (default: the script's folder). Made if missing. |
| `--play-log FILE` | one line a second of game time, see below. |
| `--record FILE.wav` | the run's sound, exactly as mixed for a player (the run itself stays silent), and `FILE.cues.txt` beside it: every cue, voice and ambience change, and every `shot` and `print`, each with its second in the recording. `python3 tools/sound/sound.py scene NAME` runs a scene with it and writes a timeline. |
| `--play-saves DIR` | the run keeps its saved games in DIR (`march.save`, `campaign.save`) and reads them from there: to play a save and a carrying on across two runs. Without it nothing is saved. |
| `--size WxH`, `--novsync`, `--lord N`, `--foes MASK`, `--easy` | as for the game; `--lord`, `--foes` and `--easy` are what `start conquest` uses unless the script says otherwise. |

The program prints `play: shot <path>` for each picture and `stats ...` lines to stdout, and exits when the script
reaches `quit` or its last line. Exit code 0 is a script that ran to its end; 2 a script that did not parse; 3 a `start` that
never began; 4 a shot that could not be written.

Give the program the whole of the run: `wait`s are wall-clock, and the game runs at the speed of the machine. For
repeatable scripts count the game's own time with `wait_ticks`.

## Grammar

One command a line. `#` starts a comment. Names are lower case. Numbers are plain (`1600`, `0.5`).

| command | does |
| --- | --- |
| `size W H` | the window, in points. Do this before `start`. (A display smaller than that gives you what fits, and says so.) |
| `start first` | the guided first battle, at its first step (it is no longer on the menu). |
| `start march place N` | the Long Walk from its battle N (0 to 5), with a fresh army. |
| `lab finale` | in the walk's last battle (`start march place 5`): the castle fallen silent and the boy found, at once; again, once the frost demon has risen: it falls. |
| `start conquest [lord N] [easy] [landing]` | the menu's Conquest. `landing` plays the ship coming in first, as the menu does (about 50 s; any key ends it); without it the war is in play at once. `lord` 0-7 is whom you lead (default 6, the Moonward Order). Also `conquest`. |
| `start skirmish ford\|siege\|capital\|field [budget GOLD] [defend] [easy] [deploy]` | a Skirmish: Oakhaven Ford (the flag on the isle, a bridge up and down stream; docs/GAME_DESIGN.md §4.1.4), a village's siege (one gate), a capital's siege (two doors and an inner bailey) or open ground. With `budget` both sides buy their armies at the Conquest's prices (`budget` alone: the other side as much, bought for you; without it the village siege uses its classic muster, and the Ford and the field 300 gold a side: the two hosts at the Ford are always alike); `defend` keeps the walls of a siege; `easy` is the battle AI's Easy (else Normal); `deploy` starts it as the menu does, paused for the deployment with the camera opening on the other host (`key return` begins it; without the word the clock runs at once). The setup screen itself is driven with keys: `return` opens the menu, `down`, `return` chooses Skirmish, and left / right / up / down change its rows. Also `start horde`, `start ctf`. |
| `start march [budget GOLD] [easy] [deploy]` | a new March (docs/GAME_DESIGN.md §3.7) with the army a lord would buy for the purse (450 unless said), and its first battle. Its later battles are the player's own keys: with the results sheet up `key return` opens the camp (the cursor on March on; `key up` is Fill what the purse can, above it the squads, `key return` on one fills it from the purse), `key return` on March on sets out the next battle, which waits on its deployment (`key return` again begins it). No march is read from or written to the disk (unless `--play-saves`). For tuning, the environment's `ILLYRIA_MARCH_PCT="85,120,60,55,75"` plays the five stages against those purses (parts in a hundred of the army's cost) instead of the table's in `game/src/march.cpp`. |
| `key NAME` | a tap: down, a beat (0.06 s), up. |
| `key NAME SECONDS` | held down that long (camera keys: `key w 1.5`). |
| `key NAME down` / `key NAME up` | down, and later up: for modifiers (`shift`, `ctrl`, `alt`, `cmd`) and keys held across other commands. |
| `mouse X Y` | move the pointer (one motion event). |
| `click left\|right\|middle [X Y]` | move there (if given) and click: down, 0.06 s, up. Left selects, right orders, middle pans. |
| `drag left\|right\|middle X1 Y1 X2 Y2 [SECONDS [HOLD]]` | press at the first point, hold still HOLD seconds, move to the second over SECONDS (default 0.4) in many small motions, release. Left: a selection box. Right: HOLD defaults to 0.4, because a right press held still 0.3 s is a march with a facing (the soldiers end facing along the drag). With `HOLD` 0 a short right drag is a plain march to where it began (seen in play; the view did not turn). |
| `wheel DY` | wheel notches at the pointer; positive rolls away from you (zooms in), negative toward (out). |
| `select all` | every soldier your side commands (Ctrl+A takes only those on screen; use `key ctrl down` ... for that). |
| `select N` | the squad card with index N: what clicking that card does. `cards` lists the indices. |
| `spread` | prints one line: how many of your men are alive and their extent: `x=MIN..MAX (w width, 5-95 the middle nine in ten)`, the same for `y`, and the median position. For frontage and depth of a march. |
| `cards` | prints one line: `cards 0:Name(type)=alive/total* ...` (`*` all selected, `+` some; `(ally)` not yours to order). |
| `stats` | prints one line of `key=value`: see below. |
| `shot NAME [full]` | writes `NAME.png` (into `--play-out`). The shot is of the frame as the player sees it, HUD included. |
| `wait SECONDS` | wall-clock time. Consecutive waits do not drift: the time a `shot` takes is part of the wait before it. |
| `wait_ticks N` | N simulation ticks (30 a second) of the game, however fast or slow the machine. In a Conquest the tick starts again from 0 each day (3600 ticks); the wait counts across that. Gives up after a long wall time if the game is paused (and says so); ends at once when the battle is over (it steps no more). |
| `speed N` | the game's pace: 0.25, 0.5, 1, 2, 4 (Conquest: 1, 2, 4, 8). As the `-` and `=` keys. |
| `focus away` / `focus back` | the window loses the keyboard, or has it again, as when the player switches to another program. |
| `mood N` / `mood place` | the sky and weather the battle is seen under, and nothing else about it: 0 clear noon, 1 golden evening, 2 misty dawn, 3 storm, 4 snowfall, 5 moonlit night; `place` (the default) is the one the battlefield's place on the continent gives it, always the same there (the Conquest: clear noon). Prints `mood N name`. For pictures to compare, name it. |
| `camera X Y DISTANCE YAW [UP PITCH]` | puts the camera there, in battle metres, as `--camera`; with UP and PITCH, a portrait of the man nearest there: a point UP metres above his feet, from PITCH radians above level, YAW the turn about him from straight before him. A shortcut: a player would pan with the keys. |
| `deaths spawn X Y` | the death demo: one soldier of every unit type, of your side, in a grid from (X, Y) in battle metres: seven to a row eastward, the rows 10 m apart southward, in unit type order. |
| `deaths one TYPE X Y` | one soldier of unit type number TYPE (0-27, in unit type order) alone at (X, Y); the later stages kill only him. |
| `deaths foes X Y` | the same grid of the foe's side (the other team colour), beside yours if you like; the later stages fell both. |
| `deaths melee X Y` | a fight to watch where it stands: two lines of foot, yours and a foe's, four metres apart either side of (X, Y), a few horse behind each to ride in. They fight at once, with no order (in a ford: `ford-water.txt`). |
| `deaths blast\|fell\|burn\|cut\|shot` | kills every one of them still standing that way, by a blow the simulation deals as a weapon's (`World::testBlow`; a satchel for `blast`): torn apart, felled whole, burned, a limb or the head cut off, shot. For looking at what each type leaves on the ground (docs/DEATH_AUDIT.md). |
| `deaths dig` / `deaths lean` | every man of yours, wherever he stands, digs before him as at a burial, or leans on his spade as he does while the dead man is laid in. |
| `deaths satchel X Y` / `deaths charge X Y` | a satchel at (X, Y) with its fuse lit (it goes off half a second later), or one laid and waiting for a blast or fire: a line of them four metres apart behind a lit one goes up as a chain. For looking at a blast where the script wants it. |
| `deaths tree X Y [DEG]` / `deaths trees X Y` | the tree nearest (X, Y) set alight, to come down 4 s later toward DEG (degrees anticlockwise from east; without it the dice's way and time); or the trees within 30 m listed with the ground's grade at each and the way it rises (for finding one on a slope). For looking at a fall (`tools/playtest/fire-falling.txt`). |
| `deaths bottle X Y` / `deaths fire X Y` | a dwarf of yours with bottles only at (X, Y), who throws at the foe in his reach as any grenadier does; or a bottle's pool of fire lit at (X, Y) with no one to throw it (`World::lightFire`; it says so if the ground would not take). For looking at fire on open grass, in a wood, under men or an engine (`tools/playtest/fire-look.txt`). |
| `boulder men X Y DX DY N [own]` | the boulder demo: N light infantry who stand and do nothing, in a file from (X, Y) in battle metres, each (DX, DY) on from the last; the other side's, or with `own` yours. |
| `boulder throw X Y TX TY` | throws a boulder as a catapult standing at (X, Y) would at the mark (TX, TY), with no scatter, and prints where it will come down and how far it will roll (`World::stonePath`, the forecast the player is shown). |
| `boulder count` | prints one line: the demo's men unhurt, hurt and dead; where the last stone thrown lies and how far from where it came down; every gate's strength and place. |
| `boulder ground X Y` | prints what the ground is at (X, Y), its height, and the heights 10 m each way: for finding a slope, a ford, a road. |
| `works squad SIDE TYPE N X Y TX TY [garrison]` | the works demo (docs/GAME_DESIGN.md §4.2.2.1): raises a squad of N of TYPE (its name lower case, words joined by `_`: `light_cavalry`; `light_cavalry_fire` and `archers_fire` raise it with the fire option, a Molotov or five fire arrows a man) for SIDE (0 yours) at (X, Y) facing (TX, TY), a garrison's with `garrison`. |
| `works remove SIDE TYPE` | takes every man of that type of the side out of the battle (a scene cleared). |
| `works sortie` | your riders out at the nearest engine of the foe's (as a right-click on it with them selected orders: `Command::Sortie`). |
| `works count` | prints one line: each kind of work standing and in all, those burning, the tower engines' bolts, the riders out on a sortie (and the first's mark), the timber lying and flying, and every catapult (side:hp@x,y, `*` burning). |
| `start koth [site N] [teams 2-4] [watch] [seed N]` | King of the Hill (docs/GAME_DESIGN.md §4.5.2) on site N of `kothSites` (0 Oakhaven Ford, 1 Hill, 2 Mere, 3 Ruin, 4 Vale, 5 Bridge, 6 Glade; without it a fair site at random), for so many teams (2 unless said; a site that does not take that many does not start), you on blue at seat 0 and the computer on the rest; `watch` gives blue to the computer too (a match to watch: `camera 512 512 170 0.6` is over the flag). |
| `start roll` | the Muster Roll (the main menu's row of that name): one kind at a time close up, all he does listed beside him. `key right` / `key left` the next kind, `key down` / `key up` what he does (the deaths last), `key return` again, `key tab` six of them, `key minus` slower. |
| `start sandbox [place N \| arena KEY]` | the sandbox: an open field of the continent's (place N of the match places; without it the first recommended), a squad of heavy infantry a side in its middle. `arena` opens a battlefield with set pieces instead, two small hosts on it: `pass`, `loggers`, `mill`, `stones`, `bridge`, `bowl`, `kingsfall` (the walk's pass) (docs/GAME_DESIGN.md §4.1.5). |
| `sandbox squad SIDE TYPE N DX DY` | sets down a squad of N of unit type number TYPE (0 light infantry, 1 heavy, 2 archers, 3 pikes, 4 light cavalry, 5 heavy cavalry, 22 grenadiers, 27 hyena-folk: `illyria_sandbox_types`) for SIDE (0 yours) DX, DY metres from the field's middle, facing the nearest foe; prints its card index and where it stands in battle metres (for `camera`). |
| `sandbox fight SIDE 0\|1` | whether that side fights on its own (the computer's handling); 0: it stands until ordered (its men still shoot and fight what comes). Set pieces: `~/Desktop/orders-pass/scripts`. |
| `sandbox dark SIDE` | that side is the Darkness's: its foot and beasts corrupted and past fear (below 0: nobody is). Works on those already standing, in the Muster Roll too (its men are side 0). |
| `sandbox cast WHAT DX DY [DIRX DIRY]` | a power or a set piece DX, DY metres from the middle, going toward DIRX, DIRY (else along x): `boulder`, `logs`, `meteor`, `lightning`, `whirlwind`, `shove`, `keg`, `kegs`, `rockslide`, `logpile`, `kegrack`, `giant`, `stone`, or `spring` (sets off the piece nearest there). |
| `lab menu` \| `lab list` \| `lab drill N [side 0\|1] [watch]` | the Tactics Lab: the title menu opened; its list opened; or drill N of the list (from 1) set out and waiting for Enter, with the side commanded (the drill's own unless said) or both sides played by script. The list and the result card take keys: up, down, left, right, return, w, s, n, escape. |
| `print TEXT` | prints `play: TEXT` to stdout, to mark a place, and puts it in the window's title. |
| `quit` | ends the run. |

Key names: `a`-`z`, `0`-`9`, `space`, `tab`, `return` (begins a battle waiting on its deployment, fights a finished one again, else opens the menu), `escape`, `backspace`, `backtick` (or `` ` ``: plan
orders), `slash` (help), `comma`, `period`, `semicolon`, `quote`, `minus`, `equals`, `left`, `right`, `up`, `down`, `shift`, `ctrl`, `alt`, `cmd`. (`key shift down`, `key k`, `key shift up` is Shift+K, hold fire; `key t` then clicks with shift down lay a line of satchels; `key l` then a click detonates; `key comma` then `select N` tells the selected to guard squad N.) There are
no function keys (the game binds none). The game's keys are in the in-game help (`slash`).

There is no `text` command: the game takes no typed text.

### `stats`

```
stats t=41.2 tick=1080 fps=60 frame_ms=16.7 cpu_ms=4.1 gpu_ms=6.2 sim_ms=0.35 mine=118/150 foe=127/150 outcome=0 selected=12 paused=0 speed=1 cam_x=-8.0 cam_y=-60.0 cam_height=140 cam_yaw=0.000 particles=812
```

`t` is wall seconds since the run began; `tick` the simulation's (0 until a battle has begun); `fps`, `frame_ms`,
`cpu_ms`, `gpu_ms` the HUD's own smoothed figures; `sim_ms` the cost of one simulation tick; `mine=alive/total` all the
squads on your side's cards (allies' too), `foe=alive/total` the others; `outcome` 0 while it is undecided (1 won, 2 lost: the fight stops eight ticks later and the results sheet is up);
`selected` the soldiers selected; `cam_*` the camera (battle metres; `cam_height` is its distance); `particles` the battle's alive (fire, smoke, dust: what a fire costs to draw). In a Conquest
`day`, `gold`, `cities` and `winner` follow.

A skirmish is not called the moment a host quits: the beaten run for the edge for up to 25 s while horse and light
foot ride them down (`outcome` stays 0 until then). In a Conquest a fight of the player's that ends puts up the results
sheet and holds the war's clock until `key return` puts it away: `wait_ticks` ends at once while it is up, so a script
that plays a Conquest presses `key c` now and then (it puts the sheet away; with none up it only finds the selection).

### The log

`--play-log FILE` writes a line each second of game time (each 30 ticks), and at once when the day, the outcome or a notice changes:

```
tick=300 t=10 fps=60 frame_ms=16.6 mine=150 foe=150
tick=330 t=11 fps=59 frame_ms=17.0 mine=150 foe=149 killed 1
tick=900 t=30 fps=41 frame_ms=24.1 mine=131 foe=120 lost 3 killed 7 broken=2 notice="Archers cannot reach there"
```

`lost` and `killed` are the men that fell on each side since the last line, `broken` the squads of yours that have
broken, `notice` what the HUD would show a player (a refused order's reason), `event` the newest line of the strip of what
happened to your own (a squad broke or was wiped out, a hero fell, the last army of a Conquest destroyed), `outcome` the result, `capture` the
town's capture point, `day=` the Conquest's day.

## Writing scripts that read well

- **Look first.** Start, `wait 1`, `shot first`, and look at the picture before choosing coordinates. A script that clicks
  where it guessed is a script that tests nothing. `cards` and `stats` say what is there.
- **Count in ticks.** `wait_ticks 300` is ten seconds of the game on any machine; `wait 10` is ten seconds of yours.
  Use `wait` for the start of a camera move, `wait_ticks` for the fight.
- **Hold a camera key, then let go**: `key w 1.2`. A held key is the real pan.
- **A box needs a drag long enough to be a box**: the default 0.4 s is, and the shape of it matters (the game picks
  the soldiers inside the screen rectangle, not the squad).
- **Facing**: a right-button `drag` is the facing line (held still 0.4 s first, as the game asks). A right `click` is a march to the point.
- **Queued orders**: `key backtick` starts planning, orders are then held (dashed), and `key backtick` again releases them.
  With `key shift down` a click queues after the last order instead.

## Examples

Under `tools/playtest/`. Each starts its own game and ends with `quit`.

| script | |
| --- | --- |
| `smoke.txt` | start the Ford, `cards`, `stats`, one shot. A check that the harness works on this machine. |
| `ford.txt` | Oakhaven Ford: the foot to the isle, the horse round by the upstream bridge, a shot every 10 s for 90 s (the flag's line is in the log as `capture=`), `stats` at the end. |
| `first-battle.txt` | the guided first battle (`start first`), done as its steps say, by the cards and the mouse, a shot at each, to the result. |
| `ford-watch.txt` | Oakhaven Ford left to the computer: no order given, speed 4, a shot from high up every 20 s of game time and close shots of the isle and a bridge. For looking at how it plays the ground. |
| `siege.txt` | the Siege: the siege engines and the foot to the gate, shots every 10 s, `stats`. |
| `siege-catapults-first.txt` | the Siege the patient way: the catapults alone at the gate from their reach (the range ring shown), then the foot once it is down. |
| `capital.txt` | the capital's siege: both doors looked at close, the army split between them, each company ordered at its own door, speed 4 and a shot every 20 s of game time. |
| `capital-keep.txt` | the capital to its keep: the engines open on their own, everyone is ordered at the road's door (the storm goes on to the courtyard and holds it), then at the keep's gate; the doors' strengths and the flag's line beside the minimap. |
| `skirmish-setup.txt` | the Skirmish setup screen by keys: capital, hold the walls, 450 gold, Easy, an extra catapult squad, start. |
| `ford-water.txt` | the water: a melee set in the Ford seen close and from the middle distance (rings, wakes, spray, the blood going downstream), then the dead of every type felled in the river above it, floating down, grounding and sinking (docs/DEATH_AUDIT.md, "In the water"). |
| `ford-water-bench.txt` | the same melee held close, for timing what the water's rings and blood cost: run it with `--novsync --ratio 1 --cycle 255,255h8192` (the renderer's "wake" part hidden every other 80 frames). |
| `deaths.txt` | the death demo: every unit type on open grass, blown apart, shots close up of the pieces flying and lying (change one word for the other deaths). |
| `arrows.txt` | archers shooting at foot and horse who stand and take it, close to: the arrows in the men, in their shields, in the ground and in the dead. |
| `menus.txt` | every page of the main menu, one picture each. |
| `soldiers-3d-bench.txt` | 400 light infantry in view, for timing them: `--novsync --ratio 1`. |
| `soldiers-3d-mixed.txt` | the same with a mixed host, horse and giants among them. |
| `deaths-show.txt` | to watch, not for pictures: each type in turn, close to, shot, cut, blown apart, burned and felled one after another (about nine minutes; the window's title says which). |
| `deaths-close.txt` | one death of every type, each close to: cut as it stands; change `deaths cut` to `blast`, `shot`, `fell` or `burn` for the others. |
| `soldiers-3d-kinds.txt` | the pikes, warriors, wizards, hyena-folk, monsters, beasts and catapults as 3D models: close, two views each, and in a fight. |
| `boulder-level.txt`, `boulder-line.txt`, `boulder-downhill.txt`, `boulder-uphill.txt`, `boulder-ford.txt`, `boulder-own.txt` | the boulder demo on the open ground skirmish: a stone thrown at a file of sixteen on the level, at a rank across its way, down a hillside, up it, at a bank before the ford, and through your own men behind the foe; a frame every five ticks at quarter speed from just before it comes down, then the toll (`boulder count`) and a close look at where it lies. Figures in docs/BALANCE.md, "The boulder". |
| `boulder-gate.txt` | a village's siege: the catapults selected and a ground attack aimed before the gate (the forecast ring and roll line under the pointer), the order given, and the stones that land short rolling into the doors. |
| `outworks-look.txt` | Grathmaw's outworks close: the ditch and bank, the palisade, the abatis, the watchtowers with their bowmen. |
| `works-sortie.txt`, `works-escort.txt` | a garrison's light horse sally by the sally port and burn a bare siege train; with an escort by it they do not, and once it is gone they do. |
| `works-tower-engine.txt` | the ballistas on the road gate's towers against the road train at 127 m: they hunt the engines, the engines answer the towers. |
| `works-watchtower.txt`, `works-abatis.txt` | stones thrown (`boulder throw`) at a watchtower with men behind it (it goes over, its bowmen fall, the timber flies among the men) and at the abatis (cleared). |
| `works-bank.txt` | Grathmaw defended: the forward bowmen up the watchtowers and on the bank as the besiegers come. |
| `works-barricade.txt` | stones on the road door and the barricade behind it; the door down and the army sent in. |
| `conquest.txt` | Conquest: the capital, a stack, a march to the nearest neutral town, speed 4, a shot every 20 s for three game minutes. |
| `march.txt` | The Long Walk: the first battle with no orders, its results sheet and the page after it. To walk all six with no window: `illyria_balance walk SEED` (docs/BALANCE.md, "The Long Walk"); `ILLYRIA_MARCH_PCT="40,40,55,50,45,45"` tries another curve in both. |
| `set-pieces.txt` | a tour of the six battlefields with set pieces, each sprung on a crowd: about two minutes |
| `satchel-trap.txt` | Oakhaven Ford with bought armies (300 gold a side), as a person would play the trap: in the deployment pause the pair's charges are laid in a line of five across the isle (T, Shift+click; a click in the ford is refused), they hold their fire and go down to the bank; when the Red Hand's foot stand on the isle the pair is told to detonate (L, click a charge). The log's `event=` carries "Ambush: N down" (20 as committed). |
| `satchel-trap-guarded.txt` | the same, the pikes told to guard the pair first (their card, comma, the dwarves' card): "Guarding Dwarven Grenadiers" in the log, the trap, and later "call for help: hunted". |
| `satchel-ai-gate.txt` | a village's siege with bought armies, you outside: the keepers' dwarf mines the ground inside his gate. Nothing is ordered; two shots. |

```
Illyria=build-play/game/native/Illyria.app/Contents/MacOS/Illyria
$Illyria --play tools/playtest/ford.txt --play-out out/ford --play-log out/ford/ford.log
$Illyria --play tools/playtest/siege.txt --play-out out/siege
$Illyria --play tools/playtest/conquest.txt --play-out out/conquest --play-log out/conquest/conquest.log
```

## What it cannot do

- **It cannot see.** The script does not know where a squad is on the screen. Read coordinates off a `shot`, with the camera
  fixed by `camera` (or the start view, which is the same each run), and expect them to be wrong the first time. There is
  no "click the Archers": `select N` is the only way to pick a squad by name; everything else is a box or a click on the map.
- **A squad card can be on another page.** Every squad has a card (`card_layout.h`): one row while they fit, two rows of
  compact cards in a window 900 points wide or more, and past that pages behind the last cell ("+N more": a click on it
  turns the page, its ends are arrows). The cards are in order of role (foot, bows, horse, then the rare ones from the
  right-hand end), not of index: `select N` and `cards` still use the squad's index.
- **Picking several squads, not all, needs a box.** The HUD's card click replaces the selection; there is no add. `select`
  does the same. A box (`drag left`, with `key shift down` to add) is how a script, like a hand, picks a few.
- **Time is the game's, not frozen.** `wait` is wall time; the simulation runs at 30 ticks a second in real time (faster
  with `speed`), so a slow machine runs the same ticks in more wall seconds, and a script is repeatable in what the game
  does, not in what the camera sees at an exact instant. The AI's choices are the game's (seeded); two runs of one script differ
  only through the real-time input timing, and small ones at that.
- **No sound out loud** (`--record` writes it to a file), no typed text, no touch, no pinch. The trackpad's two-finger pan and the mouse wheel's difference are not
  separately scripted (`wheel` sends whole notches: a mouse wheel).
- **Retina and the window's size.** `size` asks the window system; a window the display cannot hold is made smaller, and
  the run says so. Shots are in window points unless `full`.
- **Behind other windows, on a locked screen.** The window takes no focus and the app has no Dock icon, so a script does
  not take typing from the session; every run drew and read back frames with the window never made key. What was not
  checked: the window's place in the stack while it ran, a covered window, a locked screen or a sleeping display. macOS may
  stop drawing a window it knows is not on any display; if shots come back black or stale in that case, run with the screen on.
- **Numbers under load.** `fps`, `frame_ms` and `gpu_ms` are those of the machine the script ran on at that moment.
