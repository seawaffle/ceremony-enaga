// ceremony's sound engine, run in the audio callback: eight tracks playing segments of one sample, each through
// sample-rate reduction, bit crushing, overdrive and a filter, panned into the mix and sent to a shared delay and
// reverb.
//
// The main context talks to it through parameter values (TrackShared, `global`: one int16_t write each, read at
// the start of every block) and a few single words with serial numbers for the things that must change together.
#pragma once

#include <enaga/clock.hpp>

#include <enaga/abi.h>
#include <enaga/dsp.hpp>

#include "modulation.hpp"
#include "insert.hpp"
#include "params.hpp"
#include "perform.hpp"
#include "perlin.hpp"
#include "sample.hpp"
#include "echo.hpp"
#include "space.hpp"

namespace ceremony {

constexpr int kTracks = 8;
struct TrackSnapshot;   // project.hpp

// One track's state shared with the main context.
struct TrackShared {
    // Written by the main context.
    volatile int16_t values[kTrackParamCount] = {};
    volatile int16_t mods[kMods][kModParamCount] = {};
    volatile int8_t route[kTrackParamCount] = {};    // modulator 0-3 driving the parameter, or -1
    volatile int8_t depth[kTrackParamCount] = {};    // -100 to 100 %
    // The segment, in frames of the sample: write start and end, then bump `segment_serial`.
    volatile uint32_t segment_start = 0, segment_end = 0, segment_serial = 0;
    // The grid in use: write `grid`, then bump `grid_serial`; the old grid is free once `grid_seen` matches.
    PerlinGrid *volatile grid = nullptr;
    volatile uint32_t grid_serial = 0;
    volatile uint32_t reset_serial = 0;             // bump to reset DSP and playback (scene recall)
    volatile bool mute = false, solo = false;

    // Written by the audio context, for display and the handshakes above.
    volatile uint32_t grid_seen = 0;
    volatile uint32_t playhead = 0;          // frame of the sample
    volatile int step = 0;                   // perlin step 0-15
    volatile uint32_t triggers = 0;          // counts triggers, for flashing the pad
    volatile bool sounding = false;
    volatile float rate = 0;                 // frames of the sample per output frame, signed
    volatile float peak = 0;                 // the block's peak, after level and pan
    volatile float mod_out[kMods] = {};      // each modulator's output
    volatile int16_t effective[kTrackParamCount] = {};   // each parameter after modulation
    // The segment as it plays: CREEP moves it, never segment_start and segment_end (a scene's stays where it was).
    // For segment_serial `now_serial`; Engine::segment_now reads it.
    volatile uint32_t now_start = 0, now_end = 0, now_serial = ~0u;
};

class Engine {
public:
    void init();

    // ---- main context ----
    TrackShared track[kTracks];
    volatile int16_t global[kGlobalParamCount] = {};
    // FILTER's spectrum: the sound of track `scope_track` (-1: none) as it reaches its filter, mono, into the ring
    // `scope`; `scope_at` counts the frames written.
    static constexpr uint32_t kScope = 4096;
    volatile int scope_track = -1;
    volatile uint32_t scope_at = 0;
    float scope[kScope] = {};
    // The performance page: the pads held (a bit a PerformEffect), their pressure, which of those that read the ring
    // was pressed last (-1 none), and the tracks that feed them (a bit a track; 0: all).
    volatile uint32_t perform_held = 0, perform_feed = 0;
    volatile uint8_t perform_pressure[kPerformEffects] = {};   // 0-127
    volatile int perform_reader = -1;
    const Perform &perform() const { return perform_; }
    volatile bool playing = false;           // the transport gate
    // The sample: set it (or null), then wait for sample_released() before freeing the one it replaces.
    void set_sample(const Sample *sample) { sample_ = sample; sample_serial_ = sample_serial_ + 1; }
    bool sample_released() const { return sample_seen_ == sample_serial_; }

