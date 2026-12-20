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
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++) {
            const float fx = float(x) + 0.5f, fy = float(y) + 0.5f;
            radius_[y * 64 + x] = uint8_t(enaga::dsp::sqrt(fx * fx + fy * fy));
        }
    clear();
    return true;
}

void Visual::clear() {
    if (field_) for (int i = 0; i < 2 * N * N; i++) field_[i] = 0;
    ring_count_ = drop_count_ = band_count_ = 0;
    strip_y_ = -1;
}

float Visual::random() {
    seed_ ^= seed_ << 13;
    seed_ ^= seed_ >> 17;
    seed_ ^= seed_ << 5;
    return float(seed_ >> 8) * (1.0f / 16777216.0f);
}

// Where track t's current is: going slowly round the middle, near and far by turns; with LATHE, drawn towards its
// needle, at its own radius on the line to the top of the screen as the view turns.
void Visual::source(int t, float &x, float &y) const {
    const float a = angle_ + float(t) * (kTau / 8.0f);
    const float r = 26.0f + 18.0f * enaga::dsp::sin(angle_ * 0.7f + float(t));
    x = 64.0f + r * enaga::dsp::cos(a);
    y = 64.0f + r * enaga::dsp::sin(a);
    if (lathe_ > 0.0f) {
        const float na = -0.25f * kTau - spin_, nr = 12.0f + 6.6f * float(t);
        x += (64.0f + nr * enaga::dsp::cos(na) - x) * lathe_;
        y += (64.0f + nr * enaga::dsp::sin(na) - y) * lathe_;
    }
}

void Visual::put(int x, int y, float v) {
    if (unsigned(x) >= unsigned(N) || unsigned(y) >= unsigned(N) || v <= 0.0f) return;
    uint16_t &f = field_[y * N + x];
    const int sum = int(f) + int(v * 65535.0f);
    f = uint16_t(sum > 65535 ? 65535 : sum);
}

// One step of a marbling drop: a point d pixels from the middle goes out to sqrt(d^2 + area), and the middle takes the
// drop's tone. Only where that moves the ink half a pixel or more; `back_` (written whole by the next step) holds the
// ink as it was.
void Visual::push(const Drop &d) {
    const float reach = enaga::dsp::sqrt(d.area * float(d.steps + 1)) + d.area;
    const int x0 = int(clamp(d.x - reach, 0.0f, float(N - 1))), x1 = int(clamp(d.x + reach, 0.0f, float(N - 1)));
    const int y0 = int(clamp(d.y - reach, 0.0f, float(N - 1))), y1 = int(clamp(d.y + reach, 0.0f, float(N - 1)));
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) back_[y * N + x] = field_[y * N + x];
    auto at = [this](int x, int y) {
        return float(back_[(y < 0 ? 0 : y > N - 1 ? N - 1 : y) * N + (x < 0 ? 0 : x > N - 1 ? N - 1 : x)]);
    };
    for (int y = y0; y <= y1; y++) {
        const float dy = float(y) - d.y;
        for (int x = x0; x <= x1; x++) {
            const float dx = float(x) - d.x, d2 = dx * dx + dy * dy;
            if (d2 <= d.area) {
                field_[y * N + x] = d.tone;
                continue;
            }
            const float s = enaga::dsp::sqrt(1.0f - d.area * reciprocal(d2)), px = d.x + dx * s, py = d.y + dy * s;
            const int ix = int(px + 1.0f) - 1, iy = int(py + 1.0f) - 1;   // floor, from -1 up
            const float fx = px - float(ix), fy = py - float(iy);
            const float top = at(ix, iy) + (at(ix + 1, iy) - at(ix, iy)) * fx;
            const float bottom = at(ix, iy + 1) + (at(ix + 1, iy + 1) - at(ix, iy + 1)) * fx;
            field_[y * N + x] = uint16_t(top + (bottom - top) * fy);
        }
    }
}

