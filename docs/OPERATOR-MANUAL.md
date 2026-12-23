# HOCKET operator manual

## The idea in one minute

<p align="center"><img src="screenshots/boot.png" width="320" alt="The boot screen: a melody drawn as one line, its notes in turn a tall amber bar, a red disc, a blue ring and a green square; HOCKET"></p>

A *hocket* is an old way of singing: one melody, shared out between several singers, a note each.

HOCKET does that with four engines that sound nothing like each other. **Every note you play goes to the next one:**

| | | |
| --- | --- | --- |
| amber bar | **STRING** | plucked, with a natural decay |
| red disc | **BRASS** | warm and wide, it opens slowly |
| blue ring | **VOICE** | it sings vowels, soft and sustained |
| green square | **CHIP** | a short, dry digital blip |

**In a chord, every note is another engine.** With three notes and four engines, the same chord comes out differently each
time: string‑brass‑voice, then chip‑string‑brass, then voice‑chip‑string... On the fifth it is the first one again.

You decide who plays: **TURNS** (HOME) is how many notes in a row each engine gets, or none. **ORDER** (the ALGORITHM
encoder) is who comes next.

**SEL** is yours to perform with. **Tap it: HOLD**, the notes go on after you let go. **Hold it: STAY**, the turn waits, and
every note goes to the engine that played last.

```
 a key ─► SCALE ─► THE TURN ─┬─► STRING ─┐
 (ARP, SEQ)                  ├─► BRASS ──┼─► TONE ─► RESONATOR ─► ECHO ─► HALL ─► out
                             ├─► VOICE ──┤
                             └─► CHIP ───┘
```

## The first minute

1. Play one key slowly, eight times. Watch the shapes: string, brass, voice, chip, and again.
2. Play a chord of three notes, and again, and again. Listen to how it changes.
3. On HOME, turn knob 4 (**CHIP**) down to OUT and knob 2 (**BRASS**) up to 3. Play a melody.
4. Turn **ALGORITHM** to **RANDOM**, then to **BY PITCH**: now each engine has its own part of the keyboard.
5. **Tap SEL** (HOLD), play a chord and let go. It goes on. Tap SEL to end it.
6. Press **ARP** twice and hold three keys.
7. Turn **PRESETS**: eight sounds to start from.

## The buttons

| Button | What it does |
| --- | --- |
| **HOME** | TURNS: how many notes in a row each engine gets. HOME again: start over from the first one. |
| **EDIT** | The four knobs of one engine. SELECT picks the engine. **Hold EDIT** on its page: DICE, a random sound for it. |
| **ENV** | That engine's ATTACK, DECAY, SUSTAIN, RELEASE. |
| **FX** | TONE, RESONATOR, ECHO, HALL. |
| **LFO** | TARGET, RATE, DEPTH, SHAPE. LFO again: on / off. |
| **ARP** | PATTERN, RATE, RANGE, GATE. ARP again: on / off. |
| **SEQ** | STEP, STEPS, TURN, GATE. Hold SEQ on its page: cleared. |
| **GLO** | KEY, SCALE, TEMPO, SPREAD. GLO again: MIDI CH, CONCERT, LOAD, VOICES. On GLO, the keys choose the KEY. |
| **SEL** | **Tap: HOLD**. The notes go on after you let go of the keys, and new ones add to them. Tap again: they end. **Hold it: STAY**. |
| **OCT− / OCT+** | The keyboard's octave (−1 .. +2). At 0 the lowest key is F2. |
| **PLAY** | Starts and stops the SEQ. |
| **REC** | Records the SEQ: the SEQ page opens. REC again: done. |
| **SAVE** | **Tap**: keeps this sound. **Hold** on a USER sound: erases it. |

| Encoder | |
| --- | --- |
| **SELECT** | The engine on the EDIT and ENV pages |
| **ALGORITHM** | **ORDER**: who comes next |
| **PRESETS** | The sounds: 8 factory, then your own |

