// ceremony's reverb: eight feedback delay lines through a Hadamard matrix, running at its own rate (RATE, 4-24 kHz).
// (Floats: int16 lines truncate too, an erosion of their own that cut clean tails short; tests/test_space.cpp.)
// The lines are sized in steps of that rate, not in seconds, so lowering RATE makes the space
// larger and pitches its tail down, as slowing a tape would; DECAY stays in seconds. ERODE truncates what goes back
// round to fewer bits, towards zero, so the tail grows coarser as it falls and then stops. HOLD chooses how its
// output comes back to 48 kHz: interpolated (0) or held, step by step (100). Audio context, except init.
#pragma once

#include <stdint.h>

namespace ceremony {

class Space {
public:
    static constexpr int kLines = 8;
    static constexpr int kLineSize = 4096;   // steps a line holds: the longest line at SIZE 100, with room
    // Where each line starts after the last: 3 L2 lines (384 B) past its size, so the eight write heads, at the
    // same index, fall in different cache sets (16 KiB apart they shared one L1D set; STRATA's HALL finding).
    static constexpr int kLineStride = kLineSize + 96;
    static constexpr int kDiffusers = 2;
    static constexpr int kDiffuserSize = 512;
    static constexpr float kMinRate = 4000.0f, kMaxRate = 24000.0f;

    struct Settings {
        float size = 0.5f;    // 0-1: the lines' lengths, 0.3-2.6 x the base
        float decay_s = 2.0f; // to -60 dB
        float tone = 0.5f;    // 0 dark - 1 bright
        float rate = 16000.0f;
        float erode = 0.0f;   // 0: clean - then 16 bits down to 3 at 1
        float hold = 0.0f;    // 0 interpolated - 1 held
        bool freeze = false;  // no new input and nothing lost, but what ERODE takes
    };

    bool init();              // main context: its memory (the first time: 132 KiB) and a silent start
    void set(const Settings &s);
    // Adds `mix` x the reverb of in_l / in_r to out_l / out_r.
    void process(const float *in_l, const float *in_r, float *out_l, float *out_r, int n, float mix);
    // Lengths of the lines in steps for `size` (0-1), at present.
    static float line_length(int line, float size);

private:
    static constexpr int kMaxSteps = 40;   // a block's steps at most: 64 frames at 24 kHz is 32 (lines are longer)
    void prepare();           // when the settings change: lengths' targets, gains, filter and erosion

    Settings settings_;
    bool changed_ = true;                // settings_ moved since prepare()
    float *lines_ = nullptr;             // kLines lines of kLineSize, kLineStride apart
    float *diffusers_ = nullptr;         // kDiffusers x 2 (L, R) x kDiffuserSize
    uint32_t at_ = 0;                    // the write position, in steps (masked per line)
    uint32_t diffuser_at_ = 0;
    float length_[kLines] = {};          // now, gliding towards target_
    float target_[kLines] = {};
    float gain_[kLines] = {};
    float damp_[kLines] = {};            // one-pole lowpass state per line
    float damp_coeff_ = 0.5f;
    float erode_levels_ = 0.0f;          // levels each line's value is truncated to (0: none)
    float phase_ = 0.0f, inc_ = 1.0f / 3.0f;   // steps a frame
    float sum_l_ = 0, sum_r_ = 0;        // the input since the last step
    int count_ = 0;
    float prev_l_ = 0, prev_r_ = 0, cur_l_ = 0, cur_r_ = 0;   // the last two steps' output
};

}  // namespace ceremony
