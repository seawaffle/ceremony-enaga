#include "insert.hpp"

#include <new>

#include <enaga/abi.h>

namespace ceremony {

namespace {

constexpr float kRate = 48000.0f;
constexpr uint32_t kMask = Insert::kRing - 1;
constexpr int kSwap = 2400;                  // TONE: 50 ms from one window to the next
constexpr int kEnough = 4096;                // frames a ring needs before a window is caught from it: 85 ms

// The modes of a free bar: what a glockenspiel's or a music box's are.
constexpr float kRatio[Insert::kPartials] = {1.0f, 2.756f, 5.404f, 8.933f};
constexpr float kShare[Insert::kPartials] = {1.0f, 0.55f, 0.3f, 0.15f};

using enaga::dsp::clamp;
using enaga::dsp::exp2;
using enaga::dsp::reciprocal;

// Step 0-`steps` of a major pentatonic over `low` Hz.
float pentatonic(float x, int steps, float low) {
    static const float kScale[5] = {0.0f, 2.0f, 4.0f, 7.0f, 9.0f};
    const int k = int(clamp(x, 0.0f, 1.0f) * float(steps) + 0.5f);
    return low * exp2(float(k / 5) + kScale[k % 5] * (1.0f / 12.0f));
}

float block_level(const float *l, const float *r, int n) {
    float most = 0.0f;
    for (int i = 0; i < n; i++) {
        const float a = l[i] < 0 ? -l[i] : l[i], b = r[i] < 0 ? -r[i] : r[i];
        most = a > most ? a : most;
        most = b > most ? b : most;
    }
    return most;
}

}  // namespace

float chime_hz(float a) { return pentatonic(a, 25, 110.0f); }
float chime_ring_s(float b) { return 0.1f * exp2(6.0f * b); }
float twin_drift(float a) { return 0.06f * a * a; }
float dust_rate(float a) { return exp2(8.644f * a); }
float tone_hz(float a) { return pentatonic(a, 15, 27.5f); }
float tone_hold_s(float b) { return b >= 0.995f ? 0.0f : 0.12f * exp2(6.06f * b); }

bool Insert::init(uint32_t seed) {
    start_seed_ = seed ? seed : 1u;
    if (!rings_) rings_ = new (std::nothrow) int16_t[2 * 2 * kRing];
    if (rings_) for (uint32_t i = 0; i < 4 * kRing; i++) rings_[i] = 0;
    reset();
    return rings_ != nullptr;
}

void Insert::reset() {
    seed_ = start_seed_;
    note_ = ring_s_ = -1.0f;
    for (float &x : chime_state_) x = 0.0f;
    level_ = tick_[0] = tick_[1] = to_tick_ = 0.0f;
    written_ = end_ = old_end_ = 0;
    sounding_ = -1;
    age_ = swap_ = filled_ = 0;
    caught_ = 0.0f;
    stale_ = due_ = first_ = false;
}

float Insert::random() {
    seed_ ^= seed_ << 13;
    seed_ ^= seed_ >> 17;
    seed_ ^= seed_ << 5;
    return float(seed_ >> 8) * (1.0f / 16777216.0f);
}

void Insert::before(int type, float a, float b, float mix, float *l, float *r, int n) {
    if (type != type_) {
        type_ = type;
        reset();
    }
    if (type == kInsertDust) dust(a, b, mix, l, r, n);
    else if (type == kInsertTone) tone(a, b, mix, l, r, n);
}

void Insert::after(int type, float a, float b, float mix, float *l, float *r, int n) {
    if (type != kInsertChime) return;
    const float hz = chime_hz(a), ring = chime_ring_s(b);
    if (hz != note_ || ring != ring_s_) {
        note_ = hz;
        ring_s_ = ring;
        for (int p = 0; p < kPartials; p++) {
            const float f = hz * kRatio[p];
            // The higher a partial, the sooner it is gone, as in metal. -60 dB is 2^-9.97.
            const float radius = exp2(-9.97f * (1.0f + float(p)) * reciprocal(ring * kRate));
            const bool heard = f < 16000.0f;
            const float half = enaga::dsp::sin(3.14159265f * f * (1.0f / kRate));   // cos w = 1 - 2 sin^2 (w / 2): the
            chime_a1_[p] = heard ? 2.0f * radius * (1.0f - 2.0f * half * half) : 0.0f;   // low notes stay in tune
            chime_a2_[p] = heard ? -radius * radius : 0.0f;
            // By the root of its bandwidth: what is struck into it is as loud however long it rings.
            chime_in_[p] = heard ? 2.2f * kShare[p] * enaga::dsp::sqrt(1.0f - radius * radius) : 0.0f;
        }
    }
    cer_chime(l, r, n, chime_a1_, chime_a2_, chime_in_, chime_state_, 1.0f - mix, mix);
}

void Insert::dust(float a, float b, float mix, float *l, float *r, int n) {
    const float now = block_level(l, r, n);
    level_ = now > level_ ? now : level_ + 0.02f * (now - level_);   // up at once, down over about 70 ms
    const float gap = kRate * reciprocal(dust_rate(a));
    // GRAIN: from dull thuds (2 ms) to ticks of a sample or two.
    const float keep = exp2(-reciprocal(1.0f + 60.0f * (1.0f - b) * (1.0f - b)));
    const float loud = 1.6f * mix * level_, hiss = 0.06f * mix * level_ * (0.3f + 0.7f * a);
    float yl = tick_[0], yr = tick_[1];
    uint32_t s = seed_;
    for (int i = 0; i < n; i++) {
        to_tick_ -= 1.0f;
        if (to_tick_ <= 0.0f) {
            seed_ = s;
            const float u = random(), size = u * u * u + 0.08f;   // mostly small, now and then a big one
            const float side = random(), sign = random() < 0.5f ? -1.0f : 1.0f;
            yl += loud * size * sign * (side < 0.5f ? 1.0f : 2.0f - 2.0f * side);
            yr += loud * size * sign * (side > 0.5f ? 1.0f : 2.0f * side);
            to_tick_ = gap * (0.1f + 1.8f * random());
            s = seed_;
        }
        s = s * 1664525u + 1013904223u;
        const float noise = float(int32_t(s)) * (1.0f / 2147483648.0f) * hiss;
        l[i] += yl + noise;
        r[i] += yr - noise;
        yl *= keep;
        yr *= keep;
    }
    seed_ = s ? s : 1u;
    tick_[0] = yl;
    tick_[1] = yr;
}

void Insert::tone(float a, float b, float mix, float *l, float *r, int n) {
    if (!rings_) return;
    const float now = block_level(l, r, n);
    level_ = now > level_ ? now : level_ + 0.03f * (now - level_);
    const int writing = sounding_ == 0 ? 1 : 0;
    cer_ring_write(rings_ + writing * 2 * int(kRing), kMask, written_, l, r, n);
    written_ += uint32_t(n);
    filled_ += filled_ < kEnough ? n : 0;

    // A new window when HOLD is up, if there is something to catch: between a sequence's hits the last one stays, and
    // what counts as something falls slowly, or one loud hit would keep the quieter ones out for good.
    const float hold = tone_hold_s(b);
    age_ += age_ < 1000000000 ? n : 0;
    if (stale_) { stale_ = false; due_ = true; filled_ = 0; caught_ = 0.0f; }   // and not one with the old in it
    const bool due = sounding_ < 0 || due_ || (hold > 0.0f && float(age_) >= hold * kRate);
    if (due) caught_ *= 0.997f;
    if (due && filled_ >= kEnough && swap_ <= 0 && level_ > 0.001f && level_ >= 0.4f * caught_) {
        swap_ = kSwap;
        for (int k = 0; k < 2; k++) old_heads_[k] = heads_[k];
        old_end_ = end_;
        end_ = written_;
        for (RingHead &h : heads_) { h = RingHead(); h.pos = end_ - uint32_t(kRate * reciprocal(tone_hz(a)) + 0.5f); }
        first_ = sounding_ < 0;
        sounding_ = writing;
        caught_ = level_;
        age_ = 0;
        due_ = false;
        filled_ = 0;
        written_ = old_end_;   // just past the old window, which still sounds for 50 ms: 110 ms before it is reached
    }
    if (sounding_ < 0) {
        for (int i = 0; i < n; i++) { l[i] *= 1.0f - mix; r[i] *= 1.0f - mix; }
        return;
    }
    const int loop = int(kRate * reciprocal(tone_hz(a)) + 0.5f);
    const int16_t *ring = rings_ + sounding_ * 2 * int(kRing), *other = rings_ + (1 - sounding_) * 2 * int(kRing);
    float *sides[2] = {l, r};
    for (int side = 0; side < 2; side++) {
        float wet[ENAGA_BLOCK_FRAMES], old[ENAGA_BLOCK_FRAMES];
        heads_[side].loop(ring, kMask, side, wet, n, end_, loop);
        if (swap_ > 0) {
            if (first_) for (int i = 0; i < n; i++) old[i] = 0.0f;
            else old_heads_[side].loop(other, kMask, side, old, n, old_end_, loop);
            for (int i = 0; i < n; i++) {
                const float g = clamp(float(swap_ - i) * (1.0f / float(kSwap)), 0.0f, 1.0f);
                wet[i] += (old[i] - wet[i]) * g;
            }
        }
        float *x = sides[side];
        for (int i = 0; i < n; i++) x[i] += (wet[i] - x[i]) * mix;
    }
    swap_ = swap_ > n ? swap_ - n : 0;
}

}  // namespace ceremony
