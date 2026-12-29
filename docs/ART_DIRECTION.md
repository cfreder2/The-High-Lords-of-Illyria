# Art direction

**A painted medieval world, lit like a real one, where every man can be found and every death is felt.**
Late-1990s tactics games (*Myth*) as you remember them, not as they were.

![Soldiers in shade, an autumn wood, fire at night, fresh snow](images/art-direction.jpg)

## Five rules

1. **The world is rich and deep; the soldiers are the clearest thing in it.** Land is earthy and dark in the shade.
   A side's colour is the purest colour on screen, on cloth and shield only.
2. **One light for everything.** Sun, sky and fire fall on men, trees, stone and grass alike. Nothing glows that is not
   fire, magic or a selected man. Nothing is painted with its own light and shadow baked in.
3. **Shape first, then colour, then detail.** A unit is known by its outline at 60 m, its side at 200 m, its rivets at 5 m.
4. **Painterly, not cartoon and not photo.** Real proportions, worn materials, broad patches of colour with fine detail
   inside them. No outlines drawn in ink, no flat fills, no photographs.
5. **Brutal, and physical.** Bodies come apart, blood stays, arrows stick, ground burns black. Weight and mess, never
   slapstick. The undead do not bleed: they show bone.

## Colour

| Use | Colours |
|---|---|
| **Land** | grass `#577838`, dry grass `#8C804D`, earth `#664D33`, rock `#807A73`, river `#26598C`, deep water `#0D2E59` |
| **Sides** | white `#F2F2EB`, gold `#EBBF26`, red `#CC261F`, orange `#EB7A1F`, green `#29993D`, brown `#99663D`, blue `#335CD1`, black `#1A1A1A` |
| **Fire** | dark red at the edge, orange body, yellow then pale core, blending with no hard bands; smoke brown-black to grey |
| **Blood** | dark and wet, `#4D0303` to `#260202`; never bright red, which belongs to a side (raw and burnt flesh too) |
| **Menus** | near-black, cream text `#EFE8D6`, orange headings `#DB8A35`, gold for what matters `#E8C25A`; stone and iron frames, bold serif |

Roofs are weathered clay and slate with only a cast of their lord's colour; his flags say whose the town is.

Any new side colour must stand apart from the others and from the land (the game checks this in `palette.h`).

## Light

Warm light, blue shade, haze with distance. The sun is always low enough to throw a shadow you can read a shape by.
Six skies, each with one idea: **clear noon** (blue shade), **golden evening** (long shadows), **misty dawn** (mist in the
hollows), **storm** (slate, wet ground), **snowfall** (bright grey), **moonlit night** (silver, and fire is the light).
At night a side's colour must still read.

## Making a model

| | Target |
|---|---|
| Proportions | realistic; hands, weapons and helms may be up to a tenth oversize so they read from above |
| Triangles, near / middle / far | person or beast about 7,000–10,000 / 2,400–3,600 / 700–1,300; mounted about 16,000–17,000 / 5,500 / 1,600 |
| Side's colour | about a third of the figure, painted pure blue `#0050FF` in the source; no other blue on him |
| Materials | steel, mail, leather, wool, wood and bone each tell apart by shine; worn and dirtied, never new |
| Trees | shaped by clumps of leaves, bark visible, nothing perfectly round; about 400–900 triangles |
| Motion | weight in the hips, feet that do not slide, a blow that lands when it looks as if it lands |

**Words to start an image or model prompt with:** *fantasy medieval, painterly realistic, real proportions, worn steel and
wool, muted earth tones, one pure blue #0050FF team colour on tabard and shield, even neutral light, no baked shadows,
plain background.*

## Is it right? Look at it in the game

- At 5, 25, 60 and 200 m, beside heavy infantry and a pine.
- At clear noon, golden evening and moonlit night.
- Can you tell the side and the unit in one second at 60 m? If not, fix the outline before the texture.
- Does it look lit by the same sun as the grass it stands on?
- Is anything brighter than fire, or purer in colour than a banner? Then tone it down.

## No two alike

Every man has his own size, lean, sway, swing of the arm, set of the head and turn of the foot, begins his stride at his own moment, and has his own skin, hair and leather, all from his number and laid over his kind's one set of clips and one picture. Small differences, never a caricature: a squad should look like men who drill together.

Hair is black, brown, auburn, ginger, fair, grey or white, the beard with it. Archers, who go bareheaded, wear it full, cropped or to the shoulder, or under a felt cap or a linen coif; under helmets and hoods some are bearded. (`tools/models/soldiers/hair3d.py`, `kSoldierVs`.)

Men at their ease are soldiers waiting, not statues: heads up, weight on one leg, hands on belt or bow or shield rim, looking about, now and then a stretch or a word to the next man, each in his own time. With a foe near they stand on guard. (`tools/models/soldiers/stands.py`, `stand3d.py`, `skinned::standing`.) A finished model goes through `export3d.py`, `stand3d.py`, `hair3d.py`, `grip3d.py`, `clear3d.py`, `arms3d.py` (no arm wrung, no hand off its haft), then `lods3d.py` (the lower levels of detail); an archer last through `knife3d.py`, which gives him his knife and the clip he fights with it in; a wight through `wighthair3d.py`; the wizard through `wizard3d.py`, which makes his hat and beard at every level.

## Not there yet

Walls and ruins are blurry close up. Nothing darkens where things touch the ground. The Mac app does not smooth edges by default.
Smoke cuts off hard where it meets the ground.
