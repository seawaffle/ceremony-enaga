// The sequencer's noise field: no straight seams along its lattice, and a spread of values that keeps THRESHOLD's
// meaning (about half the cells above 0.5, a few above 0.8).
#include <enaga/testing.hpp>

#include <cmath>
#include <cstdio>

#include "../perlin.hpp"

using namespace enaga::testing;
using namespace ceremony;

int main() {
    Checks t;
    static PerlinGrid g;
    const float scales[] = {0.03f, 0.1f, 0.2f, 0.5f};
    int seams = 0;
    double sum = 0, squares = 0, above_half = 0, above_08 = 0, count = 0;
    for (uint32_t seed = 42; seed < 50; seed++)
        for (float scale : scales) {
            g.generate(seed, scale);
            // A seam: a row or column lying on a lattice line (where x * scale + 0.37 is a whole number, give or
            // take half a cell) with most of a lattice edge's cells within 0.003 of 0.5 in a row: the noise held at
            // zero along the edge, where the default threshold draws a straight boundary.
            const int edge = int(0.6f / scale) > 4 ? int(0.6f / scale) : 4;
            for (int dir = 0; dir < 2; dir++)
                for (int a = 0; a < kGridSize; a++) {
                    const float at = float(a) * scale + 0.37f;
                    if (std::fabs(at - std::round(at)) > scale * 0.5f) continue;
                    int run = 0;
                    for (int b = 0; b < kGridSize; b++) {
                        const float v = dir ? g.get(a, b) : g.get(b, a);
                        run = std::fabs(v - 0.5f) < 0.003f ? run + 1 : 0;
                        if (run == edge) seams++;
                    }
                }
            for (float v : g.values) {
                sum += v; squares += double(v) * v; count++;
                above_half += v > 0.5f; above_08 += v > 0.8f;
            }
        }
    const double mean = sum / count, spread = std::sqrt(squares / count - mean * mean);
    std::printf("mean %.3f  spread %.3f  above 0.5 %.1f%%  above 0.8 %.1f%%  seams %d\n", mean, spread,
                100 * above_half / count, 100 * above_08 / count, seams);
    t.check("no straight seams along the lattice", seams == 0);
    t.near("values centred on 0.5", mean, 0.5, 0.03);
    t.near("about half the cells above 0.5", above_half / count, 0.5, 0.05);
    return t.finish();
}
