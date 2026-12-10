// Drift (drift.cpp): which track moves, when, and where to; and Engine::seep, which changes one track over when what it
// plays comes round, without a click and without touching the others, or its mute and solo.
#include <enaga/testing.hpp>

#include <cmath>
#include <cstdio>
#include <vector>

#include "../drift.hpp"
#include "../project.hpp"

using namespace enaga::testing;
using namespace ceremony;

namespace {

constexpr int kBlock = ENAGA_BLOCK_FRAMES;
bool beside(int a, int b) {
    const int dx = a % 4 - b % 4, dy = a / 4 - b / 4;
    return dx * dx + dy * dy == 1;
}

int16_t data[96000];
Sample sample;
Engine engine;
PerlinGrid on;

void render(int blocks, std::vector<float> &l) {
    l.clear();
    for (int b = 0; b < blocks; b++) {
        float out[2 * kBlock];
        engine.render(nullptr, out, kBlock);
        for (int i = 0; i < kBlock; i++) l.push_back(out[2 * i]);
    }
}

// Blocks until track 0 has crossed (-1: not within `most`), what came out with them.
int crossing(int most, std::vector<float> &l) {
    const uint32_t before = engine.seeps_taken(0);
    l.clear();
    for (int b = 0; b < most; b++) {
        std::vector<float> one;
        render(1, one);
        l.insert(l.end(), one.begin(), one.end());
        if (engine.seeps_taken(0) != before) return b;
    }
    return -1;
}

void segment(int t, uint32_t from, uint32_t to) {
    TrackShared &sh = engine.track[t];
    sh.segment_start = from;
    sh.segment_end = to;
    sh.segment_serial = sh.segment_serial + 1;
}

}  // namespace

