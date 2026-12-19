#include "insert.hpp"

#include <new>

#include <enaga/abi.h>
#include <enaga/string.h>

namespace ceremony {

namespace {

constexpr float kRate = 48000.0f;
constexpr uint32_t kMask = Insert::kRing - 1;
constexpr int kSwap = 2400;                  // TONE: 50 ms from one window to the next
constexpr int kEnough = 4096;                // frames a ring needs before a window is caught from it: 85 ms

// HALO, a side's lines in TONE's memory: four diffusers (allpasses) and the loop's line, each a power of two. The left
// and right take other lengths (primes), so the two sides blur apart. Each reads `back` frames behind where it writes:
// at least a block, and a block short of its size.
constexpr uint32_t kHaloSizes[5] = {256, 512, 1024, 2048, 4096};
constexpr uint32_t kHaloSide = 256 + 512 + 1024 + 2048 + 4096;                 // samples a side: 7,936
// The lines are 16-bit, small floats (loops.h, cer_line_read16): up to 4, as the diffusers' sums can outgrow +-1.
constexpr uint32_t kHaloBack[2][5] = {{181, 431, 863, 1747, 3307}, {167, 443, 887, 1693, 3539}};
// Frames once round the loop, as the tail hears it: the lines' 6,650 (the sides' mean), and the diffusers holding the
// lows back longer than the highs (an allpass's delay at DC is (1 + g) / (1 - g) its length). Measured: the tail falls
// as fast as BLUR says from a third of the way on (tests/test_insert.cpp).
constexpr float kHaloLoop = 9500.0f;
constexpr float kHaloDiffuse = 0.6f;
static_assert(2 * kHaloSide * sizeof(int16_t) <= 2 * 2 * Insert::kRing * sizeof(int16_t), "HALO fits in TONE's rings");

// VOWEL: the formants of U O A E I (a man's voice, Hz), and how loud the second and third are against the first.
constexpr float kVowels[5][3] = {{300, 870, 2240}, {570, 840, 2410}, {730, 1090, 2440}, {530, 1840, 2480},
                                 {270, 2290, 3010}};
constexpr float kFormantGain[3] = {1.0f, 0.5f, 0.25f}, kFormantWidth[3] = {80.0f, 100.0f, 120.0f};   // Hz
constexpr float kVowelMakeup = 3.0f;         // a voice through three narrow bands is quieter than the track
// BOUNCE: the start caught (250 ms at most, in TONE's memory), how the train ends (gaps under 1 ms, or too quiet),
// and each bounce's fade in and out (a quarter of it, 0.7 ms at most).
constexpr uint32_t kGrainMax = 12000;
constexpr float kBuzzEnd = 48.0f, kQuietEnd = 0.03f;
constexpr int kGrainFade = 32;
constexpr float kGrainScale = 8192.0f;       // +-4 in 16 bits, as the rings
static_assert(2 * kGrainMax <= 2 * 2 * Insert::kRing, "BOUNCE fits in TONE's rings");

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

float block_level(const float *l, const float *r, int n) { return cer_peak2(l, r, n); }

}  // namespace

float chime_hz(float a) { return pentatonic(a, 25, 110.0f); }
float chime_ring_s(float b) { return 0.1f * exp2(6.0f * b); }
float twin_drift(float a) { return 0.06f * a * a; }
float dust_rate(float a) { return exp2(8.644f * a); }
float tone_hz(float a) { return pentatonic(a, 15, 27.5f); }
float tone_hold_s(float b) { return b >= 0.995f ? 0.0f : 0.12f * exp2(6.06f * b); }
float halo_blur_s(float a) { return 0.3f * exp2(5.0f * clamp(a, 0.0f, 1.0f)); }
float halo_soft_hz(float b) { return 12000.0f * exp2(-3.3219f * clamp(b, 0.0f, 1.0f)); }
float vowel_scale(float b) { return 0.7f * exp2(1.3626f * clamp(b, 0.0f, 1.0f)); }
float bounce_gap_s(float a) { return 0.03f * exp2(4.3219f * clamp(a, 0.0f, 1.0f)); }   // x 20
float bounce_ratio(float b) { return 0.9f - 0.4f * clamp(b, 0.0f, 1.0f); }
void vowel_formants(float a, float *hz) {
    const float x = clamp(a, 0.0f, 1.0f) * 4.0f;
    const int k = x >= 4.0f ? 3 : int(x);
    const float t = x - float(k);
    for (int f = 0; f < 3; f++) hz[f] = kVowels[k][f] + (kVowels[k + 1][f] - kVowels[k][f]) * t;
}

bool Insert::init(uint32_t seed) {
    start_seed_ = seed ? seed : 1u;
    if (!rings_) rings_ = new (std::nothrow) int16_t[2 * 2 * kRing];
    if (rings_) for (uint32_t i = 0; i < 4 * kRing; i++) rings_[i] = 0;
    reset();
    return rings_ != nullptr;
}

void Insert::reset() {
    halo_at_ = halo_fill_ = 0;               // its tail, gone (what is older than this, HALO reads as silence)
    halo_lp_[0] = halo_lp_[1] = 0.0f;
    vowel_a_ = vowel_b_ = -1.0f;
    for (float &x : vowel_state_) x = 0.0f;
    seed_ = start_seed_;
    note_ = ring_s_ = -1.0f;
    for (float &x : chime_state_) x = 0.0f;
    level_ = tick_[0] = tick_[1] = to_tick_ = 0.0f;
    written_ = end_ = old_end_ = 0;
    sounding_ = -1;
    age_ = swap_ = filled_ = 0;
    caught_ = 0.0f;
    stale_ = due_ = first_ = false;
    struck_ = bouncing_ = last_ = false;
    caught_frames_ = 0;
    grain_at_ = -1;
}

float Insert::random() {
    seed_ ^= seed_ << 13;
    seed_ ^= seed_ >> 17;
    seed_ ^= seed_ << 5;
    return float(seed_ >> 8) * (1.0f / 16777216.0f);
}

void Insert::before(int type, float a, float b, float mix, float *l, float *r, int n) {
    const bool struck = struck_;   // (this block's, kept through a change of type; only BOUNCE has a use for it)
    if (type != type_) {
        type_ = type;
        reset();
    }
    struck_ = struck && type == kInsertBounce;
    if (type == kInsertDust) dust(a, b, mix, l, r, n);
    else if (type == kInsertTone) tone(a, b, mix, l, r, n);
}

void Insert::after(int type, float a, float b, float mix, float *l, float *r, int n) {
    if (type == kInsertHalo) { halo(a, b, mix, l, r, n); return; }
    if (type == kInsertVowel) { vowel(a, b, mix, l, r, n); return; }
    if (type == kInsertBounce) { bounce(a, b, mix, l, r, n); return; }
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
            cer_tone_mix(wet, old, float(swap_), 1.0f / float(kSwap), mix, sides[side], n);
        } else {
            cer_tone_mix(wet, wet, 0.0f, 0.0f, mix, sides[side], n);
        }
    }
    swap_ = swap_ > n ? swap_ - n : 0;
}