    // Track t's values and modulators from a snapshot (clamped), and its mute and solo if `gates`; not its segment.
    // Either context.
    void load_track(int t, const TrackSnapshot &s, bool gates = true);
    // A scene waiting for its moment: `tracks` (kTracks, clamped) replace the tracks at the next clock tick that is a
    // multiple of `every`, before anything triggers on it, or once the transport has stopped. The audio context does
    // it, as the main one would be late: the old scene would play the first step. `grids`: a track's noise grid to
    // go with it, where its SCALE differs (null: keep). Both must stay as they are until cues_taken() goes up, or
    // uncue(), after which it can no longer happen.
    void cue(const TrackSnapshot *tracks, PerlinGrid *const *grids, uint32_t every) {
        cue_grids_ = grids;
        cue_every_ = every;
        __atomic_signal_fence(__ATOMIC_SEQ_CST);   // what the pointer leads to is written before it
        cue_ = tracks;
    }
    void uncue() { cue_ = nullptr; }
    uint32_t cues_taken() const { return cues_taken_; }
    // One track's change waiting for its moment, as cue() is a scene's: `s` (clamped) replaces track t, all but its mute
    // and solo, when what it plays comes round: a drone's loop, faded out in its last block, or a sequence's pattern,
    // on the new one's first step. Not while the transport is stopped or the track can't be heard. `grid` as cue()'s.
    void seep(int t, const TrackSnapshot *s, PerlinGrid *grid) {
        seep_grid_[t] = grid;
        __atomic_signal_fence(__ATOMIC_SEQ_CST);
        seep_[t] = s;
    }
    void unseep(int t) { seep_[t] = nullptr; }
    uint32_t seeps_taken(int t) const { return seeps_taken_[t]; }
    // Counts every change the audio context makes to the tracks' values: the same before and after reading them, they
    // belong together.
    uint32_t changes() const { return changes_; }

    // Track t's playhead as a long exposure, for the screen: 20 frames a second can't follow a loop of 10 ms, and
    // showing where it is at each one makes it jump about. Each of `w` columns across the segment [start, end) gets
    // 0-1: 1 where it is playing, fading over about 150 ms once it has gone by. A loop shorter than that is a glow.
    void trail(int t, uint32_t start, uint32_t end, int w, float *out) const;
    // Track t's segment where it plays now, moved by CREEP: the one set until the audio context has taken that up.
    void segment_now(int t, uint32_t &start, uint32_t &end) const;
    // How much of its segment track t plays in one of the screen's frames (50 ms): 1 or more, all of it.
    float sweep(int t, uint32_t start, uint32_t end) const;

    // ---- audio context ----
    void render(const float *in, float *out, uint32_t frames);
    // The last block's clock ticks and whether the clock ran, for what follows the mix in the same block (a
    // take): ticks() hands each block's out once.
    enaga::clock::Tick block_ticks[32];
    uint32_t block_tick_count = 0;
    bool block_running = false;

    volatile float master_peak[2] = {};

private:
    static constexpr uint32_t kTrailBlocks = 128, kTrailRead = 112;   // what is read stays clear of what is written
    static constexpr uint32_t kSilent = ~0u;
    volatile uint32_t trail_[kTrailBlocks][kTracks];   // where each track began to play in each of the last blocks
    volatile uint32_t trail_count_ = 0;                // blocks written

