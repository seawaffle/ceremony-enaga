// The visualizer (F1 + F2): ink in water. Eight unseen currents, one a track, circle the screen and stir a grey field;
// a drone pours ink where its current is, a hit drops a ring that spreads, a track crossing to a new segment a bright
// one. A crushed track's ink is blocky, a HALO one's wide and soft, a DUST one's specked about, each as far as its
// MIX. The PERFORM effects held act on the ink itself, as hard as they are pushed (their knob and the pad's
// pressure), so what they leave stays when they are let go and the currents carry it on.
// LATHE (VALUE) turns the water into a spinning disc: each track a needle at its own radius cutting its level into a
// groove, its hits dropping marbling (suminagashi) that pushes the grooves out of true; the view turns with the disc,
// so the needles stand at the top. Main context: the app's draw. The field is 16 bits a pixel (two of them: 64 KiB), and
// the currents are worked out on a 33 x 33 grid and spread between, so a frame stays a small share of the processor
// and of the cache the audio shares.
#pragma once

#include <stdint.h>

namespace ceremony {

class Visual {
public:
    static constexpr int kSize = 128;                 // the screen's
    struct Track {
        float level;                                  // 0-1 as heard; 0 muted or stopped
        bool drone, crush;
        float halo, dust;                             // the insert's MIX, 0-1, when it is that type; else 0
        bool hit, cross;                              // since the last frame: a trigger; a new segment
    };
    struct Knobs { float trail, stir, tear, pour, lathe; };   // 0-1

    bool init(uint32_t seed);                         // allocates the field; false if there was no room
    void clear();                                     // no ink, no rings
    // One frame, `dt` seconds after the last: steps the ink (unless FREEZE is held), works the held effects into it
    // (PerformEffect bits, `held_s` how long each has been, `amount` how hard, 0-1, as the audio has it: the knob plus
    // the pad's pressure), and draws it into `pixels`, greys 0-15, 128 x 128.
    void frame(const Track *tracks, const Knobs &knobs, uint32_t held, const float *held_s, const float *amount,
               float dt, uint8_t *pixels);

private:
    static constexpr int kGrid = 33, kRings = 24, kDrops = 8, kDropSteps = 2;
    struct Ring { float x, y, r, life, v; bool blocky, wide; };
    // A marbling drop: spread over `steps` frames, each pushing the ink about (x, y) out by `area` more square pixels
    // and filling the middle with `tone` (ink, or clear water: 0).
    struct Drop { float x, y, area; uint16_t tone; int steps; };

    float random();
    void step(const Track *tracks, const Knobs &knobs, float dt, int dir);
    void source(int t, float &x, float &y) const;
    void put(int x, int y, float v);
    void push(const Drop &d);
    void effects(const Track *tracks, const Knobs &knobs, uint32_t held, const float *held_s, const float *amount);

    uint16_t *field_ = nullptr, *back_ = nullptr;     // the ink, 0-65535, and the one written next
    float vx_[kGrid * kGrid] = {}, vy_[kGrid * kGrid] = {};
    Ring rings_[kRings] = {};
    int ring_count_ = 0;
    Drop drops_[kDrops] = {};
    int drop_count_ = 0;
    uint8_t tone_ = 0;                                // a bit a track: its next drop ink or clear water
    float angle_ = 0;                                 // the currents' slow round
    float lathe_ = 0, spin_ = 0;                      // LATHE, 0-1; how far the disc has turned, radians
    uint32_t seed_ = 1, frames_ = 0;
    uint8_t radius_[64 * 64] = {};                    // a quarter of the screen: each pixel's whole pixels out from the middle
    uint16_t strip_[16 * kSize] = {};                 // SKIP's: the rows caught, the first of them repeated
    int strip_y_ = -1, strip_h_ = 0;
    int seek_x_ = 0, seek_y_ = 0;
    int bands_[3][3] = {};                            // DROPOUT's: where, how wide, which way
    int band_count_ = 0;
};

}  // namespace ceremony
