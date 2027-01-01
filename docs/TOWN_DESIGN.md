# Towns: gold, soldiers and buildings (design plan)

*Plan only, 2026-12-31. Nothing here is in the game yet. The simulation numbers come from a private copy of the game's own war simulator.*

## What is wrong today

- **You can't tell what a town is doing.** Training repeats for ever until you stop it, and nothing says so. Nothing on the field shows what is coming or when.
- **Buildings mean nothing.** They are scenery. A town pays a number that no one can see a reason for.
- **Only light infantry.** Every village trains that and nothing else, so there are no tactics to plan.
- **Time makes no sense.** The "Day" counter turns over every 2 minutes, but the sun takes 8 minutes to go round: four "days" pass in one sunrise to sunrise.
- **You start out losing money.** The men you land with cost about 20 gold a day; your first village pays about 10.
- **The "infinite stream" is real, but it is not cheating.** Computer lords pay the same prices. They train from the first day without a pause, and by half an hour in, the strongest has raised 17 to 20 squads.

## The plan

### 1. Every building pays

- A village house pays **2 gold a day**; a building inside walls pays **4**. A village of six pays 12, a walled town of seven 28, a capital of fourteen 56. That is about what they pay now, but you can count it by looking.
- **Pillage:** send men into a building. They empty it for **5 days of its pay** (10 or 20 gold), and it burns. It pays nothing until it is rebuilt.
- So keep a town you can hold for more than 5 days, and strip one you can't. A village stripped bare gives 60 gold, a walled town about 140.
- **Raze a town:** soldiers can pull down everything, the training buildings too, so that an enemy gets nothing.

### 2. Four buildings that train

| Building | Gives you | Gold |
|---|---|---|
| Barracks | Light infantry | every town has one |
| Archery range | Archers | 50 |
| Stables | Light cavalry | 60 |
| Armoury | The heavy version: heavy infantry, and heavy cavalry if there are stables | 70 |

- **You convert a house, you don't build a new one.** The house stops paying gold, so every stable is a real choice, and a big town has more houses to give up.
- **You can switch it back,** for time and half the gold. You can adapt, but not flip a whole town the moment you spot cavalry.
- **Soldiers do the work**, just like a banner: pick men, click the house, more men work faster.
- **A village can convert one house, a walled town three.** A walled town starts with one already converted, chosen by its land. **A capital** also keeps its realm's own troops.
- An enemy who takes the town gets the buildings, unless you pull them down first.

### 3. Training you can see, without bars or words

- Click a barracks and pictures of the soldiers it can train stand over it. **One click trains one squad.** Click the flag beside it to keep training that kind until you click again.
- **The banner over the building** carries the emblem: a sword, a bow, a horse, a heavy helm. It climbs the pole as the drill goes on. At the top, the squad is ready.
- **Recruits drill in the square in grey.** They arrive a few at a time. When the banner reaches the top they put on your colours and are yours to command.
- **Recruits can't fight or be ordered.** If the enemy gets in, they are cut down and your gold is gone.

### 4. Time you can feel

- **One day becomes one sun**, 8 minutes. Pay comes four times a day: dawn, noon, dusk and midnight. Prices and speeds stay as they are; only the names change. Light infantry take half a day, archers and heavy infantry a full day.
- **A small sun and moon dial** replaces the "Day 2" text.
- Longer shadows, a red dusk, and torches lit in the towns at night. A horn at dusk and a cock-crow at dawn.

### 5. Fairer computer lords

- **The men you land with serve for free**, for every lord. This is what stops your purse draining while you learn.
- **Computer lords build too, and raise a mix**, not just light infantry.
- **Three levels: Easy, Normal and Hard.** Today the Conquest has only Easy and Hard.
  - **Easy:** forgetful lords who drill at half pace.
  - **Normal:** clever lords who rest from drill one day in four. This would be the level a new war starts on.
  - **Hard:** clever lords who never rest.

### 6. A new hero emerges, for a price

