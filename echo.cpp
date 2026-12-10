#include "echo.hpp"

#include <new>

#include <enaga/abi.h>
#include <enaga/dsp.hpp>

#include "loops.h"

namespace ceremony {

namespace {

constexpr int kSmearLength[Echo::kSmearers] = {113, 337};
constexpr float kRate = 48000.0f;
constexpr float kGlide = 0.0315f;            // a block's share of the gap to the new time: Enaga's 0.0005 a frame
constexpr float kWowFrames = 240.0f;         // WOBBLE 100: wow up to 5 ms either way
constexpr float kFlutterFrames = 9.0f;       //   and flutter 0.19 ms at 6.3 Hz
constexpr float kFlutterStep = 6.2831853f * 6.3f * 64.0f / kRate;
enum { kPlay, kDrop, kStutter };

}  // namespace

float Echo::fit(float seconds) {
    while (seconds * kRate > kMaxDelay) seconds *= 0.5f;
    return seconds;
}

bool Echo::init() {
    if (!lines_) lines_ = new (std::nothrow) int16_t[kRightAt + kSize];
    if (!smear_) smear_ = new (std::nothrow) float[kSmearers * 2 * kSmearSize];
    if (!lines_ || !smear_) return false;
    for (int i = 0; i < kRightAt + kSize; i++) lines_[i] = 0;
    for (int i = 0; i < kSmearers * 2 * kSmearSize; i++) smear_[i] = 0.0f;
    at_ = smear_at_ = 0;
    tone_[0] = tone_[1] = held_[0] = held_[1] = 0.0f;
    hold_phase_ = 0.0f;
    seed_ = 0x2545F491u;
    wow_ = wow_target_ = wow_timer_ = flutter_phase_ = wobble_now_ = 0.0f;
    chunk_left_ = 0;
    mode_ = next_mode_ = kPlay;
    offset_ = 0.0f;
    gain_ = 1.0f;
    prepare();
    changed_ = false;
    current_ = target_;
    snap_ = true;
    return true;
}

void Echo::set(const Settings &s) {
    const Settings &o = settings_;
    if (s.seconds != o.seconds || s.feedback != o.feedback || s.tone != o.tone || s.loss != o.loss ||
        s.smear != o.smear || s.freeze != o.freeze)
        changed_ = true;
    settings_ = s;
}

void Echo::prepare() {
    const Settings &s = settings_;
    target_ = enaga::dsp::clamp(s.seconds * kRate, 480.0f, kMaxDelay);
    feedback_ = s.freeze ? 1.0f : enaga::dsp::clamp(s.feedback, 0.0f, 0.95f);
    const float loss = enaga::dsp::clamp(s.loss, 0.0f, 1.0f), tone = enaga::dsp::clamp(s.tone, 0.0f, 1.0f);
    // TONE as Enaga's (800 Hz - 16 kHz), LOSS darkening it up to two octaves more.
    const float cutoff = (800.0f + 15200.0f * tone * tone) * enaga::dsp::exp2(-2.0f * loss);
    tone_coeff_ = 1.0f - enaga::dsp::exp2(-9.0647f * cutoff / kRate);
    if (s.freeze && loss <= 0.0f) tone_coeff_ = 1.0f;   // frozen, TONE would dull the loop away: only the WEAR does
    // LOSS: each pass held at 48 kHz down to 4 kHz, truncated from 16 bits down to 5 (levels in -1..1).
    hold_inc_ = enaga::dsp::exp2(-3.6f * loss);
    hold_levels_ = loss <= 0.0f ? 0.0f : enaga::dsp::exp2(float(15 - int(loss * 11.0f + 0.5f)));
    smear_g_ = 0.75f * enaga::dsp::clamp(s.smear, 0.0f, 1.0f);
    if (snap_) current_ = target_;
}

float Echo::random() {
    seed_ ^= seed_ << 13;
    seed_ ^= seed_ >> 17;
    seed_ ^= seed_ << 5;
    return float(seed_ >> 8) * (1.0f / 16777216.0f);
}

void Echo::next_chunk() {
    // SKIP 100: three chunks in five skipped, half dropped, half stuttered.
    const float skip = enaga::dsp::clamp(settings_.skip, 0.0f, 1.0f);
    const float p = 0.6f * skip * enaga::dsp::sqrt(skip);
    const float r = random();
    next_mode_ = r >= p ? kPlay : r < 0.5f * p ? kDrop : kStutter;
    next_blocks_ = 16 + int(random() * 32.0f);   // 21-64 ms
}

void Echo::process(const float *in_l, const float *in_r, float *out_l, float *out_r, int n, float mix) {
    if (!lines_) return;
    if (changed_) { prepare(); changed_ = false; }
    snap_ = false;
    if (n > int(ENAGA_BLOCK_FRAMES)) n = int(ENAGA_BLOCK_FRAMES);
    const Settings &s = settings_;

    // The read point this block, from where it was to where it is going: time gliding, wobble moving.
    const float wobble = enaga::dsp::clamp(s.wobble, 0.0f, 1.0f), depth = wobble * wobble;
    wow_timer_ -= 1.0f;
    if (wow_timer_ <= 0.0f) {   // a new place to drift to every 0.3-1.2 s
        wow_target_ = 2.0f * random() - 1.0f;
        wow_timer_ = 225.0f + random() * 675.0f;
    }
    wow_ += 0.002f * (wow_target_ - wow_);   // at most ~1.5 % pitch a pass at WOBBLE 100
    flutter_phase_ += kFlutterStep * (0.9f + 0.2f * random());
    if (flutter_phase_ > 6.2831853f) flutter_phase_ -= 6.2831853f;
    const float wobble_to = depth * (kWowFrames * wow_ + kFlutterFrames * enaga::dsp::sin(flutter_phase_));
    const float from = current_ + wobble_now_ + offset_;
    current_ += kGlide * (target_ - current_);

    // SKIP: chunks of whole blocks; the gain falls to 0 over the last block before a change and rises over the
    // first after, so jumps of the read point are silent.
    float gain_from = gain_, gain_to = 1.0f;
    const bool skipping = s.skip > 0.0f || mode_ != kPlay;
    if (skipping) {
        if (chunk_left_ <= 0) {
            const int last_blocks = chunk_blocks_;
            mode_ = next_mode_;
            chunk_blocks_ = chunk_left_ = next_blocks_;
            offset_ = mode_ == kStutter ? float(last_blocks * 64) : 0.0f;   // replays the chunk just played
            next_chunk();
        }
        chunk_left_--;
        const bool changing = chunk_left_ == 0 && (next_mode_ != kPlay || mode_ != kPlay);
        gain_to = mode_ == kDrop || changing ? 0.0f : 1.0f;
    } else {
        offset_ = 0.0f;
    }
    gain_ = gain_to;
    wobble_now_ = wobble_to;
    const float to = current_ + wobble_now_ + offset_;
    const float jump = skipping && gain_from == 0.0f ? to - from : 0.0f;   // after a silent jump: no glide across it
    const float inv_n = 1.0f / float(n);
    float read_l[ENAGA_BLOCK_FRAMES], read_r[ENAGA_BLOCK_FRAMES];
    const float d0 = from + jump, dstep = (to - d0) * inv_n, g_step = (gain_to - gain_from) * inv_n;
    // The echoes as read go out before this pass's wear.
    cer_echo_read(lines_, kRightAt, kSize - 1, at_, d0, dstep, gain_from, g_step, mix, read_l, read_r, out_l, out_r, n);

    // The loop: tone, LOSS, SMEAR, then back in with the input.
    cer_echo_tone(read_l, read_r, n, tone_coeff_, tone_);
    if (hold_levels_ > 0.0f) hold_phase_ = cer_echo_hold(read_l, read_r, n, hold_inc_, hold_phase_, held_, hold_levels_);
    if (smear_g_ > 0.0f) {
        for (int k = 0; k < kSmearers; k++) {
            float *buf = smear_ + k * 2 * kSmearSize;
            cer_space_allpass(buf, kSmearSize - 1, smear_at_, uint32_t(kSmearLength[k]), smear_g_, read_l, n);
            cer_space_allpass(buf + kSmearSize, kSmearSize - 1, smear_at_, uint32_t(kSmearLength[k]), smear_g_, read_r,
                              n);
        }
        smear_at_ += uint32_t(n);
    }
    cer_echo_write(lines_, lines_ + kRightAt, kSize - 1, at_, in_l, in_r, read_l, read_r, feedback_, s.freeze ? 0.0f : 1.0f,
                   s.ping_pong, n);
    at_ += uint32_t(n);
}

}  // namespace ceremony
