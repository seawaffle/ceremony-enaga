// A TRIG-synced modulator follows its FROM track's triggers (modulation.cpp): its own track's when FROM is OWN (0),
// another's when 1-8, and no one else's; and in the engine, a drone's modulator plucked by a sequence's hits.
#include <enaga/testing.hpp>

#include <cmath>
#include <cstdio>

#include "../engine.hpp"
#include "../modulation.hpp"

using namespace enaga::testing;
using namespace ceremony;

namespace {

constexpr uint32_t kFrames = 64;
constexpr int kBlock = ENAGA_BLOCK_FRAMES;
int16_t data[48000];
Sample sample;
Engine engine;
PerlinGrid grid;
int16_t params[kMods][kModParamCount];
float levels[8], out[kMods];

// A saw one-shot on each trigger, over a second at RATE 120, then held at its top until the next.
float settle(Modulators &mods) {
    for (int b = 0; b < 2000; b++) mods.step(params, kFrames, 120.0f, levels, out);
    return out[0];
}

}  // namespace

int main() {
    Checks t;
    for (auto &m : params)
        for (int p = 0; p < kModParamCount; p++) m[p] = int16_t(kModParams[p].initial);
    params[0][kModType] = kWave;
    params[0][kModShape] = kSaw;
    params[0][kModSync] = kSyncTrigger;
    params[0][kModRate] = 120;

    for (int from = 0; from <= 8; from++) {   // the modulator is track 2's (self 2)
        params[0][kModFrom] = int16_t(from);
        const int follows = from ? from - 1 : 2;
        bool right = true;
        for (int fired = 0; fired < 8; fired++) {
            Modulators mods;
            mods.reset(1);
            const float held = settle(mods);
            mods.trigger(fired, 2, params);
            mods.step(params, kFrames, 120.0f, levels, out);
            const bool restarted = out[0] < held - 0.5f;
            right = right && restarted == (fired == follows);
        }
        char name[64];
        std::snprintf(name, sizeof name, "FROM %d: restarted by track %d's triggers only", from, follows + 1);
        t.check(name, right);
    }

    // In the engine: track 2, a drone, has a saw on TRIG; track 1 a sequence hitting every sixteenth.
    for (int i = 0; i < 48000; i++) data[i] = int16_t(8000.0 * std::sin(2.0 * M_PI * 220.0 * i / 48000.0));
    sample.data = data;
    sample.frames = 48000;
    sample.rate = 48000;
    sample.channels = 1;
    engine.init();
    for (TrackShared &sh : engine.track) sh.grid = &grid;
    grid.generate(1, 0.1f);
    engine.set_sample(&sample);
    for (int k = 2; k < kTracks; k++) engine.track[k].mute = true;
    for (int k = 0; k < 2; k++) {
        engine.track[k].segment_start = 1000;
        engine.track[k].segment_end = 6000;
        engine.track[k].segment_serial = engine.track[k].segment_serial + 1;
    }
    engine.track[0].values[kMode] = 1;
    engine.track[0].values[kDivision] = 7;
    engine.track[0].values[kThreshold] = 0;
    volatile int16_t *m = engine.track[1].mods[0];
    m[kModType] = kWave;
    m[kModShape] = kSaw;
    m[kModSync] = kSyncTrigger;
    m[kModRate] = 140;
    run_clock(120.0f);
    auto listen = [&](int from, int &hits, int &restarts, int &stray) {
        m[kModFrom] = int16_t(from);
        hits = restarts = stray = 0;
        float out[2 * kBlock];
        engine.render(nullptr, out, kBlock);
        float last = engine.track[1].mod_out[0];
        for (int b = 0; b < 4 * 48000 / kBlock; b++) {
            const uint32_t before = engine.track[0].triggers;
            engine.render(nullptr, out, kBlock);
            const bool hit = engine.track[0].triggers != before, restarted = engine.track[1].mod_out[0] < last - 0.01f;
            hits += hit;
            restarts += restarted;
            stray += restarted && !hit;
            last = engine.track[1].mod_out[0];
        }
    };
    int hits, restarts, stray;
    listen(1, hits, restarts, stray);
    std::printf("FROM TRK 1, four seconds: track 1 hit %d times, track 2's saw restarted %d (%d without a hit)\n",
                hits, restarts, stray);
    t.check("a drone's modulator restarts on another track's hits, and only then", hits > 16 && restarts == hits && !stray);
    listen(0, hits, restarts, stray);
    t.check("on its own track's (a drone's: none), it does not", hits > 16 && restarts == 0);
    listen(3, hits, restarts, stray);
    t.check("on a muted track's (none), it does not", hits > 16 && restarts == 0);
    return t.finish();
}
