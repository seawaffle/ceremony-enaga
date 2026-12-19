/* The engine's inner loops, in loops.ti.c: plain C without branches so TI's cl6x can software-pipeline them
 * (GCC builds them when cl6x is not installed). Buffers are a block of mono float unless stated. */
#ifndef CEREMONY_LOOPS_H
#define CEREMONY_LOOPS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Reads `n` frames of 16-bit sample data from a segment of `len` frames (stereo: interleaved pairs), linear
 * interpolation, scaled to +-1, from *index stepping by rate, wrapping inside the segment. *index is left after
 * the last frame. */
void cer_play_stereo(const int16_t *base, uint32_t len, float *index, float rate, float *l, float *r, int n);
void cer_play_mono(const int16_t *base, uint32_t len, float *index, float rate, float *l, float *r, int n);

/* ceremony's sample-rate reducer on both channels; state[0..4] = counter, held l, held r, smoothed l, r. */
void cer_reduce(float *l, float *r, int n, float hold, float jitter, float k, float *state);

/* The crusher from a table of `size` + 1 values over -1..1 (in place); also clamps to +-1. */
// ceremony's crusher through its table for the bit depth: `size` + 1 int16 values over -1..1 (x 1/32767). int16,
// not float: the table is read at random each sample, and 16 KiB leaves half of L1D for the rest. (Computing the
// mu-law directly instead cost 33 cycles a sample, far more than the misses it saved: tools/profile.py.)
void cer_crush(float *b, int n, const int16_t *table, int size);

// ceremony's overdrive on both sides in one loop, in place: the clamp to +-1 (a no-op after the crusher), the
// waveshaper (drive a, gain d = 1 + 9a), then (tilt != 0) its tone tilt around 800 Hz, lp[2] the lowpass states.
// tests/test_kernels.cpp holds it to the three separate loops it replaced.
void cer_drive_stereo(float *l, float *r, int n, float a, float d, float makeup, int tilt, float c, float lo, float hi,
                      float *lp);
// Two biquads in series (direct form I, as enaga_biquad_step) on both sides in one loop, in place. state: 16
// floats, x1 x2 y1 y2 for the left's first and second stage, then the right's; k1, k2: b0 b1 b2 a1 a2 each.
void cer_biquad2_stereo(float *l, float *r, int n, const float *k1, const float *k2, float *state);
// The same with FILTER's BODY: the first stage's output through a soft clip before the second stage, and fed back
// into the first stage clipped, so its resonance rounds off and grows ragged instead of ringing clean. The clip:
// s(u) = u - u^3 / 6.75 on |u| <= 1.5 (1 beyond), of k y + c (k the drive, c a lean for uneven halves); out
// (s(k y + c) - fc) * norm, fc = s(c), norm = 1 / (k s'(c)), so small signals pass as they would without it.
void cer_biquad2_body_stereo(float *l, float *r, int n, const float *k1, const float *k2, float *state, float k,
                             float c, float fc, float norm);

/* Adds l * gain_l and r * gain_r (gains ramping by the steps each frame, from *gl, *gr, left at their final
 * values) into the mix and, scaled by the sends, the delay and reverb buses. Returns the sum of squares of the
 * output; *peak gets its largest magnitude. */
float cer_mix(const float *l, const float *r, int n, float *gl, float *gr, float step_l, float step_r, float send_d,
              float send_r, float *mix_l, float *mix_r, float *del_l, float *del_r, float *rev_l, float *rev_r,
              float *peak);

/* The track as cer_mix adds it (the same gains and steps, from gl, gr), times the transport fade gate[i], into
 * `stereo` as interleaved L R pairs: a track's post-fader signal for a USB output. */
void cer_stem(const float *l, const float *r, int n, float gl, float gr, float step_l, float step_r,
              const float *gate, float *stereo);

/* A DC blocker (one-pole high-pass near 38 Hz), in place; state[0..1] = last input, last output. */
void cer_dc_block(float *b, int n, float *state);

// The reverb's kernels (space.cpp), a block of steps at a time: every line and diffuser is longer than a block's
// steps, so what a block reads was written before it. `mask` is a power-of-two buffer's size - 1.
// One allpass in place over x[0..n): v = x + g * d, x = d - g * v, v written (d read `back` steps before).
void cer_space_allpass(float *buf, uint32_t mask, uint32_t at, uint32_t back, float g, float *x, int n);
// The reverb's input side for a block: frame i has done step[i] = floor(phase0 + (i + 1) inc) steps, phase[i] past
// the last; pre_l / pre_r are the input's running sums (pre[i] = in[0] + ... + in[i]; pass pre1 + 1).
void cer_space_in(const float *in_l, const float *in_r, int n, float phase0, float inc, int *step, float *phase,
                  float *pre_l, float *pre_r);
