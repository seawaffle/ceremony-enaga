# ceremony

**A glitch sampler for [Enaga](https://github.com/seawaffle/enaga).** Give it one WAV. Eight tracks each take a
random piece of it and loop it, or chop it to a pattern cut from a field of perlin noise. You don't fully control
what plays or when; you steer it, roll the dice again, and keep what you like in scenes.

It is a port of ceremony, a terminal app written in Rust, to the Sonicware SmplTrek, Lofi-12 XT and CyDrums.

| | | |
|:-:|:-:|:-:|
| <img src="docs/screens/overview.png" width="256" alt="OVERVIEW: eight tracks as lanes of waveform"> | <img src="docs/screens/play.png" width="256" alt="PLAY: one track's segment, its mode, division, speed and level"> | <img src="docs/screens/pattern.png" width="256" alt="PATTERN: the noise field and the sixteen steps cut from it"> |
| OVERVIEW | PLAY | PATTERN |
| <img src="docs/screens/colour.png" width="256" alt="COLOUR: the crusher and drive curve"> | <img src="docs/screens/fx-wear.png" width="256" alt="FX: the delay's wear"> | <img src="docs/screens/scenes.png" width="256" alt="SCENES: sixteen cells"> |
| COLOUR | FX | SCENES |

## What it does

- **Eight tracks from one sample**, each a drone (looping) or a sequence (retriggered by a 16-step noise pattern),
  from -2x to 2x speed.
- **Per track:** sample-rate reduction, bit crushing, overdrive with tone, a 24 dB low / high / band-pass filter,
  level, pan, and sends to a shared delay and reverb.
- **Four modulators per track:** waves, Turing machines and envelope followers, each able to move any number of the
  track's parameters.
- **An insert per track:** a tuned chime, a second playhead drifting out of phase, dust, a window held as a tone, a
  soft blur, or a vowel.
- **A page to perform on:** hold pads to skip, reverse, freeze, drop out or wear down the tracks you choose, and lean in
  for more.
- **A delay that wears out** as it repeats (lost bits, wobble, skips, smear), and **a reverb that erodes**.
- **Dice:** re-roll a track, all eight, just the four knobs in front of you, or everything at once, with undo.
- **A visualizer:** ink in water, stirred by the eight tracks, with the performance pads still under your hands.
- **Drift:** leave it running, and the tracks wander between your scenes one at a time, rolling the dice where there is none.
- **Creep:** a track's segment slides slowly through the sample, so a drone turns into something else over minutes.
- **Sixteen scenes**, changing at once or on the next step, beat or bar; projects on the card; and the mix recorded to a WAV from bar line to bar line.
- **Over USB**, each track on its own output.

## Quick start

1. Install Enaga on the device ([its instructions](https://github.com/seawaffle/enaga#installing)). ceremony needs
   Enaga 1.0.0 or later.
2. Download `CEREMONY.ENA` from the [latest release](https://github.com/seawaffle/ceremony-enaga/releases/latest)
   (or [build it](#building)) and copy it to the card as `/ENAGA/APPS/CEREMONY/APP.ENA`. Put some WAVs in `/SAMPLES`.
3. Start it. Press **F4** (SAMPLE), then **OK**, pick a WAV, and **OK** again. It starts playing.
4. Press **F1 + OK** until you like what you hear. Select a track with the lower row of pads, open its screens with
   the upper row, and turn knobs A-D.
5. **F1 + STEP 1** stores a scene; **STEP 1** brings it back.

**[The manual](docs/MANUAL.md)** covers every screen and control.

## Status

Early, and still changing. It is developed and tested on the SmplTrek emulator. Until 1.0, projects saved by one
version may not load in the next.

## Building

With Enaga's source or SDK set up ([getting started](https://github.com/seawaffle/enaga/blob/main/docs/getting-started.md)):

```sh
enaga build .                                     # writes build/APP.ENA
python3 -B ../enaga/tools/host_test.py .          # the tests, on the computer (--sanitize for ASan and UBSan)
```

`loops.ti.c` holds the inner loops and is meant for TI's C6000 compiler (cl6x). Enaga's getting-started guide says how
to set that up.

The tools below also need the SmplTrek emulator, its folder in `ENAGA_EMULATOR`, and expect this folder, `enaga` and
the original `ceremony` (for its `melody.wav`) side by side:

| | |
|---|---|
| `tools/shots.py docs/screens` | Retakes the manual's screenshots |
| `tools/profile.py` | Where the audio time goes |
| `tools/bench.py` | Runs BENCH in the emulator, and compares it with a unit's `BENCH.TXT` |

To release, push a version tag (`git tag v0.1.0`, then `git push origin v0.1.0`): the
[Release workflow](.github/workflows/release.yml) runs the tests, builds with the Enaga release that `enaga-app.json`
names, and attaches `CEREMONY.ENA` to the tag's GitHub release.

[PLAN.md](PLAN.md) is the working log: decisions, measurements and what comes next. [SPEC.md](SPEC.md) is the
original's behaviour, as ported.

## Licence

[MIT](LICENSE).
