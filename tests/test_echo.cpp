// The delay (echo.cpp): silent without input; its first echo exactly on time, synced or in ms, and slow tempos'
// long note values halved to fit; clean echoes falling by the feedback; LOSS holding and coarsening later echoes;
// WOBBLE moving their pitch; SKIP leaving holes; SMEAR spreading them; FREEZE keeping the loop (new input shut
// out) and, with LOSS, wearing it away to nothing; stable at its worst under noise. Writes echo-*.wav to listen to.
#include <enaga/testing.hpp>

#include <cmath>
#include <cstdio>
#include <vector>

#include "../echo.hpp"
#include "../params.hpp"

using namespace enaga::testing;
using namespace ceremony;

namespace {

constexpr int kBlock = ENAGA_BLOCK_FRAMES;

// The delay's stereo output for `in` (mono, both sides), `change` called before each block.
template <class Change>
std::vector<float> render(Echo &echo, const std::vector<float> &in, Change change) {
    std::vector<float> out(2 * in.size(), 0.0f);
    float l[kBlock], r[kBlock], ol[kBlock], orr[kBlock];
    for (size_t at = 0; at < in.size(); at += kBlock) {
        const int n = int(in.size() - at < size_t(kBlock) ? in.size() - at : size_t(kBlock));
        change(at);
        for (int i = 0; i < n; i++) { l[i] = r[i] = in[at + i]; ol[i] = orr[i] = 0; }
        echo.process(l, r, ol, orr, n, 1.0f);
        for (int i = 0; i < n; i++) { out[2 * (at + i)] = ol[i]; out[2 * (at + i) + 1] = orr[i]; }
    }
    return out;
}
std::vector<float> render(Echo &echo, const std::vector<float> &in) {
    return render(echo, in, [](size_t) {});
}

std::vector<float> impulse(double seconds) {
    std::vector<float> v(frames(seconds), 0.0f);
    v[0] = 0.5f;
    return v;
}

std::vector<float> sine(double seconds, double hz, double until) {
    std::vector<float> v(frames(seconds), 0.0f);
    for (size_t i = 0; i < frames(until); i++) v[i] = float(0.4 * std::sin(6.283185307 * hz * double(i) / 48000.0));
    return v;
}

size_t first_echo(const std::vector<float> &out) {   // the first frame of the left side above -60 dB
    for (size_t i = 0; 2 * i < out.size(); i++)
        if (std::fabs(out[2 * i]) > 1e-3f) return i;
    return out.size();
}

double rms(const std::vector<float> &out, size_t from, size_t len) {   // left side
    double sum = 0;
    size_t n = 0;
    for (size_t i = from; i < from + len && 2 * i < out.size(); i++, n++) sum += double(out[2 * i]) * out[2 * i];
    return n ? std::sqrt(sum / double(n)) : 0.0;
}

void save(const char *name, const std::vector<float> &out) {
    write_wav(output(name), Buffer(out.begin(), out.end()), 2);
}

Echo::Settings base(float seconds) {
    Echo::Settings s;
    s.seconds = seconds;
    s.feedback = 0.6f;
    s.tone = 1.0f;
    return s;
}

}  // namespace

