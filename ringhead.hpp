// A place read in a ring of L R int16 pairs (loops.h, cer_ring_*), a side at a time: it runs one frame a frame, and
// every jump is a crossfade. For the performance effects and the TONE insert. Audio context.
#pragma once

#include <stdint.h>

#include <enaga/dsp.hpp>

#include "loops.h"

namespace ceremony {

struct RingHead {
    static constexpr int kJumpFade = 96;       // 2 ms: an ordinary jump's crossfade

    uint32_t pos = 0, old_pos = 0;             // `old`: what it jumped from, fading out
    int dir = 1, old_dir = 1;
    int fade = 0, fade_length = 1;             // frames left of the crossfade

    void jump(uint32_t to, int direction, int frames) {
        old_pos = pos;
        old_dir = dir;
        pos = to;
        dir = direction;
        fade = fade_length = frames;
    }

    // m frames of one side, at most what is left of a crossfade.
    void run(const int16_t *ring, uint32_t mask, int side, float *out, int m) {
        const float step = fade > 0 ? enaga::dsp::reciprocal(float(fade_length)) : 0.0f;
        const float g = fade > 0 ? 1.0f - float(fade) * step : 1.0f;
        cer_ring_read(ring + side, mask, pos, dir, old_pos, old_dir, g, step, out, m);
        pos += uint32_t(dir * m);
        old_pos += uint32_t(old_dir * m);
        if (fade > 0) fade -= m;
    }

    // The `loop` frames before `end`, round and round: the jump back comes a crossfade early, to a crossfade before
    // the loop, so a pass is exactly `loop`. Under 2,000 frames it is a tone, and one long crossfade: glassy, not a
    // buzz.
    void loop(const int16_t *ring, uint32_t mask, int side, float *out, int n, uint32_t end, int loop) {
        const int cross = loop < 2000 ? loop / 2 : kJumpFade;
        for (int i = 0; i < n;) {
            int left = int(end - pos) - cross;
            if (left <= 0 && fade <= 0) {
                int x = int(end - pos);          // a loop that has just got shorter may be nearer the end than that
                x = x > cross ? cross : x < 16 ? 16 : x;
                jump(pos - uint32_t(loop), 1, x);
                left = int(end - pos) - cross;
            } else if (left > loop && fade <= 0) {   // it has got shorter and this is before it: into it, in step
                jump(pos + uint32_t(left / loop * loop), 1, cross);
                left = int(end - pos) - cross;
            }
            int m = n - i;
            if (fade > 0) { if (fade < m) m = fade; }
            else if (left < m) m = left;
            if (m < 1) m = 1;
            run(ring, mask, side, out + i, m);
            i += m;
        }
    }
};

}  // namespace ceremony
