// The heaviest project ceremony can be given, for tools/profile.py: BENCH's STRES case (bench.cpp) for the
// profiler's sample. Written to the build folder as STRESS.CMY (and checked to read back).
#include <enaga/testing.hpp>

#include <cstdio>

#include "../bench.hpp"
#include "../project.hpp"

using namespace enaga::testing;
using namespace ceremony;

int main() {
    Checks t;
    static Project p;
    const char path[] = "/SAMPLES/MELODY.WAV";
    for (size_t i = 0; i < sizeof path; i++) p.sample_path[i] = path[i];
    bench_project(kBenchStress, p, 788000);   // MELODY.WAV: 16.4 s of stereo; BENCH's STRES, the same project
    static uint8_t bytes[Project::kMaxBytes];
    const uint32_t n = p.write(bytes, sizeof bytes);
    t.check("written", n > 0);
    static Project back;
    t.check("reads back", back.read(bytes, n) && back.current.tracks[7].values[kSpeed] == -200);
    FILE *f = std::fopen(output("STRESS.CMY").c_str(), "wb");
    t.check("saved", f && std::fwrite(bytes, 1, n, f) == n);
    if (f) std::fclose(f);
    return t.finish();
}
