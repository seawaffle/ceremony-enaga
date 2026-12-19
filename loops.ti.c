/* The engine's inner loops (loops.h). Selects, not branches, and no division, so cl6x pipelines them. */
#include "loops.h"

#include <enaga/dsp/math.h>

#define SCALE (1.0f / 32768.0f)

/* Frames from x before a step of `rate` can leave [0, len): in those the wrap selects do nothing, so the loop
 * without them makes the same samples and positions. One short of the estimate, against float rounding. */
static int play_run(float x, float rate, float flen, int n) {
    float room = rate > 0.0f ? (flen - x) * enaga_reciprocal(rate) : rate < 0.0f ? x * enaga_reciprocal(-rate) : (float)n;
    room = room > (float)n + 1.0f ? (float)n + 1.0f : room;
    const int m = (int)room - 1;
    return m < 0 ? 0 : m > n ? n : m;
}

/* The sample players: runs where the position cannot wrap, pipelined without the wrap's selects (only x += rate
 * left in the recurrence), and a frame at a time with them around each wrap. The same arithmetic in the same order
 * either way. */
#define PLAY_FRAME(...) do { \
        int i0 = (int)x; \
        float frac = x - (float)i0; \
        i0 = i0 > last ? last : i0 < 0 ? 0 : i0;   /* < 0: a rate past a tiny segment's length */ \
        int i1 = i0 + 1 > last ? 0 : i0 + 1; \
        __VA_ARGS__; \
        x += rate; \
    } while (0)

void cer_play_stereo(const int16_t *restrict base, uint32_t len, float *index, float rate, float *restrict l,
                     float *restrict r, int n) {
    const float flen = (float)len;
    const int last = (int)len - 1;
    float x = *index;
    int i = 0;
    while (i < n) {
        const int m = play_run(x, rate, flen, n - i);
        for (int k = 0; k < m; k++, i++) {
            PLAY_FRAME({
                float a_l = base[2 * i0], a_r = base[2 * i0 + 1];
                float b_l = base[2 * i1], b_r = base[2 * i1 + 1];
                l[i] = (a_l + (b_l - a_l) * frac) * SCALE;
                r[i] = (a_r + (b_r - a_r) * frac) * SCALE;
            });
        }
        if (i < n) {
            PLAY_FRAME({
                float a_l = base[2 * i0], a_r = base[2 * i0 + 1];
                float b_l = base[2 * i1], b_r = base[2 * i1 + 1];
                l[i] = (a_l + (b_l - a_l) * frac) * SCALE;
                r[i] = (a_r + (b_r - a_r) * frac) * SCALE;
            });
            x = x >= flen ? x - flen : x;
            x = x < 0.0f ? x + flen : x;
            i++;
        }
    }
    *index = x;
}

void cer_play_mono(const int16_t *restrict base, uint32_t len, float *index, float rate, float *restrict l,
                   float *restrict r, int n) {
    const float flen = (float)len;
    const int last = (int)len - 1;
    float x = *index;
    int i = 0;
    while (i < n) {
        const int m = play_run(x, rate, flen, n - i);
        for (int k = 0; k < m; k++, i++) {
            PLAY_FRAME({
                float a = base[i0], b = base[i1];
                float y = (a + (b - a) * frac) * SCALE;
                l[i] = y;
                r[i] = y;
            });
        }
        if (i < n) {
            PLAY_FRAME({
                float a = base[i0], b = base[i1];
                float y = (a + (b - a) * frac) * SCALE;
                l[i] = y;
                r[i] = y;
            });
            x = x >= flen ? x - flen : x;
            x = x < 0.0f ? x + flen : x;
            i++;
        }
    }
    *index = x;
}
#undef PLAY_FRAME

void cer_reduce(float *restrict l, float *restrict r, int n, float hold, float jitter, float k, float *state) {
    float counter = state[0], held_l = state[1], held_r = state[2], sl = state[3], sr = state[4];
    const float jh = jitter * hold;
    for (int i = 0; i < n; i++) {
        counter += 1.0f;
        int take = counter >= hold + jh * held_l;
        held_l = take ? l[i] : held_l;
        held_r = take ? r[i] : held_r;
        counter = take ? counter - hold : counter;
        counter = counter < 0.0f ? 0.0f : counter;
        sl += k * (held_l - sl);
        sr += k * (held_r - sr);
        l[i] = sl;
        r[i] = sr;
    }
    state[0] = counter; state[1] = held_l; state[2] = held_r; state[3] = sl; state[4] = sr;
}

void cer_crush(float *restrict b, int n, const int16_t *restrict table, int size) {
    const float half = 0.5f * (float)size;
    for (int i = 0; i < n; i++) {
        float x = enaga_clamp(b[i], -1.0f, 1.0f);
        b[i] = (float)table[(int)((x + 1.0f) * half + 0.5f)] * (1.0f / 32767.0f);
    }
}