int main() {
    Checks t;

    {   // Silence in, silence out.
        static Echo echo;
        t.check("init", echo.init());
        echo.set(base(0.25f));
        auto out = render(echo, std::vector<float>(frames(1.0), 0.0f));
        t.below("silent without input", peak(Buffer(out.begin(), out.end())), 1e-12);
    }

    {   // The TIME dial: 1/8D at 120 BPM is 375 ms; the dial's ms; 1/4D at 30 BPM (3 s) halved twice to fit.
        char text[13];
        fmt_delay_time(7, text, sizeof text, nullptr);
        t.check("1/8D on the dial", std::string(text) == "1/8D");
        fmt_delay_time(kDelaySynced + 24, text, sizeof text, nullptr);
        t.check("250 ms on the dial", std::string(text) == "250MS");
        t.near("1/8D at 120 BPM", delay_time_s(7, 120.0f), 0.375, 1e-6);
        t.near("1/4D at 30 BPM fitted", Echo::fit(delay_time_s(9, 30.0f)), 0.75, 1e-6);
        const float times[2] = {0.375f, Echo::fit(delay_time_s(9, 30.0f))};
        for (float s : times) {
            static Echo echo;
            echo.init();
            echo.set(base(s));
            const size_t at = first_echo(render(echo, impulse(1.0)));
            std::printf("first echo at %zu frames (want %.0f)\n", at, s * 48000.0f);
            t.check("first echo on time", at + 1 >= size_t(s * 48000.0f) && at <= size_t(s * 48000.0f) + 1);
        }
    }

    {   // Clean: each echo the feedback x the one before.
        static Echo echo;
        echo.init();
        echo.set(base(0.2f));
        auto out = render(echo, sine(1.2, 300.0, 0.05));   // low: TONE's lowpass (16 kHz at most) leaves it be
        const double e1 = rms(out, frames(0.21), frames(0.03)), e3 = rms(out, frames(0.61), frames(0.03));
        std::printf("clean: echo 3 / echo 1 %.3f (want %.3f)\n", e3 / e1, 0.36);
        t.near("echoes fall by the feedback", e3 / e1, 0.36, 0.04);
        save("echo-clean.wav", out);
    }

    {   // LOSS: the first echo untouched, later ones held (at LOSS 100, 4 kHz: a change every 12 frames).
        static Echo echo;
        echo.init();
        Echo::Settings s = base(0.25f);
        s.loss = 1.0f;
        s.feedback = 0.9f;
        echo.set(s);
        auto out = render(echo, sine(2.0, 220.0, 0.1));
        auto shortest = [&](double from) {   // the fewest frames between two changes over 50 ms
            size_t last = 0, least = 1000;
            for (size_t i = frames(from); i < frames(from + 0.05); i++)
                if (out[2 * i] != out[2 * i - 2]) {
                    if (last && i - last < least) least = i - last;
                    last = i;
                }
            return least;
        };
        const size_t first = shortest(0.27), third = shortest(0.77);
        std::printf("LOSS 100: fewest frames between changes, echo 1 %zu, echo 3 %zu\n", first, third);
        t.check("first echo clean", first == 1);
        t.check("later echoes held at 4 kHz (12 frames a hold)", third >= 12 && third <= 13);
        save("echo-loss.wav", out);
    }

    {   // WOBBLE: a sine's echoes wander in pitch (zero-crossing periods vary), clean ones do not.
        double spread[2];
        for (int k = 0; k < 2; k++) {
            static Echo echo;
            echo.init();
            Echo::Settings s = base(0.3f);
            s.feedback = 0.9f;
            s.wobble = float(k);
            echo.set(s);
            auto out = render(echo, sine(4.0, 500.0, 0.3));
            std::vector<double> periods;
            double last = -1;
            for (size_t i = frames(1.5); i < frames(3.5); i++)
                if (out[2 * i - 2] < 0 && out[2 * i] >= 0) {
                    const double x = double(i - 1) + out[2 * i - 2] / double(out[2 * i - 2] - out[2 * i]);
                    if (last >= 0) periods.push_back(x - last);
                    last = x;
                }
            double mean = 0, var = 0;
            for (double p : periods) mean += p;
            mean /= double(periods.size() ? periods.size() : 1);
            for (double p : periods) var += (p - mean) * (p - mean);
            spread[k] = std::sqrt(var / double(periods.size() ? periods.size() : 1)) / mean;
            if (k) save("echo-wobble.wav", out);
        }
        std::printf("WOBBLE: period spread %.4f clean, %.4f at 100\n", spread[0], spread[1]);
        t.below("clean holds its pitch", spread[0], 0.001);
        t.above("wobble moves it", spread[1], 0.004);
    }

    {   // SKIP: a steady input's echoes (no feedback) full of holes at 100, none at 0.
        double holes[2];
        for (int k = 0; k < 2; k++) {
            static Echo echo;
            echo.init();
            Echo::Settings s = base(0.1f);
            s.feedback = 0.0f;
            s.skip = float(k);
            echo.set(s);
            auto out = render(echo, sine(8.0, 300.0, 8.0));
            size_t silent = 0, n = 0;
            for (size_t at = frames(0.2); at + frames(0.005) < frames(8.0); at += frames(0.005), n++)
                silent += rms(out, at, frames(0.005)) < 0.01;
            holes[k] = double(silent) / double(n);
            if (k) save("echo-skip.wav", out);
        }
        std::printf("SKIP: silent share %.3f at 0, %.3f at 100\n", holes[0], holes[1]);
        t.below("no holes at 0", holes[0], 0.001);
        t.near("holes at 100 (drops are 3 in 10 chunks)", holes[1], 0.3, 0.12);
    }

    {   // SMEAR: the first repeated echo of an impulse spread over more frames.
        size_t spread[2];
        for (int k = 0; k < 2; k++) {
            static Echo echo;
            echo.init();
            Echo::Settings s = base(0.2f);
            s.smear = float(k);
            echo.set(s);
            auto out = render(echo, impulse(0.6));
            size_t n = 0;   // frames of echo 2 above -50 dB
            for (size_t i = frames(0.39); i < frames(0.45); i++) n += std::fabs(out[2 * i]) > 0.00316f;
            spread[k] = n;
        }
        std::printf("SMEAR: echo 2 over %zu frames clean, %zu at 100\n", spread[0], spread[1]);
        t.check("smear spreads the echoes", spread[1] > 10 * (spread[0] ? spread[0] : 1));
    }

    {   // FREEZE: the loop held, new input shut out. Clean, it rings on; still worn, it goes: LOSS darkening a
        // 2 kHz tone away pass by pass, SKIP's holes recorded back into it until little is left.
        double kept[3], intruder = 0;
        const char *names[3] = {"echo-freeze.wav", "echo-freeze-loss.wav", "echo-freeze-skip.wav"};
        for (int k = 0; k < 3; k++) {
            static Echo echo;
            echo.init();
            Echo::Settings s = base(0.5f);
            s.feedback = 0.9f;
            s.loss = k == 1 ? 1.0f : 0.0f;
            s.skip = k == 2 ? 0.6f : 0.0f;
            echo.set(s);
            std::vector<float> in = sine(20.0, k == 1 ? 2000.0 : 220.0, 0.5);
            for (size_t i = frames(2.0); i < frames(2.5); i++)   // after freezing: a loud tone that must not get in
                in[i] = float(0.5 * std::sin(6.283185307 * 1500.0 * double(i) / 48000.0));
            auto out = render(echo, in, [&](size_t at) {
                if (at >= frames(1.0) && !s.freeze) { s.freeze = true; echo.set(s); }
            });
            kept[k] = rms(out, frames(19.0), frames(1.0)) / rms(out, frames(1.0), frames(0.5));   // since freezing
            if (!k) intruder = rms(out, frames(2.5), frames(0.5)) / rms(out, frames(1.5), frames(0.5));
            save(names[k], out);
        }
        std::printf("FREEZE: after 18 s, %.3f of the level clean, %.5f with LOSS 100 (2 kHz), %.3f with SKIP 60; "
                    "level with intruder %.3f\n", kept[0], kept[1], kept[2], intruder);
        t.above("frozen clean rings on", kept[0], 0.95);
        t.below("frozen with LOSS darkens away", kept[1], 0.01);
        t.below("frozen with SKIP falls apart", kept[2], 0.2);
        t.near("new input shut out", intruder, 1.0, 0.05);
    }

    {   // The worst: longest, most feedback, all the wear, ping-pong, 20 s of loud noise, time swept.
        static Echo echo;
        echo.init();
        Echo::Settings s = base(Echo::kMaxDelay / 48000.0f);
        s.feedback = 0.95f;
        s.loss = s.wobble = s.skip = s.smear = 1.0f;
        s.ping_pong = true;
        echo.set(s);
        std::vector<float> noise(frames(20.0));
        uint32_t x = 1;
        for (float &v : noise) { x = x * 1664525u + 1013904223u; v = float(int32_t(x)) * 0.45e-9f; }
        auto out = render(echo, noise, [&](size_t at) {
            s.seconds = 0.01f + 1.2f * float(at) / float(frames(20.0));
            echo.set(s);
        });
        bool finite = true;
        for (float v : out) finite = finite && std::isfinite(v);
        t.check("no NaN or infinity", finite);
        t.below("bounded", peak(Buffer(out.begin(), out.end())), 2.0);
        save("echo-worst.wav", out);
    }
    return t.finish();
}
