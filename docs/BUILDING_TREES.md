# Town buildings: a skill tree each

*Built 2027-01-02 (`town_trees.cpp`, `conquest_trees.cpp`, `hud_tree.cpp`, `townTrims`). It takes the place of
"Four buildings that train" in [TOWN_DESIGN.md](TOWN_DESIGN.md); the rest of that plan stands.*

The owner: "when you click on a building in a town, you have no idea what that building is for"; "it should be the decision";
"a real skill tree per building"; "each building is just an opportunity to unlock a skill tree".

## The rules

1. **Every building asks one question.** Its tree forks, and taking one branch closes the others.
2. **Each branch has two steps.** The first changes what the building does; the second makes it the best of its kind.
3. **A plain house** pays its gold and can become any one of the five workshops below. It then stops paying.
4. **Size sets the limit.**

| | Keep | Houses that may become workshops | Second steps |
|---|---|---|---|
| Village | yes | 1 | no |
| Walled town | yes | 3 | yes |
| Capital | yes | 5 | yes |

5. **Soldiers do the work**, as they raise a banner: pick men, click the step; more men are quicker.
6. **Changing your mind** gives back half the gold, and the building goes back to its fork.
7. **Whoever takes the town takes what was built,** unless it was pulled down first.

## The trees

The prices are for a land where a village pays about 10 gold a day, a walled town about 25, and a squad costs 15 to 26.

### The Keep (the middle building, with the flag; every town has one)

| Branch | First step | Second step |
|---|---|---|
| **Stronghold** | 60: gate and walls half as strong again; six men who guard it for no pay and never leave | 120: six archers on the walls with them |
| **Market town** | five days of the town's gold (a village 50, a walled town 125, a capital 250): half as much gold again | ten days of it: twice the gold |
| **Hall of Lords** (you may have only one; "seat" already means the town whose loss ends a realm) | 80: heroes offer themselves twice as often, and the town lights twice as much land | 150: your fallen hero comes back here after three days, once |

### The workshops

| Building | Branch | First step | Second step |
|---|---|---|---|
| **Barracks** (every town has one; light infantry) | Muster | 40: squads in half the time | 80: two squads at once |
| | Veterans | 50: squads start as regulars | 100: squads start as veterans |
| **Archery range** (50; archers) | Fire | 60: every squad has fire arrows | 100: twice as many |
| | Longbow | 60: they shoot a fifth further | 100: they draw a quarter faster |
| **Stables** (60; light cavalry) | Raiders | 50: every rider has a Molotov | 90: two each |
| | Lancers | 80: heavy cavalry | 120: armoured horses, which a pike kills half as often |
| **Smithy** (70; heavy infantry) | Plate | 60: arrows hurt them a quarter less | 110: blows too |
| | Pikes | 50: pikemen | 90: they turn to face a charge twice as fast |
| **Workshop** (40; all work in the town takes half the time) | Engines | 90: catapults | 140: they load a third faster |
| | Powder | 80: grenadiers | 120: twice the charges |

## How it looks

- Click a building and its tree stands over it as **pictures**: the fork, what you have, what is closed. The price is on each
  picture. The name and one short line show under the pointer.
- **The building changes.** Targets and racks outside a range, stall doors and a hay rack at the stables, smoke and a forge at a smithy, stalls round a
  market keep, timber galleries on a stronghold's keep, long banners at the Hall. An enemy can read your town by looking at it.

