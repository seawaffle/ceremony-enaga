// The performance effects (perform.cpp): nothing held leaves the bus alone; SKIP repeats exactly what went before, to
// the frame, and as a tone at its pitch; REVERSE, SEEK, PHASE, DROPOUT and AGE do what they say; none of them clicks on
// the way in or out; and in the engine only the tracks chosen feed them, and FREEZE holds the delay and the reverb.
#include <enaga/testing.hpp>

#include <cmath>
#include <cstdio>
#include <vector>

#include "../project.hpp"

using namespace enaga::testing;
using namespace ceremony;

namespace {

constexpr int kBlock = ENAGA_BLOCK_FRAMES;
constexpr double kPi = 3.14159265358979;

struct Stereo { std::vector<float> l, r; };

// A bus that never repeats within a ring: two slow sweeps, so a frame's value says where it came from.
float source(uint32_t i, int side) {
    const double t = double(i) / 48000.0;
    return float(0.5 * std::sin(2 * kPi * (side ? 71.0 * t + 3.1 * t * t : 50.0 * t + 4.3 * t * t)));
}

void play(Perform &p, uint32_t &at, int blocks, const Perform::Settings &s, Stereo &out) {
    for (int b = 0; b < blocks; b++) {
        float l[kBlock], r[kBlock];
        for (int i = 0; i < kBlock; i++) { l[i] = source(at + uint32_t(i), 0); r[i] = source(at + uint32_t(i), 1); }
        p.process(l, r, kBlock, s);
        out.l.insert(out.l.end(), l, l + kBlock);
        out.r.insert(out.r.end(), r, r + kBlock);
        at += kBlock;
    }
}

Perform::Settings hold(int effect, float amount) {
    Perform::Settings s;
    s.held = 1u << effect;
    if (effect == kPfSkip || effect == kPfReverse || effect == kPfSeek || effect == kPfPhase) s.reader = effect;
    for (float &a : s.amount) a = amount;
    return s;
}

float largest_step(const std::vector<float> &x) {
    float most = 0;
    for (size_t i = 1; i < x.size(); i++) most = std::fmax(most, std::fabs(x[i] - x[i - 1]));
    return most;
}

float rms(const float *x, int n) {
    double s = 0;
    for (int i = 0; i < n; i++) s += double(x[i]) * x[i];
    return float(std::sqrt(s / n));
}

int16_t data[96000];
Sample sample;
Engine engine;
Perform perform;

}  // namespace

