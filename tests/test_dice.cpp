// The big roll (dice.cpp): whatever comes up is in range, leaves alone what it should, starts plain more often than
// not, and can be heard.
#include <enaga/testing.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "../dice.hpp"
#include "../insert.hpp"

using namespace enaga::testing;
using namespace ceremony;

namespace {

constexpr int kBlock = ENAGA_BLOCK_FRAMES;
int16_t data[96000];
Sample sample;
Engine engine;
PerlinGrid grid, playing;

}  // namespace

int main() {
    Checks t;
    enaga::dsp::Random random(0x1234);

    bool in_range = true, kept = true, pattern = true, routed = true, speed = true, sliding = true;
    int flat = 0, places = 0;
    int creeping = 0, creep_fastest = 0;
    int rolls = 0, plain = 0, open = 0, inserts = 0, moved[3] = {}, worst_low = 99, worst_high = 0, loaded = 0;
    int links = 0, could_link = 0;
    bool linked_right = true;
    int gates = 0, notches = 0, bodies = 0;
    bool knob_d_right = true;   // BODY only on a filter that does something; DECAY and WIDTH in their ranges
    for (int i = 0; i < 4000; i++) {
        static Snapshot base;
        base.defaults();
        TrackSnapshot s = base.tracks[0];
        s.values[kMode] = int16_t(i & 1);
        s.values[kDivision] = 7;
        s.values[kLevel] = 33;
        s.route[kLevel] = 2;                 // an old routing, onto a modulator that is about to change
        s.depth[kLevel] = -100;
        s.segment_start = 100;
        s.segment_end = 2000;
        s.mute = 1;
        const int track = i % kTracks;
        roll_track(s, track, random, grid, 0xFFu);
        kept = kept && s.values[kMode] == (i & 1) && s.values[kDivision] == 7 && s.values[kLevel] == 33 &&
               s.segment_start == 100 && s.segment_end == 2000 && s.mute == 1 && s.solo == 0;
        for (int p = 0; p < kTrackParamCount; p++)
            in_range = in_range && s.values[p] >= kTrackParams[p].min && s.values[p] <= kTrackParams[p].max;
        for (const auto &m : s.mods)
            for (int p = 0; p < kModParamCount; p++)
                in_range = in_range && m[p] >= kModParams[p].min && m[p] <= kModParams[p].max;
        int routes = 0;
        for (int p = 0; p < kTrackParamCount; p++) {
            if (s.route[p] < 0) { routed = routed && s.depth[p] == 0; continue; }
            routes++;
            routed = routed && s.route[p] < 2 && modulatable(p) && p != kLevel && s.depth[p] != 0;
        }
        routed = routed && routes <= 2;
        if (routes <= 2) moved[routes]++;
        speed = speed && std::abs(s.values[kSpeed]) >= 25;

        playing.generate(track_noise_seed(track), float(s.values[kScale]) * 0.01f);
        int hits = 0;
        for (int k = 0; k < kSteps; k++)
            hits += perlin_trigger(playing, s.values[kPerlinX], s.values[kPerlinY], k, float(s.values[kThreshold]) * 0.01f);
        if (hits < worst_low) worst_low = hits;
        if (hits > worst_high) worst_high = hits;
        const bool slides = s.route[kPerlinX] >= 0 || s.route[kPerlinY] >= 0;   // (its THRESHOLD may be lower for it)
        pattern = pattern && hits >= 2 && (hits <= 12 || slides);
        const int rx = std::abs(s.depth[kPerlinX]) * 30 / 100, ry = std::abs(s.depth[kPerlinY]) * 30 / 100;
        for (int dy = -ry; dy <= ry; dy++)
            for (int dx = -rx; dx <= rx; dx++) {
                const int x = s.values[kPerlinX] + dx, y = s.values[kPerlinY] + dy;
                if (x < 0 || y < 0 || x > kMaxWindowPos || y > kMaxWindowPos) continue;
                int some = 0;
                int early = 0;
                for (int k = 0; k < 4; k++) early += perlin_trigger(playing, x, y, k, float(s.values[kThreshold]) * 0.01f);
                for (int k = 0; k < kSteps; k++) some += perlin_trigger(playing, x, y, k, float(s.values[kThreshold]) * 0.01f);
                sliding = sliding && (early > 0 || !slides);
                flat += slides && some == kSteps;
                places += slides;
            }

        rolls++;
        const bool clean = s.values[kDecimate] == 200 && s.values[kBits] == 16 && s.values[kDrive] == 0;
        plain += clean;
        loaded += s.values[kDecimate] < 200 && s.values[kBits] < 16 && s.values[kDrive] > 0;
        open += s.values[kFilterType] == kLowPass && s.values[kCutoff] == 200;
        inserts += s.values[kInsert] != kInsertOff;
        const int type = s.values[kFilterType], d = s.values[kFilterD];
        const bool shut = type == kLowPass && s.values[kCutoff] == 200;
        gates += type == kLowPassGate;
        notches += type == kNotch;
        bodies += type <= kBandPass && d > 0;
        knob_d_right = knob_d_right && (type == kLowPassGate ? d >= 10 && d <= 70
                                        : type == kNotch      ? d <= 80
                                        : shut                ? d == 0
                                                              : d == 0 || (d >= 15 && d <= 60));
        creeping += s.values[kCreep] != 0;
        creep_fastest = std::max(creep_fastest, std::abs(int(s.values[kCreep])));
        for (int m = 0; m < kMods; m++) {   // every other track in sequence here: a moving modulator may follow one
            const int16_t *mod = s.mods[m];
            const bool slide = s.route[kPerlinX] == m || s.route[kPerlinY] == m;
            could_link += m < routes && mod[kModType] != kEnvFollow && !slide;
            if (mod[kModSync] != kSyncTrigger) { linked_right = linked_right && mod[kModFrom] == 0; continue; }
            links++;
            linked_right = linked_right && m < routes && !slide && mod[kModFrom] >= 1 && mod[kModFrom] - 1 != track &&
                           mod[kModRate] >= 125 && mod[kModRate] <= 160;
        }
    }
    std::printf("of %d: uncoloured %d, all three crushers %d, filter open %d, insert %d, moved %d / %d / %d, hits %d-%d\n",
                rolls, plain, loaded, open, inserts, moved[0], moved[1], moved[2], worst_low, worst_high);
    t.check("every value in its range", in_range);
    std::printf("LPG %d, NOTCH %d, BODY %d\n", gates, notches, bodies);
    t.check("the new filters come up now and then", gates > rolls / 40 && gates < rolls / 10 && notches > rolls / 50 &&
                                                       notches < rolls / 12 && bodies > rolls / 30 && bodies < rolls / 5);
    t.check("knob D as its type wants it", knob_d_right);
    t.check("segment, MODE, DIVISION, LEVEL and mute left alone", kept);
    t.check("at most two parameters moved, never LEVEL, and no old routing left", routed);
    t.check("SPEED never near standing still", speed);
    t.check("every pattern has some hits and some rests", pattern);
    std::printf("where a window slides: %d of %d places hit on every step\n", flat, places);
    t.check("a window a modulator slides has an early hit wherever it goes", sliding);
    std::printf("CREEP on in %d, at most %d\n", creeping, creep_fastest);
    t.check("CREEP mostly off, else slow", creeping > rolls / 5 && creeping < rolls * 4 / 10 && creep_fastest <= 45);
    std::printf("following another track's triggers: %d of %d modulators that could\n", links, could_link);
    t.check("now and then a moving modulator follows another track in sequence, never its own",
            linked_right && links > could_link / 7 && links < could_link / 3);
    bool alone = true;   // no other track in sequence: none follows
    for (int i = 0; i < 500; i++) {
        static Snapshot base;
        base.defaults();
        TrackSnapshot s = base.tracks[0];
        roll_track(s, 3, random, grid, 1u << 3);
        for (const auto &m : s.mods) alone = alone && m[kModSync] != kSyncTrigger && m[kModFrom] == 0;
    }
    t.check("with no other track in sequence, nothing follows", alone);
    t.check("mostly plain, a few oddities", plain > rolls / 4 && loaded < rolls / 20 && open > rolls * 4 / 10 &&
                                            inserts > rolls * 4 / 10 && inserts < rolls * 6 / 10);

    // Heard: a chord with harmonics falling off as music's do, and some noise; one track, four seconds of each.
    enaga::dsp::Random noise(7);
    for (int i = 0; i < 96000; i++) {
        double x = 0.02 * (noise.unipolar() * 2.0 - 1.0);
        for (double f : {110.0, 164.8, 277.2})
            for (int h = 1; h <= 12; h++) x += 0.12 / h * std::sin(2 * M_PI * f * h * i / 48000.0 + h);
        data[i] = int16_t(32767 * std::fmax(-1.0, std::fmin(1.0, x)));
    }
    sample.data = data;
    sample.frames = 96000;
    sample.rate = 48000;
    sample.channels = 1;
    engine.init();
    for (TrackShared &sh : engine.track) sh.grid = &playing;
    engine.set_sample(&sample);
    run_clock(120.0f, 0);
    for (int k = 1; k < kTracks; k++) engine.track[k].mute = true;
    double quietest = 1e9, loudest = 0;
    bool finite = true;
    for (int i = 0; i < 1000; i++) {
        static Snapshot base;
        base.defaults();
        TrackSnapshot s = base.tracks[0];
        s.values[kMode] = int16_t(i & 1);
        s.values[kDivision] = 7;             // 1/16: the pattern in two seconds
        s.segment_start = random.next() % 90000;
        s.segment_end = s.segment_start + 375 + random.next() % 5000;
        roll_track(s, 0, random, grid, 0);
        playing.generate(track_noise_seed(0), float(s.values[kScale]) * 0.01f);
        engine.load_track(0, s);
        engine.track[0].segment_start = s.segment_start;
        engine.track[0].segment_end = s.segment_end;
        engine.track[0].segment_serial = engine.track[0].segment_serial + 1;
        engine.track[0].reset_serial = engine.track[0].reset_serial + 1;
        double peak = 0;
        for (int b = 0; b < 3000; b++) {
            float out[2 * kBlock];
            engine.render(nullptr, out, kBlock);
            if (b < 375) continue;           // the one before ringing out
            for (float x : out) { finite = finite && std::isfinite(x); peak = std::fmax(peak, std::fabs(x)); }
        }
        quietest = std::fmin(quietest, peak);
        loudest = std::fmax(loudest, peak);
    }
    std::printf("1,000 tracks alone: peaks %.3f to %.3f\n", quietest, loudest);
    t.check("all of them can be heard", finite && quietest > 0.01);
    t.check("none of them blares", loudest < 1.0);
    {   // MUTATE: from a fresh roll, moved at 10 %, 30 % and 60 %
        static const float kAt[3] = {0.1f, 0.3f, 0.6f};
        const uint32_t frames = 48000 * 60;
        for (float m : kAt) {
            int changed = 0, tries = 0, pan_most = 0, cut_most = 0, patterns = 0, segments = 0, speeds = 0, modes = 0;
            int differ_most = 0, segment_most = 0;   // (in thousandths of the segment's length)
            bool ranged = true, kept = true, slow = true, capped = true;
            for (int i = 0; i < 600; i++) {
                static Snapshot base;
                base.defaults();
                TrackSnapshot s = base.tracks[0];
                const int track = i % kTracks;
                s.segment_start = 48000 * 20;
                s.segment_end = s.segment_start + 4800 + uint32_t(i) * 100;
                roll_track(s, track, random, grid, 0xFFu);
                const TrackSnapshot was = s;
                tries++;
                if (!mutate_track(s, track, m, frames, random, grid)) continue;
                changed++;
                for (int p = 0; p < kTrackParamCount; p++)
                    ranged = ranged && s.values[p] >= kTrackParams[p].min && s.values[p] <= kTrackParams[p].max;
                kept = kept && s.values[kLevel] == was.values[kLevel] && s.mute == was.mute && s.solo == was.solo &&
                       s.values[kScale] == was.values[kScale] &&
                       s.segment_end - s.segment_start == was.segment_end - was.segment_start && s.segment_end <= frames;
                slow = slow && std::abs(s.values[kSpeed]) >= 25;
                capped = capped && (s.values[kFilterType] != kHighPass || s.values[kResonance] <= std::max(30, int(was.values[kResonance])));
                pan_most = std::max(pan_most, std::abs(s.values[kPan] - was.values[kPan]));
                cut_most = std::max(cut_most, std::abs(s.values[kCutoff] - was.values[kCutoff]));
                speeds += s.values[kSpeed] != was.values[kSpeed];
                modes += s.values[kMode] != was.values[kMode];
                if (s.segment_start != was.segment_start) {
                    segments++;
                    const int64_t moved = std::abs(int64_t(s.segment_start) - int64_t(was.segment_start));
                    segment_most = std::max(segment_most, int(moved * 1000 / int64_t(was.segment_end - was.segment_start)));
                }
                if (s.values[kPerlinX] != was.values[kPerlinX] || s.values[kPerlinY] != was.values[kPerlinY] ||
                    s.values[kThreshold] != was.values[kThreshold]) {
                    patterns++;
                    playing.generate(track_noise_seed(track), float(s.values[kScale]) * 0.01f);
                    int differ = 0;
                    for (int k = 0; k < kSteps; k++)
                        differ += perlin_trigger(playing, was.values[kPerlinX], was.values[kPerlinY], k, float(was.values[kThreshold]) * 0.01f) !=
                                  perlin_trigger(playing, s.values[kPerlinX], s.values[kPerlinY], k, float(s.values[kThreshold]) * 0.01f);
                    differ_most = std::max(differ_most, differ);
                }
            }
            std::printf("MUTATE %d %%: %d of %d changed; pan up to %d, cutoff %d; patterns %d (up to %d hits differ), "
                        "segments %d (up to %d.%d lengths), speeds %d, modes %d\n", int(m * 100), changed, tries, pan_most,
                        cut_most, patterns, differ_most, segments, segment_most / 1000, segment_most % 1000 / 100, speeds, modes);
            t.check("MUTATE: in range; LEVEL, mute, solo, SCALE and the segment's length kept", ranged && kept);
            t.check("MUTATE: SPEED never near standing still, a high-pass's resonance still low", slow && capped);
            if (m < 0.15f) {
                t.check("MUTATE 10 %: small moves only; rhythm, segment, SPEED and MODE kept",
                        pan_most <= 6 && cut_most <= 5 && patterns == 0 && segments == 0 && speeds == 0 && modes == 0);
            } else if (m < 0.45f) {
                t.check("MUTATE 30 %: a similar rhythm, the segment nearby, no MODE change",
                        patterns > 0 && differ_most <= 5 && segments > 0 && segment_most <= 100 && modes == 0 && pan_most <= 15);
            } else {
                t.check("MUTATE 60 %: further, and now and then MODE", patterns > 0 && differ_most <= 11 &&
                        segment_most <= 500 && pan_most <= 40 && cut_most <= 49 && modes > 0);
            }
        }
    }
    return t.finish();
}
