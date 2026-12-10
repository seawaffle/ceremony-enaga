// DRIFT: scenes as places the piece wanders between, not sections of a song. The sixteen scenes are a 4 x 4 map, as the
// SCENES screen shows them; now and then one track moves to a cell beside another, and Ceremony has it become that
// scene's track, or, in an empty cell, whatever the dice give it. This only chooses which track moves, when and where to
// (main context); Engine::seep does the crossing, when the track's loop comes round.
//
// DRIFT is how often: each track every 8 minutes to every 4 seconds on average, by chance. STRAY is how far they go
// their own ways: at 0 they all follow the piece from place to place, the next only once everyone has come; at 100 each
// walks alone. In between, a track that is due does the one or the other by chance.
#pragma once

#include <enaga/dsp.hpp>

#include <stdint.h>

namespace ceremony {

float drift_seconds(int drift);              // DRIFT (1-100): how often each track moves, on average

class Drift {
public:
    static constexpr int kCells = 16, kWide = 4, kWalkers = 8;
    static constexpr uint32_t kHoldMs = 3 * 60 * 1000;   // how long a track worked on by hand stays put

    void seed(uint32_t s) { random_ = enaga::dsp::Random(s); settle(-1); }
    // Everything in one cell and free to move (a scene recalled or stored); -1: in any one of them.
    void settle(int cell);
    void release() { for (bool &h : held_) h = false; }
    // Track t was worked on: it stays, and isn't on its way any more.
    void touch(int t, uint32_t now) { held_[t] = true; touched_[t] = now; going_[t] = -1; }
    bool held(int t, uint32_t now) const { return held_[t] && now - touched_[t] < kHoldMs; }

    // Time gone by: true if a track is due, and which (going(t) is then where to). `can`: a bit for each track that may
    // move; those held or on their way don't. Once it has crossed, arrived(t); if it won't, stay(t).
    bool step(uint32_t now, int drift, int stray, uint32_t can, int &track);
    void arrived(int t) { if (going_[t] >= 0) at_[t] = going_[t]; going_[t] = -1; }
    void stay(int t) { going_[t] = -1; }

    int at(int t) const { return at_[t]; }
    int going(int t) const { return going_[t]; }     // -1: nowhere
    int place() const { return place_; }             // where the piece is, or is going
    int together() const;                            // the cell every track is in, or -1

private:
    int beside(int cell);
    float wait();

    enaga::dsp::Random random_{0x0D21F7u};
    int at_[kWalkers] = {}, going_[kWalkers] = {-1, -1, -1, -1, -1, -1, -1, -1}, place_ = 0;
    uint32_t touched_[kWalkers] = {}, last_ = 0;
    bool held_[kWalkers] = {};
    float left_ = 1.0f;                              // until the next move, in average waits
};

}  // namespace ceremony
