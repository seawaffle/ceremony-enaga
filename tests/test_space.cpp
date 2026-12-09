// The reverb (space.cpp): silent without input; DECAY in seconds whatever RATE; lower RATE, later first echoes;
// ERODE ends a tail that would otherwise ring; HOLD steps the output; stable at its longest, brightest, fastest
// under noise; a SIZE sweep glides without blowing up. Writes space-*.wav to listen to.
#include <enaga/testing.hpp>

#include <cmath>
#include <cstdio>
#include <vector>

#include "../space.hpp"

using namespace enaga::testing;
using namespace ceremony;

namespace {

constexpr int kBlock = ENAGA_BLOCK_FRAMES;

// The reverb's stereo output for `in` (mono, both sides), the settings changed by `change` before each block.
template <class Change>
std::vector<float> render(Space &space, const std::vector<float> &in, Change change) {
    std::vector<float> out(2 * in.size(), 0.0f);
    float l[kBlock], r[kBlock], ol[kBlock], orr[kBlock];
    for (size_t at = 0; at < in.size(); at += kBlock) {
        const int n = int(in.size() - at < size_t(kBlock) ? in.size() - at : size_t(kBlock));
        change(at);
        for (int i = 0; i < n; i++) { l[i] = r[i] = in[at + i]; ol[i] = orr[i] = 0; }
        space.process(l, r, ol, orr, n, 1.0f);
        for (int i = 0; i < n; i++) { out[2 * (at + i)] = ol[i]; out[2 * (at + i) + 1] = orr[i]; }
    }
    return out;
}
std::vector<float> render(Space &space, const std::vector<float> &in) {
    return render(space, in, [](size_t) {});
}

// A 5 ms burst of noise, then silence: `seconds` in all.
std::vector<float> burst(double seconds) {
    std::vector<float> v(frames(seconds), 0.0f);
    uint32_t x = 12345;
    for (size_t i = 0; i < frames(0.005); i++) { x = x * 1664525u + 1013904223u; v[i] = float(int32_t(x)) * 0.4e-9f; }
    return v;
}

// RMS in dB of the left channel over [from, from + len) seconds.
double level_db(const std::vector<float> &out, double from, double len) {
    double sum = 0;
    size_t a = frames(from), b = a + frames(len), n = 0;
    for (size_t i = a; i < b && 2 * i < out.size(); i++, n++) sum += double(out[2 * i]) * out[2 * i];
    return n && sum > 0 ? 10.0 * std::log10(sum / double(n)) : -200.0;
}

// Seconds for the tail to fall 30 dB from its loudest 0.1 s (an RT60 estimate: double it). From the loudest, not
// a fixed time: at low rates the space takes a few tenths of a second to build.
double fall_30db(const std::vector<float> &out) {
    double loudest = -300, at = 0;
    for (double t = 0.0; t < 1.0; t += 0.02) {
        const double db = level_db(out, t, 0.1);
        if (db > loudest) { loudest = db; at = t; }
    }
    for (double t = at; t < 30.0; t += 0.02)
        if (level_db(out, t, 0.1) < loudest - 30.0) return t - at;
    return 99.0;
}

size_t first_echo(const std::vector<float> &out) {   // the first frame above -60 dB
    for (size_t i = 0; 2 * i < out.size(); i++)
        if (std::fabs(out[2 * i]) > 1e-3f) return i;
    return out.size();
}

void save(const char *name, const std::vector<float> &out) {
    write_wav(output(name), Buffer(out.begin(), out.end()), 2);
}

Space::Settings base() {
    Space::Settings s;
    s.size = 0.5f;
    s.decay_s = 2.0f;
    s.tone = 0.6f;
    s.rate = 24000.0f;
    return s;
}

}  // namespace