int main() {
    Checks t;

    // How often: each track at its rate, however many may move.
    for (int drift : {100, 50}) for (uint32_t can : {0xFFu, 0x03u}) {
        Drift d;
        d.seed(5);
        int moves = 0, who, tracks = 0;
        for (int k = 0; k < 8; k++) tracks += (can >> k) & 1u;
        const uint32_t ms = drift == 100 ? 4000000u : 20000000u;
        for (uint32_t now = 0; now < ms; now += 20) if (d.step(now, drift, 100, can, who)) { moves++; d.arrived(who); }
        const float each = float(ms) * 0.001f * float(tracks) / float(moves);
        std::printf("DRIFT %d, %d tracks: each moves every %.1f s, of %.1f\n", drift, tracks, double(each), double(drift_seconds(drift)));
        t.check("DRIFT: as often as it says", each > 0.9f * drift_seconds(drift) && each < 1.1f * drift_seconds(drift));
    }
    {
        Drift d;
        int who, moves = 0;
        for (uint32_t now = 0; now < 3600000; now += 20) moves += d.step(now, 0, 50, 0xFF, who);
        t.check("DRIFT 0: never", moves == 0);
    }

    // STRAY 0: everyone comes before the next place, which is beside the last. STRAY 100: each a cell at a time.
    {
        Drift d;
        d.settle(5);
        int who, last = 5, places = 0, seen = 0;
        bool together = true, near = true;
        for (uint32_t now = 0; now < 4000000; now += 20) {
            if (!d.step(now, 100, 0, 0xFF, who)) continue;
            if (d.place() != last) {
                for (int k = 0; k < 8; k++) together = together && d.at(k) == last;
                near = near && beside(last, d.place());
                last = d.place();
                places++;
                seen |= 1 << last;
            }
            together = together && d.going(who) == last;
            d.arrived(who);
        }
        std::printf("STRAY 0: %d places\n", places);
        t.check("STRAY 0: all to one place, then the next beside it", together && near && places > 50 && seen == 0xFFFF);
        d.settle(5);
        near = true;
        int apart = 0, steps = 0;
        for (uint32_t now = 4000000; now < 8000000; now += 20) {
            if (!d.step(now, 100, 100, 0xFF, who)) continue;
            near = near && beside(d.at(who), d.going(who));
            d.arrived(who);
            steps++;
            apart += d.together() < 0;
        }
        t.check("STRAY 100: a cell at a time, and apart", near && apart > steps * 9 / 10);
    }
    // Who: not one that may not, is on its way, or is held, until it has been left alone long enough.
    {
        Drift d;
        d.settle(0);
        int who;
        bool right = true, freed = false;
        d.touch(2, 0);
        for (uint32_t now = 0; now < 400000; now += 20) {
            if (!d.step(now, 100, 50, 0x0F, who)) continue;
            right = right && who < 4 && who != 1 && (who != 2 || now >= Drift::kHoldMs);
            freed = freed || who == 2;
            if (who != 1) d.arrived(who);
            if (d.going(1) < 0 && now > 1000) d.touch(1, now);
        }
        t.check("held tracks stay, for three minutes", right && freed);
        d.touch(2, 400000);
        t.check("held", d.held(2, 400001));
        d.settle(3);
        t.check("a scene lets go", !d.held(2, 400001) && d.together() == 3);
    }

    // ---- the engine ----
    for (int i = 0; i < 96000; i++)   // a low sine a half, each a whole number of periods
        data[i] = int16_t(9000 * std::sin(2 * 3.14159265 * (i < 48000 ? 100 : 160) * i / 48000.0));
    sample.data = data;
    sample.frames = 96000;
    sample.channels = 1;
    engine.init();
    engine.set_sample(&sample);
    on.generate(1, 0.1f);
    for (int k = 0; k < kTracks; k++) {
        engine.track[k].values[kMode] = 0;
        engine.track[k].mute = k != 0;
        segment(k, 0, 24000);
    }
    std::vector<float> l;
    run_clock(120.0f, 0);
    render(100, l);   // 6,400 of the loop's 24,000 frames
    static Snapshot now;
    now.capture(engine);
    TrackSnapshot next = now.tracks[0];
    next.segment_start = 48000;
    next.segment_end = 72000;
    next.values[kLevel] = 30;
    next.mute = 1;
    next.solo = 1;
    float loop = 0;
    render(50, l);
    for (size_t i = 1; i < l.size(); i++) loop = std::fmax(loop, std::fabs(l[i] - l[i - 1]));
    engine.seep(0, &next, nullptr);
    int b = crossing(1000, l);
    std::printf("a drone crosses after %d blocks, at frame %d of 24,000\n", b, (150 + b) * kBlock);
    t.check("a drone: at the end of its loop", (150 + b) * kBlock >= 24000 - kBlock && (150 + b) * kBlock <= 24000 + 2 * kBlock);
    std::vector<float> more;
    render(40, more);
    l.insert(l.end(), more.begin(), more.end());
    float step = 0;
    for (size_t i = 1; i < l.size(); i++) step = std::fmax(step, std::fabs(l[i] - l[i - 1]));
    std::printf("largest step: %.4f looping, %.4f crossing\n", double(loop), double(step));
    t.check("no click", step < 4 * loop);
    TrackShared &sh = engine.track[0];
    t.check("the new track, its level too", sh.segment_start == 48000 && sh.values[kLevel] == 30 && sh.playhead >= 48000);
    t.check("mute and solo are the hand's", !sh.mute && !sh.solo);
    t.check("the others stay", engine.track[1].segment_start == 0);

    // Called off, muted, or stopped: nothing.
    next = now.tracks[0];
    engine.seep(0, &next, nullptr);
    render(10, l);
    engine.unseep(0);
    t.check("called off", crossing(1000, l) < 0 && sh.segment_start == 48000);
    sh.mute = true;
    engine.seep(0, &next, nullptr);
    t.check("not while muted", crossing(1000, l) < 0);
    sh.mute = false;
    stop_clock();
    t.check("nor stopped", crossing(1000, l) < 0);
    run_clock(120.0f, 1);
    t.check("then yes", crossing(1000, l) >= 0);
    // SPEED 0: its loop never ends. And backwards.
    sh.values[kSpeed] = 0;
    engine.seep(0, &next, nullptr);
    t.check("a drone standing still: at once", crossing(10, l) >= 0);
    sh.values[kSpeed] = -100;
    render(100, l);
    engine.seep(0, &next, nullptr);
    b = crossing(1000, l);
    t.check("backwards: at its loop's start", b > 200 && b < 380);

    // A sequence: its pattern's sixteenth step played, the new one's first in the place of its next.
    sh.grid = &on;
    sh.values[kMode] = 1;
    sh.values[kThreshold] = 0;
    sh.values[kDivision] = 7;   // 1/16: 6,000 frames
    segment(0, 0, 2400);
    run_clock(120.0f, 0);
    render(300, l);             // step 4 begins at 18,000 frames
    t.check("(step 4)", sh.step == 3);
    now.capture(engine);
    next = now.tracks[0];
    next.segment_start = 48000;
    next.segment_end = 50400;
    engine.seep(0, &next, nullptr);
    const uint32_t triggers = sh.triggers;
    b = crossing(3000, l);
    std::printf("a sequence crosses at frame %d, 16 steps are 96,000\n", (300 + b) * kBlock);
    t.check("a sequence: on its pattern's first step", (300 + b) * kBlock <= 96000 && (301 + b) * kBlock > 96000 - 1);
    t.check("which the new one plays", sh.step == 0 && sh.triggers == triggers + 13 && sh.playhead >= 48000);
    return t.finish();
}
