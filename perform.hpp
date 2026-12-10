// The performance page's effects (F1 + F6), played on the pads and heard while held, on the bus of the tracks that feed
// them. The bus is always being written to a ring of its last 2.7 s, so a pad has something to work on the moment it
// goes down. Four effects read the ring in place of the bus, the last one pressed heard: SKIP repeats the last
// moment, the loop shortening from a 1/4 note to a 1/32 and then to a tone; REVERSE plays what has just gone by
// backwards, a chunk at a time; SEEK jumps about the last 2 s, always by whole 1/16s, so it stays on the beat; PHASE
// repeats the last 1/4 in the left and a slightly shorter one in the right. Then DROPOUT's holes and AGE's wear.
// (FREEZE is the delay's and the reverb's: Engine.) With nothing held the bus is not touched. Audio context, except
// init.
#pragma once

#include <stdint.h>

#include "ringhead.hpp"

namespace ceremony {

enum PerformEffect { kPfSkip, kPfReverse, kPfDropout, kPfFreeze, kPfSeek, kPfPhase, kPfAge, kPerformEffects };
extern const char *const kPerformNames[kPerformEffects];

class Perform {
public:
    static constexpr uint32_t kSize = 131072;      // frames: 2.73 s, a power of two
    static constexpr int kCells = 128;             // the ring's peaks for the screen, 1,024 frames each

    struct Settings {
        uint32_t held = 0;                         // a bit an effect
        int reader = -1;                           // which of SKIP, REVERSE, SEEK, PHASE is heard, or -1
        float amount[kPerformEffects] = {};        // 0-1
        float beat = 24000.0f;                     // a quarter note, frames
    };

    bool init();   // main context: its memory (the first time: 512 KiB) and a silent start
    void process(float *l, float *r, int n, const Settings &s);

    // What an amount is: SKIP's loop in quarter notes, or its tone (`hz`, then 0 is returned), a pentatonic.
    static float skip_beats(float amount, float *hz);
    static float reverse_beats(float amount);
    static float seek_beats(float amount);

    // For the screen.
    volatile uint8_t peaks[kCells] = {};           // 0-255
    volatile uint32_t at = 0;                      // the next frame written
    volatile uint32_t head[2] = {};                // where the left and the right are read
    volatile bool reading = false;
    volatile float wear = 0;                       // AGE's, 0-1

private:
    void begin(int reader, float beat, const Settings &s);
    float random();

    int16_t *ring_ = nullptr;                      // L R pairs, x 8192 (+-4: eight tracks can pass +-1)
    int reader_ = -1;
    float wet_ = 0;
    RingHead heads_[2];
    uint32_t end_ = 0;                             // SKIP and PHASE: the loop's end, the moment the pad went down
    int countdown_ = 0;                            // REVERSE and SEEK: frames to the next jump
    uint32_t seed_ = 0x9E3779B9u;
    int gate_left_ = 0;                            // DROPOUT
    bool gate_open_ = true;
    float gate_ = 1;
    float wear_ = 0, tone_[2] = {}, held_[2] = {}, hold_phase_ = 0;   // AGE
};

}  // namespace ceremony