    struct Settings {                        // one track's values for a block, after modulation
        bool sequence;
        int division;
        float rate;                          // frames of the sample per output frame, signed
        int wx, wy;
        float threshold;
        float cutoff, resonance;
        int filter;
        float filter_d;                      // FILTER's knob D, 0-1: BODY, or LPG's DECAY
        float drive, tone;
        int bits;
        float decimate;                      // Hz, >= 48000 off
        float level, pan, send_d, send_r;
        int insert;                          // InsertType
        float insert_a, insert_b, insert_mix;
        float creep;                         // CREEP, -100 to 100
    };
    struct Track {
        float index = 0;                     // playback position in the segment, frames
        uint32_t start = 0, end = 0, serial = ~0u, reset_serial = 0;   // the segment playing: home, moved by creep
        uint32_t home_start = 0, home_end = 0;   // the segment set (a scene's), where creep starts from
        uint32_t creep = 0;                  // frames past home, wrapping round within the sample
        float creep_frac = 0;                // and the part of a frame not moved yet
        bool idle = true;                    // sequence mode: waiting for a trigger
        int mode = -1;
        int step = -1;                       // the pattern's step last played, 0-15; -1: starting over
        int wx = -1, wy = -1;
        int32_t pending = -1;                // frames until a swung trigger, -1 none
        int fade = 0;                        // frames of de-click fade-in left
        // DSP state
        float srr[5] = {};                   // the sample-rate reducer's state (loops.h)
        float tilt[2] = {};   // the tone tilt's lowpass, L and R
        float filter_state[16] = {};   // cer_biquad2_stereo: both stages, both sides (never reset, as before)
        enaga::dsp::BiquadCoefficients c1, c2;
        int filter_type = -1;
        float cutoff = -1, resonance = -1, width = 0;
        float lpg = 0;                       // LPG: the gate, 0 shut to 1 open (its cutoff and its level)
        int strike = 0;                      // LPG: blocks of a strike still to be heard (a hit, a loop come round)
        float gain_l = 0, gain_r = 0;        // the ramped pan gains
        float level = 0, pan = 0;            // the smoothed level and pan
        bool snap = true;                    // jump the smoothers (first block, scene recall)
        Modulators mods;
        Insert insert;
        float twin_index = 0;                // TWIN: the second playhead
        bool twin_idle = true;
        int twin_fade = 0;
        bool twin_on = false;
        bool leaving = false;                // faded out at the end of its loop, for seep()
        uint32_t seep_blocks = 0;            // how long a seep has waited
    };

    void settings_for(int t, Settings &s, const float *mod);
    void creep(Track &tr, float amount, uint32_t frames, int n);
    void play(Track &tr, const Settings &s, float *l, float *r, int from, int to);
    void play_twin(Track &tr, const Settings &s, float *l, float *r, int from, int to);
    void fire(int t, Track &tr, const Settings &s);
    void reset_dsp(Track &tr);
    void take_cue();
    void take_seep(int t);
    void change_track(int t, const TrackSnapshot &s, PerlinGrid *grid, bool gates);
    void colour(Track &tr, const Settings &s, float *l, float *r, int n);

    const Sample *volatile sample_ = nullptr;
    volatile uint32_t sample_serial_ = 0, sample_seen_ = 0;

    const TrackSnapshot *volatile cue_ = nullptr;
    PerlinGrid *const *volatile cue_grids_ = nullptr;
    volatile uint32_t cue_every_ = 1, cues_taken_ = 0;

    const TrackSnapshot *volatile seep_[kTracks] = {};
    PerlinGrid *volatile seep_grid_[kTracks] = {};
    volatile uint32_t seeps_taken_[kTracks] = {}, changes_ = 0;

    static constexpr int kCrushSize = 8192;
    int16_t *crush_tables_ = nullptr;         // 15 tables of kCrushSize + 1 (16 KiB each), x 1/32767
    // Each track parameter's bounds for cer_settings (init): min, max, max - min, and whether it can be modulated.
    float param_lo_[kTrackParamCount] = {}, param_hi_[kTrackParamCount] = {}, param_range_[kTrackParamCount] = {};
    int8_t param_can_[kTrackParamCount] = {};
    Track tracks_[kTracks];
    float rms_[kTracks] = {};
    float gate_ = 0;                         // transport fade, 0-1
    float dc_[6][2] = {};                    // DC blockers: the delay and reverb sends, the master

    Perform perform_;
    float perform_push_[kPerformEffects] = {};   // the pressure, smoothed
    Echo delay_;
    Space reverb_;
};

}  // namespace ceremony
