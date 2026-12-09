// A quantized scene recall (Engine::cue): the tracks change on the step, beat or bar asked for, in the block of its
// tick and before anything triggers on it, so the new scene plays its own downbeat.
#include <enaga/testing.hpp>

#include <cstdio>
#include <vector>

#include "../project.hpp"

using namespace enaga::testing;
using namespace ceremony;

namespace {

constexpr int kBlock = ENAGA_BLOCK_FRAMES;
constexpr double kFramesPerTick = 48000.0 * 60.0 / (120.0 * 96.0);   // 250: at 120 BPM

int16_t data[48000];   // the first half +, the second half -: which segment plays is which sign
Sample sample;
Engine engine;
Snapshot scene;
PerlinGrid on, off;                       // every step triggers; none does
PerlinGrid *none[kTracks] = {}, *with_on[kTracks] = {};

void block(float *out) { engine.render(nullptr, out, kBlock); }

// The tracks as the tests start: drones on the first half, and the clock at `from` ticks.
void fresh(uint32_t from, int mode) {
    for (int t = 0; t < kTracks; t++) {
        TrackShared &sh = engine.track[t];
        sh.values[kMode] = int16_t(mode);
        sh.values[kLevel] = 50;
        sh.mute = t != 0;
        sh.segment_start = 0;
        sh.segment_end = 24000;
        sh.segment_serial = sh.segment_serial + 1;
        sh.grid = &off;
    }
    float out[2 * kBlock];
    stop_clock();
    for (int i = 0; i < 20; i++) block(out);
    run_clock(120.0f, from);
}

// Blocks from now until the cue is taken (-1: not within `most`).
int wait(int most) {
    const uint32_t before = engine.cues_taken();
    float out[2 * kBlock];
    for (int b = 0; b < most; b++) {
        block(out);
        if (engine.cues_taken() != before) return b;
    }
    return -1;
}

// What tracks 1 (a sequence) and 2 (a drone) do for `blocks` blocks: where each plays, its step, its modulators.
std::vector<float> follow(int blocks) {
    std::vector<float> seen;
    float out[2 * kBlock];
    for (int b = 0; b < blocks; b++) {
        block(out);
        for (int t = 0; t < 2; t++) {
            const TrackShared &sh = engine.track[t];
            seen.push_back(float(sh.playhead));
            seen.push_back(float(sh.step));
            for (int m = 0; m < kMods; m++) seen.push_back(float(sh.mod_out[m]));
        }
    }
    return seen;
}

}  // namespace