float cer_mix(const float *restrict l, const float *restrict r, int n, float *gl_state, float *gr_state, float step_l,
              float step_r, float send_d, float send_r, float *restrict mix_l, float *restrict mix_r,
              float *restrict del_l, float *restrict del_r, float *restrict rev_l, float *restrict rev_r,
              float *peak_out) {
    const float gl0 = *gl_state, gr0 = *gr_state;
    float sum = 0.0f, peak = 0.0f;
    for (int i = 0; i < n; i++) {
        float k = (float)(i + 1);
        float yl = l[i] * (gl0 + step_l * k), yr = r[i] * (gr0 + step_r * k);
        mix_l[i] += yl;
        mix_r[i] += yr;
        del_l[i] += yl * send_d;
        del_r[i] += yr * send_d;
        rev_l[i] += yl * send_r;
        rev_r[i] += yr * send_r;
        sum += yl * yl + yr * yr;
        float al = yl < 0.0f ? -yl : yl, ar = yr < 0.0f ? -yr : yr;
        float m = al > ar ? al : ar;
        peak = m > peak ? m : peak;
    }
    *gl_state = gl0 + step_l * (float)n;
    *gr_state = gr0 + step_r * (float)n;
    *peak_out = peak;
    return sum;
}

void cer_stem(const float *restrict l, const float *restrict r, int n, float gl, float gr, float step_l, float step_r,
              const float *restrict gate, float *restrict stereo) {
    for (int i = 0; i < n; i++) {
        float k = (float)(i + 1);
        stereo[2 * i] = l[i] * (gl + step_l * k) * gate[i];
        stereo[2 * i + 1] = r[i] * (gr + step_r * k) * gate[i];
    }
}

void cer_dc_block(float *restrict b, int n, float *state) {
    float x1 = state[0], y1 = state[1];
    for (int i = 0; i < n; i++) {
        float x = b[i];
        float y = x - x1 + 0.995f * y1;
        x1 = x;
        y1 = y;
        b[i] = y;
    }
    state[0] = x1;
    state[1] = y1;
}

void cer_space_allpass(float *restrict buf, uint32_t mask, uint32_t at, uint32_t back, float g, float *restrict x,
                       int n) {
    float d[64];   /* read first, then written: one buffer, so the compiler can't see the reads come first */
    if (n > 64) n = 64;
    for (int s = 0; s < n; s++) d[s] = buf[(at + (uint32_t)s - back) & mask];
    for (int s = 0; s < n; s++) {
        const float v = x[s] + g * d[s];
        buf[(at + (uint32_t)s) & mask] = v;
        x[s] = d[s] - g * v;
    }
}

void cer_space_out(const float *restrict ext_l, const float *restrict ext_r, const int *restrict step,
                   const float *restrict phase, float hold, float gain, float *restrict out_l, float *restrict out_r,
                   int n) {
    const float soft = 1.0f - hold;
    for (int i = 0; i < n; i++) {
        const int k = step[i];
        const float pl = ext_l[k], cl = ext_l[k + 1], pr = ext_r[k], cr = ext_r[k + 1], t = phase[i];
        out_l[i] += gain * (cl * hold + (pl + (cl - pl) * t) * soft);
        out_r[i] += gain * (cr * hold + (pr + (cr - pr) * t) * soft);
    }
}

void cer_space_in(const float *restrict in_l, const float *restrict in_r, int n, float phase0, float inc,
                  int *restrict step, float *restrict phase, float *restrict pre_l, float *restrict pre_r) {
    for (int i = 0; i < n; i++) {
        const float p = phase0 + (float)(i + 1) * inc;   /* >= 0: truncation is floor */
        const int k = (int)p;
        step[i] = k;
        phase[i] = p - (float)k;
    }
    float sl = 0.0f, sr = 0.0f;
    for (int i = 0; i < n; i++) {
        sl += in_l[i];
        sr += in_r[i];
        pre_l[i] = sl;
        pre_r[i] = sr;
    }
}

static const float kQuarterOver[16] = {0.0f, 0.25f, 0.125f, 0.0833333f, 0.0625f, 0.05f, 0.0416667f, 0.0357143f,
                                       0.03125f, 0.0277778f, 0.025f, 0.0227273f, 0.0208333f, 0.0192308f, 0.0178571f,
                                       0.0166667f};

int cer_space_steps(const float *restrict pre1_l, const float *restrict pre1_r, const int *restrict step, int n,
                    int *restrict end, float *restrict out_l, float *restrict out_r) {
    /* end[k - 1] = the frame where the count first reaches k; frames that take no step write a spare slot */
    for (int i = 0; i < n; i++) {
        const int before = i ? step[i - 1] : 0;
        const int slot = step[i] != before ? step[i] - 1 : 63;
        end[slot] = i;
    }
    const int steps = step[n - 1];
    for (int s = 0; s < steps; s++) {
        const int from = s ? end[s - 1] + 1 : 0, to = end[s] + 1;   /* in pre1's terms */
        const int count = to - from;
        const float k = kQuarterOver[count & 15];
        out_l[s] = (pre1_l[to] - pre1_l[from]) * k;
        out_r[s] = (pre1_r[to] - pre1_r[from]) * k;
    }
    return steps;
}

