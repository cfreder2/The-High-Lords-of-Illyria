# Death audit

*How every unit type dies and what it leaves on the ground. To see it: `Illyria --play tools/playtest/deaths.txt`
(docs/PLAYTEST.md, the `deaths` command).*

## In 3D

Every soldier is a 3D model (the sprites are gone). Every type has three deaths of its own, beside the plain fall and
the fire (game/render/renderer_gore.cpp):

- **By arrows:** two to five shafts, up to eight in a big beast, stand in the skin that faced the flight and go down with the body.
- **By a blade:** the arm, the leg or the head comes off, at the shoulder or the elbow, the hip or the knee; the stump
  spurts for three seconds. A limb can come off any body but a catapult, whatever its size, from 8 overkill for a slash
  and 5 for a cleave (it was 12 and 7, and only bodies of mass under 4).
- **By a blast:** torn into his own head, trunk, arms, legs, wings, tail, weapon and shield, and a rider's mount into its
  own, with gobbets of flesh among them. They lie two and a half minutes. A catapult goes to pieces of its own.
- **By fire** (`kSoldierFs`): flames climb him, his hair goes first, and he blackens in patches that run together. The char
  splits into plates with embers in the splits, which die over half a minute and leave blood in them; about a third of him
  is raw flesh. Steel only blackens, and what he carries chars without flesh. He bleeds once he is down. A man who gets
  out of the fire keeps the burns he got (`Battle::charOf`).
- **Falling** (`game/render/ragdoll.h`): the dead fall by themselves, not by a clip. Each part is a stiff piece jointed to
  the next where a blade would cut; he is let go in the pose he died in, with the way he was going and the blow on top, and
  comes to rest on the ground as it is, so a body lies stiff across a bank. Riders come off, weapons and shields drop, a
  catapult's wheels and arm come away. A burning man runs his clip first. Sixty fall at once at most; past them, in water,
  or when nobody saw him die, the clip is played and the body tilted whole to the slope. Only drawn: the sim is not told.

The living are bloodied as they are hurt; the undead and other bloodless kinds are not. Each bone's part of the body is
in the model's file (`tools/models/soldiers/carve.py`). `tools/playtest/deaths-close.txt` looks at all 28 close.

## In the water

*"Water should also swirl with blood, bodies should float down river, etc. There should be splashing."* Before, the water
took no part: whatever fell in it was deleted (`placeRemain`), a man killed in a ford lay on its bed, blood was not
drawn on water at all and nothing splashed. To see it: `Illyria --play tools/playtest/ford-water.txt`; the pictures
are in `~/Desktop/water-fx/`.

**Bodies and parts float, and that is simulation** (`engine/sim/src/world_drift.cpp`, `tests/test_drift.cpp`). The
hyena-folk take parts and the blades of the dead, men kick parts along and blasts throw them, so where a body lies is
read by the step: the drift is in fixed point, a function of where the thing is and how long it has been dead (no
random draw, no floater reads another), and it is in the checksum (`Unit::afloat`, `Remain::afloat`, the list of what
is afloat).

- A body floats where the water is deeper than its draught (a quarter of its height, 0.45 m for a man), a part in
  0.125 m (a trunk 0.2 m). In less it lies on the bed where it fell, as before.
- The current is the river's own line (`World::flowAt`, the nearest river by its own width, so a brook's mouth does not
  turn a river): 1.6 m/s in midstream, 0.9 at the banks, dying away over 30 m beyond them, with a little set toward the
  middle. Over shallows a body drags (a quarter of the pace with no water to spare, the full pace with 0.6 m under it).
- It grounds where the water thins below its draught, slides along a bank, a rock that breaks the surface or a stone
  bridge's pier (the piers of `meshes::bridge`, worked out again in `World::pierAt`) the way that is clear, and lodges
  where neither is. A footbridge stands on piles and lets it through.
- In still water it wanders at 6 cm a second, changing its mind every six.
- An armoured man, a horse or a beast (`armoured()`) sinks once he is over 1.2 m of water and 9 to 17 s dead, and lies
  on the bed; everything else waterlogs after four minutes.
- A part flying into water stops at the surface with a splash (`ImpactEvent::Kind::Splash`) and floats; an arrow, a
  blade or a bone sinks out of sight as everything used to. At most 384 things are carried at once.
- The hyena-folk leave what is afloat alone (they do not swim).

**What is drawn** (`game/src/battle_water.cpp`, `game/render/renderer_water.cpp`, `kWaterFs`): the dead ride in the
surface, rising to it as they fall, bobbing and turned slowly by the stream, and go down to the bed over a moment when
the water lets them go. The water's shader takes two short lists, the nearest the view: up to 48 rings (each a train
of crests behind a front running outward, lit and shaded, breaking white when big) and up to 40 clouds of blood
(carried at 0.85 of the current, spreading 11 cm a second, gone in 48 s, pulled about by two octaves of noise and drawn
out along the stream, so that a fight in a ford reddens the river below it). No decals and no textures: the cost is a
loop over the lists on the water's own pixels, and nothing when the lists are empty.

- Wading: every man, horse and beast moving through water leaves rings at its feet, sized by its girth and pace, a
  wake as they spread behind it, and spray off its shins at a run; a man fighting in it stirs it as he strikes.
- A man killed in it goes down with a splash and bleeds into it; a wound bleeds a little. A part: a plop and a ring.
  An arrow: a small one. A catapult's stone: a column of water, three rings and the mist. A fireball or a burning
  bottle: steam (the visual only; the blast is the explosives work's).
- Sounds (`docs/SOUND_EFFECTS.md`): wading, a part's plop, a body's splash, a stone into water, fire on water. All
  rendered placeholders.

**Blood on land** was one shape at one size, hard-edged and red for four minutes. It is now one of four shapes by the
mark's seed (a ragged pool, a splat with fingers, a spatter of drops, a smear), soft-edged, turned and sized at random,
wet and dark-rimmed at first, a thinner brown stain within the minute (`kDecalFs`). A man hurt below six tenths of his
health leaves drops along his way for 22 s. All within the 30,000 ground marks there were.

Cost. The drift: 0.09 microseconds a floater a tick (200 parts in a river, `carrying_the_dead_costs_little`). The
shader: the renderer's "wake" part switches the two lists off, so `--cycle 255,255h8192` times them against the bare
water in one run (`tools/playtest/ford-water-bench.txt`: the melee in the ford held close, 1600 x 900 at ratio 1). On
a machine shared with other builds the GPU read 12.7 and 17.0 ms with them against 12.9 and 15.4 without (the least of
eight visits, two runs; medians 17.0 and 21.8 against 16.3 and 19.3): between nothing and 1.6 ms, inside the noise. Water
outside the boxes the lists can touch (`uRingBox`, `uDyeBox`) does none of the work. The shaders compile and link as
WebGL2 in headless Chrome (water, decal, particle); the page was not run.

One golden moved, and was pinned again: the conquest's boats (`boats_are_deterministic`), whose landings are fought at
the water's edge: 0xfb9210d597194218 before, 0xe571dcb0f29e17da now. (Its pin was already stale on the commit this
began from, which gave the first of those and not the 0x2f21fd37f25706e9 written there: something merged before had
moved it.) The Ford, the siege, Oakhaven, the raid, the melee, the queue and the conquest's own pin did not move (no
death in them falls in water). Read, not gated on.

Not done: a body lodged on a pier or a bank is not pushed off by the next one; floating bodies do not block or slow
the living; rain, and the splash of a body thrown into water by a blast after its death.