**Eight notes** can sound at once. A ninth takes the place of one you have let go, or else of the oldest.

The **sound line** under the title, on every page: the sound's name (with a **\*** when you have changed it), **ARP**, **SEQ**
while it plays or **REC**, **HOLD** or **STAY**, the eight voices in the colours of their engines, and the output level.

## HOME: the turns

<p align="center"><img src="screenshots/home.png" width="320" alt="HOME page with HOLD on: the last notes as one line, each in its engine's shape and colour; NEXT: CHIP; one turn for each engine"></p>

The picture is your melody, each note in the shape of the engine that played it. On the right: who plays **NEXT**.

| Knob | | |
| --- | --- | --- |
| 1 | **STRING** | How many notes in a row it gets, 0 (**OUT**) to 4 |
| 2 | **BRASS** | the same |
| 3 | **VOICE** | the same |
| 4 | **CHIP** | the same |

At least one of them always plays.

**ORDER** is on the **ALGORITHM** encoder, from any page:

| ORDER | |
| --- | --- |
| **FORWARD** | STRING, BRASS, VOICE, CHIP, and round again |
| **BACKWARD** | The other way round |
| **BACK AND FORTH** | Up to CHIP and down again |
| **RANDOM** | Anyone but the one that just played. NEXT still shows who it will be. |
| **BY PITCH** | The keyboard in parts, low to high: STRING, BRASS, VOICE, CHIP. TURNS is now how wide each part is. |

<p align="center"><img src="screenshots/bypitch.png" width="320" alt="HOME page with ORDER BY PITCH: the keyboard as a bar in three colours, STRING's part twice as wide, VOICE out"></p>

A note keeps its engine until it ends. The same key again, while its note still sounds, moves that note on to the next
engine: with HOLD on, that is how you change the colours of a held chord one by one.

## EDIT: the engines

**SELECT** picks the engine. On EDIT and ENV **the keys play only that engine**, so you hear what you are changing. The ARP
and the SEQ go on taking turns, so you can also shape a sound inside the music.

**Hold EDIT** for a moment: **DICE** gives this engine four new values.

### STRING

<p align="center"><img src="screenshots/edit-string.png" width="320" alt="EDIT STRING page: a string pulled up where it is picked; RING 1.9 S, BRIGHT 62%, PICK 30%, DOUBLE 30%"></p>

| Knob | | |
| --- | --- | --- |
| 1 | **RING** | How long it rings |
| 2 | **BRIGHT** | From a soft thumb to a hard pick |
| 3 | **PICK** | Where along the string: thin near the end, hollow in the middle |
| 4 | **DOUBLE** | A second string beside it, more and more out of tune. **ONE STRING**: none. |

With HOLD on, the string is bowed by itself: it does not die away.

### BRASS

<p align="center"><img src="screenshots/edit-brass.png" width="320" alt="EDIT BRASS page: a curve that opens; BRIGHT 50%, SWELL 138 MS, DETUNE 40%, BITE 30%"></p>

| Knob | | |
| --- | --- | --- |
| 1 | **BRIGHT** | How far it opens |
| 2 | **SWELL** | How long it takes to open |
| 3 | **DETUNE** | Its two oscillators apart: one player, or a section |
| 4 | **BITE** | A sharper edge as it opens |

### VOICE

<p align="center"><img src="screenshots/edit-voice.png" width="320" alt="EDIT VOICE page: three formant peaks and the shape of a mouth; VOWEL A > E, SIZE MIDDLE, BREATH 20%, VIBRATO 30%"></p>

| Knob | | |
| --- | --- | --- |
| 1 | **VOWEL** | A, E, I, O, U and everything between |
| 2 | **SIZE** | CHILD, SMALL, MIDDLE, LARGE, GIANT |
| 3 | **BREATH** | Air in the voice, up to almost a whisper |
| 4 | **VIBRATO** | It comes in a moment after the note starts, as a singer's does |

