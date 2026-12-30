# ceremony for Enaga (SmplTrek, Lofi-12 XT, CyDrums) — working plan

C++20 rewrite of ~/workspace/ceremony (Rust) as an Enaga app (~/workspace/enaga).
Build: `python3 -B ~/workspace/enaga/tools/build_app.py . --name CEREMONY` -> build/APP.ENA,
card path /ENAGA/APPS/CEREMONY/APP.ENA. (`enaga build .` does the same: enaga-app.json names the folder.)
Host tests: `python3 -B ~/workspace/enaga/tools/host_test.py .` (add --sanitize).
Emulator: `ENAGA_EMULATOR=~/workspace/smpltrek-re/emulator python3 -B ~/workspace/enaga/tools/emulate.py <ABSOLUTE app dir> ...`
(a relative `.` gives an empty app name and the card boots to NO APPS).
Live panel (browser, keys/pads/knobs/audio): `ENAGA_EMULATOR=~/workspace/smpltrek-re/emulator python3 -B
~/workspace/enaga/tools/panel.py ~/workspace/ceremony-enaga --file "/SAMPLES/MELODY.WAV=$HOME/workspace/ceremony/melody.wav"`
then http://127.0.0.1:8766 and Enable audio (`-- --labels drum` for CyDrums labels).

## Decisions (user, 2026-11-22)
- Scope v1 = core: 8 tracks, drone/sequence, perlin seq, speed, filter, overdrive, crush/SRR,
  4 modulators/track, mixer, bpm/swing, 12 scenes, WAV load, project save. Later: effect slots,
  recording, visualizer, Turing/env follower extras.
- Delay + reverb are SHARED sends (one global each), per-track send levels.
- Projects: new simple format in /ENAGA/DATA/CEREMONY referencing a WAV path (no embedded audio).

## Controls (my defaults; Enaga's device-neutral names, F1-F8 = the 2x4 function block in reading order)
- Knobs A-D + SELECT LEFT/RIGHT: the current page's parameters, four at a time.
- VALUE knob, or LEFT/RIGHT (except on the modulator page): select track.
- Track pads = the lower row of eight, left to right (pads 0,2,...,14): select track. Upper row (odd pads) unused.
  On the mixer page: mute; F1 + pad: solo.
- STEP 1-12: recall scene; F1 + STEP: store scene.
- F4: track page. F8: modulator page (LEFT/RIGHT picks modulator 1-4). F7: mixer. F3: project page.
- F5: play/stop. F6: stop. OK: re-randomize track; F1 + OK: all tracks. On the project page OK opens the file menu.
- F1 + CLR: the four knobs on screen (the group shown) rolled over their whole range; LEVEL, MASTER, the returns, BPM
  and a modulator's TYPE / SYNC are spared; a destination depth is 0 half the time. CLR: the last roll undone.

## Status (2026-11-22)
- [x] Spike: engine fits. Worst case (all 8 tracks, every effect on, sends, mods) ~26-30% of the audio
      budget on the emulator after moving hot loops to loops.ti.c (cl6x). Typical ~22%.
