// CREEP (Engine::creep): the segment slides through the sample at the speed the knob says, either way, and wraps round
// at the sample's ends; the playhead stays on its frame as it goes; drones and sequences both; never while stopped. A
// scene's segment stays where it was stored: a recall, a new segment or play from the top starts from there again.
#include <enaga/testing.hpp>

#include <cmath>
#include <cstdio>
#include <vector>

#include "../engine.hpp"
#include "../project.hpp"

using namespace enaga::testing;
using namespace ceremony;

namespace {

constexpr int kBlock = ENAGA_BLOCK_FRAMES;
constexpr uint32_t kLength = 480000;   // 10 s, mono
std::vector<int16_t> data(kLength);
Sample sample;
Engine engine;
PerlinGrid grid;

void render_seconds(double s) {
    float out[2 * kBlock];
    for (size_t b = 0; b < frames(s) / kBlock; b++) engine.render(nullptr, out, kBlock);
}

void set_segment(uint32_t start, uint32_t len) {
    TrackShared &sh = engine.track[0];
    sh.segment_start = start;
    sh.segment_end = start + len;
    sh.segment_serial = sh.segment_serial + 1;
}

uint32_t now_start() {
    uint32_t a, b;
    engine.segment_now(0, a, b);
    return a;
}

}  // namespace

int main() {
    Checks t;
    for (uint32_t i = 0; i < kLength; i++) data[i] = int16_t(8000.0 * std::sin(2.0 * M_PI * 220.0 * i / 48000.0));
    sample.data = data.data();
    sample.frames = kLength;
    sample.rate = 48000;
    sample.channels = 1;
    engine.init();
    for (TrackShared &sh : engine.track) sh.grid = &grid;
    grid.generate(1, 0.1f);
    engine.set_sample(&sample);
    for (int k = 1; k < kTracks; k++) engine.track[k].mute = true;
    TrackShared &sh = engine.track[0];
    sh.values[kMode] = 0;                        // DRONE
    run_clock(120.0f);

    const uint32_t len = 4800;                   // 0.1 s
    set_segment(48000, len);
    render_seconds(2.0);
    t.check("off: the segment stays put", now_start() == 48000);

    // At 100 its length goes by once a second: 4800 frames a second, forwards.
    sh.values[kCreep] = 100;
    render_seconds(1.0);
    const uint32_t moved = now_start() - 48000;
    std::printf("CREEP 100, one second: %u frames (its length %u)\n", moved, len);
    t.check("100: its length in a second", moved > len - 100 && moved < len + 100);
    t.check("the scene's segment stays where it was", sh.segment_start == 48000 && sh.segment_end == 48000 + len);
    static Snapshot scene;
    scene.capture(engine);
    t.check("a scene stored now holds the segment set, not where it has crept to",
            scene.tracks[0].segment_start == 48000 && scene.tracks[0].segment_end == 48000 + len);
    uint32_t a, b;
    engine.segment_now(0, a, b);
    t.check("the segment as it plays keeps its length", b - a == len);

    // The playhead stays on its frame: a block's step is 64 frames at SPEED 1, with or without creep, but at a seam.
    bool steady = true;
    uint32_t last = sh.playhead;
    for (int k = 0; k < 400; k++) {
        float out[2 * kBlock];
        engine.render(nullptr, out, kBlock);
        const int32_t step = int32_t(sh.playhead) - int32_t(last);
        last = sh.playhead;
        steady = steady && (std::abs(step - kBlock) <= 1 || step < 0);   // (back: the loop came round)
    }
    t.check("the playhead goes on from the frame it was on", steady);

    // Backwards, and the slowest: 1 goes by once in 10 minutes (8 frames a second for 0.1 s).
    set_segment(48000, len);
    sh.values[kCreep] = -100;
    render_seconds(1.0);
    t.check("-100: backwards", 48000 - now_start() > len - 100 && 48000 - now_start() < len + 100);
    set_segment(48000, len);
    sh.values[kCreep] = 1;
    render_seconds(10.0);
    std::printf("CREEP 1, ten seconds: %u frames\n", now_start() - 48000);
    t.check("1: its length in 10 minutes", now_start() - 48000 >= 70 && now_start() - 48000 <= 90);

    // Wraps round at the end of the sample, and at the start going back.
    sh.values[kCreep] = 100;
    set_segment(kLength - len - 2400, len);
    render_seconds(1.0);
    std::printf("past the end: starts at %u\n", now_start());
    t.check("forwards past the end: on from the start", now_start() < len);
    engine.segment_now(0, a, b);
    t.check("never past the end of the sample", b <= kLength);
    sh.values[kCreep] = -100;
    set_segment(2400, len);
    render_seconds(1.0);
    t.check("backwards past the start: on from the end", now_start() > kLength - 2 * len);

    // A recall (the same segment set again), a new segment or play from the top: from where the scene has it.
    sh.values[kCreep] = 100;
    set_segment(48000, len);
    render_seconds(0.5);
    set_segment(48000, len);
    render_seconds(0.02);
    t.check("a recall puts it back", now_start() - 48000 < 200);
    render_seconds(0.5);
    run_clock(120.0f, 0);
    render_seconds(0.02);
    t.check("play from the top puts it back", now_start() - 48000 < 200);

    // Stopped, nothing moves.
    render_seconds(0.5);
    stop_clock();
    render_seconds(0.1);
    const uint32_t held = now_start();
    render_seconds(2.0);
    t.check("stopped: it stays where it got to", now_start() == held && held > 48000 + 1000);
    run_clock(120.0f, 960);

    // A sequence creeps too.
    set_segment(48000, len);
    sh.values[kCreep] = 0;
    sh.values[kMode] = 1;
    render_seconds(1.0);
    t.check("a sequence at 0 stays put", now_start() == 48000);
    sh.values[kCreep] = 100;
    render_seconds(1.0);
    t.check("a sequence creeps", now_start() - 48000 > len - 100 && now_start() - 48000 < len + 100);

    // A muted track keeps its place.
    set_segment(48000, len);
    sh.mute = true;
    render_seconds(1.0);
    t.check("muted: still", now_start() == 48000);
    return t.finish();
}
