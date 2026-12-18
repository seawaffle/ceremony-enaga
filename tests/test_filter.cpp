// FILTER's knob D. LPG: each time a drone comes round its loop the gate is struck, and the sound falls away over
// DECAY, its level and brightness together; a short DECAY falls far between strikes, a long one hardly at all.
// BODY: 0 is the filter as it was; on a resonant filter it rounds the ringing off (lower peaks), stays bounded, and
// leaves quiet sound as it was. NOTCH: deep at CUTOFF; WIDTH parts its two notches an octave either side.
#include <enaga/testing.hpp>

#include <cmath>
#include <cstdio>
#include <vector>

#include "../engine.hpp"

using namespace enaga::testing;
using namespace ceremony;

namespace {

constexpr int kBlock = ENAGA_BLOCK_FRAMES;
constexpr uint32_t kLength = 480000;   // 10 s, mono
std::vector<int16_t> data(kLength);
Sample sample;
Engine engine;
PerlinGrid grid;

// Each block's RMS over `seconds` (the left channel).
std::vector<double> block_rms(double seconds) {
    std::vector<double> out;
    float buf[2 * kBlock];
    for (size_t b = 0; b < frames(seconds) / kBlock; b++) {
        engine.render(nullptr, buf, kBlock);
        double s = 0;
        for (int i = 0; i < kBlock; i++) s += double(buf[2 * i]) * buf[2 * i];
        out.push_back(std::sqrt(s / kBlock));
    }
    return out;
}

double peak_of(double seconds) {
    float buf[2 * kBlock];
    double p = 0;
    for (size_t b = 0; b < frames(seconds) / kBlock; b++) {
        engine.render(nullptr, buf, kBlock);
        for (int i = 0; i < 2 * kBlock; i++) p = std::fmax(p, std::fabs(double(buf[i])));
    }
    return p;
}

// How far the level falls within a loop: the loudest block against the quietest, in dB.
double swing_db(const std::vector<double> &rms) {
    double hi = 0, lo = 1e9;
    for (double v : rms) { hi = std::fmax(hi, v); lo = std::fmin(lo, v); }
    return 20.0 * std::log10(hi / std::fmax(lo, 1e-9));
}

void fill(double amplitude, bool noise) {
    uint32_t seed = 22222;
    for (uint32_t i = 0; i < kLength; i++) {
        seed = seed * 1664525u + 1013904223u;
        // (750 Hz: one whole cycle a block, so a block's RMS is steady)
        const double v = noise ? double(int32_t(seed) >> 8) / 8388608.0 : std::sin(2.0 * M_PI * 750.0 * i / 48000.0);
        data[i] = int16_t(32767.0 * amplitude * v);
    }
}

}  // namespace

int main() {
    Checks t;
    fill(0.5, false);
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
    sh.segment_start = 0;
    sh.segment_end = 24000;                      // a 0.5 s loop
    sh.segment_serial = sh.segment_serial + 1;
    run_clock(120.0f);

    // ---- LPG
    sh.values[kFilterType] = kLowPass;
    block_rms(1.0);
    const double plain = swing_db(block_rms(1.0));
    sh.values[kFilterType] = kLowPassGate;
    sh.values[kFilterD] = 0;                     // DECAY 40 ms
    block_rms(1.0);
    const double short_decay = swing_db(block_rms(1.0));
    sh.values[kFilterD] = 100;                   // 2.56 s
    block_rms(1.0);
    const double long_decay = swing_db(block_rms(1.0));
    std::printf("level swing in a 0.5 s loop: LP %.1f dB, LPG DECAY 40 ms %.1f dB, 2.56 s %.1f dB\n", plain,
                short_decay, long_decay);
    t.check("LP: steady", plain < 1.0);
    t.check("LPG, short DECAY: struck each time round, falls far between", short_decay > 30.0);
    t.check("LPG, long DECAY: falls little in a loop", long_decay < 6.0);

    // ---- NOTCH: at CUTOFF 750 Hz (the tone's), WIDTH 0 cuts it deep; WIDTH 100 parts the two notches an octave
    // either side, so the tone between them comes through, and one an octave up is cut instead.
    // The tone's own level, 750 Hz alone: the colour chain's drive, never bypassed, adds harmonics a notch at 750 Hz
    // leaves be.
    auto level_db = [&]() {
        block_rms(0.5);
        float buf[2 * kBlock];
        double c = 0, sn = 0;
        for (int b = 0; b < 750; b++) {   // 1 s: a whole number of 750 Hz cycles
            engine.render(nullptr, buf, kBlock);
            for (int i = 0; i < kBlock; i++) {
                const double ph = 2.0 * M_PI * 750.0 * (b * kBlock + i) / 48000.0;
                c += buf[2 * i] * std::cos(ph);
                sn += buf[2 * i] * std::sin(ph);
            }
        }
        return 10.0 * std::log10(c * c + sn * sn + 1e-30);
    };
    sh.values[kFilterType] = kLowPass;
    sh.values[kCutoff] = 200;
    sh.values[kFilterD] = 0;
    const double through = level_db();
    sh.values[kFilterType] = kNotch;
    sh.values[kCutoff] = 95;                     // 750 Hz
    const double centre = level_db() - through;
    sh.values[kFilterD] = 100;
    const double parted = level_db() - through;
    sh.values[kCutoff] = 71;                     // 375 Hz: its upper notch on 750
    const double upper = level_db() - through;
    std::printf("NOTCH on a 750 Hz tone: WIDTH 0 at 750 Hz %.1f dB, WIDTH 100 %.1f dB, WIDTH 100 at 375 Hz %.1f dB\n",
                centre, parted, upper);
    t.check("NOTCH: cuts deep where it sits", centre < -40.0);
    t.check("WIDTH parts it: the middle comes through", parted > centre + 20.0);
    t.check("and the notch an octave up cuts there", upper < -30.0);
    sh.values[kFilterD] = 0;
    sh.values[kCutoff] = 200;

    // ---- BODY, on noise through a resonant low-pass
    fill(0.5, true);
    sh.values[kFilterType] = kLowPass;
    sh.values[kCutoff] = 110;
    sh.values[kResonance] = 100;
    sh.values[kFilterD] = 0;
    peak_of(0.5);
    const double clean = peak_of(2.0);
    sh.values[kFilterD] = 100;
    peak_of(0.5);
    const double body = peak_of(2.0);
    std::printf("resonant low-pass on noise, peak: BODY 0 %.3f, BODY 100 %.3f\n", clean, body);
    t.check("BODY rounds the resonance off", body < 0.7 * clean);
    t.check("and stays bounded", std::isfinite(body) && body > 0.01);

    // Quiet sound: BODY leaves it as it was (within 1 dB).
    fill(0.002, true);
    sh.values[kFilterD] = 0;
    block_rms(0.5);
    std::vector<double> a = block_rms(1.0);
    sh.values[kFilterD] = 100;
    block_rms(0.5);
    std::vector<double> b = block_rms(1.0);
    double sa = 0, sb = 0;
    for (double v : a) sa += v * v;
    for (double v : b) sb += v * v;
    const double change = 10.0 * std::log10(sb / sa);
    std::printf("quiet noise: BODY 100 against 0, %.2f dB\n", change);
    t.check("quiet sound passes as it was", std::fabs(change) < 1.0);
    return t.finish();
}
