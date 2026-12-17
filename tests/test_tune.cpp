// TUNE (tuned_speed): SPEED on the nearest note of the project's scale, counted from the sample's own pitch, its
// direction kept; OFF and the slowest speeds as they were; the knob shows the note; and a modulator moving SPEED in
// the engine lands on the scale's notes only.
#include <enaga/testing.hpp>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>

#include "../engine.hpp"

using namespace enaga::testing;
using namespace ceremony;

namespace {

constexpr int kBlock = ENAGA_BLOCK_FRAMES;
int16_t data[48000];
Sample sample;
Engine engine;
PerlinGrid grid;

bool near(float a, double b) { return std::fabs(a - b) < 1e-4 * std::fabs(b) + 1e-6; }
double ratio(int semis) { return std::pow(2.0, semis / 12.0); }

bool snaps(float speed, int tune, int want) {
    int note = -99;
    const float got = tuned_speed(speed, tune, &note);
    const double exact = (speed < 0 ? -1.0 : 1.0) * ratio(want);
    const bool ok = note == want && near(got, exact);
    if (!ok) std::printf("  %.3f on scale %d: note %d, %.5f (want %d, %.5f)\n", speed, tune, note, got, want, exact);
    return ok;
}

const char *shown(int v, int16_t tune) {
    static char text[16];
    kTrackParams[kSpeed].format(v, text, sizeof text, &tune);
    return text;
}

}  // namespace

int main() {
    Checks t;
    enum { kChrom = 1, kMajor, kMinor, kPMaj, kPMin };
    t.check("OFF: as it was", tuned_speed(1.37f, 0) == 1.37f && tuned_speed(-0.71f, 0) == -0.71f);
    t.check("slower than 1/16: as it was", tuned_speed(0.05f, kChrom) == 0.05f && tuned_speed(-0.06f, kMajor) == -0.06f);
    t.check("CHROM: the nearest semitone", snaps(1.50f, kChrom, 7) && snaps(1.0f, kChrom, 0) && snaps(0.5f, kChrom, -12) &&
                                           snaps(2.0f, kChrom, 12) && snaps(1.97f, kChrom, 12) && snaps(0.26f, kChrom, -23) && snaps(0.25f, kChrom, -24));
    t.check("backwards keeps its direction", snaps(-1.50f, kChrom, 7) && snaps(-0.5f, kChrom, -12));
    t.check("MAJOR: 1.12 (2 semitones) and 1.40 (5.8: F#, between F and G) to the nearest of the scale",
            snaps(1.12f, kMajor, 2) && snaps(1.40f, kMajor, 5) && snaps(1.45f, kMajor, 7));
    t.check("PMAJ, PMIN: no fourth, no third", snaps(1.33f, kPMaj, 4) && snaps(1.20f, kPMin, 3) && snaps(1.27f, kPMin, 5));
    t.check("below the root, by octaves: 0.75 (-5) on MINOR is a G below", snaps(0.75f, kMinor, -5));

    t.check("the knob shows the note: +7, <+7 backwards, -12, +0; too slow or OFF, the speed",
            !std::strcmp(shown(150, 1), "+7") && !std::strcmp(shown(-150, 1), "<+7") && !std::strcmp(shown(50, 1), "-12") &&
            !std::strcmp(shown(100, 2), "+0") && !std::strcmp(shown(5, 1), "0.05") && !std::strcmp(shown(150, 0), "1.50"));

    // In the engine: one drone, a sine moving SPEED widely, TUNE PMIN. Every block's speed is one of the scale's notes.
    for (int i = 0; i < 48000; i++) data[i] = int16_t(8000.0 * std::sin(2.0 * M_PI * 220.0 * i / 48000.0));
    sample.data = data;
    sample.frames = 48000;
    sample.rate = 48000;
    sample.channels = 1;
    engine.init();
    for (TrackShared &sh : engine.track) sh.grid = &grid;
    grid.generate(1, 0.1f);
    engine.set_sample(&sample);
    for (int k = 1; k < kTracks; k++) engine.track[k].mute = true;
    TrackShared &sh = engine.track[0];
    sh.segment_start = 1000;
    sh.segment_end = 9000;
    sh.segment_serial = sh.segment_serial + 1;
    sh.values[kSpeed] = 100;
    sh.mods[0][kModType] = kWave;
    sh.mods[0][kModShape] = kSine;
    sh.mods[0][kModRate] = 160;
    sh.route[kSpeed] = 0;
    sh.depth[kSpeed] = 60;
    engine.global[kTune] = kPMin;
    run_clock(120.0f);
    std::set<int> heard;
    bool on_scale = true;
    int slow = 0;
    float out[2 * kBlock];
    for (int b = 0; b < 2 * 48000 / kBlock; b++) {
        engine.render(nullptr, out, kBlock);
        const int v = sh.effective[kSpeed];
        int note = 0;
        tuned_speed(float(v) * 0.01f, kPMin, &note);
        const int within = ((note % 12) + 12) % 12;
        const float size = float(v < 0 ? -v : v) * 0.01f;   // in hundredths: as near as they can be
        if (size < 1.0f / 16.0f) { slow++; continue; }      // passing through standing still: not tuned
        if (!on_scale) continue;
        if (!((within == 0 || within == 3 || within == 5 || within == 7 || within == 10) &&
              std::fabs(size - float(ratio(note))) <= 0.0051f))
            std::printf("  off the scale: SPEED %d, note %d\n", v, note);
        on_scale = on_scale && (within == 0 || within == 3 || within == 5 || within == 7 || within == 10) &&
                   std::fabs(size - float(ratio(note))) <= 0.0051f;
        heard.insert(note);
    }
    std::printf("a sine on SPEED, PMIN, two seconds: %d blocks too slow to tune, %zu notes:", slow, heard.size());
    for (int n : heard) std::printf(" %+d", n);
    std::printf("\n");
    t.check("a modulator on SPEED plays the scale's notes, and only those", on_scale && heard.size() >= 5);
    engine.global[kTune] = 0;
    std::set<int> free_speeds;
    for (int b = 0; b < 48000 / kBlock; b++) {
        engine.render(nullptr, out, kBlock);
        free_speeds.insert(sh.effective[kSpeed]);
    }
    t.check("TUNE OFF: it glides again", free_speeds.size() > 40);
    return t.finish();
}
