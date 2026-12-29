# Voice lines: the recording script

Generated from `game/web/voice/lines.json` by `python3 tools/voice/script.py`; do not edit by hand.
Every line the soldiers can say, by voice and situation, with its file name and how to deliver it.
A printable tick-list of the same files is in [VOICE_CHECKLIST.md](VOICE_CHECKLIST.md).

## Recording guide

**Setup.** A quiet, soft room (a wardrobe full of clothes beats a bare kitchen). A pop filter, the
mouth about 30 cm from the microphone, a little off-axis. Record **mono, 48 kHz, 24-bit WAV**.
Set the gain so the loudest shouts peak around **-6 dBFS** and never clip; quiet lines will be
brought up later, so do not move closer for them.

**Takes.** Record **2-3 takes** of every line, with about **0.5 s of silence** before and after
each. Keep the best take; mark it by naming the file without a take suffix (or with `_a`, `_b`,
`_c` for the takes: the converter keeps `_a` unless you delete it).

**Delivery.** These are barks, not speeches: short, in character, as if heard across a battlefield
(Myth, Warlords). Shout the shouted lines for real, from the chest, standing up. Vary the takes
(pitch, speed, emphasis); the game picks a different line each time, so variety is worth more than
perfection. The **delivery note** on each line says how. The enemy plays the same recordings pitched
lower, so one actor per voice is enough; a different actor for each voice is better.

**Non-verbal voices** (Brute, Undead, Fiend, Beast) have no words: the text in brackets describes
the sound. Growl, moan, hiss, roar; layering two takes, or an animal recording, is fine.

**File names.** Name each take exactly as listed, in a folder per voice, e.g.
`soldier/hold_line_2.wav` (or `soldier/hold_line_2_a.wav` for take a). Lower case, no spaces.

## Putting the recordings in the game

1. Put the WAV files in one folder per voice, e.g. `~/takes/soldier/selected_1.wav`.
2. Run the converter (needs `ffmpeg`):

       tools/voice/convert.sh ~/takes

   It trims the silence, normalises each line to **-16 LUFS** (true peak -1.5 dB), makes it mono
   and writes **MP3** (48 kHz, ~96 kbps, plays on iPhones) to `game/web/voice/<voice>/<name>.mp3`,
   then updates `game/web/voice/available.json` and the checklist.
3. Rebuild (or just reload the page in a dev build). Every recorded line replaces its placeholder
   (the browser reading the text aloud); lines not yet recorded keep the placeholder, so you can
   record a few at a time. The placeholder can be switched off in the ⚙ settings.

## Counts

