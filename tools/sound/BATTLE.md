# Every battle sound, to be recorded

The owner's word (2026-12-29): **all the battle sounds should be realistic and amazing.** Nothing synthesised stays in a battle. This is the list and what
each must be; how to make, test and install one is in `.agents/skills/illyria-sound/SKILL.md`. Work a batch at a time, in order. A sound is done when
it has been heard in its scene, before and after, and is in `made.json`. What is already recorded is in `game/web/sfx/recorded.json`: leave it.

**For all of them.** Real materials, heard close, dry, mono (loops stereo). A hard front, weight at 100-350 Hz, a short end. Five or more variants for
anything heard more than ten times a battle. **No swept or pitched liquid of any kind** ("bloop", "gulp", "plop"): the old set was full of it and the
owner heard it as bubbles. No note, no bell ring, no cinematic boom, no drum. If the service blocks a render: stop, do not reword to get round it, report it.
Things that go on (steps, hooves, wheels) are TEXTURES of 1.6-1.9 s with soft ends, laid over one another at uneven times by the game: no beat in them.

**Done (2026-12-29):** batches 1 and 2, and `snd_move_giant_tread` of batch 4. `snd_weap_blunt_crush` lacks its layer of breaking bone (the service blocked it; not retried).
Still to mend: the bows are a little like gunfire in a volley, the arrows' passing is buried in it. The cries still made by code (`game/web/voice/placeholder/`) want recording.

**2027-01-01:** water, weather, siege, fire and the rest are in, and every voice. Only `snd_weap_catapult_release` is still made by code (its render's download failed; the owner decides), its bubbling tail cut off. `snd_gore_gib_burst` is mixed from our own recordings: the service blocked a render, and the melon-and-cloth idea was not sent, as the Sound rules forbid asking again in other words. Blocked voice lines: notes in `tools/sound/made.json`.

Batch 3 (2026-12-29): the satchel's blast, throw, laying and fuse, the fireball and its cast are in. `snd_gore_gib_burst` and `snd_gore_blood_rain`: the service blocked the clip; not retried. Fire, tree and steam: one render made, its download failed, then the spend cap; briefs of batch 4 are written in `out/sound/b4-*`.
The dwarf's bottle now breaks without glass: it shares the fireball's sound, and wants one of its own (code).

## Batch 1: heard all through a melee (scenes `melee`, `charge`)
| id | what it must be |
|---|---|
| snd_gore_dismember_snap | A heavy blade through a limb: a wooden-hard crack of bone inside a dull chop, cloth and sinew tearing, over in 0.35 s. Dry. |
| snd_weap_pierce_flesh | A pike driven in with a man's weight behind it: a blunt punch, leather giving, a short scrape of the shaft. |
| snd_weap_heavy_swing | An axe or club at full swing: a slow, low heave of air, its peak 0.25-0.28 s in. |
| snd_weap_blunt_crush | A club or hoof on a body in cloth and mail: a deep dead thump, ribs cracking under it. |
| snd_gore_body_fall | A man dropping on turf: knees, hip, shoulder, not together; cloth; the breath of it. |
| snd_gore_body_fall_armor | The same in mail and plate: a heavier fall, plates shifting once, a helmet's dull knock. No bells. |
| snd_move_hooves | Six to a dozen horses on turf, out of step; weight in the ground, harness very low. |
| snd_charge_impact | Horse and men meeting: bodies, shields and shafts breaking in one crash, half a second, then falling pieces. Heard once or twice: grand. |

## Batch 2: arrows and the dead who walk (scene `arrows`, and undead)
| id | what it must be |
|---|---|
| snd_weap_arrow_bowstring_release | Again: louder, more of the bow. An elastic thrum under the snap, still no tune. |
| snd_weap_arrow_whistle | An arrow past the ear: feathers tearing air, half a second, no flute. |
| snd_impact_arrow_flesh | A short hard thud with a leather punch. |
| snd_impact_arrow_armor | A hard tick and a skitter off plate. No ring. |
| snd_impact_arrow_shield, snd_impact_arrow_wood | A solid thock in planks; a harder one in a trunk; the shaft's quiver hardly heard. |
| snd_impact_arrow_dirt, snd_impact_arrow_stone | A dull stab in turf; a sharp click and splinter on stone. |
| snd_weap_hit_bone | A dry stick-crack and two or three loose bones knocking. |
| snd_gore_bones_collapse | A skeleton coming apart on hard ground, a second long, dry. |

## Batch 3: fire and blasts (scene `blasts`)
| id | what it must be |
|---|---|
| snd_expl_satchel | Black powder close by: a crack that hits first, a deep thump in the chest, then earth and splinters raining for two seconds. |
| snd_expl_fireball | Fire bursting outward: a thump, a hungry roar, embers. NO GLASS (the wizard's too use it; the bottle needs a sound of its own, which is a change in the code: say so to the owner). |
| snd_weap_fireball_cast | Dry crackle drawn in, then a rush of flame leaving the hand. |
| snd_weap_satchel_throw, snd_weap_satchel_lay, snd_weap_satchel_fuse | Heavy canvas flung; a bag set down and a flint struck; powder cord hissing, uneven spits. |
| snd_gore_gib_burst, snd_gore_blood_rain | A body blown apart: a thick, torn, low burst; then soft heavy things landing on turf. |
| snd_gore_flesh_burn, snd_fire_catch, snd_fire_tree_fall, snd_water_steam | Real fire, real timber, real steam. |

## Batch 4: siege, stone and great beasts (scene `monsters`; tools/playtest/siege.txt)
| id | what it must be |
|---|---|
| snd_weap_catapult_release | Timber straining, rope let go, the arm hitting its beam: huge and wooden. |
| snd_impact_stone_smash, snd_boulder_impact, snd_boulder_launch, snd_boulder_rumble, snd_boulder_crush | Tons of real stone: the crack, the ground taking it, grit after. |
| snd_impact_gate_wood, snd_impact_gate_break | A ram on oak and iron, the hall behind it; then the whole gate going in. |
| snd_move_giant_tread | One foot of something weighing three tons: the ground, not a drum. |
| snd_move_wings, snd_move_wheels | Leather and great feathers beating air; an axle groaning under load. |

## Batch 5: water, mud, the air over the field
| id | what it must be |
|---|---|
| snd_move_foot_wet, snd_water_wade | Boots and legs in mud and shallows: real splash and suck, no bloops. |
| snd_water_plop, snd_water_splash_body, snd_impact_arrow_water, snd_impact_stone_water | True water, by size. |
| snd_amb_battle_far | Loop, 15-20 s: a battle over the hill, steel and men as one roar, no single blow to count. |
| snd_amb_march_column | An army's tramp far off. (The flies over the dead are gone: the owner, 2027-01-01.) |
| snd_amb_fire, snd_amb_fire_roar, the winds, rains, thunder, day and swamp | Real places, steady, stereo. |
| snd_morale_rout, snd_call_help, snd_call_answer, the horns and drums | A line of men breaking; real horns blown by men short of breath. |