void cer_space_mix(const float *restrict lines, int size, uint32_t mask, uint32_t at, const uint32_t *restrict back,
                   const float *restrict frac, float *restrict h, int stride, float *restrict tap_l,
                   float *restrict tap_r, int n) {
    const float *l0 = lines, *l1 = lines + size, *l2 = lines + 2 * size, *l3 = lines + 3 * size;
    const float *l4 = lines + 4 * size, *l5 = lines + 5 * size, *l6 = lines + 6 * size, *l7 = lines + 7 * size;
    const uint32_t b0 = at - back[0], b1 = at - back[1], b2 = at - back[2], b3 = at - back[3];
    const uint32_t b4 = at - back[4], b5 = at - back[5], b6 = at - back[6], b7 = at - back[7];
    const float f0 = frac[0], f1 = frac[1], f2 = frac[2], f3 = frac[3], f4 = frac[4], f5 = frac[5], f6 = frac[6],
                f7 = frac[7];
#define TAP(L, B, F) (L[((B) + s) & mask] + (L[((B) + s - 1u) & mask] - L[((B) + s) & mask]) * (F))
    for (uint32_t s = 0; s < (uint32_t)n; s++) {
        const float y0 = TAP(l0, b0, f0), y1 = TAP(l1, b1, f1), y2 = TAP(l2, b2, f2), y3 = TAP(l3, b3, f3);
        const float y4 = TAP(l4, b4, f4), y5 = TAP(l5, b5, f5), y6 = TAP(l6, b6, f6), y7 = TAP(l7, b7, f7);
        tap_l[s] = (y0 + y2) + (y4 + y6);
        tap_r[s] = (y1 + y3) + (y5 + y7);
        const float a0 = y0 + y1, a1 = y0 - y1, a2 = y2 + y3, a3 = y2 - y3;
        const float a4 = y4 + y5, a5 = y4 - y5, a6 = y6 + y7, a7 = y6 - y7;
        const float c0 = a0 + a2, c2 = a0 - a2, c1 = a1 + a3, c3 = a1 - a3;
        const float c4 = a4 + a6, c6 = a4 - a6, c5 = a5 + a7, c7 = a5 - a7;
        h[s] = c0 + c4;
        h[4 * stride + s] = c0 - c4;
        h[stride + s] = c1 + c5;
        h[5 * stride + s] = c1 - c5;
        h[2 * stride + s] = c2 + c6;
        h[6 * stride + s] = c2 - c6;
        h[3 * stride + s] = c3 + c7;
        h[7 * stride + s] = c3 - c7;
    }
#undef TAP
}

/* four lines (h rows, gains, states), the first's input in_a, the second's in_b, then a, b again */
static void space_write4(float *restrict lines, int size, uint32_t mask, uint32_t at, const float *restrict h,
                         int stride, const float *restrict gain, const float *restrict in_a,
                         const float *restrict in_b, float *restrict state, float coeff, float erode_levels, int n) {
    const float keep = 1.0f - coeff;
    const float g0 = coeff * gain[0], g1 = coeff * gain[1], g2 = coeff * gain[2], g3 = coeff * gain[3];
    float d0 = state[0], d1 = state[1], d2 = state[2], d3 = state[3];
    float *restrict w0 = lines, *restrict w1 = lines + size, *restrict w2 = lines + 2 * size,
          *restrict w3 = lines + 3 * size;
    const float *restrict h0 = h, *restrict h1 = h + stride, *restrict h2 = h + 2 * stride, *restrict h3 = h + 3 * stride;
    if (erode_levels > 0.0f) {
        const float levels = erode_levels, inv = 1.0f / erode_levels;
        for (int s = 0; s < n; s++) {   /* truncation: towards zero */
            const uint32_t o = (at + (uint32_t)s) & mask;
            const float ia = coeff * in_a[s], ib = coeff * in_b[s];
            d0 = keep * d0 + (g0 * h0[s] + ia);
            d1 = keep * d1 + (g1 * h1[s] + ib);
            d2 = keep * d2 + (g2 * h2[s] + ia);
            d3 = keep * d3 + (g3 * h3[s] + ib);
            w0[o] = (float)(int)(enaga_clamp(d0, -4.0f, 4.0f) * levels) * inv;
            w1[o] = (float)(int)(enaga_clamp(d1, -4.0f, 4.0f) * levels) * inv;
            w2[o] = (float)(int)(enaga_clamp(d2, -4.0f, 4.0f) * levels) * inv;
            w3[o] = (float)(int)(enaga_clamp(d3, -4.0f, 4.0f) * levels) * inv;
        }
    } else {
        for (int s = 0; s < n; s++) {
            const uint32_t o = (at + (uint32_t)s) & mask;
            const float ia = coeff * in_a[s], ib = coeff * in_b[s];
            d0 = keep * d0 + (g0 * h0[s] + ia);
            d1 = keep * d1 + (g1 * h1[s] + ib);
            d2 = keep * d2 + (g2 * h2[s] + ia);
            d3 = keep * d3 + (g3 * h3[s] + ib);
            w0[o] = enaga_clamp(d0, -4.0f, 4.0f);
            w1[o] = enaga_clamp(d1, -4.0f, 4.0f);
            w2[o] = enaga_clamp(d2, -4.0f, 4.0f);
            w3[o] = enaga_clamp(d3, -4.0f, 4.0f);
        }
    }
    state[0] = d0; state[1] = d1; state[2] = d2; state[3] = d3;
}