As in the original Warlords. The game has this already, but hardly anyone would meet it: you need three towns, the chance is one in twelve every two minutes (about once in 24 minutes), a second hero costs 250 to 300 gold, and the offer is gone after two minutes.

- **They arrive by boat, or in one of your towns.** If you hold a landing or a town on the coast, a ship can come in with the hero and their men on board, as yours did on the first day. Otherwise they walk into one of your towns and wait by the well.
- **You see them, not a box.** They stand in grey with the price over the hero's head. Click to hire: they all put on your colours.
- **They never come alone.** The more they cost, the better the men with them:

| Price (your second hero) | Who comes with the hero |
|---|---|
| 120 gold | six light infantry |
| 180 gold | a full squad: archers, heavy infantry or light cavalry |
| 260 gold | a full squad and rare troops: a wizard, journeymen, berserkers, unicorns or minotaurs |

- **Their men serve for free,** like the band you landed with.
- **They wait a whole day** (8 minutes), then walk on.
- **Sooner:** you need two towns, not three. The first comes within a day of taking your second town; after that, about one every two days.
- **Each hero you already have beyond the first** adds 50 gold to the price.
- **If your last hero is dead, the odds go up,** and keep going up until one comes. One town is enough. The game rolls four times a day (every 2 minutes):

| | Usual odds | With no hero left |
|---|---|---|
| First roll | 1 in 8 | 1 in 4 |
| Second | 1 in 8 | 1 in 2 |
| Third | 1 in 8 | 3 in 4 |
| Fourth | 1 in 8 | certain |

- With no hero left you wait about 4 minutes on average, and never more than 8. You still have to pay, so keep some gold back. If you can't, the odds stay high and another comes. The same goes for computer lords.

## What the simulation says

36 wars between eight computer lords, each 15 of today's days long (half an hour of play). Each column is the average of two to four wars. "The plan" includes converted houses.

| The strongest computer lord | Easy today | Easy, the plan | Normal, the plan | Hard today | Hard, the plan |
|---|---|---|---|---|---|
| Squads raised by day 10 | 8 | 4 | 5 | 8 to 9 | 5 to 6 |
| Squads raised by day 15 | 17 | 8 | 11 | 19 to 20 | 12 to 13 |
| Men on day 15 | 144 | 92 | 99 | 168 | 139 |
| **All lords:** light infantry, of the trained squads still standing | 93% | 67% | 52% | 93% | 53% |
| **All lords:** gold left on day 15 | 87 | 147 | 130 | 80 | 106 |

- **The stream halves on Easy** and drops by a third on Hard.
- **Converting houses costs little:** with or without the lost pay, the lords raise about the same number of squads.
- **Buildings alone do not fix the sameness.** Computer lords built the ranges and armouries, then went on training light infantry. They must be told to raise a mix.
- **The free landing band matters.** With buildings but without it, the average lord was poorer than today (58 gold against 87 on Easy).
- **For you,** a simple sum of one realm's purse, taking a new town every 5 days: about 20 squads raised in 30 days today, 17 of them light infantry; about 22 under the plan, 9 of them light.

**Not tested:** the new hero prices and timing, pillage, razing, killing recruits, and switching a house back, and soldiers doing the work (the simulator charged the gold and waited 2 days). Computer lords only fought each other; no person has played these rules. Wars were stopped at day 15, so how a whole war ends is not known.

## Order of work

1. One day is one sun, and the dial.
2. Buildings pay; converting houses; the free landing band; computer lords that build; Easy, Normal and Hard.
3. Pictures over the barracks, the climbing banner, the grey recruits.
4. Pillage and razing.
5. Heroes who come by boat or walk into a town, with their men.
6. Play it, then tune.

## Questions for you

1. Should a village be able to convert one house, or as many as you like?
2. When a town is taken, do grey recruits die, or can they be captured and join the enemy?
3. Pikemen, warriors, wolf riders and grenadiers: keep them only in their own realms' capitals, as here, or let some towns train them too?
