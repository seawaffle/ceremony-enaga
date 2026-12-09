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

enum BenchCaseId { kBenchDefault, kBenchEffects, kBenchStress, kBenchCases };
extern const char *const kBenchCaseNames[kBenchCases];   // 5 characters at most
constexpr int kBenchBars = 8;            // measured a case, after one bar not measured (the start)
constexpr uint32_t kBenchFrames = 288000;   // the bench's own sample: 6 s of stereo at 48 kHz
constexpr int kBenchTempo = 120;

// Fills `p` with a case for a sample of `frames` frames: every track sounding on its own segment.
//   DEFLT  every parameter at its initial value (a fresh project, as ceremony starts)
//   FX     DEFLT with both sends full on every track, the delay's wear all on, the reverb at 24 kHz and largest
//   STRES  the heaviest project: every track droning at 2x through every stage, all 32 modulators routed to
//          everything, both effects worn (tests/test_stress_project.cpp writes it for tools/profile.py too)
void bench_project(int which, Project &p, uint32_t frames);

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
