#include "dice.hpp"

#include "insert.hpp"

namespace ceremony {

namespace {

// One of a parameter's rows is picked by weight, then a value from lo to hi, each as likely.
struct Odds { int16_t param, weight, lo, hi; };

constexpr Odds kTrackOdds[] = {
    {kSpeed, 45, 100, 100}, {kSpeed, 13, 50, 50}, {kSpeed, 7, 200, 200},
    {kSpeed, 12, -100, -100}, {kSpeed, 8, -50, -50}, {kSpeed, 2, -200, -200},
    {kSpeed, 9, 25, 150}, {kSpeed, 4, -150, -25},
    {kScale, 1, 4, 50},
    {kDecimate, 70, 200, 200}, {kDecimate, 23, 110, 180}, {kDecimate, 7, 60, 110},
    {kBits, 75, 16, 16}, {kBits, 18, 7, 12}, {kBits, 7, 4, 6},
    {kDrive, 65, 0, 0}, {kDrive, 28, 5, 35}, {kDrive, 7, 35, 80},
    {kTone, 60, 50, 50}, {kTone, 40, 25, 70},
    {kDelaySend, 45, 0, 0}, {kDelaySend, 42, 5, 35}, {kDelaySend, 13, 50, 90},
    {kReverbSend, 35, 0, 0}, {kReverbSend, 48, 5, 35}, {kReverbSend, 17, 50, 90},
    {kInsert, 48, kInsertOff, kInsertOff}, {kInsert, 52, kInsertOff + 1, kInsertTypes - 1},
    {kInsertA, 1, 0, 100}, {kInsertB, 1, 0, 100}, {kInsertMix, 1, 20, 70},
    // CREEP: mostly still; else slow, its length going by once in 10 minutes to about once in 35 s, either way.
    {kCreep, 70, 0, 0}, {kCreep, 15, 1, 45}, {kCreep, 15, -45, -1},
};

// The filter: open this often, in percent, or a type with a cutoff that leaves something to hear.
constexpr int kFilterOpen = 50;
constexpr struct { int16_t weight, type, lo, hi; } kFilterOdds[] = {
    {45, kLowPass, 85, 170}, {22, kHighPass, 20, 110}, {15, kBandPass, 60, 115},
    {10, kLowPassGate, 110, 180}, {8, kNotch, 60, 150},   // a gate opening bright; a gap in the middle of things
};
constexpr int kFilterKinds = int(sizeof kFilterOdds / sizeof kFilterOdds[0]);
// Knob D by type: BODY now and then on a filter that does something (it costs, and is heard with RESO); LPG's DECAY
// from a pluck to a slow fall (95 ms-0.7 s); NOTCH's WIDTH anywhere from one deep gap to a wide hollow.
constexpr int kBodyOdds = 30, kBodyLow = 15, kBodyHigh = 60;
constexpr int kDecayLow = 10, kDecayHigh = 70, kWidthHigh = 80;
constexpr Odds kResonanceOdds[] = {{kResonance, 75, 0, 30}, {kResonance, 25, 30, 70}};
constexpr int kHighPassResonance = 30;
constexpr int kDrivenResonance = 30;                   // a low- or band-pass's, where DRIVE is on or moved

constexpr int kFewestHits = 2, kMostHits = 12;         // of the pattern's sixteen steps

// The modulators, mostly slow. RATE 120 is 1 Hz, 100 about 1/3 Hz, 20 about 1/33.
constexpr Odds kModOdds[] = {
    {kModType, 60, kWave, kWave}, {kModType, 30, kTuring, kTuring}, {kModType, 10, kEnvFollow, kEnvFollow},
    {kModShape, 1, kSine, kDrift},
    {kModSync, 60, kSyncFree, kSyncFree}, {kModSync, 40, kSyncTempo, kSyncTempo},
    {kModRate, 80, 20, 110}, {kModRate, 20, 110, 160},
    {kModDiv, 80, 4, 7}, {kModDiv, 20, 1, 3},
    {kModFold, 75, 0, 0}, {kModFold, 25, 10, 60},
    {kModWarp, 65, 50, 50}, {kModWarp, 35, 15, 85},
    {kModRange, 75, 0, 0}, {kModRange, 25, 1, 1},
    {kModProb, 70, 5, 40}, {kModProb, 30, 40, 100},
    {kModSmooth, 50, 0, 0}, {kModSmooth, 50, 20, 100},
    {kModLength, 1, 2, 16},
    {kModScale, 60, 0, 0}, {kModScale, 40, 1, 5},
    {kModSource, 1, 0, kTracks - 1},
    {kModSeed, 1, 1, 32767},
    {kModFrom, 1, 0, 0},
};
// Now and then a modulator that moves something is plucked by another track's triggers instead: TRIG-synced, FROM a
// track in sequence, a wave over in about 0.2-0.8 s (RATE 125-160) so each hit is heard.
constexpr int kLinkOdds = 20;                          // in percent, of the modulators that move something
constexpr int kLinkRateLow = 125, kLinkRateHigh = 160;

// How many parameters of a track are moved, in percent of the tracks: none, one, two.
constexpr int kMovedOdds[] = {35, 40, 25};
// Which, and how far (the depth, in percent, either way). SPEED so little that it never comes near standing still.
constexpr Odds kMoves[] = {
    {kCutoff, 24, 8, 25}, {kPan, 16, 15, 60}, {kPerlinX, 10, 4, 9}, {kPerlinY, 10, 4, 9}, {kSpeed, 8, 1, 5},
    {kResonance, 5, 10, 35}, {kDecimate, 6, 8, 30}, {kDrive, 5, 10, 35}, {kTone, 6, 8, 30},
    {kDelaySend, 8, 10, 40}, {kReverbSend, 8, 10, 40},
    {kInsertA, 14, 10, 40}, {kInsertB, 8, 10, 40}, {kInsertMix, 6, 10, 30},   // with an insert
};

// What moves the pattern's window goes slowly (RATE: 60 is 0.1 Hz), as the pattern starts over each time it moves.
constexpr int kSlideRateLow = 10, kSlideRateHigh = 60;

int between(enaga::dsp::Random &random, int lo, int hi) { return lo + int(random.next() % uint32_t(hi - lo + 1)); }

// An index into weight(0) .. weight(n - 1), by weight; 0 skips one.
template <typename Weight> int pick(enaga::dsp::Random &random, int n, Weight weight) {
    int sum = 0;
    for (int i = 0; i < n; i++) sum += weight(i);
    int at = int(random.next() % uint32_t(sum));
    for (int i = 0; i < n; i++) {
        at -= weight(i);
        if (at < 0) return i;
    }
    return n - 1;
}

template <int N> int roll(enaga::dsp::Random &random, const Odds (&odds)[N], int param) {
    const Odds &o = odds[pick(random, N, [&](int i) { return odds[i].param == param ? int(odds[i].weight) : 0; })];
    return between(random, o.lo, o.hi);
}

int hits(const PerlinGrid &grid, int x, int y, int threshold, int steps = kSteps) {
    int n = 0;
    for (int step = 0; step < steps; step++) n += perlin_trigger(grid, x, y, step, float(threshold) * 0.01f);
    return n;
}

// A window anywhere, and the THRESHOLD that gives it about as many hits as the dice say. A few windows are tried, as
// some are too flat for anything between none and all; the last resort is the nearest, which always has some.
void roll_pattern(TrackSnapshot &s, enaga::dsp::Random &random, const PerlinGrid &grid) {
    int best = kSteps + 1;
    for (int tries = 0; tries < 16 && best > 1; tries++) {
        const int x = between(random, 0, kMaxWindowPos), y = between(random, 0, kMaxWindowPos);
        const int wanted = between(random, kFewestHits + 1, kMostHits - 2);
        for (int threshold = 1; threshold < 100; threshold++) {
            const int n = hits(grid, x, y, threshold), off = n > wanted ? n - wanted : wanted - n;
            if (n < kFewestHits || off >= best) continue;
            best = off;
            s.values[kPerlinX] = int16_t(x);
            s.values[kPerlinY] = int16_t(y);
            s.values[kThreshold] = int16_t(threshold);
        }
    }
}

// Where a modulator slides the window, THRESHOLD down until each place it can come to has a hit among its first four
// steps: the track could otherwise be silent for as long as the window stays there, or until it has stayed long enough.
void keep_hits(TrackSnapshot &s, const PerlinGrid &grid) {
    auto reach = [&](int p) {                    // in cells, either way: see Engine::settings_for
        const int depth = s.depth[p] < 0 ? -s.depth[p] : s.depth[p];
        return (depth * kMaxWindowPos + 199) / 200;
    };
    const int rx = reach(kPerlinX), ry = reach(kPerlinY);
    if (!rx && !ry) return;
    for (int y = s.values[kPerlinY] - ry; y <= s.values[kPerlinY] + ry; y++)
        for (int x = s.values[kPerlinX] - rx; x <= s.values[kPerlinX] + rx; x++) {
            if (x < 0 || y < 0 || x > kMaxWindowPos || y > kMaxWindowPos) continue;
            while (s.values[kThreshold] > 0 && !hits(grid, x, y, s.values[kThreshold], 4))
                s.values[kThreshold] = int16_t(s.values[kThreshold] - 1);
        }
}

}  // namespace

void roll_track(TrackSnapshot &s, int t, enaga::dsp::Random &random, PerlinGrid &scratch, uint32_t sequences) {
    static constexpr int kRolled[] = {kSpeed, kScale, kDecimate, kBits, kDrive, kTone, kDelaySend, kReverbSend,
                                      kInsert, kInsertA, kInsertB, kInsertMix, kCreep};
    for (int p : kRolled) s.values[p] = int16_t(roll(random, kTrackOdds, p));
    s.values[kPan] = int16_t((between(random, -100, 100) + between(random, -100, 100)) / 2);   // leaning to the centre

    s.values[kFilterD] = 0;
    if (between(random, 1, 100) <= kFilterOpen) {
        s.values[kFilterType] = kLowPass;
        s.values[kCutoff] = kTrackParams[kCutoff].max;
        s.values[kResonance] = 0;
    } else {
        const auto &f = kFilterOdds[pick(random, kFilterKinds, [](int i) { return int(kFilterOdds[i].weight); })];
        s.values[kFilterType] = f.type;
        s.values[kCutoff] = int16_t(between(random, f.lo, f.hi));
        // A high-pass's resonance stays low: down where it cuts, in the bass, a peak is a boom that saturates the output.
        s.values[kResonance] = int16_t(f.type == kHighPass ? between(random, 0, kHighPassResonance)
                                                           : roll(random, kResonanceOdds, kResonance));
        if (f.type == kLowPassGate) s.values[kFilterD] = int16_t(between(random, kDecayLow, kDecayHigh));
        else if (f.type == kNotch) s.values[kFilterD] = int16_t(between(random, 0, kWidthHigh));
        else if (between(random, 1, 100) <= kBodyOdds) s.values[kFilterD] = int16_t(between(random, kBodyLow, kBodyHigh));
    }

    scratch.generate(track_noise_seed(t), float(s.values[kScale]) * 0.01f);
    roll_pattern(s, random, scratch);

    // All four modulators are rolled, so that one turned up by hand does something; only the first ones move anything.
    for (auto &m : s.mods)
        for (int p = 0; p < kModParamCount; p++) m[p] = int16_t(roll(random, kModOdds, p));
    for (int p = 0; p < kTrackParamCount; p++) { s.route[p] = -1; s.depth[p] = 0; }
    const int moved = pick(random, 3, [](int i) { return kMovedOdds[i]; });
    constexpr int kMoveCount = int(sizeof kMoves / sizeof kMoves[0]);
    for (int m = 0; m < moved; m++) {
        const Odds &o = kMoves[pick(random, kMoveCount, [&](int i) {
            const int p = kMoves[i].param;
            const bool idle = s.values[kInsert] == kInsertOff && (p == kInsertA || p == kInsertB || p == kInsertMix);
            return s.route[p] >= 0 || idle ? 0 : int(kMoves[i].weight);
        })];
        const int depth = between(random, o.lo, o.hi);
        s.route[o.param] = int8_t(m);
        if (o.param == kPerlinX || o.param == kPerlinY) {
            int16_t *mod = s.mods[m];
            if (mod[kModType] == kEnvFollow) mod[kModType] = kWave;
            mod[kModSync] = kSyncFree;
            mod[kModRate] = int16_t(between(random, kSlideRateLow, kSlideRateHigh));
            mod[kModFold] = 0;
        }
        s.depth[o.param] = int8_t(random.next() & 0x10000 ? -depth : depth);
    }
    // Driven into a resonant peak, a low- or band-pass can saturate the output too (about one roll in a thousand did).
    if ((s.values[kDrive] > 0 || s.route[kDrive] >= 0) && s.values[kResonance] > kDrivenResonance)
        s.values[kResonance] = kDrivenResonance;
    const uint32_t others = sequences & ~(1u << t);
    for (int m = 0; m < moved && others; m++) {
        int16_t *mod = s.mods[m];
        if (mod[kModType] == kEnvFollow || s.route[kPerlinX] == m || s.route[kPerlinY] == m) continue;   // slides stay slow
        if (between(random, 1, 100) > kLinkOdds) continue;
        int n = 0;
        for (int k = 0; k < kTracks; k++) n += (others >> k) & 1;
        int which = between(random, 0, n - 1), k = 0;
        for (; k < kTracks; k++)
            if ((others >> k) & 1 && which-- == 0) break;
        mod[kModSync] = kSyncTrigger;
        mod[kModFrom] = int16_t(k + 1);
        mod[kModRate] = int16_t(between(random, kLinkRateLow, kLinkRateHigh));
    }
    keep_hits(s, scratch);
}

// ---- MUTATE

namespace {

// How far a setting moves, at strengths 0, 10, 30, 60 and 100 %, in between on a line (the design review's columns).
constexpr float kStrengths[5] = {0.0f, 0.1f, 0.3f, 0.6f, 1.0f};
constexpr float kPanReach[5] = {0, 5, 15, 40, 100};             // points
constexpr float kCutoffReach[5] = {0, 2, 7, 24, 60};            // semitones
constexpr float kKnobReach[5] = {0, 5, 15, 35, 60};             // an insert's knobs and MIX, a modulator's depth
constexpr float kRateReach[5] = {0, 3, 8, 20, 40};              // a modulator's RATE
constexpr float kResonanceReach[5] = {0, 3, 8, 20, 40};
constexpr float kPatternChange[5] = {0, 0, 2, 5, 8};            // hits of sixteen that differ
constexpr float kSegmentReach[5] = {0, 0, 0.1f, 0.5f, 3.0f};    // lengths of the segment
constexpr float kCutoffSteps = 200.0f / (8.2288f * 12.0f);      // CUTOFF's steps a semitone

float reach(const float (&at)[5], float m) {
    for (int i = 1; i < 5; i++)
        if (m <= kStrengths[i]) return at[i - 1] + (at[i] - at[i - 1]) * (m - kStrengths[i - 1]) / (kStrengths[i] - kStrengths[i - 1]);
    return at[4];
}

float unit(enaga::dsp::Random &random) { return float(random.next() >> 8) * (1.0f / 16777216.0f); }
bool chance(enaga::dsp::Random &random, float p) { return unit(random) < p; }
int nudge(enaga::dsp::Random &random, float by) {   // -by to by, never 0 when by is 1 or more
    const int most = int(by + 0.5f);
    if (most < 1) return 0;
    const int v = between(random, 1, most);
    return random.next() & 0x10000 ? -v : v;
}
int16_t clamp_param(int p, int v) {
    return int16_t(v < kTrackParams[p].min ? kTrackParams[p].min : v > kTrackParams[p].max ? kTrackParams[p].max : v);
}

int bits_in(uint32_t v) { int n = 0; for (; v; v &= v - 1) n++; return n; }

uint32_t pattern_bits(const PerlinGrid &grid, int x, int y, int threshold) {
    uint32_t bits = 0;
    for (int step = 0; step < kSteps; step++)
        if (perlin_trigger(grid, x, y, step, float(threshold) * 0.01f)) bits |= 1u << step;
    return bits;
}

// A window near the track's, and a THRESHOLD near its, with about `change` hits different and about as many hits:
// the nearest of a few tries to that. False (left as it was) if none differs at all or by more than twice as much.
bool mutate_pattern(TrackSnapshot &s, float change, float m, enaga::dsp::Random &random, const PerlinGrid &grid) {
    const int x0 = s.values[kPerlinX], y0 = s.values[kPerlinY], t0 = s.values[kThreshold];
    const uint32_t was = pattern_bits(grid, x0, y0, t0);
    const int count = bits_in(was), radius = 1 + int(m * 8.0f), slack = 1 + int(m * 15.0f);
    float best = 1e9f;
    int bx = x0, by = y0, bt = t0;
    for (int tries = 0; tries < 32; tries++) {
        const int x = x0 + between(random, -radius, radius), y = y0 + between(random, -radius, radius);
        const int th = t0 + between(random, -slack, slack);
        if (x < 0 || y < 0 || x > kMaxWindowPos || y > kMaxWindowPos || th < 1 || th > 99) continue;
        const uint32_t now = pattern_bits(grid, x, y, th);
        const int differ = bits_in(now ^ was), n = bits_in(now);
        if (differ == 0 || float(differ) > 2.0f * change + 1.0f || n < kFewestHits) continue;
        if (n > kMostHits && n > count) continue;
        const float off = (float(differ) - change) * (float(differ) - change) + 0.5f * float((n - count) * (n - count));
        if (off < best) { best = off; bx = x; by = y; bt = th; }
    }
    if (best >= 1e9f) return false;
    s.values[kPerlinX] = int16_t(bx);
    s.values[kPerlinY] = int16_t(by);
    s.values[kThreshold] = int16_t(bt);
    return true;
}

}  // namespace

bool mutate_track(TrackSnapshot &s, int t, float m, uint32_t frames, enaga::dsp::Random &random, PerlinGrid &scratch) {
    const TrackSnapshot was = s;
    const float picked = m + 0.05f > 1.0f ? 1.0f : m + 0.05f;   // each setting's odds of being one that moves
    auto move = [&](int p, float by) {
        if (chance(random, picked)) s.values[p] = clamp_param(p, s.values[p] + nudge(random, by));
    };
    move(kPan, reach(kPanReach, m));
    move(kCutoff, reach(kCutoffReach, m) * kCutoffSteps);
    if (s.values[kResonance] > 0) move(kResonance, reach(kResonanceReach, m));
    if (s.values[kInsert] != kInsertOff) {
        move(kInsertA, reach(kKnobReach, m));
        move(kInsertB, reach(kKnobReach, m));
        move(kInsertMix, reach(kKnobReach, m));
    }
    for (int p = 0; p < kTrackParamCount; p++) {   // the modulators that move something: how much, and how fast
        if (s.route[p] < 0) continue;
        if (chance(random, picked)) {
            const int d = s.depth[p] + nudge(random, reach(kKnobReach, m));
            const int sign = s.depth[p] < 0 ? -1 : 1, size = d * sign < 1 ? 1 : d * sign > 100 ? 100 : d * sign;
            s.depth[p] = int8_t(sign * size);   // it keeps moving the same way, if by more or less
        }
        if (chance(random, picked) && s.mods[s.route[p]][kModType] != kEnvFollow) {
            int16_t &rate = s.mods[s.route[p]][kModRate];
            const int v = rate + nudge(random, reach(kRateReach, m));
            rate = int16_t(v < kModParams[kModRate].min ? kModParams[kModRate].min : v > kModParams[kModRate].max ? kModParams[kModRate].max : v);
        }
    }
    const float change = reach(kPatternChange, m);
    if (change >= 1.0f && chance(random, picked)) {
        scratch.generate(track_noise_seed(t), float(s.values[kScale]) * 0.01f);
        if (mutate_pattern(s, change, m, random, scratch)) keep_hits(s, scratch);
    }
    const float along = reach(kSegmentReach, m);
    if (frames && along > 0.0f && chance(random, picked)) {
        const uint32_t len = s.segment_end - s.segment_start;
        if (len < frames) {
            const float shift = (unit(random) * 2.0f - 1.0f) * along * float(len);
            int64_t start = int64_t(s.segment_start) + int64_t(shift);
            if (start < 0) start = 0;
            if (start + len > frames) start = frames - len;
            s.segment_start = uint32_t(start);
            s.segment_end = uint32_t(start) + len;
        }
    }
    if (m >= 0.2f && chance(random, picked)) {   // SPEED: a detune, then intervals, then (strong) backwards
        static constexpr int kSmall[] = {-2, -1, 1, 2}, kWide[] = {-12, -7, -5, 5, 7, 12};
        float ratio = 1.0f + (unit(random) * 2.0f - 1.0f) * 0.015f;
        if (m >= 0.6f && chance(random, 0.5f)) ratio = enaga::dsp::exp2(float(kWide[between(random, 0, 5)]) / 12.0f);
        else if (m >= 0.3f && chance(random, 0.6f)) ratio = enaga::dsp::exp2(float(kSmall[between(random, 0, 3)]) / 12.0f);
        int v = int(float(s.values[kSpeed]) * ratio + (s.values[kSpeed] < 0 ? -0.5f : 0.5f));
        if (m >= 0.8f && chance(random, 0.15f)) v = -v;
        if (v > -25 && v < 25) v = v < 0 ? -25 : 25;   // never near standing still
        s.values[kSpeed] = clamp_param(kSpeed, v);
    }
    if (m >= 0.5f) {
        const float seldom = (m - 0.5f) * 0.6f;   // up to 30 % at 100 %
        if (chance(random, seldom)) s.values[kDivision] = clamp_param(kDivision, s.values[kDivision] + nudge(random, 1.0f));
        if (chance(random, seldom * 0.5f)) {
            const int type = between(random, kInsertOff + 1, kInsertTypes - 2);
            s.values[kInsert] = int16_t(type >= s.values[kInsert] ? type + 1 : type);   // another one
        }
        if (chance(random, seldom * 0.25f)) s.values[kMode] = int16_t(1 - s.values[kMode]);
    }
    // The resonance limits of a fresh roll, kept.
    if (s.values[kFilterType] == kHighPass && s.values[kResonance] > kHighPassResonance) s.values[kResonance] = kHighPassResonance;
    if ((s.values[kDrive] > 0 || s.route[kDrive] >= 0) && s.values[kResonance] > kDrivenResonance)
        s.values[kResonance] = kDrivenResonance;

    bool changed = s.segment_start != was.segment_start;
    for (int p = 0; p < kTrackParamCount && !changed; p++)
        changed = s.values[p] != was.values[p] || s.depth[p] != was.depth[p];
    for (int k = 0; k < kMods && !changed; k++) changed = s.mods[k][kModRate] != was.mods[k][kModRate];
    return changed;
}

}  // namespace ceremony
