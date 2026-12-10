// A track's insert, the COLOUR screen's second set of knobs: one effect of a chosen type. CHIME: a small metal bar
// tuned to a note, that every cut strikes (after the colour chain and the filter). DUST: crackle and hiss that come and
// go with the track's own level, like its surface (before them, so it is coloured with it). TONE: a window of 5-36 ms
// of the track held and crossfaded into a drone at the window's pitch, a new one caught now and then (before them).
// TWIN, a second playhead, is the Engine's: it needs the sample. Every knob is open to the modulators. Audio context,
// except init.
#pragma once

#include <stdint.h>

#include "ringhead.hpp"

namespace ceremony {

enum InsertType { kInsertOff, kInsertChime, kInsertTwin, kInsertDust, kInsertTone, kInsertTypes };

// What the knobs are, for each type. A: CHIME NOTE, TWIN DRIFT, DUST DENSITY, TONE PITCH. B: CHIME RING, TWIN WIDTH, DUST
// GRAIN, TONE HOLD. Both 0-100 (here 0-1); the third is MIX.
float chime_hz(float a);          // a pentatonic, 110 Hz - 3.5 kHz
float chime_ring_s(float b);      // 0.1-6.4 s to -60 dB
float twin_drift(float a);        // how much faster the twin is: 0-0.06
float dust_rate(float a);         // crackles a second, 1-400
float tone_hz(float a);           // a pentatonic, 27.5 - 220 Hz
float tone_hold_s(float b);       // 0.12-8 s; 0: for good

class Insert {
public:
    static constexpr int kPartials = 4;
    static constexpr uint32_t kRing = 8192;   // frames of each of TONE's two rings

    bool init(uint32_t seed);                 // main context: 64 KiB for TONE
    void reset();                             // silent, as it was after init
    void recatch() { stale_ = true; }         // the track plays something else now: TONE is due a new window
    // The types that come before the colour chain, then the one after it; each does nothing for the others.
    void before(int type, float a, float b, float mix, float *l, float *r, int n);
    void after(int type, float a, float b, float mix, float *l, float *r, int n);

private:
    float random();
    void dust(float a, float b, float mix, float *l, float *r, int n);
    void tone(float a, float b, float mix, float *l, float *r, int n);

    uint32_t start_seed_ = 1, seed_ = 1;
    int type_ = kInsertOff;
    // CHIME
    float note_ = -1, ring_s_ = -1;
    float chime_a1_[kPartials] = {}, chime_a2_[kPartials] = {}, chime_in_[kPartials] = {};
    float chime_state_[2 * kPartials + 1] = {};       // y1, y2 a partial, then the last input
    // DUST
    float level_ = 0, tick_[2] = {}, to_tick_ = 0;
    // TONE
    int16_t *rings_ = nullptr;                // two: one sounds, the other is written
    uint32_t written_ = 0, end_ = 0, old_end_ = 0;
    int filled_ = 0;                          // frames in the one being written
    int sounding_ = -1, age_ = 0;             // which, and frames since it was caught; -1: none yet
    int swap_ = 0;                            // frames left of the crossfade between two windows
    bool stale_ = false, due_ = false;
    bool first_ = false;                      // the crossfade is from silence
    float caught_ = 0;                        // how loud it was
    RingHead heads_[2], old_heads_[2];
};

}  // namespace ceremony
