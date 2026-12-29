---
name: illyria-sound
description: Design and record this game's sound. Plays scenes of the game, looks at the pictures and listens to the mix, then makes sound effects, casts a voice for each unit and records its lines. Use for any work on battle sound, sound effects, ambience, unit voices, barks or voice lines in The High Lords of Illyria.
---

# The sound of Illyria

You are the sound designer and the voice director. The work is a loop: **play a scene, look, listen, say what is wrong,
make one thing, listen to it alone, put it in, play the same scene again.** Never judge a sound from its file name, its
prompt or a number. If you could not listen, say so.

## What it should sound like

Dark fantasy, after *Myth: The Fallen Lords*. Mud, iron, breath, fear. No music in battle: every sound tells the player something.

- **Effects**: real materials, close and heavy. Steel that bites and stops, not a bell. Wet and ugly where flesh is hit.
  Weight comes from the low middle (100-300 Hz), which small speakers can play, not from sub-bass alone. A hard front, a short body.
- **Battles should be tremendous.** That comes from contrast and layers, not from loudness: the dread before contact, the crash
  of it, single deaths heard inside the roar, then wind, flies and one man moaning. If all is loud, nothing is.
- **Voices**: people in a real fight. Frightened, tired, cruel, brave. Never an announcer (but for the `herald`, who is one), never a cartoon, never a wink.
- **Humour**: now and then, dry, played dead straight. About one line in six, and mostly in `selected`, `move`, `idle`,
  `vet_kill`, `promoted`, `cackle`. Never in `death`, `friend_killed`, `hero_fell`, `breaking`, `defeat`.

## 1. Play a scene, look and listen

    python3 tools/sound/sound.py scene melee        # also: charge arrows undead blasts monsters orders

It plays the game by a script in real time (25-30 s) and writes to `out/sound/<scene>/`:

| file | |
|---|---|
| `01.png` ... | what the player saw |
| `mix.wav` | exactly what the player would have heard, distance, room and limiter included |
| `timeline.md` | second by second: level, every cue, the pictures, `SILENT:` where a line was wanted that nobody has recorded |

**The game needs a window, which the command sandbox does not give it.** Ask to run exactly this command outside the sandbox
(`python3 tools/sound/sound.py scene`, nothing wider). If that is refused or cannot be asked (`codex exec`), do not look for a way round:
use a capture already in `out/sound/` if its `mix.wav` is newer than the change you need to hear, and say its age; else give the owner the
command to run and stop. The Sound plugin's downloads need the sandbox's network on (`sandbox_workspace_write.network_access=true`).

1. Read `timeline.md`. View **every** picture.
2. Listen to **all** of `mix.wav`, in windows of 8-10 s: `python3 tools/sound/sound.py window out/sound/melee/mix.wav 10 9 /tmp/w.wav`,
   then, in code mode (never print the base64):

   ```js
   const r = await tools.exec_command({cmd: "openssl base64 -A -in /tmp/w.wav", max_output_tokens: 700000});
   if (r.exit_code === 0) audio({type: "audio", mimeType: "audio/wav", data: r.output});
   ```

   `window` and `measure` read the game's MP3s too: `sound.py window game/web/sfx/snd_weap_sword_armor_1.mp3 0 5 /tmp/w.wav`.
3. Match them: at the second of each picture, what is on the screen that you do not hear? What do you hear that is not there?
4. Write `out/sound/<scene>/notes.md`: time, what is seen, what is heard, what is wrong, what you would do, most important first.
   Look for: missing sounds; one sound repeated till it is noticed; everything at one level; a hit with no weight; mush; a voice too long for its moment.

Scenes are plain scripts (`tools/sound/scenes/`; the grammar is in `docs/PLAYTEST.md`). Write a new one for what you need to hear:
`sandbox squad SIDE TYPE N DX DY`, `sandbox cast kegs 6 0`, `camera X Y DISTANCE YAW`, `wait`, `shot`. There are longer ones in
`tools/playtest/` (`siege.txt`, `ford-water.txt`, `fire-look.txt`), and `scene` takes a path. Keep a scene under a minute; run up to three at once.
Unit type numbers: 0 light infantry, 1 heavy, 2 archers, 3 pikes, 4 light cavalry, 5 heavy cavalry, 7 wolf riders, 8 giants, 9 minotaurs,
10 spiders, 11 griffins, 12 pegasi, 13 elephants, 14 unicorns, 15 wizards, 16 dragons, 17 devils, 18 demons, 19 undead, 20 archons, 21 hero,
22 grenadiers, 23 journeymen, 24 warriors, 25 berserkers, 26 catapult, 27 hyena-folk.

If the dev build is missing or older than the code, build it as `docs/PLAYTEST.md` says ("Running"). New sounds need no build.

## 2. Make an effect

`docs/SOUND_EFFECTS.md` lists every sound: its id, when it plays, how, how many variants. The manifest is `game/web/sfx/sounds.json`.

1. The owner wants every battle sound recorded: `tools/sound/BATTLE.md` lists them in batches with what each must be. Else choose the one or two sounds that would help the scene most. Listen first to what is there now. (The list's "how to record" hints are
   old and some are wrong for this game, such as letting armour ring: this page outranks them.)
2. Write down what it must do: material, weight, distance, length, what it must not be mistaken for, how often it is heard.
   A sound heard twenty times a minute is short, plain and has 5 variants. One heard once a battle may be long and grand.
3. Make it with the Sound plugin (`generate_audio`; read its `generate-audio` skill first). Ask for **one dry event with silence after it**:
   no music, no room, no voices, no crowd (the game adds distance, room and pan). Loops (`snd_amb_*`): 12-20 s, steady, stereo.
   Several variants in one clip cost one render; ask for more than you need, as it often gives fewer. Cut them:
   `python3 tools/sound/sound.py cut take.wav sfx snd_weap_sword_armor_1 snd_weap_sword_armor_2` (each keeps 0.06 s before and 0.12 s after: trim
   the front of a hit to nothing). Layering two renders, a body thump under a steel edge say, often beats either, and varies cheaply.
