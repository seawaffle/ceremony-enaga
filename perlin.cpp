// Improved Perlin noise (Perlin 2002) in two dimensions, seeded by shuffling the permutation table, with gradients
// off the axes and a second, turned layer of detail (see below). The patterns differ from the Rust `noise` crate's
// for the same seed, but have the same character and range.
#include "perlin.hpp"

#include <enaga/dsp.hpp>

namespace ceremony {

namespace {

float fade(float t) { return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f); }

// Eight gradient directions turned 22.5 degrees off the axes. Perlin's usual set includes the axes themselves, and
// where both ends of a lattice edge point across it the noise is zero all along the edge: a straight seam, drawn
// sharp wherever the threshold sits at 0.5.
constexpr float kGradients[8][2] = {
    {0.92388f, 0.38268f}, {0.38268f, 0.92388f}, {-0.38268f, 0.92388f}, {-0.92388f, 0.38268f},
    {-0.92388f, -0.38268f}, {-0.38268f, -0.92388f}, {0.38268f, -0.92388f}, {0.92388f, -0.38268f},
};

float gradient(uint8_t hash, float x, float y) {
    const float *g = kGradients[hash & 7];
    return g[0] * x + g[1] * y;
}

// One layer of 2D Perlin noise at (x, y), about -0.7 to 0.7, zero at every lattice point.
float noise(const uint8_t *perm, float x, float y) {
    int ix = enaga::dsp::floor_int(x), iy = enaga::dsp::floor_int(y);
    const float rx = x - float(ix), ry = y - float(iy);
    ix &= 255; iy &= 255;
    const float u = fade(rx), v = fade(ry);
    const uint8_t aa = perm[perm[ix] + iy], ab = perm[perm[ix] + iy + 1];
    const uint8_t ba = perm[perm[ix + 1] + iy], bb = perm[perm[ix + 1] + iy + 1];
    return enaga::dsp::lerp(enaga::dsp::lerp(gradient(aa, rx, ry), gradient(ba, rx - 1, ry), u),
                            enaga::dsp::lerp(gradient(ab, rx, ry - 1), gradient(bb, rx - 1, ry - 1), u), v);
}

// The second layer: twice the frequency, a third of the weight, on a lattice turned by about 29 degrees and moved,
// so its zero points never fall on the first layer's (where the field would otherwise sit exactly at 0.5).
constexpr float kDetail = 0.35f, kTurnCos = 0.87758f, kTurnSin = 0.47943f;
// Scales the sum so the field's spread matches the original single layer (tests/test_perlin.cpp).
constexpr float kLevel = 0.572f;

}  // namespace

void PerlinGrid::generate(uint32_t seed, float scale) {
    uint8_t perm[512];
    for (int i = 0; i < 256; i++) perm[i] = uint8_t(i);
    enaga::dsp::Random random(seed * 2654435761u + 1);
    for (int i = 255; i > 0; i--) {   // Fisher-Yates
        int j = int(random.next() % uint32_t(i + 1));
        uint8_t t = perm[i]; perm[i] = perm[j]; perm[j] = t;
    }
    for (int i = 0; i < 256; i++) perm[256 + i] = perm[i];

    scale = enaga::dsp::clamp(scale, 0.01f, 0.5f);
    const float offset = 0.37f;   // off the lattice, as the first cell would otherwise be a zero point
    for (int y = 0; y < kGridSize; y++) {
        for (int x = 0; x < kGridSize; x++) {
            const float fx = float(x) * scale + offset, fy = float(y) * scale + offset;
            const float dx = 2.0f * (fx * kTurnCos - fy * kTurnSin) + 11.7f;
            const float dy = 2.0f * (fx * kTurnSin + fy * kTurnCos) + 4.3f;
            const float n = (noise(perm, fx, fy) + kDetail * noise(perm, dx, dy)) * kLevel;
            values[y * kGridSize + x] = enaga::dsp::clamp(n + 0.5f, 0.0f, 1.0f);   // 0-1, as ceremony does
        }
    }
}

}  // namespace ceremony