int main() {
    Checks t;
    for (int i = 0; i < 48000; i++) data[i] = int16_t(i < 24000 ? 8000 : -8000);
    sample.data = data;
    sample.frames = 48000;
    sample.channels = 1;
    engine.init();
    engine.set_sample(&sample);
    on.generate(1, 0.1f);
    off.generate(1, 0.1f);
    for (PerlinGrid *&g : with_on) g = &on;

    scene.defaults();
    for (TrackSnapshot &s : scene.tracks) {
        s.segment_start = 24000;
        s.segment_end = 48000;
        s.mute = 1;
        s.clamp(48000);
    }
    scene.tracks[0].mute = 0;

    // Asked for 10 ticks into a bar: each quantize lands in the block its tick falls in.
    const char *const names[] = {"", "a step", "a beat", "a bar"};
    for (int q = 1; q < 4; q++) {
        fresh(10, 0);
        engine.cue(scene.tracks, none, uint32_t(kQuantizeTicks[q]));
        const int expect = int((kQuantizeTicks[q] - 10) * kFramesPerTick) / kBlock;
        const int got = wait(2000);
        std::printf("%s: block %d, its tick in block %d\n", names[q], got, expect);
        t.check(names[q], got >= expect - 1 && got <= expect + 1);
        t.check("the new segment, mute and all", engine.track[0].segment_start == 24000 && engine.track[1].mute);
    }

    // It stays the old scene until then, and is heard as the new one in the very block.
    {
        fresh(300, 0);
        engine.cue(scene.tracks, none, 384);
        const uint32_t before = engine.cues_taken();
        float out[2 * kBlock];
        bool early = false;
        for (int b = 0; b < 2000 && engine.cues_taken() == before; b++) {
            early = early || (engine.cues_taken() == before && engine.track[0].playhead >= 24000);
            block(out);
        }
        t.check("the old scene plays up to it", !early);
        t.check("the new one from its block", engine.track[0].playhead >= 24000);
    }

    // The downbeat is the new scene's: a pattern that never fires gives way to one that always does (its grid comes
    // with it), and the bar's first step triggers in the block of the change, once.
    {
        scene.tracks[0].values[kMode] = 1;
        scene.tracks[0].values[kDivision] = 4;      // 1/8
        scene.tracks[0].values[kThreshold] = 0;
        fresh(200, 1);
        engine.track[0].values[kThreshold] = 100;
        const uint32_t triggers = engine.track[0].triggers;
        engine.cue(scene.tracks, with_on, 384);
        t.check("the bar comes", wait(2000) > 0);
        t.check("the new scene plays its downbeat", engine.track[0].triggers == triggers + 1);
        t.check("with its own grid", engine.track[0].grid == &on);
        float out[2 * kBlock];
        for (int b = 0; b < 150; b++) block(out);   // 9,600 frames: short of the next 1/8 (12,000)
        t.check("once", engine.track[0].triggers == triggers + 1);
    }

    // The pattern starts over at its first step: on windows where only one of steps 1 and 2 fires, the downbeat tells
    // which was played. From the same window (the new segment starts it over) and from another (so does the move).
    {
        scene.tracks[0].values[kDivision] = 4;
        scene.tracks[0].values[kThreshold] = 50;
        for (int first = 0; first < 2; first++) {
            int wx = -1, wy = 0;
            for (int y = 0; y <= kMaxWindowPos && wx < 0; y++)
                for (int x = 1; x <= kMaxWindowPos && wx < 0; x++)
                    if ((on.get(x, y) > 0.5f) == (first == 1) && (on.get(x + 1, y) > 0.5f) == (first == 0)) { wx = x; wy = y; }
            t.check("a window to tell by", wx > 0);
            scene.tracks[0].values[kPerlinX] = int16_t(wx);
            scene.tracks[0].values[kPerlinY] = int16_t(wy);
            for (int moved = 0; moved < 2; moved++) {
                fresh(0, 1);
                engine.track[0].values[kThreshold] = 100;
                engine.track[0].values[kPerlinX] = int16_t(wx - moved);
                engine.track[0].values[kPerlinY] = int16_t(wy);
                float out[2 * kBlock];
                for (int b = 0; b < 900; b++) block(out);   // some steps into the old pattern
                const uint32_t triggers = engine.track[0].triggers;
                engine.cue(scene.tracks, with_on, 384);
                t.check("the bar comes", wait(2000) > 0);
                t.check("the downbeat is step 1", engine.track[0].step == 0);
                t.check(first ? "step 1 is heard on it" : "step 2 is not", engine.track[0].triggers == triggers + uint32_t(first));
            }
        }
    }

    // A swung offbeat of the old scene's, still to come when the scene changes, doesn't play in the new one.
    {
        scene.tracks[0].values[kThreshold] = 0;
        scene.tracks[0].values[kDivision] = 2;      // 1/4: nothing of its own before the next beat
        fresh(40, 1);
        engine.global[kSwing] = 80;                 // the 1/8 at tick 48 comes 14 ticks late
        engine.track[0].values[kDivision] = 4;
        engine.track[0].values[kThreshold] = 0;
        float out[2 * kBlock];
        for (int b = 0; b < int(10 * kFramesPerTick) / kBlock; b++) block(out);   // past tick 48
        const uint32_t triggers = engine.track[0].triggers;
        engine.cue(scene.tracks, with_on, 1);       // the very next tick
        t.check("changed under a swung step", wait(20) >= 0);
        for (int b = 0; b < int(20 * kFramesPerTick) / kBlock; b++) block(out);   // past tick 62
        t.check("the old offbeat is dropped", engine.track[0].triggers == triggers);
        engine.global[kSwing] = 50;
    }

    // Called off; and the transport stopping lets it in without waiting for a tick.
    fresh(10, 0);
    engine.cue(scene.tracks, none, 384);
    engine.uncue();
    t.check("called off", wait(2000) < 0 && engine.track[0].segment_start == 0);
    fresh(10, 0);
    engine.cue(scene.tracks, none, 384);
    t.check("still waiting", wait(20) < 0);
    stop_clock();
    const int stopped = wait(50);
    t.check("stopping lets it in, after the 5 ms fade", stopped >= 3 && stopped <= 6);

    // Play starts everything from the top: patterns, drones and modulators do the same after every start, whatever
    // was going on before it, stopped or not, and a muted track with them. Going on from a later tick doesn't.
    {
        fresh(0, 1);
        engine.track[1].values[kMode] = 0;
        engine.track[1].mute = false;
        for (int k = 0; k < 2; k++) {
            TrackShared &sh = engine.track[k];
            sh.values[kThreshold] = 50;
            sh.grid = &on;
            sh.mods[0][kModRate] = 130;                  // a wave, free
            sh.mods[1][kModType] = kTuring;              // a Turing loop that repeats
            sh.mods[1][kModProb] = 0;
            sh.mods[1][kModSmooth] = 50;
            sh.mods[2][kModSync] = kSyncTrigger;         // a wave a trigger
            sh.mods[3][kModSync] = kSyncTempo;
        }
        float out[2 * kBlock];
        for (int b = 0; b < 777; b++) block(out);
        stop_clock();
        for (int b = 0; b < 333; b++) block(out);
        run_clock(120.0f, 0);
        const std::vector<float> first = follow(1500);
        t.check("play: the pattern from step 1", first[1] == 0.0f);
        t.check("play: the drone from its start", first[2 + kMods] < 2 * kBlock);
        for (int b = 0; b < 100; b++) block(out);
        run_clock(120.0f, 0);
        t.check("again while playing: the same", follow(1500) == first);
        engine.track[0].mute = engine.track[1].mute = true;
        stop_clock();
        for (int b = 0; b < 55; b++) block(out);
        run_clock(120.0f, 0);
        block(out);
        engine.track[0].mute = engine.track[1].mute = false;
        block(out);
        t.check("a muted track starts over too", engine.track[1].playhead < 2 * kBlock);

        for (int b = 0; b < 100; b++) block(out);
        const uint32_t playhead = engine.track[1].playhead;
        run_clock(120.0f, 1001);
        block(out);
        t.check("going on from a later tick: no restart", engine.track[1].playhead == playhead + kBlock);
    }

    return t.finish();
}