int main() {
    Checks t;
    const Perform::Settings none;
    const uint32_t kPress = 200 * kBlock * 8;   // 102,400 frames in
    auto fresh = [&](uint32_t &at) {
        perform.init();
        at = 0;
        Stereo s;
        play(perform, at, int(kPress) / kBlock, none, s);
        return s;
    };
    uint32_t at;

    {
        const Stereo s = fresh(at);
        bool same = true;
        for (uint32_t i = 0; i < kPress; i++) same = same && s.l[i] == source(i, 0) && s.r[i] == source(i, 1);
        t.check("nothing held: the bus untouched", same);
    }

    // SKIP at 1/8 (12,000 frames): pass after pass of the 1/8 before the press, then the bus again.
    {
        fresh(at);
        Stereo s;
        play(perform, at, 1000, hold(kPfSkip, 0.15f), s);
        float off = 0;
        for (int i = 200; i < 64000; i++) {
            const int in = i % 12000;
            if (in > 12000 - 200 || in < 4) continue;          // the crossfades
            off = std::fmax(off, std::fabs(s.l[size_t(i)] - source(kPress - 12000 + uint32_t(in), 0)));
            off = std::fmax(off, std::fabs(s.r[size_t(i)] - source(kPress - 12000 + uint32_t(in), 1)));
        }
        std::printf("SKIP 1/8: at most %.6f off the loop it should be\n", double(off));
        t.check("SKIP 1/8: the last 1/8, to the frame", off < 0.0005f);
        Stereo after;
        play(perform, at, 10, none, after);
        bool same = true;
        for (int i = 128; i < 640; i++) same = same && after.l[size_t(i)] == source(at - 640 + uint32_t(i), 0);
        t.check("let go: the bus again", same);
        s.l.insert(s.l.end(), after.l.begin(), after.l.end());
        std::printf("SKIP: largest step %.4f (the bus: %.4f)\n", double(largest_step(s.l)), 0.5 * 2 * kPi * 75 / 48000);
        t.check("no clicks", largest_step(s.l) < 0.02f);
    }

    // SKIP as a tone: the period of its pitch.
    for (float amount : {0.76f, 0.9f, 1.0f}) {
        float hz;
        t.check("a tone", Perform::skip_beats(amount, &hz) == 0.0f);
        fresh(at);
        Stereo s;
        play(perform, at, 400, hold(kPfSkip, amount), s);
        const int period = int(48000.0f / hz + 0.5f);
        float off = 0;
        for (int i = 4000; i < 20000; i++) off = std::fmax(off, std::fabs(s.l[size_t(i)] - s.l[size_t(i + period)]));
        std::printf("SKIP %.0f: %.1f Hz, %d frames, period to %.5f\n", double(amount * 100), double(hz), period, double(off));
        t.check("at its pitch", off < 0.001f);
    }

    // Leaning in on SKIP, all the way and back: shorter at once, and smooth.
    {
        fresh(at);
        Stereo s;
        for (int k = 0; k <= 200; k++) play(perform, at, 4, hold(kPfSkip, k <= 100 ? float(k) * 0.01f : float(200 - k) * 0.01f), s);
        t.check("SKIP swept: no clicks", largest_step(s.l) < 0.05f);
        fresh(at);
        Stereo u;
        play(perform, at, 20, hold(kPfSkip, 0.0f), u);          // a 1/4, just begun
        play(perform, at, 40, hold(kPfSkip, 0.6f), u);          // a 1/32: 3,000 frames, the last of them
        const uint32_t head = perform.head[0];
        t.check("SKIP shortened mid-pass: in the new loop already", kPress - head <= 3000 + 96);
    }

    // A hand held steady drifts: the step holds until the amount is clearly past the next one's edge (kStay), and a
    // tone's until it is past the next tone's by less than a tone (a lean plays every note).
    t.check("stay: 1/16 kept just past 1/32's edge", Perform::stay(2, 0.56f, Perform::skip_step, 4) == 2);
    t.check("stay: 1/32 once clearly past", Perform::stay(2, 0.60f, Perform::skip_step, 4) == 3);
    t.check("stay: 1/32 kept just under its edge", Perform::stay(3, 0.52f, Perform::skip_step, 4) == 3);
    t.check("stay: back to 1/16 once clearly under", Perform::stay(3, 0.50f, Perform::skip_step, 4) == 2);
    t.check("stay: a tone kept just past the next", Perform::stay(9, 0.827f, Perform::skip_step, 4) == 9);
    t.check("stay: the next tone within one", Perform::stay(9, 0.834f, Perform::skip_step, 4) == 10);
    t.check("stay: a jump goes all the way", Perform::stay(1, 0.95f, Perform::skip_step, 4) == Perform::skip_step(0.95f - Perform::kStay));
    t.check("stay: REVERSE too", Perform::stay(1, 0.52f, Perform::reverse_step, 99) == 1 && Perform::stay(1, 0.56f, Perform::reverse_step, 99) == 2);
    {   // in the audio: 1/16 (6,000 frames) held at 0.50, the hand drifting to 0.57, still 1/16; at 0.62, 1/32
        auto period = [](const Stereo &s, size_t from, int p) {
            float off = 0;
            for (size_t i = from; i < from + 3000; i++) off = std::fmax(off, std::fabs(s.l[i] - s.l[i + size_t(p)]));
            return off;
        };
        fresh(at);
        Stereo s;
        play(perform, at, 100, hold(kPfSkip, 0.50f), s);
        play(perform, at, 300, hold(kPfSkip, 0.57f), s);
        const float six = period(s, 100 * 64 + 2000, 6000), three = period(s, 100 * 64 + 2000, 3000);
        play(perform, at, 300, hold(kPfSkip, 0.62f), s);
        const float after = period(s, 400 * 64 + 2000, 3000);
        std::printf("SKIP drifting 0.50 to 0.57: off a 1/16 %.5f, a 1/32 %.5f; at 0.62 off a 1/32 %.5f\n", double(six), double(three), double(after));
        t.check("SKIP: a drift past the edge keeps the 1/16", six < 0.001f && three > 0.01f);
        t.check("SKIP: clearly past it, the 1/32", after < 0.001f);
    }

    // REVERSE: backwards from the press.
    {
        fresh(at);
        Stereo s;
        play(perform, at, 300, hold(kPfReverse, 0.5f), s);      // 1/8s
        float off = 0;
        for (int i = 200; i < 11900; i++) off = std::fmax(off, std::fabs(s.l[size_t(i)] - source(kPress - 1 - uint32_t(i), 0)));
        for (int i = 12200; i < 19000; i++) off = std::fmax(off, std::fabs(s.l[size_t(i)] - source(kPress + 12000 - 1 - uint32_t(i - 12000), 0)));
        t.check("REVERSE: each 1/8 backwards", off < 0.0005f);
        t.check("REVERSE: no clicks", largest_step(s.l) < 0.02f);
    }

    // SEEK: always a whole number of 1/16s back.
    {
        fresh(at);
        Stereo s;
        play(perform, at, 2000, hold(kPfSeek, 0.6f), s);        // a jump every 1/16: 6,000 frames
        bool on_grid = true, moves = false;
        int last = -1;
        for (int c = 1; c < 20; c++) {
            const int i = c * 6000 + 3000;
            int found = -1;
            for (int back = 1; back <= 16 && found < 0; back++) {
                float off = 0;
                for (int k = 0; k < 400; k++) off = std::fmax(off, std::fabs(s.l[size_t(i + k)] - source(kPress + uint32_t(i + k) - uint32_t(back) * 6000, 0)));
                if (off < 0.0005f) found = back;
            }
            on_grid = on_grid && found > 0;
            moves = moves || (last > 0 && found != last);
            last = found;
        }
        t.check("SEEK: whole 1/16s back, within 2 s", on_grid);
        t.check("SEEK: somewhere else each time", moves);
        t.check("SEEK: no clicks", largest_step(s.l) < 0.02f);
    }

    // PHASE: the two sides' loops apart.
    {
        fresh(at);
        Stereo s;
        play(perform, at, 2000, hold(kPfPhase, 1.0f), s);
        const int left = 24000, right = int(24000 * 0.94f + 0.5f);
        float off = 0;
        for (int i = 1000; i < 20000; i++) {
            off = std::fmax(off, std::fabs(s.l[size_t(i)] - s.l[size_t(i + left)]));
            off = std::fmax(off, std::fabs(s.r[size_t(i)] - s.r[size_t(i + right)]));
        }
        t.check("PHASE: each side its own length", off < 0.0005f);
    }

    // DROPOUT: more holes the further in; AGE: duller and quieter in the highs, then new again.
    {
        float silent[2];
        for (int k = 0; k < 2; k++) {
            fresh(at);
            Stereo s;
            play(perform, at, 4000, hold(kPfDropout, k ? 1.0f : 0.2f), s);
            int zero = 0;
            for (float x : s.l) zero += x == 0.0f;
            silent[k] = float(zero) / float(s.l.size());
            t.check("DROPOUT: no clicks", largest_step(s.l) < 0.03f);
        }
        std::printf("DROPOUT: silent %.2f of the time at 20, %.2f at 100\n", double(silent[0]), double(silent[1]));
        t.check("DROPOUT: holes, more the further in", silent[0] > 0.1f && silent[0] < 0.45f && silent[1] > 0.8f);
        fresh(at);
        Stereo s;
        play(perform, at, 375, hold(kPfAge, 1.0f), s);
        const float half = perform.wear;
        play(perform, at, 400, hold(kPfAge, 1.0f), s);
        t.check("AGE 100: worn out in a second", half > 0.45f && half < 0.55f && perform.wear == 1.0f);
        Stereo after;
        play(perform, at, 250, none, after);
        bool same = true;
        for (int i = 15000; i < 16000; i++) same = same && after.l[size_t(i)] == source(at - 16000 + uint32_t(i), 0);
        t.check("let go: new again", same);
    }

    // In the engine: two drones, a 100 Hz and a 1 kHz sine, in the left and the right.
    for (int i = 0; i < 48000; i++) {
        data[i] = int16_t(12000 * std::sin(2 * kPi * 100 * i / 48000.0));
        data[48000 + i] = int16_t(12000 * std::sin(2 * kPi * 1000 * i / 48000.0));
    }
    sample.data = data;
    sample.frames = 96000;
    sample.channels = 1;
    engine.init();
    engine.set_sample(&sample);
    for (int k = 0; k < kTracks; k++) {
        TrackShared &sh = engine.track[k];
        sh.values[kMode] = 0;
        sh.values[kPan] = k ? 100 : -100;
        sh.mute = k > 1;
        sh.segment_start = k ? 48000 : 0;
        sh.segment_end = sh.segment_start + 48000;
        sh.segment_serial = sh.segment_serial + 1;
    }
    run_clock(120.0f, 0);
    auto render = [&](int blocks, float *left, float *right) {
        std::vector<float> l, r;
        for (int b = 0; b < blocks; b++) {
            float out[2 * kBlock];
            engine.render(nullptr, out, kBlock);
            for (int i = 0; i < kBlock; i++) { l.push_back(out[2 * i]); r.push_back(out[2 * i + 1]); }
        }
        *left = rms(l.data(), int(l.size()));
        *right = rms(r.data(), int(r.size()));
    };
    float l0, r0, l1, r1;
    engine.global[kPerfDropout] = 100;
    render(400, &l0, &r0);
    render(400, &l0, &r0);
    engine.perform_held = 1u << kPfDropout;
    render(800, &l1, &r1);
    t.check("no track chosen: every track feeds them", l1 < 0.6f * l0 && r1 < 0.6f * r0);
    engine.perform_feed = 1u << 1;
    render(100, &l1, &r1);
    render(800, &l1, &r1);
    std::printf("DROPOUT on track 2 only: left %.3f of itself, right %.3f\n", double(l1 / l0), double(r1 / r0));
    t.check("one chosen: only that one", l1 > 0.99f * l0 && r1 < 0.6f * r0);
    engine.perform_held = 0;
    render(200, &l1, &r1);
    render(400, &l1, &r1);
    t.check("let go: both as they were", std::fabs(l1 / l0 - 1) < 0.01f && std::fabs(r1 / r0 - 1) < 0.01f);

    // FREEZE: both tracks muted, what is in the delay and the reverb goes on; pressure wears it away.
    auto frozen = [&](int pressure, float *late) {
        engine.perform_feed = 0;
        engine.global[kReverbReturn] = 100;
        engine.global[kDelayReturn] = 100;
        for (int k = 0; k < 2; k++) {
            engine.track[k].mute = false;
            engine.track[k].values[kDelaySend] = 100;
            engine.track[k].values[kReverbSend] = 100;
        }
        float a, b;
        render(3000, &a, &b);
        engine.perform_pressure[kPfFreeze] = uint8_t(pressure);
        engine.perform_held = 1u << kPfFreeze;
        render(10, &a, &b);
        engine.track[0].mute = engine.track[1].mute = true;
        render(750, &a, &b);
        const float early = std::sqrt(a * a + b * b);
        render(9000, &a, &b);
        render(750, &a, &b);
        *late = std::sqrt(a * a + b * b) / early;
        engine.perform_held = 0;
        render(20000, &a, &b);
        return std::sqrt(a * a + b * b) / early;
    };
    float held, worn;
    const float gone = frozen(0, &held);
    frozen(127, &worn);
    std::printf("FREEZE: after 12 s %.3f of its level, leaning in %.3f; let go %.4f\n", double(held), double(worn), double(gone));
    t.check("FREEZE: held", held > 0.8f && held < 1.2f);
    t.check("FREEZE: leaning in wears it", worn < 0.5f * held);
    t.check("FREEZE let go: dies away", gone < 0.2f);
    return t.finish();
}