// The delay's (echo.cpp) kernels. Reads both lines (int16, x 16384; the right `size` values after the left's start) at
// d0 + dstep (i + 1) frames behind `at` + i, interpolated, times g0 + gstep (i + 1), into rl / rr, and adds mix x
// that to out_l / out_r.
void cer_echo_read(const int16_t *lines, int size, uint32_t mask, uint32_t at, float d0, float dstep, float g0,
                   float gstep, float mix, float *rl, float *rr, float *out_l, float *out_r, int n);
// A one-pole lowpass on both sides in place (state[2]).
void cer_echo_tone(float *l, float *r, int n, float coeff, float *state);
// LOSS on both sides in place: held at `inc` steps a frame (phase carried; returned), truncated towards zero to
// `levels` a unit. held[2]: the values held.
float cer_echo_hold(float *l, float *r, int n, float inc, float phase, float *held, float levels);
// Writes the input x in_gain + the loop x feedback (ping_pong: the input's mid into the left, the loop crossed)
// into the lines from `at`, clamped to +-2 and rounded.
void cer_echo_write(int16_t *line_l, int16_t *line_r, uint32_t mask, uint32_t at, const float *in_l, const float *in_r,
                    const float *loop_l, const float *loop_r, float feedback, float in_gain, int ping_pong, int n);
// Each output frame between two steps: ext[step[i]] and ext[step[i] + 1], held (hold 1) or interpolated by phase.
void cer_space_out(const float *ext_l, const float *ext_r, const int *step, const float *phase, float hold, float gain,
                   float *out_l, float *out_r, int n);
// Where each of the block's steps falls and its input: end[s] the frame step s is taken on (from step[], which
// rises by at most 1 a frame); out = the input's sum over (end[s - 1], end[s]] (pre1: running sums with pre1[0] = 0,
// pre1[i + 1] after frame i) x 0.25 / its frame count. Returns the steps. Step 0's sum leaves out what the last block
// left over: the caller adds it.
int cer_space_steps(const float *pre1_l, const float *pre1_r, const int *step, int n, int *end, float *out_l,
                    float *out_r);
// Reads the eight lines (each `size` floats from `lines`) at back[i] + frac[i] steps behind `at` for n steps, the
// left and right taps (even lines, odd lines) into tap_l / tap_r, and the lines through an 8-point Hadamard
// (unscaled) into h (8 rows of `stride`).
void cer_space_mix(const float *lines, int size, uint32_t mask, uint32_t at, const uint32_t *back, const float *frac,
                   float *h, int stride, float *tap_l, float *tap_r, int n);
// Writes h[i] x gain[i] + the input (even lines left, odd right) through each line's one-pole lowpass (state[i],
// coeff) into the eight lines from `at`; erode_levels > 0 truncates to that many levels a unit, towards zero.
void cer_space_write(float *lines, int size, uint32_t mask, uint32_t at, const float *h, int stride, const float *gain,
                     const float *in_l, const float *in_r, float *state, float coeff, float erode_levels, int n);

// The performance effects' ring (perform.cpp): L R pairs of int16, x 8192. Writes a block from frame `at`, clamped and
// rounded; returns its largest magnitude.
float cer_ring_write(int16_t *ring, uint32_t mask, uint32_t at, const float *l, const float *r, int n);
// Reads one side (`ring` + 0 or 1) from frame pos stepping dir (+-1), crossfaded from old_pos by a gain g0 + gstep i.
void cer_ring_read(const int16_t *ring, uint32_t mask, uint32_t pos, int dir, uint32_t old_pos, int old_dir, float g0,
                   float gstep, float *out, int n);

// The CHIME insert (insert.cpp): four resonators (a1, a2, gain each) struck by the change in the mid of l and r, spread
// a little across the sides, softly limited. state: y1 y2 each, then the last input. l, r become dry x themselves +
// wet x that.
void cer_chime(float *l, float *r, int n, const float *a1, const float *a2, const float *gain, float *state, float dry,
               float wet);

