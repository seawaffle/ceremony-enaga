#include "modulation.hpp"

#include <enaga/abi.h>
#include <enaga/dsp.hpp>

namespace ceremony {

using namespace enaga::dsp;

namespace {

constexpr float kRate = float(ENAGA_SAMPLE_RATE);

// Scale degrees in semitones, as ceremony's quantizer lists them (0 Off is not used).
const int8_t kScaleDegrees[6][13] = {
    {-1},
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, -1},
    {0, 2, 4, 5, 7, 9, 11, -1},
    {0, 2, 3, 5, 7, 8, 10, -1},
    {0, 2, 4, 7, 9, -1},
    {0, 3, 5, 7, 10, -1},
};

float quantize(float v, int scale) {
    if (scale <= 0 || scale > 5) return v;
    float s = (v + 1.0f) * 0.5f * 12.0f;
    int best = 0;
    float best_d = 1e9f;
    for (const int8_t *d = kScaleDegrees[scale]; *d >= 0; d++) {
        float diff = s - float(*d);
        if (diff < 0) diff = -diff;
        if (diff < best_d) { best_d = diff; best = *d; }
    }
    return float(best) * (2.0f / 12.0f) - 1.0f;
}

float catmull_rom(const float *y, float t) {
    float a = -0.5f * y[0] + 1.5f * y[1] - 1.5f * y[2] + 0.5f * y[3];
    float b = y[0] - 2.5f * y[1] + 2.0f * y[2] - 0.5f * y[3];
    float c = -0.5f * y[0] + 0.5f * y[2];
    return ((a * t + b) * t + c) * t + y[1];
}

float fold(float x, float amount) {
    x *= 1.0f + 4.0f * amount;
    for (int i = 0; i < 8 && (x > 1.0f || x < -1.0f); i++) x = x > 1.0f ? 2.0f - x : -2.0f - x;
    return clamp(x, -1.0f, 1.0f);
}

float shape_value(int shape, float p, const float *drift) {
    switch (shape) {
    case kSine: return sin_turns(p);
    case kTriangle: {
        float t = 4.0f * p;
        return t < 1.0f ? t : t < 3.0f ? 2.0f - t : t - 4.0f;
    }
    case kSaw: return 2.0f * p - 1.0f;
    case kSquare: return p < 0.5f ? 1.0f : -1.0f;
    case kExpDecay: return 2.0f * exp(-4.0f * p) - 1.0f;
    default: return catmull_rom(drift, p);
    }
}

}  // namespace

float Modulators::random_bipolar() { return enaga_bipolar(enaga_xorshift(&random_)); }

void Modulators::reset(uint32_t seed) {
    random_ = seed ? seed : 1;
    for (Mod &m : mods_) {
        m = Mod{};
        for (float &d : m.drift) d = random_bipolar();
    }
}

void Modulators::restart() {
    for (Mod &m : mods_) {
        m.phase = 0;
        m.holding = false;
        m.fired = false;
        m.step = 0;
        m.value = m.from = m.target = m.steps[0];
        m.glide = m.glide_len = 0;
    }
}

void Modulators::regenerate(Mod &m, int seed) {
    uint32_t x = seed ? uint32_t(seed) : 0xACE1u;
    for (float &s : m.steps) s = float(enaga_xorshift(&x)) * (2.0f / 4294967295.0f) - 1.0f;
    m.seed = seed;
    m.step = 0;
    m.value = m.from = m.target = m.steps[0];
    m.glide = m.glide_len = 0;
}

void Modulators::trigger(int from, int self, const volatile int16_t (*p)[kModParamCount]) {
    for (int i = 0; i < kMods; i++) {
        const int f = p[i][kModFrom];
        if ((f ? f - 1 : self) == from) mods_[i].fired = true;
    }
}

void Modulators::turing_advance(Mod &m, const volatile int16_t *p, float rate_hz) {
    int length = p[kModLength];
    if (length < 2) length = 2;
    if (length > 16) length = 16;
    m.step = (m.step + 1) % length;
    if (enaga_unipolar(enaga_xorshift(&random_)) < float(p[kModProb]) * 0.01f)
        m.steps[m.step] = quantize(random_bipolar(), p[kModScale]);
    m.from = m.value;
    m.target = m.steps[m.step];
    float smooth = float(p[kModSmooth]) * 0.01f;
    m.glide = 0;
    m.glide_len = smooth > 0.001f ? smooth * kRate * reciprocal(rate_hz) : 0;
    if (m.glide_len <= 0) m.value = m.target;
}

