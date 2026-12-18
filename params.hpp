// Parameters: their ranges, defaults and how they are shown, as enaga::ui::Param tables. Every value is an int
// (stored as int16_t in the shared state); the engine maps them to DSP values (params.cpp).
#pragma once

#include <stdint.h>

#include <enaga/dsp/filter.hpp>
#include <enaga/ui.hpp>

namespace ceremony {

// ---- per track ----
enum TrackParam {
    kMode, kDivision, kSpeed, kLevel,                // PLAY
    kPerlinX, kPerlinY, kThreshold, kScale,          // SEQ
    kFilterType, kCutoff, kResonance, kPan,          // FILTER
    kDecimate, kBits, kDrive, kTone,                 // COLOUR
    kDelaySend, kReverbSend,                         // SENDS
    kInsert, kInsertA, kInsertB, kInsertMix,         // COLOUR, the second set: insert.hpp says what A and B are
    kCreep,                                          // SLICE: the segment sliding through the sample
    kFilterD,                                        // FILTER's knob D: what it is goes by the TYPE (filter_param)
    kTrackParamCount
};
extern const enaga::ui::Param kTrackParams[kTrackParamCount];
extern const char *const kTrackGroupNames[];
// INSERT A or B (`p`) as the type in the slot means it: its name and how it is shown.
enaga::ui::Param insert_param(int type, int p);

enum FilterType { kLowPass, kHighPass, kBandPass, kLowPassGate, kNotch, kFilterTypes };
// FILTER's knob D (kFilterD) as `type` means it: BODY for LP, HP and BP, DECAY for LPG, WIDTH for NOTCH.
enaga::ui::Param filter_param(int type);
// The filter's two stages for `type` at `hz`, RESO `resonance` and knob D `d` (0-1; only NOTCH's WIDTH shapes the
// curve), at 48 kHz: the engine's, and FILTER's drawing of it. LPG is a low-pass here (its gate moves the cutoff).
void filter_design(int type, float hz, float resonance, float d, enaga::dsp::BiquadCoefficients &c1,
                   enaga::dsp::BiquadCoefficients &c2);
float lpg_decay_s(int value);          // LPG's DECAY (0-100) to seconds, 0.04-2.56
constexpr int kDivisionCount = 9;
// Divisions in display order: 1/1 1/2 1/4 1/4D 1/8 1/8D 1/8T 1/16 1/16T, as clock ticks (96 to the quarter).
extern const int kDivisionTicks[kDivisionCount];
bool division_swings(int division);

// Modulation targets are the continuous track parameters; this says which are (and gives their order).
inline bool modulatable(int p) { return p != kMode && p != kDivision && p != kFilterType && p != kScale && p != kInsert; }

// ---- modulators: 4 per track ----
constexpr int kMods = 4;
enum ModParam {
    kModType, kModShape, kModSync, kModRate, kModDiv, kModFold, kModWarp, kModRange,
    kModProb, kModSmooth, kModLength, kModScale, kModSource, kModSeed,
    kModFrom,                      // whose triggers a TRIG-synced one follows: 0 its own track's, 1-8 that track's
    kModParamCount
};
enum ModType { kWave, kTuring, kEnvFollow };
enum ModShape { kSine, kTriangle, kSaw, kSquare, kExpDecay, kDrift };
enum ModSync { kSyncFree, kSyncTempo, kSyncTrigger };
extern const enaga::ui::Param kModParams[kModParamCount];
extern const float kModDivQuarters[8];
float mod_rate_hz(int value);          // kModRate's value (0-198) to Hz, 0.01-19.7

// ---- project ----
enum GlobalParam {
    kBpm, kSwing, kMaster, kSegMode,
    kSegMin, kSegMax, kDelayReturn, kReverbReturn,
    kDelayTime, kDelayFeedback, kDelayTone, kDelayPingPong, kDelayLoss, kDelayWobble, kDelaySkip, kDelaySmear,
    kReverbSize, kReverbDecay, kReverbTone, kReverbRate, kReverbErode, kReverbHold,
    kGlitch, kFlash, kAutoplay, kSceneQuantize,      // the project's settings (PROJECT, the second group)
    kPerfSkip, kPerfReverse, kPerfDropout, kPerfFreeze, kPerfSeek, kPerfPhase, kPerfAge,   // where each performance
    kPerfPush,                                       // effect starts (PerformEffect's order), and how far pressure pushes
    kSceneDrift, kSceneStray,                        // SCENES: tracks crossing to other scenes by themselves (drift.hpp)
    kVisTrail, kVisStir, kVisTear, kVisPour,         // the visualizer's knobs (visual.hpp)
    kVisLathe,                                       // and its VALUE
    kTune,                                           // SPEED snapped to a scale's notes (kScales; 0 OFF): tuned_speed
    kTakePast,                                       // how far back a take reaches: kTakePastBars (PROJECT, the third group)
    kMutate,                                         // OVERVIEW's knob D: how far F1 + CLR moves things; 100 the big roll
    kLocks,                                          // a bit for each track locked (a long press on its pad); on no page
    kGlobalParamCount
};
// Scale degrees in semitones, each list ending -1: kScales' (CHROM, MAJOR, MINOR, PMAJ, PMIN; 0, OFF, has none).
extern const int8_t kScaleDegrees[6][13];
// A speed (1 the sample's own pitch; below 0 backwards) on the nearest note of scale `tune`, counted in semitones from
// 1; its direction kept. Unchanged with tune 0 (OFF), or slower than 1/16 (four octaves down). `note`, if given: the
// semitones, or 0 where unchanged. Audio and main context.
float tuned_speed(float speed, int tune, int *note = nullptr);
// kSceneQuantize: what a scene recall waits for while the transport runs (0 nothing), and that in clock ticks.
extern const char *const kQuantizeNames[4];   // "OFF", "STEP", "BEAT", "BAR"
extern const int kTakePastBars[4];            // kTakePast's values in bars: 0 (OFF), 4, 8, 16
extern const int kQuantizeTicks[4];           // a STEP is a 1/16
extern const enaga::ui::Param kGlobalParams[kGlobalParamCount];
void fmt_decay(int value, char *out, int size, void *);       // "2.4S"
void fmt_space_rate(int value, char *out, int size, void *);  // "16K"
float reverb_decay_s(int value);       // REVERB DECAY (0-100) to seconds, 0.2-12
float reverb_rate_hz(int value);       // REVERB RATE (0-100) to Hz, 4,000-24,000
// DELAY TIME: the left of the dial note values (kDelaySynced of them, 1/32 to 1/4D), the right 10-1000 ms.
constexpr int kDelaySynced = 10;
void fmt_delay_time(int value, char *out, int size, void *);  // "1/8D", "250MS"
void fmt_delay_ms(int ms, char *out, int size);               // "375MS", "1.2S"
float delay_time_s(int value, float bpm);     // seconds (synced ones not yet fitted to the line: Echo::fit)
extern const int kSegRelativeDivisors[5];     // 1/256 .. 1/16 of the sample
extern const int kSegAbsoluteMs[8];

// ---- value mappings ----
float cutoff_hz(float value);          // 0-200 -> 50-15000 Hz, exponential
float decimate_hz(float value);        // 0-200 -> 100-48000 Hz, exponential
// CREEP (-100 to 100, modulated: any value between) to how many times a second the segment's length goes by, signed
// (forwards or back): 0 off, then from once in 10 minutes at 1 to once a second at 100.
float creep_hz(float value);

extern int g_segment_mode;                   // 0 relative, 1 absolute: how SEG MIN / MAX are shown
void format_depth(int value, char *out, int size, void *);    // "+50%"

}  // namespace ceremony
