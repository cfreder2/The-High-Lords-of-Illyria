# Wild Illyria: the landless start and what lives between the towns

The rules (built 2026-12-29) that make Conquest a war of small warbands in a dangerous country. The war is still won one way: by taking the
country (the last lord standing, or more than half of the 80 towns, when the rest lay down their arms). Everything here is danger, or help, on the way to that.

## 1. Nobody starts with a castle

Every lord, the player's and the computer's, comes ashore at a port of his own nation's with a warband and a war chest:
his hero, a squad of light infantry, a squad of archers and his realm's few rare troops.

- **The old capitals stand neutral**, each with a strong garrison. Your own is the nearest great prize, not a gift.
- **The ports** (`Conquest::ports`, `engine/sim/src/conquest_ports.cpp`): eight, one a nation, the same in every war. They are found from
  the coastline: dry, gentle shore with open sea before it (no lake, no river mouth), joined by land to every old capital; a village
  to march to by a way that goes through no walled town, close by none and over no mountain pass; and the band's own ground 95 m or more from any
  walls, since a garrison shoots at whoever stands in its bows' reach. Of all such shores the eight farthest apart with the most even
  first marches are taken: 392 to 1,594 m to the nearest other port, 5 to 185 seconds' march to the first village, and no two lords by the same village. Each
  nation is given one so that all together land as near their old capitals as may be. A port is a pier, a ship, stores and a banner: a place to land,
  which nobody holds, takes or burns. The east coast is all mountain and has none.
- **Quiet water:** the sea by a lord's own port does not make the drowned likelier, as water elsewhere does.
- **The first step is a village.** The lord names it as they land and says which way it lies. The warband starts a short march from an open village: six men
  of its levy hold the green. A village pays a little gold and raises light infantry, which takes days.
- **The purse runs down** until you hold something. The band costs pay from the first dawn.
- **Your seat** is the first walled town you take (deed: "We raise our seat at ..."). Take a capital, and your seat moves
  there. A seat's banner is slow to pull down, as before.
- **Losing the seat** loses the realm: your towns swear to the victor. But a lord who is himself in the field fights on,
  landless again, with whoever is with him. He is out of the war only when he falls in it with nothing left, or (a computer
  lord) when he bends the knee at a council.
- Old saves, whose lords began with capitals, play on by the old rule (`Conquest::Setup::landless`).

## 2. The creatures

Three new kinds, of no side. They never fight one another, or a neutral garrison.

| | Life | Blow | Pace | Nature |
|---|---|---|---|---|
| **Wight** | 105 | 17 | a slow man's | Drowned dead. Walks the bed of deep water. Never breaks |
| **Bear** | 260 | 30 | faster than a man | One animal. Bleeds, and runs when badly hurt |
| **Ghost** | 55 | 9 | a man's | Passes over water. Its touch frightens: a squad breaks before it dies |

Fire is the answer to a wight, pikes to a bear, a hero or veterans (who do not break) to a ghost.

## 3. Places in the wild