// The TONE insert (insert.cpp): the larger magnitude in l and r; and its output, x + (w - x) mix a side, w = wet +
// (old - wet) g, g = (s0 - i) inv held to 0..1 (the crossfade from the last window; old = wet and s0 = 0 when none).
float cer_peak2(const float *l, const float *r, int n);
void cer_tone_mix(const float *wet, const float *old, float s0, float inv, float mix, float *x, int n);

// The engine's settings for a track (Engine::settings_for), n parameters: v = the value, plus (when route is a
// modulator 0-3 and `can`) mod[route] x depth % of half the range, held to lo..hi; effective = v rounded.
void cer_settings(const int16_t *values, const int8_t *route, const int8_t *depth, const int8_t *can, const float *mod,
                  const float *lo, const float *hi, const float *range, float *v, int16_t *effective, int n);

// The HALO insert (insert.cpp): what goes into its diffusers, v = x in + t fb, a side each; and its output, x + (w - x)
// mix, w softly limited (a cubic from 1 up to 1.5, where it holds: a long blur on a loud drone can't run away).
void cer_halo_in(const float *x_l, const float *x_r, const float *t_l, const float *t_r, float in, float fb, float *v_l,
                 float *v_r, int n);
// HALO's lines, 16-bit to halve what eight HALOs keep (twice L2 as floats): each sample a small float, a sign, 5 bits
// of exponent and 10 of mantissa, from 2^-28 (-168 dB; under it, silence) to just under 4 (loops.ti.c). A line of
// mask + 1 (a power of two): reads n frames from `back` behind `at` into out; writes n from `at`. And a diffuser,
// cer_space_allpass's, on such a line.
void cer_line_read16(const uint16_t *line, uint32_t mask, uint32_t at, uint32_t back, float *out, int n);
void cer_line_write16(uint16_t *line, uint32_t mask, uint32_t at, const float *in, int n);
void cer_allpass16(uint16_t *buf, uint32_t mask, uint32_t at, uint32_t back, float g, float *x, int n);
void cer_halo_out(const float *w_l, const float *w_r, float *l, float *r, float mix, int n);

// The BOUNCE insert (insert.cpp): catch writes n frames into ring (stereo, interleaved) as int16, x held to +-3.9999
// times scale; play adds the caught frames from `at` of a bounce `len` long, x g, faded in and out over `fade` frames
// (inv = 1 / fade; none when fade is 0).
void cer_grain_catch(int16_t *ring, const float *l, const float *r, int n, float scale);
void cer_grain_play(const int16_t *ring, int at, int len, int fade, float inv, float g, float *l, float *r, int n);

// The VOWEL insert (insert.cpp): three band-passes in parallel on both sides, k = b0 a1 a2 each (b1 0, b2 -b0); state:
// 12 a side (left, right): x1 x2, then each formant's y1 y2 at 2, 6, 10; l, r become dry x themselves + wet x the sum.
void cer_vowel(float *l, float *r, int n, const float *k, float *state, float dry, float wet);

// The visualizer (visual.cpp): one row `y` of its ink carried along the currents. row_x / row_y: the currents at the
// row's 33 grid columns (a point every 4 pixels), in pixels; each pixel takes the ink from where its current, between
// the two columns about it, comes from (to the nearest pixel, wrapping round the 128 x 128 field), times keep / 65536.
// Adds one track's whirl to the visualizer's currents, on the 33 x 33 grid (a point every 4 pixels): round (sx, sy),
// strength / (d^2 + 120) a pixel away from it, at right angles to it.
void cer_ink_whirl(float *vx, float *vy, float sx, float sy, float strength);
// The ink as greys 0-15 (its top four bits).
void cer_ink_show(const uint16_t *field, uint8_t *pixels, int n);
// Row `y` of the ink as greys 0-15, the view turned by the angle whose cosine and sine are c and s (each pixel the
// ink's nearest to it, turned back about the middle). radius: a quarter of the screen's pixels' whole distances from
// the middle (64 x 64, from it outward). Every odd one gets `groove` more; from 63 out (past the disc) it is times
// edge / 65536. A row a call: a loop nested in another here becomes one the emulator cannot run.
void cer_ink_turn(const uint16_t *field, uint8_t *row, int y, const uint8_t *radius, float c, float s, uint32_t groove,
                  uint32_t edge);
void cer_ink_advect(const uint16_t *field, uint16_t *out, int y, const float *row_x, const float *row_y, uint32_t keep);

#ifdef __cplusplus
}
#endif

#endif
