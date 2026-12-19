// BENCH (the file menu): the unit's own load figures, written to the card. After STRATA's (~/workspace/STRATA,
// core/bench.hpp): the emulator charges nothing for cache misses or DDR, so only the unit's load counts, and the
// emulator's figure times a guessed 1.33 is all we had. BENCH plays fixed cases against a sample it makes itself
// (the same on the unit and in the emulator, whatever is on the card), reads Enaga's load every audio block, and
// writes each case's peak, mean and p99 to <data folder>/BENCH.TXT. tools/bench.py runs it in the emulator and
// divides the two files case by case: the emulator-to-unit ratio for this app.
//
// This file has no Enaga in it: the cases, the meter the audio side fills, the report. app.cpp drives the run.
#pragma once

#include <stdint.h>

#include "project.hpp"

namespace ceremony {

enum BenchCaseId { kBenchDefault, kBenchEffects, kBenchStress, kBenchMax, kBenchMaxBounce, kBenchCases };
extern const char *const kBenchCaseNames[kBenchCases];   // 5 characters at most
constexpr int kBenchBars = 8;            // measured a case, after one bar not measured (the start)
constexpr uint32_t kBenchFrames = 288000;   // the bench's own sample: 6 s of stereo at 48 kHz
constexpr int kBenchTempo = 120;

// Fills `p` with a case for a sample of `frames` frames: every track sounding on its own segment.
//   DEFLT  every parameter at its initial value (a fresh project, as ceremony starts)
//   FX     DEFLT with both sends full on every track, the delay's wear all on, the reverb at 24 kHz and largest
//   STRES  every track droning at 2x through every stage, all 32 modulators routed to everything, both effects
//          worn: as in v0.2.0, so its figures compare with earlier units' and builds'
//   MAX    the most ceremony can be made to do: STRES with every track a sequence hitting on every 1/16T step, all
//          four modulators WAVEs, TUNE on, BODY, kBenchInsert on every track and, while it plays, every PERFORM
//          effect held hard (set in the app's service_bench). tests/test_stress_project.cpp writes it for
//          tools/profile.py
//   MAXB   MAX with BOUNCE in place of HALO, whose peak was the higher in the emulator (48.8 % to 44.7 %) until its
//          loop went to cl6x (31.8 %); kept to watch it, and for the unit, which charges cache misses
void bench_project(int which, Project &p, uint32_t frames);

// MAX's insert on every track, and which of the PERFORM effects that read the ring is heard: the dearest of each, in
// the emulator with its cache costs charged (2026-12-14, % of a block, mean / p99): an insert on all eight tracks,
// TONE 47.1 / 53.7, DUST 41.6 / 48.2, TWIN 40.2 / 47.3, CHIME 40.1 / 45.7, none 33.9 / 40.0; heard, REVERSE 47.4 /
// 54.1, SEEK 47.4 / 54.0, SKIP 47.1 / 53.7, PHASE 46.8 / 53.6. Every effect is held, at full pressure: FREEZE
// held or not makes no difference. Since TONE's loops went to cl6x (2026-12-17, tools/bench.py's MAX, mean / p99): HALO
// 31.0 / 31.9, DUST 26.5 / 27.3, TONE 25.7 / 26.8, CHIME 25.3 / 26.4, TWIN 24.8 / 25.7, VOWEL 24.8 / 25.7, none
// 20.3 / 21.2: HALO is now the dearest; 29.3 / 30.2 once its line's read and write went to cl6x too.
// 2026-12-18, tools/bench.py's MAX with BODY, mean / peak, against HALO's 38.7 / 39.7 (sweep in PLAN.md, "BENCH's
// worst case"): every modulator a WAVE 39.8 / 40.2, TURING 38.2, ENV 37.7; TUNE on 39.3 / 40.3; sequenced 38.9 / 43.5;
// BOUNCE (GAP 0) 28.3 / 44.4, CHIME 29.3, DUST 30.5, TONE 29.8, TWIN and VOWEL 28.9; LPG 38.6, NOTCH 35.8; heard,
// SEEK, SKIP and PHASE within 0.1 of REVERSE.
constexpr int kBenchInsert = kInsertHalo, kBenchReader = kPfReverse;
constexpr uint32_t kBenchHeld = (1u << kPerformEffects) - 1;

// The bench's sample: `frames` of stereo, noise and tones, the same every time.
void bench_fill(int16_t *data, uint32_t frames);

// Every block's load, per mille of the block (enaga::audio_load), as a histogram: the p99 without sorting or a
// buffer of samples. Filled by the audio side while armed; read by the main side once the audio side has let go.
struct BenchMeter {
    static constexpr int kBins = 1001;   // 0-1000 per mille; above lands in the last
    uint32_t bins[kBins];
    uint32_t blocks, peak;
    uint64_t sum;

    void reset();
    void add(uint32_t permille);
};

struct BenchResult {
    uint32_t peak = 0, mean = 0, p99 = 0, blocks = 0;   // per mille
    bool done = false;
    static BenchResult from(const BenchMeter &m);
};

// BENCH.TXT: a header, then a line a case ("DEFLT  21.3  14.0  15.2  6000"), percent of the block; cases not run
// say SKIPPED. Returns its length (`max` at least 512).
int bench_report(char *out, int max, const BenchResult *results, int bars, int tempo);

}  // namespace ceremony
