// The COLOUR screen's inserts (insert.cpp, and TWIN in engine.cpp): CHIME rings at its note for its time, however long
// and loud the track; DUST ticks as often as it says and falls quiet with the track; TONE drones at its pitch through
// silences and catches new windows without a click; TWIN is the segment again, a little faster. HALO smears a cut for
// its BLUR and starts from silence; VOWEL sings at its formants. BOUNCE brings a hit back closer and quieter each
// time, ends, and lets a hit in the middle of its train pass dry.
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

float level_at(const std::vector<float> &x, double hz, size_t from, size_t n) {   // a sine's amplitude at hz
    double c = 0, s = 0;
    for (size_t i = 0; i < n; i++) {
        const double w = 0.5 - 0.5 * std::cos(2 * kPi * double(i) / double(n)), a = 2 * kPi * hz * double(i) / 48000.0;
        c += w * x[from + i] * std::cos(a);
        s += w * x[from + i] * std::sin(a);
    }
    return float(4 * std::sqrt(c * c + s * s) / double(n));
}

float peak(const std::vector<float> &x, size_t from, size_t to) {
    float most = 0;
    for (size_t i = from; i < to && i < x.size(); i++) most = std::fmax(most, std::fabs(x[i]));
    return most;
}

template <class In> std::vector<float> run(Insert &ins, int type, float a, float b, float mix, int blocks, In in) {
    std::vector<float> out;
    for (int k = 0; k < blocks; k++) {
        float l[kBlock], r[kBlock];
        for (int i = 0; i < kBlock; i++) l[i] = r[i] = in(k * kBlock + i);
        ins.before(type, a, b, mix, l, r, kBlock);
        ins.after(type, a, b, mix, l, r, kBlock);
        out.insert(out.end(), l, l + kBlock);
    }
    return out;
}

int16_t data[96000];
Sample sample;
Engine engine;
uint32_t noise_seed = 1;
float noise() { noise_seed = noise_seed * 1664525u + 1013904223u; return float(int32_t(noise_seed)) / 2147483648.0f; }

}  // namespace

