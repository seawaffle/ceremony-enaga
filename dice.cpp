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

}  // namespace ceremony