// HALO: the track and the loop's tail go through four diffusers into the loop's line; its tail comes round once in
// about 140 ms, lowpassed (SOFT) and down by what makes BLUR's time to -60 dB. What goes in is scaled so a steady sound
// comes out about as loud however long the blur.
void Insert::halo(float a, float b, float mix, float *l, float *r, int n) {
    if (!rings_) return;
    uint16_t *mem = reinterpret_cast<uint16_t *>(rings_);
    const float fb = exp2(-9.97f * kHaloLoop * reciprocal(halo_blur_s(a) * kRate));
    const float in = enaga::dsp::sqrt(1.0f - fb * fb);
    const float coeff = 1.0f - exp2(-9.0647f * halo_soft_hz(b) * (1.0f / kRate));   // 1 - e^(-2 pi f / rate)
    float tail[2][ENAGA_BLOCK_FRAMES], v[2][ENAGA_BLOCK_FRAMES];
    const uint32_t at = halo_at_;
    if (halo_fill_ < kHaloSizes[4]) {   // since reset: what this block reads that wasn't written since, zeroed first
        for (int side = 0; side < 2; side++) {
            uint16_t *lines = mem + side * kHaloSide;
            for (int k = 0; k < 5; k++) {
                // The frames this block reads from behind `at` that nothing wrote since: one run, two if it wraps.
                // (Zeroed a sample at a time with a test on each, eight HALOs starting together cost a fifth of a
                // block on the emulator for their first 70 ms: from the top, every HALO starts again.)
                const uint32_t back = kHaloBack[side][k], size = kHaloSizes[k];
                const uint32_t unwritten = back > halo_fill_ ? back - halo_fill_ : 0u;
                const uint32_t count = unwritten < uint32_t(n) ? unwritten : uint32_t(n);
                const uint32_t from = (at - back) & (size - 1), first = count < size - from ? count : size - from;
                memset(lines + from, 0, first * sizeof *lines);
                memset(lines, 0, (count - first) * sizeof *lines);
                lines += size;
            }
        }
        halo_fill_ += uint32_t(n);
    }
    for (int side = 0; side < 2; side++)
        cer_line_read16(mem + side * kHaloSide + (kHaloSide - kHaloSizes[4]), kHaloSizes[4] - 1, at, kHaloBack[side][4],
                        tail[side], n);
    cer_echo_tone(tail[0], tail[1], n, coeff, halo_lp_);
    cer_halo_in(l, r, tail[0], tail[1], in, fb, v[0], v[1], n);
    for (int side = 0; side < 2; side++) {
        uint16_t *lines = mem + side * kHaloSide;
        for (int k = 0; k < 4; k++) {
            cer_allpass16(lines, kHaloSizes[k] - 1, at, kHaloBack[side][k], kHaloDiffuse, v[side], n);
            lines += kHaloSizes[k];
        }
        cer_line_write16(lines, kHaloSizes[4] - 1, at, v[side], n);
    }
    cer_halo_out(v[0], v[1], l, r, mix, n);
    halo_at_ = at + uint32_t(n);
}