void Modulators::step(const volatile int16_t (*p)[kModParamCount], uint32_t frames, float bpm, const float *rms,
                      float *out) {
    if (frames != env_frames_) {   // the envelope followers' coefficients, 20 ms up and 150 ms down
        env_frames_ = frames;
        const float blocks_per_second = kRate * reciprocal(float(frames));
        env_rise_ = exp(-reciprocal(0.020f * blocks_per_second));
        env_fall_ = exp(-reciprocal(0.150f * blocks_per_second));
    }
    for (int i = 0; i < kMods; i++) {
        Mod &m = mods_[i];
        const volatile int16_t *mp = p[i];
        const int type = mp[kModType], sync = mp[kModSync];
        bool fired = m.fired;
        m.fired = false;
        if (m.rate_value != mp[kModRate]) { m.rate_value = mp[kModRate]; m.rate_hz = mod_rate_hz(m.rate_value); }
        float rate = m.rate_hz;
        if (sync == kSyncTempo) rate = bpm * (1.0f / 60.0f) * reciprocal(kModDivQuarters[mp[kModDiv] & 7]);
        const float dphase = rate * float(frames) * (1.0f / kRate);
        float x = 0;

        if (type == kEnvFollow) {
            float level = rms[mp[kModSource] & 7];
            float a = level > m.env ? env_rise_ : env_fall_;
            m.env = a * m.env + (1.0f - a) * level;
            out[i] = clamp(m.env * 2.0f - 1.0f, -1.0f, 1.0f);
            continue;
        }

        if (type == kTuring) {
            if (m.seed != mp[kModSeed]) regenerate(m, mp[kModSeed]);
            if (sync == kSyncTrigger) {
                if (fired) turing_advance(m, mp, rate);
            } else {
                m.phase += dphase;
                if (m.phase >= 1.0f) {
                    m.phase -= float(floor_int(m.phase));
                    turing_advance(m, mp, rate);
                }
            }
            if (m.glide_len > 0) {
                m.glide += float(frames);
                float t = m.glide >= m.glide_len ? 1.0f : m.glide * reciprocal(m.glide_len);
                m.value = lerp(m.from, m.target, t);
                if (t >= 1.0f) m.glide_len = 0;
            }
            x = m.value;
        } else {    // Wave
            if (sync == kSyncTrigger) {
                if (fired) {
                    m.phase = 0;
                    m.holding = false;
                    for (float &d : m.drift) d = random_bipolar();
                }
                if (!m.holding) {
                    m.phase += dphase;
                    if (m.phase >= 1.0f) { m.phase = 1.0f; m.holding = true; }
                }
            } else {
                m.phase += dphase;
                if (m.phase >= 1.0f) {
                    m.phase -= float(floor_int(m.phase));
                    m.drift[0] = m.drift[1]; m.drift[1] = m.drift[2]; m.drift[2] = m.drift[3];
                    m.drift[3] = random_bipolar();
                }
            }
            float ph = m.phase;
            float w = float(mp[kModWarp]) * 0.01f;
            if (w < 0.499f || w > 0.501f) {
                w = clamp(w, 0.01f, 0.99f);
                ph = ph < w ? ph * reciprocal(w) * 0.5f : 0.5f + (ph - w) * reciprocal(1.0f - w) * 0.5f;
            }
            int shape = mp[kModShape];
            // A one-shot holding at p = 1 keeps its end value; periodic shapes want p in [0, 1).
            if (ph >= 1.0f && shape != kDrift && shape != kExpDecay) ph = 0.99999f;
            x = shape_value(shape, ph, m.drift);
            if (mp[kModFold] > 0) x = fold(x, float(mp[kModFold]) * 0.01f);
        }
        if (mp[kModRange]) x = (x + 1.0f) * 0.5f;
        out[i] = x;
    }
}

}  // namespace ceremony
