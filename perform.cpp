#include "perform.hpp"

#include <new>

#include <enaga/abi.h>
#include <enaga/dsp.hpp>

#include "loops.h"

namespace ceremony {

const char *const kPerformNames[kPerformEffects] = {"SKIP", "REVERSE", "DROPOUT", "FREEZE", "SEEK", "PHASE", "AGE"};

namespace {

constexpr float kRate = 48000.0f;
constexpr uint32_t kMask = Perform::kSize - 1;
constexpr int kJumpFade = RingHead::kJumpFade;   // the effects' way in and out, too
constexpr float kLongest = 48000.0f;         // a loop's or a chunk's, frames: longer ones are halved until they fit
constexpr float kSeekBack = 96000.0f;        // SEEK's reach, 2 s

float fit(float frames) {
    while (frames > kLongest) frames *= 0.5f;
    return frames;
}

}  // namespace

int Perform::skip_step(float a) {
    if (a < 0.10f) return 0;
    if (a < 0.35f) return 1;
    if (a < 0.55f) return 2;
    if (a < 0.75f) return 3;
    const int k = int((a - 0.75f) * (20.0f / 0.25f));
    return 4 + (k > 20 ? 20 : k);
}

float Perform::skip_beats_at(int step, float *hz) {
    *hz = 0.0f;
    if (step < 4) return 1.0f / float(1 << step);
    // Twenty steps of a major pentatonic from A0, 27.5 Hz, so leaning in plays a scale and not a siren.
    static const float kScale[5] = {0.0f, 2.0f, 4.0f, 7.0f, 9.0f};
    const int k = step - 4;
    *hz = 27.5f * enaga::dsp::exp2(float(k / 5) + kScale[k % 5] * (1.0f / 12.0f));
    return 0.0f;
}

float Perform::skip_beats(float a, float *hz) { return skip_beats_at(skip_step(a), hz); }
int Perform::reverse_step(float a) { return a < 0.25f ? 0 : a < 0.5f ? 1 : a < 0.75f ? 2 : 3; }
int Perform::seek_step(float a) { return a < 0.25f ? 0 : a < 0.5f ? 1 : a < 0.75f ? 2 : 3; }
float Perform::reverse_beats(float a) { return 2.0f / float(1 << reverse_step(a)); }
float Perform::seek_beats(float a) { return 1.0f / float(1 << seek_step(a)); }

// The step for `amount`, but `last` kept until the amount is past the next one's edge by kStay (between tones, steps
// from `tones` on: kStayTone, under one tone's width, so a lean plays every note).
int Perform::stay(int last, float amount, int (*step)(float), int tones) {
    const int s = step(amount);
    if (last < 0 || s == last) return s;
    const float band = s >= tones && last >= tones ? kStayTone : kStay;
    if (s > last) { const int t = step(amount - band); return t > last ? t : last; }
    const int t = step(amount + band);
    return t < last ? t : last;
}

bool Perform::init() {
    if (!ring_) ring_ = new (std::nothrow) int16_t[2 * kSize];
    if (!ring_) return false;
    int16_t *const ring = ring_;
    *this = Perform();           // a fresh start on the same memory
    ring_ = ring;
    for (uint32_t i = 0; i < 2 * kSize; i++) ring_[i] = 0;
    return true;
}

float Perform::random() {
    seed_ ^= seed_ << 13;
    seed_ ^= seed_ >> 17;
    seed_ ^= seed_ << 5;
    return float(seed_ >> 8) * (1.0f / 16777216.0f);
}

void Perform::begin(int reader, float beat, const Settings &s) {
    reader_ = reader;
    end_ = at;
    countdown_ = 0;
    if (reader == kPfSkip || reader == kPfPhase) {
        const int step = skip_step_ >= 0 ? skip_step_ : skip_step(s.amount[kPfSkip]);
        float hz, beats = reader == kPfPhase ? 1.0f : skip_beats_at(step, &hz);
        const float length = beats > 0 ? fit(beats * beat) : kRate * enaga::dsp::reciprocal(hz);
        for (RingHead &h : heads_) h.jump(end_ - uint32_t(length + 0.5f), 1, wet_ > 0 ? kJumpFade : 0);
    }
}

void Perform::process(float *l, float *r, int n, const Settings &s) {
    if (!ring_) return;
    const float beat = s.beat < 1.0f ? 24000.0f : s.beat;
    skip_step_ = (s.held >> kPfSkip) & 1u ? stay(skip_step_, s.amount[kPfSkip], skip_step, 4) : -1;
    reverse_step_ = (s.held >> kPfReverse) & 1u ? stay(reverse_step_, s.amount[kPfReverse], reverse_step, 99) : -1;
    seek_step_ = (s.held >> kPfSeek) & 1u ? stay(seek_step_, s.amount[kPfSeek], seek_step, 99) : -1;
    if (s.reader >= 0 && s.reader != reader_) begin(s.reader, beat, s);
    if (s.reader < 0 && wet_ <= 0) reader_ = -1;

    // The ring, unless what is heard loops a piece of it.
    if (reader_ != kPfSkip && reader_ != kPfPhase) {
        const uint32_t from = at;
        const float peak = cer_ring_write(ring_, kMask, from, l, r, n);
        const uint32_t cell = (from >> 10) & (kCells - 1);
        int p = int(peak * 255.0f);
        if (p > 255) p = 255;
        if ((from & 1023u) == 0 || p > peaks[cell]) peaks[cell] = uint8_t(p);
        at = from + uint32_t(n);
    }

    if (reader_ >= 0) {
        float a[ENAGA_BLOCK_FRAMES], b[ENAGA_BLOCK_FRAMES];
        if (reader_ == kPfSkip) {
            float hz;
            const float beats = skip_beats_at(skip_step_ >= 0 ? skip_step_ : skip_step(s.amount[kPfSkip]), &hz);
            const int length = int((beats > 0 ? fit(beats * beat) : kRate * enaga::dsp::reciprocal(hz)) + 0.5f);
            heads_[0].loop(ring_, kMask, 0, a, n, end_, length);
            heads_[1].loop(ring_, kMask, 1, b, n, end_, length);
        } else if (reader_ == kPfPhase) {
            const float length = fit(beat), apart = s.amount[kPfPhase];   // the right up to 6 % shorter
            heads_[0].loop(ring_, kMask, 0, a, n, end_, int(length + 0.5f));
            heads_[1].loop(ring_, kMask, 1, b, n, end_, int(length * (1.0f - 0.002f - 0.058f * apart * apart) + 0.5f));
        } else {
            for (int i = 0; i < n;) {
                if (countdown_ <= 0) {
                    const uint32_t now = at - uint32_t(n) + uint32_t(i);
                    uint32_t to;
                    int dir = 1;
                    if (reader_ == kPfReverse) {
                        const int step = reverse_step_ >= 0 ? reverse_step_ : reverse_step(s.amount[kPfReverse]);
                        countdown_ = int(fit(2.0f / float(1 << step) * beat));
                        to = now - 1u;
                        dir = -1;
                    } else {
                        const int step = seek_step_ >= 0 ? seek_step_ : seek_step(s.amount[kPfSeek]);
                        countdown_ = int(fit(1.0f / float(1 << step) * beat));
                        const float sixteenth = beat * 0.25f;
                        const int places = int(kSeekBack * enaga::dsp::reciprocal(sixteenth));
                        to = now - uint32_t(float(1 + int(random() * float(places))) * sixteenth);
                    }
                    for (RingHead &h : heads_) h.jump(to, dir, wet_ > 0 ? kJumpFade : 0);
                }
                int m = n - i;
                if (countdown_ < m) m = countdown_;
                if (heads_[0].fade > 0 && heads_[0].fade < m) m = heads_[0].fade;
                heads_[0].run(ring_, kMask, 0, a + i, m);
                heads_[1].run(ring_, kMask, 1, b + i, m);
                countdown_ -= m;
                i += m;
            }
        }
        const float to = s.reader >= 0 ? 1.0f : 0.0f;
        for (int i = 0; i < n; i++) {
            if (wet_ < to) { wet_ += 1.0f / kJumpFade; if (wet_ > 1.0f) wet_ = 1.0f; }
            else if (wet_ > to) { wet_ -= 1.0f / kJumpFade; if (wet_ < 0.0f) wet_ = 0.0f; }
            l[i] += (a[i] - l[i]) * wet_;
            r[i] += (b[i] - r[i]) * wet_;
        }
        head[0] = heads_[0].pos;
        head[1] = heads_[1].pos;
    }
    reading = reader_ >= 0;

    // AGE: worn out in 16 s at 0, 1 s at 1; new again a quarter of a second after it is let go.
    if (s.held & (1u << kPfAge)) {
        if (wear_ <= 0.0f) {
            tone_[0] = held_[0] = l[0];
            tone_[1] = held_[1] = r[0];
        }
        wear_ += float(n) * (1.0f / (16.0f * kRate)) * enaga::dsp::exp2(4.0f * s.amount[kPfAge]);
        if (wear_ > 1.0f) wear_ = 1.0f;
    } else if (wear_ > 0.0f) {
        wear_ -= float(n) * (4.0f / kRate);
        if (wear_ < 0.0f) wear_ = 0.0f;
    }
    wear = wear_;
    if (wear_ > 0.0f) {   // duller, fewer samples a second (48 to 4 kHz), fewer bits (16 to 5)
        const float down = enaga::dsp::exp2(-3.6f * wear_);
        cer_echo_tone(l, r, n, 1.0f - enaga::dsp::exp2(-9.0647f * 0.5f * down), tone_);
        hold_phase_ = cer_echo_hold(l, r, n, down, hold_phase_, held_, enaga::dsp::exp2(15.0f - 11.0f * wear_));
    }

    // DROPOUT's holes, and from halfway AGE's own.
    const bool dropping = (s.held & (1u << kPfDropout)) != 0;
    float chance = dropping ? 0.1f + 0.85f * s.amount[kPfDropout] : 0.0f;
    const float worn = 0.8f * (wear_ - 0.5f);
    if (worn > chance) chance = worn;
    if (chance <= 0.0f && gate_ >= 1.0f) {
        gate_left_ = 0;
        gate_open_ = true;
        return;
    }
    if (gate_left_ <= 0) {
        gate_open_ = random() >= chance;
        gate_left_ = int((0.015f + 0.1f * random()) * kRate);
    }
    gate_left_ -= n;
    const float to = gate_open_ || chance <= 0.0f ? 1.0f : 0.0f, step = to > gate_ ? 1.0f / 48.0f : -1.0f / 48.0f;
    for (int i = 0; i < n; i++) {
        if (gate_ != to) {
            gate_ += step;
            if ((step > 0) == (gate_ > to)) gate_ = to;
        }
        l[i] *= gate_;
        r[i] *= gate_;
    }
}

}  // namespace ceremony