void cer_space_write(float *lines, int size, uint32_t mask, uint32_t at, const float *h, int stride, const float *gain,
                     const float *in_l, const float *in_r, float *state, float coeff, float erode_levels, int n) {
    space_write4(lines, size, mask, at, h, stride, gain, in_l, in_r, state, coeff, erode_levels, n);
    space_write4(lines + 4 * size, size, mask, at, h + 4 * stride, stride, gain + 4, in_l, in_r, state + 4, coeff,
                 erode_levels, n);
}

void cer_echo_read(const int16_t *restrict lines, int size, uint32_t mask, uint32_t at, float d0, float dstep,
                   float g0, float gstep, float mix, float *restrict rl, float *restrict rr, float *restrict out_l,
                   float *restrict out_r, int n) {
    const int16_t *restrict ll = lines, *restrict lr = lines + size;
    for (int i = 0; i < n; i++) {
        const float k = (float)(i + 1);
        const float d = d0 + dstep * k;
        const int whole = (int)d;
        const float frac = d - (float)whole, g = (g0 + gstep * k) * (1.0f / 16384.0f);
        const uint32_t p = (at + (uint32_t)i - (uint32_t)whole) & mask, q = (p - 1u) & mask;
        const float al = (float)ll[p], bl = (float)ll[q], ar = (float)lr[p], br = (float)lr[q];
        const float l = (al + (bl - al) * frac) * g, r = (ar + (br - ar) * frac) * g;
        rl[i] = l;
        rr[i] = r;
        out_l[i] += mix * l;
        out_r[i] += mix * r;
    }
}

void cer_echo_tone(float *restrict l, float *restrict r, int n, float coeff, float *state) {
    float yl = state[0], yr = state[1];
    const float keep = 1.0f - coeff;
    for (int i = 0; i < n; i++) {
        yl = keep * yl + coeff * l[i];
        yr = keep * yr + coeff * r[i];
        l[i] = yl;
        r[i] = yr;
    }
    state[0] = yl;
    state[1] = yr;
}

float cer_echo_hold(float *restrict l, float *restrict r, int n, float inc, float phase, float *held, float levels) {
    float hl = held[0], hr = held[1];
    const float inv = 1.0f / levels;
    for (int i = 0; i < n; i++) {
        phase += inc;
        const int take = phase >= 1.0f;
        phase -= take ? 1.0f : 0.0f;
        hl = take ? l[i] : hl;
        hr = take ? r[i] : hr;
        l[i] = (float)(int)(hl * levels) * inv;   /* towards zero */
        r[i] = (float)(int)(hr * levels) * inv;
    }
    held[0] = hl;
    held[1] = hr;
    return phase;
}

void cer_echo_write(int16_t *restrict line_l, int16_t *restrict line_r, uint32_t mask, uint32_t at,
                    const float *restrict in_l, const float *restrict in_r, const float *restrict loop_l,
                    const float *restrict loop_r, float feedback, float in_gain, int ping_pong, int n) {
    for (int i = 0; i < n; i++) {
        float l, r;
        if (ping_pong) {
            l = 0.5f * in_gain * (in_l[i] + in_r[i]) + feedback * loop_r[i];
            r = feedback * loop_l[i];
        } else {
            l = in_gain * in_l[i] + feedback * loop_l[i];
            r = in_gain * in_r[i] + feedback * loop_r[i];
        }
        l = enaga_clamp(l, -1.9999f, 1.9999f) * 16384.0f;
        r = enaga_clamp(r, -1.9999f, 1.9999f) * 16384.0f;
        const uint32_t o = (at + (uint32_t)i) & mask;
        line_l[o] = (int16_t)(int)(l + (l >= 0.0f ? 0.5f : -0.5f));   /* rounded: no erosion of its own */
        line_r[o] = (int16_t)(int)(r + (r >= 0.0f ? 0.5f : -0.5f));
    }
}