### CHIP

<p align="center"><img src="screenshots/edit-chip.png" width="320" alt="EDIT CHIP page: a narrow pulse wave; WAVE PULSE 25, SLIDE OFF, CRUSH 20%, TRILL OFF"></p>

| Knob | | |
| --- | --- | --- |
| 1 | **WAVE** | PULSE 12, PULSE 25, SQUARE, TRIANGLE, NOISE |
| 2 | **SLIDE** | It falls (+) or jumps up (−) into the note, from up to two octaves away. In the middle: **OFF**. |
| 3 | **CRUSH** | Fewer samples, fewer bits |
| 4 | **TRILL** | One note as a very fast arpeggio: OCTAVE, FIFTH, TRIAD, SEVENTH, always in the scale |

## ENV: one envelope each

<p align="center"><img src="screenshots/env.png" width="320" alt="ENV BRASS page: ATTACK 26 MS, DECAY 725 MS, SUSTAIN 80%, RELEASE 316 MS"></p>

ATTACK, DECAY, SUSTAIN, RELEASE, 5 ms to 20 seconds, for the engine that SELECT picked. Much of the difference between the
engines is here: CHIP has no sustain, VOICE fades in. With **HOLD** on, a note never falls below about a third, so a blip
goes on too.

## FX: on everything together

<p align="center"><img src="screenshots/fx.png" width="320" alt="FX page: a tilted line, four strings, repeats, a row of falling bars; TONE FLAT, RESONATOR 50%, ECHO 16%, HALL 34%"></p>

The effects are shared, which is what makes four strangers sound like one instrument.

| Knob | | |
| --- | --- | --- |
| 1 | **TONE** | DARK, FLAT or BRIGHT |
| 2 | **RESONATOR** | Four strings that ring along with whatever you play, tuned to the KEY and its fifth, octave and third above |
| 3 | **ECHO** | A dotted eighth at the TEMPO. Up: louder, and more repeats. |
| 4 | **HALL** | Up: louder and longer |

## LFO

<p align="center"><img src="screenshots/lfo.png" width="320" alt="LFO page, ON: a sine with a dot where it is now; TARGET PITCH, RATE 0.83 HZ, DEPTH 50%, SHAPE SINE"></p>