Laid down at the start from the war's seed: on land a man can reach, away from towns and from one another. 42 in all: 8 caves,
8 boats, 5 mills, 8 hoards, 7 caches, 6 wells (now and then one short, where a seed leaves no ground for it). They stand on the
land as solid things, turned to their slope, river or shore, and can be seen by whoever looks (within his men's sight: the fog of war, docs/GAME_DESIGN.md §4.3.10); a place is named
and marked on a lord's map once his men come near it (120 m). Each gives once, except the wells.

| Place | Where | What keeps it | What it gives |
|---|---|---|---|
| **Bear's cave** | hills and woods | a bear, two in the wilder country | 90 to 150 gold |
| **Broken boat** | a shore | four to seven wights, up out of the water | 130 to 210 gold |
| **Crumbling mill** | a river bank | ghosts and wights | a book: every squad there gains a rank |
| **Buried hoard** | anywhere | nobody, or a few of the dead | 40 to 80 gold |
| **Soldier's cache** | by an old road | nobody, or a few of the dead | 30 to 60 gold; every squad there is made ready again |
| **Well of life** | plains and woods | nobody | heals every man and brings lost men back; then dry for twelve days. Not spent on men who are whole |

- **Keepers stir** when the living come within 60 m, hunt within about 90 m, and go back when nobody is left to hunt.
  Those put down stay down.
- **Taking it**: with the keepers gone, stand men on the spot for a few seconds. There is no button to miss. A computer
  lord's men take what they come on by the same rule.

### The ruins

The 34 ruins of the land are the big risk for the big reward, and are fought for like the rest (built 2026-12-29; before, a hero's
search was a throw of dice in a line of news).

- **Nobody appears out of nothing** (2026-12-30; before, the bands came up beside the army one after another). The guards are at their
  posts from 330 m off, well before a man can see them: twelve posts on wall tops and columns, twelve about the stones, sixteen on the
  floor within (`kOuter`, `kInner`, `engine/sim/src/conquest_ruins.cpp`). They leave again, untroubled, when every army is 420 m off.
- **They stir** when men halt within 40 m or anybody passes within 26 m; those within wait for 21 m. Those on the walls leap down.
- **The tomb** (`Order::Kind::OpenTomb`): with the guard down, one man walks to the door; it opens in three seconds, and the ruin's
  master and those with him rush out at 9 m/s, the great ones throwing aside whoever is in the way (`World::rush`).
- **What is in it** is worse the further the ruin lies from every old capital:

| In the ruin | About it, on its walls and within | In its tomb |
|---|---|---|
| the bones of its old garrison | 4 skeletons | 2 skeletons |
| a band of brigands | 5 light infantry | 2 berserkers |
| a giant | 7 skeletons | 1 giant |
| the restless dead | 7 skeletons | 4 wights and 4 ghosts |
| great spiders | 3 spiders | 4 spiders |
| minotaurs | 8 skeletons; 3 wights and 4 ghosts | 3 minotaurs |
| demons | 9 skeletons; 5 wights | 1 demon and 4 ghosts |
| the devils of the deep vault | 4 wights and 7 skeletons; 2 minotaurs and 4 ghosts | 2 devils and a demon |

- **A hero claims it**: with all of it down, a hero within 30 m, and nobody else's men there, has the treasure in four seconds. Men without
  a hero can clear a ruin, and another lord's hero can walk in after them.
- **The light and the allies**: with the master dead, shafts of light come down on the ruin (`Renderer::drawBeams`). The hero has gold
  (120 to 350) and, if the stack has room, a band "of the Light" that comes down in beams of its own (`World::descend`): heavy infantry,
  wizards or unicorns, by the guard. An artifact besides four times in ten, and always where there was no room for allies.
- **The map** names what keeps a ruin once a lord's men have come within 120 m, and says when one lies cleared and unclaimed.
- **How they look** (2026-12-30): one model, but no two of one stone: each has its own colour and its own share of moss. The
  weathering is drawn on it (`oldStone`, `game/render/shaders.h`): deep joints, grain, cracks, rain's dark runs, lichen. About it the
  ground is bare and strewn with fallen stone and old bones (`Renderer::layRubble`, `placeDead`). All of that is looks only: men
  walk over the fallen stones, so these stay low; what blocks a man is the ruin itself, as before.
- **Computer lords** go with the hero's whole stack, or from a town with all but its weakest army, and only where they weigh one and a half
  times all that is left in it.
- A save from before (layout 14 and older) keeps the dice; one of layouts 15 and 16 has its ruins turned to these.

## 4. Chance encounters

An army in open country (150 m or more from any town) may be met on its way.

- **By day** seldom: a bear, or brigands.
- **By night** about three times as often (one roll in 20 against one in 56, every ten seconds): skeletons, wights, ghosts, a bear.
  (One in 14 until 2027-01-01; the owner asked for easier nights.)
- **Corrupted beasts**, in place of the rest and never on top of them: one meeting in five by night, one in ten by day and then only
  in woods and hills. Spiders in the woods, wolves elsewhere, up to four spiders or three wolves; in the hills one time in four a giant or a minotaur, alone,
  and only where a band is strong enough for it. They know no fear, and give up after a day.
- **By water or marsh**, wights at any hour, and by day oftener than elsewhere (one in 34). Dusk is as bad.
- **Sized to be won** by a band that is paying attention: reckoned from the men it has there, a quarter of their
  weight by day, a third by night. They come from 50 to 75 m off, and you are told, so there is time to turn and face them.
- Never while anyone else is within 160 m, and for a day and a half after one a lord meets no other.
- The dead of the night sink back at dawn. A bear goes home when it has lost you.
- They carry nothing. A bear is a bear.

## 5. In the code

- `Conquest::Setup::landless`, `::wild`: both on for every new war from the menu, off for the older tests and saves.
- `engine/sim/src/conquest_wild.cpp`: the places (`Place`), their keepers, the encounters, the hunting.
- `Stack::wild`: the stack is one of these (never a garrison, never quits a field, never raises a banner).
- Deterministic like the rest: the seeded generator and integers only, saved (layout 13, the ruins 15, their posts and tombs 17) and in the checksum.
- Drawn by the page: the props at each place its side has found, the creatures as soldiers are.
- Models: `tools/models/creatures/`, `tools/models/soldiers/{bear3d,ghost3d}.py`, `tools/models/props/`. Tests: `tests/test_conquest_wild.cpp`.