void cer_drive_stereo(float *restrict l, float *restrict r, int n, float a, float d, float makeup, int tilt, float c,
                      float lo, float hi, float *lp) {
    const float offset = 0.15f * a, cubic = a * (1.0f / 3.0f), c1 = 1.0f - c;
#define DRIVE(v) do { \
        float x1 = enaga_clamp(v, -1.0f, 1.0f) * d + offset; \
        float x2 = x1 - cubic * x1 * x1 * x1; \
        float u = x2 * (x2 > 0.0f ? 0.75f : 1.25f); \
        u = enaga_clamp(u, -3.0f, 3.0f); \
        float u2 = u * u; \
        v = u * (27.0f + u2) * enaga_reciprocal(27.0f + 9.0f * u2) * makeup; \
    } while (0)
    if (tilt) {
        float pl = lp[0], pr = lp[1];
        for (int i = 0; i < n; i++) {
            float yl = l[i], yr = r[i];
            DRIVE(yl);
            DRIVE(yr);
            pl = c * pl + c1 * yl;
            pr = c * pr + c1 * yr;
            l[i] = pl * lo + (yl - pl) * hi;
            r[i] = pr * lo + (yr - pr) * hi;
        }
        lp[0] = pl;
        lp[1] = pr;
    } else if (a == 0.0f && d == 1.0f) {
        /* DRIVE 0, the default: x d + offset and x - cubic x^3 are x, exactly, so only the asymmetric tanh and the
         * makeup are left (4 of 14 multiplies a sample gone; the same samples) */
        for (int i = 0; i < n; i++) {
            float ul = enaga_clamp(l[i], -1.0f, 1.0f), ur = enaga_clamp(r[i], -1.0f, 1.0f);
            ul = enaga_clamp(ul * (ul > 0.0f ? 0.75f : 1.25f), -3.0f, 3.0f);
            ur = enaga_clamp(ur * (ur > 0.0f ? 0.75f : 1.25f), -3.0f, 3.0f);
            const float vl = ul * ul, vr = ur * ur;
            l[i] = ul * (27.0f + vl) * enaga_reciprocal(27.0f + 9.0f * vl) * makeup;   /* makeup: 1 / 1, not quite 1 */
            r[i] = ur * (27.0f + vr) * enaga_reciprocal(27.0f + 9.0f * vr) * makeup;
        }
    } else {
        for (int i = 0; i < n; i++) {
            float yl = l[i], yr = r[i];
            DRIVE(yl);
            DRIVE(yr);
            l[i] = yl;
            r[i] = yr;
        }
    }
#undef DRIVE
}

void cer_biquad2_stereo(float *restrict l, float *restrict r, int n, const float *restrict k1,
                        const float *restrict k2, float *restrict state) {
    const float b0 = k1[0], b1 = k1[1], b2 = k1[2], a1 = k1[3], a2 = k1[4];
    const float e0 = k2[0], e1 = k2[1], e2 = k2[2], f1 = k2[3], f2 = k2[4];
    float lx1 = state[0], lx2 = state[1], ly1 = state[2], ly2 = state[3];
    float mx1 = state[4], mx2 = state[5], my1 = state[6], my2 = state[7];
    float rx1 = state[8], rx2 = state[9], ry1 = state[10], ry2 = state[11];
    float sx1 = state[12], sx2 = state[13], sy1 = state[14], sy2 = state[15];
    for (int i = 0; i < n; i++) {
        const float xl = l[i], xr = r[i];
        /* as enaga_biquad_step: b0 x + b1 x1 + b2 x2 - a2 y2 - a1 y1, left to right */
        const float yl = b0 * xl + b1 * lx1 + b2 * lx2 - a2 * ly2 - a1 * ly1;
        const float yr = b0 * xr + b1 * rx1 + b2 * rx2 - a2 * ry2 - a1 * ry1;
        lx2 = lx1; lx1 = xl; ly2 = ly1; ly1 = yl;
        rx2 = rx1; rx1 = xr; ry2 = ry1; ry1 = yr;
        const float zl = e0 * yl + e1 * mx1 + e2 * mx2 - f2 * my2 - f1 * my1;
        const float zr = e0 * yr + e1 * sx1 + e2 * sx2 - f2 * sy2 - f1 * sy1;
        mx2 = mx1; mx1 = yl; my2 = my1; my1 = zl;
        sx2 = sx1; sx1 = yr; sy2 = sy1; sy1 = zr;
        l[i] = zl;
        r[i] = zr;
    }
    state[0] = lx1; state[1] = lx2; state[2] = ly1; state[3] = ly2;
    state[4] = mx1; state[5] = mx2; state[6] = my1; state[7] = my2;
    state[8] = rx1; state[9] = rx2; state[10] = ry1; state[11] = ry2;
    state[12] = sx1; state[13] = sx2; state[14] = sy1; state[15] = sy2;
}

static inline float cer_body_clip(float y, float k, float c, float fc, float norm) {
    float u = k * y + c;
    u = u > 1.5f ? 1.5f : u < -1.5f ? -1.5f : u;
    return (u - u * u * u * (1.0f / 6.75f) - fc) * norm;
}

