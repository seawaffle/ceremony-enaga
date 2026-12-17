// The visualizer (F1 + F2): ink in water. Eight unseen currents, one a track, circle the screen and stir a grey field;
// a drone pours ink where its current is, a hit drops a ring that spreads, a track crossing to a new segment a bright
// one. A crushed track's ink is blocky, a HALO one's wide and soft, a DUST one's specked about. The PERFORM effects
// held act on the picture too. Main context: the app's draw. The field is 16 bits a pixel (two of them: 64 KiB), and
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
        bool drone, crush, halo, dust;
        bool hit, cross;                              // since the last frame: a trigger; a new segment
    };
    struct Knobs { float trail, stir, tear, pour; };  // 0-1

    bool init(uint32_t seed);                         // allocates the field; false if there was no room
    void clear();                                     // no ink, no rings
    // One frame, `dt` seconds after the last: steps the ink (unless FREEZE is held), then draws it with the held
    // effects (PerformEffect bits, `held_s` how long each has been) into `pixels`, greys 0-15, 128 x 128.
    void frame(const Track *tracks, const Knobs &knobs, uint32_t held, const float *held_s, float dt, uint8_t *pixels);

private:
    static constexpr int kGrid = 33, kRings = 24, kSlips = 8;
    struct Ring { float x, y, r, life, v; bool blocky, wide; };
    struct Slip { int y, h, dx, life; };

    float random();
    void step(const Track *tracks, const Knobs &knobs, float dt, int dir);
    void source(int t, float &x, float &y) const;
    void put(int x, int y, float v);
    void effects(const Track *tracks, const Knobs &knobs, uint32_t held, const float *held_s, uint8_t *px);

    uint16_t *field_ = nullptr, *back_ = nullptr;     // the ink, 0-65535, and the one written next
    float vx_[kGrid * kGrid] = {}, vy_[kGrid * kGrid] = {};
    Ring rings_[kRings] = {};
    int ring_count_ = 0;
    Slip slips_[kSlips] = {};
    int slip_count_ = 0;
    float angle_ = 0;                                 // the currents' slow round
    uint32_t seed_ = 1, frames_ = 0;
    uint8_t shown_[kSize * kSize] = {};               // the last frame drawn, before the effects: FREEZE holds it
    uint8_t strip_[16 * kSize] = {};                  // SKIP's: the rows it repeats
    int strip_y_ = -1, strip_h_ = 0;
    int seek_x_ = 0, seek_y_ = 0;
    int bands_[3][3] = {};                            // DROPOUT's: where, how wide, which way
    int band_count_ = 0;
};

}  // namespace ceremony
