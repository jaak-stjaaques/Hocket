# HOCKET

<p align="center">
  <img src="docs/screenshots/boot.png" width="320" alt="HOCKET boot screen: a melody drawn as one line, its notes in turn a tall amber bar, a red disc, a blue ring and a green square">
  <img src="docs/screenshots/home.png" width="320" alt="HOME page: the notes just played, each in the shape and colour of the engine that played it; NEXT: CHIP; STRING, BRASS, VOICE and CHIP with one turn each">
</p>
<p align="center">
  <img src="docs/screenshots/edit-voice.png" width="320" alt="EDIT VOICE page: three formant peaks and the shape of a mouth; VOWEL, SIZE, BREATH, VIBRATO">
  <img src="docs/screenshots/fx.png" width="320" alt="FX page: four small pictures; TONE, RESONATOR, ECHO, HALL">
</p>

> [!WARNING]
> Not tested on a real FM-1 yet: use at your own risk.

HOCKET is a synth for the **M‑VAVE FM‑1** with **four very different engines that take turns**. Play a note and a string
plucks it. The next one is brass, the next a voice, the next a chip, and round again. In a chord, every note is another
instrument. (A *hocket* is an old way of singing: one melody, shared out note by note between several singers.)

- **STRING**: a plucked string (Karplus‑Strong). **BRASS**: two saws that open up. **VOICE**: it sings A E I O U.
  **CHIP**: a dry digital blip.
- **TURNS**: how many notes in a row each one gets, 0 to 4. **ORDER**: forward, backward, back and forth, random, or the
  keyboard split between them.
- Three notes, four engines: **the same chord sounds different each time**, and comes round on the fifth.
- **SEL**: tap for **HOLD** (the notes go on, strings and blips too). Hold it for **STAY** (the turn waits).
- **RESONATOR** (four strings tuned to your key that ring along), **ECHO**, **HALL**, **TONE**.
- **ARP**, and a **SEQ** of up to 32 steps. A 7‑note loop takes four rounds before it repeats.
- 8 factory sounds, 8 of your own, 55 scales, MIDI.

**[The operator manual](docs/OPERATOR-MANUAL.md)** has every page, with pictures.

## Install

1. Download `hocket-VERSION.fwsc` from the [releases](https://github.com/jaak-stjaaques/Hocket/releases).
2. Install it with M‑VAVE's M‑UPGRADE, or from a browser with [The Firmware Hub](https://thefirmwarehub.com/).

To go back, install any other firmware the same way. If the FM‑1 does not start, hold **OCT−** while you switch it on: the
updater still works there. (The `-smk37` files are for the M‑Vave SMK‑37 keyboards; HOCKET has not been tried on one.)

## Build

GitHub builds every pull request and every push to `main` (`.github/workflows/release.yml`), runs the tests, and leaves the
package on the branch `build` (for a pull request: `build-` and its name). A release is a pull request that raises the
version and adds to the changelog: merging it tags it and publishes the release.

On your own computer: `sh tests/run_host.sh` runs the firmware without an FM‑1 (screens and sound in `build/host/`);
`python3 tests/sound_check.py` checks the sound.

## Credits

HOCKET is written on [Dinghy](https://github.com/zvenson/dinghy) by zvenson (its platform, MIDI, mirror and backup kit),
which carries the [Felucca](https://github.com/hugelton/Felucca) and [SLOOP](https://github.com/isod89/sloop-fm1) platform
work, as [BROWNOUT](https://github.com/jaak-stjaaques/Brownout) has it. The scales, HOLD, the LFO, the hall, the limiter and
the look of the pages come from BROWNOUT and the firmwares before it. The screen font is
[IBM Plex Mono](https://github.com/IBM/plex).

The firmware is distributed under [GPL-3.0-only](LICENSE). The [full credits](LICENSING.md) keep the upstream notices and
list the separately licensed assets.