int main() {
    Checks t;

    {   // Silence in, silence out.
        static Space space;
        t.check("init", space.init());
        space.set(base());
        auto out = render(space, std::vector<float>(frames(1.0), 0.0f));
        t.below("silent without input", peak(Buffer(out.begin(), out.end())), 1e-12);
    }

    // DECAY holds in seconds at every RATE.
    for (float rate : {24000.0f, 12000.0f, 6000.0f}) {
        for (float decay : {1.0f, 4.0f}) {
            static Space space;
            space.init();
            Space::Settings s = base();
            s.rate = rate;
            s.decay_s = decay;
            space.set(s);
            auto out = render(space, burst(decay * 2.5));
            const double rt60 = 2.0 * fall_30db(out);
            std::printf("rate %5.0f decay %.1f s: RT60 ~%.2f s\n", rate, decay, rt60);
            t.near("decay in seconds at any rate", rt60 / decay, 1.0, 0.35);
            if (rate == 12000.0f && decay == 4.0f) save("space-12k-4s.wav", out);
        }
    }

    {   // Lower RATE: the same lines in longer steps, so the first echoes come later.
        size_t at[2];
        const float rates[2] = {24000.0f, 6000.0f};
        for (int k = 0; k < 2; k++) {
            static Space space;
            space.init();
            Space::Settings s = base();
            s.rate = rates[k];
            space.set(s);
            at[k] = first_echo(render(space, burst(0.5)));
        }
        std::printf("first echo: %zu frames at 24 kHz, %zu at 6 kHz\n", at[0], at[1]);
        t.check("lower rate, later echoes (a larger space)", at[1] > 3 * at[0]);
    }

    {   // ERODE ends a tail that would ring on.
        double late[2], early = 0;
        for (int k = 0; k < 2; k++) {
            static Space space;
            space.init();
            Space::Settings s = base();
            s.decay_s = 12.0f;
            s.erode = k ? 0.85f : 0.0f;
            space.set(s);
            auto out = render(space, burst(4.0));
            late[k] = level_db(out, 3.0, 1.0);
            if (!k) early = level_db(out, 0.3, 0.2);
            if (k) save("space-erode.wav", out);
        }
        std::printf("12 s decay, 3-4 s in: %.1f dB clean (%.1f early), %.1f dB eroded\n", late[0], early, late[1]);
        t.above("clean: still ringing, about 15 dB down", late[0] - early, -25.0);
        t.below("eroded: ended", late[1], -150.0);
    }

    {   // HOLD: at 4 kHz, held output changes once a step (12 frames), interpolated output every frame.
        double runs[2];
        for (int k = 0; k < 2; k++) {
            static Space space;
            space.init();
            Space::Settings s = base();
            s.rate = 4000.0f;
            s.hold = float(k);
            space.set(s);
            auto out = render(space, burst(1.0));
            size_t changes = 0, n = 0;
            for (size_t i = frames(0.4); i < frames(0.8); i++, n++) changes += out[2 * i] != out[2 * i - 2];
            runs[k] = double(n) / double(changes ? changes : 1);
            if (k) save("space-hold-4k.wav", out);
        }
        std::printf("frames between changes at 4 kHz: %.1f interpolated, %.1f held\n", runs[0], runs[1]);
        t.below("interpolated changes every frame", runs[0], 1.1);
        t.near("held changes once a step", runs[1], 12.0, 1.0);
    }

    {   // The longest, brightest and fastest under 20 s of loud noise: bounded, never NaN.
        static Space space;
        space.init();
        Space::Settings s;
        s.size = 1.0f;
        s.decay_s = 12.0f;
        s.tone = 1.0f;
        s.rate = 24000.0f;
        space.set(s);
        std::vector<float> noise(frames(20.0));
        uint32_t x = 1;
        for (float &v : noise) { x = x * 1664525u + 1013904223u; v = float(int32_t(x)) * 0.45e-9f; }
        auto out = render(space, noise);
        bool finite = true;
        for (float v : out) finite = finite && std::isfinite(v);
        t.check("no NaN or infinity", finite);
        std::printf("peak under noise, longest settings: %.2f\n", peak(Buffer(out.begin(), out.end())));
        t.below("bounded", peak(Buffer(out.begin(), out.end())), 4.0);
    }

    {   // SIZE swept up and back while it rings, RATE swept down: a glide, no blow-up.
        static Space space;
        space.init();
        Space::Settings s = base();
        s.decay_s = 6.0f;
        space.set(s);
        auto out = render(space, burst(6.0), [&](size_t at) {
            const float u = float(at) / float(frames(6.0));
            s.size = 0.2f + 0.8f * (u < 0.5f ? 2.0f * u : 2.0f - 2.0f * u);
            s.rate = 24000.0f - 16000.0f * u;
            space.set(s);
        });
        bool finite = true;
        for (float v : out) finite = finite && std::isfinite(v);
        t.check("sweeps stay finite", finite);
        t.below("sweeps stay bounded", peak(Buffer(out.begin(), out.end())), 2.0);
        save("space-sweep.wav", out);
    }
    return t.finish();
}