void cer_biquad2_body_stereo(float *restrict l, float *restrict r, int n, const float *restrict k1,
                             const float *restrict k2, float *restrict state, float k, float c, float fc, float norm) {
    const float b0 = k1[0], b1 = k1[1], b2 = k1[2], a1 = k1[3], a2 = k1[4];
    const float e0 = k2[0], e1 = k2[1], e2 = k2[2], f1 = k2[3], f2 = k2[4];
    float lx1 = state[0], lx2 = state[1], ly1 = state[2], ly2 = state[3];
    float mx1 = state[4], mx2 = state[5], my1 = state[6], my2 = state[7];
    float rx1 = state[8], rx2 = state[9], ry1 = state[10], ry2 = state[11];
    float sx1 = state[12], sx2 = state[13], sy1 = state[14], sy2 = state[15];
    for (int i = 0; i < n; i++) {
        const float xl = l[i], xr = r[i];
        const float yl = cer_body_clip(b0 * xl + b1 * lx1 + b2 * lx2 - a2 * ly2 - a1 * ly1, k, c, fc, norm);
        const float yr = cer_body_clip(b0 * xr + b1 * rx1 + b2 * rx2 - a2 * ry2 - a1 * ry1, k, c, fc, norm);
        lx2 = lx1; lx1 = xl; ly2 = ly1; ly1 = yl;
        rx2 = rx1; rx1 = xr; ry2 = ry1; ry1 = yr;
        const float zl = e0 * yl + e1 * mx1 + e2 * mx2 - f2 * my2 - f1 * my1;
        const float zr = e0 * yr + e1 * sx1 + e2 * sx2 - f2 * sy2 - f1 * sy1;
        mx2 = mx1; mx1 = yl; my2 = my1; my1 = zl;
        sx2 = sx1; sx1 = yr; sy2 = sy1; sy1 = zr;
        l[i] = zl;
        r[i] = zr;
    }
    state[0] = lx1; state[1] = lx2; state[2] = ly1; state[3] = ly2;
    state[4] = mx1; state[5] = mx2; state[6] = my1; state[7] = my2;
    state[8] = rx1; state[9] = rx2; state[10] = ry1; state[11] = ry2;
    state[12] = sx1; state[13] = sx2; state[14] = sy1; state[15] = sy2;
}

float cer_ring_write(int16_t *restrict ring, uint32_t mask, uint32_t at, const float *restrict l,
                     const float *restrict r, int n) {
    float peak = 0.0f;
    for (int i = 0; i < n; i++) {
        const uint32_t o = 2u * ((at + (uint32_t)i) & mask);
        const float al = l[i] < 0.0f ? -l[i] : l[i], ar = r[i] < 0.0f ? -r[i] : r[i];
        const float a = enaga_clamp(l[i], -3.9999f, 3.9999f) * 8192.0f, b = enaga_clamp(r[i], -3.9999f, 3.9999f) * 8192.0f;
        peak = al > peak ? al : peak;
        peak = ar > peak ? ar : peak;
        ring[o] = (int16_t)(int)(a + (a >= 0.0f ? 0.5f : -0.5f));
        ring[o + 1u] = (int16_t)(int)(b + (b >= 0.0f ? 0.5f : -0.5f));
    }
    return peak;
}

void cer_ring_read(const int16_t *restrict ring, uint32_t mask, uint32_t pos, int dir, uint32_t old_pos, int old_dir,
                   float g0, float gstep, float *restrict out, int n) {
    for (int i = 0; i < n; i++) {
        const float a = (float)ring[2u * ((old_pos + (uint32_t)(old_dir * i)) & mask)];
        const float b = (float)ring[2u * ((pos + (uint32_t)(dir * i)) & mask)];
        out[i] = (a + (b - a) * (g0 + gstep * (float)i)) * (1.0f / 8192.0f);
    }
}

void cer_chime(float *restrict l, float *restrict r, int n, const float *restrict a1, const float *restrict a2,
               const float *restrict gain, float *restrict state, float dry, float wet) {
    const float a10 = a1[0], a11 = a1[1], a12 = a1[2], a13 = a1[3];
    const float a20 = a2[0], a21 = a2[1], a22 = a2[2], a23 = a2[3];
    const float g0 = gain[0], g1 = gain[1], g2 = gain[2], g3 = gain[3];
    float p0 = state[0], q0 = state[1], p1 = state[2], q1 = state[3];
    float p2 = state[4], q2 = state[5], p3 = state[6], q3 = state[7], last = state[8];
    for (int i = 0; i < n; i++) {
        const float x = 0.5f * (l[i] + r[i]), e = x - last + 1e-18f;
        last = x;
        const float y0 = g0 * e + a10 * p0 + a20 * q0, y1 = g1 * e + a11 * p1 + a21 * q1;
        const float y2 = g2 * e + a12 * p2 + a22 * q2, y3 = g3 * e + a13 * p3 + a23 * q3;
        q0 = p0; p0 = y0;
        q1 = p1; p1 = y1;
        q2 = p2; p2 = y2;
        q3 = p3; p3 = y3;
        const float a = y0 + 1.3f * y1 + 0.7f * y2 + 1.3f * y3, b = y0 + 0.7f * y1 + 1.3f * y2 + 0.7f * y3;
        const float ma = 1.0f + (a < 0.0f ? -a : a), mb = 1.0f + (b < 0.0f ? -b : b);
        l[i] = dry * l[i] + wet * a * enaga_reciprocal(ma);
        r[i] = dry * r[i] + wet * b * enaga_reciprocal(mb);
    }
    state[0] = p0; state[1] = q0; state[2] = p1; state[3] = q1;
    state[4] = p2; state[5] = q2; state[6] = p3; state[7] = q3;
    state[8] = last;
}

void cer_halo_in(const float *restrict x_l, const float *restrict x_r, const float *restrict t_l,
                 const float *restrict t_r, float in, float fb, float *restrict v_l, float *restrict v_r, int n) {
    for (int i = 0; i < n; i++) {
        v_l[i] = in * x_l[i] + fb * t_l[i];
        v_r[i] = in * x_r[i] + fb * t_r[i];
    }
}

