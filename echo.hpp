// ceremony's delay: a stereo tape-ish echo whose repeats wear as they go round. The damage is in the feedback loop,
// so it compounds: the first echo is clean, each later one a worse copy. LOSS: each pass at a lower sample rate
// and fewer bits (truncated towards zero) and a little darker. WOBBLE: the read point drifts (wow) and shakes
// (flutter), so pitch wanders further with every repeat. SKIP: short chunks of what is read drop out or stutter
// (replay the chunk before), more and more holes as repeats pile up. SMEAR: diffusion in the loop, echoes blurring
// into a wash. FREEZE: no new input, feedback 1, the wear still working: the loop disintegrates. Lines are int16
// (a delay's sound goes round tens of times, not the reverb's thousands: 16 bits do not erode it). Audio context,
// except init.
#pragma once

#include <stdint.h>

namespace ceremony {

class Echo {
public:
    static constexpr int kSize = 65536;            // frames a line holds (1.37 s): a power of two
    // The right line starts this far after the left: 3 L2 lines past its size, so the two read heads and the two
    // write heads (each pair at the same index) don't share a cache set (128 KiB apart, they did in both caches).
    static constexpr int kRightAt = kSize + 192;
    static constexpr int kMaxChunk = 48 * 64;      // SKIP's longest chunk, frames
    static constexpr float kMaxDelay = 62000.0f;   // frames: room left behind it for a stutter and the wobble
    static constexpr int kSmearers = 2;
    static constexpr int kSmearSize = 512;

    struct Settings {
        float seconds = 0.375f;
        float feedback = 0.3f;    // 0-0.95
        float tone = 0.6f;        // 0 dark - 1 bright, in the loop
        bool ping_pong = false;
        float loss = 0, wobble = 0, skip = 0, smear = 0;   // 0-1
        bool freeze = false;
    };

    // `seconds` for the TIME dial's synced divisions at `bpm`: halved until it fits a line.
    static float fit(float seconds);
    bool init();              // main context: its memory (the first time: 264 KiB) and a silent start
    void set(const Settings &s);
    // Adds `mix` x the echoes of in_l / in_r to out_l / out_r.
    void process(const float *in_l, const float *in_r, float *out_l, float *out_r, int n, float mix);

private:
    void prepare();           // when the settings change
    void next_chunk();        // SKIP: the next chunk's length and what it does
    float random();           // 0-1

    Settings settings_;
    bool changed_ = true;
    bool snap_ = true;           // the first time set after init: no glide from the default
    int16_t *lines_ = nullptr;   // L, R: kSize each, x 16384 (+-2)
    float *smear_ = nullptr;     // kSmearers x 2 (L, R) x kSmearSize
    uint32_t at_ = 0, smear_at_ = 0;
    float target_ = 18000.0f, current_ = 18000.0f;   // the delay in frames: gliding, so changing it bends pitch
    float feedback_ = 0.3f, tone_coeff_ = 0.5f, smear_g_ = 0.0f;
    float hold_inc_ = 1.0f, hold_levels_ = 0.0f;     // LOSS: the rate (steps a frame) and levels (0: none)
    float tone_[2] = {}, hold_phase_ = 0.0f, held_[2] = {};
    // WOBBLE
    uint32_t seed_ = 0x2545F491u;
    float wow_ = 0, wow_target_ = 0, wow_timer_ = 0, flutter_phase_ = 0, wobble_now_ = 0;
    // SKIP: the chunk playing (blocks left, its mode and offset) and the one after
    int chunk_left_ = 0, chunk_blocks_ = 16, mode_ = 0, next_mode_ = 0, next_blocks_ = 16;
    float offset_ = 0, gain_ = 1.0f;
};

}  // namespace ceremony
