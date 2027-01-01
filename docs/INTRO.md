# Illyria: Intro Script, Storyboard and Image Prompts

Status: **animated, 2026-12-31** (see *As built*, below; in the game; Maren's voice recorded 2027-01-01). Third draft of the words, and a new ending. The words are now in Maren's voice (`docs/STORY.md`) and the pictures in the game's own look (`docs/ART_DIRECTION.md`).


## As built (fifth pass, 2027-01-01)

`tools/intro/film.py` makes the pictures and `tools/intro/sound.py` the sound, from the layers in `docs/images/intro/` (prompts: `docs/INTRO_PROMPTS.md`). Run the sound first. 2 minutes 12 seconds, 1920 by 1080. **Where it differs from the sections below, this is what holds; they are kept as the history.**

**The words now:**

> Illyria was once a prosperous land, where eight peoples lived together in harmony. However, greed entered their hearts, and they began to take from one another. A king rose to unite them, but in doing so, he lost his only son, Eric. He begged the gods of the lake to give him back. They answered. What rose from the water was no longer his son. It was the Dark Lich. Eric saw the world for what it was, and vowed to finish his father's quest. He sent the darkness into the towns, and into the souls of men. All it touched became still. Greed released its hold on men's hearts. Now the darkness is crossing the great sea. But all hope is not lost. Eight great nations have sent their mightiest heroes to stop it. Each has sworn to reclaim Illyria, under their own banner.

**What the ending says.** Greed ruined the land; the darkness took greed out of men, and left them still. Eight nations come to end it, each under its own banner: that is Conquest, the Darkness in the towns, and seven other lords. (The owner took out "So did love" and "And so greed returns to Illyria", with their pictures, 2027-01-01.)

**The look:** the menu's. A blood-red sky, black shapes against it, ash and bone between. Gold belongs to the opening only. Cold blue is for the eyes of the dead and nothing else.

| Time | Scene | |
|---|---|---|
| 0:00 | The map | eight banners, eight peoples, each banner with its own sigil (the game's: `ui_banner.cpp`) |
| 0:10 | The valley | the sky turns to blood as greed comes in |
| 0:16 | Greed | two women and a loaf, each on a layer of her own: they haul at it, it tears, and they stagger apart with half each; a soldier has an old man by the hood and shakes him, and at each shake coins burst from the purse he clutches in his lap and skip in the mud, while others scrabble for them (the owner wanted this in place of a close view of the purse); two men meet before their armies, the one with his sword up, strike, break, and strike again. Each comes in on a blow, and the last goes to black |
| 0:24 | The frozen lake | the ink takes the king; the girl's lamp goes out |
| 0:48 | The Dark Lich | |
| 1:08 | Into the towns | the darkness swallows the village, and cold blue eyes open in it |
| 1:19 | The black sun | its banner comes up out of the dark; the town is seen behind it; the guards' eyes light |
| 1:27 | The souls of men | one guard, close. His breath and his heart stop, frost goes over him, and his eyes turn cold blue. He is cut out: his street lies far behind him, with fog and snow between |
| 1:35 | Stillness | the road of 0:16 again: the cold takes it, and from the middle outward every man is on his feet, wanting nothing, his eyes lit |
| 1:40 | Over the sea | the island is ink, and spreading |
| 1:46 | The fleet | one painting: eight weathered ships under the red sky, a lamp at each prow |
| 1:57 | Eight banners | from left to right each sail takes its nation's colour and sigil, and they sail on |
| 2:03 | Title | bone white, as on the menu; the lamps go up and are the sun, over the menu's own battlefield |

**In the game** (`game/native/film.h`, `hud_film.cpp`): it plays by itself the first time the game is opened on a device, before the menu; any key or button skips it; **The Story** on the menu shows it again. The Mac plays it with the system's own player and the browser with its own, both from `game/web/film/intro.mp4`. A browser that allows no sound before a press shows the title and *Press any key to begin*. Linux and Windows have no player yet: there the game opens on its menu, without that row. After a new cut: `python3 tools/intro/film.py --game FILM.mp4`, and raise `Hud::kFilmCut` if everyone should be shown it again.

**Maren's voice** goes in by itself: save her lines as `docs/images/intro/voice/01.wav` to `19.wav`, one for each caption, in the order of `WORDS` in `film.py`, and run both tools again.

---

## I. The script

Illyria was once a prosperous land, where eight peoples lived together in harmony.

However, greed entered their hearts, and they began to take from one another.

A king came to unite them, but in doing so, he lost his only son, Eric. The king asked the gods of the lake to keep him safe.

They answered.

Eric stood up, and he was the Dark Lich. He saw the greed, and the killing, and was sorry for us. He said he would heal the land.

A darkness came up off the water. Where it touched, men were gone, and their pain, and their greed, and their grief.

The soup was still warm.

Now it is crossing the great sea. The eight nations that settled this land have sent their heroes, to stop it.

---

## II. Direction

**The idea.** The living world is *painted*. The darkness is *ink*. There is no ink anywhere until Plate 3, where it is only the water in the hole. From then on it eats the paintings. By the end all it has not reached is eight small lights.

* **Format:** Six slowly moving stills and a title card, 89 seconds, about 25 of them silent. Leave the silences alone: they do the work.
* **The look:** Painterly and realistic, as the game is. Real proportions, worn wool and steel, low sun, warm light and blue shade. **No ink outlines** on anything living. Every plate is painted on the same old parchment, and its bare edge shows.
* **The light:** One small oil lamp is the warmest thing in the film. It is in Plate 3, it goes out in Plate 4, and there are eight of them in Plate 6. Fire and lamps glow. Nothing else does, except the thing under the ice.
* **The voice:** Maren. An old woman, close to the microphone, flat and unhurried, talking to one person across a small light. She does not perform. She does not pause for effect; she pauses because she is remembering. No trailer cadence, no music under her.
* **Two lines to get right:** *"And was sorry for us"* is meant kindly. *"The soup was still warm"* is said like any other sentence. If either sounds clever, record it again.
* **Her secret:** the child with the lamp in Plate 3 is Maren. The film never says so. The one trace is a breath before *"They answered."*
* **Captions:** Word for word what she says. Cream `#EFE8D6` serif on a soft dark gradient, fading in and out.

### Colours

| Use | Colour |
|---|---|
| Grass, dry grass, earth, rock | `#577838`, `#8C804D`, `#664D33`, `#807A73` |
| River, deep water | `#26598C`, `#0D2E59` |
| The eight peoples | white `#F2F2EB`, gold `#EBBF26`, red `#CC261F`, orange `#EB7A1F`, green `#29993D`, tan `#99663D`, blue `#335CD1`, black `#1A1A1A` |
| Lamplight and the title's sun | `#E8C25A` |
| The darkness | ink, `#0B0B0D`, wet at its edge |
| Under the ice, the only cold glow | pale grey-green, `#DBFFF5`, as in the eyes of the dead |

---

## III. Storyboard

### 1. The Banner (0:00 – 0:10)
* **Picture:** A painted map of Illyria: a tall green island in a wide sea, white mountains down its eastern side, rivers meeting in a round lake at its middle with one small isle in it. Eight banners in the eight colours stand about the land. One plain gold banner stands by the lake. Slow push in toward the lake.
* **Sound:** Wind over grass. One low note on a wooden flute.
* **Voice:**
  > *Illyria was once a prosperous land, where eight peoples lived together in harmony.*

### 2. Too Much to Lose (0:10 – 0:23)
* **Picture:** Golden evening on the left: terraced fields, timber houses, miners bringing ore up out of a hill. Pan right, and the sun has gone behind cloud. A line of boundary stones runs over a ridge, with fresh earth beside one that has been moved. Soldiers in red on one side of it, blue on the other, not yet fighting.
* **Sound:** Hammers, sheep, a crowd at a market. They thin out as the picture moves. Then one spear butt set down on stone.
* **Voice:**
  > *However, greed entered their hearts, and they began to take from one another.*

### 3. The Frozen Lake (0:23 – 0:37)
* **Picture:** Hard winter, dusk. The king kneels by a hole sawn in the ice, a saw lying beside him. By him is a small bundle wrapped in white linen. Behind, a girl of nine holds up an oil lamp so that he can see. On the isle behind her stands the Abbey, one window lit. The water in the hole is perfectly black: the first ink in the film. Slow tilt down into it.
* **Sound:** Wind over ice. Under it, low and far down, a creak.
* **Voice:**
  > *A king came to unite them, but in doing so, he lost his only son, Eric. The king asked the gods of the lake to keep him safe.*

### 4. The Dark Lich (0:37 – 0:55)
* **Picture:** Night. The hole is wide, and a faint cold light comes up out of it. A small boy in a soaked cloak stands on the ice with his back to us, looking at the towns burning along the shore. The linen lies open and empty at his feet. The lamp is on its side on the ice. The painted sky begins to run with ink, downward, and when the ink reaches the lamp, the lamp is out.
* **Sound:** The wind stops. Two seconds of nothing. A breath. *"They answered."* Then air drawn inward, softly, as a fire sounds when it is starved.
* **Voice:**
  > *They answered.*
  >
  > *Eric stood up, and he was the Dark Lich. He saw the greed, and the killing, and was sorry for us. He said he would heal the land.*

### 5. The Vanishing (0:55 – 1:11)
* **Picture:** A village street in the grey before morning. A smithy, its coals just dead. A table out of doors, chairs pushed back, bowls on it, and steam still rising from one. A gate standing open. A helmet and a red shield set down neatly against a blue one. Nobody. Ink comes up slowly from the bottom of the frame and stops short of the bowl.
* **Sound:** One bell, once, as if under water. A dog barks, far off, and is not answered. Then nothing.
* **Voice:**
  > *A darkness came up off the water. Where it touched, men were gone, and their pain, and their greed, and their grief.*
  >
  > *The soup was still warm.*

### 6. The Call to Arms (1:11 – 1:24)
* **Picture:** The map from Plate 1, from farther off. The island is ink from shore to shore, the banners gone, and the ink is running out over the painted sea. From the edges of the parchment come eight small ships, each with a sail in one of the eight colours and a lamp at its prow. Slow pull back. The ink stops moving first. The ships do not.
* **Sound:** A low drum, slow. Ship's timber. Oars.
* **Voice:**
  > *Now it is crossing the great sea. The eight nations that settled this land have sent their heroes, to stop it.*

### 7. Title (1:24 – 1:29)
* **Picture:** Black. Eight small lights, the ships' lamps, draw together into a circle. Each becomes a ray, and they make a plain gold sun. Under it: **THE HIGH LORDS OF ILLYRIA**, in the menu's serif and its orange, `#DB8A35`.
* **Sound:** One chime, left to ring out. It ends on the menu, with no cut.

---

## IV. Image prompts

Put the **style anchor** at the end of every prompt. Make all six in one session, at 16:9. Give the generator `docs/images/continent-map.png` as a reference for Plates 1 and 6, and `docs/images/art-direction.jpg` for the rest. Make Plate 6 by painting over the finished Plate 1, so that the map is truly the same one.

> **Style anchor**
> `painterly realistic medieval fantasy painting on old parchment, real human proportions, worn wool, linen and steel, muted earth tones, low sun, warm light and blue shade, broad patches of colour with fine detail inside them, visible brushwork and paper grain, bare parchment at the ragged edges, no ink outlines, quiet lower fifth of the frame, 16:9 cinematic composition`

> **Negative prompt**
> `text, letters, labels, watermark, ornate frame, woodcut, ink outlines, cross-hatching, cartoon, anime, photograph, glossy, neon, plastic 3D render, gore, crowds in battle`

### Plate 1: The Banner
> A painted map seen from above: one tall green island standing upright in the middle of a wide deep-blue sea, open water to the left and right. Snow-white mountains run down its whole eastern side and stand in its north, rivers cross it and meet in a round lake at its centre, and a small wooded isle with a tiny stone abbey lies in the lake. Eight small cloth banners are planted about the land, one each in white, gold, red, orange, green, tan, blue and black. One plain gold banner, a little taller, stands beside the lake. Golden evening light across the whole map, peaceful, no lettering.

### Plate 2: Too Much to Lose
> A wide valley that changes from left to right. Left: golden evening, terraced wheat fields, timber houses, miners carrying ore out of a hillside, sheep on a slope. Right: the same light gone behind cloud, slate-grey and cold, a line of old boundary stones running over a ridge, fresh dug earth beside one stone that has been moved, a few soldiers with red cloth and red shields on one side of it and a few with blue cloth and blue shields on the other, standing still and watching each other. The red and the blue are the purest colours in the picture.

### Plate 3: The Frozen Lake
> Hard winter at dusk on a wide frozen lake. A bearded king in a heavy dark fur cloak kneels beside a rough hole sawn through thick ice, a long iron saw lying beside him. Next to him on the ice rests a small bundle wrapped in plain white linen. Behind him a girl of nine in a servant's grey dress and shawl holds up a small oil lamp to light his work. Far behind her, a stone abbey on a low isle with one lit window. Lead-grey sky, blowing snow. The lamp is the only warm light. The water in the hole is pure flat black, like spilled ink. Still, bare, sorrowful.

### Plate 4: The Dark Lich
> Night on the same frozen lake. The hole in the ice is wide, and a faint pale grey-green light rises out of it like breath. A small boy of seven in a soaked heavy cloak stands on the ice at its edge, seen from behind, looking toward timber towns burning on the far shore. White linen lies open and empty at his feet. A small oil lamp lies on its side on the ice, its flame almost gone. From the top of the picture, wet black ink runs down over the painted night sky and stains it. Quiet, lonely, gentle rather than monstrous.

### Plate 5: The Vanishing
> An empty village street in the grey light before morning, timber houses with weathered clay roofs. A smithy with dead coals. A wooden table out of doors with chairs pushed back and wooden bowls of soup, a thin thread of steam rising from one bowl. A red shield and a blue shield set down neatly side by side against a wall with a helmet at their feet. An open gate beyond, leading to misty fields. No people, no bodies, no damage. Along the bottom of the picture wet black ink soaks slowly upward into the painted street.

### Plate 6: The Call to Arms
> The same painted map of the tall island, seen from farther away with much more sea around it. The whole island is covered by wet black ink from shore to shore, its mountains only just showing beneath, and the ink runs outward in long wet fingers over the painted blue sea. From the far edges of the parchment eight tiny wooden ships sail inward toward it, their sails white, gold, red, orange, green, tan, blue and black, each with one speck of warm golden lamplight at its prow. Vast, quiet, no lettering.

---

## V. Production notes

* **Movement:** a slow zoom from 1.00 to 1.08, or the pan or tilt named above. One movement a plate.
* **The ink is separate.** Paint Plates 4, 5 and 6 **without** it as well, and film real ink spreading in wet paper, or make it as a transparent layer. It should move; the paintings should only be moved across.
* **The lamp and the soup** are the two other things that move: a flicker, and a thread of steam.
* **The title** is drawn, not generated: the sun has eight straight rays. It is the banner of the light (`docs/STORY.md`, part XI). The Dark Lich's mark is the same sun with its rays bent inward.
* **Skippable** at any key, and shown by itself only the first time.