void cer_halo_out(const float *restrict w_l, const float *restrict w_r, float *restrict l, float *restrict r, float mix,
                  int n) {
    for (int i = 0; i < n; i++) {
        float a = w_l[i], b = w_r[i];
        a = a > 1.5f ? 1.5f : a < -1.5f ? -1.5f : a;
        b = b > 1.5f ? 1.5f : b < -1.5f ? -1.5f : b;
        a -= a * a * a * (1.0f / 6.75f);
        b -= b * b * b * (1.0f / 6.75f);
        l[i] += (a - l[i]) * mix;
        r[i] += (b - r[i]) * mix;
    }
}

void cer_vowel(float *restrict l, float *restrict r, int n, const float *restrict k, float *restrict state, float dry,
               float wet) {
    const float b0 = k[0], a10 = k[1], a20 = k[2], b1 = k[3], a11 = k[4], a21 = k[5], b2 = k[6], a12 = k[7], a22 = k[8];
    for (int side = 0; side < 2; side++) {
        float *restrict x = side ? r : l;
        float *s = state + 12 * side;
        float x1 = s[0], x2 = s[1];
        float p0 = s[2], q0 = s[3], p1 = s[6], q1 = s[7], p2 = s[10], q2 = s[11];
        for (int i = 0; i < n; i++) {
            const float in = x[i], d = in - x2;
            const float y0 = b0 * d - a10 * p0 - a20 * q0;
            const float y1 = b1 * d - a11 * p1 - a21 * q1;
            const float y2 = b2 * d - a12 * p2 - a22 * q2;
            q0 = p0; p0 = y0;
            q1 = p1; p1 = y1;
            q2 = p2; p2 = y2;
            x2 = x1; x1 = in;
            x[i] = dry * in + wet * (y0 + y1 + y2 + 1e-18f);
        }
        s[0] = x1; s[1] = x2;
        s[2] = p0; s[3] = q0; s[6] = p1; s[7] = q1; s[10] = p2; s[11] = q2;
    }
}

void cer_ink_advect(const uint16_t *restrict field, uint16_t *restrict out, int y, const float *restrict row_x,
                    const float *restrict row_y, uint32_t keep) {
    const float fy = (float)y + 1024.5f, quarter[4] = {0.0f, 0.25f, 0.5f, 0.75f};
    for (int x = 0; x < 128; x++) {
        const int g = x >> 2;
        const float f = quarter[x & 3];
        const float vx = row_x[g] + (row_x[g + 1] - row_x[g]) * f, vy = row_y[g] + (row_y[g + 1] - row_y[g]) * f;
        const int from_x = (int)((float)x + 1024.5f - vx) & 127, from_y = (int)(fy - vy) & 127;   /* +1024: positive */
        out[x] = (uint16_t)(((uint32_t)field[from_y * 128 + from_x] * keep) >> 16);
    }
}

void cer_ink_whirl(float *restrict vx, float *restrict vy, float sx, float sy, float strength) {
    for (int gy = 0; gy < 33; gy++) {
        const float dy = (float)(gy * 4) - sy;
        float *restrict ox = vx + gy * 33, *restrict oy = vy + gy * 33;
        for (int gx = 0; gx < 33; gx++) {
            const float dx = (float)(gx * 4) - sx, f = strength * enaga_reciprocal(dx * dx + dy * dy + 120.0f);
            ox[gx] -= dy * f;
            oy[gx] += dx * f;
        }
    }
}

void cer_ink_show(const uint16_t *restrict field, uint8_t *restrict pixels, int n) {
    for (int i = 0; i < n; i++) pixels[i] = (uint8_t)(field[i] >> 12);
}

void cer_ink_turn(const uint16_t *restrict field, uint8_t *restrict row, int y, const uint8_t *restrict radius, float c,
                  float s, uint32_t groove, uint32_t edge) {
    const float dy = (float)y - 63.5f;
    const uint8_t *restrict rr = radius + (y < 64 ? 63 - y : y - 64) * 64;
    float px = 63.5f - 63.5f * c + dy * s + 1024.0f, py = 63.5f + 63.5f * s + dy * c + 1024.0f;   /* +1024: positive */
    for (int x = 0; x < 128; x++) {
        const uint32_t r = rr[x < 64 ? 63 - x : x - 64];
        uint32_t v = field[((int)py & 127) * 128 + ((int)px & 127)];
        v = r >= 63 ? (v * edge) >> 16 : v + (r & 1) * groove;
        row[x] = (uint8_t)((v > 65535 ? 65535 : v) >> 12);
        px += c;
        py -= s;
    }
}

float cer_peak2(const float *restrict l, const float *restrict r, int n) {
    float most = 0.0f;
    for (int i = 0; i < n; i++) {
        const float a = l[i] < 0 ? -l[i] : l[i], b = r[i] < 0 ? -r[i] : r[i];
        most = a > most ? a : most;
        most = b > most ? b : most;
    }
    return most;
}