| Voice | Used by | Situations | Lines |
|---|---|---:|---:|
| Soldier (`soldier`) | Light Infantry, Heavy Infantry, Pikemen, Warriors | 37 | 123 |
| Archer (`archer`) | Archers | 37 | 122 |
| Dwarf (`dwarf`) | Dwarves, Dwarf Grenadiers | 39 | 128 |
| Rider (`rider`) | Light Cavalry, Heavy Cavalry, Wolf Riders | 37 | 122 |
| Hero (`hero`) | Heroes | 34 | 113 |
| Wizard (`wizard`) | Wizards, Journeymen | 38 | 125 |
| Berserker (`berserker`) | Berserkers | 37 | 121 |
| Archon (`archon`) | Archons | 37 | 120 |
| Engine crew (`engine`) (else soldier) | Catapult | 17 | 58 |
| Brute (`brute`) | Giants, Minotaurs | 15 | 49 |
| Undead (`undead`) | Undead | 11 | 39 |
| Fiend (`fiend`) | Devils, Demons | 14 | 46 |
| Beast (`beast`) | Spiders, Griffins, Pegasi, Elephants, Unicorns, Dragons | 14 | 46 |
| Herald (`herald`) | (the battle's narrator) | 11 | 33 |
| Light Infantry (`light_infantry`) (else soldier) | Light Infantry | 21 | 71 |
| Heavy Infantry (`heavy_infantry`) (else soldier) | Heavy Infantry | 11 | 34 |
| Pikemen (`pikemen`) (else soldier) | Pikemen | 23 | 78 |
| Warriors (`warrior`) (else soldier) | Warriors | 8 | 24 |
| Light Cavalry (`light_cavalry`) (else rider) | Light Cavalry | 0 | 0 |
| Heavy Cavalry (`heavy_cavalry`) (else rider) | Heavy Cavalry | 0 | 0 |
| Wolf Riders (`wolf_rider`) (else rider) | Wolf Riders | 3 | 10 |
| Journeymen (`journeyman`) (else wizard) | Journeymen | 0 | 0 |
| Giants (`giant`) (else brute) | Giants | 2 | 7 |
| Minotaurs (`minotaur`) (else brute) | Minotaurs | 0 | 0 |
| Devils (`devil`) (else fiend) | Devils | 0 | 0 |
| Demons (`demon`) (else fiend) | Demons | 2 | 7 |
| Spiders (`spider`) (else beast) | Spiders | 0 | 0 |
| Griffins (`griffin`) (else beast) | Griffins | 0 | 0 |
| Pegasi (`pegasus`) (else beast) | Pegasi | 0 | 0 |
| Elephants (`elephant`) (else beast) | Elephants | 0 | 0 |
| Unicorns (`unicorn`) (else beast) | Unicorns | 0 | 0 |
| Dragons (`dragon`) (else beast) | Dragons | 0 | 0 |
| Hyena-folk (`hyena`) (else beast) | Hyena-folk | 0 | 0 |
| **Total** | | | **1476** |

## Situations

| Id | Situation | When | Priority |
|---|---|---|---:|
| `selected` | Selected | The player picks him (or his squad). | 3 |
| `move` | Move ordered | Acknowledging a march order. | 3 |
| `attack` | Attack ordered | Acknowledging an order to attack. | 3 |
| `charge` | Charge | Charging: ordered, or riders breaking into the gallop. | 2 |
| `charge_seen` | Incoming charge | Horse thundering down on them. | 2 |
| `hold_line` | Hold the line! | A veteran's rally call to wavering friends nearby. | 4 |
| `hero_rally` | Hero rallies | A hero's rally call to wavering or broken troops. | 4 |
| `rallied` | Rallied | Turning back to the fight after breaking. | 2 |
| `wavering` | Wavering | Fear creeping in; morale low. | 1 |
| `breaking` | Breaking | Broken: dropping everything and running. | 2 |
| `hero_fell` | Our hero fell | Their own hero cut down near them. | 5 |
| `enemy_hero_fell` | Enemy hero fell | The enemy's hero cut down. | 4 |
| `friend_killed` | Friend killed | A comrade killed beside him. | 1 |
| `kill` | First kill | His first kill of the battle. | 2 |
| `vet_kill` | Veteran's kill | A veteran's kill: a taunt. | 1 |
| `promoted` | Promoted | Rank up (a hero: level up). | 2 |
| `wounded` | Badly wounded | Down to a third of his strength. | 1 |
| `arrow_fire` | Under arrow fire | Arrows falling on them. | 1 |
| `flanked` | Flanked | Struck from the side or behind. | 1 |
| `call_help` | Call for help | His squad is in trouble (outnumbered, flanked, wavering, shot at, its lord down) and calls to its friends. | 4 |
| `answering` | Answering | His squad goes to the help of one that called. | 3 |
| `friendly_fire` | Friendly fire | Hit by his own side's arrows or bombs. | 2 |
| `fuse` | Fire in the hole | A grenadier lights and throws a satchel. | 2 |
| `healing` | Healing | A healer mends a wounded friend. | 1 |
| `engine_loose` | Engine looses | The catapult throws a stone. | 1 |
| `gate_broken` | Gate broken | The gate gives way. | 4 |
| `enemy_sighted` | Enemy sighted | First contact with the enemy. | 3 |
| `victory` | Victory | The battle is won. | 5 |
| `defeat` | Defeat | The battle is lost. | 5 |
| `idle` | Idle chatter | Rare, when nothing has happened for a while. | 0 |
| `high_ground` | High ground | He, or a friend beside him, strikes down at a foe below. | 1 |
| `low_ground` | Low ground | Fighting uphill: struck from above, or striking up a slope. | 1 |
| `in_mud` | In the mud | Struck while in mud or swamp. | 1 |
| `in_water` | In the water | Struck or shot while wading. | 1 |
| `ambushed` | Ambushed | Struck by men he had not seen among the trees. | 2 |
| `disordered` | Out of order | His squad's formation is lost. | 1 |
| `standing_firm` | Standing firm | Braced pikes, a square or a shield wall take the blow and hold. | 1 |
| `shot_blocked` | No clear shot | A bowman holds his shot: friends are in the way. | 1 |
| `pain` | Hurt | Struck and hurt, still standing: a grunt or a cry. | 1 |
| `death` | Death cry | Killed: a scream, or a last grunt as he goes down. | 2 |
| `death_moan` | Shot dead | Killed by an arrow: a short, choking moan. | 2 |
| `cackle` | Grenadier's glee | A grenadier whose satchel has just killed: a manic cackle. | 2 |
| `groan` | Undead groan | The walking dead, idly: a groan, a click of the jaw. | 0 |
| `casualties` | Casualties | A quarter of the player's soldiers have fallen. | 4 |
| `severe_casualties` | Severe casualties | Half of the player's soldiers have fallen. | 4 |
| `total_casualties` | Total casualties | Four fifths of the player's soldiers have fallen. | 5 |
| `wave_incoming` | A wave comes | Horde: the next wave sets out for the hill. | 4 |
| `boss_wave` | A champion comes | Horde: a boss wave, a demon or a dragon at its head. | 5 |
| `wave_cleared` | Wave beaten | Horde: the last of the wave is down or fled; the break begins. | 4 |
| `reinforcements` | Reinforcements | Horde: fresh troops bought in the break reach the hill. | 3 |
| `hill_contested` | The hill is taken | Horde: the enemy stands on the hill and none of ours do; it is lost unless retaken. | 5 |
| `flag_attacked` | Flag under attack | Capture the flag: enemies close on the player's flag. | 5 |
| `flag_lost` | Our flag fell | Capture the flag: an enemy stood on the player's flag with none of ours there. | 5 |
| `enemy_flag_taken` | An enemy flag fell | Capture the flag: another team's flag is taken. | 4 |

Priority 5 is the gravest news (always heard); 0 is idle chatter (heard only when all is quiet).

## Soldier (`soldier`): 123 lines

*Used by:* Light Infantry, Heavy Infantry, Pikemen, Warriors.  
*Casting:* A seasoned foot soldier of thirty or forty: plain-spoken, rough, dependable. Myth's dwarf-less warriors; no accent needed.

### Soldier: Selected (`selected`)

*When:* The player picks him (or his squad).  
*Delivery:* alert, ready; at speaking volume, as if the captain just turned to him

| File | Line | Delivery |
|---|---|---|
| `soldier/selected_1.wav` | Sir? | alert, ready; at speaking volume, as if the captain just turned to him |
| `soldier/selected_2.wav` | Orders? | alert, ready; at speaking volume, as if the captain just turned to him |
| `soldier/selected_3.wav` | Ready. | alert, ready; at speaking volume, as if the captain just turned to him |
| `soldier/selected_4.wav` | Aye, captain? | alert, ready; at speaking volume, as if the captain just turned to him |
| `soldier/selected_5.wav` | Standing by. | alert, ready; at speaking volume, as if the captain just turned to him |

### Soldier: Move ordered (`move`)

*When:* Acknowledging a march order.  
*Delivery:* brisk acknowledgement, already moving; clipped

| File | Line | Delivery |
|---|---|---|
| `soldier/move_1.wav` | Moving. | brisk acknowledgement, already moving; clipped |
| `soldier/move_2.wav` | On our way. | brisk acknowledgement, already moving; clipped |
| `soldier/move_3.wav` | Aye. | brisk acknowledgement, already moving; clipped |
| `soldier/move_4.wav` | As you say. | brisk acknowledgement, already moving; clipped |
| `soldier/move_5.wav` | Marching. | brisk acknowledgement, already moving; clipped |

### Soldier: Attack ordered (`attack`)

*When:* Acknowledging an order to attack.  
*Delivery:* eager, aggressive; raised voice

| File | Line | Delivery |
|---|---|---|
| `soldier/attack_1.wav` | At them! | eager, aggressive; raised voice |
| `soldier/attack_2.wav` | Engaging! | eager, aggressive; raised voice |
| `soldier/attack_3.wav` | For the banner! | eager, aggressive; raised voice |
| `soldier/attack_4.wav` | Cut them down! | eager, aggressive; raised voice |
| `soldier/attack_5.wav` | With me, lads! | eager, aggressive; raised voice |

### Soldier: Charge (`charge`)

*When:* Charging: ordered, or riders breaking into the gallop.  
*Delivery:* shouted over battle, full chest, rising

| File | Line | Delivery |
|---|---|---|
| `soldier/charge_1.wav` | Charge! | shouted over battle, full chest, rising |
| `soldier/charge_2.wav` | Into them! | shouted over battle, full chest, rising |
| `soldier/charge_3.wav` | Forward, all! | shouted over battle, full chest, rising |

### Soldier: Incoming charge (`charge_seen`)

*When:* Horse thundering down on them.  
*Delivery:* urgent warning shout, alarmed

| File | Line | Delivery |
|---|---|---|
| `soldier/charge_seen_1.wav` | Horse! Brace! | urgent warning shout, alarmed |
| `soldier/charge_seen_2.wav` | Cavalry! | urgent warning shout, alarmed |
| `soldier/charge_seen_3.wav` | Set your feet! | urgent warning shout, alarmed |

### Soldier: Hold the line! (`hold_line`)

*When:* A veteran's rally call to wavering friends nearby.  
*Delivery:* commanding bellow over battle, steady and fierce

| File | Line | Delivery |
|---|---|---|
| `soldier/hold_line_1.wav` | Hold the line! | commanding bellow over battle, steady and fierce |
| `soldier/hold_line_2.wav` | Stand fast! | commanding bellow over battle, steady and fierce |
| `soldier/hold_line_3.wav` | Shields up, hold! | commanding bellow over battle, steady and fierce |
| `soldier/hold_line_4.wav` | Nobody runs! | commanding bellow over battle, steady and fierce |

### Soldier: Rallied (`rallied`)

*When:* Turning back to the fight after breaking.  
*Delivery:* catching breath, regaining nerve; gruff, half ashamed

| File | Line | Delivery |
|---|---|---|
| `soldier/rallied_1.wav` | Back to it. | catching breath, regaining nerve; gruff, half ashamed |
| `soldier/rallied_2.wav` | I'm with you. | catching breath, regaining nerve; gruff, half ashamed |
| `soldier/rallied_3.wav` | Never again... | catching breath, regaining nerve; gruff, half ashamed |

### Soldier: Wavering (`wavering`)

*When:* Fear creeping in; morale low.  
*Delivery:* breathless, afraid; under the breath

| File | Line | Delivery |
|---|---|---|
| `soldier/wavering_1.wav` | Steady... steady... | breathless, afraid; under the breath |
| `soldier/wavering_2.wav` | There's too many... | breathless, afraid; under the breath |
| `soldier/wavering_3.wav` | Gods help us. | breathless, afraid; under the breath |

### Soldier: Breaking (`breaking`)

*When:* Broken: dropping everything and running.  
*Delivery:* panicked scream, running, voice cracking

| File | Line | Delivery |
|---|---|---|
| `soldier/breaking_1.wav` | Run! | panicked scream, running, voice cracking |
| `soldier/breaking_2.wav` | Fall back! Fall back! | panicked scream, running, voice cracking |
| `soldier/breaking_3.wav` | I'm not dying here! | panicked scream, running, voice cracking |

### Soldier: Our hero fell (`hero_fell`)

*When:* Their own hero cut down near them.  
*Delivery:* stricken, disbelieving shout

| File | Line | Delivery |
|---|---|---|
| `soldier/hero_fell_1.wav` | The lord is down! | stricken, disbelieving shout |
| `soldier/hero_fell_2.wav` | No! He's fallen! | stricken, disbelieving shout |
| `soldier/hero_fell_3.wav` | Our captain's dead! | stricken, disbelieving shout |

### Soldier: Enemy hero fell (`enemy_hero_fell`)

*When:* The enemy's hero cut down.  
*Delivery:* triumphant shout over battle

| File | Line | Delivery |
|---|---|---|
| `soldier/enemy_hero_fell_1.wav` | Their champion's down! | triumphant shout over battle |
| `soldier/enemy_hero_fell_2.wav` | He's dead! Push! | triumphant shout over battle |
| `soldier/enemy_hero_fell_3.wav` | Their lord has fallen! | triumphant shout over battle |

### Soldier: Friend killed (`friend_killed`)

*When:* A comrade killed beside him.  
*Delivery:* shocked, grieving cry; short

| File | Line | Delivery |
|---|---|---|
| `soldier/friend_killed_1.wav` | Tom! No! | shocked, grieving cry; short |
| `soldier/friend_killed_2.wav` | Man down! | shocked, grieving cry; short |
| `soldier/friend_killed_3.wav` | They got him! | shocked, grieving cry; short |

### Soldier: First kill (`kill`)

*When:* His first kill of the battle.  
*Delivery:* grim, surprised satisfaction; mid-effort

| File | Line | Delivery |
|---|---|---|
| `soldier/kill_1.wav` | Got one! | grim, surprised satisfaction; mid-effort |
| `soldier/kill_2.wav` | Down you go. | grim, surprised satisfaction; mid-effort |
| `soldier/kill_3.wav` | That's one. | grim, surprised satisfaction; mid-effort |
| `soldier/kill_4.wav` | First blood! | grim, surprised satisfaction; mid-effort |

### Soldier: Veteran's kill (`vet_kill`)

*When:* A veteran's kill: a taunt.  
*Delivery:* cold taunt, contemptuous; spoken to the fallen

| File | Line | Delivery |
|---|---|---|
| `soldier/vet_kill_1.wav` | Stay down. | cold taunt, contemptuous; spoken to the fallen |
| `soldier/vet_kill_2.wav` | Next! | cold taunt, contemptuous; spoken to the fallen |
| `soldier/vet_kill_3.wav` | Too slow. | cold taunt, contemptuous; spoken to the fallen |
| `soldier/vet_kill_4.wav` | Is that all? | cold taunt, contemptuous; spoken to the fallen |

### Soldier: Promoted (`promoted`)

*When:* Rank up (a hero: level up).  
*Delivery:* proud, grim pleasure; low

| File | Line | Delivery |
|---|---|---|
| `soldier/promoted_1.wav` | Not bad for a farm boy. | proud, grim pleasure; low |
| `soldier/promoted_2.wav` | I've learned a thing or two. | proud, grim pleasure; low |
| `soldier/promoted_3.wav` | Call me sergeant. | proud, grim pleasure; low |

### Soldier: Badly wounded (`wounded`)

*When:* Down to a third of his strength.  
*Delivery:* pained grunt with words; through gritted teeth

| File | Line | Delivery |
|---|---|---|
| `soldier/wounded_1.wav` | I'm hit! | pained grunt with words; through gritted teeth |
| `soldier/wounded_2.wav` | Argh... still standing. | pained grunt with words; through gritted teeth |
| `soldier/wounded_3.wav` | Bleeding bad... | pained grunt with words; through gritted teeth |

### Soldier: Under arrow fire (`arrow_fire`)

*When:* Arrows falling on them.  
*Delivery:* urgent warning, ducking; shouted

| File | Line | Delivery |
|---|---|---|
| `soldier/arrow_fire_1.wav` | Arrows! | urgent warning, ducking; shouted |
| `soldier/arrow_fire_2.wav` | Shields up! | urgent warning, ducking; shouted |
| `soldier/arrow_fire_3.wav` | Incoming! | urgent warning, ducking; shouted |

### Soldier: Flanked (`flanked`)

*When:* Struck from the side or behind.  
*Delivery:* alarmed shout, turning round

| File | Line | Delivery |
|---|---|---|
| `soldier/flanked_1.wav` | Behind us! | alarmed shout, turning round |
| `soldier/flanked_2.wav` | On our flank! | alarmed shout, turning round |
| `soldier/flanked_3.wav` | Turn, turn! | alarmed shout, turning round |

### Soldier: Call for help (`call_help`)

*When:* His squad is in trouble (outnumbered, flanked, wavering, shot at, its lord down) and calls to its friends.  
*Delivery:* urgent shout across the field, carrying

| File | Line | Delivery |
|---|---|---|
| `soldier/call_help_1.wav` | To us! To us! | urgent shout across the field, carrying |
| `soldier/call_help_2.wav` | We are hard pressed! | urgent shout across the field, carrying |
| `soldier/call_help_3.wav` | Help here, for pity! | urgent shout across the field, carrying |

### Soldier: Answering (`answering`)

*When:* His squad goes to the help of one that called.  
*Delivery:* loud and steady, called back across the field

| File | Line | Delivery |
|---|---|---|
| `soldier/answering_1.wav` | We are coming! | loud and steady, called back across the field |
| `soldier/answering_2.wav` | Hold on, we come! | loud and steady, called back across the field |
| `soldier/answering_3.wav` | On our way! | loud and steady, called back across the field |

### Soldier: Friendly fire (`friendly_fire`)

*When:* Hit by his own side's arrows or bombs.  
*Delivery:* angry shout back over the shoulder

| File | Line | Delivery |
|---|---|---|
| `soldier/friendly_fire_1.wav` | Watch your aim! | angry shout back over the shoulder |
| `soldier/friendly_fire_2.wav` | We're on your side! | angry shout back over the shoulder |
| `soldier/friendly_fire_3.wav` | Oi! Not us! | angry shout back over the shoulder |

### Soldier: Gate broken (`gate_broken`)

*When:* The gate gives way.  
*Delivery:* jubilant (attackers) shout over battle

| File | Line | Delivery |
|---|---|---|
| `soldier/gate_broken_1.wav` | The gate's down! | jubilant (attackers) shout over battle |
| `soldier/gate_broken_2.wav` | We're through! | jubilant (attackers) shout over battle |
| `soldier/gate_broken_3.wav` | Into the town! | jubilant (attackers) shout over battle |

### Soldier: Enemy sighted (`enemy_sighted`)

*When:* First contact with the enemy.  
*Delivery:* sharp warning call, carrying

| File | Line | Delivery |
|---|---|---|
| `soldier/enemy_sighted_1.wav` | Enemy ahead! | sharp warning call, carrying |
| `soldier/enemy_sighted_2.wav` | There they are. | sharp warning call, carrying |
| `soldier/enemy_sighted_3.wav` | Here they come! | sharp warning call, carrying |

### Soldier: Victory (`victory`)

*When:* The battle is won.  
*Delivery:* exhausted cheer, then pride; loud

| File | Line | Delivery |
|---|---|---|
| `soldier/victory_1.wav` | Victory! | exhausted cheer, then pride; loud |
| `soldier/victory_2.wav` | The field is ours! | exhausted cheer, then pride; loud |
| `soldier/victory_3.wav` | We did it, lads! | exhausted cheer, then pride; loud |

### Soldier: Defeat (`defeat`)

*When:* The battle is lost.  
*Delivery:* broken, quiet despair

| File | Line | Delivery |
|---|---|---|
| `soldier/defeat_1.wav` | It's over... | broken, quiet despair |
| `soldier/defeat_2.wav` | We're beaten. | broken, quiet despair |
| `soldier/defeat_3.wav` | Fall back... all is lost. | broken, quiet despair |

### Soldier: Idle chatter (`idle`)

*When:* Rare, when nothing has happened for a while.  
*Delivery:* relaxed, bored aside; quiet

| File | Line | Delivery |
|---|---|---|
| `soldier/idle_1.wav` | My feet ache. | relaxed, bored aside; quiet |
| `soldier/idle_2.wav` | Quiet. Too quiet. | relaxed, bored aside; quiet |
| `soldier/idle_3.wav` | Wish I was home. | relaxed, bored aside; quiet |
| `soldier/idle_4.wav` | Anyone got bread? | relaxed, bored aside; quiet |

### Soldier: High ground (`high_ground`)

*When:* He, or a friend beside him, strikes down at a foe below.  
*Delivery:* pleased, shouted along the line

| File | Line | Delivery |
|---|---|---|
| `soldier/high_ground_1.wav` | We've the high ground! | pleased, shouted along the line |
| `soldier/high_ground_2.wav` | Above them! Push down! | pleased, shouted along the line |
| `soldier/high_ground_3.wav` | They're climbing to us! Hold here! | pleased, shouted along the line |

### Soldier: Low ground (`low_ground`)

*When:* Fighting uphill: struck from above, or striking up a slope.  
*Delivery:* strained, out of breath, shouted up at the captain

| File | Line | Delivery |
|---|---|---|
| `soldier/low_ground_1.wav` | We need higher ground! | strained, out of breath, shouted up at the captain |
| `soldier/low_ground_2.wav` | They're above us! | strained, out of breath, shouted up at the captain |
| `soldier/low_ground_3.wav` | It's all uphill! Get round them! | strained, out of breath, shouted up at the captain |

### Soldier: In the mud (`in_mud`)

*When:* Struck while in mud or swamp.  
*Delivery:* straining, one leg stuck; shouted

| File | Line | Delivery |
|---|---|---|
| `soldier/in_mud_1.wav` | I'm stuck in this mud! | straining, one leg stuck; shouted |
| `soldier/in_mud_2.wav` | Can't get my feet out! | straining, one leg stuck; shouted |
| `soldier/in_mud_3.wav` | Get us onto firm ground! | straining, one leg stuck; shouted |

### Soldier: In the water (`in_water`)

*When:* Struck or shot while wading.  
*Delivery:* gasping, cold, water round the legs; shouted

| File | Line | Delivery |
|---|---|---|
| `soldier/in_water_1.wav` | Get out of the water! | gasping, cold, water round the legs; shouted |
| `soldier/in_water_2.wav` | Can't fight in this river! | gasping, cold, water round the legs; shouted |
| `soldier/in_water_3.wav` | To the bank! To the bank! | gasping, cold, water round the legs; shouted |

### Soldier: Ambushed (`ambushed`)

*When:* Struck by men he had not seen among the trees.  
*Delivery:* shock; a sharp shout, turning

| File | Line | Delivery |
|---|---|---|
| `soldier/ambushed_1.wav` | In the trees! They're in the trees! | shock; a sharp shout, turning |
| `soldier/ambushed_2.wav` | Ambush! | shock; a sharp shout, turning |
| `soldier/ambushed_3.wav` | Where did they come from? | shock; a sharp shout, turning |

### Soldier: Out of order (`disordered`)

*When:* His squad's formation is lost.  
*Delivery:* urgent, shouted at the men beside him

| File | Line | Delivery |
|---|---|---|
| `soldier/disordered_1.wav` | Close up! Close up! | urgent, shouted at the men beside him |
| `soldier/disordered_2.wav` | Where's my line? | urgent, shouted at the men beside him |
| `soldier/disordered_3.wav` | Back in your ranks! | urgent, shouted at the men beside him |

### Soldier: Standing firm (`standing_firm`)

*When:* Braced pikes, a square or a shield wall take the blow and hold.  
*Delivery:* fierce, teeth gritted, pushing back

| File | Line | Delivery |
|---|---|---|
| `soldier/standing_firm_1.wav` | Holding! We're holding! | fierce, teeth gritted, pushing back |
| `soldier/standing_firm_2.wav` | They can't break us! | fierce, teeth gritted, pushing back |
| `soldier/standing_firm_3.wav` | Is that all you've got? | fierce, teeth gritted, pushing back |

### Soldier: No clear shot (`shot_blocked`)

*When:* A bowman holds his shot: friends are in the way.  
*Delivery:* annoyed, urgent; shouted at a friend's back

| File | Line | Delivery |
|---|---|---|
| `soldier/shot_blocked_1.wav` | Mind our own men! | annoyed, urgent; shouted at a friend's back |
| `soldier/shot_blocked_2.wav` | Can't, they're in the way! | annoyed, urgent; shouted at a friend's back |
| `soldier/shot_blocked_3.wav` | No clear throw! | annoyed, urgent; shouted at a friend's back |

### Soldier: Hurt (`pain`)

*When:* Struck and hurt, still standing: a grunt or a cry.  
*Delivery:* short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch

| File | Line | Delivery |
|---|---|---|
| `soldier/pain_1.wav` | Agh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `soldier/pain_2.wav` | Ungh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `soldier/pain_3.wav` | Argh, damn it! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `soldier/pain_4.wav` | Hnngh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |

### Soldier: Death cry (`death`)

*When:* Killed: a scream, or a last grunt as he goes down.  
*Delivery:* a real scream or a last grunt, falling away; 0.5-1.2 s; full voice

| File | Line | Delivery |
|---|---|---|
| `soldier/death_1.wav` | Aaargh! | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `soldier/death_2.wav` | Nooo... (falling) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `soldier/death_3.wav` | Aaagh... (dying) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `soldier/death_4.wav` | Ugh... (last breath) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |

### Soldier: Shot dead (`death_moan`)

*When:* Killed by an arrow: a short, choking moan.  
*Delivery:* short, choked, as if the breath were cut off; 0.4-0.8 s; quieter

| File | Line | Delivery |
|---|---|---|
| `soldier/death_moan_1.wav` | Hukk... (choking) | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |
| `soldier/death_moan_2.wav` | Uhhh... (a gurgling moan) | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |
| `soldier/death_moan_3.wav` | Ghh... (choking) | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |

## Archer (`archer`): 122 lines

*Used by:* Archers.  
*Casting:* A younger bowman: sharp-eyed, a little cocky, quick-tongued. Lighter and higher than the Soldier.

### Archer: Selected (`selected`)

*When:* The player picks him (or his squad).  
*Delivery:* alert, ready; at speaking volume, as if the captain just turned to him

| File | Line | Delivery |
|---|---|---|
| `archer/selected_1.wav` | Bow ready. | alert, ready; at speaking volume, as if the captain just turned to him |
| `archer/selected_2.wav` | Yes? | alert, ready; at speaking volume, as if the captain just turned to him |
| `archer/selected_3.wav` | Nocked. | alert, ready; at speaking volume, as if the captain just turned to him |
| `archer/selected_4.wav` | Where to? | alert, ready; at speaking volume, as if the captain just turned to him |
| `archer/selected_5.wav` | Archers here. | alert, ready; at speaking volume, as if the captain just turned to him |

### Archer: Move ordered (`move`)

*When:* Acknowledging a march order.  
*Delivery:* brisk acknowledgement, already moving; clipped

| File | Line | Delivery |
|---|---|---|
| `archer/move_1.wav` | Moving. | brisk acknowledgement, already moving; clipped |
| `archer/move_2.wav` | Repositioning. | brisk acknowledgement, already moving; clipped |
| `archer/move_3.wav` | Right away. | brisk acknowledgement, already moving; clipped |
| `archer/move_4.wav` | Going. | brisk acknowledgement, already moving; clipped |
| `archer/move_5.wav` | Got it. | brisk acknowledgement, already moving; clipped |

### Archer: Attack ordered (`attack`)

*When:* Acknowledging an order to attack.  
*Delivery:* eager, aggressive; raised voice

| File | Line | Delivery |
|---|---|---|
| `archer/attack_1.wav` | Loose! | eager, aggressive; raised voice |
| `archer/attack_2.wav` | Draw... loose! | eager, aggressive; raised voice |
| `archer/attack_3.wav` | Mark your target! | eager, aggressive; raised voice |
| `archer/attack_4.wav` | Feather them! | eager, aggressive; raised voice |
| `archer/attack_5.wav` | In range! | eager, aggressive; raised voice |

### Archer: Charge (`charge`)

*When:* Charging: ordered, or riders breaking into the gallop.  
*Delivery:* shouted over battle, full chest, rising

| File | Line | Delivery |
|---|---|---|
| `archer/charge_1.wav` | Charge! | shouted over battle, full chest, rising |
| `archer/charge_2.wav` | Knives out! | shouted over battle, full chest, rising |
| `archer/charge_3.wav` | Go! | shouted over battle, full chest, rising |

### Archer: Incoming charge (`charge_seen`)

*When:* Horse thundering down on them.  
*Delivery:* urgent warning shout, alarmed

| File | Line | Delivery |
|---|---|---|
| `archer/charge_seen_1.wav` | Horse coming! | urgent warning shout, alarmed |
| `archer/charge_seen_2.wav` | Riders! Pull back! | urgent warning shout, alarmed |
| `archer/charge_seen_3.wav` | Cavalry on us! | urgent warning shout, alarmed |

### Archer: Hold the line! (`hold_line`)

*When:* A veteran's rally call to wavering friends nearby.  
*Delivery:* commanding bellow over battle, steady and fierce

| File | Line | Delivery |
|---|---|---|
| `archer/hold_line_1.wav` | Hold! Keep shooting! | commanding bellow over battle, steady and fierce |
| `archer/hold_line_2.wav` | Steady your aim! | commanding bellow over battle, steady and fierce |
| `archer/hold_line_3.wav` | Don't run, shoot! | commanding bellow over battle, steady and fierce |

### Archer: Rallied (`rallied`)

*When:* Turning back to the fight after breaking.  
*Delivery:* catching breath, regaining nerve; gruff, half ashamed

| File | Line | Delivery |
|---|---|---|
| `archer/rallied_1.wav` | Back in line. | catching breath, regaining nerve; gruff, half ashamed |
| `archer/rallied_2.wav` | All right, all right. | catching breath, regaining nerve; gruff, half ashamed |
| `archer/rallied_3.wav` | Nock again. | catching breath, regaining nerve; gruff, half ashamed |

### Archer: Wavering (`wavering`)

*When:* Fear creeping in; morale low.  
*Delivery:* breathless, afraid; under the breath

| File | Line | Delivery |
|---|---|---|
| `archer/wavering_1.wav` | Too close... too close... | breathless, afraid; under the breath |
| `archer/wavering_2.wav` | They're getting through. | breathless, afraid; under the breath |
| `archer/wavering_3.wav` | I'm out of time... | breathless, afraid; under the breath |

### Archer: Breaking (`breaking`)

*When:* Broken: dropping everything and running.  
*Delivery:* panicked scream, running, voice cracking

| File | Line | Delivery |
|---|---|---|
| `archer/breaking_1.wav` | Run for it! | panicked scream, running, voice cracking |
| `archer/breaking_2.wav` | Drop the bows, run! | panicked scream, running, voice cracking |
| `archer/breaking_3.wav` | Get away! | panicked scream, running, voice cracking |

### Archer: Our hero fell (`hero_fell`)

*When:* Their own hero cut down near them.  
*Delivery:* stricken, disbelieving shout

| File | Line | Delivery |
|---|---|---|
| `archer/hero_fell_1.wav` | The lord! No! | stricken, disbelieving shout |
| `archer/hero_fell_2.wav` | He's down! | stricken, disbelieving shout |
| `archer/hero_fell_3.wav` | Our lord is slain! | stricken, disbelieving shout |

### Archer: Enemy hero fell (`enemy_hero_fell`)

*When:* The enemy's hero cut down.  
*Delivery:* triumphant shout over battle

| File | Line | Delivery |
|---|---|---|
| `archer/enemy_hero_fell_1.wav` | Got their leader! | triumphant shout over battle |
| `archer/enemy_hero_fell_2.wav` | Their hero's down! | triumphant shout over battle |
| `archer/enemy_hero_fell_3.wav` | Who shot him? Good shot! | triumphant shout over battle |

### Archer: Friend killed (`friend_killed`)

*When:* A comrade killed beside him.  
*Delivery:* shocked, grieving cry; short

| File | Line | Delivery |
|---|---|---|
| `archer/friend_killed_1.wav` | Will! | shocked, grieving cry; short |
| `archer/friend_killed_2.wav` | They killed him! | shocked, grieving cry; short |
| `archer/friend_killed_3.wav` | No! | shocked, grieving cry; short |

### Archer: First kill (`kill`)

*When:* His first kill of the battle.  
*Delivery:* grim, surprised satisfaction; mid-effort

| File | Line | Delivery |
|---|---|---|
| `archer/kill_1.wav` | Hit! | grim, surprised satisfaction; mid-effort |
| `archer/kill_2.wav` | Got him! | grim, surprised satisfaction; mid-effort |
| `archer/kill_3.wav` | Clean shot. | grim, surprised satisfaction; mid-effort |
| `archer/kill_4.wav` | One down! | grim, surprised satisfaction; mid-effort |

### Archer: Veteran's kill (`vet_kill`)

*When:* A veteran's kill: a taunt.  
*Delivery:* cold taunt, contemptuous; spoken to the fallen

| File | Line | Delivery |
|---|---|---|
| `archer/vet_kill_1.wav` | Right in the eye. | cold taunt, contemptuous; spoken to the fallen |
| `archer/vet_kill_2.wav` | Didn't even see it. | cold taunt, contemptuous; spoken to the fallen |
| `archer/vet_kill_3.wav` | Another feather. | cold taunt, contemptuous; spoken to the fallen |
| `archer/vet_kill_4.wav` | Easy. | cold taunt, contemptuous; spoken to the fallen |

### Archer: Promoted (`promoted`)

*When:* Rank up (a hero: level up).  
*Delivery:* proud, grim pleasure; low

| File | Line | Delivery |
|---|---|---|
| `archer/promoted_1.wav` | I never miss now. | proud, grim pleasure; low |
| `archer/promoted_2.wav` | Bullseye, every time. | proud, grim pleasure; low |
| `archer/promoted_3.wav` | Getting good at this. | proud, grim pleasure; low |

### Archer: Badly wounded (`wounded`)

*When:* Down to a third of his strength.  
*Delivery:* pained grunt with words; through gritted teeth

| File | Line | Delivery |
|---|---|---|
| `archer/wounded_1.wav` | I'm hit! | pained grunt with words; through gritted teeth |
| `archer/wounded_2.wav` | My arm! | pained grunt with words; through gritted teeth |
| `archer/wounded_3.wav` | Can't draw... | pained grunt with words; through gritted teeth |

### Archer: Under arrow fire (`arrow_fire`)

*When:* Arrows falling on them.  
*Delivery:* urgent warning, ducking; shouted

| File | Line | Delivery |
|---|---|---|
| `archer/arrow_fire_1.wav` | Their archers! | urgent warning, ducking; shouted |
| `archer/arrow_fire_2.wav` | Take cover! | urgent warning, ducking; shouted |
| `archer/arrow_fire_3.wav` | Arrows! Down! | urgent warning, ducking; shouted |

### Archer: Flanked (`flanked`)

*When:* Struck from the side or behind.  
*Delivery:* alarmed shout, turning round

| File | Line | Delivery |
|---|---|---|
| `archer/flanked_1.wav` | They're behind us! | alarmed shout, turning round |
| `archer/flanked_2.wav` | Flank! Flank! | alarmed shout, turning round |
| `archer/flanked_3.wav` | Behind! | alarmed shout, turning round |

### Archer: Call for help (`call_help`)

*When:* His squad is in trouble (outnumbered, flanked, wavering, shot at, its lord down) and calls to its friends.  
*Delivery:* urgent shout across the field, carrying

| File | Line | Delivery |
|---|---|---|
| `archer/call_help_1.wav` | They are on us! Help! | urgent shout across the field, carrying |
| `archer/call_help_2.wav` | Foot to the bows! | urgent shout across the field, carrying |
| `archer/call_help_3.wav` | We cannot hold them off! | urgent shout across the field, carrying |

### Archer: Answering (`answering`)

*When:* His squad goes to the help of one that called.  
*Delivery:* loud and steady, called back across the field

| File | Line | Delivery |
|---|---|---|
| `archer/answering_1.wav` | Bows are with you! | loud and steady, called back across the field |
| `archer/answering_2.wav` | We have them in sight! | loud and steady, called back across the field |
| `archer/answering_3.wav` | Coming up! | loud and steady, called back across the field |

### Archer: Friendly fire (`friendly_fire`)

*When:* Hit by his own side's arrows or bombs.  
*Delivery:* angry shout back over the shoulder

| File | Line | Delivery |
|---|---|---|
| `archer/friendly_fire_1.wav` | Watch your aim! | angry shout back over the shoulder |
| `archer/friendly_fire_2.wav` | Who shot that? | angry shout back over the shoulder |
| `archer/friendly_fire_3.wav` | Wrong side, idiot! | angry shout back over the shoulder |

### Archer: Gate broken (`gate_broken`)

*When:* The gate gives way.  
*Delivery:* jubilant (attackers) shout over battle

| File | Line | Delivery |
|---|---|---|
| `archer/gate_broken_1.wav` | Gate's open! | jubilant (attackers) shout over battle |
| `archer/gate_broken_2.wav` | It's broken! | jubilant (attackers) shout over battle |
| `archer/gate_broken_3.wav` | We're in! | jubilant (attackers) shout over battle |

### Archer: Enemy sighted (`enemy_sighted`)

*When:* First contact with the enemy.  
*Delivery:* sharp warning call, carrying

| File | Line | Delivery |
|---|---|---|
| `archer/enemy_sighted_1.wav` | Movement! | sharp warning call, carrying |
| `archer/enemy_sighted_2.wav` | I see them! | sharp warning call, carrying |
| `archer/enemy_sighted_3.wav` | Enemy in sight! | sharp warning call, carrying |

### Archer: Victory (`victory`)

*When:* The battle is won.  
*Delivery:* exhausted cheer, then pride; loud

| File | Line | Delivery |
|---|---|---|
| `archer/victory_1.wav` | Victory! | exhausted cheer, then pride; loud |
| `archer/victory_2.wav` | Not a bad day. | exhausted cheer, then pride; loud |
| `archer/victory_3.wav` | We won! | exhausted cheer, then pride; loud |

### Archer: Defeat (`defeat`)

*When:* The battle is lost.  
*Delivery:* broken, quiet despair

| File | Line | Delivery |
|---|---|---|
| `archer/defeat_1.wav` | We lost... | broken, quiet despair |
| `archer/defeat_2.wav` | No arrows left. | broken, quiet despair |
| `archer/defeat_3.wav` | It's done... | broken, quiet despair |

### Archer: Idle chatter (`idle`)

*When:* Rare, when nothing has happened for a while.  
*Delivery:* relaxed, bored aside; quiet

| File | Line | Delivery |
|---|---|---|
| `archer/idle_1.wav` | Need more arrows. | relaxed, bored aside; quiet |
| `archer/idle_2.wav` | My fingers hurt. | relaxed, bored aside; quiet |
| `archer/idle_3.wav` | Wind's shifting. | relaxed, bored aside; quiet |
| `archer/idle_4.wav` | Bet I hit that crow. | relaxed, bored aside; quiet |

### Archer: High ground (`high_ground`)

*When:* He, or a friend beside him, strikes down at a foe below.  
*Delivery:* pleased, shouted along the line

| File | Line | Delivery |
|---|---|---|
| `archer/high_ground_1.wav` | High ground! They're in range! | pleased, shouted along the line |
| `archer/high_ground_2.wav` | Good height. Shoot down at them. | pleased, shouted along the line |
| `archer/high_ground_3.wav` | I can see all of them from here. | pleased, shouted along the line |

### Archer: Low ground (`low_ground`)

*When:* Fighting uphill: struck from above, or striking up a slope.  
*Delivery:* strained, out of breath, shouted up at the captain

| File | Line | Delivery |
|---|---|---|
| `archer/low_ground_1.wav` | They're above us! We need height! | strained, out of breath, shouted up at the captain |
| `archer/low_ground_2.wav` | Can't reach them up there! | strained, out of breath, shouted up at the captain |
| `archer/low_ground_3.wav` | Higher ground! Find me a hill! | strained, out of breath, shouted up at the captain |

### Archer: In the mud (`in_mud`)

*When:* Struck while in mud or swamp.  
*Delivery:* straining, one leg stuck; shouted

| File | Line | Delivery |
|---|---|---|
| `archer/in_mud_1.wav` | Can't get a stance in this mud! | straining, one leg stuck; shouted |
| `archer/in_mud_2.wav` | String's filthy! Get us out! | straining, one leg stuck; shouted |
| `archer/in_mud_3.wav` | My feet won't hold! | straining, one leg stuck; shouted |

### Archer: In the water (`in_water`)

*When:* Struck or shot while wading.  
*Delivery:* gasping, cold, water round the legs; shouted

| File | Line | Delivery |
|---|---|---|
| `archer/in_water_1.wav` | My strings are soaked! | gasping, cold, water round the legs; shouted |
| `archer/in_water_2.wav` | Out of the water! We're easy marks! | gasping, cold, water round the legs; shouted |
| `archer/in_water_3.wav` | Keep the bows dry! Get out! | gasping, cold, water round the legs; shouted |

### Archer: Ambushed (`ambushed`)

*When:* Struck by men he had not seen among the trees.  
*Delivery:* shock; a sharp shout, turning

| File | Line | Delivery |
|---|---|---|
| `archer/ambushed_1.wav` | The trees! They were in the trees! | shock; a sharp shout, turning |
| `archer/ambushed_2.wav` | Ambush! Too close! | shock; a sharp shout, turning |
| `archer/ambushed_3.wav` | I never saw them! | shock; a sharp shout, turning |

### Archer: Out of order (`disordered`)

*When:* His squad's formation is lost.  
*Delivery:* urgent, shouted at the men beside him

| File | Line | Delivery |
|---|---|---|
| `archer/disordered_1.wav` | Spread out properly! | urgent, shouted at the men beside him |
| `archer/disordered_2.wav` | We're all over the place! | urgent, shouted at the men beside him |
| `archer/disordered_3.wav` | Back in line, bows! | urgent, shouted at the men beside him |

### Archer: Standing firm (`standing_firm`)

*When:* Braced pikes, a square or a shield wall take the blow and hold.  
*Delivery:* fierce, teeth gritted, pushing back

| File | Line | Delivery |
|---|---|---|
| `archer/standing_firm_1.wav` | They stopped. Shoot! | fierce, teeth gritted, pushing back |
| `archer/standing_firm_2.wav` | Still standing! | fierce, teeth gritted, pushing back |
| `archer/standing_firm_3.wav` | That held! Keep loosing! | fierce, teeth gritted, pushing back |

### Archer: No clear shot (`shot_blocked`)

*When:* A bowman holds his shot: friends are in the way.  
*Delivery:* annoyed, urgent; shouted at a friend's back

| File | Line | Delivery |
|---|---|---|
| `archer/shot_blocked_1.wav` | Our own men are in the way! | annoyed, urgent; shouted at a friend's back |
| `archer/shot_blocked_2.wav` | No clear shot! | annoyed, urgent; shouted at a friend's back |
| `archer/shot_blocked_3.wav` | Move! I can't shoot through you! | annoyed, urgent; shouted at a friend's back |

### Archer: Hurt (`pain`)

*When:* Struck and hurt, still standing: a grunt or a cry.  
*Delivery:* short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch

| File | Line | Delivery |
|---|---|---|
| `archer/pain_1.wav` | Ah! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `archer/pain_2.wav` | Ow, curse it! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `archer/pain_3.wav` | Hnn! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `archer/pain_4.wav` | Agh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |

### Archer: Death cry (`death`)

*When:* Killed: a scream, or a last grunt as he goes down.  
*Delivery:* a real scream or a last grunt, falling away; 0.5-1.2 s; full voice

| File | Line | Delivery |
|---|---|---|
| `archer/death_1.wav` | Aaah! | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `archer/death_2.wav` | Ah... (dying) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `archer/death_3.wav` | Nnno... | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `archer/death_4.wav` | Aaagh! | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |

### Archer: Shot dead (`death_moan`)

*When:* Killed by an arrow: a short, choking moan.  
*Delivery:* short, choked, as if the breath were cut off; 0.4-0.8 s; quieter

| File | Line | Delivery |
|---|---|---|
| `archer/death_moan_1.wav` | Hhk... (choking) | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |
| `archer/death_moan_2.wav` | Ohh... (a short moan) | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |
| `archer/death_moan_3.wav` | Ghh... | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |

## Dwarf (`dwarf`): 128 lines

*Used by:* Dwarves, Dwarf Grenadiers.  
*Casting:* A gruff old dwarf: deep, gravelly, stubborn, dry humour. Myth's dwarves: a Scots or northern burr suits.

### Dwarf: Selected (`selected`)

*When:* The player picks him (or his squad).  
*Delivery:* alert, ready; at speaking volume, as if the captain just turned to him

| File | Line | Delivery |
|---|---|---|
| `dwarf/selected_1.wav` | Aye? | alert, ready; at speaking volume, as if the captain just turned to him |
| `dwarf/selected_2.wav` | What now? | alert, ready; at speaking volume, as if the captain just turned to him |
| `dwarf/selected_3.wav` | Speak up. | alert, ready; at speaking volume, as if the captain just turned to him |
| `dwarf/selected_4.wav` | Dwarf's ready. | alert, ready; at speaking volume, as if the captain just turned to him |
| `dwarf/selected_5.wav` | Hmph. Yes? | alert, ready; at speaking volume, as if the captain just turned to him |

### Dwarf: Move ordered (`move`)

*When:* Acknowledging a march order.  
*Delivery:* brisk acknowledgement, already moving; clipped

| File | Line | Delivery |
|---|---|---|
| `dwarf/move_1.wav` | Aye, aye. | brisk acknowledgement, already moving; clipped |
| `dwarf/move_2.wav` | Short legs, long march. | brisk acknowledgement, already moving; clipped |
| `dwarf/move_3.wav` | Going. | brisk acknowledgement, already moving; clipped |
| `dwarf/move_4.wav` | If we must. | brisk acknowledgement, already moving; clipped |
| `dwarf/move_5.wav` | On our way. | brisk acknowledgement, already moving; clipped |

### Dwarf: Attack ordered (`attack`)

*When:* Acknowledging an order to attack.  
*Delivery:* eager, aggressive; raised voice

| File | Line | Delivery |
|---|---|---|
| `dwarf/attack_1.wav` | Axes high! | eager, aggressive; raised voice |
| `dwarf/attack_2.wav` | At 'em! | eager, aggressive; raised voice |
| `dwarf/attack_3.wav` | Crack their skulls! | eager, aggressive; raised voice |
| `dwarf/attack_4.wav` | For the deep halls! | eager, aggressive; raised voice |
| `dwarf/attack_5.wav` | Let's have them! | eager, aggressive; raised voice |

### Dwarf: Charge (`charge`)

*When:* Charging: ordered, or riders breaking into the gallop.  
*Delivery:* shouted over battle, full chest, rising

| File | Line | Delivery |
|---|---|---|
| `dwarf/charge_1.wav` | Charge! Haha! | shouted over battle, full chest, rising |
| `dwarf/charge_2.wav` | Into 'em! | shouted over battle, full chest, rising |
| `dwarf/charge_3.wav` | Down with them! | shouted over battle, full chest, rising |

### Dwarf: Incoming charge (`charge_seen`)

*When:* Horse thundering down on them.  
*Delivery:* urgent warning shout, alarmed

| File | Line | Delivery |
|---|---|---|
| `dwarf/charge_seen_1.wav` | Horse! Set yourselves! | urgent warning shout, alarmed |
| `dwarf/charge_seen_2.wav` | Hah! Let 'em come! | urgent warning shout, alarmed |
| `dwarf/charge_seen_3.wav` | Riders! | urgent warning shout, alarmed |

### Dwarf: Hold the line! (`hold_line`)

*When:* A veteran's rally call to wavering friends nearby.  
*Delivery:* commanding bellow over battle, steady and fierce

| File | Line | Delivery |
|---|---|---|
| `dwarf/hold_line_1.wav` | Hold, ye beardless lot! | commanding bellow over battle, steady and fierce |
| `dwarf/hold_line_2.wav` | Stand like stone! | commanding bellow over battle, steady and fierce |
| `dwarf/hold_line_3.wav` | Not one step back! | commanding bellow over battle, steady and fierce |
| `dwarf/hold_line_4.wav` | Hold the line! | commanding bellow over battle, steady and fierce |

### Dwarf: Rallied (`rallied`)

*When:* Turning back to the fight after breaking.  
*Delivery:* catching breath, regaining nerve; gruff, half ashamed

| File | Line | Delivery |
|---|---|---|
| `dwarf/rallied_1.wav` | Bah. Shame on me. | catching breath, regaining nerve; gruff, half ashamed |
| `dwarf/rallied_2.wav` | Back again. | catching breath, regaining nerve; gruff, half ashamed |
| `dwarf/rallied_3.wav` | Never tell my clan. | catching breath, regaining nerve; gruff, half ashamed |

### Dwarf: Wavering (`wavering`)

*When:* Fear creeping in; morale low.  
*Delivery:* breathless, afraid; under the breath

| File | Line | Delivery |
|---|---|---|
| `dwarf/wavering_1.wav` | This is bad... | breathless, afraid; under the breath |
| `dwarf/wavering_2.wav` | Stone and iron, keep me... | breathless, afraid; under the breath |
| `dwarf/wavering_3.wav` | Too many of 'em. | breathless, afraid; under the breath |

### Dwarf: Breaking (`breaking`)

*When:* Broken: dropping everything and running.  
*Delivery:* panicked scream, running, voice cracking

| File | Line | Delivery |
|---|---|---|
| `dwarf/breaking_1.wav` | Run! Run! | panicked scream, running, voice cracking |
| `dwarf/breaking_2.wav` | Back to the hills! | panicked scream, running, voice cracking |
| `dwarf/breaking_3.wav` | Every dwarf for himself! | panicked scream, running, voice cracking |

### Dwarf: Our hero fell (`hero_fell`)

*When:* Their own hero cut down near them.  
*Delivery:* stricken, disbelieving shout

| File | Line | Delivery |
|---|---|---|
| `dwarf/hero_fell_1.wav` | The lord! They've slain him! | stricken, disbelieving shout |
| `dwarf/hero_fell_2.wav` | No! Not him! | stricken, disbelieving shout |
| `dwarf/hero_fell_3.wav` | Our lord is down! | stricken, disbelieving shout |

### Dwarf: Enemy hero fell (`enemy_hero_fell`)

*When:* The enemy's hero cut down.  
*Delivery:* triumphant shout over battle

| File | Line | Delivery |
|---|---|---|
| `dwarf/enemy_hero_fell_1.wav` | Their chief's dead! | triumphant shout over battle |
| `dwarf/enemy_hero_fell_2.wav` | Ha! Down he goes! | triumphant shout over battle |
| `dwarf/enemy_hero_fell_3.wav` | That'll teach him! | triumphant shout over battle |

### Dwarf: Friend killed (`friend_killed`)

*When:* A comrade killed beside him.  
*Delivery:* shocked, grieving cry; short

| File | Line | Delivery |
|---|---|---|
| `dwarf/friend_killed_1.wav` | Brother! | shocked, grieving cry; short |
| `dwarf/friend_killed_2.wav` | They'll pay for that! | shocked, grieving cry; short |
| `dwarf/friend_killed_3.wav` | By my beard, no! | shocked, grieving cry; short |

### Dwarf: First kill (`kill`)

*When:* His first kill of the battle.  
*Delivery:* grim, surprised satisfaction; mid-effort

| File | Line | Delivery |
|---|---|---|
| `dwarf/kill_1.wav` | One for the axe! | grim, surprised satisfaction; mid-effort |
| `dwarf/kill_2.wav` | Hah! Got one! | grim, surprised satisfaction; mid-effort |
| `dwarf/kill_3.wav` | That's one. | grim, surprised satisfaction; mid-effort |
| `dwarf/kill_4.wav` | Down ye go! | grim, surprised satisfaction; mid-effort |

### Dwarf: Veteran's kill (`vet_kill`)

*When:* A veteran's kill: a taunt.  
*Delivery:* cold taunt, contemptuous; spoken to the fallen

| File | Line | Delivery |
|---|---|---|
| `dwarf/vet_kill_1.wav` | Another for the tally. | cold taunt, contemptuous; spoken to the fallen |
| `dwarf/vet_kill_2.wav` | Too tall, too slow. | cold taunt, contemptuous; spoken to the fallen |
| `dwarf/vet_kill_3.wav` | Next! | cold taunt, contemptuous; spoken to the fallen |
| `dwarf/vet_kill_4.wav` | Pathetic. | cold taunt, contemptuous; spoken to the fallen |

### Dwarf: Promoted (`promoted`)

*When:* Rank up (a hero: level up).  
*Delivery:* proud, grim pleasure; low

| File | Line | Delivery |
|---|---|---|
| `dwarf/promoted_1.wav` | That's worth a song. | proud, grim pleasure; low |
| `dwarf/promoted_2.wav` | Older and harder. | proud, grim pleasure; low |
| `dwarf/promoted_3.wav` | Another braid, I think. | proud, grim pleasure; low |

### Dwarf: Badly wounded (`wounded`)

*When:* Down to a third of his strength.  
*Delivery:* pained grunt with words; through gritted teeth

| File | Line | Delivery |
|---|---|---|
| `dwarf/wounded_1.wav` | Just a scratch... | pained grunt with words; through gritted teeth |
| `dwarf/wounded_2.wav` | I've had worse! | pained grunt with words; through gritted teeth |
| `dwarf/wounded_3.wav` | Ach! Me leg! | pained grunt with words; through gritted teeth |

### Dwarf: Under arrow fire (`arrow_fire`)

*When:* Arrows falling on them.  
*Delivery:* urgent warning, ducking; shouted

| File | Line | Delivery |
|---|---|---|
| `dwarf/arrow_fire_1.wav` | Arrows! | urgent warning, ducking; shouted |
| `dwarf/arrow_fire_2.wav` | Helmets on! | urgent warning, ducking; shouted |
| `dwarf/arrow_fire_3.wav` | Hide behind me! | urgent warning, ducking; shouted |

### Dwarf: Flanked (`flanked`)

*When:* Struck from the side or behind.  
*Delivery:* alarmed shout, turning round

| File | Line | Delivery |
|---|---|---|
| `dwarf/flanked_1.wav` | Behind us! | alarmed shout, turning round |
| `dwarf/flanked_2.wav` | Turn about! | alarmed shout, turning round |
| `dwarf/flanked_3.wav` | Sneaky devils! | alarmed shout, turning round |

### Dwarf: Call for help (`call_help`)

*When:* His squad is in trouble (outnumbered, flanked, wavering, shot at, its lord down) and calls to its friends.  
*Delivery:* urgent shout across the field, carrying

| File | Line | Delivery |
|---|---|---|
| `dwarf/call_help_1.wav` | To the dwarves! Now! | urgent shout across the field, carrying |
| `dwarf/call_help_2.wav` | Lend an axe here! | urgent shout across the field, carrying |
| `dwarf/call_help_3.wav` | We are beset! | urgent shout across the field, carrying |

### Dwarf: Answering (`answering`)

*When:* His squad goes to the help of one that called.  
*Delivery:* loud and steady, called back across the field

| File | Line | Delivery |
|---|---|---|
| `dwarf/answering_1.wav` | Hold fast, we come! | loud and steady, called back across the field |
| `dwarf/answering_2.wav` | Axes coming! | loud and steady, called back across the field |
| `dwarf/answering_3.wav` | Dwarves are with you! | loud and steady, called back across the field |

### Dwarf: Friendly fire (`friendly_fire`)

*When:* Hit by his own side's arrows or bombs.  
*Delivery:* angry shout back over the shoulder

| File | Line | Delivery |
|---|---|---|
| `dwarf/friendly_fire_1.wav` | Watch it! | angry shout back over the shoulder |
| `dwarf/friendly_fire_2.wav` | Oi! I'm a dwarf, not a target! | angry shout back over the shoulder |
| `dwarf/friendly_fire_3.wav` | Aim, ye fool! | angry shout back over the shoulder |

### Dwarf: Fire in the hole (`fuse`)

*When:* A grenadier lights and throws a satchel.  
*Delivery:* shouted warning to friends, throwing

| File | Line | Delivery |
|---|---|---|
| `dwarf/fuse_1.wav` | Fire in the hole! | shouted warning to friends, throwing |
| `dwarf/fuse_2.wav` | Stand clear! | shouted warning to friends, throwing |
| `dwarf/fuse_3.wav` | Here's a present! | shouted warning to friends, throwing |

### Dwarf: Gate broken (`gate_broken`)

*When:* The gate gives way.  
*Delivery:* jubilant (attackers) shout over battle

| File | Line | Delivery |
|---|---|---|
| `dwarf/gate_broken_1.wav` | Door's down! | jubilant (attackers) shout over battle |
| `dwarf/gate_broken_2.wav` | Ha! Kindling! | jubilant (attackers) shout over battle |
| `dwarf/gate_broken_3.wav` | In we go! | jubilant (attackers) shout over battle |

### Dwarf: Enemy sighted (`enemy_sighted`)

*When:* First contact with the enemy.  
*Delivery:* sharp warning call, carrying

| File | Line | Delivery |
|---|---|---|
| `dwarf/enemy_sighted_1.wav` | Enemy ahead! | sharp warning call, carrying |
| `dwarf/enemy_sighted_2.wav` | There they are. | sharp warning call, carrying |
| `dwarf/enemy_sighted_3.wav` | Smell that? Enemies. | sharp warning call, carrying |

### Dwarf: Victory (`victory`)

*When:* The battle is won.  
*Delivery:* exhausted cheer, then pride; loud

| File | Line | Delivery |
|---|---|---|
| `dwarf/victory_1.wav` | Victory! Ale for all! | exhausted cheer, then pride; loud |
| `dwarf/victory_2.wav` | Ha! They ran! | exhausted cheer, then pride; loud |
| `dwarf/victory_3.wav` | A fine day's work. | exhausted cheer, then pride; loud |

### Dwarf: Defeat (`defeat`)

*When:* The battle is lost.  
*Delivery:* broken, quiet despair

| File | Line | Delivery |
|---|---|---|
| `dwarf/defeat_1.wav` | Back to the hills... | broken, quiet despair |
| `dwarf/defeat_2.wav` | Shame on us. | broken, quiet despair |
| `dwarf/defeat_3.wav` | It's lost. | broken, quiet despair |

### Dwarf: Idle chatter (`idle`)

*When:* Rare, when nothing has happened for a while.  
*Delivery:* relaxed, bored aside; quiet

| File | Line | Delivery |
|---|---|---|
| `dwarf/idle_1.wav` | I need a drink. | relaxed, bored aside; quiet |
| `dwarf/idle_2.wav` | My axe is thirsty. | relaxed, bored aside; quiet |
| `dwarf/idle_3.wav` | Too much sky up here. | relaxed, bored aside; quiet |
| `dwarf/idle_4.wav` | Rain again... | relaxed, bored aside; quiet |

### Dwarf: High ground (`high_ground`)

*When:* He, or a friend beside him, strikes down at a foe below.  
*Delivery:* pleased, shouted along the line

| File | Line | Delivery |
|---|---|---|
| `dwarf/high_ground_1.wav` | High ground! Best place to throw from! | pleased, shouted along the line |
| `dwarf/high_ground_2.wav` | Up here, I'm tall! | pleased, shouted along the line |
| `dwarf/high_ground_3.wav` | Rolls nicely downhill, this! | pleased, shouted along the line |

### Dwarf: Low ground (`low_ground`)

*When:* Fighting uphill: struck from above, or striking up a slope.  
*Delivery:* strained, out of breath, shouted up at the captain

| File | Line | Delivery |
|---|---|---|
| `dwarf/low_ground_1.wav` | Get us off this slope! | strained, out of breath, shouted up at the captain |
| `dwarf/low_ground_2.wav` | They're above us! I hate that! | strained, out of breath, shouted up at the captain |
| `dwarf/low_ground_3.wav` | Higher ground! My knees! | strained, out of breath, shouted up at the captain |

### Dwarf: In the mud (`in_mud`)

*When:* Struck while in mud or swamp.  
*Delivery:* straining, one leg stuck; shouted

| File | Line | Delivery |
|---|---|---|
| `dwarf/in_mud_1.wav` | I'm in it to the beard! | straining, one leg stuck; shouted |
| `dwarf/in_mud_2.wav` | Mud! My powder! | straining, one leg stuck; shouted |
| `dwarf/in_mud_3.wav` | Stone! Give me honest stone! | straining, one leg stuck; shouted |

### Dwarf: In the water (`in_water`)

*When:* Struck or shot while wading.  
*Delivery:* gasping, cold, water round the legs; shouted

| File | Line | Delivery |
|---|---|---|
| `dwarf/in_water_1.wav` | Water! Keep the powder dry! | gasping, cold, water round the legs; shouted |
| `dwarf/in_water_2.wav` | I don't swim! I sink! | gasping, cold, water round the legs; shouted |
| `dwarf/in_water_3.wav` | Out! Out of the wet! | gasping, cold, water round the legs; shouted |

### Dwarf: Ambushed (`ambushed`)

*When:* Struck by men he had not seen among the trees.  
*Delivery:* shock; a sharp shout, turning

| File | Line | Delivery |
|---|---|---|
| `dwarf/ambushed_1.wav` | Trees! Never trust trees! | shock; a sharp shout, turning |
| `dwarf/ambushed_2.wav` | Ambush! Sneaky beggars! | shock; a sharp shout, turning |
| `dwarf/ambushed_3.wav` | They were in the bushes! | shock; a sharp shout, turning |

### Dwarf: Out of order (`disordered`)

*When:* His squad's formation is lost.  
*Delivery:* urgent, shouted at the men beside him

| File | Line | Delivery |
|---|---|---|
| `dwarf/disordered_1.wav` | Where's the line gone? | urgent, shouted at the men beside him |
| `dwarf/disordered_2.wav` | Get back here, you lot! | urgent, shouted at the men beside him |
| `dwarf/disordered_3.wav` | Close up, before I fall over you! | urgent, shouted at the men beside him |

### Dwarf: Standing firm (`standing_firm`)

*When:* Braced pikes, a square or a shield wall take the blow and hold.  
*Delivery:* fierce, teeth gritted, pushing back

| File | Line | Delivery |
|---|---|---|
| `dwarf/standing_firm_1.wav` | Like bedrock! | fierce, teeth gritted, pushing back |
| `dwarf/standing_firm_2.wav` | Try harder, longshanks! | fierce, teeth gritted, pushing back |
| `dwarf/standing_firm_3.wav` | We don't shift! | fierce, teeth gritted, pushing back |

### Dwarf: No clear shot (`shot_blocked`)

*When:* A bowman holds his shot: friends are in the way.  
*Delivery:* annoyed, urgent; shouted at a friend's back

| File | Line | Delivery |
|---|---|---|
| `dwarf/shot_blocked_1.wav` | Get out of my throw! | annoyed, urgent; shouted at a friend's back |
| `dwarf/shot_blocked_2.wav` | I'll blow up our own! | annoyed, urgent; shouted at a friend's back |
| `dwarf/shot_blocked_3.wav` | Move, or lose a leg! | annoyed, urgent; shouted at a friend's back |

### Dwarf: Hurt (`pain`)

*When:* Struck and hurt, still standing: a grunt or a cry.  
*Delivery:* short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch

| File | Line | Delivery |
|---|---|---|
| `dwarf/pain_1.wav` | Grah! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `dwarf/pain_2.wav` | Oof! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `dwarf/pain_3.wav` | Hrrgh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |

### Dwarf: Death cry (`death`)

*When:* Killed: a scream, or a last grunt as he goes down.  
*Delivery:* a real scream or a last grunt, falling away; 0.5-1.2 s; full voice

| File | Line | Delivery |
|---|---|---|
| `dwarf/death_1.wav` | Aaargh! | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `dwarf/death_2.wav` | Hrrk! | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `dwarf/death_3.wav` | Graah... (falling) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |

### Dwarf: Shot dead (`death_moan`)

*When:* Killed by an arrow: a short, choking moan.  
*Delivery:* short, choked, as if the breath were cut off; 0.4-0.8 s; quieter

| File | Line | Delivery |
|---|---|---|
| `dwarf/death_moan_1.wav` | Hrrk... (choking) | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |
| `dwarf/death_moan_2.wav` | Uhhh... | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |
| `dwarf/death_moan_3.wav` | Ghh... (deep, giving out) | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |

### Dwarf: Grenadier's glee (`cackle`)

*When:* A grenadier whose satchel has just killed: a manic cackle.  
*Delivery:* manic, breathless glee; 1-1.5 s

| File | Line | Delivery |
|---|---|---|
| `dwarf/cackle_1.wav` | Heh heh heh HAH! | manic, breathless glee; 1-1.5 s |
| `dwarf/cackle_2.wav` | Hahaha! Boom! | manic, breathless glee; 1-1.5 s |
| `dwarf/cackle_3.wav` | Hee hee! Look at 'em fly! | manic, breathless glee; 1-1.5 s |
| `dwarf/cackle_4.wav` | Ha! Another! | manic, breathless glee; 1-1.5 s |

## Rider (`rider`): 122 lines

*Used by:* Light Cavalry, Heavy Cavalry, Wolf Riders.  
*Casting:* A horseman: proud, dashing, loud from the saddle. Breathier on the move lines, as if riding.

### Rider: Selected (`selected`)

*When:* The player picks him (or his squad).  
*Delivery:* alert, ready; at speaking volume, as if the captain just turned to him

| File | Line | Delivery |
|---|---|---|
| `rider/selected_1.wav` | Mounted. | alert, ready; at speaking volume, as if the captain just turned to him |
| `rider/selected_2.wav` | Sir! | alert, ready; at speaking volume, as if the captain just turned to him |
| `rider/selected_3.wav` | Ready to ride. | alert, ready; at speaking volume, as if the captain just turned to him |
| `rider/selected_4.wav` | Horse is fresh. | alert, ready; at speaking volume, as if the captain just turned to him |
| `rider/selected_5.wav` | Yes, my lord? | alert, ready; at speaking volume, as if the captain just turned to him |

### Rider: Move ordered (`move`)

*When:* Acknowledging a march order.  
*Delivery:* brisk acknowledgement, already moving; clipped

| File | Line | Delivery |
|---|---|---|
| `rider/move_1.wav` | Riding. | brisk acknowledgement, already moving; clipped |
| `rider/move_2.wav` | We ride! | brisk acknowledgement, already moving; clipped |
| `rider/move_3.wav` | On the way. | brisk acknowledgement, already moving; clipped |
| `rider/move_4.wav` | Spurs! | brisk acknowledgement, already moving; clipped |
| `rider/move_5.wav` | Yah! | brisk acknowledgement, already moving; clipped |

### Rider: Attack ordered (`attack`)

*When:* Acknowledging an order to attack.  
*Delivery:* eager, aggressive; raised voice

| File | Line | Delivery |
|---|---|---|
| `rider/attack_1.wav` | Ride them down! | eager, aggressive; raised voice |
| `rider/attack_2.wav` | Lances! | eager, aggressive; raised voice |
| `rider/attack_3.wav` | Run them through! | eager, aggressive; raised voice |
| `rider/attack_4.wav` | At the gallop! | eager, aggressive; raised voice |
| `rider/attack_5.wav` | Trample them! | eager, aggressive; raised voice |

### Rider: Charge (`charge`)

*When:* Charging: ordered, or riders breaking into the gallop.  
*Delivery:* shouted over battle, full chest, rising

| File | Line | Delivery |
|---|---|---|
| `rider/charge_1.wav` | Charge! | shouted over battle, full chest, rising |
| `rider/charge_2.wav` | For glory! | shouted over battle, full chest, rising |
| `rider/charge_3.wav` | Ride! Ride! | shouted over battle, full chest, rising |

### Rider: Incoming charge (`charge_seen`)

*When:* Horse thundering down on them.  
*Delivery:* urgent warning shout, alarmed

| File | Line | Delivery |
|---|---|---|
| `rider/charge_seen_1.wav` | Their horse! Meet them! | urgent warning shout, alarmed |
| `rider/charge_seen_2.wav` | Riders coming! | urgent warning shout, alarmed |
| `rider/charge_seen_3.wav` | Counter-charge! | urgent warning shout, alarmed |

### Rider: Hold the line! (`hold_line`)

*When:* A veteran's rally call to wavering friends nearby.  
*Delivery:* commanding bellow over battle, steady and fierce

| File | Line | Delivery |
|---|---|---|
| `rider/hold_line_1.wav` | Hold, rein in! | commanding bellow over battle, steady and fierce |
| `rider/hold_line_2.wav` | Stay together! | commanding bellow over battle, steady and fierce |
| `rider/hold_line_3.wav` | Hold, by the saddle! | commanding bellow over battle, steady and fierce |

### Rider: Rallied (`rallied`)

*When:* Turning back to the fight after breaking.  
*Delivery:* catching breath, regaining nerve; gruff, half ashamed

| File | Line | Delivery |
|---|---|---|
| `rider/rallied_1.wav` | Turn about! Again! | catching breath, regaining nerve; gruff, half ashamed |
| `rider/rallied_2.wav` | Easy... easy, girl. | catching breath, regaining nerve; gruff, half ashamed |
| `rider/rallied_3.wav` | Back to the fight. | catching breath, regaining nerve; gruff, half ashamed |

### Rider: Wavering (`wavering`)

*When:* Fear creeping in; morale low.  
*Delivery:* breathless, afraid; under the breath

| File | Line | Delivery |
|---|---|---|
| `rider/wavering_1.wav` | Easy... easy... | breathless, afraid; under the breath |
| `rider/wavering_2.wav` | The horse won't stand. | breathless, afraid; under the breath |
| `rider/wavering_3.wav` | Too many pikes... | breathless, afraid; under the breath |

### Rider: Breaking (`breaking`)

*When:* Broken: dropping everything and running.  
*Delivery:* panicked scream, running, voice cracking

| File | Line | Delivery |
|---|---|---|
| `rider/breaking_1.wav` | Ride for your lives! | panicked scream, running, voice cracking |
| `rider/breaking_2.wav` | Away! Away! | panicked scream, running, voice cracking |
| `rider/breaking_3.wav` | Turn and run! | panicked scream, running, voice cracking |

### Rider: Our hero fell (`hero_fell`)

*When:* Their own hero cut down near them.  
*Delivery:* stricken, disbelieving shout

| File | Line | Delivery |
|---|---|---|
| `rider/hero_fell_1.wav` | The lord is down! | stricken, disbelieving shout |
| `rider/hero_fell_2.wav` | No! He's fallen! | stricken, disbelieving shout |
| `rider/hero_fell_3.wav` | Our lord! | stricken, disbelieving shout |

### Rider: Enemy hero fell (`enemy_hero_fell`)

*When:* The enemy's hero cut down.  
*Delivery:* triumphant shout over battle

| File | Line | Delivery |
|---|---|---|
| `rider/enemy_hero_fell_1.wav` | Their lord is down! | triumphant shout over battle |
| `rider/enemy_hero_fell_2.wav` | We got him! | triumphant shout over battle |
| `rider/enemy_hero_fell_3.wav` | Ride them, they're leaderless! | triumphant shout over battle |

### Rider: Friend killed (`friend_killed`)

*When:* A comrade killed beside him.  
*Delivery:* shocked, grieving cry; short

| File | Line | Delivery |
|---|---|---|
| `rider/friend_killed_1.wav` | Man down! | shocked, grieving cry; short |
| `rider/friend_killed_2.wav` | No! | shocked, grieving cry; short |
| `rider/friend_killed_3.wav` | They've got him! | shocked, grieving cry; short |

### Rider: First kill (`kill`)

*When:* His first kill of the battle.  
*Delivery:* grim, surprised satisfaction; mid-effort

| File | Line | Delivery |
|---|---|---|
| `rider/kill_1.wav` | Ridden down! | grim, surprised satisfaction; mid-effort |
| `rider/kill_2.wav` | One! | grim, surprised satisfaction; mid-effort |
| `rider/kill_3.wav` | Got him! | grim, surprised satisfaction; mid-effort |
| `rider/kill_4.wav` | Trampled! | grim, surprised satisfaction; mid-effort |

### Rider: Veteran's kill (`vet_kill`)

*When:* A veteran's kill: a taunt.  
*Delivery:* cold taunt, contemptuous; spoken to the fallen

| File | Line | Delivery |
|---|---|---|
| `rider/vet_kill_1.wav` | Under the hooves. | cold taunt, contemptuous; spoken to the fallen |
| `rider/vet_kill_2.wav` | Never saw me coming. | cold taunt, contemptuous; spoken to the fallen |
| `rider/vet_kill_3.wav` | Next! | cold taunt, contemptuous; spoken to the fallen |
| `rider/vet_kill_4.wav` | Too slow, foot-man. | cold taunt, contemptuous; spoken to the fallen |

### Rider: Promoted (`promoted`)

*When:* Rank up (a hero: level up).  
*Delivery:* proud, grim pleasure; low

| File | Line | Delivery |
|---|---|---|
| `rider/promoted_1.wav` | Born in the saddle. | proud, grim pleasure; low |
| `rider/promoted_2.wav` | Ride with me now. | proud, grim pleasure; low |
| `rider/promoted_3.wav` | Best rider in the troop. | proud, grim pleasure; low |

### Rider: Badly wounded (`wounded`)

*When:* Down to a third of his strength.  
*Delivery:* pained grunt with words; through gritted teeth

| File | Line | Delivery |
|---|---|---|
| `rider/wounded_1.wav` | I'm hit! | pained grunt with words; through gritted teeth |
| `rider/wounded_2.wav` | Still in the saddle... | pained grunt with words; through gritted teeth |
| `rider/wounded_3.wav` | Ugh... | pained grunt with words; through gritted teeth |

### Rider: Under arrow fire (`arrow_fire`)

*When:* Arrows falling on them.  
*Delivery:* urgent warning, ducking; shouted

| File | Line | Delivery |
|---|---|---|
| `rider/arrow_fire_1.wav` | Arrows! Ride through! | urgent warning, ducking; shouted |
| `rider/arrow_fire_2.wav` | Bows! | urgent warning, ducking; shouted |
| `rider/arrow_fire_3.wav` | Keep moving! | urgent warning, ducking; shouted |

### Rider: Flanked (`flanked`)

*When:* Struck from the side or behind.  
*Delivery:* alarmed shout, turning round

| File | Line | Delivery |
|---|---|---|
| `rider/flanked_1.wav` | Behind us! | alarmed shout, turning round |
| `rider/flanked_2.wav` | Flank! Wheel about! | alarmed shout, turning round |
| `rider/flanked_3.wav` | From the side! | alarmed shout, turning round |

### Rider: Call for help (`call_help`)

*When:* His squad is in trouble (outnumbered, flanked, wavering, shot at, its lord down) and calls to its friends.  
*Delivery:* urgent shout across the field, carrying

| File | Line | Delivery |
|---|---|---|
| `rider/call_help_1.wav` | Riders beset! To us! | urgent shout across the field, carrying |
| `rider/call_help_2.wav` | We are caught! Help! | urgent shout across the field, carrying |
| `rider/call_help_3.wav` | Bring the foot up! | urgent shout across the field, carrying |

### Rider: Answering (`answering`)

*When:* His squad goes to the help of one that called.  
*Delivery:* loud and steady, called back across the field

| File | Line | Delivery |
|---|---|---|
| `rider/answering_1.wav` | We ride to you! | loud and steady, called back across the field |
| `rider/answering_2.wav` | Hold, we are riding! | loud and steady, called back across the field |
| `rider/answering_3.wav` | Into their flank! | loud and steady, called back across the field |

### Rider: Friendly fire (`friendly_fire`)

*When:* Hit by his own side's arrows or bombs.  
*Delivery:* angry shout back over the shoulder

| File | Line | Delivery |
|---|---|---|
| `rider/friendly_fire_1.wav` | Watch your aim! | angry shout back over the shoulder |
| `rider/friendly_fire_2.wav` | That's our horse! | angry shout back over the shoulder |
| `rider/friendly_fire_3.wav` | Not us! | angry shout back over the shoulder |

### Rider: Gate broken (`gate_broken`)

*When:* The gate gives way.  
*Delivery:* jubilant (attackers) shout over battle

| File | Line | Delivery |
|---|---|---|
| `rider/gate_broken_1.wav` | Gate's down! Ride! | jubilant (attackers) shout over battle |
| `rider/gate_broken_2.wav` | Through the gate! | jubilant (attackers) shout over battle |
| `rider/gate_broken_3.wav` | We're in! | jubilant (attackers) shout over battle |

### Rider: Enemy sighted (`enemy_sighted`)

*When:* First contact with the enemy.  
*Delivery:* sharp warning call, carrying

| File | Line | Delivery |
|---|---|---|
| `rider/enemy_sighted_1.wav` | Enemy sighted! | sharp warning call, carrying |
| `rider/enemy_sighted_2.wav` | Riders, look sharp! | sharp warning call, carrying |
| `rider/enemy_sighted_3.wav` | There! | sharp warning call, carrying |

### Rider: Victory (`victory`)

*When:* The battle is won.  
*Delivery:* exhausted cheer, then pride; loud

| File | Line | Delivery |
|---|---|---|
| `rider/victory_1.wav` | Victory! | exhausted cheer, then pride; loud |
| `rider/victory_2.wav` | The field is ours! | exhausted cheer, then pride; loud |
| `rider/victory_3.wav` | Hurrah! | exhausted cheer, then pride; loud |

### Rider: Defeat (`defeat`)

*When:* The battle is lost.  
*Delivery:* broken, quiet despair

| File | Line | Delivery |
|---|---|---|
| `rider/defeat_1.wav` | Ride home... | broken, quiet despair |
| `rider/defeat_2.wav` | Sound the retreat... | broken, quiet despair |
| `rider/defeat_3.wav` | Lost... | broken, quiet despair |

### Rider: Idle chatter (`idle`)

*When:* Rare, when nothing has happened for a while.  
*Delivery:* relaxed, bored aside; quiet

| File | Line | Delivery |
|---|---|---|
| `rider/idle_1.wav` | Horse needs water. | relaxed, bored aside; quiet |
| `rider/idle_2.wav` | Saddle sore. | relaxed, bored aside; quiet |
| `rider/idle_3.wav` | Easy, girl. | relaxed, bored aside; quiet |
| `rider/idle_4.wav` | Nothing to chase. | relaxed, bored aside; quiet |

### Rider: High ground (`high_ground`)

*When:* He, or a friend beside him, strikes down at a foe below.  
*Delivery:* pleased, shouted along the line

| File | Line | Delivery |
|---|---|---|
| `rider/high_ground_1.wav` | We have the slope! Ride down! | pleased, shouted along the line |
| `rider/high_ground_2.wav` | High ground! Good charging country! | pleased, shouted along the line |
| `rider/high_ground_3.wav` | Down on them! | pleased, shouted along the line |

### Rider: Low ground (`low_ground`)

*When:* Fighting uphill: struck from above, or striking up a slope.  
*Delivery:* strained, out of breath, shouted up at the captain

| File | Line | Delivery |
|---|---|---|
| `rider/low_ground_1.wav` | They're above us! Go round! | strained, out of breath, shouted up at the captain |
| `rider/low_ground_2.wav` | Uphill! Find a better way! | strained, out of breath, shouted up at the captain |
| `rider/low_ground_3.wav` | We need the higher ground! | strained, out of breath, shouted up at the captain |

### Rider: In the mud (`in_mud`)

*When:* Struck while in mud or swamp.  
*Delivery:* straining, one leg stuck; shouted

| File | Line | Delivery |
|---|---|---|
| `rider/in_mud_1.wav` | The horses are stuck! | straining, one leg stuck; shouted |
| `rider/in_mud_2.wav` | No gallop in this mud! | straining, one leg stuck; shouted |
| `rider/in_mud_3.wav` | Firm ground! Turn her! | straining, one leg stuck; shouted |

### Rider: In the water (`in_water`)

*When:* Struck or shot while wading.  
*Delivery:* gasping, cold, water round the legs; shouted

| File | Line | Delivery |
|---|---|---|
| `rider/in_water_1.wav` | Out of the river! Up the bank! | gasping, cold, water round the legs; shouted |
| `rider/in_water_2.wav` | She can't stand in this! | gasping, cold, water round the legs; shouted |
| `rider/in_water_3.wav` | Too deep! Pull out! | gasping, cold, water round the legs; shouted |

### Rider: Ambushed (`ambushed`)

*When:* Struck by men he had not seen among the trees.  
*Delivery:* shock; a sharp shout, turning

| File | Line | Delivery |
|---|---|---|
| `rider/ambushed_1.wav` | Riders in the trees! Wheel! | shock; a sharp shout, turning |
| `rider/ambushed_2.wav` | Ambush! Get clear! | shock; a sharp shout, turning |
| `rider/ambushed_3.wav` | They hid from us! | shock; a sharp shout, turning |

### Rider: Out of order (`disordered`)

*When:* His squad's formation is lost.  
*Delivery:* urgent, shouted at the men beside him

| File | Line | Delivery |
|---|---|---|
| `rider/disordered_1.wav` | Knee to knee! Close up! | urgent, shouted at the men beside him |
| `rider/disordered_2.wav` | We've lost our order! | urgent, shouted at the men beside him |
| `rider/disordered_3.wav` | Re-form! Re-form! | urgent, shouted at the men beside him |

### Rider: Standing firm (`standing_firm`)

*When:* Braced pikes, a square or a shield wall take the blow and hold.  
*Delivery:* fierce, teeth gritted, pushing back

| File | Line | Delivery |
|---|---|---|
| `rider/standing_firm_1.wav` | We hold! Steady the horses! | fierce, teeth gritted, pushing back |
| `rider/standing_firm_2.wav` | They broke on us! | fierce, teeth gritted, pushing back |
| `rider/standing_firm_3.wav` | Good lad. Stand. | fierce, teeth gritted, pushing back |

### Rider: No clear shot (`shot_blocked`)

*When:* A bowman holds his shot: friends are in the way.  
*Delivery:* annoyed, urgent; shouted at a friend's back

| File | Line | Delivery |
|---|---|---|
| `rider/shot_blocked_1.wav` | Ours are in front of me! | annoyed, urgent; shouted at a friend's back |
| `rider/shot_blocked_2.wav` | Not through our own! | annoyed, urgent; shouted at a friend's back |
| `rider/shot_blocked_3.wav` | Clear the way! | annoyed, urgent; shouted at a friend's back |

### Rider: Hurt (`pain`)

*When:* Struck and hurt, still standing: a grunt or a cry.  
*Delivery:* short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch

| File | Line | Delivery |
|---|---|---|
| `rider/pain_1.wav` | Agh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `rider/pain_2.wav` | Hah... hit! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `rider/pain_3.wav` | Ungh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `rider/pain_4.wav` | Argh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |

### Rider: Death cry (`death`)

*When:* Killed: a scream, or a last grunt as he goes down.  
*Delivery:* a real scream or a last grunt, falling away; 0.5-1.2 s; full voice

| File | Line | Delivery |
|---|---|---|
| `rider/death_1.wav` | Aaaagh! | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `rider/death_2.wav` | Uhh... (falling from the saddle) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `rider/death_3.wav` | Nooo! | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `rider/death_4.wav` | Agh... (dying) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |

### Rider: Shot dead (`death_moan`)

*When:* Killed by an arrow: a short, choking moan.  
*Delivery:* short, choked, as if the breath were cut off; 0.4-0.8 s; quieter

| File | Line | Delivery |
|---|---|---|
| `rider/death_moan_1.wav` | Hukk... (choking) | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |
| `rider/death_moan_2.wav` | Ohh... | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |
| `rider/death_moan_3.wav` | Ghh... (gurgling) | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |

## Hero (`hero`): 113 lines

*Used by:* Heroes.  
*Casting:* The lord or lady at the army's head: noble, commanding, warm with his own men and iron with the foe. One actor; the enemy's heroes play the same lines pitched darker.

### Hero: Selected (`selected`)

*When:* The player picks him (or his squad).  
*Delivery:* alert, ready; at speaking volume, as if the captain just turned to him

| File | Line | Delivery |
|---|---|---|
| `hero/selected_1.wav` | I am here. | alert, ready; at speaking volume, as if the captain just turned to him |
| `hero/selected_2.wav` | Speak. | alert, ready; at speaking volume, as if the captain just turned to him |
| `hero/selected_3.wav` | My blade is ready. | alert, ready; at speaking volume, as if the captain just turned to him |
| `hero/selected_4.wav` | Command me. | alert, ready; at speaking volume, as if the captain just turned to him |
| `hero/selected_5.wav` | What would you have? | alert, ready; at speaking volume, as if the captain just turned to him |

### Hero: Move ordered (`move`)

*When:* Acknowledging a march order.  
*Delivery:* brisk acknowledgement, already moving; clipped

| File | Line | Delivery |
|---|---|---|
| `hero/move_1.wav` | I go. | brisk acknowledgement, already moving; clipped |
| `hero/move_2.wav` | Follow me. | brisk acknowledgement, already moving; clipped |
| `hero/move_3.wav` | As you will. | brisk acknowledgement, already moving; clipped |
| `hero/move_4.wav` | On, together. | brisk acknowledgement, already moving; clipped |
| `hero/move_5.wav` | Onward. | brisk acknowledgement, already moving; clipped |

### Hero: Attack ordered (`attack`)

*When:* Acknowledging an order to attack.  
*Delivery:* eager, aggressive; raised voice

| File | Line | Delivery |
|---|---|---|
| `hero/attack_1.wav` | Face me! | eager, aggressive; raised voice |
| `hero/attack_2.wav` | For Illyria! | eager, aggressive; raised voice |
| `hero/attack_3.wav` | With me! | eager, aggressive; raised voice |
| `hero/attack_4.wav` | Strike them down! | eager, aggressive; raised voice |
| `hero/attack_5.wav` | Have at you! | eager, aggressive; raised voice |

### Hero: Charge (`charge`)

*When:* Charging: ordered, or riders breaking into the gallop.  
*Delivery:* shouted over battle, full chest, rising

| File | Line | Delivery |
|---|---|---|
| `hero/charge_1.wav` | Charge! With me! | shouted over battle, full chest, rising |
| `hero/charge_2.wav` | For honour! | shouted over battle, full chest, rising |
| `hero/charge_3.wav` | Into them, all of you! | shouted over battle, full chest, rising |

### Hero: Incoming charge (`charge_seen`)

*When:* Horse thundering down on them.  
*Delivery:* urgent warning shout, alarmed

| File | Line | Delivery |
|---|---|---|
| `hero/charge_seen_1.wav` | Horse! Brace, behind me! | urgent warning shout, alarmed |
| `hero/charge_seen_2.wav` | Let them come! | urgent warning shout, alarmed |
| `hero/charge_seen_3.wav` | Stand with me! | urgent warning shout, alarmed |

### Hero: Hero rallies (`hero_rally`)

*When:* A hero's rally call to wavering or broken troops.  
*Delivery:* heroic roar over battle, inspiring

| File | Line | Delivery |
|---|---|---|
| `hero/hero_rally_1.wav` | Rally to me! | heroic roar over battle, inspiring |
| `hero/hero_rally_2.wav` | Stand with me! We are not beaten! | heroic roar over battle, inspiring |
| `hero/hero_rally_3.wav` | Back to the line! I am with you! | heroic roar over battle, inspiring |
| `hero/hero_rally_4.wav` | Look at me! Not at them! | heroic roar over battle, inspiring |

### Hero: Our hero fell (`hero_fell`)

*When:* Their own hero cut down near them.  
*Delivery:* stricken, disbelieving shout

| File | Line | Delivery |
|---|---|---|
| `hero/hero_fell_1.wav` | No! My brother in arms! | stricken, disbelieving shout |
| `hero/hero_fell_2.wav` | A lord has fallen! | stricken, disbelieving shout |
| `hero/hero_fell_3.wav` | He is down! Avenge him! | stricken, disbelieving shout |

### Hero: Enemy hero fell (`enemy_hero_fell`)

*When:* The enemy's hero cut down.  
*Delivery:* triumphant shout over battle

| File | Line | Delivery |
|---|---|---|
| `hero/enemy_hero_fell_1.wav` | Their champion falls! | triumphant shout over battle |
| `hero/enemy_hero_fell_2.wav` | So ends their lord! | triumphant shout over battle |
| `hero/enemy_hero_fell_3.wav` | Their leader is dead! Press on! | triumphant shout over battle |

### Hero: Friend killed (`friend_killed`)

*When:* A comrade killed beside him.  
*Delivery:* shocked, grieving cry; short

| File | Line | Delivery |
|---|---|---|
| `hero/friend_killed_1.wav` | You'll be avenged! | shocked, grieving cry; short |
| `hero/friend_killed_2.wav` | Another good man lost. | shocked, grieving cry; short |
| `hero/friend_killed_3.wav` | Curse them! | shocked, grieving cry; short |

### Hero: First kill (`kill`)

*When:* His first kill of the battle.  
*Delivery:* grim, surprised satisfaction; mid-effort

| File | Line | Delivery |
|---|---|---|
| `hero/kill_1.wav` | Yield to none! | grim, surprised satisfaction; mid-effort |
| `hero/kill_2.wav` | Fall! | grim, surprised satisfaction; mid-effort |
| `hero/kill_3.wav` | One less. | grim, surprised satisfaction; mid-effort |
| `hero/kill_4.wav` | Begone! | grim, surprised satisfaction; mid-effort |

### Hero: Veteran's kill (`vet_kill`)

*When:* A veteran's kill: a taunt.  
*Delivery:* cold taunt, contemptuous; spoken to the fallen

| File | Line | Delivery |
|---|---|---|
| `hero/vet_kill_1.wav` | Who's next? | cold taunt, contemptuous; spoken to the fallen |
| `hero/vet_kill_2.wav` | You were warned. | cold taunt, contemptuous; spoken to the fallen |
| `hero/vet_kill_3.wav` | Unworthy. | cold taunt, contemptuous; spoken to the fallen |
| `hero/vet_kill_4.wav` | Kneel. | cold taunt, contemptuous; spoken to the fallen |

### Hero: Promoted (`promoted`)

*When:* Rank up (a hero: level up).  
*Delivery:* proud, grim pleasure; low

| File | Line | Delivery |
|---|---|---|
| `hero/promoted_1.wav` | I grow stronger. | proud, grim pleasure; low |
| `hero/promoted_2.wav` | My blade remembers. | proud, grim pleasure; low |
| `hero/promoted_3.wav` | None can stand before me now. | proud, grim pleasure; low |

### Hero: Badly wounded (`wounded`)

*When:* Down to a third of his strength.  
*Delivery:* pained grunt with words; through gritted teeth

| File | Line | Delivery |
|---|---|---|
| `hero/wounded_1.wav` | It is nothing! | pained grunt with words; through gritted teeth |
| `hero/wounded_2.wav` | I still stand! | pained grunt with words; through gritted teeth |
| `hero/wounded_3.wav` | Ugh... not yet! | pained grunt with words; through gritted teeth |

### Hero: Under arrow fire (`arrow_fire`)

*When:* Arrows falling on them.  
*Delivery:* urgent warning, ducking; shouted

| File | Line | Delivery |
|---|---|---|
| `hero/arrow_fire_1.wav` | Arrows! Shields! | urgent warning, ducking; shouted |
| `hero/arrow_fire_2.wav` | Cover! | urgent warning, ducking; shouted |
| `hero/arrow_fire_3.wav` | Their bows! | urgent warning, ducking; shouted |

### Hero: Flanked (`flanked`)

*When:* Struck from the side or behind.  
*Delivery:* alarmed shout, turning round

| File | Line | Delivery |
|---|---|---|
| `hero/flanked_1.wav` | Behind me! | alarmed shout, turning round |
| `hero/flanked_2.wav` | Turn! They flank us! | alarmed shout, turning round |
| `hero/flanked_3.wav` | Cowards, from behind! | alarmed shout, turning round |

### Hero: Call for help (`call_help`)

*When:* His squad is in trouble (outnumbered, flanked, wavering, shot at, its lord down) and calls to its friends.  
*Delivery:* urgent shout across the field, carrying

| File | Line | Delivery |
|---|---|---|
| `hero/call_help_1.wav` | To me! To your lord! | urgent shout across the field, carrying |
| `hero/call_help_2.wav` | I am pressed! Rally here! | urgent shout across the field, carrying |
| `hero/call_help_3.wav` | Stand by me, all who can! | urgent shout across the field, carrying |

### Hero: Answering (`answering`)

*When:* His squad goes to the help of one that called.  
*Delivery:* loud and steady, called back across the field

| File | Line | Delivery |
|---|---|---|
| `hero/answering_1.wav` | I am with you! | loud and steady, called back across the field |
| `hero/answering_2.wav` | Hold, I come! | loud and steady, called back across the field |
| `hero/answering_3.wav` | Stand, help is here! | loud and steady, called back across the field |

### Hero: Friendly fire (`friendly_fire`)

*When:* Hit by his own side's arrows or bombs.  
*Delivery:* angry shout back over the shoulder

| File | Line | Delivery |
|---|---|---|
| `hero/friendly_fire_1.wav` | Hold your fire! | angry shout back over the shoulder |
| `hero/friendly_fire_2.wav` | Watch your aim! | angry shout back over the shoulder |
| `hero/friendly_fire_3.wav` | Not at me, fools! | angry shout back over the shoulder |

### Hero: Gate broken (`gate_broken`)

*When:* The gate gives way.  
*Delivery:* jubilant (attackers) shout over battle

| File | Line | Delivery |
|---|---|---|
| `hero/gate_broken_1.wav` | The gate is broken! Take the town! | jubilant (attackers) shout over battle |
| `hero/gate_broken_2.wav` | Through, all of you! | jubilant (attackers) shout over battle |
| `hero/gate_broken_3.wav` | The way is open! | jubilant (attackers) shout over battle |

### Hero: Enemy sighted (`enemy_sighted`)

*When:* First contact with the enemy.  
*Delivery:* sharp warning call, carrying

| File | Line | Delivery |
|---|---|---|
| `hero/enemy_sighted_1.wav` | There. The enemy. | sharp warning call, carrying |
| `hero/enemy_sighted_2.wav` | They come. | sharp warning call, carrying |
| `hero/enemy_sighted_3.wav` | Make ready! | sharp warning call, carrying |

### Hero: Victory (`victory`)

*When:* The battle is won.  
*Delivery:* exhausted cheer, then pride; loud

| File | Line | Delivery |
|---|---|---|
| `hero/victory_1.wav` | Victory! The day is ours! | exhausted cheer, then pride; loud |
| `hero/victory_2.wav` | Well fought, all of you. | exhausted cheer, then pride; loud |
| `hero/victory_3.wav` | Illyria stands! | exhausted cheer, then pride; loud |

### Hero: Defeat (`defeat`)

*When:* The battle is lost.  
*Delivery:* broken, quiet despair

| File | Line | Delivery |
|---|---|---|
| `hero/defeat_1.wav` | Retreat... save who you can. | broken, quiet despair |
| `hero/defeat_2.wav` | This is not the end. | broken, quiet despair |
| `hero/defeat_3.wav` | We are beaten... | broken, quiet despair |

### Hero: Idle chatter (`idle`)

*When:* Rare, when nothing has happened for a while.  
*Delivery:* relaxed, bored aside; quiet

| File | Line | Delivery |
|---|---|---|
| `hero/idle_1.wav` | Patience. | relaxed, bored aside; quiet |
| `hero/idle_2.wav` | The waiting is the worst. | relaxed, bored aside; quiet |
| `hero/idle_3.wav` | I have seen too many wars. | relaxed, bored aside; quiet |
| `hero/idle_4.wav` | Stay sharp. | relaxed, bored aside; quiet |

### Hero: High ground (`high_ground`)

*When:* He, or a friend beside him, strikes down at a foe below.  
*Delivery:* pleased, shouted along the line

| File | Line | Delivery |
|---|---|---|
| `hero/high_ground_1.wav` | We have the high ground! Use it! | pleased, shouted along the line |
| `hero/high_ground_2.wav` | Let them climb to us! | pleased, shouted along the line |
| `hero/high_ground_3.wav` | The hill is ours! Keep it! | pleased, shouted along the line |

### Hero: Low ground (`low_ground`)

*When:* Fighting uphill: struck from above, or striking up a slope.  
*Delivery:* strained, out of breath, shouted up at the captain

| File | Line | Delivery |
|---|---|---|
| `hero/low_ground_1.wav` | We need higher ground! | strained, out of breath, shouted up at the captain |
| `hero/low_ground_2.wav` | They hold the height! Take it! | strained, out of breath, shouted up at the captain |
| `hero/low_ground_3.wav` | Do not fight them from below! | strained, out of breath, shouted up at the captain |

### Hero: In the mud (`in_mud`)

*When:* Struck while in mud or swamp.  
*Delivery:* straining, one leg stuck; shouted

| File | Line | Delivery |
|---|---|---|
| `hero/in_mud_1.wav` | This mud will bury us! Move! | straining, one leg stuck; shouted |
| `hero/in_mud_2.wav` | Firm ground! Follow me! | straining, one leg stuck; shouted |
| `hero/in_mud_3.wav` | Get out of the mire! | straining, one leg stuck; shouted |

### Hero: In the water (`in_water`)

*When:* Struck or shot while wading.  
*Delivery:* gasping, cold, water round the legs; shouted

| File | Line | Delivery |
|---|---|---|
| `hero/in_water_1.wav` | Out of the water! To the bank! | gasping, cold, water round the legs; shouted |
| `hero/in_water_2.wav` | Not here! Not in the river! | gasping, cold, water round the legs; shouted |
| `hero/in_water_3.wav` | Cross! Do not stop to fight! | gasping, cold, water round the legs; shouted |

### Hero: Ambushed (`ambushed`)

*When:* Struck by men he had not seen among the trees.  
*Delivery:* shock; a sharp shout, turning

| File | Line | Delivery |
|---|---|---|
| `hero/ambushed_1.wav` | Ambush! To me! | shock; a sharp shout, turning |
| `hero/ambushed_2.wav` | The trees! Turn and face them! | shock; a sharp shout, turning |
| `hero/ambushed_3.wav` | So that's where they were. | shock; a sharp shout, turning |

### Hero: Out of order (`disordered`)

*When:* His squad's formation is lost.  
*Delivery:* urgent, shouted at the men beside him

| File | Line | Delivery |
|---|---|---|
| `hero/disordered_1.wav` | Hold your ranks! | urgent, shouted at the men beside him |
| `hero/disordered_2.wav` | Close the line! On me! | urgent, shouted at the men beside him |
| `hero/disordered_3.wav` | Order! Keep your order! | urgent, shouted at the men beside him |

### Hero: Standing firm (`standing_firm`)

*When:* Braced pikes, a square or a shield wall take the blow and hold.  
*Delivery:* fierce, teeth gritted, pushing back

| File | Line | Delivery |
|---|---|---|
| `hero/standing_firm_1.wav` | Well stood! Well stood! | fierce, teeth gritted, pushing back |
| `hero/standing_firm_2.wav` | See? They cannot break us! | fierce, teeth gritted, pushing back |
| `hero/standing_firm_3.wav` | Hold! They are failing! | fierce, teeth gritted, pushing back |

### Hero: No clear shot (`shot_blocked`)

*When:* A bowman holds his shot: friends are in the way.  
*Delivery:* annoyed, urgent; shouted at a friend's back

| File | Line | Delivery |
|---|---|---|
| `hero/shot_blocked_1.wav` | Hold! Our men are there! | annoyed, urgent; shouted at a friend's back |
| `hero/shot_blocked_2.wav` | Not through our own! | annoyed, urgent; shouted at a friend's back |
| `hero/shot_blocked_3.wav` | Clear my way! | annoyed, urgent; shouted at a friend's back |

### Hero: Hurt (`pain`)

*When:* Struck and hurt, still standing: a grunt or a cry.  
*Delivery:* short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch

| File | Line | Delivery |
|---|---|---|
| `hero/pain_1.wav` | Hngh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `hero/pain_2.wav` | Argh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `hero/pain_3.wav` | Is that all? | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `hero/pain_4.wav` | Ugh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |

### Hero: Death cry (`death`)

*When:* Killed: a scream, or a last grunt as he goes down.  
*Delivery:* a real scream or a last grunt, falling away; 0.5-1.2 s; full voice

| File | Line | Delivery |
|---|---|---|
| `hero/death_1.wav` | Aaargh! | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `hero/death_2.wav` | Not... like this... | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `hero/death_3.wav` | Ugh... (falling) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |

### Hero: Shot dead (`death_moan`)

*When:* Killed by an arrow: a short, choking moan.  
*Delivery:* short, choked, as if the breath were cut off; 0.4-0.8 s; quieter

| File | Line | Delivery |
|---|---|---|
| `hero/death_moan_1.wav` | Hukk... (choking) | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |
| `hero/death_moan_2.wav` | Uhhh... | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |
| `hero/death_moan_3.wav` | Ghh... | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |

## Wizard (`wizard`): 125 lines

*Used by:* Wizards, Journeymen.  
*Casting:* An old scholar-mage and healer: measured, faintly eerie, a little proud. Speaks as if half his mind is elsewhere.

### Wizard: Selected (`selected`)

*When:* The player picks him (or his squad).  
*Delivery:* alert, ready; at speaking volume, as if the captain just turned to him

| File | Line | Delivery |
|---|---|---|
| `wizard/selected_1.wav` | Yes? | alert, ready; at speaking volume, as if the captain just turned to him |
| `wizard/selected_2.wav` | I am listening. | alert, ready; at speaking volume, as if the captain just turned to him |
| `wizard/selected_3.wav` | The stars are watching. | alert, ready; at speaking volume, as if the captain just turned to him |
| `wizard/selected_4.wav` | Speak, quickly. | alert, ready; at speaking volume, as if the captain just turned to him |
| `wizard/selected_5.wav` | Mm? | alert, ready; at speaking volume, as if the captain just turned to him |

### Wizard: Move ordered (`move`)

*When:* Acknowledging a march order.  
*Delivery:* brisk acknowledgement, already moving; clipped

| File | Line | Delivery |
|---|---|---|
| `wizard/move_1.wav` | If I must. | brisk acknowledgement, already moving; clipped |
| `wizard/move_2.wav` | I go. | brisk acknowledgement, already moving; clipped |
| `wizard/move_3.wav` | Walking. | brisk acknowledgement, already moving; clipped |
| `wizard/move_4.wav` | Very well. | brisk acknowledgement, already moving; clipped |
| `wizard/move_5.wav` | So be it. | brisk acknowledgement, already moving; clipped |

### Wizard: Attack ordered (`attack`)

*When:* Acknowledging an order to attack.  
*Delivery:* eager, aggressive; raised voice

| File | Line | Delivery |
|---|---|---|
| `wizard/attack_1.wav` | Burn! | eager, aggressive; raised voice |
| `wizard/attack_2.wav` | Feel my art! | eager, aggressive; raised voice |
| `wizard/attack_3.wav` | By the old words! | eager, aggressive; raised voice |
| `wizard/attack_4.wav` | Ashes! | eager, aggressive; raised voice |
| `wizard/attack_5.wav` | Begone! | eager, aggressive; raised voice |

### Wizard: Charge (`charge`)

*When:* Charging: ordered, or riders breaking into the gallop.  
*Delivery:* shouted over battle, full chest, rising

| File | Line | Delivery |
|---|---|---|
| `wizard/charge_1.wav` | Forward, then! | shouted over battle, full chest, rising |
| `wizard/charge_2.wav` | Into the fray! | shouted over battle, full chest, rising |
| `wizard/charge_3.wav` | Onward! | shouted over battle, full chest, rising |

### Wizard: Incoming charge (`charge_seen`)

*When:* Horse thundering down on them.  
*Delivery:* urgent warning shout, alarmed

| File | Line | Delivery |
|---|---|---|
| `wizard/charge_seen_1.wav` | Horsemen! Protect me! | urgent warning shout, alarmed |
| `wizard/charge_seen_2.wav` | Riders! | urgent warning shout, alarmed |
| `wizard/charge_seen_3.wav` | Guard the mages! | urgent warning shout, alarmed |

### Wizard: Hold the line! (`hold_line`)

*When:* A veteran's rally call to wavering friends nearby.  
*Delivery:* commanding bellow over battle, steady and fierce

| File | Line | Delivery |
|---|---|---|
| `wizard/hold_line_1.wav` | Hold! Do not break! | commanding bellow over battle, steady and fierce |
| `wizard/hold_line_2.wav` | Courage! Stand! | commanding bellow over battle, steady and fierce |
| `wizard/hold_line_3.wav` | Hold, by the light! | commanding bellow over battle, steady and fierce |

### Wizard: Rallied (`rallied`)

*When:* Turning back to the fight after breaking.  
*Delivery:* catching breath, regaining nerve; gruff, half ashamed

| File | Line | Delivery |
|---|---|---|
| `wizard/rallied_1.wav` | Breathe... breathe. | catching breath, regaining nerve; gruff, half ashamed |
| `wizard/rallied_2.wav` | Where was I? | catching breath, regaining nerve; gruff, half ashamed |
| `wizard/rallied_3.wav` | Back to work. | catching breath, regaining nerve; gruff, half ashamed |

### Wizard: Wavering (`wavering`)

*When:* Fear creeping in; morale low.  
*Delivery:* breathless, afraid; under the breath

| File | Line | Delivery |
|---|---|---|
| `wizard/wavering_1.wav` | This was not foreseen... | breathless, afraid; under the breath |
| `wizard/wavering_2.wav` | Too close... | breathless, afraid; under the breath |
| `wizard/wavering_3.wav` | I need distance... | breathless, afraid; under the breath |

### Wizard: Breaking (`breaking`)

*When:* Broken: dropping everything and running.  
*Delivery:* panicked scream, running, voice cracking

| File | Line | Delivery |
|---|---|---|
| `wizard/breaking_1.wav` | Flee! Flee! | panicked scream, running, voice cracking |
| `wizard/breaking_2.wav` | Not like this! | panicked scream, running, voice cracking |
| `wizard/breaking_3.wav` | Away, away! | panicked scream, running, voice cracking |

### Wizard: Our hero fell (`hero_fell`)

*When:* Their own hero cut down near them.  
*Delivery:* stricken, disbelieving shout

| File | Line | Delivery |
|---|---|---|
| `wizard/hero_fell_1.wav` | The lord is lost! | stricken, disbelieving shout |
| `wizard/hero_fell_2.wav` | Gods, no! | stricken, disbelieving shout |
| `wizard/hero_fell_3.wav` | He has fallen! | stricken, disbelieving shout |

### Wizard: Enemy hero fell (`enemy_hero_fell`)

*When:* The enemy's hero cut down.  
*Delivery:* triumphant shout over battle

| File | Line | Delivery |
|---|---|---|
| `wizard/enemy_hero_fell_1.wav` | Their champion is undone! | triumphant shout over battle |
| `wizard/enemy_hero_fell_2.wav` | As foretold! | triumphant shout over battle |
| `wizard/enemy_hero_fell_3.wav` | Their lord is dust! | triumphant shout over battle |

### Wizard: Friend killed (`friend_killed`)

*When:* A comrade killed beside him.  
*Delivery:* shocked, grieving cry; short

| File | Line | Delivery |
|---|---|---|
| `wizard/friend_killed_1.wav` | Too late for him. | shocked, grieving cry; short |
| `wizard/friend_killed_2.wav` | No! | shocked, grieving cry; short |
| `wizard/friend_killed_3.wav` | Death walks here. | shocked, grieving cry; short |

### Wizard: First kill (`kill`)

*When:* His first kill of the battle.  
*Delivery:* grim, surprised satisfaction; mid-effort

| File | Line | Delivery |
|---|---|---|
| `wizard/kill_1.wav` | Undone. | grim, surprised satisfaction; mid-effort |
| `wizard/kill_2.wav` | Dust. | grim, surprised satisfaction; mid-effort |
| `wizard/kill_3.wav` | So. | grim, surprised satisfaction; mid-effort |
| `wizard/kill_4.wav` | As it must be. | grim, surprised satisfaction; mid-effort |

### Wizard: Veteran's kill (`vet_kill`)

*When:* A veteran's kill: a taunt.  
*Delivery:* cold taunt, contemptuous; spoken to the fallen

| File | Line | Delivery |
|---|---|---|
| `wizard/vet_kill_1.wav` | Pitiful. | cold taunt, contemptuous; spoken to the fallen |
| `wizard/vet_kill_2.wav` | Burn. | cold taunt, contemptuous; spoken to the fallen |
| `wizard/vet_kill_3.wav` | Another fool. | cold taunt, contemptuous; spoken to the fallen |
| `wizard/vet_kill_4.wav` | Child's play. | cold taunt, contemptuous; spoken to the fallen |

### Wizard: Promoted (`promoted`)

*When:* Rank up (a hero: level up).  
*Delivery:* proud, grim pleasure; low

| File | Line | Delivery |
|---|---|---|
| `wizard/promoted_1.wav` | My power grows. | proud, grim pleasure; low |
| `wizard/promoted_2.wav` | I see more clearly now. | proud, grim pleasure; low |
| `wizard/promoted_3.wav` | The art obeys me. | proud, grim pleasure; low |

### Wizard: Badly wounded (`wounded`)

*When:* Down to a third of his strength.  
*Delivery:* pained grunt with words; through gritted teeth

| File | Line | Delivery |
|---|---|---|
| `wizard/wounded_1.wav` | I'm hurt... | pained grunt with words; through gritted teeth |
| `wizard/wounded_2.wav` | Ah! My robes! | pained grunt with words; through gritted teeth |
| `wizard/wounded_3.wav` | Need... a moment... | pained grunt with words; through gritted teeth |

### Wizard: Under arrow fire (`arrow_fire`)

*When:* Arrows falling on them.  
*Delivery:* urgent warning, ducking; shouted

| File | Line | Delivery |
|---|---|---|
| `wizard/arrow_fire_1.wav` | Arrows! | urgent warning, ducking; shouted |
| `wizard/arrow_fire_2.wav` | Shield me! | urgent warning, ducking; shouted |
| `wizard/arrow_fire_3.wav` | Down! | urgent warning, ducking; shouted |

### Wizard: Flanked (`flanked`)

*When:* Struck from the side or behind.  
*Delivery:* alarmed shout, turning round

| File | Line | Delivery |
|---|---|---|
| `wizard/flanked_1.wav` | Behind! | alarmed shout, turning round |
| `wizard/flanked_2.wav` | They're around us! | alarmed shout, turning round |
| `wizard/flanked_3.wav` | Guard my back! | alarmed shout, turning round |

### Wizard: Call for help (`call_help`)

*When:* His squad is in trouble (outnumbered, flanked, wavering, shot at, its lord down) and calls to its friends.  
*Delivery:* urgent shout across the field, carrying

| File | Line | Delivery |
|---|---|---|
| `wizard/call_help_1.wav` | Guard me! They are close! | urgent shout across the field, carrying |
| `wizard/call_help_2.wav` | Swords here, quickly! | urgent shout across the field, carrying |
| `wizard/call_help_3.wav` | I am no swordsman! Help! | urgent shout across the field, carrying |

### Wizard: Answering (`answering`)

*When:* His squad goes to the help of one that called.  
*Delivery:* loud and steady, called back across the field

| File | Line | Delivery |
|---|---|---|
| `wizard/answering_1.wav` | I come, hold them. | loud and steady, called back across the field |
| `wizard/answering_2.wav` | Help is at hand. | loud and steady, called back across the field |
| `wizard/answering_3.wav` | Stand a moment longer. | loud and steady, called back across the field |

### Wizard: Friendly fire (`friendly_fire`)

*When:* Hit by his own side's arrows or bombs.  
*Delivery:* angry shout back over the shoulder

| File | Line | Delivery |
|---|---|---|
| `wizard/friendly_fire_1.wav` | Watch where you aim! | angry shout back over the shoulder |
| `wizard/friendly_fire_2.wav` | I am on your side! | angry shout back over the shoulder |
| `wizard/friendly_fire_3.wav` | Careless! | angry shout back over the shoulder |

### Wizard: Healing (`healing`)

*When:* A healer mends a wounded friend.  
*Delivery:* calm, warm, murmured; close

| File | Line | Delivery |
|---|---|---|
| `wizard/healing_1.wav` | Be whole. | calm, warm, murmured; close |
| `wizard/healing_2.wav` | Rest easy. | calm, warm, murmured; close |
| `wizard/healing_3.wav` | There... there. | calm, warm, murmured; close |
| `wizard/healing_4.wav` | Mend. | calm, warm, murmured; close |

### Wizard: Gate broken (`gate_broken`)

*When:* The gate gives way.  
*Delivery:* jubilant (attackers) shout over battle

| File | Line | Delivery |
|---|---|---|
| `wizard/gate_broken_1.wav` | The gate is broken! | jubilant (attackers) shout over battle |
| `wizard/gate_broken_2.wav` | The way is open. | jubilant (attackers) shout over battle |
| `wizard/gate_broken_3.wav` | Through! | jubilant (attackers) shout over battle |

### Wizard: Enemy sighted (`enemy_sighted`)

*When:* First contact with the enemy.  
*Delivery:* sharp warning call, carrying

| File | Line | Delivery |
|---|---|---|
| `wizard/enemy_sighted_1.wav` | I sense them. | sharp warning call, carrying |
| `wizard/enemy_sighted_2.wav` | They are near. | sharp warning call, carrying |
| `wizard/enemy_sighted_3.wav` | Enemies, there. | sharp warning call, carrying |

### Wizard: Victory (`victory`)

*When:* The battle is won.  
*Delivery:* exhausted cheer, then pride; loud

| File | Line | Delivery |
|---|---|---|
| `wizard/victory_1.wav` | As foreseen. | exhausted cheer, then pride; loud |
| `wizard/victory_2.wav` | Victory. | exhausted cheer, then pride; loud |
| `wizard/victory_3.wav` | The light prevails. | exhausted cheer, then pride; loud |

### Wizard: Defeat (`defeat`)

*When:* The battle is lost.  
*Delivery:* broken, quiet despair

| File | Line | Delivery |
|---|---|---|
| `wizard/defeat_1.wav` | All is lost. | broken, quiet despair |
| `wizard/defeat_2.wav` | The stars lied. | broken, quiet despair |
| `wizard/defeat_3.wav` | Fly, fly... | broken, quiet despair |

### Wizard: Idle chatter (`idle`)

*When:* Rare, when nothing has happened for a while.  
*Delivery:* relaxed, bored aside; quiet

| File | Line | Delivery |
|---|---|---|
| `wizard/idle_1.wav` | Hmm... fascinating. | relaxed, bored aside; quiet |
| `wizard/idle_2.wav` | I should be reading. | relaxed, bored aside; quiet |
| `wizard/idle_3.wav` | Do you hear that? | relaxed, bored aside; quiet |
| `wizard/idle_4.wav` | The air tastes of rain. | relaxed, bored aside; quiet |

### Wizard: High ground (`high_ground`)

*When:* He, or a friend beside him, strikes down at a foe below.  
*Delivery:* pleased, shouted along the line

| File | Line | Delivery |
|---|---|---|
| `wizard/high_ground_1.wav` | A fine height. They will regret it. | pleased, shouted along the line |
| `wizard/high_ground_2.wav` | We stand above them. Good. | pleased, shouted along the line |
| `wizard/high_ground_3.wav` | The hill favours us. | pleased, shouted along the line |

### Wizard: Low ground (`low_ground`)

*When:* Fighting uphill: struck from above, or striking up a slope.  
*Delivery:* strained, out of breath, shouted up at the captain

| File | Line | Delivery |
|---|---|---|
| `wizard/low_ground_1.wav` | They stand above us. Unwise. | strained, out of breath, shouted up at the captain |
| `wizard/low_ground_2.wav` | We need higher ground! | strained, out of breath, shouted up at the captain |
| `wizard/low_ground_3.wav` | I cannot work from down here! | strained, out of breath, shouted up at the captain |

### Wizard: In the mud (`in_mud`)

*When:* Struck while in mud or swamp.  
*Delivery:* straining, one leg stuck; shouted

| File | Line | Delivery |
|---|---|---|
| `wizard/in_mud_1.wav` | The mud has hold of me! | straining, one leg stuck; shouted |
| `wizard/in_mud_2.wav` | This ground is no friend! | straining, one leg stuck; shouted |
| `wizard/in_mud_3.wav` | Somebody pull me out! | straining, one leg stuck; shouted |

### Wizard: In the water (`in_water`)

*When:* Struck or shot while wading.  
*Delivery:* gasping, cold, water round the legs; shouted

| File | Line | Delivery |
|---|---|---|
| `wizard/in_water_1.wav` | The water smothers the fire! | gasping, cold, water round the legs; shouted |
| `wizard/in_water_2.wav` | Out of the river! Quickly! | gasping, cold, water round the legs; shouted |
| `wizard/in_water_3.wav` | My robes! Get me out! | gasping, cold, water round the legs; shouted |

### Wizard: Ambushed (`ambushed`)

*When:* Struck by men he had not seen among the trees.  
*Delivery:* shock; a sharp shout, turning

| File | Line | Delivery |
|---|---|---|
| `wizard/ambushed_1.wav` | The trees had eyes! | shock; a sharp shout, turning |
| `wizard/ambushed_2.wav` | Ambush! I should have felt it! | shock; a sharp shout, turning |
| `wizard/ambushed_3.wav` | They were hidden there! | shock; a sharp shout, turning |

### Wizard: Out of order (`disordered`)

*When:* His squad's formation is lost.  
*Delivery:* urgent, shouted at the men beside him

| File | Line | Delivery |
|---|---|---|
| `wizard/disordered_1.wav` | You are scattering! Come back! | urgent, shouted at the men beside him |
| `wizard/disordered_2.wav` | Stand together, fools! | urgent, shouted at the men beside him |
| `wizard/disordered_3.wav` | The pattern is broken! | urgent, shouted at the men beside him |

### Wizard: Standing firm (`standing_firm`)

*When:* Braced pikes, a square or a shield wall take the blow and hold.  
*Delivery:* fierce, teeth gritted, pushing back

| File | Line | Delivery |
|---|---|---|
| `wizard/standing_firm_1.wav` | It holds. It holds! | fierce, teeth gritted, pushing back |
| `wizard/standing_firm_2.wav` | They break like water. | fierce, teeth gritted, pushing back |
| `wizard/standing_firm_3.wav` | Unmoved. | fierce, teeth gritted, pushing back |

### Wizard: No clear shot (`shot_blocked`)

*When:* A bowman holds his shot: friends are in the way.  
*Delivery:* annoyed, urgent; shouted at a friend's back

| File | Line | Delivery |
|---|---|---|
| `wizard/shot_blocked_1.wav` | I will burn our own! | annoyed, urgent; shouted at a friend's back |
| `wizard/shot_blocked_2.wav` | Stand aside! | annoyed, urgent; shouted at a friend's back |
| `wizard/shot_blocked_3.wav` | Friends! I dare not! | annoyed, urgent; shouted at a friend's back |

### Wizard: Hurt (`pain`)

*When:* Struck and hurt, still standing: a grunt or a cry.  
*Delivery:* short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch

| File | Line | Delivery |
|---|---|---|
| `wizard/pain_1.wav` | Ah! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `wizard/pain_2.wav` | Oh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `wizard/pain_3.wav` | Ngh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |

### Wizard: Death cry (`death`)

*When:* Killed: a scream, or a last grunt as he goes down.  
*Delivery:* a real scream or a last grunt, falling away; 0.5-1.2 s; full voice

| File | Line | Delivery |
|---|---|---|
| `wizard/death_1.wav` | Aaah! | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `wizard/death_2.wav` | Ohh... (dying) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `wizard/death_3.wav` | Nnno... | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `wizard/death_4.wav` | Aaieee! | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |

### Wizard: Shot dead (`death_moan`)

*When:* Killed by an arrow: a short, choking moan.  
*Delivery:* short, choked, as if the breath were cut off; 0.4-0.8 s; quieter

| File | Line | Delivery |
|---|---|---|
| `wizard/death_moan_1.wav` | Hhk... (choking) | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |
| `wizard/death_moan_2.wav` | Ohh... | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |
| `wizard/death_moan_3.wav` | Ghh... | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |

## Berserker (`berserker`): 121 lines

*Used by:* Berserkers.  
*Casting:* A wild northman, half-mad with battle joy: hoarse, laughing, shouting. Little patience for orders.

### Berserker: Selected (`selected`)

*When:* The player picks him (or his squad).  
*Delivery:* alert, ready; at speaking volume, as if the captain just turned to him

| File | Line | Delivery |
|---|---|---|
| `berserker/selected_1.wav` | WHAT? | alert, ready; at speaking volume, as if the captain just turned to him |
| `berserker/selected_2.wav` | Fight now? | alert, ready; at speaking volume, as if the captain just turned to him |
| `berserker/selected_3.wav` | Grr. | alert, ready; at speaking volume, as if the captain just turned to him |
| `berserker/selected_4.wav` | Who dies? | alert, ready; at speaking volume, as if the captain just turned to him |
| `berserker/selected_5.wav` | Speak! | alert, ready; at speaking volume, as if the captain just turned to him |

### Berserker: Move ordered (`move`)

*When:* Acknowledging a march order.  
*Delivery:* brisk acknowledgement, already moving; clipped

| File | Line | Delivery |
|---|---|---|
| `berserker/move_1.wav` | Hrr. Fine. | brisk acknowledgement, already moving; clipped |
| `berserker/move_2.wav` | Run! | brisk acknowledgement, already moving; clipped |
| `berserker/move_3.wav` | Going! | brisk acknowledgement, already moving; clipped |
| `berserker/move_4.wav` | Bah! | brisk acknowledgement, already moving; clipped |
| `berserker/move_5.wav` | Faster! | brisk acknowledgement, already moving; clipped |

### Berserker: Attack ordered (`attack`)

*When:* Acknowledging an order to attack.  
*Delivery:* eager, aggressive; raised voice

| File | Line | Delivery |
|---|---|---|
| `berserker/attack_1.wav` | BLOOD! | eager, aggressive; raised voice |
| `berserker/attack_2.wav` | Kill! Kill! | eager, aggressive; raised voice |
| `berserker/attack_3.wav` | Haaaa! | eager, aggressive; raised voice |
| `berserker/attack_4.wav` | Rip them! | eager, aggressive; raised voice |
| `berserker/attack_5.wav` | Mine! | eager, aggressive; raised voice |

### Berserker: Charge (`charge`)

*When:* Charging: ordered, or riders breaking into the gallop.  
*Delivery:* shouted over battle, full chest, rising

| File | Line | Delivery |
|---|---|---|
| `berserker/charge_1.wav` | RAAAAH! | shouted over battle, full chest, rising |
| `berserker/charge_2.wav` | Blood and fire! | shouted over battle, full chest, rising |
| `berserker/charge_3.wav` | KILL THEM ALL! | shouted over battle, full chest, rising |

### Berserker: Incoming charge (`charge_seen`)

*When:* Horse thundering down on them.  
*Delivery:* urgent warning shout, alarmed

| File | Line | Delivery |
|---|---|---|
| `berserker/charge_seen_1.wav` | Horses! Good, more meat! | urgent warning shout, alarmed |
| `berserker/charge_seen_2.wav` | Come on then! | urgent warning shout, alarmed |
| `berserker/charge_seen_3.wav` | Hah! Riders! | urgent warning shout, alarmed |

### Berserker: Hold the line! (`hold_line`)

*When:* A veteran's rally call to wavering friends nearby.  
*Delivery:* commanding bellow over battle, steady and fierce

| File | Line | Delivery |
|---|---|---|
| `berserker/hold_line_1.wav` | Stand and bleed! | commanding bellow over battle, steady and fierce |
| `berserker/hold_line_2.wav` | Nobody runs! Fight! | commanding bellow over battle, steady and fierce |
| `berserker/hold_line_3.wav` | Hold, cowards! | commanding bellow over battle, steady and fierce |

### Berserker: Rallied (`rallied`)

*When:* Turning back to the fight after breaking.  
*Delivery:* catching breath, regaining nerve; gruff, half ashamed

| File | Line | Delivery |
|---|---|---|
| `berserker/rallied_1.wav` | Grr. Again! | catching breath, regaining nerve; gruff, half ashamed |
| `berserker/rallied_2.wav` | More! | catching breath, regaining nerve; gruff, half ashamed |
| `berserker/rallied_3.wav` | I'm back! Haha! | catching breath, regaining nerve; gruff, half ashamed |

### Berserker: Wavering (`wavering`)

*When:* Fear creeping in; morale low.  
*Delivery:* breathless, afraid; under the breath

| File | Line | Delivery |
|---|---|---|
| `berserker/wavering_1.wav` | Hrr... hrr... | breathless, afraid; under the breath |
| `berserker/wavering_2.wav` | Too many... ha... ha... | breathless, afraid; under the breath |
| `berserker/wavering_3.wav` | Blood in my eyes... | breathless, afraid; under the breath |

### Berserker: Breaking (`breaking`)

*When:* Broken: dropping everything and running.  
*Delivery:* panicked scream, running, voice cracking

| File | Line | Delivery |
|---|---|---|
| `berserker/breaking_1.wav` | Aaagh! Away! | panicked scream, running, voice cracking |
| `berserker/breaking_2.wav` | Run! Run! | panicked scream, running, voice cracking |
| `berserker/breaking_3.wav` | Not today! | panicked scream, running, voice cracking |

### Berserker: Our hero fell (`hero_fell`)

*When:* Their own hero cut down near them.  
*Delivery:* stricken, disbelieving shout

| File | Line | Delivery |
|---|---|---|
| `berserker/hero_fell_1.wav` | The chief! NO! | stricken, disbelieving shout |
| `berserker/hero_fell_2.wav` | Who did that? WHO? | stricken, disbelieving shout |
| `berserker/hero_fell_3.wav` | Avenge him! | stricken, disbelieving shout |

### Berserker: Enemy hero fell (`enemy_hero_fell`)

*When:* The enemy's hero cut down.  
*Delivery:* triumphant shout over battle

| File | Line | Delivery |
|---|---|---|
| `berserker/enemy_hero_fell_1.wav` | Their chief is meat! | triumphant shout over battle |
| `berserker/enemy_hero_fell_2.wav` | HAHA! Dead! | triumphant shout over battle |
| `berserker/enemy_hero_fell_3.wav` | Skull for my belt! | triumphant shout over battle |

### Berserker: Friend killed (`friend_killed`)

*When:* A comrade killed beside him.  
*Delivery:* shocked, grieving cry; short

| File | Line | Delivery |
|---|---|---|
| `berserker/friend_killed_1.wav` | Brother! I'll eat their hearts! | shocked, grieving cry; short |
| `berserker/friend_killed_2.wav` | Grrraah! | shocked, grieving cry; short |
| `berserker/friend_killed_3.wav` | Blood for blood! | shocked, grieving cry; short |

### Berserker: First kill (`kill`)

*When:* His first kill of the battle.  
*Delivery:* grim, surprised satisfaction; mid-effort

| File | Line | Delivery |
|---|---|---|
| `berserker/kill_1.wav` | HAHA! | grim, surprised satisfaction; mid-effort |
| `berserker/kill_2.wav` | Dead! | grim, surprised satisfaction; mid-effort |
| `berserker/kill_3.wav` | More! | grim, surprised satisfaction; mid-effort |
| `berserker/kill_4.wav` | Blood! | grim, surprised satisfaction; mid-effort |

### Berserker: Veteran's kill (`vet_kill`)

*When:* A veteran's kill: a taunt.  
*Delivery:* cold taunt, contemptuous; spoken to the fallen

| File | Line | Delivery |
|---|---|---|
| `berserker/vet_kill_1.wav` | Next! NEXT! | cold taunt, contemptuous; spoken to the fallen |
| `berserker/vet_kill_2.wav` | Weak! | cold taunt, contemptuous; spoken to the fallen |
| `berserker/vet_kill_3.wav` | Again! | cold taunt, contemptuous; spoken to the fallen |
| `berserker/vet_kill_4.wav` | Haha, too easy! | cold taunt, contemptuous; spoken to the fallen |

### Berserker: Promoted (`promoted`)

*When:* Rank up (a hero: level up).  
*Delivery:* proud, grim pleasure; low

| File | Line | Delivery |
|---|---|---|
| `berserker/promoted_1.wav` | I am the storm! | proud, grim pleasure; low |
| `berserker/promoted_2.wav` | More blood, more strength! | proud, grim pleasure; low |
| `berserker/promoted_3.wav` | Fear me! | proud, grim pleasure; low |

### Berserker: Badly wounded (`wounded`)

*When:* Down to a third of his strength.  
*Delivery:* pained grunt with words; through gritted teeth

| File | Line | Delivery |
|---|---|---|
| `berserker/wounded_1.wav` | Pain is good! | pained grunt with words; through gritted teeth |
| `berserker/wounded_2.wav` | Hah! More! | pained grunt with words; through gritted teeth |
| `berserker/wounded_3.wav` | I bleed! I LIKE IT! | pained grunt with words; through gritted teeth |

### Berserker: Under arrow fire (`arrow_fire`)

*When:* Arrows falling on them.  
*Delivery:* urgent warning, ducking; shouted

| File | Line | Delivery |
|---|---|---|
| `berserker/arrow_fire_1.wav` | Arrows? Ha! | urgent warning, ducking; shouted |
| `berserker/arrow_fire_2.wav` | Little sticks! | urgent warning, ducking; shouted |
| `berserker/arrow_fire_3.wav` | Cowards with bows! | urgent warning, ducking; shouted |

### Berserker: Flanked (`flanked`)

*When:* Struck from the side or behind.  
*Delivery:* alarmed shout, turning round

| File | Line | Delivery |
|---|---|---|
| `berserker/flanked_1.wav` | From behind? COWARDS! | alarmed shout, turning round |
| `berserker/flanked_2.wav` | Turn! Kill! | alarmed shout, turning round |
| `berserker/flanked_3.wav` | Behind! | alarmed shout, turning round |

### Berserker: Call for help (`call_help`)

*When:* His squad is in trouble (outnumbered, flanked, wavering, shot at, its lord down) and calls to its friends.  
*Delivery:* urgent shout across the field, carrying

| File | Line | Delivery |
|---|---|---|
| `berserker/call_help_1.wav` | More blades here! | urgent shout across the field, carrying |
| `berserker/call_help_2.wav` | Come and share the killing! | urgent shout across the field, carrying |
| `berserker/call_help_3.wav` | They are many! To us! | urgent shout across the field, carrying |

### Berserker: Answering (`answering`)

*When:* His squad goes to the help of one that called.  
*Delivery:* loud and steady, called back across the field

| File | Line | Delivery |
|---|---|---|
| `berserker/answering_1.wav` | Leave some for us! | loud and steady, called back across the field |
| `berserker/answering_2.wav` | We come running! | loud and steady, called back across the field |
| `berserker/answering_3.wav` | Aye, we come! | loud and steady, called back across the field |

### Berserker: Friendly fire (`friendly_fire`)

*When:* Hit by his own side's arrows or bombs.  
*Delivery:* angry shout back over the shoulder

| File | Line | Delivery |
|---|---|---|
| `berserker/friendly_fire_1.wav` | Who threw that?! | angry shout back over the shoulder |
| `berserker/friendly_fire_2.wav` | I'll kill you next! | angry shout back over the shoulder |
| `berserker/friendly_fire_3.wav` | Watch it! | angry shout back over the shoulder |

### Berserker: Gate broken (`gate_broken`)

*When:* The gate gives way.  
*Delivery:* jubilant (attackers) shout over battle

| File | Line | Delivery |
|---|---|---|
| `berserker/gate_broken_1.wav` | Door is dead! | jubilant (attackers) shout over battle |
| `berserker/gate_broken_2.wav` | In! In! | jubilant (attackers) shout over battle |
| `berserker/gate_broken_3.wav` | Smash! Haha! | jubilant (attackers) shout over battle |

### Berserker: Enemy sighted (`enemy_sighted`)

*When:* First contact with the enemy.  
*Delivery:* sharp warning call, carrying

| File | Line | Delivery |
|---|---|---|
| `berserker/enemy_sighted_1.wav` | Meat! | sharp warning call, carrying |
| `berserker/enemy_sighted_2.wav` | Enemies! Finally! | sharp warning call, carrying |
| `berserker/enemy_sighted_3.wav` | There! Kill! | sharp warning call, carrying |

### Berserker: Victory (`victory`)

*When:* The battle is won.  
*Delivery:* exhausted cheer, then pride; loud

| File | Line | Delivery |
|---|---|---|
| `berserker/victory_1.wav` | HAHAHA! | exhausted cheer, then pride; loud |
| `berserker/victory_2.wav` | More! Where are the rest? | exhausted cheer, then pride; loud |
| `berserker/victory_3.wav` | Victory! Blood! | exhausted cheer, then pride; loud |

### Berserker: Defeat (`defeat`)

*When:* The battle is lost.  
*Delivery:* broken, quiet despair

| File | Line | Delivery |
|---|---|---|
| `berserker/defeat_1.wav` | Bah... | broken, quiet despair |
| `berserker/defeat_2.wav` | Not... dead... yet... | broken, quiet despair |
| `berserker/defeat_3.wav` | Shame... | broken, quiet despair |

### Berserker: Idle chatter (`idle`)

*When:* Rare, when nothing has happened for a while.  
*Delivery:* relaxed, bored aside; quiet

| File | Line | Delivery |
|---|---|---|
| `berserker/idle_1.wav` | Bored. | relaxed, bored aside; quiet |
| `berserker/idle_2.wav` | When do we kill? | relaxed, bored aside; quiet |
| `berserker/idle_3.wav` | Hrrr... | relaxed, bored aside; quiet |
| `berserker/idle_4.wav` | Need a fight. | relaxed, bored aside; quiet |

### Berserker: High ground (`high_ground`)

*When:* He, or a friend beside him, strikes down at a foe below.  
*Delivery:* pleased, shouted along the line

| File | Line | Delivery |
|---|---|---|
| `berserker/high_ground_1.wav` | DOWN ON THEM! | pleased, shouted along the line |
| `berserker/high_ground_2.wav` | I SEE ALL OF YOU! | pleased, shouted along the line |
| `berserker/high_ground_3.wav` | JUMP! JUMP ON THEM! | pleased, shouted along the line |

### Berserker: Low ground (`low_ground`)

*When:* Fighting uphill: struck from above, or striking up a slope.  
*Delivery:* strained, out of breath, shouted up at the captain

| File | Line | Delivery |
|---|---|---|
| `berserker/low_ground_1.wav` | COME DOWN HERE! | strained, out of breath, shouted up at the captain |
| `berserker/low_ground_2.wav` | UP! UP THE HILL! | strained, out of breath, shouted up at the captain |
| `berserker/low_ground_3.wav` | I'LL PULL YOU DOWN! | strained, out of breath, shouted up at the captain |

### Berserker: In the mud (`in_mud`)

*When:* Struck while in mud or swamp.  
*Delivery:* straining, one leg stuck; shouted

| File | Line | Delivery |
|---|---|---|
| `berserker/in_mud_1.wav` | THE MUD BITES! | straining, one leg stuck; shouted |
| `berserker/in_mud_2.wav` | LET GO OF ME, MUD! | straining, one leg stuck; shouted |
| `berserker/in_mud_3.wav` | CRAWL! CRAWL AND KILL! | straining, one leg stuck; shouted |

### Berserker: In the water (`in_water`)

*When:* Struck or shot while wading.  
*Delivery:* gasping, cold, water round the legs; shouted

| File | Line | Delivery |
|---|---|---|
| `berserker/in_water_1.wav` | THE RIVER'S IN MY WAY! | gasping, cold, water round the legs; shouted |
| `berserker/in_water_2.wav` | OUT! OUT AND KILL! | gasping, cold, water round the legs; shouted |
| `berserker/in_water_3.wav` | I'LL DRINK IT DRY! | gasping, cold, water round the legs; shouted |

### Berserker: Ambushed (`ambushed`)

*When:* Struck by men he had not seen among the trees.  
*Delivery:* shock; a sharp shout, turning

| File | Line | Delivery |
|---|---|---|
| `berserker/ambushed_1.wav` | HIDING FROM ME? | shock; a sharp shout, turning |
| `berserker/ambushed_2.wav` | THE TREES! KILL THE TREES! | shock; a sharp shout, turning |
| `berserker/ambushed_3.wav` | AMBUSH? GOOD! | shock; a sharp shout, turning |

### Berserker: Out of order (`disordered`)

*When:* His squad's formation is lost.  
*Delivery:* urgent, shouted at the men beside him

| File | Line | Delivery |
|---|---|---|
| `berserker/disordered_1.wav` | WHO CARES WHERE I STAND! | urgent, shouted at the men beside him |
| `berserker/disordered_2.wav` | WHERE ARE THE REST OF YOU? | urgent, shouted at the men beside him |
| `berserker/disordered_3.wav` | TO ME! OR DON'T! | urgent, shouted at the men beside him |

### Berserker: Standing firm (`standing_firm`)

*When:* Braced pikes, a square or a shield wall take the blow and hold.  
*Delivery:* fierce, teeth gritted, pushing back

| File | Line | Delivery |
|---|---|---|
| `berserker/standing_firm_1.wav` | HIT ME AGAIN! | fierce, teeth gritted, pushing back |
| `berserker/standing_firm_2.wav` | THAT TICKLES! | fierce, teeth gritted, pushing back |
| `berserker/standing_firm_3.wav` | I DON'T MOVE! | fierce, teeth gritted, pushing back |

### Berserker: No clear shot (`shot_blocked`)

*When:* A bowman holds his shot: friends are in the way.  
*Delivery:* annoyed, urgent; shouted at a friend's back

| File | Line | Delivery |
|---|---|---|
| `berserker/shot_blocked_1.wav` | OUT OF MY WAY! | annoyed, urgent; shouted at a friend's back |
| `berserker/shot_blocked_2.wav` | MOVE OR I GO THROUGH YOU! | annoyed, urgent; shouted at a friend's back |
| `berserker/shot_blocked_3.wav` | WHOSE HEAD IS THAT? | annoyed, urgent; shouted at a friend's back |

### Berserker: Hurt (`pain`)

*When:* Struck and hurt, still standing: a grunt or a cry.  
*Delivery:* short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch

| File | Line | Delivery |
|---|---|---|
| `berserker/pain_1.wav` | Raargh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `berserker/pain_2.wav` | Hah! More! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `berserker/pain_3.wav` | Grraah! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `berserker/pain_4.wav` | Hrrgh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |

### Berserker: Death cry (`death`)

*When:* Killed: a scream, or a last grunt as he goes down.  
*Delivery:* a real scream or a last grunt, falling away; 0.5-1.2 s; full voice

| File | Line | Delivery |
|---|---|---|
| `berserker/death_1.wav` | Raaaargh! (dying roar) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `berserker/death_2.wav` | Ha... ha... (dying) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `berserker/death_3.wav` | Graaah! | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |

### Berserker: Shot dead (`death_moan`)

*When:* Killed by an arrow: a short, choking moan.  
*Delivery:* short, choked, as if the breath were cut off; 0.4-0.8 s; quieter

| File | Line | Delivery |
|---|---|---|
| `berserker/death_moan_1.wav` | Hrrk... (choking) | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |
| `berserker/death_moan_2.wav` | Grrr... (a dying growl) | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |
| `berserker/death_moan_3.wav` | Ghh... | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |

## Archon (`archon`): 120 lines

*Used by:* Archons.  
*Casting:* A winged warrior of the heavens: calm, resonant, unearthly, never hurried. Record dry; the page adds no reverb.

### Archon: Selected (`selected`)

*When:* The player picks him (or his squad).  
*Delivery:* alert, ready; at speaking volume, as if the captain just turned to him

| File | Line | Delivery |
|---|---|---|
| `archon/selected_1.wav` | We hear. | alert, ready; at speaking volume, as if the captain just turned to him |
| `archon/selected_2.wav` | Speak, mortal. | alert, ready; at speaking volume, as if the captain just turned to him |
| `archon/selected_3.wav` | We are here. | alert, ready; at speaking volume, as if the captain just turned to him |
| `archon/selected_4.wav` | Command. | alert, ready; at speaking volume, as if the captain just turned to him |
| `archon/selected_5.wav` | Yes. | alert, ready; at speaking volume, as if the captain just turned to him |

### Archon: Move ordered (`move`)

*When:* Acknowledging a march order.  
*Delivery:* brisk acknowledgement, already moving; clipped

| File | Line | Delivery |
|---|---|---|
| `archon/move_1.wav` | We go. | brisk acknowledgement, already moving; clipped |
| `archon/move_2.wav` | On wings. | brisk acknowledgement, already moving; clipped |
| `archon/move_3.wav` | It is done. | brisk acknowledgement, already moving; clipped |
| `archon/move_4.wav` | We fly. | brisk acknowledgement, already moving; clipped |
| `archon/move_5.wav` | So be it. | brisk acknowledgement, already moving; clipped |

### Archon: Attack ordered (`attack`)

*When:* Acknowledging an order to attack.  
*Delivery:* eager, aggressive; raised voice

| File | Line | Delivery |
|---|---|---|
| `archon/attack_1.wav` | Be judged. | eager, aggressive; raised voice |
| `archon/attack_2.wav` | Fall before the light. | eager, aggressive; raised voice |
| `archon/attack_3.wav` | Strike! | eager, aggressive; raised voice |
| `archon/attack_4.wav` | Smite them. | eager, aggressive; raised voice |
| `archon/attack_5.wav` | The light comes. | eager, aggressive; raised voice |

### Archon: Charge (`charge`)

*When:* Charging: ordered, or riders breaking into the gallop.  
*Delivery:* shouted over battle, full chest, rising

| File | Line | Delivery |
|---|---|---|
| `archon/charge_1.wav` | Descend! | shouted over battle, full chest, rising |
| `archon/charge_2.wav` | For the light! | shouted over battle, full chest, rising |
| `archon/charge_3.wav` | Strike as one! | shouted over battle, full chest, rising |

### Archon: Incoming charge (`charge_seen`)

*When:* Horse thundering down on them.  
*Delivery:* urgent warning shout, alarmed

| File | Line | Delivery |
|---|---|---|
| `archon/charge_seen_1.wav` | Riders below. | urgent warning shout, alarmed |
| `archon/charge_seen_2.wav` | They come at us. | urgent warning shout, alarmed |
| `archon/charge_seen_3.wav` | Stand firm. | urgent warning shout, alarmed |

### Archon: Hold the line! (`hold_line`)

*When:* A veteran's rally call to wavering friends nearby.  
*Delivery:* commanding bellow over battle, steady and fierce

| File | Line | Delivery |
|---|---|---|
| `archon/hold_line_1.wav` | Be not afraid! | commanding bellow over battle, steady and fierce |
| `archon/hold_line_2.wav` | Stand in the light! | commanding bellow over battle, steady and fierce |
| `archon/hold_line_3.wav` | Hold, children! | commanding bellow over battle, steady and fierce |

### Archon: Rallied (`rallied`)

*When:* Turning back to the fight after breaking.  
*Delivery:* catching breath, regaining nerve; gruff, half ashamed

| File | Line | Delivery |
|---|---|---|
| `archon/rallied_1.wav` | We return. | catching breath, regaining nerve; gruff, half ashamed |
| `archon/rallied_2.wav` | Fear has passed. | catching breath, regaining nerve; gruff, half ashamed |
| `archon/rallied_3.wav` | Again. | catching breath, regaining nerve; gruff, half ashamed |

### Archon: Wavering (`wavering`)

*When:* Fear creeping in; morale low.  
*Delivery:* breathless, afraid; under the breath

| File | Line | Delivery |
|---|---|---|
| `archon/wavering_1.wav` | The dark is strong here... | breathless, afraid; under the breath |
| `archon/wavering_2.wav` | We falter... | breathless, afraid; under the breath |
| `archon/wavering_3.wav` | Light, sustain us... | breathless, afraid; under the breath |

### Archon: Breaking (`breaking`)

*When:* Broken: dropping everything and running.  
*Delivery:* panicked scream, running, voice cracking

| File | Line | Delivery |
|---|---|---|
| `archon/breaking_1.wav` | Withdraw! | panicked scream, running, voice cracking |
| `archon/breaking_2.wav` | To the heavens! | panicked scream, running, voice cracking |
| `archon/breaking_3.wav` | We cannot stay! | panicked scream, running, voice cracking |

### Archon: Our hero fell (`hero_fell`)

*When:* Their own hero cut down near them.  
*Delivery:* stricken, disbelieving shout

| File | Line | Delivery |
|---|---|---|
| `archon/hero_fell_1.wav` | A bright soul is gone. | stricken, disbelieving shout |
| `archon/hero_fell_2.wav` | The lord has fallen. | stricken, disbelieving shout |
| `archon/hero_fell_3.wav` | Mourn him. | stricken, disbelieving shout |

### Archon: Enemy hero fell (`enemy_hero_fell`)

*When:* The enemy's hero cut down.  
*Delivery:* triumphant shout over battle

| File | Line | Delivery |
|---|---|---|
| `archon/enemy_hero_fell_1.wav` | Their darkness ends. | triumphant shout over battle |
| `archon/enemy_hero_fell_2.wav` | Judged and fallen. | triumphant shout over battle |
| `archon/enemy_hero_fell_3.wav` | So falls the wicked. | triumphant shout over battle |

### Archon: Friend killed (`friend_killed`)

*When:* A comrade killed beside him.  
*Delivery:* shocked, grieving cry; short

| File | Line | Delivery |
|---|---|---|
| `archon/friend_killed_1.wav` | A light goes out. | shocked, grieving cry; short |
| `archon/friend_killed_2.wav` | Rest now. | shocked, grieving cry; short |
| `archon/friend_killed_3.wav` | Fallen. | shocked, grieving cry; short |

### Archon: First kill (`kill`)

*When:* His first kill of the battle.  
*Delivery:* grim, surprised satisfaction; mid-effort

| File | Line | Delivery |
|---|---|---|
| `archon/kill_1.wav` | Judged. | grim, surprised satisfaction; mid-effort |
| `archon/kill_2.wav` | Begone. | grim, surprised satisfaction; mid-effort |
| `archon/kill_3.wav` | It ends. | grim, surprised satisfaction; mid-effort |
| `archon/kill_4.wav` | Fall. | grim, surprised satisfaction; mid-effort |

### Archon: Veteran's kill (`vet_kill`)

*When:* A veteran's kill: a taunt.  
*Delivery:* cold taunt, contemptuous; spoken to the fallen

| File | Line | Delivery |
|---|---|---|
| `archon/vet_kill_1.wav` | Unworthy. | cold taunt, contemptuous; spoken to the fallen |
| `archon/vet_kill_2.wav` | Another shadow. | cold taunt, contemptuous; spoken to the fallen |
| `archon/vet_kill_3.wav` | As it was written. | cold taunt, contemptuous; spoken to the fallen |
| `archon/vet_kill_4.wav` | Dust. | cold taunt, contemptuous; spoken to the fallen |

### Archon: Promoted (`promoted`)

*When:* Rank up (a hero: level up).  
*Delivery:* proud, grim pleasure; low

| File | Line | Delivery |
|---|---|---|
| `archon/promoted_1.wav` | We shine brighter. | proud, grim pleasure; low |
| `archon/promoted_2.wav` | Our light grows. | proud, grim pleasure; low |
| `archon/promoted_3.wav` | Glory. | proud, grim pleasure; low |

### Archon: Badly wounded (`wounded`)

*When:* Down to a third of his strength.  
*Delivery:* pained grunt with words; through gritted teeth

| File | Line | Delivery |
|---|---|---|
| `archon/wounded_1.wav` | We are wounded. | pained grunt with words; through gritted teeth |
| `archon/wounded_2.wav` | The light dims... | pained grunt with words; through gritted teeth |
| `archon/wounded_3.wav` | Pain... | pained grunt with words; through gritted teeth |

### Archon: Under arrow fire (`arrow_fire`)

*When:* Arrows falling on them.  
*Delivery:* urgent warning, ducking; shouted

| File | Line | Delivery |
|---|---|---|
| `archon/arrow_fire_1.wav` | Arrows rise. | urgent warning, ducking; shouted |
| `archon/arrow_fire_2.wav` | Their bows. | urgent warning, ducking; shouted |
| `archon/arrow_fire_3.wav` | Beware the arrows. | urgent warning, ducking; shouted |

### Archon: Flanked (`flanked`)

*When:* Struck from the side or behind.  
*Delivery:* alarmed shout, turning round

| File | Line | Delivery |
|---|---|---|
| `archon/flanked_1.wav` | Behind us. | alarmed shout, turning round |
| `archon/flanked_2.wav` | They circle. | alarmed shout, turning round |
| `archon/flanked_3.wav` | Turn. | alarmed shout, turning round |

### Archon: Call for help (`call_help`)

*When:* His squad is in trouble (outnumbered, flanked, wavering, shot at, its lord down) and calls to its friends.  
*Delivery:* urgent shout across the field, carrying

| File | Line | Delivery |
|---|---|---|
| `archon/call_help_1.wav` | Aid us, brothers. | urgent shout across the field, carrying |
| `archon/call_help_2.wav` | The host is pressed. | urgent shout across the field, carrying |
| `archon/call_help_3.wav` | Come to us. | urgent shout across the field, carrying |

### Archon: Answering (`answering`)

*When:* His squad goes to the help of one that called.  
*Delivery:* loud and steady, called back across the field

| File | Line | Delivery |
|---|---|---|
| `archon/answering_1.wav` | We come. | loud and steady, called back across the field |
| `archon/answering_2.wav` | Aid is here. | loud and steady, called back across the field |
| `archon/answering_3.wav` | Be steadfast, we come. | loud and steady, called back across the field |

### Archon: Friendly fire (`friendly_fire`)

*When:* Hit by his own side's arrows or bombs.  
*Delivery:* angry shout back over the shoulder

| File | Line | Delivery |
|---|---|---|
| `archon/friendly_fire_1.wav` | Hold your arrows. | angry shout back over the shoulder |
| `archon/friendly_fire_2.wav` | We are your allies! | angry shout back over the shoulder |
| `archon/friendly_fire_3.wav` | Careful, mortal. | angry shout back over the shoulder |

### Archon: Gate broken (`gate_broken`)

*When:* The gate gives way.  
*Delivery:* jubilant (attackers) shout over battle

| File | Line | Delivery |
|---|---|---|
| `archon/gate_broken_1.wav` | The gate is fallen. | jubilant (attackers) shout over battle |
| `archon/gate_broken_2.wav` | The way is open. | jubilant (attackers) shout over battle |
| `archon/gate_broken_3.wav` | Enter. | jubilant (attackers) shout over battle |

### Archon: Enemy sighted (`enemy_sighted`)

*When:* First contact with the enemy.  
*Delivery:* sharp warning call, carrying

| File | Line | Delivery |
|---|---|---|
| `archon/enemy_sighted_1.wav` | The enemy. | sharp warning call, carrying |
| `archon/enemy_sighted_2.wav` | We see them. | sharp warning call, carrying |
| `archon/enemy_sighted_3.wav` | Darkness approaches. | sharp warning call, carrying |

### Archon: Victory (`victory`)

*When:* The battle is won.  
*Delivery:* exhausted cheer, then pride; loud

| File | Line | Delivery |
|---|---|---|
| `archon/victory_1.wav` | The light prevails. | exhausted cheer, then pride; loud |
| `archon/victory_2.wav` | It is finished. | exhausted cheer, then pride; loud |
| `archon/victory_3.wav` | Glory to the heavens. | exhausted cheer, then pride; loud |

### Archon: Defeat (`defeat`)

*When:* The battle is lost.  
*Delivery:* broken, quiet despair

| File | Line | Delivery |
|---|---|---|
| `archon/defeat_1.wav` | The dark has won this day. | broken, quiet despair |
| `archon/defeat_2.wav` | We must leave. | broken, quiet despair |
| `archon/defeat_3.wav` | Forgive us. | broken, quiet despair |

### Archon: Idle chatter (`idle`)

*When:* Rare, when nothing has happened for a while.  
*Delivery:* relaxed, bored aside; quiet

| File | Line | Delivery |
|---|---|---|
| `archon/idle_1.wav` | The wind is clean up here. | relaxed, bored aside; quiet |
| `archon/idle_2.wav` | We wait. | relaxed, bored aside; quiet |
| `archon/idle_3.wav` | All is still. | relaxed, bored aside; quiet |
| `archon/idle_4.wav` | Patience, mortal. | relaxed, bored aside; quiet |

### Archon: High ground (`high_ground`)

*When:* He, or a friend beside him, strikes down at a foe below.  
*Delivery:* pleased, shouted along the line

| File | Line | Delivery |
|---|---|---|
| `archon/high_ground_1.wav` | The height is ours. | pleased, shouted along the line |
| `archon/high_ground_2.wav` | We look down on them. | pleased, shouted along the line |
| `archon/high_ground_3.wav` | They climb to their judgement. | pleased, shouted along the line |

### Archon: Low ground (`low_ground`)

*When:* Fighting uphill: struck from above, or striking up a slope.  
*Delivery:* strained, out of breath, shouted up at the captain

| File | Line | Delivery |
|---|---|---|
| `archon/low_ground_1.wav` | They stand above us. | strained, out of breath, shouted up at the captain |
| `archon/low_ground_2.wav` | We must rise higher. | strained, out of breath, shouted up at the captain |
| `archon/low_ground_3.wav` | Take the height. | strained, out of breath, shouted up at the captain |

### Archon: In the mud (`in_mud`)

*When:* Struck while in mud or swamp.  
*Delivery:* straining, one leg stuck; shouted

| File | Line | Delivery |
|---|---|---|
| `archon/in_mud_1.wav` | The earth clings. | straining, one leg stuck; shouted |
| `archon/in_mud_2.wav` | Rise out of the mire. | straining, one leg stuck; shouted |
| `archon/in_mud_3.wav` | This ground is unclean. | straining, one leg stuck; shouted |

### Archon: In the water (`in_water`)

*When:* Struck or shot while wading.  
*Delivery:* gasping, cold, water round the legs; shouted

| File | Line | Delivery |
|---|---|---|
| `archon/in_water_1.wav` | Leave the water. | gasping, cold, water round the legs; shouted |
| `archon/in_water_2.wav` | The river drags at us. | gasping, cold, water round the legs; shouted |
| `archon/in_water_3.wav` | To the bank. | gasping, cold, water round the legs; shouted |

### Archon: Ambushed (`ambushed`)

*When:* Struck by men he had not seen among the trees.  
*Delivery:* shock; a sharp shout, turning

| File | Line | Delivery |
|---|---|---|
| `archon/ambushed_1.wav` | They hid from the light. | shock; a sharp shout, turning |
| `archon/ambushed_2.wav` | Ambush. Turn. | shock; a sharp shout, turning |
| `archon/ambushed_3.wav` | The trees concealed them. | shock; a sharp shout, turning |

### Archon: Out of order (`disordered`)

*When:* His squad's formation is lost.  
*Delivery:* urgent, shouted at the men beside him

| File | Line | Delivery |
|---|---|---|
| `archon/disordered_1.wav` | Restore the line. | urgent, shouted at the men beside him |
| `archon/disordered_2.wav` | We are scattered. | urgent, shouted at the men beside him |
| `archon/disordered_3.wav` | Stand as one. | urgent, shouted at the men beside him |

### Archon: Standing firm (`standing_firm`)

*When:* Braced pikes, a square or a shield wall take the blow and hold.  
*Delivery:* fierce, teeth gritted, pushing back

| File | Line | Delivery |
|---|---|---|
| `archon/standing_firm_1.wav` | We do not yield. | fierce, teeth gritted, pushing back |
| `archon/standing_firm_2.wav` | They break upon us. | fierce, teeth gritted, pushing back |
| `archon/standing_firm_3.wav` | Unshaken. | fierce, teeth gritted, pushing back |

### Archon: No clear shot (`shot_blocked`)

*When:* A bowman holds his shot: friends are in the way.  
*Delivery:* annoyed, urgent; shouted at a friend's back

| File | Line | Delivery |
|---|---|---|
| `archon/shot_blocked_1.wav` | Our own stand there. | annoyed, urgent; shouted at a friend's back |
| `archon/shot_blocked_2.wav` | I will not strike them. | annoyed, urgent; shouted at a friend's back |
| `archon/shot_blocked_3.wav` | Clear the way. | annoyed, urgent; shouted at a friend's back |

### Archon: Hurt (`pain`)

*When:* Struck and hurt, still standing: a grunt or a cry.  
*Delivery:* short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch

| File | Line | Delivery |
|---|---|---|
| `archon/pain_1.wav` | Ah! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `archon/pain_2.wav` | Hnn! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `archon/pain_3.wav` | Oh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |

### Archon: Death cry (`death`)

*When:* Killed: a scream, or a last grunt as he goes down.  
*Delivery:* a real scream or a last grunt, falling away; 0.5-1.2 s; full voice

| File | Line | Delivery |
|---|---|---|
| `archon/death_1.wav` | Aaaah! (a ringing cry) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `archon/death_2.wav` | Ohh... (fading) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `archon/death_3.wav` | Aaah! | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |

### Archon: Shot dead (`death_moan`)

*When:* Killed by an arrow: a short, choking moan.  
*Delivery:* short, choked, as if the breath were cut off; 0.4-0.8 s; quieter

| File | Line | Delivery |
|---|---|---|
| `archon/death_moan_1.wav` | Hhk... | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |
| `archon/death_moan_2.wav` | Ohh... (fading) | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |
| `archon/death_moan_3.wav` | Ah... | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |

## Engine crew (`engine`): 58 lines

*Used by:* Catapult.  
*Casting:* A siege engineer shouting to his crew: practical, sweaty, effortful. Falls back to the Soldier voice for the rest.
  
*Anything not listed here is said in the `soldier` voice.*

### Engine crew: Selected (`selected`)

*When:* The player picks him (or his squad).  
*Delivery:* alert, ready; at speaking volume, as if the captain just turned to him

| File | Line | Delivery |
|---|---|---|
| `engine/selected_1.wav` | Crew ready. | alert, ready; at speaking volume, as if the captain just turned to him |
| `engine/selected_2.wav` | Engine standing. | alert, ready; at speaking volume, as if the captain just turned to him |
| `engine/selected_3.wav` | Aye, sir? | alert, ready; at speaking volume, as if the captain just turned to him |
| `engine/selected_4.wav` | Loaded and waiting. | alert, ready; at speaking volume, as if the captain just turned to him |
| `engine/selected_5.wav` | Yes? | alert, ready; at speaking volume, as if the captain just turned to him |

### Engine crew: Move ordered (`move`)

*When:* Acknowledging a march order.  
*Delivery:* brisk acknowledgement, already moving; clipped

| File | Line | Delivery |
|---|---|---|
| `engine/move_1.wav` | Heave! Moving! | brisk acknowledgement, already moving; clipped |
| `engine/move_2.wav` | Push, lads! | brisk acknowledgement, already moving; clipped |
| `engine/move_3.wav` | Slowly does it. | brisk acknowledgement, already moving; clipped |
| `engine/move_4.wav` | Rolling. | brisk acknowledgement, already moving; clipped |
| `engine/move_5.wav` | On the way. | brisk acknowledgement, already moving; clipped |

### Engine crew: Attack ordered (`attack`)

*When:* Acknowledging an order to attack.  
*Delivery:* eager, aggressive; raised voice

| File | Line | Delivery |
|---|---|---|
| `engine/attack_1.wav` | Range it! | eager, aggressive; raised voice |
| `engine/attack_2.wav` | Wind her up! | eager, aggressive; raised voice |
| `engine/attack_3.wav` | Target sighted! | eager, aggressive; raised voice |
| `engine/attack_4.wav` | Load! | eager, aggressive; raised voice |
| `engine/attack_5.wav` | Aim for the walls! | eager, aggressive; raised voice |

### Engine crew: Incoming charge (`charge_seen`)

*When:* Horse thundering down on them.  
*Delivery:* urgent warning shout, alarmed

| File | Line | Delivery |
|---|---|---|
| `engine/charge_seen_1.wav` | Horse! Guard the engine! | urgent warning shout, alarmed |
| `engine/charge_seen_2.wav` | Riders! Protect us! | urgent warning shout, alarmed |
| `engine/charge_seen_3.wav` | They're coming for the engine! | urgent warning shout, alarmed |

### Engine crew: Hold the line! (`hold_line`)

*When:* A veteran's rally call to wavering friends nearby.  
*Delivery:* commanding bellow over battle, steady and fierce

| File | Line | Delivery |
|---|---|---|
| `engine/hold_line_1.wav` | Stay at your posts! | commanding bellow over battle, steady and fierce |
| `engine/hold_line_2.wav` | Hold, crew! | commanding bellow over battle, steady and fierce |
| `engine/hold_line_3.wav` | Don't leave the engine! | commanding bellow over battle, steady and fierce |

### Engine crew: Rallied (`rallied`)

*When:* Turning back to the fight after breaking.  
*Delivery:* catching breath, regaining nerve; gruff, half ashamed

| File | Line | Delivery |
|---|---|---|
| `engine/rallied_1.wav` | Back to the engine. | catching breath, regaining nerve; gruff, half ashamed |
| `engine/rallied_2.wav` | Right. Load again. | catching breath, regaining nerve; gruff, half ashamed |
| `engine/rallied_3.wav` | Sorry, sir. | catching breath, regaining nerve; gruff, half ashamed |

### Engine crew: Wavering (`wavering`)

*When:* Fear creeping in; morale low.  
*Delivery:* breathless, afraid; under the breath

| File | Line | Delivery |
|---|---|---|
| `engine/wavering_1.wav` | We can't hold here... | breathless, afraid; under the breath |
| `engine/wavering_2.wav` | They're too close! | breathless, afraid; under the breath |
| `engine/wavering_3.wav` | No one to guard us... | breathless, afraid; under the breath |

### Engine crew: Breaking (`breaking`)

*When:* Broken: dropping everything and running.  
*Delivery:* panicked scream, running, voice cracking

| File | Line | Delivery |
|---|---|---|
| `engine/breaking_1.wav` | Leave it! Run! | panicked scream, running, voice cracking |
| `engine/breaking_2.wav` | Abandon the engine! | panicked scream, running, voice cracking |
| `engine/breaking_3.wav` | Run for it! | panicked scream, running, voice cracking |

### Engine crew: Friend killed (`friend_killed`)

*When:* A comrade killed beside him.  
*Delivery:* shocked, grieving cry; short

| File | Line | Delivery |
|---|---|---|
| `engine/friend_killed_1.wav` | We've lost a crewman! | shocked, grieving cry; short |
| `engine/friend_killed_2.wav` | No! | shocked, grieving cry; short |
| `engine/friend_killed_3.wav` | Who'll wind it now? | shocked, grieving cry; short |

### Engine crew: Badly wounded (`wounded`)

*When:* Down to a third of his strength.  
*Delivery:* pained grunt with words; through gritted teeth

| File | Line | Delivery |
|---|---|---|
| `engine/wounded_1.wav` | I'm hurt! | pained grunt with words; through gritted teeth |
| `engine/wounded_2.wav` | Ah! My hand! | pained grunt with words; through gritted teeth |
| `engine/wounded_3.wav` | Keep loading... | pained grunt with words; through gritted teeth |

### Engine crew: Under arrow fire (`arrow_fire`)

*When:* Arrows falling on them.  
*Delivery:* urgent warning, ducking; shouted

| File | Line | Delivery |
|---|---|---|
| `engine/arrow_fire_1.wav` | Arrows! Get under it! | urgent warning, ducking; shouted |
| `engine/arrow_fire_2.wav` | Cover! | urgent warning, ducking; shouted |
| `engine/arrow_fire_3.wav` | Incoming! | urgent warning, ducking; shouted |

### Engine crew: Flanked (`flanked`)

*When:* Struck from the side or behind.  
*Delivery:* alarmed shout, turning round

| File | Line | Delivery |
|---|---|---|
| `engine/flanked_1.wav` | Behind the engine! | alarmed shout, turning round |
| `engine/flanked_2.wav` | They're round us! | alarmed shout, turning round |
| `engine/flanked_3.wav` | Flank! | alarmed shout, turning round |

### Engine crew: Friendly fire (`friendly_fire`)

*When:* Hit by his own side's arrows or bombs.  
*Delivery:* angry shout back over the shoulder

| File | Line | Delivery |
|---|---|---|
| `engine/friendly_fire_1.wav` | Watch your aim! | angry shout back over the shoulder |
| `engine/friendly_fire_2.wav` | We're crewing this! | angry shout back over the shoulder |
| `engine/friendly_fire_3.wav` | Not us! | angry shout back over the shoulder |

### Engine crew: Engine looses (`engine_loose`)

*When:* The catapult throws a stone.  
*Delivery:* crew call, effortful as the arm swings

| File | Line | Delivery |
|---|---|---|
| `engine/engine_loose_1.wav` | Loose! | crew call, effortful as the arm swings |
| `engine/engine_loose_2.wav` | Away she goes! | crew call, effortful as the arm swings |
| `engine/engine_loose_3.wav` | Release! | crew call, effortful as the arm swings |
| `engine/engine_loose_4.wav` | Stand clear of the arm! | crew call, effortful as the arm swings |

### Engine crew: Hurt (`pain`)

*When:* Struck and hurt, still standing: a grunt or a cry.  
*Delivery:* short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch

| File | Line | Delivery |
|---|---|---|
| `engine/pain_1.wav` | Agh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `engine/pain_2.wav` | Ow! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `engine/pain_3.wav` | Ungh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |

### Engine crew: Death cry (`death`)

*When:* Killed: a scream, or a last grunt as he goes down.  
*Delivery:* a real scream or a last grunt, falling away; 0.5-1.2 s; full voice

| File | Line | Delivery |
|---|---|---|
| `engine/death_1.wav` | Aaargh! | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `engine/death_2.wav` | Ugh... (dying) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `engine/death_3.wav` | Aaagh! | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |

### Engine crew: Shot dead (`death_moan`)

*When:* Killed by an arrow: a short, choking moan.  
*Delivery:* short, choked, as if the breath were cut off; 0.4-0.8 s; quieter

| File | Line | Delivery |
|---|---|---|
| `engine/death_moan_1.wav` | Hukk... (choking) | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |
| `engine/death_moan_2.wav` | Uhhh... | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |
| `engine/death_moan_3.wav` | Ghh... | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |

## Brute (`brute`): 49 lines

*Used by:* Giants, Minotaurs.  
*Casting:* Huge creatures: deep grunts, bellows and the odd slow word. Record low and close, then it is pitched down further.

### Brute: Selected (`selected`)

*When:* The player picks him (or his squad).  
*Delivery:* short, curious; close to the mic; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `brute/selected_1.wav` | (deep grunt) Hm? | short, curious; close to the mic; non-verbal: no words; the text describes the sound |
| `brute/selected_2.wav` | (rumbling) Yes... | short, curious; close to the mic; non-verbal: no words; the text describes the sound |
| `brute/selected_3.wav` | (snort) | short, curious; close to the mic; non-verbal: no words; the text describes the sound |
| `brute/selected_4.wav` | (slow) Who... calls? | short, curious; close to the mic; non-verbal: no words; the text describes the sound |

### Brute: Move ordered (`move`)

*When:* Acknowledging a march order.  
*Delivery:* brief, effortful; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `brute/move_1.wav` | (grunt) Go. | brief, effortful; non-verbal: no words; the text describes the sound |
| `brute/move_2.wav` | (heavy exhale) | brief, effortful; non-verbal: no words; the text describes the sound |
| `brute/move_3.wav` | (rumble) Walk... | brief, effortful; non-verbal: no words; the text describes the sound |
| `brute/move_4.wav` | (snort, stomp) | brief, effortful; non-verbal: no words; the text describes the sound |

### Brute: Attack ordered (`attack`)

*When:* Acknowledging an order to attack.  
*Delivery:* aggressive, loud; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `brute/attack_1.wav` | (bellow) SMASH! | aggressive, loud; non-verbal: no words; the text describes the sound |
| `brute/attack_2.wav` | (roar) | aggressive, loud; non-verbal: no words; the text describes the sound |
| `brute/attack_3.wav` | (grunt) Crush! | aggressive, loud; non-verbal: no words; the text describes the sound |
| `brute/attack_4.wav` | (snarling bellow) | aggressive, loud; non-verbal: no words; the text describes the sound |

### Brute: Charge (`charge`)

*When:* Charging: ordered, or riders breaking into the gallop.  
*Delivery:* as loud as you dare, long; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `brute/charge_1.wav` | (thundering roar) | as loud as you dare, long; non-verbal: no words; the text describes the sound |
| `brute/charge_2.wav` | (bellow) RAAAH! | as loud as you dare, long; non-verbal: no words; the text describes the sound |
| `brute/charge_3.wav` | (snorting charge) | as loud as you dare, long; non-verbal: no words; the text describes the sound |

### Brute: Hold the line! (`hold_line`)

*When:* A veteran's rally call to wavering friends nearby.  
*Delivery:* commanding, carrying; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `brute/hold_line_1.wav` | (bellow) STAY! | commanding, carrying; non-verbal: no words; the text describes the sound |
| `brute/hold_line_2.wav` | (roar to the others) | commanding, carrying; non-verbal: no words; the text describes the sound |
| `brute/hold_line_3.wav` | (chest-beating roar) | commanding, carrying; non-verbal: no words; the text describes the sound |

### Brute: Rallied (`rallied`)

*When:* Turning back to the fight after breaking.  
*Delivery:* gathering itself, angry; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `brute/rallied_1.wav` | (angry snort) | gathering itself, angry; non-verbal: no words; the text describes the sound |
| `brute/rallied_2.wav` | (low growl, gathering) | gathering itself, angry; non-verbal: no words; the text describes the sound |
| `brute/rallied_3.wav` | (grunt) Again... | gathering itself, angry; non-verbal: no words; the text describes the sound |

### Brute: Wavering (`wavering`)

*When:* Fear creeping in; morale low.  
*Delivery:* uneasy, quiet; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `brute/wavering_1.wav` | (uneasy rumble) | uneasy, quiet; non-verbal: no words; the text describes the sound |
| `brute/wavering_2.wav` | (low whine) | uneasy, quiet; non-verbal: no words; the text describes the sound |
| `brute/wavering_3.wav` | (nervous snorting) | uneasy, quiet; non-verbal: no words; the text describes the sound |

### Brute: Breaking (`breaking`)

*When:* Broken: dropping everything and running.  
*Delivery:* panicked, high; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `brute/breaking_1.wav` | (frightened bellow) | panicked, high; non-verbal: no words; the text describes the sound |
| `brute/breaking_2.wav` | (howl of fear) | panicked, high; non-verbal: no words; the text describes the sound |
| `brute/breaking_3.wav` | (panicked roar) | panicked, high; non-verbal: no words; the text describes the sound |

### Brute: First kill (`kill`)

*When:* His first kill of the battle.  
*Delivery:* satisfied, short; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `brute/kill_1.wav` | (satisfied grunt) | satisfied, short; non-verbal: no words; the text describes the sound |
| `brute/kill_2.wav` | (roar) Ha! | satisfied, short; non-verbal: no words; the text describes the sound |
| `brute/kill_3.wav` | (snort) | satisfied, short; non-verbal: no words; the text describes the sound |
| `brute/kill_4.wav` | (rumbling laugh) | satisfied, short; non-verbal: no words; the text describes the sound |

### Brute: Badly wounded (`wounded`)

*When:* Down to a third of his strength.  
*Delivery:* pained; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `brute/wounded_1.wav` | (pained bellow) | pained; non-verbal: no words; the text describes the sound |
| `brute/wounded_2.wav` | (groan) | pained; non-verbal: no words; the text describes the sound |
| `brute/wounded_3.wav` | (hurt roar) | pained; non-verbal: no words; the text describes the sound |

### Brute: Enemy sighted (`enemy_sighted`)

*When:* First contact with the enemy.  
*Delivery:* suspicious, low; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `brute/enemy_sighted_1.wav` | (sniffing) ...Men. | suspicious, low; non-verbal: no words; the text describes the sound |
| `brute/enemy_sighted_2.wav` | (low rumble) | suspicious, low; non-verbal: no words; the text describes the sound |
| `brute/enemy_sighted_3.wav` | (snort, warning) | suspicious, low; non-verbal: no words; the text describes the sound |

### Brute: Victory (`victory`)

*When:* The battle is won.  
*Delivery:* triumphant, long; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `brute/victory_1.wav` | (triumphant roar) | triumphant, long; non-verbal: no words; the text describes the sound |
| `brute/victory_2.wav` | (chest-pounding bellow) | triumphant, long; non-verbal: no words; the text describes the sound |
| `brute/victory_3.wav` | (laughing rumble) | triumphant, long; non-verbal: no words; the text describes the sound |

### Brute: Idle chatter (`idle`)

*When:* Rare, when nothing has happened for a while.  
*Delivery:* relaxed, soft; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `brute/idle_1.wav` | (yawning rumble) | relaxed, soft; non-verbal: no words; the text describes the sound |
| `brute/idle_2.wav` | (scratching grunt) | relaxed, soft; non-verbal: no words; the text describes the sound |
| `brute/idle_3.wav` | (stomach rumble) | relaxed, soft; non-verbal: no words; the text describes the sound |

### Brute: Hurt (`pain`)

*When:* Struck and hurt, still standing: a grunt or a cry.  
*Delivery:* short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch

| File | Line | Delivery |
|---|---|---|
| `brute/pain_1.wav` | (a pained bellow) | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `brute/pain_2.wav` | (a grunting snarl) | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `brute/pain_3.wav` | (a short roar of pain) | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |

### Brute: Death cry (`death`)

*When:* Killed: a scream, or a last grunt as he goes down.  
*Delivery:* a real scream or a last grunt, falling away; 0.5-1.2 s; full voice

| File | Line | Delivery |
|---|---|---|
| `brute/death_1.wav` | (a long dying bellow) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `brute/death_2.wav` | (a groaning roar, falling) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `brute/death_3.wav` | (a final grunt) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |

## Undead (`undead`): 39 lines

*Used by:* Undead.  
*Casting:* The walking dead: moans, rattling breaths, dry hisses. Never words. Record breathy and hollow.

### Undead: Selected (`selected`)

*When:* The player picks him (or his squad).  
*Delivery:* short, curious; close to the mic; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `undead/selected_1.wav` | (hollow moan) | short, curious; close to the mic; non-verbal: no words; the text describes the sound |
| `undead/selected_2.wav` | (dry rattle) | short, curious; close to the mic; non-verbal: no words; the text describes the sound |
| `undead/selected_3.wav` | (rasping breath) | short, curious; close to the mic; non-verbal: no words; the text describes the sound |
| `undead/selected_4.wav` | (low groan) | short, curious; close to the mic; non-verbal: no words; the text describes the sound |

### Undead: Move ordered (`move`)

*When:* Acknowledging a march order.  
*Delivery:* brief, effortful; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `undead/move_1.wav` | (shuffling moan) | brief, effortful; non-verbal: no words; the text describes the sound |
| `undead/move_2.wav` | (hiss) | brief, effortful; non-verbal: no words; the text describes the sound |
| `undead/move_3.wav` | (rattling exhale) | brief, effortful; non-verbal: no words; the text describes the sound |
| `undead/move_4.wav` | (groan) | brief, effortful; non-verbal: no words; the text describes the sound |

### Undead: Attack ordered (`attack`)

*When:* Acknowledging an order to attack.  
*Delivery:* aggressive, loud; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `undead/attack_1.wav` | (rising wail) | aggressive, loud; non-verbal: no words; the text describes the sound |
| `undead/attack_2.wav` | (hungry moan) | aggressive, loud; non-verbal: no words; the text describes the sound |
| `undead/attack_3.wav` | (shriek) | aggressive, loud; non-verbal: no words; the text describes the sound |
| `undead/attack_4.wav` | (snarling rasp) | aggressive, loud; non-verbal: no words; the text describes the sound |

### Undead: Charge (`charge`)

*When:* Charging: ordered, or riders breaking into the gallop.  
*Delivery:* as loud as you dare, long; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `undead/charge_1.wav` | (chorus-like wail) | as loud as you dare, long; non-verbal: no words; the text describes the sound |
| `undead/charge_2.wav` | (screech) | as loud as you dare, long; non-verbal: no words; the text describes the sound |
| `undead/charge_3.wav` | (howling moan) | as loud as you dare, long; non-verbal: no words; the text describes the sound |

### Undead: First kill (`kill`)

*When:* His first kill of the battle.  
*Delivery:* satisfied, short; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `undead/kill_1.wav` | (satisfied hiss) | satisfied, short; non-verbal: no words; the text describes the sound |
| `undead/kill_2.wav` | (gurgling moan) | satisfied, short; non-verbal: no words; the text describes the sound |
| `undead/kill_3.wav` | (rattle) | satisfied, short; non-verbal: no words; the text describes the sound |
| `undead/kill_4.wav` | (sigh) | satisfied, short; non-verbal: no words; the text describes the sound |

### Undead: Badly wounded (`wounded`)

*When:* Down to a third of his strength.  
*Delivery:* pained; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `undead/wounded_1.wav` | (cracking groan) | pained; non-verbal: no words; the text describes the sound |
| `undead/wounded_2.wav` | (hiss) | pained; non-verbal: no words; the text describes the sound |
| `undead/wounded_3.wav` | (broken moan) | pained; non-verbal: no words; the text describes the sound |

### Undead: Victory (`victory`)

*When:* The battle is won.  
*Delivery:* triumphant, long; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `undead/victory_1.wav` | (long eerie moan) | triumphant, long; non-verbal: no words; the text describes the sound |
| `undead/victory_2.wav` | (whispering hiss) | triumphant, long; non-verbal: no words; the text describes the sound |
| `undead/victory_3.wav` | (rattling sigh) | triumphant, long; non-verbal: no words; the text describes the sound |

### Undead: Idle chatter (`idle`)

*When:* Rare, when nothing has happened for a while.  
*Delivery:* relaxed, soft; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `undead/idle_1.wav` | (distant moan) | relaxed, soft; non-verbal: no words; the text describes the sound |
| `undead/idle_2.wav` | (dry creak) | relaxed, soft; non-verbal: no words; the text describes the sound |
| `undead/idle_3.wav` | (whisper, unintelligible) | relaxed, soft; non-verbal: no words; the text describes the sound |

### Undead: Hurt (`pain`)

*When:* Struck and hurt, still standing: a grunt or a cry.  
*Delivery:* short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch

| File | Line | Delivery |
|---|---|---|
| `undead/pain_1.wav` | (dry crack, hiss) | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `undead/pain_2.wav` | (rattled snarl) | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `undead/pain_3.wav` | (breathless rasp) | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `undead/pain_4.wav` | (jaw clack, gasp) | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |

### Undead: Death cry (`death`)

*When:* Killed: a scream, or a last grunt as he goes down.  
*Delivery:* a real scream or a last grunt, falling away; 0.5-1.2 s; full voice

| File | Line | Delivery |
|---|---|---|
| `undead/death_1.wav` | (last breath leaving) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `undead/death_2.wav` | (falling rattle) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `undead/death_3.wav` | (long dry sigh) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `undead/death_4.wav` | (cut-off groan) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |

### Undead: Undead groan (`groan`)

*When:* The walking dead, idly: a groan, a click of the jaw.  
*Delivery:* slow, hollow, from deep in the throat; jaw clicks are welcome; 1-2 s

| File | Line | Delivery |
|---|---|---|
| `undead/groan_1.wav` | (hollow groan) | slow, hollow, from deep in the throat; jaw clicks are welcome; 1-2 s |
| `undead/groan_2.wav` | (low dry moan) | slow, hollow, from deep in the throat; jaw clicks are welcome; 1-2 s |
| `undead/groan_3.wav` | (slow rasp) | slow, hollow, from deep in the throat; jaw clicks are welcome; 1-2 s |

## Fiend (`fiend`): 46 lines

*Used by:* Devils, Demons.  
*Casting:* Devils and demons: snarls, hissing laughter, guttural roars. No words. Record harsh, then pitched down.

### Fiend: Selected (`selected`)

*When:* The player picks him (or his squad).  
*Delivery:* short, curious; close to the mic; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `fiend/selected_1.wav` | (hissing laugh) | short, curious; close to the mic; non-verbal: no words; the text describes the sound |
| `fiend/selected_2.wav` | (low snarl) | short, curious; close to the mic; non-verbal: no words; the text describes the sound |
| `fiend/selected_3.wav` | (guttural purr) | short, curious; close to the mic; non-verbal: no words; the text describes the sound |
| `fiend/selected_4.wav` | (crackling breath) | short, curious; close to the mic; non-verbal: no words; the text describes the sound |

### Fiend: Move ordered (`move`)

*When:* Acknowledging a march order.  
*Delivery:* brief, effortful; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `fiend/move_1.wav` | (snarl) | brief, effortful; non-verbal: no words; the text describes the sound |
| `fiend/move_2.wav` | (hiss) | brief, effortful; non-verbal: no words; the text describes the sound |
| `fiend/move_3.wav` | (grunting chuckle) | brief, effortful; non-verbal: no words; the text describes the sound |
| `fiend/move_4.wav` | (wings and growl) | brief, effortful; non-verbal: no words; the text describes the sound |

### Fiend: Attack ordered (`attack`)

*When:* Acknowledging an order to attack.  
*Delivery:* aggressive, loud; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `fiend/attack_1.wav` | (shrieking roar) | aggressive, loud; non-verbal: no words; the text describes the sound |
| `fiend/attack_2.wav` | (snarl) | aggressive, loud; non-verbal: no words; the text describes the sound |
| `fiend/attack_3.wav` | (howl) | aggressive, loud; non-verbal: no words; the text describes the sound |
| `fiend/attack_4.wav` | (cackling roar) | aggressive, loud; non-verbal: no words; the text describes the sound |

### Fiend: Charge (`charge`)

*When:* Charging: ordered, or riders breaking into the gallop.  
*Delivery:* as loud as you dare, long; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `fiend/charge_1.wav` | (hellish roar) | as loud as you dare, long; non-verbal: no words; the text describes the sound |
| `fiend/charge_2.wav` | (screech) | as loud as you dare, long; non-verbal: no words; the text describes the sound |
| `fiend/charge_3.wav` | (bellowing snarl) | as loud as you dare, long; non-verbal: no words; the text describes the sound |

### Fiend: Hold the line! (`hold_line`)

*When:* A veteran's rally call to wavering friends nearby.  
*Delivery:* commanding, carrying; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `fiend/hold_line_1.wav` | (commanding roar) | commanding, carrying; non-verbal: no words; the text describes the sound |
| `fiend/hold_line_2.wav` | (snarling bark) | commanding, carrying; non-verbal: no words; the text describes the sound |
| `fiend/hold_line_3.wav` | (threatening growl) | commanding, carrying; non-verbal: no words; the text describes the sound |

### Fiend: Rallied (`rallied`)

*When:* Turning back to the fight after breaking.  
*Delivery:* gathering itself, angry; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `fiend/rallied_1.wav` | (furious snarl) | gathering itself, angry; non-verbal: no words; the text describes the sound |
| `fiend/rallied_2.wav` | (growl) | gathering itself, angry; non-verbal: no words; the text describes the sound |
| `fiend/rallied_3.wav` | (hissing laugh) | gathering itself, angry; non-verbal: no words; the text describes the sound |

### Fiend: Wavering (`wavering`)

*When:* Fear creeping in; morale low.  
*Delivery:* uneasy, quiet; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `fiend/wavering_1.wav` | (uneasy hiss) | uneasy, quiet; non-verbal: no words; the text describes the sound |
| `fiend/wavering_2.wav` | (wary growl) | uneasy, quiet; non-verbal: no words; the text describes the sound |
| `fiend/wavering_3.wav` | (snarling whine) | uneasy, quiet; non-verbal: no words; the text describes the sound |

### Fiend: Breaking (`breaking`)

*When:* Broken: dropping everything and running.  
*Delivery:* panicked, high; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `fiend/breaking_1.wav` | (shriek of fear) | panicked, high; non-verbal: no words; the text describes the sound |
| `fiend/breaking_2.wav` | (screaming hiss) | panicked, high; non-verbal: no words; the text describes the sound |
| `fiend/breaking_3.wav` | (fleeing howl) | panicked, high; non-verbal: no words; the text describes the sound |

### Fiend: First kill (`kill`)

*When:* His first kill of the battle.  
*Delivery:* satisfied, short; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `fiend/kill_1.wav` | (cackle) | satisfied, short; non-verbal: no words; the text describes the sound |
| `fiend/kill_2.wav` | (satisfied snarl) | satisfied, short; non-verbal: no words; the text describes the sound |
| `fiend/kill_3.wav` | (hiss) | satisfied, short; non-verbal: no words; the text describes the sound |
| `fiend/kill_4.wav` | (deep laugh) | satisfied, short; non-verbal: no words; the text describes the sound |

### Fiend: Badly wounded (`wounded`)

*When:* Down to a third of his strength.  
*Delivery:* pained; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `fiend/wounded_1.wav` | (pained shriek) | pained; non-verbal: no words; the text describes the sound |
| `fiend/wounded_2.wav` | (hiss of pain) | pained; non-verbal: no words; the text describes the sound |
| `fiend/wounded_3.wav` | (snarl) | pained; non-verbal: no words; the text describes the sound |

### Fiend: Victory (`victory`)

*When:* The battle is won.  
*Delivery:* triumphant, long; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `fiend/victory_1.wav` | (triumphant howl) | triumphant, long; non-verbal: no words; the text describes the sound |
| `fiend/victory_2.wav` | (long cackle) | triumphant, long; non-verbal: no words; the text describes the sound |
| `fiend/victory_3.wav` | (roar) | triumphant, long; non-verbal: no words; the text describes the sound |

### Fiend: Idle chatter (`idle`)

*When:* Rare, when nothing has happened for a while.  
*Delivery:* relaxed, soft; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `fiend/idle_1.wav` | (low chuckle) | relaxed, soft; non-verbal: no words; the text describes the sound |
| `fiend/idle_2.wav` | (snuffling) | relaxed, soft; non-verbal: no words; the text describes the sound |
| `fiend/idle_3.wav` | (crackle and hiss) | relaxed, soft; non-verbal: no words; the text describes the sound |

### Fiend: Hurt (`pain`)

*When:* Struck and hurt, still standing: a grunt or a cry.  
*Delivery:* short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch

| File | Line | Delivery |
|---|---|---|
| `fiend/pain_1.wav` | (a shriek of pain) | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `fiend/pain_2.wav` | (a hissing snarl) | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `fiend/pain_3.wav` | (a high screech) | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |

### Fiend: Death cry (`death`)

*When:* Killed: a scream, or a last grunt as he goes down.  
*Delivery:* a real scream or a last grunt, falling away; 0.5-1.2 s; full voice

| File | Line | Delivery |
|---|---|---|
| `fiend/death_1.wav` | (a piercing death shriek) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `fiend/death_2.wav` | (a howling scream) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `fiend/death_3.wav` | (a gurgling screech) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |

## Beast (`beast`): 46 lines

*Used by:* Spiders, Griffins, Pegasi, Elephants, Unicorns, Dragons.  
*Casting:* Beasts of every kind share one set of calls: screeches, trumpets, whinnies, chitters. Pick sounds that could be any of them, or record a mix; the page pitches the enemy's lower.

### Beast: Selected (`selected`)

*When:* The player picks him (or his squad).  
*Delivery:* short, curious; close to the mic; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `beast/selected_1.wav` | (alert screech) | short, curious; close to the mic; non-verbal: no words; the text describes the sound |
| `beast/selected_2.wav` | (snort and whinny) | short, curious; close to the mic; non-verbal: no words; the text describes the sound |
| `beast/selected_3.wav` | (chitter) | short, curious; close to the mic; non-verbal: no words; the text describes the sound |
| `beast/selected_4.wav` | (low trumpet) | short, curious; close to the mic; non-verbal: no words; the text describes the sound |

### Beast: Move ordered (`move`)

*When:* Acknowledging a march order.  
*Delivery:* brief, effortful; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `beast/move_1.wav` | (huff) | brief, effortful; non-verbal: no words; the text describes the sound |
| `beast/move_2.wav` | (wing beats and cry) | brief, effortful; non-verbal: no words; the text describes the sound |
| `beast/move_3.wav` | (clicking) | brief, effortful; non-verbal: no words; the text describes the sound |
| `beast/move_4.wav` | (snort) | brief, effortful; non-verbal: no words; the text describes the sound |

### Beast: Attack ordered (`attack`)

*When:* Acknowledging an order to attack.  
*Delivery:* aggressive, loud; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `beast/attack_1.wav` | (screeching cry) | aggressive, loud; non-verbal: no words; the text describes the sound |
| `beast/attack_2.wav` | (trumpeting blast) | aggressive, loud; non-verbal: no words; the text describes the sound |
| `beast/attack_3.wav` | (hiss) | aggressive, loud; non-verbal: no words; the text describes the sound |
| `beast/attack_4.wav` | (roar) | aggressive, loud; non-verbal: no words; the text describes the sound |

### Beast: Charge (`charge`)

*When:* Charging: ordered, or riders breaking into the gallop.  
*Delivery:* as loud as you dare, long; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `beast/charge_1.wav` | (thundering trumpet) | as loud as you dare, long; non-verbal: no words; the text describes the sound |
| `beast/charge_2.wav` | (diving screech) | as loud as you dare, long; non-verbal: no words; the text describes the sound |
| `beast/charge_3.wav` | (roar) | as loud as you dare, long; non-verbal: no words; the text describes the sound |

### Beast: Hold the line! (`hold_line`)

*When:* A veteran's rally call to wavering friends nearby.  
*Delivery:* commanding, carrying; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `beast/hold_line_1.wav` | (rallying cry) | commanding, carrying; non-verbal: no words; the text describes the sound |
| `beast/hold_line_2.wav` | (trumpet call) | commanding, carrying; non-verbal: no words; the text describes the sound |
| `beast/hold_line_3.wav` | (screech to the flock) | commanding, carrying; non-verbal: no words; the text describes the sound |

### Beast: Rallied (`rallied`)

*When:* Turning back to the fight after breaking.  
*Delivery:* gathering itself, angry; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `beast/rallied_1.wav` | (snort, calming) | gathering itself, angry; non-verbal: no words; the text describes the sound |
| `beast/rallied_2.wav` | (cry) | gathering itself, angry; non-verbal: no words; the text describes the sound |
| `beast/rallied_3.wav` | (stamping huff) | gathering itself, angry; non-verbal: no words; the text describes the sound |

### Beast: Wavering (`wavering`)

*When:* Fear creeping in; morale low.  
*Delivery:* uneasy, quiet; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `beast/wavering_1.wav` | (nervous whinny) | uneasy, quiet; non-verbal: no words; the text describes the sound |
| `beast/wavering_2.wav` | (uneasy chittering) | uneasy, quiet; non-verbal: no words; the text describes the sound |
| `beast/wavering_3.wav` | (whine) | uneasy, quiet; non-verbal: no words; the text describes the sound |

### Beast: Breaking (`breaking`)

*When:* Broken: dropping everything and running.  
*Delivery:* panicked, high; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `beast/breaking_1.wav` | (panicked shriek) | panicked, high; non-verbal: no words; the text describes the sound |
| `beast/breaking_2.wav` | (terrified trumpet) | panicked, high; non-verbal: no words; the text describes the sound |
| `beast/breaking_3.wav` | (squeal) | panicked, high; non-verbal: no words; the text describes the sound |

### Beast: First kill (`kill`)

*When:* His first kill of the battle.  
*Delivery:* satisfied, short; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `beast/kill_1.wav` | (victorious screech) | satisfied, short; non-verbal: no words; the text describes the sound |
| `beast/kill_2.wav` | (snort) | satisfied, short; non-verbal: no words; the text describes the sound |
| `beast/kill_3.wav` | (roar) | satisfied, short; non-verbal: no words; the text describes the sound |
| `beast/kill_4.wav` | (chitter) | satisfied, short; non-verbal: no words; the text describes the sound |

### Beast: Badly wounded (`wounded`)

*When:* Down to a third of his strength.  
*Delivery:* pained; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `beast/wounded_1.wav` | (pained squeal) | pained; non-verbal: no words; the text describes the sound |
| `beast/wounded_2.wav` | (hurt cry) | pained; non-verbal: no words; the text describes the sound |
| `beast/wounded_3.wav` | (whine) | pained; non-verbal: no words; the text describes the sound |

### Beast: Victory (`victory`)

*When:* The battle is won.  
*Delivery:* triumphant, long; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `beast/victory_1.wav` | (triumphant trumpet) | triumphant, long; non-verbal: no words; the text describes the sound |
| `beast/victory_2.wav` | (soaring screech) | triumphant, long; non-verbal: no words; the text describes the sound |
| `beast/victory_3.wav` | (roar) | triumphant, long; non-verbal: no words; the text describes the sound |

### Beast: Idle chatter (`idle`)

*When:* Rare, when nothing has happened for a while.  
*Delivery:* relaxed, soft; non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `beast/idle_1.wav` | (soft snort) | relaxed, soft; non-verbal: no words; the text describes the sound |
| `beast/idle_2.wav` | (preening chirr) | relaxed, soft; non-verbal: no words; the text describes the sound |
| `beast/idle_3.wav` | (rumbling breath) | relaxed, soft; non-verbal: no words; the text describes the sound |

### Beast: Hurt (`pain`)

*When:* Struck and hurt, still standing: a grunt or a cry.  
*Delivery:* short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch

| File | Line | Delivery |
|---|---|---|
| `beast/pain_1.wav` | (a yelp) | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `beast/pain_2.wav` | (a pained screech) | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `beast/pain_3.wav` | (a snorting squeal) | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |

### Beast: Death cry (`death`)

*When:* Killed: a scream, or a last grunt as he goes down.  
*Delivery:* a real scream or a last grunt, falling away; 0.5-1.2 s; full voice

| File | Line | Delivery |
|---|---|---|
| `beast/death_1.wav` | (a dying scream) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `beast/death_2.wav` | (a long screech) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `beast/death_3.wav` | (a last snorting groan) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |

## Herald (`herald`): 33 lines

*Used by:* (the battle's narrator).  
*Casting:* The announcer: a huge, deep, commanding man's voice, sure of itself and relishing the slaughter. Few words, each one landing like a verdict, a hard stop after. Reports the player's losses and the turns of a match (waves, the hill, the flags); heard in the centre, never positional.

### Herald: Casualties (`casualties`)

*When:* A quarter of the player's soldiers have fallen.  
*Delivery:* clear and grave, a herald's report, mono; not shouted

| File | Line | Delivery |
|---|---|---|
| `herald/casualties_1.wav` | Casualties. | clear and grave, a herald's report, mono; not shouted |
| `herald/casualties_2.wav` | We are taking casualties. | clear and grave, a herald's report, mono; not shouted |
| `herald/casualties_3.wav` | Men are falling. | clear and grave, a herald's report, mono; not shouted |

### Herald: Severe casualties (`severe_casualties`)

*When:* Half of the player's soldiers have fallen.  
*Delivery:* clear and grave, a herald's report, mono; not shouted

| File | Line | Delivery |
|---|---|---|
| `herald/severe_casualties_1.wav` | Severe casualties. | clear and grave, a herald's report, mono; not shouted |
| `herald/severe_casualties_2.wav` | Half our strength is gone. | clear and grave, a herald's report, mono; not shouted |
| `herald/severe_casualties_3.wav` | Severe casualties, my lord. | clear and grave, a herald's report, mono; not shouted |

### Herald: Total casualties (`total_casualties`)

*When:* Four fifths of the player's soldiers have fallen.  
*Delivery:* clear and grave, a herald's report, mono; not shouted

| File | Line | Delivery |
|---|---|---|
| `herald/total_casualties_1.wav` | Total casualties. | clear and grave, a herald's report, mono; not shouted |
| `herald/total_casualties_2.wav` | The army is all but lost. | clear and grave, a herald's report, mono; not shouted |
| `herald/total_casualties_3.wav` | Total casualties, my lord. | clear and grave, a herald's report, mono; not shouted |

### Herald: A wave comes (`wave_incoming`)

*When:* Horde: the next wave sets out for the hill.  
*Delivery:* clear and grave, a herald's report, mono; urgent for the alarms, never shouted

| File | Line | Delivery |
|---|---|---|
| `herald/wave_incoming_1.wav` | They are coming! | clear and grave, a herald's report, mono; urgent for the alarms, never shouted |
| `herald/wave_incoming_2.wav` | Another wave approaches. | clear and grave, a herald's report, mono; urgent for the alarms, never shouted |
| `herald/wave_incoming_3.wav` | To arms! They come again! | clear and grave, a herald's report, mono; urgent for the alarms, never shouted |

### Herald: A champion comes (`boss_wave`)

*When:* Horde: a boss wave, a demon or a dragon at its head.  
*Delivery:* clear and grave, a herald's report, mono; urgent for the alarms, never shouted

| File | Line | Delivery |
|---|---|---|
| `herald/boss_wave_1.wav` | Something terrible comes. | clear and grave, a herald's report, mono; urgent for the alarms, never shouted |
| `herald/boss_wave_2.wav` | A champion leads them. Stand fast! | clear and grave, a herald's report, mono; urgent for the alarms, never shouted |
| `herald/boss_wave_3.wav` | Beware: a great foe approaches. | clear and grave, a herald's report, mono; urgent for the alarms, never shouted |

### Herald: Wave beaten (`wave_cleared`)

*When:* Horde: the last of the wave is down or fled; the break begins.  
*Delivery:* clear and grave, a herald's report, mono; urgent for the alarms, never shouted

| File | Line | Delivery |
|---|---|---|
| `herald/wave_cleared_1.wav` | The hill holds. For now. | clear and grave, a herald's report, mono; urgent for the alarms, never shouted |
| `herald/wave_cleared_2.wav` | They are broken. Rest while you can. | clear and grave, a herald's report, mono; urgent for the alarms, never shouted |
| `herald/wave_cleared_3.wav` | The wave is spent. | clear and grave, a herald's report, mono; urgent for the alarms, never shouted |

### Herald: Reinforcements (`reinforcements`)

*When:* Horde: fresh troops bought in the break reach the hill.  
*Delivery:* clear and grave, a herald's report, mono; urgent for the alarms, never shouted

| File | Line | Delivery |
|---|---|---|
| `herald/reinforcements_1.wav` | Reinforcements have arrived. | clear and grave, a herald's report, mono; urgent for the alarms, never shouted |
| `herald/reinforcements_2.wav` | Fresh troops, my lord. | clear and grave, a herald's report, mono; urgent for the alarms, never shouted |
| `herald/reinforcements_3.wav` | More swords for the hill. | clear and grave, a herald's report, mono; urgent for the alarms, never shouted |

### Herald: The hill is taken (`hill_contested`)

*When:* Horde: the enemy stands on the hill and none of ours do; it is lost unless retaken.  
*Delivery:* clear and grave, a herald's report, mono; urgent for the alarms, never shouted

| File | Line | Delivery |
|---|---|---|
| `herald/hill_contested_1.wav` | They are on the hill! Retake it! | clear and grave, a herald's report, mono; urgent for the alarms, never shouted |
| `herald/hill_contested_2.wav` | The hill is lost unless we retake it! | clear and grave, a herald's report, mono; urgent for the alarms, never shouted |
| `herald/hill_contested_3.wav` | The enemy holds the hill! | clear and grave, a herald's report, mono; urgent for the alarms, never shouted |

### Herald: Flag under attack (`flag_attacked`)

*When:* Capture the flag: enemies close on the player's flag.  
*Delivery:* clear and grave, a herald's report, mono; urgent for the alarms, never shouted

| File | Line | Delivery |
|---|---|---|
| `herald/flag_attacked_1.wav` | Our flag is under attack! | clear and grave, a herald's report, mono; urgent for the alarms, never shouted |
| `herald/flag_attacked_2.wav` | The enemy is at our flag! | clear and grave, a herald's report, mono; urgent for the alarms, never shouted |
| `herald/flag_attacked_3.wav` | Defend the flag! | clear and grave, a herald's report, mono; urgent for the alarms, never shouted |

### Herald: Our flag fell (`flag_lost`)

*When:* Capture the flag: an enemy stood on the player's flag with none of ours there.  
*Delivery:* clear and grave, a herald's report, mono; urgent for the alarms, never shouted

| File | Line | Delivery |
|---|---|---|
| `herald/flag_lost_1.wav` | Our flag has fallen. | clear and grave, a herald's report, mono; urgent for the alarms, never shouted |
| `herald/flag_lost_2.wav` | The flag is taken. All is lost. | clear and grave, a herald's report, mono; urgent for the alarms, never shouted |
| `herald/flag_lost_3.wav` | They have our flag. | clear and grave, a herald's report, mono; urgent for the alarms, never shouted |

### Herald: An enemy flag fell (`enemy_flag_taken`)

*When:* Capture the flag: another team's flag is taken.  
*Delivery:* clear and grave, a herald's report, mono; urgent for the alarms, never shouted

| File | Line | Delivery |
|---|---|---|
| `herald/enemy_flag_taken_1.wav` | An enemy flag has fallen! | clear and grave, a herald's report, mono; urgent for the alarms, never shouted |
| `herald/enemy_flag_taken_2.wav` | Their flag is ours! | clear and grave, a herald's report, mono; urgent for the alarms, never shouted |
| `herald/enemy_flag_taken_3.wav` | One banner fewer against us. | clear and grave, a herald's report, mono; urgent for the alarms, never shouted |

## Light Infantry (`light_infantry`): 71 lines

*Used by:* Light Infantry.  
*Casting:* A conscript of nineteen or twenty: lean, quick, frightened, rural English. Clueless and quite sincere about it: unsure which way is forward, who the enemy is, or what a flank is. Never jokes; he really wants to know.
  
*Anything not listed here is said in the `soldier` voice.*

### Light Infantry: Selected (`selected`)

*When:* The player picks him (or his squad).  
*Delivery:* earnest, eager to please, slightly lost; at speaking volume, under 1.2 s

| File | Line | Delivery |
|---|---|---|
| `light_infantry/selected_1.wav` | Sir? | earnest, eager to please, slightly lost; at speaking volume, under 1.2 s |
| `light_infantry/selected_2.wav` | Me, sir? | earnest, eager to please, slightly lost; at speaking volume, under 1.2 s |
| `light_infantry/selected_3.wav` | Which one's the front? | earnest, eager to please, slightly lost; at speaking volume, under 1.2 s |
| `light_infantry/selected_4.wav` | Yes! ...What? | earnest, eager to please, slightly lost; at speaking volume, under 1.2 s |
| `light_infantry/selected_5.wav` | Ready. I think. | earnest, eager to please, slightly lost; at speaking volume, under 1.2 s |

### Light Infantry: Move ordered (`move`)

*When:* Acknowledging a march order.  
*Delivery:* setting off at once, not sure where; quick, under 1.2 s

| File | Line | Delivery |
|---|---|---|
| `light_infantry/move_1.wav` | On our way! | setting off at once, not sure where; quick, under 1.2 s |
| `light_infantry/move_2.wav` | On our way. ...Where? | setting off at once, not sure where; quick, under 1.2 s |
| `light_infantry/move_3.wav` | That way? Right. | setting off at once, not sure where; quick, under 1.2 s |
| `light_infantry/move_4.wav` | Following him! | setting off at once, not sure where; quick, under 1.2 s |
| `light_infantry/move_5.wav` | Moving, sir! | setting off at once, not sure where; quick, under 1.2 s |

### Light Infantry: Charge (`charge`)

*When:* Charging: ordered, or riders breaking into the gallop.  
*Delivery:* shouted on the run, voice nearly cracking

| File | Line | Delivery |
|---|---|---|
| `light_infantry/charge_1.wav` | Charge! | shouted on the run, voice nearly cracking |
| `light_infantry/charge_2.wav` | Charge! Which way?! | shouted on the run, voice nearly cracking |
| `light_infantry/charge_3.wav` | Everyone's running! Run! | shouted on the run, voice nearly cracking |

### Light Infantry: Incoming charge (`charge_seen`)

*When:* Horse thundering down on them.  
*Delivery:* real alarm; the first word is the warning

| File | Line | Delivery |
|---|---|---|
| `light_infantry/charge_seen_1.wav` | Horses! Big horses! | real alarm; the first word is the warning |
| `light_infantry/charge_seen_2.wav` | Horse! Brace! | real alarm; the first word is the warning |
| `light_infantry/charge_seen_3.wav` | Cavalry! What do we do?! | real alarm; the first word is the warning |

### Light Infantry: Breaking (`breaking`)

*When:* Broken: dropping everything and running.  
*Delivery:* panicked scream, running, voice cracking; no joke

| File | Line | Delivery |
|---|---|---|
| `light_infantry/breaking_1.wav` | Run! | panicked scream, running, voice cracking; no joke |
| `light_infantry/breaking_2.wav` | I'm not dying here! | panicked scream, running, voice cracking; no joke |
| `light_infantry/breaking_3.wav` | I want to go home! | panicked scream, running, voice cracking; no joke |

### Light Infantry: First kill (`kill`)

*When:* His first kill of the battle.  
*Delivery:* triumph turning to shock, out of breath

| File | Line | Delivery |
|---|---|---|
| `light_infantry/kill_1.wav` | Got one! | triumph turning to shock, out of breath |
| `light_infantry/kill_2.wav` | Got one! ...Was he ours? | triumph turning to shock, out of breath |
| `light_infantry/kill_3.wav` | I did it! Oh, gods. | triumph turning to shock, out of breath |
| `light_infantry/kill_4.wav` | He just fell over! | triumph turning to shock, out of breath |

### Light Infantry: Flanked (`flanked`)

*When:* Struck from the side or behind.  
*Delivery:* alarmed shout, turning round; under 1.5 s

| File | Line | Delivery |
|---|---|---|
| `light_infantry/flanked_1.wav` | Behind us! | alarmed shout, turning round; under 1.5 s |
| `light_infantry/flanked_2.wav` | On our flank! | alarmed shout, turning round; under 1.5 s |
| `light_infantry/flanked_3.wav` | Our flank! What's a flank?! | alarmed shout, turning round; under 1.5 s |

### Light Infantry: Call for help (`call_help`)

*When:* His squad is in trouble (outnumbered, flanked, wavering, shot at, its lord down) and calls to its friends.  
*Delivery:* urgent shout across the field, carrying

| File | Line | Delivery |
|---|---|---|
| `light_infantry/call_help_1.wav` | Help! Over here! | urgent shout across the field, carrying |
| `light_infantry/call_help_2.wav` | Somebody! Anybody! | urgent shout across the field, carrying |
| `light_infantry/call_help_3.wav` | We need help! Lots of it! | urgent shout across the field, carrying |

### Light Infantry: Enemy sighted (`enemy_sighted`)

*When:* First contact with the enemy.  
*Delivery:* sharp call, honest doubt behind it

| File | Line | Delivery |
|---|---|---|
| `light_infantry/enemy_sighted_1.wav` | There! Is that them? | sharp call, honest doubt behind it |
| `light_infantry/enemy_sighted_2.wav` | Enemy! I think! | sharp call, honest doubt behind it |
| `light_infantry/enemy_sighted_3.wav` | Here they come! | sharp call, honest doubt behind it |

### Light Infantry: Idle chatter (`idle`)

*When:* Rare, when nothing has happened for a while.  
*Delivery:* small, sincere, bored; quiet

| File | Line | Delivery |
|---|---|---|
| `light_infantry/idle_1.wav` | Is this the war, then? | small, sincere, bored; quiet |
| `light_infantry/idle_2.wav` | Do I hold this end? | small, sincere, bored; quiet |
| `light_infantry/idle_3.wav` | Are we the good ones? | small, sincere, bored; quiet |
| `light_infantry/idle_4.wav` | Anyone got bread? | small, sincere, bored; quiet |
| `light_infantry/idle_5.wav` | Nobody's told me anything. | small, sincere, bored; quiet |

### Light Infantry: High ground (`high_ground`)

*When:* He, or a friend beside him, strikes down at a foe below.  
*Delivery:* pleased, shouted along the line

| File | Line | Delivery |
|---|---|---|
| `light_infantry/high_ground_1.wav` | We're higher up! Is that good? | pleased, shouted along the line |
| `light_infantry/high_ground_2.wav` | High ground! We've got it! | pleased, shouted along the line |
| `light_infantry/high_ground_3.wav` | They've got to climb! Ha! | pleased, shouted along the line |

### Light Infantry: Low ground (`low_ground`)

*When:* Fighting uphill: struck from above, or striking up a slope.  
*Delivery:* strained, out of breath, shouted up at the captain

| File | Line | Delivery |
|---|---|---|
| `light_infantry/low_ground_1.wav` | Why are we at the bottom? | strained, out of breath, shouted up at the captain |
| `light_infantry/low_ground_2.wav` | They're up there! We need higher ground! | strained, out of breath, shouted up at the captain |
| `light_infantry/low_ground_3.wav` | Who picked this hill? | strained, out of breath, shouted up at the captain |

### Light Infantry: In the mud (`in_mud`)

*When:* Struck while in mud or swamp.  
*Delivery:* straining, one leg stuck; shouted

| File | Line | Delivery |
|---|---|---|
| `light_infantry/in_mud_1.wav` | My boot! It's got my boot! | straining, one leg stuck; shouted |
| `light_infantry/in_mud_2.wav` | I'm stuck! Lads, I'm stuck! | straining, one leg stuck; shouted |
| `light_infantry/in_mud_3.wav` | It's just mud. It's all mud! | straining, one leg stuck; shouted |

### Light Infantry: In the water (`in_water`)

*When:* Struck or shot while wading.  
*Delivery:* gasping, cold, water round the legs; shouted

| File | Line | Delivery |
|---|---|---|
| `light_infantry/in_water_1.wav` | It's cold! It's so cold! | gasping, cold, water round the legs; shouted |
| `light_infantry/in_water_2.wav` | Can we fight on the dry bit? | gasping, cold, water round the legs; shouted |
| `light_infantry/in_water_3.wav` | Out of the water! Out! | gasping, cold, water round the legs; shouted |

### Light Infantry: Ambushed (`ambushed`)

*When:* Struck by men he had not seen among the trees.  
*Delivery:* shock; a sharp shout, turning

| File | Line | Delivery |
|---|---|---|
| `light_infantry/ambushed_1.wav` | The trees! The trees have men in! | shock; a sharp shout, turning |
| `light_infantry/ambushed_2.wav` | Ambush! I think! Yes! Ambush! | shock; a sharp shout, turning |
| `light_infantry/ambushed_3.wav` | Nobody said they were in there! | shock; a sharp shout, turning |

### Light Infantry: Out of order (`disordered`)

*When:* His squad's formation is lost.  
*Delivery:* urgent, shouted at the men beside him

| File | Line | Delivery |
|---|---|---|
| `light_infantry/disordered_1.wav` | Where am I meant to stand? | urgent, shouted at the men beside him |
| `light_infantry/disordered_2.wav` | Is this our line? Is this us? | urgent, shouted at the men beside him |
| `light_infantry/disordered_3.wav` | Wait, wait for me! | urgent, shouted at the men beside him |

### Light Infantry: Standing firm (`standing_firm`)

*When:* Braced pikes, a square or a shield wall take the blow and hold.  
*Delivery:* fierce, teeth gritted, pushing back

| File | Line | Delivery |
|---|---|---|
| `light_infantry/standing_firm_1.wav` | We're still here! We're still here! | fierce, teeth gritted, pushing back |
| `light_infantry/standing_firm_2.wav` | It worked! It actually worked! | fierce, teeth gritted, pushing back |
| `light_infantry/standing_firm_3.wav` | Hold! Like he showed us! | fierce, teeth gritted, pushing back |

### Light Infantry: No clear shot (`shot_blocked`)

*When:* A bowman holds his shot: friends are in the way.  
*Delivery:* annoyed, urgent; shouted at a friend's back

| File | Line | Delivery |
|---|---|---|
| `light_infantry/shot_blocked_1.wav` | You're in my way! | annoyed, urgent; shouted at a friend's back |
| `light_infantry/shot_blocked_2.wav` | Don't throw! That's ours! | annoyed, urgent; shouted at a friend's back |
| `light_infantry/shot_blocked_3.wav` | Move your head! | annoyed, urgent; shouted at a friend's back |

### Light Infantry: Hurt (`pain`)

*When:* Struck and hurt, still standing: a grunt or a cry.  
*Delivery:* short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch

| File | Line | Delivery |
|---|---|---|
| `light_infantry/pain_1.wav` | Agh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `light_infantry/pain_2.wav` | Ungh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `light_infantry/pain_3.wav` | Hnngh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |

### Light Infantry: Death cry (`death`)

*When:* Killed: a scream, or a last grunt as he goes down.  
*Delivery:* a real scream or a last grunt, falling away; 0.5-1.2 s; full voice

| File | Line | Delivery |
|---|---|---|
| `light_infantry/death_1.wav` | Aah! (cut short) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `light_infantry/death_2.wav` | Uhh! (breath knocked out) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `light_infantry/death_3.wav` | Aaaah... (falling) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `light_infantry/death_4.wav` | Ugh... (giving way) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |

### Light Infantry: Shot dead (`death_moan`)

*When:* Killed by an arrow: a short, choking moan.  
*Delivery:* short, choked, as if the breath were cut off; 0.4-0.8 s; quieter

| File | Line | Delivery |
|---|---|---|
| `light_infantry/death_moan_1.wav` | Hukk... (choking) | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |
| `light_infantry/death_moan_2.wav` | Uhhh... (a last breath) | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |
| `light_infantry/death_moan_3.wav` | Ghh... (choking) | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |

## Heavy Infantry (`heavy_infantry`): 34 lines

*Used by:* Heavy Infantry.  
*Casting:* An armoured sergeant of forty-five: thick chest voice, slow, weary, unshakeable. Northern English. Has outlived three captains and expects to outlive this one.
  
*Anything not listed here is said in the `soldier` voice.*

### Heavy Infantry: High ground (`high_ground`)

*When:* He, or a friend beside him, strikes down at a foe below.  
*Delivery:* pleased, shouted along the line

| File | Line | Delivery |
|---|---|---|
| `heavy_infantry/high_ground_1.wav` | High ground's ours. Make 'em climb. | pleased, shouted along the line |
| `heavy_infantry/high_ground_2.wav` | Let them come up. We'll wait. | pleased, shouted along the line |
| `heavy_infantry/high_ground_3.wav` | Downhill. For once. | pleased, shouted along the line |

### Heavy Infantry: Low ground (`low_ground`)

*When:* Fighting uphill: struck from above, or striking up a slope.  
*Delivery:* strained, out of breath, shouted up at the captain

| File | Line | Delivery |
|---|---|---|
| `heavy_infantry/low_ground_1.wav` | Uphill. In this armour. | strained, out of breath, shouted up at the captain |
| `heavy_infantry/low_ground_2.wav` | We need higher ground! | strained, out of breath, shouted up at the captain |
| `heavy_infantry/low_ground_3.wav` | They're above us! Shields up! | strained, out of breath, shouted up at the captain |

### Heavy Infantry: In the mud (`in_mud`)

*When:* Struck while in mud or swamp.  
*Delivery:* straining, one leg stuck; shouted

| File | Line | Delivery |
|---|---|---|
| `heavy_infantry/in_mud_1.wav` | This mail won't swim in mud! | straining, one leg stuck; shouted |
| `heavy_infantry/in_mud_2.wav` | Sinking! Find firm ground! | straining, one leg stuck; shouted |
| `heavy_infantry/in_mud_3.wav` | Mud. Always mud. | straining, one leg stuck; shouted |

### Heavy Infantry: In the water (`in_water`)

*When:* Struck or shot while wading.  
*Delivery:* gasping, cold, water round the legs; shouted

| File | Line | Delivery |
|---|---|---|
| `heavy_infantry/in_water_1.wav` | Out of the river, before we rust! | gasping, cold, water round the legs; shouted |
| `heavy_infantry/in_water_2.wav` | No footing here! To the bank! | gasping, cold, water round the legs; shouted |
| `heavy_infantry/in_water_3.wav` | Steel sinks! Get out! | gasping, cold, water round the legs; shouted |

### Heavy Infantry: Ambushed (`ambushed`)

*When:* Struck by men he had not seen among the trees.  
*Delivery:* shock; a sharp shout, turning

| File | Line | Delivery |
|---|---|---|
| `heavy_infantry/ambushed_1.wav` | Trees! Shields to the trees! | shock; a sharp shout, turning |
| `heavy_infantry/ambushed_2.wav` | Ambush! Close in! | shock; a sharp shout, turning |
| `heavy_infantry/ambushed_3.wav` | They were lying in wait! | shock; a sharp shout, turning |

### Heavy Infantry: Out of order (`disordered`)

*When:* His squad's formation is lost.  
*Delivery:* urgent, shouted at the men beside him

| File | Line | Delivery |
|---|---|---|
| `heavy_infantry/disordered_1.wav` | Dress that line! | urgent, shouted at the men beside him |
| `heavy_infantry/disordered_2.wav` | Gaps! I see gaps! | urgent, shouted at the men beside him |
| `heavy_infantry/disordered_3.wav` | Shoulder to shoulder! Now! | urgent, shouted at the men beside him |

### Heavy Infantry: Standing firm (`standing_firm`)

*When:* Braced pikes, a square or a shield wall take the blow and hold.  
*Delivery:* fierce, teeth gritted, pushing back

| File | Line | Delivery |
|---|---|---|
| `heavy_infantry/standing_firm_1.wav` | Nothing gets past. | fierce, teeth gritted, pushing back |
| `heavy_infantry/standing_firm_2.wav` | Is that your best? | fierce, teeth gritted, pushing back |
| `heavy_infantry/standing_firm_3.wav` | Solid! Stay solid! | fierce, teeth gritted, pushing back |

### Heavy Infantry: No clear shot (`shot_blocked`)

*When:* A bowman holds his shot: friends are in the way.  
*Delivery:* annoyed, urgent; shouted at a friend's back

| File | Line | Delivery |
|---|---|---|
| `heavy_infantry/shot_blocked_1.wav` | Ours are in front! | annoyed, urgent; shouted at a friend's back |
| `heavy_infantry/shot_blocked_2.wav` | Hold it! Friends! | annoyed, urgent; shouted at a friend's back |
| `heavy_infantry/shot_blocked_3.wav` | No room to throw! | annoyed, urgent; shouted at a friend's back |

### Heavy Infantry: Hurt (`pain`)

*When:* Struck and hurt, still standing: a grunt or a cry.  
*Delivery:* short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch

| File | Line | Delivery |
|---|---|---|
| `heavy_infantry/pain_1.wav` | Agh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `heavy_infantry/pain_2.wav` | Ungh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `heavy_infantry/pain_3.wav` | Hnngh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |

### Heavy Infantry: Death cry (`death`)

*When:* Killed: a scream, or a last grunt as he goes down.  
*Delivery:* a real scream or a last grunt, falling away; 0.5-1.2 s; full voice

| File | Line | Delivery |
|---|---|---|
| `heavy_infantry/death_1.wav` | Aargh! (cut short) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `heavy_infantry/death_2.wav` | Hough! (breath knocked out) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `heavy_infantry/death_3.wav` | Aaargh... (falling) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `heavy_infantry/death_4.wav` | Urrgh... (giving way) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |

### Heavy Infantry: Shot dead (`death_moan`)

*When:* Killed by an arrow: a short, choking moan.  
*Delivery:* short, choked, as if the breath were cut off; 0.4-0.8 s; quieter

| File | Line | Delivery |
|---|---|---|
| `heavy_infantry/death_moan_1.wav` | Hukk... (choking) | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |
| `heavy_infantry/death_moan_2.wav` | Uhhh... (a last breath) | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |
| `heavy_infantry/death_moan_3.wav` | Ghh... (choking) | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |

## Pikemen (`pikemen`): 78 lines

*Used by:* Pikemen.  
*Casting:* Weary English chaps of fifty who have stood in the same line for thirty years: light, dry, southern voices, unhurried, politely disappointed by everything. Understatement in the face of cavalry. The drill shouts are sharp; the rest is a sigh.
  
*Anything not listed here is said in the `soldier` voice.*

### Pikemen: Selected (`selected`)

*When:* The player picks him (or his squad).  
*Delivery:* a sigh, then ready; dry, at speaking volume, under 1.2 s

| File | Line | Delivery |
|---|---|---|
| `pikemen/selected_1.wav` | Standing by. | a sigh, then ready; dry, at speaking volume, under 1.2 s |
| `pikemen/selected_2.wav` | Yes, yes. | a sigh, then ready; dry, at speaking volume, under 1.2 s |
| `pikemen/selected_3.wav` | If we must. | a sigh, then ready; dry, at speaking volume, under 1.2 s |
| `pikemen/selected_4.wav` | Still here, sir. | a sigh, then ready; dry, at speaking volume, under 1.2 s |
| `pikemen/selected_5.wav` | Sir. | a sigh, then ready; dry, at speaking volume, under 1.2 s |

### Pikemen: Move ordered (`move`)

*When:* Acknowledging a march order.  
*Delivery:* resigned acknowledgement, already shuffling; under 1.2 s

| File | Line | Delivery |
|---|---|---|
| `pikemen/move_1.wav` | Off we go. | resigned acknowledgement, already shuffling; under 1.2 s |
| `pikemen/move_2.wav` | Walking. How novel. | resigned acknowledgement, already shuffling; under 1.2 s |
| `pikemen/move_3.wav` | Mind the pikes. | resigned acknowledgement, already shuffling; under 1.2 s |
| `pikemen/move_4.wav` | Very good, sir. | resigned acknowledgement, already shuffling; under 1.2 s |
| `pikemen/move_5.wav` | Right behind you. | resigned acknowledgement, already shuffling; under 1.2 s |

### Pikemen: Attack ordered (`attack`)

*When:* Acknowledging an order to attack.  
*Delivery:* drill voice, unhurried; raised

| File | Line | Delivery |
|---|---|---|
| `pikemen/attack_1.wav` | Pikes down! Forward! | drill voice, unhurried; raised |
| `pikemen/attack_2.wav` | Pointy end forward, gentlemen. | drill voice, unhurried; raised |
| `pikemen/attack_3.wav` | Shall we, chaps? | drill voice, unhurried; raised |
| `pikemen/attack_4.wav` | Forward, in step! | drill voice, unhurried; raised |

### Pikemen: Charge (`charge`)

*When:* Charging: ordered, or riders breaking into the gallop.  
*Delivery:* a real order, shouted, full chest

| File | Line | Delivery |
|---|---|---|
| `pikemen/charge_1.wav` | Pikes level! Charge! | a real order, shouted, full chest |
| `pikemen/charge_2.wav` | Forward, all! | a real order, shouted, full chest |
| `pikemen/charge_3.wav` | At them, chaps! | a real order, shouted, full chest |

### Pikemen: Incoming charge (`charge_seen`)

*When:* Horse thundering down on them.  
*Delivery:* sharp drill shout, then braced; the warning is real

| File | Line | Delivery |
|---|---|---|
| `pikemen/charge_seen_1.wav` | Horse! Points low! | sharp drill shout, then braced; the warning is real |
| `pikemen/charge_seen_2.wav` | Cavalry! Set your feet! | sharp drill shout, then braced; the warning is real |
| `pikemen/charge_seen_3.wav` | Brace! Let them come to us! | sharp drill shout, then braced; the warning is real |

### Pikemen: Breaking (`breaking`)

*When:* Broken: dropping everything and running.  
*Delivery:* real fear, running, dignity gone; no joke

| File | Line | Delivery |
|---|---|---|
| `pikemen/breaking_1.wav` | Drop them! Run! | real fear, running, dignity gone; no joke |
| `pikemen/breaking_2.wav` | Fall back! Fall back! | real fear, running, dignity gone; no joke |
| `pikemen/breaking_3.wav` | The line's gone! Go! | real fear, running, dignity gone; no joke |

### Pikemen: First kill (`kill`)

*When:* His first kill of the battle.  
*Delivery:* flat understatement, out of breath

| File | Line | Delivery |
|---|---|---|
| `pikemen/kill_1.wav` | Well. That's him done. | flat understatement, out of breath |
| `pikemen/kill_2.wav` | One fewer. | flat understatement, out of breath |
| `pikemen/kill_3.wav` | He walked right onto it. | flat understatement, out of breath |
| `pikemen/kill_4.wav` | Do mind the point. | flat understatement, out of breath |

### Pikemen: Veteran's kill (`vet_kill`)

*When:* A veteran's kill: a taunt.  
*Delivery:* flat, spoken to the fallen

| File | Line | Delivery |
|---|---|---|
| `pikemen/vet_kill_1.wav` | Another horse. How original. | flat, spoken to the fallen |
| `pikemen/vet_kill_2.wav` | They never look, do they? | flat, spoken to the fallen |
| `pikemen/vet_kill_3.wav` | Thirty years. Same mistake. | flat, spoken to the fallen |

### Pikemen: Flanked (`flanked`)

*When:* Struck from the side or behind.  
*Delivery:* real alarm, turning; under 1.5 s

| File | Line | Delivery |
|---|---|---|
| `pikemen/flanked_1.wav` | On our flank! Turn, turn! | real alarm, turning; under 1.5 s |
| `pikemen/flanked_2.wav` | Behind us! | real alarm, turning; under 1.5 s |
| `pikemen/flanked_3.wav` | Wrong side! Turn about! | real alarm, turning; under 1.5 s |

### Pikemen: Call for help (`call_help`)

*When:* His squad is in trouble (outnumbered, flanked, wavering, shot at, its lord down) and calls to its friends.  
*Delivery:* urgent shout across the field, carrying; pride swallowed

| File | Line | Delivery |
|---|---|---|
| `pikemen/call_help_1.wav` | To us! To the pikes! | urgent shout across the field, carrying; pride swallowed |
| `pikemen/call_help_2.wav` | We're hard pressed here! | urgent shout across the field, carrying; pride swallowed |
| `pikemen/call_help_3.wav` | Some help, if you please! Now! | urgent shout across the field, carrying; pride swallowed |

### Pikemen: Enemy sighted (`enemy_sighted`)

*When:* First contact with the enemy.  
*Delivery:* carrying, unimpressed

| File | Line | Delivery |
|---|---|---|
| `pikemen/enemy_sighted_1.wav` | Enemy ahead! | carrying, unimpressed |
| `pikemen/enemy_sighted_2.wav` | Ah. There they are. | carrying, unimpressed |
| `pikemen/enemy_sighted_3.wav` | Company, gentlemen! | carrying, unimpressed |

### Pikemen: Idle chatter (`idle`)

*When:* Rare, when nothing has happened for a while.  
*Delivery:* tired, dry, quiet

| File | Line | Delivery |
|---|---|---|
| `pikemen/idle_1.wav` | I was promised a quiet war. | tired, dry, quiet |
| `pikemen/idle_2.wav` | My knees were young once. | tired, dry, quiet |
| `pikemen/idle_3.wav` | Tea would be nice. | tired, dry, quiet |
| `pikemen/idle_4.wav` | Lovely spot to die. | tired, dry, quiet |
| `pikemen/idle_5.wav` | It's never a short pike, is it? | tired, dry, quiet |

### Pikemen: High ground (`high_ground`)

*When:* He, or a friend beside him, strikes down at a foe below.  
*Delivery:* pleased, shouted along the line

| File | Line | Delivery |
|---|---|---|
| `pikemen/high_ground_1.wav` | Oh, lovely. A view. | pleased, shouted along the line |
| `pikemen/high_ground_2.wav` | High ground! Points down, chaps! | pleased, shouted along the line |
| `pikemen/high_ground_3.wav` | They have to come up. Splendid. | pleased, shouted along the line |

### Pikemen: Low ground (`low_ground`)

*When:* Fighting uphill: struck from above, or striking up a slope.  
*Delivery:* strained, out of breath, shouted up at the captain

| File | Line | Delivery |
|---|---|---|
| `pikemen/low_ground_1.wav` | They're above us. How rude. | strained, out of breath, shouted up at the captain |
| `pikemen/low_ground_2.wav` | Higher ground, please! Quickly! | strained, out of breath, shouted up at the captain |
| `pikemen/low_ground_3.wav` | Pushing pikes uphill. Marvellous. | strained, out of breath, shouted up at the captain |

### Pikemen: In the mud (`in_mud`)

*When:* Struck while in mud or swamp.  
*Delivery:* straining, one leg stuck; shouted

| File | Line | Delivery |
|---|---|---|
| `pikemen/in_mud_1.wav` | I appear to be stuck! | straining, one leg stuck; shouted |
| `pikemen/in_mud_2.wav` | One cannot brace in soup! | straining, one leg stuck; shouted |
| `pikemen/in_mud_3.wav` | Firm ground! Any firm ground! | straining, one leg stuck; shouted |

### Pikemen: In the water (`in_water`)

*When:* Struck or shot while wading.  
*Delivery:* gasping, cold, water round the legs; shouted

| File | Line | Delivery |
|---|---|---|
| `pikemen/in_water_1.wav` | I'm wet to the waist! | gasping, cold, water round the legs; shouted |
| `pikemen/in_water_2.wav` | Out of the water! No footing! | gasping, cold, water round the legs; shouted |
| `pikemen/in_water_3.wav` | This is not a good place for pikes! | gasping, cold, water round the legs; shouted |

### Pikemen: Ambushed (`ambushed`)

*When:* Struck by men he had not seen among the trees.  
*Delivery:* shock; a sharp shout, turning

| File | Line | Delivery |
|---|---|---|
| `pikemen/ambushed_1.wav` | I say! There's men in those trees! | shock; a sharp shout, turning |
| `pikemen/ambushed_2.wav` | Ambush! Points left! No, right! | shock; a sharp shout, turning |
| `pikemen/ambushed_3.wav` | That was hardly sporting! | shock; a sharp shout, turning |

### Pikemen: Out of order (`disordered`)

*When:* His squad's formation is lost.  
*Delivery:* urgent, shouted at the men beside him

| File | Line | Delivery |
|---|---|---|
| `pikemen/disordered_1.wav` | Untangle yourselves! | urgent, shouted at the men beside him |
| `pikemen/disordered_2.wav` | Whose pike is this? | urgent, shouted at the men beside him |
| `pikemen/disordered_3.wav` | Form up! Points forward! | urgent, shouted at the men beside him |

### Pikemen: Standing firm (`standing_firm`)

*When:* Braced pikes, a square or a shield wall take the blow and hold.  
*Delivery:* fierce, teeth gritted, pushing back

| File | Line | Delivery |
|---|---|---|
| `pikemen/standing_firm_1.wav` | And that's what the pointy end's for! | fierce, teeth gritted, pushing back |
| `pikemen/standing_firm_2.wav` | Steady! They're stopping! | fierce, teeth gritted, pushing back |
| `pikemen/standing_firm_3.wav` | Lean into it! It holds! | fierce, teeth gritted, pushing back |

### Pikemen: No clear shot (`shot_blocked`)

*When:* A bowman holds his shot: friends are in the way.  
*Delivery:* annoyed, urgent; shouted at a friend's back

| File | Line | Delivery |
|---|---|---|
| `pikemen/shot_blocked_1.wav` | You're standing in my way! | annoyed, urgent; shouted at a friend's back |
| `pikemen/shot_blocked_2.wav` | Not through our own chaps! | annoyed, urgent; shouted at a friend's back |
| `pikemen/shot_blocked_3.wav` | I can't see past you! | annoyed, urgent; shouted at a friend's back |

### Pikemen: Hurt (`pain`)

*When:* Struck and hurt, still standing: a grunt or a cry.  
*Delivery:* short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch

| File | Line | Delivery |
|---|---|---|
| `pikemen/pain_1.wav` | Agh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `pikemen/pain_2.wav` | Ungh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |
| `pikemen/pain_3.wav` | Hnngh! | short and sharp, from the gut; 0.2-0.5 s; vary the vowel and pitch |

### Pikemen: Death cry (`death`)

*When:* Killed: a scream, or a last grunt as he goes down.  
*Delivery:* a real scream or a last grunt, falling away; 0.5-1.2 s; full voice

| File | Line | Delivery |
|---|---|---|
| `pikemen/death_1.wav` | Aah! (cut short) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `pikemen/death_2.wav` | Hough! (breath knocked out) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `pikemen/death_3.wav` | Aaaah... (falling) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |
| `pikemen/death_4.wav` | Urgh... (giving way) | a real scream or a last grunt, falling away; 0.5-1.2 s; full voice |

### Pikemen: Shot dead (`death_moan`)

*When:* Killed by an arrow: a short, choking moan.  
*Delivery:* short, choked, as if the breath were cut off; 0.4-0.8 s; quieter

| File | Line | Delivery |
|---|---|---|
| `pikemen/death_moan_1.wav` | Hukk... (choking) | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |
| `pikemen/death_moan_2.wav` | Uhhh... (a last breath) | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |
| `pikemen/death_moan_3.wav` | Ghh... (choking) | short, choked, as if the breath were cut off; 0.4-0.8 s; quieter |

## Warriors (`warrior`): 24 lines

*Used by:* Warriors.  
*Casting:* A wild Highland Scot of thirty-five, cheerfully mad: high-strung, hoarse, quick, grinning. Hears advice from the sky and his sword, delighted to be outnumbered. Drops without warning from a cackle to a soft, sane, frightening calm.
  
*Anything not listed here is said in the `soldier` voice.*

### Warriors: High ground (`high_ground`)

*When:* He, or a friend beside him, strikes down at a foe below.  
*Delivery:* pleased, shouted along the line

| File | Line | Delivery |
|---|---|---|
| `warrior/high_ground_1.wav` | Aye, look down on them, lads! | pleased, shouted along the line |
| `warrior/high_ground_2.wav` | We've the hill! Roll them off it! | pleased, shouted along the line |
| `warrior/high_ground_3.wav` | Come up here and die! | pleased, shouted along the line |

### Warriors: Low ground (`low_ground`)

*When:* Fighting uphill: struck from above, or striking up a slope.  
*Delivery:* strained, out of breath, shouted up at the captain

| File | Line | Delivery |
|---|---|---|
| `warrior/low_ground_1.wav` | Get up that brae! | strained, out of breath, shouted up at the captain |
| `warrior/low_ground_2.wav` | They've the hill! Take it off them! | strained, out of breath, shouted up at the captain |
| `warrior/low_ground_3.wav` | We need higher ground! Climb! | strained, out of breath, shouted up at the captain |

### Warriors: In the mud (`in_mud`)

*When:* Struck while in mud or swamp.  
*Delivery:* straining, one leg stuck; shouted

| File | Line | Delivery |
|---|---|---|
| `warrior/in_mud_1.wav` | This bog's eating me! | straining, one leg stuck; shouted |
| `warrior/in_mud_2.wav` | Out the bog! Out! | straining, one leg stuck; shouted |
| `warrior/in_mud_3.wav` | I've fought in worse! Not much! | straining, one leg stuck; shouted |

### Warriors: In the water (`in_water`)

*When:* Struck or shot while wading.  
*Delivery:* gasping, cold, water round the legs; shouted

| File | Line | Delivery |
|---|---|---|
| `warrior/in_water_1.wav` | Out the burn, ye daft beggars! | gasping, cold, water round the legs; shouted |
| `warrior/in_water_2.wav` | It's up to ma knees! | gasping, cold, water round the legs; shouted |
| `warrior/in_water_3.wav` | To the bank! Then kill them! | gasping, cold, water round the legs; shouted |

### Warriors: Ambushed (`ambushed`)

*When:* Struck by men he had not seen among the trees.  
*Delivery:* shock; a sharp shout, turning

| File | Line | Delivery |
|---|---|---|
| `warrior/ambushed_1.wav` | They're in the trees! Good! | shock; a sharp shout, turning |
| `warrior/ambushed_2.wav` | Ambush! Get in amongst them! | shock; a sharp shout, turning |
| `warrior/ambushed_3.wav` | Hidin', were ye? | shock; a sharp shout, turning |

### Warriors: Out of order (`disordered`)

*When:* His squad's formation is lost.  
*Delivery:* urgent, shouted at the men beside him

| File | Line | Delivery |
|---|---|---|
| `warrior/disordered_1.wav` | Where's everybody away to? | urgent, shouted at the men beside him |
| `warrior/disordered_2.wav` | Thegither! Get thegither! | urgent, shouted at the men beside him |
| `warrior/disordered_3.wav` | Who needs a line? We do! Form! | urgent, shouted at the men beside him |

### Warriors: Standing firm (`standing_firm`)

*When:* Braced pikes, a square or a shield wall take the blow and hold.  
*Delivery:* fierce, teeth gritted, pushing back

| File | Line | Delivery |
|---|---|---|
| `warrior/standing_firm_1.wav` | Shift me! Go on, try! | fierce, teeth gritted, pushing back |
| `warrior/standing_firm_2.wav` | No' one step! | fierce, teeth gritted, pushing back |
| `warrior/standing_firm_3.wav` | Ye'll break afore we do! | fierce, teeth gritted, pushing back |

### Warriors: No clear shot (`shot_blocked`)

*When:* A bowman holds his shot: friends are in the way.  
*Delivery:* annoyed, urgent; shouted at a friend's back

| File | Line | Delivery |
|---|---|---|
| `warrior/shot_blocked_1.wav` | Shift yer big heid! | annoyed, urgent; shouted at a friend's back |
| `warrior/shot_blocked_2.wav` | That's oor lads, ye fool! | annoyed, urgent; shouted at a friend's back |
| `warrior/shot_blocked_3.wav` | Get oot the road! | annoyed, urgent; shouted at a friend's back |

## Light Cavalry (`light_cavalry`): 0 lines

*Used by:* Light Cavalry.  
*Casting:* A young scout in the saddle: fast, breathless, reckless, vain about the horse and careless of everything else.
  
*Anything not listed here is said in the `rider` voice.*

## Heavy Cavalry (`heavy_cavalry`): 0 lines

*Used by:* Heavy Cavalry.  
*Casting:* A knight of good family: ringing, aristocratic, contemptuous of mud and of those who stand in it. Brave, and will tell you.
  
*Anything not listed here is said in the `rider` voice.*

## Wolf Riders (`wolf_rider`): 10 lines

*Used by:* Wolf Riders.  
*Casting:* A raider half gone to the wolf: rasping, hungry, words bitten short, breath and a growl under them. Speaks of the foe as meat.
  
*Anything not listed here is said in the `rider` voice.*

### Wolf Riders: Hurt (`pain`)

*When:* Struck and hurt, still standing: a grunt or a cry.  
*Delivery:* non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `wolf_rider/pain_1.wav` | (raw yelp) | non-verbal: no words; the text describes the sound |
| `wolf_rider/pain_2.wav` | (growled grunt) | non-verbal: no words; the text describes the sound |
| `wolf_rider/pain_3.wav` | (bitten-off snarl) | non-verbal: no words; the text describes the sound |

### Wolf Riders: Death cry (`death`)

*When:* Killed: a scream, or a last grunt as he goes down.  
*Delivery:* non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `wolf_rider/death_1.wav` | (falling growl) | non-verbal: no words; the text describes the sound |
| `wolf_rider/death_2.wav` | (choked rasp) | non-verbal: no words; the text describes the sound |
| `wolf_rider/death_3.wav` | (effort, cut short) | non-verbal: no words; the text describes the sound |
| `wolf_rider/death_4.wav` | (howl that breaks) | non-verbal: no words; the text describes the sound |

### Wolf Riders: Shot dead (`death_moan`)

*When:* Killed by an arrow: a short, choking moan.  
*Delivery:* non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `wolf_rider/death_moan_1.wav` | (rough moan) | non-verbal: no words; the text describes the sound |
| `wolf_rider/death_moan_2.wav` | (growling breath) | non-verbal: no words; the text describes the sound |
| `wolf_rider/death_moan_3.wav` | (fading rasp) | non-verbal: no words; the text describes the sound |

## Journeymen (`journeyman`): 0 lines

*Used by:* Journeymen.  
*Casting:* A field healer, tired past kindness and still kind: gentle, hoarse, dark under the eyes. Has seen what is inside everyone. A woman, if a good voice is found.
  
*Anything not listed here is said in the `wizard` voice.*

## Giants (`giant`): 7 lines

*Used by:* Giants.  
*Casting:* Vast and slow: a chest like a cave, breath like a bellows, a rumble that comes before the sound itself. No words. Puzzled more often than angry, until it is angry.
  
*Anything not listed here is said in the `brute` voice.*

### Giants: Hurt (`pain`)

*When:* Struck and hurt, still standing: a grunt or a cry.  
*Delivery:* non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `giant/pain_1.wav` | (chest grunt) | non-verbal: no words; the text describes the sound |
| `giant/pain_2.wav` | (deep bellow) | non-verbal: no words; the text describes the sound |
| `giant/pain_3.wav` | (short roar) | non-verbal: no words; the text describes the sound |

### Giants: Death cry (`death`)

*When:* Killed: a scream, or a last grunt as he goes down.  
*Delivery:* non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `giant/death_1.wav` | (falling bellow) | non-verbal: no words; the text describes the sound |
| `giant/death_2.wav` | (long roar, sinking) | non-verbal: no words; the text describes the sound |
| `giant/death_3.wav` | (great breath out) | non-verbal: no words; the text describes the sound |
| `giant/death_4.wav` | (rumbling collapse) | non-verbal: no words; the text describes the sound |

## Minotaurs (`minotaur`): 0 lines

*Used by:* Minotaurs.  
*Casting:* A bull in a rage: wet snorts, a rising bellow with a man's malice in it. No words. Faster and higher than the giant, always about to charge.
  
*Anything not listed here is said in the `brute` voice.*

## Devils (`devil`): 0 lines

*Used by:* Devils.  
*Casting:* A devil that enjoys its work: thin hissing laughter, whispers that are almost words, an inward breath like a blade drawn. No words.
  
*Anything not listed here is said in the `fiend` voice.*

## Demons (`demon`): 7 lines

*Used by:* Demons.  
*Casting:* A demon: a furnace of a throat, a roar with fire crackling in it and a second, lower voice beneath. No words.
  
*Anything not listed here is said in the `fiend` voice.*

### Demons: Hurt (`pain`)

*When:* Struck and hurt, still standing: a grunt or a cry.  
*Delivery:* non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `demon/pain_1.wav` | (fierce snarl) | non-verbal: no words; the text describes the sound |
| `demon/pain_2.wav` | (hissing bark) | non-verbal: no words; the text describes the sound |
| `demon/pain_3.wav` | (scalded shriek) | non-verbal: no words; the text describes the sound |

### Demons: Death cry (`death`)

*When:* Killed: a scream, or a last grunt as he goes down.  
*Delivery:* non-verbal: no words; the text describes the sound

| File | Line | Delivery |
|---|---|---|
| `demon/death_1.wav` | (roar into hiss) | non-verbal: no words; the text describes the sound |
| `demon/death_2.wav` | (dry shriek) | non-verbal: no words; the text describes the sound |
| `demon/death_3.wav` | (snarl, guttering) | non-verbal: no words; the text describes the sound |
| `demon/death_4.wav` | (long hiss out) | non-verbal: no words; the text describes the sound |

## Spiders (`spider`): 0 lines

*Used by:* Spiders.  
*Casting:* A spider as big as a horse: dry chitter, clicking mouthparts, a thin air-hiss. Nothing with lungs.
  
*Anything not listed here is said in the `beast` voice.*

## Griffins (`griffin`): 0 lines

*Used by:* Griffins.  
*Casting:* Eagle over lion: a tearing raptor's scream that ends in a throaty growl.
  
*Anything not listed here is said in the `beast` voice.*

## Pegasi (`pegasus`): 0 lines

*Used by:* Pegasi.  
*Casting:* A winged war horse: clear ringing whinny and hard snorts, the beat of big wings in the breath.
  
*Anything not listed here is said in the `beast` voice.*

## Elephants (`elephant`): 0 lines

*Used by:* Elephants.  
*Casting:* A war elephant: brass trumpet, deep belly rumble, huge sighing breath.
  
*Anything not listed here is said in the `beast` voice.*

## Unicorns (`unicorn`): 0 lines

*Used by:* Unicorns.  
*Casting:* A unicorn: a horse's voice, purer and colder, a faint ring behind it like a struck glass.
  
*Anything not listed here is said in the `beast` voice.*

## Dragons (`dragon`): 0 lines

*Used by:* Dragons.  
*Casting:* A dragon: age and appetite. A slow subterranean growl, the intake before the flame, a roar that rolls away over the hills.
  
*Anything not listed here is said in the `beast` voice.*

## Hyena-folk (`hyena`): 0 lines

*Used by:* Hyena-folk.  
*Casting:* The hyena-folk: whoops, giggles and yelping cackles, passed from one to the next. Nasty, cowardly, delighted. No words.
  
*Anything not listed here is said in the `beast` voice.*