- [x] Params, track/mod/mixer/project pages, track select, randomize (OK / F1+OK).
- [x] Modulators: Wave (6 shapes, warp, fold, free/tempo/trig), Turing, EnvFollow; routing on the mod page.
- [x] Scenes (STEP 1-12; F1+STEP stores). Verified store/recall on emulator.
- [x] File browser, load sample, save/load project (/ENAGA/DATA/CEREMONY/*.CMY), AUTOSAVE.CMY on stop.
      Host round-trip test of the format passes.
- [x] Reworked onto Enaga's dev-feedback UI toolkit: <enaga/string.h>, ui::Line, Param::step + acceleration,
      FileBrowser, Notice, meters, ParamPage columns (mixer) and tabs (project).
- [x] Emulator: knob turns edit parameters; power-off writes AUTOSAVE.CMY and the next boot restores it.
- [ ] Not yet verified: on a unit, modulation by ear, swing timing, pad input, long samples.
- Later (user's scope decision): effect slots, recording, visualizer.

## Update to Enaga 1.1.0 (2026-12-18, local Enaga 6033690; 1.1.0 not yet released)
- enaga-app.json says 1.1.0 (user: the next ceremony targets it). Built with this SDK, the app's runtime wants 1.1's
  longer host table, so it won't start on 1.0 firmware. The release workflow fetches enaga-sdk-v1.1.0: tag a
  ceremony release only once Enaga 1.1.0 is out.
- Taken up: files::space (card_space). PROJECT's top row shows the minutes of take the card still holds ("CARD 2H
  13M", "CARD ..." while Enaga counts, "NO CARD"), bright under 10 minutes; Take::minutes_left, tests/test_take.cpp.
  This was the review's blocked "card time left" (brief: build/BRIEF-ENAGA-FREE-SPACE.md).

## Long files: a window from anywhere (2026-12-30; user: "random on every load sounds right")
- Enaga 1.1.0 is out (2026-12-29). Rebuilt and tested with its release SDK (enaga-sdk-v1.1.0, cl6x 8.5.0.LTS).
- A file over kMaxSamples used to keep its start. LOAD SAMPLE now takes a window from anywhere in it, another every
  load (SampleLoader::start_anywhere; the roll is random_ with the press's time stirred in, since random_ starts
  from the same seed at every switch-on). Our own loader seeks there: Enaga's load_region isn't used.
- The project keeps the window's first frame (Project::sample_first, a u32 after the scenes: files from before read
  as 0, and versions before this read the new files, though they load the file's start). LOAD PROJECT and the
  autosave load that window; one past the file's end (the file cut shorter since) goes to the last that fits.
- Notice: `FROM 43:10 OF 121:33` (21 characters at most: the kept length gave way to the place).
- The user accepted: the file's start can't be chosen; a load loses the old window unless the project was saved.
- Files of 2 GiB or more: File::size reads 0x7FFFFFFF, so only the first 2 GiB are reached (as before).
- tests/test_sample.cpp (the loader, a low limit), test_project (the field, a file without it), test_app (a 40 MiB
  file: saved and loaded, another load, the autosave). Host and build only: not run in the emulator or on a unit.
- test_insert leaked under --sanitize (the BOUNCE helper made an Insert a call, and an Insert never frees its
  rings): the helper's Insert is static now. --sanitize: 20 of 20.

## Update to Enaga 1.0.0 (2026-12-16, Enaga a929a2a, v1.0.0's SDK)
- Built for 1.0.0 (enaga-app.json): it won't start on 0.6.0 (APP ENTRY FAILED); from here every 1.x runs it.
- Param format functions take (value, out, size, user); every Param table written by field name, as 1.0 asks.
  The binary is the same size; every screen's text the same as before in the emulator (tools/shots.py).
- None of the silent changes apply: Settings holds only the name (text), the dialog keeps its default words, no
  music::degree, ui::bar, Flanger or PitchShifter.
- Release workflow runs every test (the USB-outputs skip was for SDKs before 1.0).
- Not taken up (yet): enaga::copy, frame_rate up to 60, event_ms, input gain.
- enaga-app.json links docs/MANUAL.md as the app's documentation (shown on the Apps page from the next release).

## Update to Enaga 0.6.0+ (2026-12-08, Enaga a21a74c)
- Rebuilt for ABI version 1 (0.5.0 builds are refused with APP ABI MISMATCH). Source needed no API changes:
  no direct knob-push numbers, no brace-initialised enaga_sample/envelope structs.
- Free from the rebuild: the prebuilt DSP library's faster in-place biquads (our filter cascade runs in place).
- Sample loader allocates with `new (std::nothrow)` -> "NOT ENOUGH MEMORY" instead of stopping the app (plain new
  now calls fatal). The old sample stays allocated while a new one loads, so two long ones can't both fit.
- enaga-app.json (folder CEREMONY, kind instrument) and icon.txt: menu icon, `enaga build/install`, release_app.py.
- Project page shows CPU load (audio_load_average / audio_load_max).
- tests/test_project.cpp runs under host_test.py (include path fixed).
- Emulator: loads and plays MELODY.WAV, 18% average / 21% max load; cache 0.73 L2 misses an audio frame (budget 2).
- Not taken up (yet): wav::Loader (ours keeps int16 at the file rate and truncates over-long files instead of
  failing), seq::StepClock (our swing/dotted-division rules differ), worker (project loads are small).
- USB Out 1-8 (user, 2026-12-08: post-fader): track n on Out n after level and pan, times the transport fade; no
  send returns, no master, no DC blocker (so the Outs sum to Main before the master stage). Only while a computer
  records Multitrack (usb::outputs()). cer_stem in loops.ti.c (ii 3). tests/test_usb_outs.cpp uses the stand-in
  host's set_usb_outputs/usb_sent. Not yet tried on a unit.

## Deviations from ceremony (deliberate)
- Shared delay + reverb sends instead of per-track FX slots (enaga Reverb, decay 0.2-6 s).
- DC blockers on the send buses and master (drone loops of arbitrary slices carry DC; the reverb integrated it).
- Master clip uses enaga soft_clip (ceremony's x/(1+|x|) above 1 is discontinuous).
- Perlin step resets only when the integer window position changes (ceremony reset on any >0.001 change,
  so modulating X/Y pinned the pattern at step 0-1).
- A pattern starting over (a new segment, a scene, a moved window) plays its first step first (user, 2026-12-09);
  ceremony advanced before playing, so it began on the second.
- Dotted divisions also fire on the bar start each bar.
- Perlin noise is our own implementation: same character, different pattern per seed.
- 32-sample de-click fade on retrigger.

## Interface redesign (user, 2026-12-08) — in progress, prototype first
Controls (CyDrums-like):
- Lower row of eight pads (0,2,...,14): select track. F1 + lower pad: mute.
- Upper row of seven pads (1,3,...,13), left to right: track screens PLAY, SLICE, PATTERN, FILTER, COLOUR, MIX, MOD.
- F1 = chord key (a second, related function). F5 stays play/stop (user's choice). The other F keys are global
  screens: F2 OVERVIEW, F3 PROJECT (files, tempo, swing), F4 SAMPLE, F6 FX, F7 MIXER, F8 SCENES.
- Knobs A-D: a turn is one step (no acceleration); F1 + turn is coarse, about 1/20 of the range rounded to 1/2/5 x
  10^n and snapped to multiples of it; a push sets the default (ParamPage). SELECT pages knob groups.
- MOD: the MOD pad again (or LEFT/RIGHT) steps through modulators 1-4; the stage says SETUP or DEPTH n/m.
- F1 + F4: take (take.cpp). Idle: arms (transport started from the top if stopped); the take starts at the next
  bar. Armed: cancels (file removed). Recording: ends at the end of the bar. Transport stop ends it after a 10 ms
  tail. Main mix only, 24-bit stereo 48 kHz, /SAMPLES/CEREMONY/TAKEnnn.WAV, save only (user: no auto-resample;
  load it from SAMPLE). Header: REC blinking (armed), "REC n" (bar n), dim while ending; F4 red. Ring 256 KiB.
  Engine keeps each block's ticks (block_ticks): the host hands each block's ticks out once.
- STEP 1-16 scenes (F1 + STEP stores; project format version 2 stores the scene count). OK randomizes the track (F1 + OK all). SLICE stays randomize-only (user).
Look: Mille Plateaux / raster-noton data graphics (hairline rulers, barcode waveforms, dense tiny numerals,
trigger-driven row slips) with warmth (rounded cells, big soft numerals with a shadow, dithered glows, breathing
badges) — derivative of neither. Layout: header 0-10 (track badge, screen name, bar position), stage 13-93,
knob strip 96-127 (four cells: label, value, tick ruler, modulated-value pip).
Review: prototype PLAY, PATTERN, OVERVIEW on the emulator (tools/shots.py), user signs off, then the rest.
Prototype status (2026-12-08; then playhead pulse per bar, time scale under waveforms): new routing, pad/F-key LEDs, header + knob strip on every new screen (gfx.cpp:
3x5 data font, rounded 7x11 numerals, dither, row slip), PLAY, PATTERN and OVERVIEW drawn. SLICE/FILTER/COLOUR/MIX
and SAMPLE/FX use the new frame around a placeholder stage; MOD, MIXER, PROJECT still the old ParamPage views;
SCENES a stub. Screenshots: `tools/shots.py` -> build/shots/sheet.png (pads via the debug port: press, then
velocity 0 to let go). Seen: our perlin field has small symmetric "X" artefacts at lattice points (pre-existing).
All screens redrawn (2026-12-08): SLICE (whole sample -> zoom -> segment; knobs = the global slicing rules),
FILTER (live response of the two biquads, log axis), COLOUR (crush+drive transfer curve, sine through the rate
reducer, tone tilt), MIX (stereo field, meter, send pipes), MOD (tabs 1-4, output trace, type line, targets with
depth), PROJECT, SAMPLE (whole sample + all segments), FX (echo train, reverb tail with damping), MIXER (strips,
knob group framed), SCENES (12 cells, each scene's eight segments as a fingerprint), file menu and browser under the
header. Trigger slips limited to the first trigger of each bar (70 ms). Knob values all fit five characters
(params.cpp formats and labels shortened). Not yet seen on a unit's OLED.
2026-12-08, later: trigger slips are random (a trigger sets one off one time in six, at least 300 ms apart; 1-3
bands anywhere in the stage, now and then a burst of 4-6; 40-120 ms; own Random so the music's isn't disturbed).
Waveform views are normalised for display only (const drawing code; audio untouched), at most +30 dB, the gain
shown as "+nDB" on detailed views; OVERVIEW lanes linear for contrast. 16 scenes (project format 2).
Before v0.1.0 (released 2026-12-09) saved projects and seed patterns needed no compatibility. Perlin noise reworked: gradients 22.5
degrees off the axes (no straight seams) plus a turned half-weight detail layer (zero points no longer on the
threshold); spread matched to the old field; tests/test_perlin.cpp.
tests/test_usb_outs.cpp now uses Enaga's set_usb_outputs/usb_sent (merged in Enaga main 0b8f963).

Performance (2026-12-08, tools/profile.py on the emulator; build/profile.txt). Audio interrupt, % of the 496,000-
cycle block (unit ~1.33x): default project 18.8 %; stopped 18.3 % (tracks render while stopped); stress project
(tests/test_stress_project.cpp: 8 drones at 2x, all stages and 32 modulators on) 23.1 %; + USB Multitrack 26.8 %;
+ take 27.8 % (unit ~37 %). Fixed (effects + Enaga) 24,400 cycles; each track ~11,300; stems +18,400; take +4,700.
L2 misses 2.05 an audio frame worst case (budget 2): sample reads 0.44, reverb 0.42, crush table 0.23 (15 x 8193
floats = 480 KiB, more than L2). Fixed: the waveform drawing re-read ~17,000 scattered samples a frame and did 64-bit
divides (9.9 misses/frame, 14 % CPU in the main loop): columns now cached (level_cache_).
Memory: ~2 MiB fixed heap; the sample up to 80 MiB (a longer file keeps its start: "LOADED 7:16 OF 8:11"). Old and
new are held together while swapping; when the new one finds no room the old one is freed first (silence until the
new one is in; log "NO ROOM: SAMPLE FREED") and the load retried; NOT ENOUGH MEMORY only if it still can't fit.
Checked in the emulator 2026-12-09: 90 MiB WAV (cut to 80) then a 60 MiB one.
Crusher (later the same day): tables now int16 (16 KiB a depth, 240 KiB in all): misses 0.23 -> 0.17, total 1.98,
no CPU change. Computing the mu-law directly was tried and reverted: ii 33, +38,500 cycles a block (+7.8 %) to
save ~0.3 misses a frame. Room to grow:
neutral stages (drive 0, filter open) could be skipped, and stopped tracks could skip rendering.

Reverb (2026-12-08): Enaga's Reverb replaced by Space (space.cpp, kernels cer_space_* in loops.ti.c). 8 float
lines through a Hadamard, 2 input allpasses, at RATE 4-24 kHz (lines sized in steps: lower RATE = larger space,
tail pitched down; DECAY kept in seconds). SIZE glides (no clicks). ERODE truncates the loop towards zero, 16 bits
down to 3 (0 = clean): the tail coarsens and stops. HOLD blends interpolated / stepped output. FREEZE left to the
performance page (user: and freeze the delay there too). FX page: DELAY / REVERB (SIZE DECAY TONE RATE) / GRAIN
(ERODE HOLD + both returns). Cost (emulator, stress project, return 0 vs on): 5,200 cycles a block at 24 kHz,
~3,900 at the default 11.7 kHz, against Enaga's reverb's 6,200 (its unit figure 18,500, mostly misses); ours misses
~0.38 a frame (lines written in place, read 8 ways), so ~9,000 on a unit by estimate, not yet measured. How: steps
placed up front per block (rate constant within it) and fed from running sums; settings recomputed only on change;
lines read and mixed in one 8-wide kernel, written 4 lines a loop (8 at once would not pipeline: registers);
allpass reads split from writes. Scalar per-step C++ was ~1,300 cycles a step, the first block version ~14,000 a block.
int16 lines were tried: their truncation eroded clean tails (tests/test_space.cpp). Next (agreed order): the
deteriorating delay, the performance page, the COLOUR insert slot, scratches and creep.

Delay (2026-12-08): Enaga's StereoDelay replaced by Echo (echo.cpp, kernels cer_echo_* in loops.ti.c). int16 lines
(64 Ki frames a side, 256 KiB: half Enaga's float delay), x 16384, rounded on write. TIME dial: left 10 note values
(1/32 ... 1/4D, halved at slow tempos until they fit 62,000 frames), right 10-1000 ms; the panel shows a note
value's ms. The first setting after init snaps (no glide from the default). Wear is in the loop, so it compounds:
LOSS (hold 48 -> 4 kHz, 16 -> 5 bits towards zero, TONE up to 2 octaves darker), WOBBLE (wow 5 ms random drift,
flutter 0.19 ms at 6.3 Hz; WOBBLE^2), SKIP (chunks of 16-48 blocks; p = 0.6 SKIP^1.5, half dropped, half
stuttered: replays the chunk before; silent fades round jumps), SMEAR (2 allpasses a side, g = 0.75 SMEAR).
FREEZE (the performance page): input shut out, feedback 1, wear goes on: SKIP's
holes and LOSS's darkening record back in until the loop is gone (test_echo). FX page: DELAY / WEAR / REVERB /
GRAIN; the returns are on MIXER > OUTPUT only (user). Echoes drawn in dB, worn per repeat as the knobs wear them.
Cost (emulator, stress, return on vs 0): 2,100 cycles a block without wear (Enaga's ~1,750), 4,700 with all four
at 60. Misses a frame in all 2.00: at the budget (2), the delay 0.08 of it. WOBBLE 100 is seasick by design
(~5 % pitch spread after ten repeats); the useful range is likely below 50.

Performance pass from STRATA's lessons (2026-12-08; ~/workspace/STRATA docs/BUDGET.md). Emulator, cycles a block:
default project 90,400 -> 64,400 (-29 %), stress 117,100 -> 96,100 (-18 %), misses 2.00 -> 1.80 a frame. Every
change is bit-exact (tests/test_kernels.cpp holds each new loop to a verbatim copy of the old, or to Enaga's):
- players: runs where the position cannot wrap leave the wrap selects out of the loop (ii 16 -> 7 stereo, 6 mono);
- overdrive, its tone tilt and the +-1 clamp: one loop for both sides (cer_drive_stereo); TONE 50 skips the tilt
  (it is the identity; its lowpass restarts from the last sample when TONE moves off 50); DRIVE 0 its own loop
  (x d + offset and the cubic are exact no-ops there): ii 14 a frame against 20 before;
- the filter: our own stereo cascade (cer_biquad2_stereo), the same expression order as enaga_biquad_step, both
  sides' recurrences overlapping: ii 10 a frame against ~20 (Enaga's, a side at a time);
- control rate: modulator RATE's exp2 and the envelope followers' exp only on a change; modulatable() inline; no
  modulo each block.
Not bypassable (sound): DRIVE 0 (the asymmetric tanh is ceremony's always-on colour, as in the Rust original) and
the open filter (15 kHz, as the original). Found on the way: a rate past a tiny segment's length (up to 4 frames
a frame through a 3-frame segment) read before the segment's start, in the old loop as well; the read index is
clamped at 0 now (the sanitizer build checks it). Checked and not a problem here: STRATA's set-aliasing finding
(its HALL's 8 lines 64 KiB apart, ~40 points on the unit): our emulator models L1D/L2 sets and shows no such
cluster. Left: cer_reduce (ii 16, its smoothing recurrence; only exact as it is), the stopped transport still
rendering every track (gate 0: ~60,000 cycles that are multiplied by 0, a design question: playheads move on).
Cache (2026-12-08, same day): the reverb's 8 lines now start 96 floats (3 L2 lines) apart beyond their size, the
delay's right line 192 values past the left's end, so heads at the same index don't share a set: misses a frame
(audio only, no USB/take/screen) stress 1.26 -> 1.20, default 0.71 -> 0.69. Bit-exact (addresses only), +4 KiB.
Where they are (stress): sample reads 0.43 (streaming from DDR, one miss per 128 B read: inherent without EDMA
prefetch), reverb 0.32, Enaga's audio_isr 0.13, crush tables 0.07, delay 0.07. Unit costs (Enaga sessions 17-24):
DDR load 153 cycles, store miss 161, dirty write-back +58, L1D miss hitting L2 8-18, so L2 misses cost ~13,000
cycles a block in stress (2.7 %), ~7,500 default (1.5 %); the rest of the unit's ~1.33x is L1D-L2 traffic.

BENCH (2026-12-08, after STRATA's core/bench.hpp): PROJECT (F3), OK, VALUE to BENCH, OK. Plays three cases
(bench.cpp: DEFLT, FX, STRES; STRES is also tests/test_stress_project.cpp's STRESS.CMY) against a 6 s sample it
makes itself (the same on the unit and in the emulator, whatever is on the card), 120 BPM, one bar not measured then
8 measured, every block's enaga::audio_load into a histogram: peak, mean, p99 a case into <data>/BENCH.TXT (and
the log). About 75 s; CLR stops it (cases not done: SKIPPED). The user's project and sample are kept in RAM and
put back after; the transport is left stopped; refused while a take records, a sample loads or the clock is
external. Memory while it runs: 1.1 MiB sample (freed after) + two Projects + the meter (kept). Emulator column:
tools/bench.py (writes build/BENCH-EMULATOR.TXT; with the unit's BENCH.TXT as argument, prints unit/emulator per
case). Unit, v0.2.0 (2026-12-11; the audio code is the same on roll-all): mean / p99 / peak DEFLT 22.1 / 27.7 / 29.6 %,
FX 24.5 / 30.6 / 34.7, STRES 34.3 / 41.2 / 46.4. Emulator the same day: 13.9 / 14.0 / 14.3, 14.8 / 14.9 / 15.2,
20.4 / 21.2 / 21.5. Unit / emulator: mean 1.6-1.7, p99 1.9-2.1, peak 2.1-2.3 (not the 1.33 guessed). So an emulator
figure times 1.7 for the mean and 2.3 for the peak, uncharged. BENCH has no inserts or PERFORM effects. Why (emulator
session's reply, build/REPLY-emulator-timing.md): its audio_load charges no cache at all. That first run had the unit's
USB audio open on a computer, worth 3-4 points; again with it closed (unit session 28, same day): mean 19.3 / 21.1 /
30.6 %. The emulator's cycles plus cache_report.estimate() at UNIT_COSTS (with code-fetch stalls, smpltrek-re branch
l1p-sequence-stalls, not merged) give 19.1 / 20.9 / 30.1. Budget with: unit mean = 1.02 x the estimate, p99 = 1.04 x,
plus 3-4 points with USB audio open. Peaks up to 19 % over the estimate (DEFLT 28.1 against 23.5, STRES 43.1 against
36.5), not explained (the estimate already includes the screen's drawing evicting the audio path). Largest in STRES, percent
of the block: Engine::render 3.6, settings_for 2.8, cer_drive_stereo 2.8, cer_crush 2.5 (two thirds misses: its 16 KiB
tables), cer_play_stereo 2.1 (over half misses). The unit profile's 9 % memset is a sampling artefact (0.44 %).
MAX, the worst case (2026-12-14, user; a fourth case from 2026-12-16, user, so STRES stays as in v0.2.0 and
compares across builds and Enaga versions): STRES plus TONE on every track (the dearest insert) and every PERFORM effect
held at full pressure, REVERSE heard; measured choices in bench.hpp. The emulator with cache costs gives 47.4 / 54.1 /
57.2 % (mean / p99 / peak) against STRES's 30.5 / 36.4 / 37.3. On a unit, expect about 48 / 56 % (x 1.02 / 1.04),
peaks maybe a fifth higher, plus 3-4 with USB audio open. Not in it: USB Multitrack stems, a take recording.
STRESS.CMY (tools/profile.py) is MAX's project, without the held effects.

Docs and project settings (2026-12-09): README.md and docs/MANUAL.md (the controls as they are now; the "Controls" list
near the top of this file is the first version's). Pictures: `tools/shots.py docs/screens`; retake them when a screen
changes. Settings: PROJECT, SELECT right: GLITCH, FLASH, AUTOPLAY (params.hpp, the last of GlobalParam), so they save
with the project like any global and scenes leave them alone; F1 + CLR spares them. Checked in the emulator: a scene
recall tears 436 pixels with GLITCH on, 0 off; pads hold still with FLASH off; AUTOPLAY off survives a power cycle and
comes up stopped.

Scene quantize (user, 2026-12-09): PROJECT settings, SCENES OFF / STEP (1/16) / BEAT / BAR, default OFF. The engine
makes the change (Engine::cue, take_cue), at the start of the block its tick falls in (up to 1.3 ms early) and before
triggers, so the downbeat is the new scene's; from the main loop it would come late and the old scene would play it.
The main side copies and clamps the scene first and makes the noise grids its SCALEs need (regenerate_grid waits
meanwhile); the old scene's swung trigger still to come is dropped. Same STEP again calls it off, another replaces it,
the transport stopping lets it in after the 5 ms fade, a new sample or BENCH drops it. tests/test_scenes.cpp.

Play from the top (user, 2026-12-09): a block with tick 0 in it (F5, F1 + F5, autoplay, a take, MIDI start; not MIDI
continue) starts every track over, muted ones too: pattern, playhead, crusher and tone state, pending swing,
modulator phases (Modulators::restart; a Turing loop keeps what it has become, DRIFT its points). The delay and
reverb are left to ring. Before, tracks went on from wherever rendering while stopped had taken them.

Playhead as a long exposure (user, 2026-12-09: it strobed, seen in the wasm Enaga): the screen draws every 50 ms, so a
line at the playhead jumps about on a loop shorter than about 200 ms. The engine logs where each track starts each
block (trail_, the last 128 blocks); Engine::trail makes that a light per column, held 25 ms and faded over 150, and
draw_barcode adds it to the waveform's bars (not the background: that pulsed a bigger area than the line). The line
itself fades out as a frame covers 10-40% of the segment (playhead_focus). OVERVIEW's trigger frames fade over 240 ms
from mid-grey. tests/test_trail.cpp.

Effects (settled with the user, 2026-12-09). Character: Oval, Jan Jelinek, Nobukazu Takemura (user): warm digital,
erosion, smear and dust, and skipping as melody (bells, toys, loops out of phase); not harsh bit noise.

Both below are tested on the host and in the emulator only: not yet heard by anyone, nor run on a unit (2026-12-10).

Performance page (2026-12-09, done): F1 + F6, perform.hpp. Held upper pads SKIP REVERSE DROPOUT FREEZE SEEK PHASE AGE; no
tape stop (user); micro-loop and fast skip are one pad. Lower pads choose the tracks that feed them (Engine::perform_feed,
none = all; not saved). Pressure pushes; knob A the start (a project parameter each), B the reach. A ring of the fed
bus's last 2.7 s (int16 x 8192, 512 KiB), written whenever SKIP or PHASE isn't looping it. They run before the delay and
reverb return, and the sends stay clean; USB Outs are before them. Loop lengths are note values, so SKIP stays on the
beat whenever it is pressed. FREEZE: Echo and Space; frozen with LOSS 0 the delay's TONE is bypassed (it dulled the
loop: 0.75 of its level after 12 s, now 1.0). Cost (emulator, stress project 19.7 %): 0 with nothing held, up to 0.9 %
each, 1.8 % for four. tests/test_perform.cpp.

COLOUR insert (2026-12-09, done): SELECT's second set, kInsert and A B MIX, appended to TrackParam (files still load).
insert.hpp: CHIME (four modes of a free bar, struck by the mid's change; after the filter), DUST and TONE (before the
chain), TWIN in Engine::play_twin. Cost of eight on the stress project (20.2 %): CHIME +5.8, TWIN +4.4, DUST +6.9,
TONE +7.2 (p99 29.6 %). BENCH's STRES has none of them. tests/test_insert.cpp.
HALO and VOWEL (user chose them 2026-12-16; WARP and EDGE dropped as too close to SPEED modulation, WOBBLE and DUST;
a control for softer seams, hard cuts to crossfades, was considered and dropped by the user the same day: the hard
cuts are part of the idea). HALO: four
allpass diffusers and a line in one loop a side (the sides' lengths differ), lowpassed (SOFT), feedback for BLUR's
-60 dB time; its lines live in TONE's rings (one type at a time), and after a reset it zeroes what it is about to read
that it hasn't written since (a reset of eight at once can't clear 500 KB in one block). The diffusers hold the lows back
(an allpass's delay at DC is (1 + g) / (1 - g) its length), so the loop is counted as 9,500 frames, not the lines'
6,650. A drone on one of the loop's resonances rings up to ~11 dB at the longest BLUR; the output's soft limit holds it
at 1.0. VOWEL: three band-passes (formants of U O A E I, man's voice, x0.7-1.8 by SIZE). MAX with each on all eight in
place of TONE, emulator mean: TONE 31.4, HALO 33.1, VOWEL 27.0 (MAX stays TONE: comparable across builds).
Found by its test, older than it: a one-shot ending exactly with a block started again and looped (play: m < count).

Drift (user, 2026-12-10; done the same day, not yet run on a unit): scenes changing by themselves, for playing along and
for leaving it on. Ceremony isn't song-oriented, so no chains to set up (user). Tracks cross one at a time when what they
play comes round (SEEP), so mixtures are normal and F1 + STEP keeps one. STRAY and the dice in empty cells: liked (user);
mutes don't drift (user). drift.hpp chooses (SCENES as a 4 x 4 map, moves to the cell above, below or beside; each track
at 480 s down to 4 s on average, exponential waits); Engine::seep crosses, as cue() does for a scene: a drone's last block
is faded out, a sequence changes on its pattern's first step. A track touched by hand is held for 3 min; storing,
recalling, F1 + OK and DRIFT from OFF let go. Tracks that can't be heard don't move. kSceneDrift / kSceneStray appended to
GlobalParam (files still load). No measurable cost with DRIFT at its most on the stress project. tests/test_drift.cpp.
Not done: a hand recall that seeps.

The big roll (user, 2026-12-10; built the same day on the branch roll-all, not yet run on a unit or listened to): F1 + CLR
on OVERVIEW rolls everything on all eight tracks; CLR takes it back. dice.cpp: odds in tables (Claude's guesses, to tune by
ear), each track plain with an oddity or two. LEVEL, mute, solo and all globals spared. THRESHOLD is chosen from the
window's own values, for 2-12 hits of 16; a modulator on PERLIN X / Y is kept slow and shallow, with a hit in the first
four steps wherever it goes (a pattern starts over whenever its window moves, so a fast one never got to its hits). The
undo keeps tracks that drifted since, and ends with a scene recall or a load. Cost (emulator, ten rolls): 17-22 %, 14 %
before. tests/test_dice.cpp. Possible next: the same dice for DRIFT's empty cells; undo for OK and F1 + OK.

Creep (2026-12-16, user: one knob a track, wrap at the ends, sequences too, in the big roll only, scenes exact): CREEP
(kCreep, appended: older projects load with it 0), SLICE's fourth knob (kSliceSlots: a kTrackSlot entry is the selected
track's parameter on the global page). creep_hz: the segment's length goes by once in 10 min (1) to once a second (100),
signed. Engine::creep moves the playing segment (Track::start/end) from home (the one set: TrackShared::segment_*,
which scenes and saves keep) by a creep offset that wraps within the sample (starts 0 to frames - len); a step shorter
than the segment shifts index and twin_index back by it, so the playhead stays on its frame and only the loop's seam
moves. Only while the transport runs and the track is heard (muted tracks hold). Back home on a new segment serial
(recall, DRIFT's crossings, OK, a sample) and at play from the top. TrackShared::now_start/now_end/now_serial publish
where it plays; Engine::segment_now is what the screens draw (SCENES cells draw the stored ones). Normal rolls skip
CREEP and depths onto it; the big roll: 70 % off, else 1-45 either way (once in 10 min to once in about 35 s).
tests/test_creep.cpp. The big roll's high-pass resonance now stays at 0-30 (rolling CREEP shifted the dice's sequence
and test_dice found a resonant high-pass on a bass fundamental saturating at 1.000; the released odds could do it too).
Over 5,000 rolled tracks about one in a thousand still peaks 0.9-0.999, resonant low-passes with drive: left.

Visualizer (user, 2026-12-16; built the same day on branch creep, not yet run on a unit): abstract, not a port of the
Rust ceremony's. Four sketched in the browser (moiré, ink in water, sediment, scratched disc); the user chose ink in
water. visual.cpp: eight currents (a whirl round a source each, circling slowly) on a 33 x 33 grid, spread between; the
field 16-bit, carried along them to the nearest pixel and faded by TRAIL; drones pour at their source, hits and new
segments drop rings. F1 + F2 (user); pads as on PERFORM (performing(): kPerform or kVisual; perform_press opens
PERFORM only from PERFORM); PERFORM effects also on the picture; knobs TRAIL STIR TEAR POUR appended to GlobalParam
(files still load). 30 fps while it shows (frame_rate). Cost, stress project on the emulator: audio unchanged (29.6 %),
L2 misses an audio frame 2.9 (OVERVIEW: 9.6); the picture ~2 % of the processor once its loops went to cl6x kernels
(cer_ink_whirl, cer_ink_advect, cer_ink_show; as GCC C++ it was 15 %). engine_.playing is never set: the transport is
enaga::clock::running(). Found while measuring: on OVERVIEW, __c6xabi_divull took 13 % of the processor, from
normalized_levels: the stress project's modulators move every segment, so the level cache misses every frame and each
lane worked out 84 columns' bounds with two 64-bit divides each. Now stepped without a divide (exactly len * x / w); the
13 % went to idle. Left: the misses' scattered sample reads, 5.7 L2 misses an audio frame (0xc04273f0, in
normalized_levels); the audio's time didn't change with them on the emulator.

GCC audio code to cl6x (user, 2026-12-17): profiled by function on the stress project (BENCH MAX, TONE on every track),
the GCC code worth moving was Insert::tone's loops (5.7 % of the processor: its mix, crossfade and block_level) and
settings_for's parameter loop (2.6 %, ~54 cycles a parameter). Now cer_peak2, cer_tone_mix and cer_settings (bounds
tabled in Engine::init), held bit for bit to the old loops in tests/test_kernels.cpp; cl6x pipelines them at ii 4, 4
and 7. Stress project on the emulator, mean / p99 / peak: 29.6 / 32.6 / 33.0 % -> 24.0 / 25.1 / 25.4 % (unit estimate
~39 -> ~32 %). Left in GCC: Engine::render (3 %, spread thin) and Modulators::step (1.5 %, branchy).

Visualizer, LATHE and folded effects (user, 2026-12-17): of morphs sketched in the browser for VALUE (suminagashi,
drain / fountain, record, blotting paper, then lathe and tape crossing suminagashi with record) the user chose lathe,
without a record label in the middle; and asked that the PERFORM effects stay when let go. kVisLathe appended to
GlobalParam (files still load); VALUE on the visualizer turns it (F1: in fives), not the track. Lathe: each track's
source drawn to a needle at radius 12 + 6.6 t, every track cutting its level there, whirls down to 10 %, fade up to 14
times slower, rings giving way to marbling drops (Visual::push: a point d out goes to sqrt(d^2 + area), 5 steps a drop,
at most 2 steps a frame); the view turned with the disc by cer_ink_turn, a row a call (a nested loop became a reloading
SPLOOP the emulator cannot run). Effects now work on the field before it is shown (tears once, SEEK a jump at a time,
AGE's wear an eighth a frame, PHASE halved); shown_ dropped. Stress project on the emulator: the visualizer 2.3 % of
the processor, 3.0 % at LATHE 100; audio unchanged (27.6 / 28.5 / 28.5 %).

Modulators following another track's triggers (user, 2026-12-17): the original ceremony linked tracks only through ENV's
SOURCE (here since v0.1); TRIG always listened to its own track. Now kModFrom, appended to ModParam (files load with
OWN): 0 its own track, 1-8 that one. Engine::fire offers every track's modulators the trigger
(Modulators::trigger(from, self, p)); one rendered earlier in the block hears it the next block, as its own did. Not
SOURCE reused: rolls set SOURCE at random, so old projects' TRIG modulators would have changed. MOD page: FROM after
RANGE while SYNC is TRIG (WAVE's setup fills two pages; TURING's spills onto a third); the line under the scope ON T3,
ENV's SOURCE as T5. The big roll (user: "a small chance"): of the modulators that move something, not ENV, not a
window's slide, 20 % become TRIG FROM a track in sequence and not muted (all MODEs rolled first), RATE 125-160 (a wave
over in 0.2-0.8 s). tests/test_from.cpp; test_dice: 560 links of 2,730 that could. The extra draws reshuffled the rolls and test_dice's
1,000 tracks alone found one at 1.000: a sequence, resonant low-pass (42) with DRIVE 29, nothing linked. The big roll now
caps a low- or band-pass's RESONANCE at 30 where DRIVE is on or moved (user agreed, as for the high-pass): that track
0.996.

TUNE (user, 2026-12-17; phasing sequences turned down the same day: two tracks seldom share a pattern and segment, so
there is nothing to phase against): kTune appended to GlobalParam, in PROJECT's empty fourth slot, the Turing SCALE's
scales (kScaleDegrees moved to params.cpp). settings_for: s.rate = tuned_speed(knob and modulator together) (user:
modulators snap too, so they play melodies); effective[kSpeed] the tuned speed. Counted in semitones from 1.00, sign
kept, nearest degree or the next octave's root; slower than 1/16 untouched (passing through standing still). SPEED's
knob shows the note (+7, <+7 backwards) through ParamPage::set_user. Spared by page rolls, like BPM. Rolls unchanged:
they already favour octaves. tests/test_tune.cpp.
Then (user, 2026-12-17) BENCH's MAX by insert type, tools/bench.py, mean: HALO 31.0, DUST 26.5, TONE 25.7, CHIME 25.3,
TWIN 24.8, VOWEL 24.8, none 20.3. MAX now has HALO (kBenchInsert; BLUR 100). Profiled: Insert::halo's own C++ was 4.0 %
of the processor, mostly the loops reading the line's tail and writing the block into it (GCC: a 4-cycle wait after each
load); now cer_line_read / cer_line_write (ii 2): MAX 31.0 -> 29.3 % mean. Left: cer_space_allpass, 5.4 %, already
cl6x but waiting on memory (72 L1D misses an audio frame): eight HALOs' lines are 64 KB each, 512 KB in all, twice L2.

Sample previews (user, 2026-12-17: "a way to preview a sample before you load it"; chose: starts by resting on a file,
and ducks the tracks): enaga::wav::StreamPlayer (in Enaga 1.0.0) on a 256 KiB ring from init, so a file of any length
plays from the card without loading. service_preview follows the browser's cursor: 250 ms on a .WAV opens it, once,
from the top; another file, a folder or leaving the browser closes it. preview_on_ while opening/filling/playing; audio
ducks the tracks to 0.25 (about 20 ms each way) and adds the preview at MASTER, clamped, after Take::process (takes stay
unducked and without it). The hint line shows position/length while it plays. Checked on the emulator: a 44.1 kHz mono
sine at its pitch and level, a 48 kHz stereo file bit-exact, the tracks 0.039 -> 0.010 RMS under it and back after.

Review fixes (2026-12-18, from an outside review the user passed on): a project read goes into incoming_, not project_
(which saves write from), and its sample path and name wait in loading_path_ / incoming_name_ until its sample has
loaded; a plain sample's path waits the same way. So a save while a project loads saves the old one whole, and a WAV
that fails leaves the path saved with the project alone. sample_loaded clears roll_count_ (a page roll's undo put the
old project's values on the new). tests/test_app.cpp drives the whole app (keys, pads, VALUE, a card in memory, each
case in a fork) and failed on all three before.

app.cpp split (2026-12-18, user: "go ahead with splitting app.cpp", as the review suggested): mechanically, by
section. app.hpp holds the Ceremony class (its state and every member's declaration) and the screen tables
(namespace cer_app); the bodies are out of line, unchanged: app.cpp (lifecycle, main loop, input, perform pads, pages,
tracks, takes), app_roll.cpp (rolls and their undo), app_scenes.cpp (scenes, DRIFT), app_bench.cpp, app_files.cpp
(browser, preview, loading, saving), app_screens.cpp (every screen's drawing, LEDs), app_visual.cpp. 123 functions
before and after; the 21 emulator screens match pixel for pixel but for five caught a moment apart (playheads, a
modulator's phase). The image grew 4 KB (inlining across files no longer happens).

Everything at once (2026-12-18, the review's combined-load test; tools/load.py, emulator): STRESS.CMY (BENCH MAX: HALO
x 8, modulators), then + USB Multitrack 8 stems, + a take, + the visualizer at LATHE 100, + all seven PERFORM effects
held (checked on screen), then 12 s of all of it. Audio mean / p99 / peak: 27.8 / 28.6 / 28.8 % -> USB 31.6 / 32.6 /
32.8 -> take 32.2 / 33.2 / 33.4, and the visualizer and PERFORM add nothing measurable (the visualizer is main context).
0 overruns; USB 287,329 packets, 0 empty; the take SAVED TAKE001.WAV, nothing lost. The unit's BENCH.TXT (older code,
no MAX case) ran 1.7-1.8 x the emulator's mean and 2.4 x its peak (STRES 46.4 % peak against 19.5), above the 1.33 the
scripts assume: everything at once might reach roughly 60 % mean and 80 % peak on a unit. Next: BENCH on the unit with
the current build (MAX included) for this app's real ratio, and the same stack played on the unit.

BENCH on the unit (2026-12-18, build 413b80d), peak / mean / p99: DEFLT 26.3 / 19.7 / 25.5, FX 29.6 / 22.2 / 28.6,
STRES 44.1 / 31.2 / 38.7, MAX 75.2 / 62.5 / 70.9: 1.5 x the emulator's mean (DEFLT) up to 2.1 x (MAX), peaks 1.9-2.5 x,
not the 1.33 the tools assume. MAX's gap is cache misses: eight HALOs' lines were 508 KB, twice L2.
16-bit HALO lines (user: "go ahead", then "sounds fine" on the unit): each sample a small float, a sign, 5 bits of
exponent (from 2^-28) and 10 of mantissa (up to just under 4), the mantissa cut toward zero so every tail dies out
(cer_line_read16 / cer_line_write16 / cer_allpass16 in loops.ti.c; ii 4-6 against the floats' 2-3). Tried first and
dropped: plain int16 rounded (the last steps circulate: a -83 dB floor of hiss) and truncated (long tails cut off
near -61 dB). tests/test_insert.cpp's HALO figures match the floats' (the longest tail falls 1 dB faster). On the
unit: MAX 69.8 / 57.0 / 63.2, STRES 41.3 / 29.8 / 35.9, DEFLT and FX unchanged; Enaga's peak since start 86.4 %
(was 91.5); 0 overruns.

The since-start peak (Enaga's AUDIO_LOAD_PEAK, 86.4 %) is BENCH's switch to MAX, timed on the unit: every HALO and all
seven PERFORM effects start in one block, in the bar BENCH doesn't measure. HALO cleared what it reads ahead of its
writes a sample at a time for 70 ms after each reset (every HALO at once from the top): now one or two memsets a line.
On the emulator a restart from the top with eight HALOs went from +10.0 to +4.2 points over steady play (44.0 to
38.2 %); on the unit the peak went to 82.9 %. What is left is mostly the first block (about 3 points of work on the
emulator), most likely cold caches on the unit.

BENCH's worst case (user, 2026-12-18: "profile everything to make sure that we are appropriately looking at the max
load"). MAX never had BODY on: STRES routes knob D to an ENV modulator whose output sat at -0.93..-0.72, so BODY stayed
at 0 in all 24,000 track-blocks. Each choice swept alone on MAX with BODY 100 (tools/bench.py, emulator, every variant
with its own ENAGA_BUILD; mean / peak; MAX 38.7 / 39.7): every modulator a WAVE 39.8 / 40.2 (TURING 38.2, ENV 37.7);
TUNE on 39.3 / 40.3; sequenced, every 1/16T step (THRESHOLD 0) 38.9 / 43.5, the hits' peaks; BOUNCE, GAP 0, 28.3 /
44.4 (GAP 100: 34.4 / 38.7): eight trains starting in one block, its per-sample loop; CHIME 29.3, DUST 30.5, TONE
29.8, TWIN and VOWEL 28.9; LPG 38.6, NOTCH 35.8; SEEK, SKIP and PHASE heard within 0.1 of REVERSE; BODY off 35.1.
Together (WAVE + TUNE + sequenced): HALO 40.6 / 44.7, BOUNCE 40.6 / 49.0, half and half 40.6 / 47.0. So MAX is now
that (HALO), and a fifth case, MAXB, is it with BOUNCE: the emulator's higher peak; HALO's cache misses, which only
the unit charges, may make MAX the higher there. STRES is unchanged (still comparable). BENCH, emulator, peak / mean /
p99: DEFLT 14.0 / 13.7 / 13.8, FX 15.0 / 14.6 / 14.7, STRES 20.0 / 19.1 / 19.9, MAX 44.7 / 40.6 / 43.1, MAXB 48.8 /
40.6 / 46.4. tools/load.py (STRESS.CMY = the new MAX): 38.8 / 39.2 / 42.7 (mean / p99 / peak), + USB 43.0 / 45.7 /
46.9, + take, visualizer, PERFORM 43.1 / 45.8 / 47.3, 0 overruns. Profile (stress + USB + take): cer_allpass16 (HALO)
9.5 % of the time, cer_biquad2_body_stereo 4.8 %, cer_drive_stereo 3.0 %. At the unit's 1.9-2.5 x on peaks MAXB
could reach 90-100 %: to measure on the unit; BOUNCE's loop to cl6x (as TONE's and HALO's went) is the lever.
BOUNCE's loop to cl6x (user: "move BOUNCE's loop to cl6x", same day): cer_grain_catch (the whole block's dry frames,
first: a bounce only sounds frames caught before it) and cer_grain_play (a bounce's frames with its fades as selects),
Insert::bounce stepping in runs between the bounces' starts (the wait taken down by whole runs, exact under 2^24).
Bit-identical to the per-frame loop over 31 M frames (4 GAPs x 3 GRAVITYs x 2 MIXes x blocks of 64, 63, 17, 1, with
strikes in trains and clamped input; a scratch test, and a deliberately broken fade did differ). MAXB 48.8 / 40.6 /
46.4 -> 31.8 / 27.5 / 30.2 (peak / mean / p99): under MAX again.
On the unit (2026-12-19, d3d0195, Enaga c9977b6: still "1.0.0", with card_space), peak / mean / p99: DEFLT 23.6 /
19.7 / 22.6, FX 26.9 / 21.7 / 25.4, STRES 39.6 / 30.2 / 35.2, MAX 70.8 / 62.0 / 66.9, MAXB 49.0 / 41.5 / 47.3; 0
overruns, Enaga's peak since start 84.4 %. Unit / emulator on MAX and MAXB about 1.5-1.6 x (peak and mean), under the
1.9-2.1 x feared: BODY on all eight is about 5-6 points of MAX on the unit; kept as it is (user asked "is body too
heavy to keep?": no).

Design review (build/DESIGN_REVIEW.md), worked through with the user 2026-12-18. Agreed, in this order:
1. Undo for every roll: CLR also takes back OK and F1 + OK. DONE: only the segments, MODEs and DIVISIONs come back
   (segment_before_, segment_tracks_ in app_roll.cpp), one level like the others; a scene store or recall, a load,
   or a track drifting elsewhere drops it. Notices "REROLLED  CLR: UNDO" / "8 REROLLED  CLR: UNDO" (21 characters
   fit). test_app: four cases.
2. Takes that start in the past: F1 + F4 as now, but the take begins N whole bars back (off / 4 / 8 / 16; a fixed
   buffer of about 64 s, as many whole bars as fit). BUILT: PAST, a project setting after all (appended to the
   globals like GLITCH and the rest; old projects get the default, 8), alone on PROJECT's third group. Take keeps a
   history of the mix, 2^22 frames of 24-bit stereo (87 s, 24 MiB, at init), with the last 32 bar lines; every take
   is written to the card from it in poll() (the main loop), as fast as the card's ring takes it. Reaching back:
   at most kPastMax (64 s; the other 23 s are room for a slow card), never before the transport last started or the
   clock jumped back (F1 + F5). Cost: +0.3 points of audio load on the emulator (13.3 to 13.6 % on a plain project).
   A 7.3-minute sample (the cap) still loads beside it. test_take: past cases (5 bars, as far as has run, a restart,
   off, 20 BPM: 5 bars fit).
   PROJECT status, part one, BUILT: UNSAVED beside NAME. A digest (FNV-1a) of the bytes a save would write
   (write_project, shared with save_project), against the last load's or save's; checked on opening PROJECT and
   twice a second while it shows. Kept over a restart as UNSAVED=1 in SETTINGS.TXT (the autosave restores the
   changes, not the save), until the next load or save. test_app: five cases. Part two, the card's recording time
   left, needs Enaga: it has no free-space call (enaga::files has info() and read/list, nothing for the volume). With it, PROJECT status, on the
   PROJECT page only: a mark for unsaved changes, the recording time left on the card (keep it uncluttered).
3. FILTER: BODY on knob D (saturation between the two stages, 0 = as now) for LP, HP and BP; D per type for the new
   ones: LPG (D: DECAY), then NOTCH (D: WIDTH). Appended to TYPE.
   BUILT (BODY and LPG): kFilterD appended to the track params (BODY, 0-100 %, default 0; filter_param names it by
   TYPE, DECAY for LPG: 40 ms-2.56 s); kLowPassGate appended to TYPE. BODY: cer_biquad2_body_stereo, a cubic soft
   clip of k y + c (k = 1 + 7 BODY, c = BODY^2 / 4, normalised to unit small-signal gain) on the first stage's
   output, fed back into its recursion: ii 43 against the plain kernel's 10 (the clip is in the loop-carried
   chain), about 0.55 % of a block a track on the emulator, only when BODY > 0. LPG: struck by reset_dsp (a hit,
   play from the top) and a drone's loop coming round (play()); for 3 blocks the gate opens to 0.3 + 0.9 x the
   block's peak, then falls by DECAY; the cutoff goes 40 Hz x (CUTOFF / 40)^gate, the level x gate glided across
   the block; coefficients remade each block while it moves. The response drawn is LPG's open curve. Not in the
   dice's fresh filter odds at first; then, at the user's ask, the dice reach the new filters (below).
   NOTCH BUILT: kNotch appended; two notches, WIDTH (knob D) spreading them 2^WIDTH either side of CUTOFF, Q 0.5 +
   6 RESO. filter_design (params.cpp) is the one design, the engine's and FILTER's drawing. Dice (user: "dice rolls
   should be able to hit the new filters"): of the filters that aren't left open, LP 45, HP 22, BP 15, LPG 10 (cutoff
   110-180, DECAY 10-70), NOTCH 8 (cutoff 60-150, WIDTH 0-80); BODY 15-60 on 30 % of the LP / HP / BP ones. Over
   4000 rolls: LPG 5 %, NOTCH 4 %, BODY 12 % of tracks. tests/test_filter.cpp (NOTCH measured on the tone alone:
   the drive, never bypassed, adds harmonics), tests/test_dice.cpp.
4. BOUNCE insert (GAP, GRAVITY): one train per track at a time, attacks while it bounces pass dry; short trains.
   BUILT: kInsertBounce appended (after the colour chain, with HALO / VOWEL). Struck by what strikes LPG (a hit, a
   drone come round); catches up to 250 ms of the start in TONE's memory; bounces GAP (30-600 ms) after it, each gap
   GRAVITY's ratio (0.9-0.5) of the last, each 0.8 as loud, each as long as the gap after it; ends under 1 ms gaps
   or below 0.03. Insert::before keeps a strike through a change of type (reset() had dropped the first one). The
   dice reach it as one of the inserts. tests/test_insert.cpp.
4b. FILTER's live spectrum (user, 2026-12-18: before MUTATE; before the filter, not after or both). BUILT: the engine
   copies the selected track's sound, mono, into a 4096 ring in colour() after the drive (Engine::scope, only while
   FILTER is open); the screen takes a 2048 FFT of it every 33 ms (main context), a column the loudest bin in its
   span, peaks at once and falling 48 dB/s; drawn dim and solid under the curve, a full-scale sine at the 0 dB line,
   -72 dB the floor.
5. MUTATE on OVERVIEW knob D, with track locks.
   MUTATE BUILT, committed 7c1a1b6. LOCKS BUILT (user: long press; a scene recall overrides): kLocks appended (a
   bitmask global, saved, on no page). A track pad held kLockMs (800) where a press selects the track toggles it;
   locked tracks are out of the big roll, MUTATE, F1 + OK and DRIFT's `can`; OK, knob rolls and recalls still change
   them. Rolls now restart only the tracks they roll (restart_tracks), so a locked one plays on. A padlock over the
   meter on OVERVIEW. tests: test_app (hold, release, roll, F1 + OK, MUTATE, DRIFT, recall).
   kMutate appended (global, saved with the project, initial 100 = the big roll). Below 100, F1 + CLR runs
   mutate_track (dice.cpp) on each track with odds 2m + 5 % (retrying until one changes); each setting with odds
   m + 5 %; distances interpolated on the review's columns (0/10/30/60/100 %). Pattern: 32 nearby windows and
   thresholds, the one nearest the wanted hits-differ with about as many hits. Applied in place (apply_in_place):
   values at once, set_segment only where it moved, a reset only where MODE changed. CLR undoes in place. 0 %:
   nothing, and the undo kept. tests: test_dice (each strength's reach), test_app (F1 + CLR, CLR, 0 %).
6. The visualizer: PERFORM pressure, and HALO / DUST following their insert's MIX. BUILT (2026-12-19): Visual::frame
   takes each effect's amount as PERFORM's cells show it (knob + pressure x PRESSURE); SKIP's band thins with its
   loop (16, 8, 4, 2 rows, 1 for the tone), REVERSE runs the currents faster, DROPOUT's bands wider and more, FREEZE
   wears the held ink (its WEAR), SEEK jumps every 8 frames down to 2, PHASE's lag 1-24 by amount (was by time),
   AGE's pace x 0.25-1.75. HALO and DUST: the insert's effective MIX (Track.halo / dust floats). Checked in the
   emulator: SKIP, PHASE, DROPOUT at pressure 0 and 120.
   Pressure (user: "pressure on the skip pad seems to ramp very quickly"; logged on the unit 2026-12-19, SKIP pad):
   light 1,450-1,550 raw, pressure ~0; medium raw 2,300-2,700, pressure starting at 27 (~0.3 s in) and wandering
   27-55 while held "steady"; hard 3,200-3,300, starting at 75, 126 within ~0.3 s; a slow lean 0-98 smoothly over
   ~10 s, most of it between raw 2,200 and 2,900. Enaga's pressure starts at the whole cubed reading, not from 0
   (firmware, deliberate). SKIP's steps were 1/16 at pressure 13, 1/32 at 32, tones from 51: a medium press ran
   through all three. Now (user: "do 1 and 2"): 1/4 under 0.10, 1/8 to 0.35, 1/16 to 0.55, 1/32 to 0.75, the 21
   tones over 0.75-1 (from the default 15 %: 1/16 at pressure ~25, 1/32 at ~51, tones from ~76); and Perform::stay
   holds SKIP's, REVERSE's and SEEK's step while held until the amount is kStay (0.04, ~5 of pressure) past the
   next edge, kStayTone (0.006) between tones. SKIP's knob in a saved project: 25-34 now 1/8 (was 1/16), 40-54 1/16
   (was 1/32), 55-74 1/32 (was a tone), 75+ a lower tone than before. Not done: a rise at the press (pressure swept up from 0), left out.
7. Insert refinements: CHIME strikes vary, DUST in clusters, TONE breathing in its window, VOWEL's formants lagging.
Later, not soon: rhythmic digital errors. Not wanted (user): CREEP capture, gradual scene recall, sample
substitution, scene editing, COMB, DUAL, roll marks, preview controls; the review's other inserts and visual modes.

Still to build: the list above, from 2.
Overwrites (2026-12-16, user: "go ahead"): LOAD PROJECT asks first, as LOAD SAMPLE does, both OK:LOAD CLR:KEEP
(pending_is_project_). F1 + STEP keeps the cell's old contents (before_store_, stored_scene_); CLR, the one-level undo,
undoes whichever came last, a store or a roll: a store forgets the roll's undo and a roll the store's; a new sample or a
project drops it. SAVE PROJECT AS asks before saving over another project on the card (save_as_asking: not for the
project's own name, which SAVE PROJECT also saves over at once): OK:SAVE CLR:KEEP. Ask says what the dialog's OK does.
Decided (user, 2026-12-16): DRIFT's empty cells keep OK's roll (not the big roll); scene quantize stays OFF by default;
no 60 fps screens (30 at most, if ever). Backlog (user): a visualizer mode, as the original ceremony had.
Dropped (user, 2026-12-16): scratches (spots in a segment the playhead trips on the same way every pass). Segments loop
several times a second, so a scratch only changes the loop's waveform: what ceremony does with segments, in miniature.