void cer_tone_mix(const float *restrict wet, const float *restrict old, float s0, float inv, float mix,
                  float *restrict x, int n) {
    for (int i = 0; i < n; i++) {
        float g = (s0 - (float)i) * inv;
        g = g < 0.0f ? 0.0f : g;
        g = g > 1.0f ? 1.0f : g;
        const float w = wet[i] + (old[i] - wet[i]) * g;
        x[i] += (w - x[i]) * mix;
    }
}

void cer_grain_catch(int16_t *restrict ring, const float *restrict l, const float *restrict r, int n, float scale) {
    for (int i = 0; i < n; i++) {
        float a = l[i], b = r[i];
        a = a < -3.9999f ? -3.9999f : a > 3.9999f ? 3.9999f : a;
        b = b < -3.9999f ? -3.9999f : b > 3.9999f ? 3.9999f : b;
        ring[2 * i] = (int16_t)(int)(a * scale);
        ring[2 * i + 1] = (int16_t)(int)(b * scale);
    }
}

void cer_grain_play(const int16_t *restrict ring, int at, int len, int fade, float inv, float g, float *restrict l,
                    float *restrict r, int n) {
    for (int i = 0; i < n; i++) {
        const int k = at + i, to_end = len - 1 - k;
        const float in = fade > 0 && k < fade ? (float)k * inv : 1.0f;
        const float out = fade > 0 && to_end < fade ? (float)to_end * inv : 1.0f;
        const float gain = g * in * out;
        l[i] += gain * (float)ring[2 * k];
        r[i] += gain * (float)ring[2 * k + 1];
    }
}

void cer_settings(const int16_t *restrict values, const int8_t *restrict route, const int8_t *restrict depth,
                  const int8_t *restrict can, const float *restrict mod, const float *restrict lo,
                  const float *restrict hi, const float *restrict range, float *restrict v,
                  int16_t *restrict effective, int n) {
    for (int p = 0; p < n; p++) {
        const float x = (float)values[p];
        const int r = route[p];
        const int on = (r >= 0) & (r < 4) & (can[p] != 0);
        float y = x + mod[on ? r : 0] * (float)depth[p] * 0.01f * range[p] * 0.5f;
        y = y < lo[p] ? lo[p] : y;
        y = y > hi[p] ? hi[p] : y;
        const float out = on ? y : x;
        v[p] = out;
        effective[p] = (int16_t)(out + (out >= 0.0f ? 0.5f : -0.5f));
    }
}

/* HALO's 16-bit samples: a small float, its sign, 5 bits of exponent and 10 of mantissa, for magnitudes from 2^-28
 * (-168 dB) up to just under 4. Its error follows the signal (2^-10 of it at most, -60 dB, inside the tail's own
 * diffuse sound), so a quiet tail keeps fading where a 16-bit integer's fixed step would turn it to hiss or cut it off.
 * The mantissa is cut toward zero, never rounded up, and what is under 2^-28 is silence: in a loop that feeds back,
 * every tail dies out instead of circulating as its last few steps. The float's own bits, moved: the exponent
 * rebased from 99 (2^-28), the mantissa's top 10 bits. */
static inline uint16_t cer_to16(float v) {
    union { float f; uint32_t u; } x;
    x.f = v;
    const uint32_t sign = (x.u >> 16) & 0x8000u, e = (x.u >> 23) & 0xFFu;
    if (e < 99u) return 0;                                    /* under 2^-28: silence (signed zero, both 0) */
    if (e > 129u) return (uint16_t)(sign | 0x7FFFu);          /* 4 and over: held just under */
    return (uint16_t)(sign | ((e - 99u) << 10) | ((x.u >> 13) & 0x3FFu));
}
static inline float cer_from16(uint16_t c) {
    union { float f; uint32_t u; } x;
    const uint32_t m = c & 0x7FFFu;
    x.u = m ? ((uint32_t)(c & 0x8000u) << 16) | ((m >> 10) + 99u) << 23 | (m & 0x3FFu) << 13 : 0u;
    return x.f;
}

void cer_line_read16(const uint16_t *restrict line, uint32_t mask, uint32_t at, uint32_t back, float *restrict out,
                     int n) {
    for (int i = 0; i < n; i++) out[i] = cer_from16(line[(at + (uint32_t)i - back) & mask]);
}

void cer_line_write16(uint16_t *restrict line, uint32_t mask, uint32_t at, const float *restrict in, int n) {
    for (int i = 0; i < n; i++) line[(at + (uint32_t)i) & mask] = cer_to16(in[i]);
}

void cer_allpass16(uint16_t *restrict buf, uint32_t mask, uint32_t at, uint32_t back, float g, float *restrict x,
                   int n) {
    float d[64];   /* read first, then written (as cer_space_allpass) */
    if (n > 64) n = 64;
    for (int s = 0; s < n; s++) d[s] = cer_from16(buf[(at + (uint32_t)s - back) & mask]);
    for (int s = 0; s < n; s++) {
        const float v = x[s] + g * d[s];
        buf[(at + (uint32_t)s) & mask] = cer_to16(v);
        x[s] = d[s] - g * v;
    }
}
