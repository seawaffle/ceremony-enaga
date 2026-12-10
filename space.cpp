#include "space.hpp"

#include <new>

#include <enaga/abi.h>
#include <enaga/dsp.hpp>

#include "loops.h"

namespace ceremony {

namespace {

// The lines at SIZE 0.5 in steps (primes, spread for density), and the input diffusers'.
constexpr float kBase[Space::kLines] = {601, 709, 829, 953, 1069, 1201, 1367, 1531};
constexpr int kDiffuserLength[Space::kDiffusers] = {142, 379};
constexpr float kDiffuse = 0.6f;
constexpr float kGlide = 0.04f;     // steps a line's length moves a step while SIZE changes: a glide, not a click

}  // namespace

float Space::line_length(int line, float size) {
    return kBase[line] * (0.3f + 2.3f * size * size);   // 0.3-2.6 x: the longest, 3,981 steps, fits a line
}

bool Space::init() {
    if (!lines_) lines_ = new (std::nothrow) float[kLines * kLineStride];
    if (!diffusers_) diffusers_ = new (std::nothrow) float[kDiffusers * 2 * kDiffuserSize];
    if (!lines_ || !diffusers_) return false;
    for (int i = 0; i < kLines * kLineStride; i++) lines_[i] = 0.0f;
    for (int i = 0; i < kDiffusers * 2 * kDiffuserSize; i++) diffusers_[i] = 0.0f;
    at_ = diffuser_at_ = 0;
    for (float &d : damp_) d = 0.0f;
    phase_ = 0.0f;
    sum_l_ = sum_r_ = 0.0f;
    count_ = 0;
    prev_l_ = prev_r_ = cur_l_ = cur_r_ = 0.0f;
    prepare();
    changed_ = false;
    for (int i = 0; i < kLines; i++) length_[i] = target_[i];
    return true;
}

void Space::prepare() {
    const Settings &s = settings_;
    const float rate = enaga::dsp::clamp(s.rate, kMinRate, kMaxRate);
    inc_ = rate * (1.0f / 48000.0f);
    const float decay = s.decay_s < 0.05f ? 0.05f : s.decay_s;
    for (int i = 0; i < kLines; i++) {
        float len = line_length(i, enaga::dsp::clamp(s.size, 0.0f, 1.0f));
        if (len > float(kLineSize - 4)) len = float(kLineSize - 4);
        target_[i] = len;
        // -60 dB (2^-9.97) over decay seconds: a pass of len steps at this rate takes len / rate seconds.
        gain_[i] = enaga::dsp::exp2(-9.97f * len / (rate * decay));
    }
    // TONE: a one-pole lowpass in each line's loop, from about 600 Hz to open, at this rate.
    const float cutoff = 600.0f * enaga::dsp::exp2(enaga::dsp::clamp(s.tone, 0.0f, 1.0f) * 5.5f);
    const float w = cutoff / rate;
    damp_coeff_ = w >= 0.5f ? 1.0f : 1.0f - enaga::dsp::exp2(-9.0647f * w);   // 1 - e^(-2 pi w)
    if (s.freeze) {   // whole steps: between two, the interpolation would dull a loop that never ends
        for (int i = 0; i < kLines; i++) {
            target_[i] = float(int(length_[i] + 0.5f));
            gain_[i] = 1.0f;
        }
        damp_coeff_ = 1.0f;
    }
    // ERODE: none at 0, then levels from 2^15 (16 bits) down to 2^2 (3 bits) across -4..4, the lines' range.
    const float e = enaga::dsp::clamp(s.erode, 0.0f, 1.0f);
    erode_levels_ = e <= 0.0f ? 0.0f : enaga::dsp::exp2(float(15 - int(e * 13.0f + 0.5f))) * 0.25f;
}

void Space::set(const Settings &s) {
    const Settings &o = settings_;
    if (s.size != o.size || s.decay_s != o.decay_s || s.tone != o.tone || s.rate != o.rate || s.erode != o.erode ||
        s.freeze != o.freeze)
        changed_ = true;
    settings_ = s;
}

void Space::process(const float *in_l, const float *in_r, float *out_l, float *out_r, int n, float mix) {
    if (!lines_) return;
    if (changed_) { prepare(); changed_ = false; }   // nine exp2 and the lines' targets: only when a knob moved
    if (n > int(ENAGA_BLOCK_FRAMES)) n = int(ENAGA_BLOCK_FRAMES);
    // 1. The steps this block (the rate is constant within it, so where they fall is known up front), and each
    //    step's input: the average of the frames since the last step (a crude anti-alias), from running sums.
    int frame_step[ENAGA_BLOCK_FRAMES], end[64];
    float frame_phase[ENAGA_BLOCK_FRAMES], pre1_l[ENAGA_BLOCK_FRAMES + 1], pre1_r[ENAGA_BLOCK_FRAMES + 1];
    pre1_l[0] = pre1_r[0] = 0.0f;
    cer_space_in(in_l, in_r, n, phase_, inc_, frame_step, frame_phase, pre1_l + 1, pre1_r + 1);
    float step_l[kMaxSteps], step_r[kMaxSteps];
    const int steps = cer_space_steps(pre1_l, pre1_r, frame_step, n, end, step_l, step_r);   // <= 33 at 24 kHz
    if (steps > 0) {   // step 0 also takes what the last block left over
        const int count = end[0] + 1 + count_;
        const float k = 0.25f * enaga::dsp::reciprocal(float(count));
        step_l[0] = (pre1_l[end[0] + 1] + sum_l_) * k;
        step_r[0] = (pre1_r[end[0] + 1] + sum_r_) * k;
        sum_l_ = pre1_l[n] - pre1_l[end[steps - 1] + 1];
        sum_r_ = pre1_r[n] - pre1_r[end[steps - 1] + 1];
        count_ = n - 1 - end[steps - 1];
    } else {
        sum_l_ += pre1_l[n];
        sum_r_ += pre1_r[n];
        count_ += n;
    }
    phase_ = frame_phase[n - 1];

    // 2. The lines, a block of steps at once: read and mixed, then written back with the input.
    float ext_l[kMaxSteps + 2], ext_r[kMaxSteps + 2];   // the output steps: the two before this block, then its own
    ext_l[0] = prev_l_; ext_r[0] = prev_r_;
    ext_l[1] = cur_l_; ext_r[1] = cur_r_;
    if (steps > 0) {
        for (int d = 0; d < kDiffusers; d++) {
            float *buf = diffusers_ + d * 2 * kDiffuserSize;
            cer_space_allpass(buf, kDiffuserSize - 1, diffuser_at_, uint32_t(kDiffuserLength[d]), kDiffuse, step_l, steps);
            cer_space_allpass(buf + kDiffuserSize, kDiffuserSize - 1, diffuser_at_, uint32_t(kDiffuserLength[d]), kDiffuse,
                              step_r, steps);
        }
        diffuser_at_ += uint32_t(steps);
        if (settings_.freeze) for (int i = 0; i < steps; i++) step_l[i] = step_r[i] = 0.0f;
        uint32_t back[kLines];
        float frac[kLines], gain[kLines];
        for (int i = 0; i < kLines; i++) {
            length_[i] += enaga::dsp::clamp(target_[i] - length_[i], -kGlide * float(steps), kGlide * float(steps));
            const int whole = int(length_[i]);
            back[i] = uint32_t(whole);
            frac[i] = length_[i] - float(whole);
            gain[i] = 0.35355339f * gain_[i];   // the Hadamard's 1 / sqrt 8 with the decay
        }
        float h[kLines * kMaxSteps];
        cer_space_mix(lines_, kLineStride, kLineSize - 1, at_, back, frac, h, kMaxSteps, ext_l + 2, ext_r + 2, steps);
        cer_space_write(lines_, kLineStride, kLineSize - 1, at_, h, kMaxSteps, gain, step_l, step_r, damp_, damp_coeff_,
                        erode_levels_, steps);
        at_ += uint32_t(steps);
    }

    // 3. Back to 48 kHz: each frame between the last two steps done, held (HOLD 1) or interpolated, a step late.
    cer_space_out(ext_l, ext_r, frame_step, frame_phase, enaga::dsp::clamp(settings_.hold, 0.0f, 1.0f), mix * 0.5f,
                  out_l, out_r, n);
    prev_l_ = ext_l[steps]; prev_r_ = ext_r[steps];
    cur_l_ = ext_l[steps + 1]; cur_r_ = ext_r[steps + 1];
}

}  // namespace ceremony
