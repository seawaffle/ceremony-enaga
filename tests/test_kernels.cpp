// The fused and restructured kernels against the loops they replaced, bit for bit (tests run where the device's
// float arithmetic is plain IEEE single, as it is here: no fused multiply-add on the C674x): the sample players'
// wrap-free runs against the frame loop with its wrap selects; cer_drive_stereo against cer_clamp, cer_overdrive
// and cer_tilt on each side; cer_biquad2_stereo against Enaga's enaga_biquad_cascade on each side; TONE's cer_peak2 and
// cer_tone_mix, and cer_settings, against the C++ loops in Insert::tone and Engine::settings_for they replaced.
#include <enaga/testing.hpp>

#include <cstdint>
#include <cstdio>
#include <cmath>
#include <cstring>

#include <enaga/dsp.h>
#include <enaga/dsp/math.h>

#include "../loops.h"

using namespace enaga::testing;

namespace {

#define SCALE (1.0f / 32768.0f)

// The players as they were (loops.ti.c before the wrap-free runs).
void ref_play_stereo(const int16_t *base, uint32_t len, float *index, float rate, float *l, float *r, int n) {
    const float flen = (float)len;
    const int last = (int)len - 1;
    float x = *index;
    for (int i = 0; i < n; i++) {
        int i0 = (int)x;
        float frac = x - (float)i0;
        i0 = i0 > last ? last : i0;
        int i1 = i0 + 1 > last ? 0 : i0 + 1;
        float a_l = base[2 * i0], a_r = base[2 * i0 + 1];
        float b_l = base[2 * i1], b_r = base[2 * i1 + 1];
        l[i] = (a_l + (b_l - a_l) * frac) * SCALE;
        r[i] = (a_r + (b_r - a_r) * frac) * SCALE;
        x += rate;
        x = x >= flen ? x - flen : x;
        x = x < 0.0f ? x + flen : x;
    }
    *index = x;
}

void ref_play_mono(const int16_t *base, uint32_t len, float *index, float rate, float *l, float *r, int n) {
    const float flen = (float)len;
    const int last = (int)len - 1;
    float x = *index;
    for (int i = 0; i < n; i++) {
        int i0 = (int)x;
        float frac = x - (float)i0;
        i0 = i0 > last ? last : i0;
        int i1 = i0 + 1 > last ? 0 : i0 + 1;
        float a = base[i0], b = base[i1];
        float y = (a + (b - a) * frac) * SCALE;
        l[i] = y;
        r[i] = y;
        x += rate;
        x = x >= flen ? x - flen : x;
        x = x < 0.0f ? x + flen : x;
    }
    *index = x;
}

// The overdrive's three loops as they were.
void ref_clamp(float * b, int n) {
    for (int i = 0; i < n; i++) b[i] = enaga_clamp(b[i], -1.0f, 1.0f);
}

void ref_overdrive(float * b, int n, float a, float d, float makeup) {
    const float offset = 0.15f * a, cubic = a * (1.0f / 3.0f);
    for (int i = 0; i < n; i++) {
        float x1 = b[i] * d + offset;
        float x2 = x1 - cubic * x1 * x1 * x1;            /* x1 + a ((x1 - x1^3 / 3) - x1) */
        float u = x2 * (x2 > 0.0f ? 0.75f : 1.25f);
        u = enaga_clamp(u, -3.0f, 3.0f);
        float u2 = u * u;
        b[i] = u * (27.0f + u2) * enaga_reciprocal(27.0f + 9.0f * u2) * makeup;   /* tanh, Pade 3/2 */
    }
}

void ref_tilt(float * b, int n, float c, float lo, float hi, float *lp_state) {
    float lp = *lp_state;
    const float c1 = 1.0f - c;
    for (int i = 0; i < n; i++) {
        float y = b[i];
        lp = c * lp + c1 * y;
        b[i] = lp * lo + (y - lp) * hi;
    }
    *lp_state = lp;
}


uint32_t g_seed = 12345;
float rnd() {   // -1..1
    g_seed = g_seed * 1664525u + 1013904223u;
    return float(int32_t(g_seed)) * (1.0f / 2147483648.0f);
}

// The RMS gain of a 400 Hz low-pass cascade (as the engine designs it) for a sine at hz, through the new kernel.
float gain_at(float hz) {
    enaga_biquad_coefficients k1, k2;
    enaga_biquad_design(&k1, ENAGA_BIQUAD_LOW_PASS, 400.0f, 0.54f, 0.0f, 48000.0f);
    enaga_biquad_design(&k2, ENAGA_BIQUAD_LOW_PASS, 400.0f, 1.31f, 0.0f, 48000.0f);
    const float a1[5] = {k1.b0, k1.b1, k1.b2, k1.a1, k1.a2}, a2[5] = {k2.b0, k2.b1, k2.b2, k2.a1, k2.a2};
    float state[16] = {};
    double in = 0, out = 0;
    for (int block = 0; block < 750; block++) {
        float l[64], r[64];
        for (int i = 0; i < 64; i++) l[i] = r[i] = std::sin(6.2831853f * hz * float(block * 64 + i) / 48000.0f);
        float x[64];
        std::memcpy(x, l, sizeof x);
        cer_biquad2_stereo(l, r, 64, a1, a2, state);
        if (block >= 375)
            for (int i = 0; i < 64; i++) { in += double(x[i]) * x[i]; out += double(l[i]) * l[i]; }
    }
    return float(std::sqrt(out / in));
}

// TONE's loops as they were in Insert (block_level; the crossfade, then the mix), and Engine::settings_for's.
float ref_peak2(const float *l, const float *r, int n) {
    float most = 0.0f;
    for (int i = 0; i < n; i++) {
        const float a = l[i] < 0 ? -l[i] : l[i], b = r[i] < 0 ? -r[i] : r[i];
        most = a > most ? a : most;
        most = b > most ? b : most;
    }
    return most;
}

void ref_tone_mix(float *wet, const float *old, int swap, int swap_frames, float mix, float *x, int n) {
    if (swap > 0)
        for (int i = 0; i < n; i++) {
            const float g = enaga_clamp(float(swap - i) * (1.0f / float(swap_frames)), 0.0f, 1.0f);
            wet[i] += (old[i] - wet[i]) * g;
        }
    for (int i = 0; i < n; i++) x[i] += (wet[i] - x[i]) * mix;
}

void ref_settings(const int16_t *values, const int8_t *route, const int8_t *depth, const bool *can, const float *mod,
                  const int *lo, const int *hi, float *v, int16_t *effective, int n) {
    for (int p = 0; p < n; p++) {
        float x = float(values[p]);
        int r = route[p];
        if (r >= 0 && r < 4 && can[p]) {
            x += mod[r] * float(depth[p]) * 0.01f * float(hi[p] - lo[p]) * 0.5f;
            x = enaga_clamp(x, float(lo[p]), float(hi[p]));
        }
        v[p] = x;
        effective[p] = int16_t(x + (x >= 0 ? 0.5f : -0.5f));
    }
}

bool same(const float *a, const float *b, int n) { return std::memcmp(a, b, sizeof(float) * size_t(n)) == 0; }

}  // namespace

