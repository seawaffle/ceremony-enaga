#include "visual.hpp"

#include <new>

#include <enaga/app.hpp>

#include "loops.h"
#include "perform.hpp"

namespace ceremony {

namespace {

constexpr int N = Visual::kSize;
constexpr float kTau = 6.2831853f;
constexpr int kCell = 4;                     // pixels between the currents' grid points

using enaga::dsp::clamp;
using enaga::dsp::exp2;
using enaga::dsp::reciprocal;

int wrap(int v) { return v & (N - 1); }

}  // namespace

bool Visual::init(uint32_t seed) {
    seed_ = seed ? seed : 1u;
    if (!field_) {
        field_ = new (std::nothrow) uint16_t[2 * N * N];
        if (!field_) return false;
        back_ = field_ + N * N;
    }
    clear();
    return true;
}

void Visual::clear() {
    if (field_) for (int i = 0; i < 2 * N * N; i++) field_[i] = 0;
    for (uint8_t &g : shown_) g = 0;
    ring_count_ = slip_count_ = band_count_ = 0;
    strip_y_ = -1;
}

float Visual::random() {
    seed_ ^= seed_ << 13;
    seed_ ^= seed_ >> 17;
    seed_ ^= seed_ << 5;
    return float(seed_ >> 8) * (1.0f / 16777216.0f);
}

// Where track t's current is: going slowly round the middle, near and far by turns.
void Visual::source(int t, float &x, float &y) const {
    const float a = angle_ + float(t) * (kTau / 8.0f);
    const float r = 26.0f + 18.0f * enaga::dsp::sin(angle_ * 0.7f + float(t));
    x = 64.0f + r * enaga::dsp::cos(a);
    y = 64.0f + r * enaga::dsp::sin(a);
}

void Visual::put(int x, int y, float v) {
    if (unsigned(x) >= unsigned(N) || unsigned(y) >= unsigned(N) || v <= 0.0f) return;
    uint16_t &f = field_[y * N + x];
    const int sum = int(f) + int(v * 65535.0f);
    f = uint16_t(sum > 65535 ? 65535 : sum);
}

void Visual::step(const Track *tracks, const Knobs &knobs, float dt, int dir) {
    const float frames = dt * 30.0f;              // the sketch's speeds were a 30th of a second's
    angle_ += float(dir) * dt * 0.08f;
    if (angle_ > 1000.0f || angle_ < -1000.0f) angle_ = 0.0f;
    const float stir = knobs.stir;

    // The currents on the grid: each track a whirl round its source, one way or the other, as strong as it is loud.
    for (int i = 0; i < kGrid * kGrid; i++) vx_[i] = vy_[i] = 0.0f;
    for (int t = 0; t < 8; t++) {
        const Track &tr = tracks[t];
        if (tr.level < 0.02f) continue;
        float sx, sy;
        source(t, sx, sy);
        const float strength = float(dir) * (t & 1 ? 1.0f : -1.0f) * tr.level * (0.4f + 3.0f * stir) * 60.0f * frames;
        cer_ink_whirl(vx_, vy_, sx, sy, strength);
    }

    // The ink carried along them (each pixel takes what was where the current brings it from), fading by TRAIL: a
    // half-life of 50 ms to 3 s.
    const float half = 0.05f + 3.0f * knobs.trail * knobs.trail;
    const uint32_t keep = uint32_t(65536.0f * exp2(-dt * reciprocal(half)));
    for (int y = 0; y < N; y++) {
        const int gy = y / kCell;
        const float fy = float(y % kCell) * (1.0f / kCell);
        const float *a = vx_ + gy * kGrid, *b = vy_ + gy * kGrid;
        float row_x[kGrid], row_y[kGrid];
        for (int g = 0; g < kGrid; g++) {
            row_x[g] = a[g] + (a[g + kGrid] - a[g]) * fy;
            row_y[g] = b[g] + (b[g + kGrid] - b[g]) * fy;
        }
        cer_ink_advect(field_, back_ + y * N, y, row_x, row_y, keep);
    }
    uint16_t *swap = field_;
    field_ = back_;
    back_ = swap;

    // What the tracks pour in: drones at their source (POUR: how much), dust about it, and a ring for each hit or new
    // segment (POUR up: fainter).
    const float pour = 2.0f * knobs.pour, splash = 1.5f - knobs.pour;
    for (int t = 0; t < 8; t++) {
        const Track &tr = tracks[t];
        float sx, sy;
        source(t, sx, sy);
        if (tr.level >= 0.02f && tr.drone && pour > 0.0f) {
            const int r = tr.halo ? 5 : 2;
            const float v = tr.level * 0.25f * pour * frames;
            for (int dy = -r; dy <= r; dy++)
                for (int dx = -r; dx <= r; dx++) {
                    if (dx * dx + dy * dy > r * r) continue;
                    const int x = int(sx) + dx, y = int(sy) + dy;
                    if (tr.crush) put(x & ~3, y & ~3, v * 0.5f);
                    else put(x, y, tr.halo ? v * 0.35f : v);
                }
        }
        if (tr.level >= 0.02f && tr.dust)
            for (int n = 0; n < 3; n++) put(int(sx + (random() - 0.5f) * 50.0f), int(sy + (random() - 0.5f) * 50.0f), tr.level * 0.8f);
        if ((tr.hit || tr.cross) && ring_count_ < kRings) {
            Ring &g = rings_[ring_count_++];
            g.x = sx; g.y = sy; g.r = 1.0f; g.life = 1.0f;
            g.v = tr.cross ? 1.0f : tr.level * 0.9f * splash;
            g.blocky = tr.crush; g.wide = tr.halo;
        }
    }
    for (int j = 0; j < ring_count_;) {
        Ring &g = rings_[j];
        g.r += dt * (25.0f + 40.0f * stir);
        g.life -= dt * 1.4f;
        if (g.life <= 0.0f) { g = rings_[--ring_count_]; continue; }
        int n = int(g.r * 6.0f);
        n = n < 12 ? 12 : n > 384 ? 384 : n;
        const float v = g.v * g.life * (g.wide ? 0.25f : 0.5f) * frames, step = kTau / float(n);
        const float turn_c = enaga::dsp::cos(step), turn_s = enaga::dsp::sin(step);
        float c = g.r, s = 0.0f;                 // round the ring by turning a point, not a sine and cosine a point
        for (int k = 0; k < n; k++) {
            int x = int(g.x + c), y = int(g.y + s);
            const float c2 = c * turn_c - s * turn_s;
            s = c * turn_s + s * turn_c;
            c = c2;
            if (g.blocky) { x &= ~3; y &= ~3; }
            put(x, y, v);
            if (g.wide) { put(x + 1, y, v * 0.8f); put(x, y + 1, v * 0.8f); }
        }
        j++;
    }
}

void Visual::frame(const Track *tracks, const Knobs &knobs, uint32_t held, const float *held_s, float dt, uint8_t *pixels) {
    if (!field_) {
        for (int i = 0; i < N * N; i++) pixels[i] = 0;
        return;
    }
    dt = clamp(dt, 0.0f, 0.1f);
    if (!((held >> kPfFreeze) & 1u)) {
        step(tracks, knobs, dt, (held >> kPfReverse) & 1u ? -1 : 1);
        cer_ink_show(field_, shown_, pixels, N * N);
    } else {
        for (int i = 0; i < N * N; i++) pixels[i] = shown_[i];
    }
    effects(tracks, knobs, held, held_s, pixels);
    frames_++;
}

// GLITCH's language on the picture: a hit tears a band sideways now and then (TEAR: how often and how far), a new
// segment always; and the PERFORM effects held.
void Visual::effects(const Track *tracks, const Knobs &knobs, uint32_t held, const float *held_s, uint8_t *px) {
    for (int t = 0; t < 8; t++) {
        const bool tear = tracks[t].cross || (tracks[t].hit && random() < knobs.tear * 0.5f);
        if (!tear || slip_count_ >= kSlips) continue;
        Slip &s = slips_[slip_count_++];
        s.y = int(random() * 120.0f);
        s.h = 2 + int(random() * 10.0f);
        s.dx = int((random() - 0.5f) * 2.0f * (4.0f + knobs.tear * 25.0f));
        s.life = 2 + int(random() * 4.0f);
    }
    if ((held >> kPfSkip) & 1u) {   // a band, caught as the pad went down, over and over below itself
        if (strip_y_ < 0) {
            strip_y_ = 20 + int(random() * 80.0f);
            strip_h_ = 6 + int(random() * 10.0f);
            for (int i = 0; i < strip_h_ * N; i++) strip_[i] = px[strip_y_ * N + i];
        }
        for (int r = 0; r < 4; r++) {
            const int y = strip_y_ + r * strip_h_;
            if (y + strip_h_ <= N) for (int i = 0; i < strip_h_ * N; i++) px[y * N + i] = strip_[i];
        }
    } else {
        strip_y_ = -1;
    }
    if ((held >> kPfPhase) & 1u) {   // the right half falling behind the left, further the longer it is held
        const int lag = 1 + int(held_s[kPfPhase] * 8.0f) % 24;
        for (int y = 0; y < N; y++) {
            uint8_t *row = px + y * N;
            for (int x = N - 1; x >= 64; x--) row[x] = uint8_t((row[x - lag] * 9 + row[x]) / 10);
        }
    }
    for (int j = 0; j < slip_count_;) {
        Slip &s = slips_[j];
        uint8_t row[N];
        for (int y = s.y; y < s.y + s.h && y < N; y++) {
            for (int x = 0; x < N; x++) row[x] = px[y * N + wrap(x - s.dx)];
            for (int x = 0; x < N; x++) px[y * N + x] = row[x];
        }
        if (--s.life <= 0) { s = slips_[--slip_count_]; continue; }
        j++;
    }
    if ((held >> kPfSeek) & 1u) {   // the picture jumping about
        if (frames_ % 6 == 0) {
            seek_x_ = int((random() - 0.5f) * 60.0f);
            seek_y_ = int((random() - 0.5f) * 60.0f);
        }
        static uint8_t copy[N * N];
        for (int i = 0; i < N * N; i++) copy[i] = px[i];
        for (int y = 0; y < N; y++)
            for (int x = 0; x < N; x++) px[y * N + x] = copy[wrap(y + seek_y_) * N + wrap(x + seek_x_)];
    }
    if ((held >> kPfDropout) & 1u) {   // bands gone black, new ones every tenth of a second
        if (frames_ % 3 == 0) {
            band_count_ = 1 + int(random() * 3.0f);
            for (int k = 0; k < band_count_; k++) {
                bands_[k][0] = int(random() * float(N));
                bands_[k][1] = 2 + int(random() * 14.0f);
                bands_[k][2] = random() < 0.5f;
            }
        }
        for (int k = 0; k < band_count_; k++)
            for (int a = bands_[k][0]; a < bands_[k][0] + bands_[k][1] && a < N; a++)
                for (int b = 0; b < N; b++) px[bands_[k][2] ? b * N + a : a * N + b] = 0;
    }
    if ((held >> kPfAge) & 1u) {   // fewer greys and more pixels worn away, the longer it is held
        const float age = held_s[kPfAge];
        const int levels = age > 4.66f ? 2 : 16 - int(age * 3.0f);
        const float wear = age * 0.12f > 0.7f ? 0.7f : age * 0.12f;
        for (int i = 0; i < N * N; i++) {
            int g = px[i] * levels / 16 * 16 / levels;
            if (random() < wear) g /= 5;
            px[i] = uint8_t(g > 15 ? 15 : g);
        }
    }
}

}  // namespace ceremony