int main() {
    Checks t;
    static Insert ins;
    t.check("init", ins.init(7));

    // CHIME.
    for (float note : {0.0f, 0.52f, 1.0f}) {
        ins.reset();
        const float hz = chime_hz(note);
        const auto y = run(ins, kInsertChime, note, 0.5f, 1.0f, 1500, [](int i) { return i == 100 ? 0.8f : 0.0f; });
        const float on = level_at(y, hz, 4800, 9600), off = level_at(y, hz * 1.03, 4800, 9600);
        std::printf("CHIME %.1f Hz: %.4f at the note, %.4f half a semitone up, peak %.3f\n", double(hz), double(on), double(off), double(peak(y, 0, y.size())));
        t.check("CHIME: rings at its note", on > 0.003f && (hz < 200 || off < 0.35f * on));
        const float early = level_at(y, hz, 2400, 4800), late = level_at(y, hz, 2400 + 19200, 4800);   // 0.4 s: -30 dB of 0.8 s
        t.check("CHIME: for its time", late < 0.05f * early && late > 0.015f * early);
    }
    {
        ins.reset();
        noise_seed = 1;
        const auto y = run(ins, kInsertChime, 0.5f, 1.0f, 1.0f, 8000, [](int) { return 0.9f * noise(); });
        t.check("CHIME under loud noise for 10 s: in bounds", peak(y, 0, y.size()) < 1.0f);
        ins.reset();
        const float hz = chime_hz(0.5f);
        const auto z = run(ins, kInsertChime, 0.5f, 1.0f, 1.0f, 8000, [hz](int i) { return float(0.9 * std::sin(2 * kPi * double(hz) * i / 48000.0)); });
        t.check("CHIME on its own note for 10 s: in bounds", peak(z, 0, z.size()) < 1.0f);
        const auto dry = run(ins, kInsertChime, 0.5f, 1.0f, 0.0f, 10, [](int i) { return float(i % 64) * 0.01f; });
        bool same = true;
        for (int i = 0; i < 640; i++) same = same && dry[size_t(i)] == float(i % 64) * 0.01f;
        t.check("MIX 0: the track alone", same);
    }

    // DUST: ticks counted on a steady level too low to be taken for one, then silence.
    for (float density : {0.4f, 0.7f}) {
        ins.reset();
        const auto y = run(ins, kInsertDust, density, 1.0f, 1.0f, 7500, [](int) { return 0.1f; });
        int ticks = 0;
        for (size_t i = 1; i < y.size(); i++) ticks += std::fabs(y[i] - 0.1f) > 0.014f && std::fabs(y[i - 1] - 0.1f) <= 0.014f;
        std::printf("DUST: %d ticks in 10 s at %.1f a second\n", ticks, double(dust_rate(density)));
        // (one all in the right, or on another's tail, isn't counted)
        t.check("DUST: as often as it says", float(ticks) > 5.0f * dust_rate(density) && float(ticks) < 11.0f * dust_rate(density));
        const auto q = run(ins, kInsertDust, density, 1.0f, 1.0f, 750, [](int) { return 0.0f; });
        t.check("DUST: gone with the track", peak(q, 24000, 48000) < 0.0005f);
    }

    // TONE: from half a second of sweep, then silence.
    for (float pitch : {0.0f, 0.5f, 1.0f}) {
        ins.reset();
        const auto y = run(ins, kInsertTone, pitch, 1.0f, 1.0f, 3000, [](int i) { return i < 24000 ? float(0.5 * std::sin(2 * kPi * (200.0 + i * 0.01) * i / 48000.0)) : 0.0f; });
        const size_t period = size_t(48000.0f / tone_hz(pitch) + 0.5f);
        float off = 0;
        for (size_t i = 60000; i < 120000; i++) off = std::fmax(off, std::fabs(y[i] - y[i + period]));
        std::printf("TONE %.1f Hz: peak %.3f long after the track stopped, repeats to %.5f\n", double(tone_hz(pitch)), double(peak(y, 60000, 120000)), double(off));
        t.check("TONE: a drone at its pitch, through the silence", off < 0.0005f && peak(y, 60000, 120000) > 0.1f);
    }
    {
        ins.reset();
        float most = 0;
        const auto y = run(ins, kInsertTone, 0.6f, 0.0f, 1.0f, 6000, [](int i) { return float(0.4 * std::sin(2 * kPi * (100.0 + i * 0.001) * i / 48000.0)); });
        for (size_t i = 1; i < y.size(); i++) most = std::fmax(most, std::fabs(y[i] - y[i - 1]));
        std::printf("TONE: windows caught every 0.12 s from a sweep: largest step %.4f\n", double(most));
        t.check("TONE: new windows, no clicks", most < 0.08f);
        // STAY: the same window, until the track is told it plays something else.
        ins.reset();
        auto low = [](int i) { return float(0.5 * std::sin(2 * kPi * 220.0 * i / 48000.0)); };
        auto high = [](int i) { return float(0.5 * std::sin(2 * kPi * 2200.0 * i / 48000.0)); };
        run(ins, kInsertTone, 1.0f, 1.0f, 1.0f, 1000, low);
        auto kept = run(ins, kInsertTone, 1.0f, 1.0f, 1.0f, 1000, high);
        const float before = level_at(kept, 220, 40000, 12000);
        ins.recatch();
        kept = run(ins, kInsertTone, 1.0f, 1.0f, 1.0f, 1000, high);
        t.check("TONE STAY: kept, then caught anew", before > 0.1f && level_at(kept, 220, 40000, 12000) < 0.02f * before);
    }

    // HALO: a click, smeared over its BLUR (to -60 dB); then a loud drone at the longest, bounded and about as loud.
    auto rms = [](const std::vector<float> &x, size_t from, size_t n) {
        double e = 0;
        for (size_t i = from; i < from + n; i++) e += double(x[i]) * x[i];
        return float(std::sqrt(e / double(n)));
    };
    for (float blur : {0.0f, 0.5f, 1.0f}) {
        ins.reset();
        const float s = halo_blur_s(blur);
        const auto y = run(ins, kInsertHalo, blur, 0.0f, 1.0f, int(s * 750.0f) + 400, [](int i) { return i == 100 ? 0.9f : 0.0f; });
        // windows a tenth of the time long, from a tenth in, a third in (-20 dB from there: 60 dB over the whole time)
        // and at the end (-40 dB from the third)
        const size_t w = size_t(s * 4800.0f);
        const float early = rms(y, w, w), mid = rms(y, size_t(s * 16000.0f), w), after = rms(y, size_t(s * 48000.0f), w);
        const double fall = 20 * std::log10(double(after / mid));
        std::printf("HALO %.1f s: %.5f early, %.5f at a third (%.1f dB), %.6f at the end (%.1f dB from the third)\n", double(s), double(early),
                    double(mid), 20 * std::log10(double(mid / early)), double(after), fall);
        t.check("HALO: smears the click over its blur", mid > 0.02f * early && fall < -20.0 && fall > -55.0);
    }
    {
        ins.reset();
        // A drone sliding slowly through its resonances (one loop rings at some pitches): bounded.
        const auto y = run(ins, kInsertHalo, 1.0f, 0.0f, 1.0f, 15000, [](int i) { return float(0.9 * std::sin(2 * kPi * (100.0 + i * 0.0005) * i / 48000.0)); });
        std::printf("HALO 9.6 s on a 0.9 sliding drone: peak %.3f\n", double(peak(y, 0, y.size())));
        t.check("HALO on a drone: bounded", peak(y, 0, y.size()) <= 1.0f);
        for (float blur : {0.0f, 1.0f}) {   // and noise comes out about as loud
            ins.reset();
            noise_seed = 9;
            const auto z = run(ins, kInsertHalo, blur, 0.5f, 1.0f, 6000, [](int) { return 0.3f * noise(); });
            const float in = float(0.3 / std::sqrt(3.0)), out = rms(z, 48000 * 6, 48000);
            std::printf("HALO %.1f s on noise: %.3f rms against %.3f\n", double(halo_blur_s(blur)), double(out), double(in));
            t.check("HALO: about as loud", out > 0.5f * in && out < 2.0f * in);
        }
        // TONE's rings are HALO's lines: after TONE, HALO starts from silence, and from_top's reset silences it.
        ins.reset();
        noise_seed = 3;
        run(ins, kInsertTone, 0.5f, 1.0f, 1.0f, 1500, [](int) { return 0.9f * noise(); });
        const auto q = run(ins, kInsertHalo, 1.0f, 0.0f, 1.0f, 750, [](int) { return 0.0f; });
        t.check("HALO after TONE: silent", peak(q, 0, q.size()) == 0.0f);
        run(ins, kInsertHalo, 1.0f, 0.0f, 1.0f, 750, [](int) { return 0.9f * noise(); });
        ins.reset();
        const auto z = run(ins, kInsertHalo, 1.0f, 0.0f, 1.0f, 750, [](int) { return 0.0f; });
        t.check("HALO after reset: its tail gone", peak(z, 0, z.size()) == 0.0f);
        const auto dry = run(ins, kInsertHalo, 0.5f, 0.5f, 0.0f, 10, [](int i) { return float(i % 64) * 0.01f; });
        bool same = true;
        for (int i = 0; i < 640; i++) same = same && dry[size_t(i)] == float(i % 64) * 0.01f;
        t.check("HALO MIX 0: the track alone", same);
    }

    // VOWEL: noise through it, louder at the formants than between them; A moves them; loud noise stays in bounds.
    for (float v : {0.0f, 0.5f, 1.0f}) {
        ins.reset();
        noise_seed = 5;
        const auto y = run(ins, kInsertVowel, v, 0.3f, 1.0f, 1500, [](int) { return 0.5f * noise(); });
        float hz[3];
        vowel_formants(v, hz);
        const float scale = vowel_scale(0.3f), f1 = hz[0] * scale, f2 = hz[1] * scale;
        float at1 = 0, at2 = 0, low = 0, gap = 0;
        for (int k = 0; k < 12; k++) {   // averaged over windows: noise is noisy
            const size_t from = 4800 + size_t(k) * 4800;
            at1 += level_at(y, f1, from, 4800);
            at2 += level_at(y, f2, from, 4800);
            low += level_at(y, f1 * 0.5, from, 4800);
            gap += level_at(y, std::sqrt(f1 * f2), from, 4800) * (f2 > 1.6f * f1);
        }
        std::printf("VOWEL %.1f: F1 %.0f Hz %.4f, F2 %.0f Hz %.4f, an octave under F1 %.4f, between %.4f, peak %.3f\n", double(v), double(f1), double(at1),
                    double(f2), double(at2), double(low), double(gap), double(peak(y, 0, y.size())));
        t.check("VOWEL: sings at its formants", at1 > 3.0f * low && at2 > 2.0f * low && (gap == 0.0f || at1 > 1.5f * gap));
        t.check("VOWEL: in bounds", peak(y, 0, y.size()) < 1.0f);
    }
    {
        ins.reset();
        const auto dry = run(ins, kInsertVowel, 0.5f, 0.5f, 0.0f, 10, [](int i) { return float(i % 64) * 0.01f; });
        bool same = true;
        for (int i = 0; i < 640; i++) same = same && dry[size_t(i)] == float(i % 64) * 0.01f;
        t.check("VOWEL MIX 0: the track alone", same);
    }

    // TWIN in the engine: a 1 kHz drone, apart: the first on the left as it was, the twin on the right, 1.5 % up.
    for (int i = 0; i < 96000; i++) data[i] = int16_t(12000 * std::sin(2 * kPi * 1000 * i / 48000.0));
    sample.data = data;
    sample.frames = 96000;
    sample.channels = 1;
    engine.init();
    engine.set_sample(&sample);
    for (int k = 0; k < kTracks; k++) {
        TrackShared &sh = engine.track[k];
        sh.mute = k != 0;
        sh.segment_end = 96000;
        sh.segment_serial = sh.segment_serial + 1;
    }
    TrackShared &sh = engine.track[0];
    sh.values[kMode] = 0;
    auto render = [&](int blocks, std::vector<float> &l, std::vector<float> &r) {
        l.clear();
        r.clear();
        for (int b = 0; b < blocks; b++) {
            float out[2 * kBlock];
            engine.render(nullptr, out, kBlock);
            for (int i = 0; i < kBlock; i++) { l.push_back(out[2 * i]); r.push_back(out[2 * i + 1]); }
        }
    };
    std::vector<float> l, r;
    run_clock(120.0f, 0);
    render(750, l, r);
    const float plain = level_at(r, 1000, 24000, 24000);
    sh.values[kInsert] = kInsertTwin;
    sh.values[kInsertB] = 100;
    sh.values[kInsertMix] = 100;
    render(750, l, r);
    std::printf("TWIN apart: left %.3f at 1000 Hz; right %.3f at 1015, %.3f at 1000 (alone %.3f)\n", double(level_at(l, 1000, 24000, 24000)),
                double(level_at(r, 1015, 24000, 24000)), double(level_at(r, 1000, 24000, 24000)), double(plain));
    t.check("TWIN: the first left, the twin right and faster", level_at(l, 1000, 24000, 24000) > 0.6f * plain && level_at(l, 1015, 24000, 24000) < 0.01f &&
                                                                  level_at(r, 1015, 24000, 24000) > 0.8f * plain && level_at(r, 1000, 24000, 24000) < 0.01f);
    // As a sequence: the twin ends too.
    static PerlinGrid on;
    on.generate(1, 0.1f);
    sh.grid = &on;
    sh.values[kThreshold] = 0;
    sh.values[kMode] = 1;
    sh.values[kDivision] = 2;
    sh.segment_end = 4800;
    sh.segment_serial = sh.segment_serial + 1;
    run_clock(120.0f, 0);
    render(375, l, r);
    std::printf("TWIN on a sequence: right %.4f in the hit; after it left %.4f, right %.4f\n", double(peak(r, 1000, 4000)), double(peak(l, 8000, 23000)), double(peak(r, 8000, 23000)));
    t.check("TWIN on a sequence: both hit and both end", peak(r, 1000, 4000) > 0.05f && peak(l, 8000, 23000) < 0.001f && peak(r, 8000, 23000) < 0.001f);
    {   // BOUNCE: a 10 ms burst struck at frame 0 (and, with `again`, at `again` too)
        auto bounce = [&](float mix, int again, int blocks) {
            static Insert b;   // one for every run (an Insert keeps its rings for good); init clears it
            b.init(3);
            std::vector<float> out;
            for (int k = 0; k < blocks; k++) {
                float l[kBlock], r[kBlock];
                for (int i = 0; i < kBlock; i++) {
                    const int at = k * kBlock + i, from = at >= again ? at - again : at;
                    l[i] = r[i] = from < 480 ? 0.5f * float(std::sin(2 * kPi * 1000.0 * from / 48000.0)) : 0.0f;
                }
                if (k == 0 || (again > 0 && k * kBlock == again)) b.strike();
                b.before(kInsertBounce, 0.5f, 0.5f, mix, l, r, kBlock);
                b.after(kInsertBounce, 0.5f, 0.5f, mix, l, r, kBlock);
                out.insert(out.end(), l, l + kBlock);
            }
            return out;
        };
        const double gap = bounce_gap_s(0.5f) * 48000.0, ratio = bounce_ratio(0.5f);
        const auto y = bounce(1.0f, 0, 800);
        bool landed = true;
        double at = 0, g = gap, expect = kBounceLoss;
        std::printf("BOUNCE, GAP %.0f ms, ratio %.2f:", gap / 48.0, ratio);
        for (int k = 0; k < 6; k++, g *= ratio, expect *= kBounceLoss) {
            at += g;
            const float p = peak(y, size_t(at) - 8, size_t(at) + 480), before = peak(y, size_t(at) - 400, size_t(at) - 80);
            std::printf(" %.3f", double(p));
            landed = landed && std::fabs(p - 0.5 * expect) < 0.06 && before < 0.01f;
        }
        const double total = gap / (1.0 - ratio);
        std::printf("; after %.0f ms %.4f\n", total / 48.0, double(peak(y, size_t(total) + 2000, y.size())));
        t.check("BOUNCE: each bounce where GAP and GRAVITY put it, each quieter, and nothing between", landed);
        t.check("BOUNCE: the train ends", peak(y, size_t(total) + 2000, y.size()) < 1e-6f);
        const auto dry = bounce(0.0f, 0, 400);
        t.check("BOUNCE: MIX 0 leaves the track as it was", peak(dry, 600, dry.size()) < 1e-6f);
        // A second burst struck 0.2 s in, the train going: it passes, nothing comes back of it. The first train's
        // bounces are all there is: the same as without it, but for the burst itself.
        const int again = 150 * kBlock;
        const auto both = bounce(1.0f, again, 800);
        float most = 0;
        for (size_t i = 0; i < y.size(); i++)
            if (i < size_t(again) || i >= size_t(again) + 480) most = std::fmax(most, std::fabs(both[i] - y[i]));
        t.check("BOUNCE: a hit while it bounces passes dry", most < 1e-6f);
        const int late = 700 * kBlock;   // after the train: a new one
        const auto next = bounce(1.0f, late, 1000);
        t.check("BOUNCE: a hit after the train starts another",
                peak(next, size_t(late + gap) - 8, size_t(late + gap) + 480) > 0.3f);
    }
    return t.finish();
}