void Visual::step(const Track *tracks, const Knobs &knobs, float dt, int dir) {
    const float frames = dt * 30.0f;              // the sketch's speeds were a 30th of a second's
    angle_ += float(dir) * dt * 0.08f;
    if (angle_ > 1000.0f || angle_ < -1000.0f) angle_ = 0.0f;
    lathe_ = clamp(knobs.lathe, 0.0f, 1.0f);
    spin_ += float(dir) * lathe_ * 0.035f * frames;
    if (spin_ > kTau) spin_ -= kTau;
    if (spin_ < -kTau) spin_ += kTau;
    const float stir = knobs.stir;

    // The currents on the grid: each track a whirl round its source, one way or the other, as strong as it is loud
    // (with LATHE, the water stills as the disc turns).
    for (int i = 0; i < kGrid * kGrid; i++) vx_[i] = vy_[i] = 0.0f;
    for (int t = 0; t < 8; t++) {
        const Track &tr = tracks[t];
        if (tr.level < 0.02f) continue;
        float sx, sy;
        source(t, sx, sy);
        const float strength = float(dir) * (t & 1 ? 1.0f : -1.0f) * tr.level * (0.4f + 3.0f * stir) * 60.0f * frames
                             * (1.0f - 0.9f * lathe_);
        cer_ink_whirl(vx_, vy_, sx, sy, strength);
    }

    // The ink carried along them (each pixel takes what was where the current brings it from), fading by TRAIL: a
    // half-life of 50 ms to 3 s; with LATHE, up to 14 times longer, so the grooves keep a few turns.
    const float half = 0.05f + 3.0f * knobs.trail * knobs.trail;
    const uint32_t keep = uint32_t(65536.0f * exp2(-dt * reciprocal(half) * (1.0f - 0.93f * lathe_)));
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
    // segment (POUR up: fainter). With LATHE every track cuts its level where its needle is, and the rings give way to
    // marbling drops, ink and clear water by turns.
    const float pour = 2.0f * knobs.pour, splash = 1.5f - knobs.pour;
    for (int t = 0; t < 8; t++) {
        const Track &tr = tracks[t];
        float sx, sy;
        source(t, sx, sy);
        if (tr.level >= 0.02f && tr.drone && pour > 0.0f) {
            const int r = 2 + int(3.0f * tr.halo + 0.5f);   // HALO: wider and fainter, as far as its MIX
            const float v = tr.level * 0.25f * pour * frames;
            for (int dy = -r; dy <= r; dy++)
                for (int dx = -r; dx <= r; dx++) {
                    if (dx * dx + dy * dy > r * r) continue;
                    const int x = int(sx) + dx, y = int(sy) + dy;
                    if (tr.crush) put(x & ~3, y & ~3, v * 0.5f);
                    else put(x, y, v * (1.0f - 0.65f * tr.halo));
                }
        }
        if (tr.level >= 0.02f && lathe_ > 0.01f) {
            const float v = tr.level * 0.5f * lathe_ * frames;
            put(int(sx), int(sy), v);
            put(int(sx + 0.5f), int(sy + 0.5f), v * 0.5f);
        }
        if (tr.level >= 0.02f && tr.dust > 0.0f)   // DUST: up to three specks a frame, as many as its MIX
            for (int n = 0; n < 3; n++) if (random() < tr.dust) put(int(sx + (random() - 0.5f) * 50.0f), int(sy + (random() - 0.5f) * 50.0f), tr.level * 0.8f);
        if (!tr.hit && !tr.cross) continue;
        const float ring = (tr.cross ? 1.0f : tr.level * 0.9f * splash) * (1.0f - lathe_);
        if (ring > 0.01f && ring_count_ < kRings) {
            Ring &g = rings_[ring_count_++];
            g.x = sx; g.y = sy; g.r = 1.0f; g.life = 1.0f;
            g.v = ring;
            g.blocky = tr.crush; g.wide = tr.halo >= 0.5f;
        }
        if (lathe_ > 0.02f && drop_count_ < kDrops) {
            tone_ ^= uint8_t(1u << t);
            const float r = (3.0f + 16.0f * lathe_) * 0.3f * (tr.cross ? 1.6f : tr.level > 0.5f ? tr.level : 0.5f);
            Drop &d = drops_[drop_count_++];
            d.x = sx; d.y = sy; d.area = r * r * 0.2f; d.steps = 5;
            d.tone = (tone_ >> t) & 1u ? 0 : uint16_t(65535.0f * clamp(0.55f + 0.45f * tr.level, 0.0f, 1.0f));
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
    for (int j = 0, done = 0; j < drop_count_ && done < kDropSteps; done++) {   // a busy moment's drops wait a frame
        Drop &d = drops_[j];
        push(d);
        if (--d.steps <= 0) d = drops_[--drop_count_];
        else j++;
    }
}

void Visual::frame(const Track *tracks, const Knobs &knobs, uint32_t held, const float *held_s, const float *amount,
                   float dt, uint8_t *pixels) {
    if (!field_) {
        for (int i = 0; i < N * N; i++) pixels[i] = 0;
        return;
    }
    dt = clamp(dt, 0.0f, 0.1f);
    if (!((held >> kPfFreeze) & 1u)) {   // REVERSE: the currents run back, faster pushed harder
        const bool back = (held >> kPfReverse) & 1u;
        step(tracks, knobs, back ? dt * (1.0f + amount[kPfReverse]) : dt, back ? -1 : 1);
    }
    effects(tracks, knobs, held, held_s, amount);
    if (spin_ == 0.0f && knobs.lathe <= 0.0f) {
        cer_ink_show(field_, pixels, N * N);
    } else {   // turned with the disc: a groove every other pixel out, and past the disc's edge nothing
        const float m = clamp(knobs.lathe, 0.0f, 1.0f), c = enaga::dsp::cos(spin_), s = enaga::dsp::sin(spin_);
        const uint32_t groove = uint32_t(m * 0.05f * 65535.0f), edge = uint32_t((1.0f - m) * 65536.0f);
        for (int y = 0; y < N; y++) cer_ink_turn(field_, pixels + y * N, y, radius_, c, s, groove, edge);
    }
    frames_++;
}

// GLITCH's language, and the PERFORM effects held, worked into the ink itself: what they do stays when they are let
// go, and the currents carry it on. A hit tears a band sideways now and then (TEAR: how often and how far), a new
// segment always.
void Visual::effects(const Track *tracks, const Knobs &knobs, uint32_t held, const float *held_s, const float *amount) {
    uint16_t *f = field_;
    for (int t = 0; t < 8; t++) {
        const bool tear = tracks[t].cross || (tracks[t].hit && random() < knobs.tear * 0.5f);
        if (!tear) continue;
        const int y0 = int(random() * 120.0f), h = 2 + int(random() * 10.0f);
        const int dx = int((random() - 0.5f) * 2.0f * (4.0f + knobs.tear * 25.0f));
        uint16_t row[N];
        for (int y = y0; y < y0 + h && y < N; y++) {
            for (int x = 0; x < N; x++) row[x] = f[y * N + wrap(x - dx)];
            for (int x = 0; x < N; x++) f[y * N + x] = row[x];
        }
    }
    if ((held >> kPfSkip) & 1u) {   // a band, caught as the pad went down, over and over below itself: as the loop
        if (strip_y_ < 0) {        // shortens, fewer of its rows, more often, down to one (the tone)
            strip_y_ = 20 + int(random() * 60.0f);
            strip_h_ = 16;
            for (int i = 0; i < strip_h_ * N; i++) strip_[i] = f[strip_y_ * N + i];
        }
        float hz;
        const float beats = Perform::skip_beats(amount[kPfSkip], &hz);
        const int h = beats >= 1.0f ? 16 : beats >= 0.5f ? 8 : beats >= 0.25f ? 4 : beats > 0.0f ? 2 : 1;
        for (int y = strip_y_; y + h <= N && y < strip_y_ + 64; y += h)
            for (int i = 0; i < h * N; i++) f[y * N + i] = strip_[i];
    } else {
        strip_y_ = -1;
    }
    if ((held >> kPfPhase) & 1u) {   // the right half smeared after the left, further pushed harder
        const int lag = 1 + int(amount[kPfPhase] * 23.0f);
        for (int y = 0; y < N; y++) {
            uint16_t *row = f + y * N;
            for (int x = N - 1; x >= 64; x--) row[x] = uint16_t((uint32_t(row[x - lag]) + row[x]) >> 1);
        }
    }
    // SEEK: the ink jumping about, a jump at a time, as often as its jumps (every 8 frames to every 2)
    if ((held >> kPfSeek) & 1u && frames_ % uint32_t(2 + int(6.0f * Perform::seek_beats(amount[kPfSeek]))) == 0) {
        const int sx = int((random() - 0.5f) * 60.0f), sy = int((random() - 0.5f) * 60.0f);
        for (int i = 0; i < N * N; i++) back_[i] = f[i];   // back_ is written whole by the next step
        for (int y = 0; y < N; y++)
            for (int x = 0; x < N; x++) f[y * N + x] = back_[wrap(y + sy) * N + wrap(x + sx)];
    }
    if ((held >> kPfDropout) & 1u) {   // bands gone black, new ones every tenth of a second: more and wider pushed
        if (frames_ % 3 == 0) {        // harder, as the holes come more often
            const float a = amount[kPfDropout];
            band_count_ = 1 + int(random() * (1.0f + 2.0f * a) + 0.5f * a);
            if (band_count_ > 3) band_count_ = 3;
            for (int k = 0; k < band_count_; k++) {
                bands_[k][0] = int(random() * float(N));
                bands_[k][1] = 2 + int(random() * (4.0f + 14.0f * a));
                bands_[k][2] = random() < 0.5f;
            }
        }
        for (int k = 0; k < band_count_; k++)
            for (int a = bands_[k][0]; a < bands_[k][0] + bands_[k][1] && a < N; a++)
                for (int b = 0; b < N; b++) f[bands_[k][2] ? b * N + a : a * N + b] = 0;
    }
    if ((held >> kPfFreeze) & 1u && amount[kPfFreeze] > 0.0f) {   // the frozen ink worn as the loop is: FREEZE's
        const float wear = amount[kPfFreeze] * 0.02f;                // WEAR, a frame's (it adds up)
        for (int i = 0; i < N * N; i++)
            if (random() < wear) f[i] = uint16_t((uint32_t(f[i]) * 3u) >> 2);
    }
    if ((held >> kPfAge) & 1u) {   // fewer greys and more of the ink worn away, the longer and harder it is held
        const float age = held_s[kPfAge] * (0.25f + 1.5f * amount[kPfAge]);   // the default, 40 %: as before, 0.85
        const uint32_t levels = age > 4.66f ? 2u : uint32_t(16 - int(age * 3.0f)), scale = 65535u / levels;
        const float wear = (age * 0.12f > 0.7f ? 0.7f : age * 0.12f) * 0.125f;   // a frame's: it adds up
        for (int i = 0; i < N * N; i++) {
            uint32_t v = (uint32_t(f[i]) * levels >> 16) * scale;
            if (random() < wear) v /= 5;
            f[i] = uint16_t(v);
        }
    }
}

}  // namespace ceremony