// VOWEL: three band-passes side by side (0 dB at their peaks), each formant's width growing with SIZE as a mouth's do.
void Insert::vowel(float a, float b, float mix, float *l, float *r, int n) {
    if (a != vowel_a_ || b != vowel_b_) {
        vowel_a_ = a;
        vowel_b_ = b;
        float hz[3];
        vowel_formants(a, hz);
        const float scale = vowel_scale(b);
        for (int f = 0; f < 3; f++) {
            const float fr = clamp(hz[f] * scale, 50.0f, 16000.0f);
            const float half = enaga::dsp::sin(3.14159265f * fr * (1.0f / kRate));   // sin(w / 2)
            const float sin_w = 2.0f * half * enaga::dsp::sqrt(1.0f - half * half), cos_w = 1.0f - 2.0f * half * half;
            const float alpha = sin_w * kFormantWidth[f] * scale * reciprocal(2.0f * fr);
            const float norm = reciprocal(1.0f + alpha);
            vowel_k_[3 * f] = kVowelMakeup * kFormantGain[f] * alpha * norm;
            vowel_k_[3 * f + 1] = -2.0f * cos_w * norm;
            vowel_k_[3 * f + 2] = (1.0f - alpha) * norm;
        }
    }
    cer_vowel(l, r, n, vowel_k_, vowel_state_, 1.0f - mix, mix);
}

// BOUNCE. Struck while no train runs: the start is caught from this block on, and comes back GAP later, then again
// and again, each gap GRAVITY's ratio of the last and each bounce kBounceLoss as loud, each as long as the gap after
// it (so one at a time), until the gaps are under a millisecond (a buzz) or it is too quiet. Added to the track at MIX.
void Insert::bounce(float a, float b, float mix, float *l, float *r, int n) {
    if (struck_ && !bouncing_) {
        bouncing_ = true;
        last_ = false;
        caught_frames_ = 0;
        gap_ = wait_ = bounce_gap_s(a) * kRate;
        loud_ = kBounceLoss;
        grain_at_ = -1;
    }
    struck_ = false;
    if (!bouncing_ || !rings_) return;
    const float ratio = bounce_ratio(b);
    if (caught_frames_ < kGrainMax) {   // the block's dry frames first: a bounce sounds only frames caught before it
        const int m = kGrainMax - caught_frames_ < uint32_t(n) ? int(kGrainMax - caught_frames_) : n;
        cer_grain_catch(rings_ + 2 * caught_frames_, l, r, m, kGrainScale);
        caught_frames_ += uint32_t(m);
    }
    // In runs: a frame that may start the next bounce, then the frames after it that can't. Each frame takes one
    // from the wait; the one that would take it to 0 or under starts a bounce instead.
    for (int i = 0; i < n;) {
        if (!last_) {
            if (wait_ <= 1.0f) {
                gap_ *= ratio;
                wait_ = gap_;
                grain_len_ = int(gap_);
                if (uint32_t(grain_len_) > caught_frames_) grain_len_ = int(caught_frames_);
                grain_at_ = 0;
                grain_loud_ = loud_;
                loud_ *= kBounceLoss;
                last_ = gap_ < kBuzzEnd || loud_ < kQuietEnd;
            } else {
                wait_ -= 1.0f;
            }
        }
        int m = n - i;
        if (!last_) {   // frames after this one that start nothing: ceil(wait) - 1 (wait > 0 here)
            int after = int(wait_);
            if (float(after) == wait_) after--;
            if (after + 1 < m) m = after + 1;
            wait_ -= float(m - 1);   // exact: whole frames off a wait under 2^24
        }
        if (grain_at_ >= 0) {
            const int left = grain_len_ - grain_at_, p = left < m ? left : m;
            const int fade = grain_len_ / 4 < kGrainFade ? grain_len_ / 4 : kGrainFade;
            const float g = grain_loud_ * mix * (1.0f / kGrainScale);
            cer_grain_play(rings_, grain_at_, grain_len_, fade, fade > 0 ? reciprocal(float(fade)) : 0.0f, g, l + i,
                           r + i, p);
            grain_at_ += p;
            if (grain_at_ >= grain_len_) {
                grain_at_ = -1;
                if (last_) { bouncing_ = false; return; }
            }
        }
        i += m;
    }
}

}  // namespace ceremony