int main() {
    Checks t;

    {   // Players: segments from 3 frames up, rates both ways and past a tiny segment's length, 64-frame blocks
        // and odd ones, starting anywhere.
        static int16_t data[2 * 50000];
        for (int16_t &v : data) v = int16_t(rnd() * 32000.0f);
        const uint32_t lens[] = {3, 7, 64, 1000, 50000};
        const float rates[] = {1.0f, -1.0f, 2.0f, -2.0f, 0.37f, -0.37f, 0.0f, 3.9f, -3.9f, 1.0001f, 0.5f};
        int runs = 0, stereo_bad = 0, mono_bad = 0;
        for (uint32_t len : lens)
            for (float rate : rates)
                for (int start = 0; start < 6; start++) {
                    if (std::fabs(rate) >= float(len)) continue;   // the old loop read outside the segment there
                    float x0 = start == 0 ? 0.0f : (rnd() * 0.5f + 0.5f) * float(len) * 0.999f;
                    if (start == 5) x0 = float(len) - 0.25f;   // just before the end
                    float xs = x0, xr = x0, xm = x0, xq = x0;
                    for (int block = 0; block < 40; block++) {
                        const int n = block % 7 == 6 ? 1 + block % 64 : 64;
                        float l1[64], r1[64], l2[64], r2[64];
                        cer_play_stereo(data, len, &xs, rate, l1, r1, n);
                        ref_play_stereo(data, len, &xr, rate, l2, r2, n);
                        if (!same(l1, l2, n) || !same(r1, r2, n) || std::memcmp(&xs, &xr, 4)) stereo_bad++;
                        cer_play_mono(data, len, &xm, rate, l1, r1, n);
                        ref_play_mono(data, len, &xq, rate, l2, r2, n);
                        if (!same(l1, l2, n) || !same(r1, r2, n) || std::memcmp(&xm, &xq, 4)) mono_bad++;
                        runs++;
                    }
                }
        std::printf("players: %d blocks, %d stereo and %d mono differing\n", runs, stereo_bad, mono_bad);
        t.check("stereo player bit-exact", stereo_bad == 0);
        t.check("mono player bit-exact", mono_bad == 0);
        // A rate past a tiny segment's length (4 frames a frame through 3): reads stay inside it (the sanitizer
        // build checks the reads; the old loop read before the segment's start).
        static int16_t tiny[2 * 3] = {100, -100, 200, -200, 300, -300};
        float x = 0.5f, l[64], r[64], peak = 0;
        for (int block = 0; block < 50; block++) {
            cer_play_stereo(tiny, 3, &x, -3.9f, l, r, 64);
            for (int i = 0; i < 64; i++) peak = std::fabs(l[i]) > peak ? std::fabs(l[i]) : peak;
            if (x < 0 || x >= 3) x = 0;   // as the engine does after each call
        }
        std::printf("tiny segment, rate -3.9: loudest %.5f (its samples reach %.5f)\n", double(peak), 300.0 / 32768.0);
        t.below("reads stay inside a tiny segment", peak, 300.0f / 32768.0f + 1e-6f);
    }

    {   // Overdrive: drive 0-1, tone 0-1 (50 too, where the engine leaves the tilt out), loud input past +-1.
        int bad = 0, runs = 0;
        for (int k = 0; k < 400; k++) {
            const float a = float(k % 11) * 0.1f, tone = float(k % 13) / 12.0f, gain = 0.2f + float(k % 5);
            const float d = 1.0f + 9.0f * a, makeup = enaga_reciprocal(1.0f + 0.1f * (d - 1.0f));
            const float lo = 2.0f * (1.0f - tone), hi = 2.0f * tone, c = 0.9f;
            float l[64], r[64], l2[64], r2[64];
            for (int i = 0; i < 64; i++) { l[i] = l2[i] = rnd() * gain; r[i] = r2[i] = rnd() * gain; }
            float lp[2] = {rnd() * 0.3f, rnd() * 0.3f}, lpl = lp[0], lpr = lp[1];
            const int tilt = k & 1;
            cer_drive_stereo(l, r, 64, a, d, makeup, tilt, c, lo, hi, lp);
            ref_clamp(l2, 64); ref_overdrive(l2, 64, a, d, makeup);
            ref_clamp(r2, 64); ref_overdrive(r2, 64, a, d, makeup);
            if (tilt) { ref_tilt(l2, 64, c, lo, hi, &lpl); ref_tilt(r2, 64, c, lo, hi, &lpr); }
            if (!same(l, l2, 64) || !same(r, r2, 64) || (tilt && (lp[0] != lpl || lp[1] != lpr))) bad++;
            runs++;
        }
        for (int k = 0; k < 100; k++) {   // DRIVE 0 without the tilt: the engine's default, its own loop
            const float d = 1.0f, makeup = enaga_reciprocal(1.0f + 0.1f * (d - 1.0f)), gain = 0.2f + float(k % 5);
            float l[64], r[64], l2[64], r2[64], lp[2] = {};
            for (int i = 0; i < 64; i++) { l[i] = l2[i] = rnd() * gain; r[i] = r2[i] = rnd() * gain; }
            cer_drive_stereo(l, r, 64, 0.0f, d, makeup, 0, 0.9f, 1.0f, 1.0f, lp);
            ref_clamp(l2, 64); ref_overdrive(l2, 64, 0.0f, d, makeup);
            ref_clamp(r2, 64); ref_overdrive(r2, 64, 0.0f, d, makeup);
            for (int i = 0; i < 64; i++) bad += l[i] != l2[i] || r[i] != r2[i];   // equal values (-0 is 0)
            runs++;
        }
        std::printf("overdrive: %d blocks, %d differing\n", runs, bad);
        t.check("fused overdrive bit-exact", bad == 0);
        // TONE 50: the tilt is the identity, exactly, whatever its state.
        float y[64], z[64], lp = 0.7f;
        for (int i = 0; i < 64; i++) y[i] = z[i] = rnd();
        ref_tilt(z, 64, 0.9f, 2.0f * (1.0f - 0.5f), 2.0f * 0.5f, &lp);
        float worst = 0;
        for (int i = 0; i < 64; i++) worst = worst > std::fabs(y[i] - z[i]) ? worst : std::fabs(y[i] - z[i]);
        std::printf("tilt at TONE 50: largest change %.3g\n", double(worst));
        t.below("tilt at 50 changes nothing above rounding", worst, 3e-7);
    }

    {   // The filter: each type at cutoffs and resonances across their range, 300 blocks with the state carried.
        int bad = 0, runs = 0;
        for (int type = 0; type < 3; type++)
            for (float hz : {60.0f, 400.0f, 2500.0f, 15000.0f})
                for (float q : {0.54f, 1.31f, 4.0f}) {
                    enaga_biquad_coefficients k1, k2;
                    const int types[3] = {ENAGA_BIQUAD_LOW_PASS, ENAGA_BIQUAD_HIGH_PASS, ENAGA_BIQUAD_BAND_PASS};
                    enaga_biquad_design(&k1, types[type], hz, q, 0.0f, 48000.0f);
                    enaga_biquad_design(&k2, types[type], hz, q * 2.4f, 0.0f, 48000.0f);
                    const float a1[5] = {k1.b0, k1.b1, k1.b2, k1.a1, k1.a2}, a2[5] = {k2.b0, k2.b1, k2.b2, k2.a1, k2.a2};
                    float state[16] = {};
                    enaga_biquad s1l = {}, s2l = {}, s1r = {}, s2r = {};
                    for (int block = 0; block < 300; block++) {
                        float l[64], r[64], l2[64], r2[64];
                        for (int i = 0; i < 64; i++) { l[i] = l2[i] = rnd(); r[i] = r2[i] = rnd(); }
                        cer_biquad2_stereo(l, r, 64, a1, a2, state);
                        enaga_biquad_cascade(&s1l, &k1, &s2l, &k2, l2, l2, 64);
                        enaga_biquad_cascade(&s1r, &k1, &s2r, &k2, r2, r2, 64);
                        if (!same(l, l2, 64) || !same(r, r2, 64)) bad++;
                        runs++;
                    }
                }
        std::printf("filter: %d blocks, %d differing; a 400 Hz low-pass passes %.3f of 60 Hz, %.4f of 2.5 kHz\n", runs,
                    bad, gain_at(60.0f), gain_at(2500.0f));
        t.near("the design is a real filter: low-pass passes the lows", gain_at(60.0f), 1.0, 0.05);
        t.below("and stops the highs", gain_at(2500.0f), 0.01);
        t.check("stereo filter bit-exact against Enaga's cascade", bad == 0);
    }
    {   // TONE: the peak, and the mix with and without a crossfade (at its start, middle and end, and past it).
        int bad = 0, runs = 0;
        for (int block = 0; block < 2000; block++) {
            float l[64], r[64], wet[64], old[64], x[64], wet2[64], x2[64];
            const float scale = block % 3 == 0 ? 0.001f : block % 3 == 1 ? 1.0f : 3.0f;
            for (int i = 0; i < 64; i++) {
                l[i] = rnd() * scale; r[i] = rnd() * scale;
                wet[i] = wet2[i] = rnd(); old[i] = rnd(); x[i] = x2[i] = rnd();
            }
            if (block % 7 == 0) l[block % 64] = -4.0f;   // the peak from a negative sample
            const float p1 = cer_peak2(l, r, 64), p2 = ref_peak2(l, r, 64);
            if (std::memcmp(&p1, &p2, sizeof p1) != 0) bad++;
            const int swaps[6] = {0, 0, 2400, 1200, 30, 1};
            const int swap = swaps[block % 6];
            const float mix = block % 5 == 0 ? 0.0f : block % 5 == 1 ? 1.0f : (rnd() + 1.0f) * 0.5f;
            ref_tone_mix(wet2, old, swap, 2400, mix, x2, 64);
            if (swap > 0) cer_tone_mix(wet, old, float(swap), 1.0f / 2400.0f, mix, x, 64);
            else cer_tone_mix(wet, wet, 0.0f, 0.0f, mix, x, 64);
            if (!same(x, x2, 64)) bad++;
            runs++;
        }
        std::printf("tone: %d blocks, %d differing\n", runs, bad);
        t.check("TONE's peak and mix bit-exact", bad == 0);
    }
    {   // settings_for: random values, routes (unrouted, 0-3, out of range), depths and modulators, some params fixed.
        constexpr int n = 40;
        int lo[n], hi[n];
        float flo[n], fhi[n], range[n];
        bool can[n];
        int8_t can8[n];
        for (int p = 0; p < n; p++) {
            lo[p] = p % 4 == 0 ? -200 : p % 4 == 1 ? 0 : p % 4 == 2 ? -100 : 1;
            hi[p] = lo[p] + 1 + (p * 37) % 400;
            flo[p] = float(lo[p]); fhi[p] = float(hi[p]); range[p] = float(hi[p] - lo[p]);
            can[p] = p % 9 != 3;
            can8[p] = can[p] ? 1 : 0;
        }
        int bad = 0;
        for (int run = 0; run < 3000; run++) {
            int16_t values[n], e1[n], e2[n];
            int8_t route[n], depth[n];
            float mod[4], v1[n], v2[n];
            for (int m = 0; m < 4; m++) mod[m] = rnd() * (run % 4 == 0 ? 1.5f : 1.0f);
            for (int p = 0; p < n; p++) {
                values[p] = int16_t(lo[p] + int((rnd() + 1.0f) * 0.5f * float(hi[p] - lo[p])));
                const int k = int((rnd() + 1.0f) * 4.0f);
                route[p] = int8_t(k >= 7 ? 9 : k - 2);   // -2..4 and 9: unrouted and out of range too
                depth[p] = int8_t(int(rnd() * 100.0f));
            }
            ref_settings(values, route, depth, can, mod, lo, hi, v2, e2, n);
            cer_settings(values, route, depth, can8, mod, flo, fhi, range, v1, e1, n);
            if (!same(v1, v2, n) || std::memcmp(e1, e2, sizeof e1) != 0) bad++;
        }
        std::printf("settings: 3000 tracks, %d differing\n", bad);
        t.check("the settings kernel bit-exact", bad == 0);
    }
    return t.finish();
}
