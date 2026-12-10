// The perlin noise grid each track's sequencer reads: 64 x 64 values in 0-1, a 4 x 4 window of which is the
// track's 16-step pattern (ceremony's src/audio/sequencing). Generated in the main context.
#pragma once

#include <stdint.h>

namespace ceremony {

constexpr int kGridSize = 64;
constexpr int kWindowSize = 4;
constexpr int kMaxWindowPos = kGridSize - kWindowSize;
constexpr int kSteps = kWindowSize * kWindowSize;

struct PerlinGrid {
    float values[kGridSize * kGridSize];

    // scale: noise units per cell, 0.01 (smooth) to 0.5 (busy).
    void generate(uint32_t seed, float scale);
    float get(int x, int y) const { return values[y * kGridSize + x]; }
};

// Track t's noise: the same at every SCALE, and for good, as scenes keep only where in it their windows are.
inline uint32_t track_noise_seed(int t) { return uint32_t(42 + t); }

// Whether step 0-15 of the window at (wx, wy) triggers at `threshold`.
inline bool perlin_trigger(const PerlinGrid &g, int wx, int wy, int step, float threshold) {
    return g.get(wx + step % kWindowSize, wy + step / kWindowSize) > threshold;
}

}  // namespace ceremony
