// The playhead's long exposure (Engine::trail): steady on a loop too short for the screen to follow, a head with a
// tail on a longer one, and a short hit still there when the next frame is drawn.
#include <enaga/testing.hpp>

#include "../engine.hpp"

using namespace enaga::testing;
using namespace ceremony;

namespace {

constexpr int kBlock = ENAGA_BLOCK_FRAMES, kColumns = 128;
int16_t data[96000];
Sample sample;
Engine engine;
PerlinGrid on;

void blocks(int n) {
    float out[2 * kBlock];
    for (int b = 0; b < n; b++) engine.render(nullptr, out, kBlock);
}

void segment(uint32_t start, uint32_t end, int mode) {
    TrackShared &sh = engine.track[0];
    sh.values[kMode] = int16_t(mode);
    sh.segment_start = start;
    sh.segment_end = end;
    sh.segment_serial = sh.segment_serial + 1;
}

// The most any column changes from one screen frame (37 or 38 blocks) to the next, and the least lit it gets.
void flicker(uint32_t start, uint32_t end, float &change, float &least) {
    float was[kColumns], now[kColumns];
    change = 0;
    least = 1;
    for (int f = 0; f < 40; f++) {
        blocks(37 + f % 2);
        engine.trail(0, start, end, kColumns, now);
        for (int x = 0; x < kColumns; x++) {
            const float d = f ? now[x] - was[x] : 0.0f;
            if (d > change) change = d;
            if (-d > change) change = -d;
            if (now[x] < least) least = now[x];
            was[x] = now[x];
        }
    }
}

float brightest(const float *v, int from, int to) {
    float most = 0;
    for (int x = from; x < to; x++) if (v[x] > most) most = v[x];
    return most;
}

}  // namespace

int main() {
    Checks t;
    sample.data = data;
    sample.frames = 96000;
    sample.channels = 1;
    sample.rate = 48000;
    engine.init();
    engine.set_sample(&sample);
    for (int k = 0; k < kTracks; k++) engine.track[k].mute = k != 0;

    float lit[kColumns], change, least;
    const int16_t normal = engine.track[0].values[kSpeed];
    for (int speed = 0; speed < 2; speed++) {
        engine.track[0].values[kSpeed] = int16_t(speed ? -normal : normal);   // forwards, then backwards
        segment(1000, 1480, 0);   // 10 ms
        blocks(200);
        flicker(1000, 1480, change, least);
        t.check("a 10 ms loop: every column lit", least == 1.0f);
        t.check("and steady", change == 0.0f);
    }
    engine.track[0].values[kSpeed] = normal;
    blocks(1);
    t.check("all of it every frame", engine.sweep(0, 1000, 1480) > 1.0f);

    segment(0, 96000, 0);         // 2 s
    blocks(400);                  // 25600 frames: column 34
    engine.trail(0, 0, 96000, kColumns, lit);
    t.check("a 2 s loop: bright at the head", brightest(lit, 33, 35) > 0.9f);
    t.check("fading behind it", lit[30] > 0.1f && lit[30] < lit[32] && lit[32] <= lit[33]);
    t.check("dark ahead and far behind", brightest(lit, 36, kColumns) == 0.0f && brightest(lit, 0, 20) == 0.0f);
    t.check("a little of it a frame", engine.sweep(0, 0, 96000) < 0.05f);

    engine.trail(0, 50000, 50480, kColumns, lit);
    t.check("another segment: none of this one", brightest(lit, 0, kColumns) == 0.0f);
    engine.track[0].mute = true;
    blocks(120);
    engine.trail(0, 0, 96000, kColumns, lit);
    t.check("muted: gone", brightest(lit, 0, kColumns) == 0.0f);
    engine.track[0].mute = false;

    // A 10 ms hit a beat: over when the screen draws, seen all the same, then gone before the next.
    on.generate(1, 0.1f);
    engine.track[0].values[kThreshold] = 0;
    engine.track[0].values[kDivision] = 2;
    engine.track[0].grid = &on;
    stop_clock();
    blocks(20);
    segment(1000, 1480, 1);
    blocks(130);
    engine.trail(0, 1000, 1480, kColumns, lit);
    t.check("no hit yet", brightest(lit, 0, kColumns) == 0.0f);
    const uint32_t before = engine.track[0].triggers;
    run_clock(120.0f, 0);
    blocks(30);                   // 40 ms: the hit is 30 ms gone
    engine.trail(0, 1000, 1480, kColumns, lit);
    t.check("a hit", engine.track[0].triggers == before + 1 && !engine.track[0].sounding);
    t.check("seen after it has ended", lit[0] > 0.3f && lit[127] > 0.3f && lit[0] < lit[127] && lit[127] < 1.0f);
    return t.finish();
}