4. Listen to each variant alone. Throw out what is soft at the front, has a tail that will smear, or sounds like a toy.
   Then lay them at the times `mix.cues.txt` gives for that sound in its busiest seconds, and listen to that: alone is not how it is heard.
5. Save as `out/sound/takes/sfx/<id>_<n>.wav`, install (below), **play the same scene again and listen again**. Better in the fight, not just alone?

## 3. A voice for each unit

Every kind of soldier has a voice of its own in `game/web/voice/lines.json`: `sets[].casting` is its style. Where a kind has no line of
its own for a situation, the game uses its family's (`fallback`: `light_infantry` -> `soldier`). `tools/voice/cast.json` holds who plays whom.

1. **Style.** Look at the unit first: its picture in `docs/manual/images/units/`, its numbers in `docs/UNITS.md`, itself in a scene. Then its
   `casting`: age, body, class, accent, temper, what it is afraid of, what it finds funny. Improve it if you can do better.
   Set side by side, any two units must be told apart in one second with eyes shut: vary age, pitch, pace, accent and sex, not just pitch.
2. **Cast** from the VoiceCaster catalog (the Sound skill's `references/voices.md`). Audition two for a role by ear. A cast voice in
   `cast.json` marked `approved` is settled: use its `voice_id`, always. Never create or save a private voice without the owner's word.
3. **Sample first.** For a new voice, record six lines (a quiet one, an order, a shout, a scream, a taunt, a joke), put it in `out/voice-samples/`,
   write it in `cast.json` as `sample`, and stop. The owner listens and says yes before that unit's other lines are recorded.
4. **Wordless kinds** (giants, minotaurs, undead, devils, demons, beasts) are not speech: make them with `generate_audio`, as creatures.

## 4. Lines

The situations, when each is said and how grave it is are in `docs/VOICE_LINES.md`. Do the most heard first: `selected`, `move`, `attack`,
`death`, `pain`, `death_moan`, `charge`, `kill`, `flanked`, `call_help`, `breaking`; then the rest by priority.

- Three to five lines a situation, under 60 characters. Short: `selected` and `move` under 1.2 s, warnings under 1 s. A player hears
  `selected` hundreds of times, so its lines must wear well; the joke goes in one of the five.
- The words must be this unit's and no other's. Say it aloud: would a frightened man with a pike say that?
- Write them in with `python3 tools/sound/sound.py lines light_infantry idle "bored, quiet; muttered" "First." "Second." "Third."`
  **Only for lines you are about to record**: a unit's own line with no recording is silence, where the family's would have been heard.
- **One take, one mood.** Render a situation's lines together (`extend_audio`, the cast `voice_id`), never a whisper and a bellow in one take:
  voices slip at the change. Timed rows, 0.8 s or more of silence between. Dry and close. Direct the moment ("he has just seen the horse"), not the voice.
- `death`, `pain`, `death_moan` are not words. Direct the body: the blow, the breath knocked out, how it stops. Vary them widely.
- Listen to every line to its last word: right words, right mood, the front not cut, no other voice crept in. One replacement for a clear fault.

Cut the take, a file a line: `python3 tools/sound/sound.py cut take.wav light_infantry idle_1 idle_2 idle_3` (to `out/sound/takes/light_infantry/`).

## 5. Install, and hear it in the game

Both converters need `ffmpeg` on the PATH. On this Mac the owner approved one in `out/tools/ffmpeg/`: run `PATH="$PWD/out/tools/ffmpeg:$PATH" tools/sfx/convert.sh ...` (if it is gone, stop here and say so; do not download one unasked).

    mkdir -p out/sound/install && cp -R out/sound/takes/light_infantry out/sound/install/   # voices only here, never sfx
    tools/voice/convert.sh out/sound/install        # -> game/web/voice/<unit>/, available.json, the checklist
    tools/sfx/convert.sh out/sound/takes/sfx        # -> game/web/sfx/, recorded.json (never overwritten by the synthesiser)

A new variant number must also be in that sound's `files` in `sounds.json`. Then play the scene again: the timeline should no longer say `SILENT` or
`(placeholder)` for those lines. An effect looks the same in the timeline as before: only your ears can tell.
The levels are the converters' (voices -16 LUFS, effects -18, loops -24). Balance with the sound's `level` in `sounds.json`, never by
making the file louder. Then:

    python3 tools/voice/script.py --check; python3 tools/sfx/script.py --check
    build-native/tests/illyria_tests voice; build-native/tests/illyria_tests sfx      # after a build: the manifests are compiled in

Write what you made in `tools/sound/made.json`, in the shape already there: file, date, tool, prompt or `voice_id`, what it replaced, and
whether it is a candidate or installed. (The tools need Python's numpy and scipy, both on this machine.) The game is published, so
nothing goes in that imitates a real person or a named actor, a film or another game's recording, or whose origin is not written down.

## Rules

- Listening is the job. Report what you heard at which second, faults included.
- Work on one scene or one unit at a time and finish it. Say how many renders you used.
- Others work in this checkout. Touch only sound: `game/web/sfx`, `game/web/voice`, `tools/sound`, `tools/voice/cast.json`, `out/`, the
  generated sound documents. If a sound is asked for wrongly by the code (`game/src/sfx.cpp`, `voice.cpp`), describe the fault and leave the change to the owner.
- Do not commit or push unless asked.
- Finish with: what you changed, what you heard before and after, what is still weak, and the next thing you would do.
