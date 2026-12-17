// A track's four modulators (ceremony's src/audio/modulation): Wave (six shapes, warp, fold), Turing (a looping
// random register) and an envelope follower. Stepped once per audio block, in the audio context.
#pragma once

#include <stdint.h>

#include "params.hpp"

namespace ceremony {

class Modulators {
public:
    // p: the four modulators' parameter values. rms: each track's output level last block (for EnvFollow).
    // out: each modulator's output, -1 to 1 (0-1 when unipolar).
    void step(const volatile int16_t (*p)[kModParamCount], uint32_t frames, float bpm, const float *rms, float *out);
    // Track `from` fired a sequence trigger: those of these (track `self`'s, parameters p) whose FROM is that track
    // restart or step at their next step, if TRIG-synced.
    void trigger(int from, int self, const volatile int16_t (*p)[kModParamCount]);
    void reset(uint32_t seed);
    void restart();           // play, from the top: waves at their start, Turing loops (as they now are) at step 1

private:
    struct Mod {
        float phase = 0;
        bool holding = false;          // TRIG one-shot finished
        float drift[4] = {};
        float steps[16] = {};          // Turing register values
        int step = 0;
        float value = 0, from = 0, target = 0, glide = 0, glide_len = 0;
        int seed = -1;                 // the seed `steps` came from
        float env = 0;
        bool fired = false;            // a trigger arrived since the last step
        int rate_value = -1;           // the RATE mod_rate_hz last turned into rate_hz (its exp2: on a change only)
        float rate_hz = 0;
    };
    void regenerate(Mod &m, int seed);
    void turing_advance(Mod &m, const volatile int16_t *p, float rate_hz);
    float random_bipolar();

    Mod mods_[kMods];
    uint32_t env_frames_ = 0;          // the block length env_rise_, env_fall_ were made for
    float env_rise_ = 0, env_fall_ = 0;
    uint32_t random_ = 0x1234567u;
};

}  // namespace ceremony
