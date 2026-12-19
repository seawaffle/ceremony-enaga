#include "bench.hpp"

#include "params.hpp"

namespace ceremony {

const char *const kBenchCaseNames[kBenchCases] = {"DEFLT", "FX", "STRES", "MAX", "MAXB"};

void bench_project(int which, Project &p, uint32_t frames) {
    for (int g = 0; g < kGlobalParamCount; g++) p.global[g] = int16_t(kGlobalParams[g].initial);
    p.global[kBpm] = kBenchTempo;
    p.current.defaults();
    p.current.used = true;
    for (Snapshot &s : p.scenes) s.defaults();
    p.active_scene = -1;
    for (int k = 0; k < kTracks; k++) {   // spread over the sample, overlapping: a quarter of it each
        TrackSnapshot &tr = p.current.tracks[k];
        tr.segment_start = uint32_t(k) * (frames / 11u);
        tr.segment_end = tr.segment_start + frames / 4u;
        if (tr.segment_end > frames) tr.segment_end = frames;
    }
    if (which == kBenchDefault) return;

    p.global[kDelayReturn] = 100;
    p.global[kReverbReturn] = 100;
    p.global[kDelayFeedback] = 80;
    p.global[kDelayTime] = kDelaySynced + 99;   // 1 s
    p.global[kDelayLoss] = 60;                  // every wear stage on
    p.global[kDelayWobble] = 60;
    p.global[kDelaySkip] = 60;
    p.global[kDelaySmear] = 60;
    p.global[kDelayPingPong] = 1;
    p.global[kReverbDecay] = 90;
    p.global[kReverbSize] = 100;
    p.global[kReverbRate] = 100;                // the most steps a second
    p.global[kReverbErode] = 40;
    for (TrackSnapshot &tr : p.current.tracks) {
        tr.values[kDelaySend] = 100;
        tr.values[kReverbSend] = 100;
    }
    if (which == kBenchEffects) return;

    for (int k = 0; k < kTracks; k++) {
        TrackSnapshot &tr = p.current.tracks[k];
        tr.values[kMode] = 0;                              // DRONE: plays every frame
        tr.values[kSpeed] = k & 1 ? -200 : 200;            // 2x, half of them backwards: the most sample read
        tr.values[kLevel] = 100;
        tr.values[kFilterType] = kBandPass;
        tr.values[kCutoff] = 120;
        tr.values[kResonance] = 80;
        tr.values[kPan] = int16_t(-70 + 20 * k);
        tr.values[kDecimate] = 120;                        // on (below the output rate)
        tr.values[kBits] = 8;
        tr.values[kDrive] = 100;
        tr.values[kTone] = 30;
        const int types[kMods] = {kWave, kTuring, kEnvFollow, kWave};
        for (int m = 0; m < kMods; m++) {
            for (int q = 0; q < kModParamCount; q++) tr.mods[m][q] = int16_t(kModParams[q].initial);
            tr.mods[m][kModType] = int16_t(types[m]);
            tr.mods[m][kModSync] = kSyncFree;
            tr.mods[m][kModRate] = 198;                    // the fastest
            tr.mods[m][kModFold] = 60;
            tr.mods[m][kModWarp] = 80;
            tr.mods[m][kModSmooth] = 50;
            tr.mods[m][kModProb] = 100;
            tr.mods[m][kModSource] = int16_t((k + 1) % kTracks);
            tr.mods[m][kModSeed] = int16_t(1000 + 17 * k + m);
        }
        tr.mods[3][kModShape] = kDrift;
        for (int q = 0, n = 0; q < kTrackParamCount; q++) {
            if (!modulatable(q)) { tr.route[q] = -1; tr.depth[q] = 0; continue; }
            tr.route[q] = int8_t(n++ % kMods);
            tr.depth[q] = 60;
        }
    }
    if (which == kBenchStress) return;

    p.global[kTune] = 1;                                   // SPEED snapped to a scale, every block
    for (TrackSnapshot &tr : p.current.tracks) {
        tr.values[kMode] = 1;                              // a sequence, hitting on every 1/16T step (THRESHOLD 0,
        tr.values[kDivision] = kDivisionCount - 1;         // though its modulator moves it): all eight at once, the
        tr.values[kThreshold] = 0;                         // peaks; still playing every frame (a hit outlasts a step)
        for (int m = 0; m < kMods; m++) tr.mods[m][kModType] = kWave;   // the dearest type
        tr.values[kFilterD] = 100;                         // BODY, the band-pass's dearer loop: its modulator (60) can't
                                                           // take it to 0, where STRES's, an envelope's, always did
        tr.values[kInsertMix] = 100;
        if (which == kBenchMaxBounce) {
            tr.values[kInsert] = kInsertBounce;
            tr.values[kInsertA] = 0;                       // the shortest GAP: a train's bounces all in a few steps
            tr.values[kInsertB] = 0;                       // the slowest fall: the most bounces
        } else {
            tr.values[kInsert] = kBenchInsert;
            tr.values[kInsertA] = 100;                     // HALO's longest blur (DUST's densest)
            tr.values[kInsertB] = 0;                       // (TONE's shortest hold: the most windows caught)
        }
    }
}

void bench_fill(int16_t *data, uint32_t frames) {
    uint32_t x = 0x1234567u;
    float a = 0.0f, b = 0.0f, lp = 0.0f;
    for (uint32_t i = 0; i < frames; i++) {
        x = x * 1664525u + 1013904223u;
        const float noise = float(int32_t(x)) * (1.0f / 2147483648.0f);
        lp += 0.05f * (noise - lp);   // some dull noise under two slowly beating tones
        a += 0.0183f;                 // ~140 Hz
        b += 0.0547f;                 // ~418 Hz
        if (a > 1.0f) a -= 2.0f;
        if (b > 1.0f) b -= 2.0f;
        const float tl = a * (1.0f - (a < 0 ? -a : a)) * 4.0f, tr = b * (1.0f - (b < 0 ? -b : b)) * 4.0f;   // sine-ish
        const float l = 0.35f * tl + 0.2f * tr + 0.6f * lp + 0.05f * noise;
        const float r = 0.2f * tl + 0.35f * tr + 0.6f * lp - 0.05f * noise;
        data[2 * i] = int16_t(l * 20000.0f);
        data[2 * i + 1] = int16_t(r * 20000.0f);
    }
}

void BenchMeter::reset() {
    for (uint32_t &b : bins) b = 0;
    blocks = peak = 0;
    sum = 0;
}

void BenchMeter::add(uint32_t permille) {
    const uint32_t v = permille < uint32_t(kBins - 1) ? permille : uint32_t(kBins - 1);
    bins[v]++;
    blocks++;
    sum += permille;
    if (permille > peak) peak = permille;
}

BenchResult BenchResult::from(const BenchMeter &m) {
    BenchResult r;
    r.blocks = m.blocks;
    r.peak = m.peak;
    r.done = true;
    if (!m.blocks) return r;
    r.mean = uint32_t((m.sum + m.blocks / 2) / m.blocks);
    const uint64_t need = (uint64_t(m.blocks) * 99 + 99) / 100;   // the smallest v with 99 % at or under it
    uint64_t seen = 0;
    for (int v = 0; v < BenchMeter::kBins; v++) {
        seen += m.bins[v];
        if (seen >= need) { r.p99 = uint32_t(v); break; }
    }
    return r;
}

namespace {

struct Out {
    char *p, *end;
    void add(const char *s) { while (*s && p < end) *p++ = *s++; }
    void add(char c) { if (p < end) *p++ = c; }
    void number(uint32_t v, int width) {   // right-aligned
        char buf[12];
        int n = 0;
        do { buf[n++] = char('0' + v % 10u); v /= 10u; } while (v);
        for (int i = n; i < width; i++) add(' ');
        while (n) add(buf[--n]);
    }
    void tenths(uint32_t v, int width) {   // per mille as a percent: 213 is "21.3"
        number(v / 10u, width - 2);
        add('.');
        add(char('0' + v % 10u));
    }
    void pad(const char *s, int width) {
        int n = 0;
        while (s[n]) n++;
        add(s);
        for (int i = n; i < width; i++) add(' ');
    }
};

}  // namespace

int bench_report(char *out, int max, const BenchResult *results, int bars, int tempo) {
    Out o{out, out + max - 1};
    o.add("CEREMONY BENCH\n");
    o.add("bars ");
    o.number(uint32_t(bars), 0);
    o.add(" a case at ");
    o.number(uint32_t(tempo), 0);
    o.add(" BPM, one bar before each not measured; load in % of the audio block (enaga::audio_load)\n");
    o.add("case     peak   mean    p99  blocks\n");
    for (int c = 0; c < kBenchCases; c++) {
        const BenchResult &r = results[c];
        o.pad(kBenchCaseNames[c], 6);
        if (!r.done) { o.add(" SKIPPED\n"); continue; }
        o.tenths(r.peak, 7);
        o.tenths(r.mean, 7);
        o.tenths(r.p99, 7);
        o.number(r.blocks, 8);
        o.add('\n');
    }
    *o.p = 0;
    return int(o.p - out);
}

}  // namespace ceremony
