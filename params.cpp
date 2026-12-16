#include "params.hpp"
#include "drift.hpp"

#include "insert.hpp"
#include "perform.hpp"

#include <enaga/dsp.hpp>

namespace ceremony {

using enaga::ui::Param;

float cutoff_hz(float v) { return 50.0f * enaga::dsp::exp2(v * (8.2288f / 200.0f)); }
float decimate_hz(float v) { return 100.0f * enaga::dsp::exp2(v * (8.9069f / 200.0f)); }
float mod_rate_hz(int v) { return 0.01f * enaga::dsp::exp2(float(v) * (6.643856f / 120.0f)); }   // 120 = 1 Hz

namespace {

using enaga::ui::Line;

void format_hz(float hz, char *out, int size) {
    Line line;
    if (hz >= 1000.0f) line.fixed(int(hz * 0.01f + 0.5f), 1).add('K');   // values fit five characters
    else line.number(int(hz + 0.5f)).add("HZ");
    line.copy_to(out, size);
}
void fmt_cutoff(int v, char *out, int size, void *) { format_hz(cutoff_hz(float(v)), out, size); }
void fmt_decimate(int v, char *out, int size, void *) {
    if (v >= 200) { Line("OFF").copy_to(out, size); return; }
    format_hz(decimate_hz(float(v)), out, size);
}
void fmt_speed(int v, char *out, int size, void *) { Line().fixed(v, 2).copy_to(out, size); }
void fmt_pan(int v, char *out, int size, void *) {
    if (v == 0) { Line("C").copy_to(out, size); return; }
    Line().add(v < 0 ? 'L' : 'R').number(v < 0 ? -v : v).copy_to(out, size);
}
void fmt_window(int v, char *out, int size, void *) { Line().fixed(v * 100 / 60, 2).copy_to(out, size); }
void fmt_hundredths(int v, char *out, int size, void *) { Line().fixed(v, 2).copy_to(out, size); }
void fmt_bits(int v, char *out, int size, void *) {
    if (v >= 16) { Line("OFF").copy_to(out, size); return; }
    Line().number(v).add("BIT").copy_to(out, size);
}
void fmt_rate(int v, char *out, int size, void *) {
    float hz = mod_rate_hz(v);
    Line line;
    if (hz < 0.995f) {   // ".05HZ" (from 0.995 it would round to ".100": "1.0HZ")
        const int c = int(hz * 100.0f + 0.5f);
        line.add('.');
        if (c < 10) line.add('0');
        line.number(c);
    }
    else if (hz < 10.0f) line.fixed(int(hz * 10.0f + 0.5f), 1);
    else line.number(int(hz + 0.5f));
    line.add("HZ").copy_to(out, size);
}
void fmt_bipolar_pct(int v, char *out, int size) {
    Line line;
    if (v > 0) line.add('+');
    line.number(v).add('%').copy_to(out, size);
}
void fmt_ms(int v, char *out, int size) {
    if (v >= 1000) Line().fixed(v / 100, 1).add('S').copy_to(out, size);
    else Line().number(v).add("MS").copy_to(out, size);
}
void fmt_track(int v, char *out, int size, void *) { Line("TRK ").number(v + 1).copy_to(out, size); }

const char *const kModes[] = {"DRONE", "SEQ"};
const char *const kDivisions[] = {"1/1", "1/2", "1/4", "1/4D", "1/8", "1/8D", "1/8T", "1/16", "1/16T"};
const char *const kFilters[] = {"LP", "HP", "BP"};
const char *const kModTypes[] = {"WAVE", "TURING", "ENV"};
const char *const kShapes[] = {"SINE", "TRI", "SAW", "SQR", "EXP", "DRIFT"};
const char *const kSyncs[] = {"FREE", "TEMPO", "TRIG"};
const char *const kModDivs[] = {"1/32", "1/16", "1/8", "1/4", "1/2", "1BAR", "2BAR", "4BAR"};
const char *const kRanges[] = {"BI", "UNI"};
const char *const kScales[] = {"OFF", "CHROM", "MAJOR", "MINOR", "PMAJ", "PMIN"};
const char *const kSegModes[] = {"REL", "ABS"};
const char *const kOffOn[] = {"OFF", "ON"};
const char *const kInserts[kInsertTypes] = {"OFF", "CHIME", "TWIN", "DUST", "TONE"};

}  // namespace

void fmt_decay(int v, char *out, int size, void *) {   // seconds: ".2S"-"12S"
    const float s = reverb_decay_s(v);
    Line line;
    if (s < 1.0f) line.add('.').number(int(s * 10.0f + 0.5f));
    else if (s < 10.0f) line.fixed(int(s * 10.0f + 0.5f), 1);
    else line.number(int(s + 0.5f));
    line.add('S').copy_to(out, size);
}
void fmt_space_rate(int v, char *out, int size, void *) { format_hz(reverb_rate_hz(v), out, size); }
float reverb_decay_s(int v) { return 0.2f * enaga::dsp::exp2(float(v) * 0.0591f); }     // 0.2-12 s
float reverb_rate_hz(int v) { return 4000.0f * enaga::dsp::exp2(float(v) * 0.02585f); }  // 4-24 kHz

namespace {
const char *const kDelayDivs[kDelaySynced] = {"1/32", "1/16T", "1/16", "1/8T", "1/16D", "1/8", "1/4T", "1/8D", "1/4",
                                              "1/4D"};
const float kDelayBeats[kDelaySynced] = {0.125f, 1.0f / 6.0f, 0.25f, 1.0f / 3.0f, 0.375f, 0.5f, 2.0f / 3.0f, 0.75f, 1.0f,
                                         1.5f};
}  // namespace
void fmt_delay_ms(int ms, char *out, int size) { fmt_ms(ms, out, size); }
void fmt_delay_time(int v, char *out, int size, void *) {
    if (v < kDelaySynced) Line(kDelayDivs[v < 0 ? 0 : v]).copy_to(out, size);
    else fmt_ms(10 * (v - kDelaySynced + 1), out, size);
}
float delay_time_s(int v, float bpm) {
    if (v < kDelaySynced) return kDelayBeats[v < 0 ? 0 : v] * 60.0f / (bpm < 20.0f ? 20.0f : bpm);
    return 0.01f * float(v - kDelaySynced + 1);
}


namespace {
const char *beats_name(float beats) {
    return beats >= 2.0f ? "1/2" : beats >= 1.0f ? "1/4" : beats >= 0.5f ? "1/8" : beats >= 0.25f ? "1/16" : "1/32";
}
void fmt_perf_skip(int v, char *out, int size, void *) {        // "1/8", then the tone's pitch: "110HZ"
    float hz;
    const float beats = Perform::skip_beats(float(v) * 0.01f, &hz);
    if (beats > 0) Line(beats_name(beats)).copy_to(out, size);
    else Line().number(int(hz + 0.5f)).add("HZ").copy_to(out, size);
}
void fmt_perf_reverse(int v, char *out, int size, void *) { Line(beats_name(Perform::reverse_beats(float(v) * 0.01f))).copy_to(out, size); }
void fmt_perf_seek(int v, char *out, int size, void *) { Line(beats_name(Perform::seek_beats(float(v) * 0.01f))).copy_to(out, size); }
}  // namespace

// The segment length labels depend on the mode; the app keeps this up to date.
int g_segment_mode = 0;
namespace {
void fmt_drift(int v, char *out, int size, void *) {            // how often each track moves: "5MIN", "42S"
    const int s = int(drift_seconds(v) + 0.5f);
    if (v <= 0) Line("OFF").copy_to(out, size);
    else if (s >= 100) Line().number((s + 30) / 60).add("MIN").copy_to(out, size);
    else Line().number(s).add('S').copy_to(out, size);
}
void fmt_segment(int v, char *out, int size, void *) {
    if (g_segment_mode && kSegAbsoluteMs[v] >= 1000) Line().number(kSegAbsoluteMs[v] / 1000).add('S').copy_to(out, size);
    else if (g_segment_mode) Line().number(kSegAbsoluteMs[v]).add("MS").copy_to(out, size);
    else Line("1/").number(kSegRelativeDivisors[v > 4 ? 4 : v]).copy_to(out, size);
}
}  // namespace

const int kSegRelativeDivisors[5] = {256, 128, 64, 32, 16};
const int kSegAbsoluteMs[8] = {10, 25, 50, 100, 250, 500, 1000, 2000};

const Param kTrackParams[kTrackParamCount] = {
    {"MODE", 0, 1, 0, kModes},
    {"DIVISION", 0, kDivisionCount - 1, 4, kDivisions},
    {"SPEED", -200, 200, 100, nullptr, fmt_speed},
    {"LEVEL", 0, 100, 50, nullptr, nullptr, "%"},
    {"PERLIN X", 0, 60, 0, nullptr, fmt_window},
    {"PERLIN Y", 0, 60, 0, nullptr, fmt_window},
    {"THRESHOLD", 0, 100, 50, nullptr, fmt_hundredths},
    {"SCALE", 1, 50, 10, nullptr, fmt_hundredths},
    {"FILTER", 0, 2, 0, kFilters},
    {"CUTOFF", 0, 200, 200, nullptr, fmt_cutoff},
    {"RESONANCE", 0, 100, 0, nullptr, nullptr, "%"},
    {"PAN", -100, 100, 0, nullptr, fmt_pan},
    {"DECIMATE", 0, 200, 200, nullptr, fmt_decimate},
    {"BITS", 1, 16, 16, nullptr, fmt_bits},
    {"DRIVE", 0, 100, 0, nullptr, nullptr, "%"},
    {"TONE", 0, 100, 50, nullptr, nullptr, "%"},
    {"DELAY SEND", 0, 100, 0, nullptr, nullptr, "%"},
    {"REVERB SEND", 0, 100, 0, nullptr, nullptr, "%"},
    {"INSERT", 0, kInsertTypes - 1, 0, kInserts},
    {"INSERT A", 0, 100, 50, nullptr, nullptr, "%"},
    {"INSERT B", 0, 100, 50, nullptr, nullptr, "%"},
    {"INSERT MIX", 0, 100, 50, nullptr, nullptr, "%"},
};
namespace {
void fmt_note(float hz, char *out, int size) {          // "A4"
    static const char *const kNotes[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const int note = int(12.0f * enaga::dsp::log2(hz * (1.0f / 440.0f)) + 69.5f);
    Line(kNotes[note % 12]).number(note / 12 - 1).copy_to(out, size);
}
void fmt_chime_note(int v, char *out, int size, void *) { fmt_note(chime_hz(float(v) * 0.01f), out, size); }
void fmt_tone_note(int v, char *out, int size, void *) { fmt_note(tone_hz(float(v) * 0.01f), out, size); }
void fmt_seconds(float s, char *out, int size) {
    if (s < 1.0f) Line(".").number(int(s * 10.0f + 0.5f) > 9 ? 9 : int(s * 10.0f + 0.5f)).add('S').copy_to(out, size);
    else Line().fixed(int(s * 10.0f + 0.5f), 1).add('S').copy_to(out, size);
}
void fmt_chime_ring(int v, char *out, int size, void *) { fmt_seconds(chime_ring_s(float(v) * 0.01f), out, size); }
void fmt_tone_hold(int v, char *out, int size, void *) {
    const float s = tone_hold_s(float(v) * 0.01f);
    if (s <= 0) Line("STAY").copy_to(out, size);
    else fmt_seconds(s, out, size);
}
void fmt_twin_drift(int v, char *out, int size, void *) { Line().fixed(int(twin_drift(float(v) * 0.01f) * 1000.0f + 0.5f), 1).add('%').copy_to(out, size); }
void fmt_dust_rate(int v, char *out, int size, void *) { Line().number(int(dust_rate(float(v) * 0.01f) + 0.5f)).add("/S").copy_to(out, size); }
}  // namespace

enaga::ui::Param insert_param(int type, int p) {
    static const Param kA[kInsertTypes] = {{"", 0, 0, 0}, {"NOTE", 0, 100, 50, nullptr, fmt_chime_note},
        {"DRIFT", 0, 100, 50, nullptr, fmt_twin_drift}, {"DENSITY", 0, 100, 50, nullptr, fmt_dust_rate},
        {"PITCH", 0, 100, 50, nullptr, fmt_tone_note}};
    static const Param kB[kInsertTypes] = {{"", 0, 0, 0}, {"RING", 0, 100, 50, nullptr, fmt_chime_ring},
        {"WIDTH", 0, 100, 50, nullptr, nullptr, "%"}, {"GRAIN", 0, 100, 50, nullptr, nullptr, "%"},
        {"HOLD", 0, 100, 50, nullptr, fmt_tone_hold}};
    const int t = type < 0 || type >= kInsertTypes ? 0 : type;
    return p == kInsertA ? kA[t] : kB[t];
}

const char *const kTrackGroupNames[] = {"PLAY", "SEQUENCE", "FILTER", "COLOUR", "SENDS"};

// 1/1 1/2 1/4 1/4D 1/8 1/8D 1/8T 1/16 1/16T
const int kDivisionTicks[kDivisionCount] = {384, 192, 96, 144, 48, 72, 32, 24, 16};
bool division_swings(int d) { return d == 1 || d == 2 || d == 4 || d == 7; }


const Param kModParams[kModParamCount] = {
    {"TYPE", 0, 2, 0, kModTypes},
    {"SHAPE", 0, 5, 0, kShapes},
    {"SYNC", 0, 2, 0, kSyncs},
    {"RATE", 0, 198, 120, nullptr, fmt_rate},
    {"DIVISION", 0, 7, 4, kModDivs},
    {"FOLD", 0, 100, 0, nullptr, nullptr, "%"},
    {"WARP", 0, 100, 50, nullptr, nullptr, "%"},
    {"RANGE", 0, 1, 0, kRanges},
    {"PROBABILITY", 0, 100, 100, nullptr, nullptr, "%"},
    {"SMOOTH", 0, 100, 0, nullptr, nullptr, "%"},
    {"LENGTH", 2, 16, 8},
    {"SCALE", 0, 5, 0, kScales},
    {"SOURCE", 0, 7, 0, nullptr, fmt_track},
    {"SEED", 0, 32767, 0xACE},
};
const float kModDivQuarters[8] = {0.125f, 0.25f, 0.5f, 1, 2, 4, 8, 16};

const char *const kQuantizeNames[4] = {"OFF", "STEP", "BEAT", "BAR"};
const int kQuantizeTicks[4] = {0, 24, 96, 384};

const Param kGlobalParams[kGlobalParamCount] = {
    {"BPM", 20, 300, 120},
    {"SWING", 50, 80, 50, nullptr, nullptr, "%"},
    {"MASTER", 0, 100, 100, nullptr, nullptr, "%"},
    {"SEG MODE", 0, 1, 0, kSegModes},
    {"SEG MIN", 0, 7, 1, nullptr, fmt_segment},
    {"SEG MAX", 0, 7, 3, nullptr, fmt_segment},
    {"DELAY LEVEL", 0, 100, 100, nullptr, nullptr, "%"},
    {"REVERB LEVEL", 0, 100, 100, nullptr, nullptr, "%"},
    {"DELAY TIME", 0, kDelaySynced + 99, 7, nullptr, fmt_delay_time},   // 1/8D
    {"DLY FEEDBACK", 0, 95, 30, nullptr, nullptr, "%"},
    {"DELAY TONE", 0, 100, 60, nullptr, nullptr, "%"},
    {"PING PONG", 0, 1, 0, kOffOn},
    {"LOSS", 0, 100, 0, nullptr, nullptr, "%"},
    {"WOBBLE", 0, 100, 0, nullptr, nullptr, "%"},
    {"SKIP", 0, 100, 0, nullptr, nullptr, "%"},
    {"SMEAR", 0, 100, 0, nullptr, nullptr, "%"},
    {"REVERB SIZE", 0, 100, 50, nullptr, nullptr, "%"},
    {"REVERB DECAY", 0, 100, 50, nullptr, fmt_decay},
    {"REVERB TONE", 0, 100, 50, nullptr, nullptr, "%"},
    {"REVERB RATE", 0, 100, 60, nullptr, fmt_space_rate},
    {"ERODE", 0, 100, 0, nullptr, nullptr, "%"},
    {"HOLD", 0, 100, 0, nullptr, nullptr, "%"},
    {"GLITCH", 0, 1, 1, kOffOn},
    {"FLASH", 0, 1, 1, kOffOn},
    {"AUTOPLAY", 0, 1, 1, kOffOn},
    {"SCENES", 0, 3, 0, kQuantizeNames},
    {"SKIP", 0, 100, 15, nullptr, fmt_perf_skip},
    {"REVERSE", 0, 100, 25, nullptr, fmt_perf_reverse},
    {"DROPOUT", 0, 100, 40, nullptr, nullptr, "%"},
    {"FREEZE", 0, 100, 0, nullptr, nullptr, "%"},
    {"SEEK", 0, 100, 30, nullptr, fmt_perf_seek},
    {"PHASE", 0, 100, 30, nullptr, nullptr, "%"},
    {"AGE", 0, 100, 40, nullptr, nullptr, "%"},
    {"PRESSURE", 0, 100, 100, nullptr, nullptr, "%"},
    {"DRIFT", 0, 100, 0, nullptr, fmt_drift},
    {"STRAY", 0, 100, 25, nullptr, nullptr, "%"},
};

}  // namespace ceremony

// Used by fmt_bipolar_pct's users (the modulation routing page).
namespace ceremony { void format_depth(int v, char *out, int size, void *) { fmt_bipolar_pct(v, out, size); } }