| Knob | | |
| --- | --- | --- |
| 1 | **TARGET** | **PITCH**, **COLOUR** (each engine's own: STRING's and BRASS's brightness, VOICE's vowel, CHIP's pulse), **TONE** or **VOLUME** |
| 2 | **RATE** | 0.02 to 10 Hz |
| 3 | **DEPTH** | How far |
| 4 | **SHAPE** | SINE, TRIANGLE, SQUARE, RANDOM (steps) or WALK (it drifts) |

Press LFO again to switch it on or off.

## ARP

<p align="center"><img src="screenshots/arp.png" width="320" alt="ARP page, ON: the notes rising and falling, each in its engine's shape; PATTERN UP AND DOWN, RATE 1/8, RANGE 2 OCTAVES, GATE 60%"></p>

It plays the keys you hold, one by one, and every note is a new turn.

| Knob | | |
| --- | --- | --- |
| 1 | **PATTERN** | UP, DOWN, UP AND DOWN, AS PLAYED, RANDOM, CHORD (all of them at once) |
| 2 | **RATE** | 1/2 .. 1/32, at the TEMPO |
| 3 | **RANGE** | 1 to 4 octaves |
| 4 | **GATE** | How much of each step sounds: up to **TIED** |

Press ARP again to switch it on or off. With **HOLD** on it goes on when you let go of the keys, and the next chord takes
the old one's place.

Try three keys with all four engines: the pattern and the turn drift against each other, and it takes twelve notes before
both start together again.

## SEQ: 32 steps

<p align="center"><img src="screenshots/seq.png" width="320" alt="SEQ page, PLAY: eight boxes, one of them lit; STEP 1/8, STEPS 8, TURN RUNS ON, GATE 80%"></p>

1. Press **REC** (it blinks; the SEQ page opens).
2. Play your notes, one by one. Keys held together are one step, up to four notes. **SEL** adds a rest.
3. Press **REC** again, then **PLAY**.

In the boxes: the step's first note, with a small dot for every other note in it. A rest is **-**.

| Knob | | |
| --- | --- | --- |
| 1 | **STEP** | How long each step is: 1/2 .. 1/32 |
| 2 | **STEPS** | How many (turn it down to trim the end) |
| 3 | **TURN** | **RUNS ON**: the turn goes on through the loop, so a loop of 7 notes takes four rounds before it repeats. **STARTS OVER**: every round begins with the first engine, and the loop is always the same. |
| 4 | **GATE** | How much of each step sounds |

The SEQ keeps only the notes. Who plays them is decided as they sound, so TURNS and ORDER change a running loop at once.
It follows the KEY and the SCALE too. You can play over it. **Hold SEQ** on its page to clear it.

## GLO: the key and the scale

<p align="center"><img src="screenshots/glo.png" width="320" alt="GLO page: C MINOR, a keyboard with the scale's notes lit and the root red; KEY C, SCALE MINOR, TEMPO 100 BPM, SPREAD 40%"></p>

| Knob | | |
| --- | --- | --- |
| 1 | **KEY** | The root. Or press a key on the keyboard while GLO is open. |
| 2 | **SCALE** | 55 scales. A key that is not in the scale plays the nearest note that is. For every key as it is: CHROMATIC. |
| 3 | **TEMPO** | 40 to 240 BPM, for the ARP, the SEQ and the ECHO. A MIDI clock takes over when one comes in. |
| 4 | **SPREAD** | How far apart the four engines stand, left to right (in headphones). It belongs to the sound. |

<p align="center"><img src="screenshots/glo2.png" width="320" alt="GLO page 2: MIDI CH OMNI, CONCERT A = 440, LOAD, VOICES 8"></p>

**GLO again**: **MIDI CH** (OMNI or 1 to 16), **CONCERT** (the whole instrument up or down by up to 50 cents), and two
readings: **LOAD** is how much of its time the chip needs for the sound; **VOICES** is normally 8. If the chip runs short of
time it goes down to 6 or 4 by itself, until you switch the FM‑1 off and on.

## SAVE and PRESETS

- **PRESETS** goes through the eight factory sounds, then your own.
- **Tap SAVE**: this sound goes into the USER sound you are on, or into the first empty one. HOCKET starts with it next time,
  with the SEQ and the GLO settings as they are.
- **Hold SAVE** on a USER sound: it is erased.

| Factory | |
| --- | --- |
| **HOCKET** | All four, a turn each |
| **ORGANUM** | STRING, BRASS and a low VOICE, back and forth, long and slow. For HOLD. |
| **ARCADE** | Mostly CHIP |
| **PAPER CHOIR** | A breathy VOICE twice, then a soft trill |
| **SYMPATHY** | Strings and a high voice, with the RESONATOR up |
| **SLOW PARADE** | BRASS three times, between a string and a voice |
| **TOY SHOP** | Small and quick, in RANDOM. For the ARP. |
| **FOUR FLOORS** | BY PITCH: each engine on its own part of the keyboard |

## MIDI

Notes in (on MIDI CH) take their turns like the keys, with velocity; the keys go out. **CC 1** (mod wheel): LFO depth.
**CC 20**: TONE. **CC 21**: RESONATOR. **CC 22**: ECHO. **CC 23**: HALL. **CC 64** (sustain pedal): HOLD. **CC 80**: STAY
(64 and up). CC 7: the volume. Program change 1 to 16: the sounds. A MIDI clock sets the TEMPO; its START and STOP run the
SEQ.
