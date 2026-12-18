#include "params.hpp"
#include "drift.hpp"

#include "insert.hpp"
#include "perform.hpp"

#include <enaga/dsp.hpp>

namespace ceremony {

using enaga::ui::Param;

float cutoff_hz(float v) { return 50.0f * enaga::dsp::exp2(v * (8.2288f / 200.0f)); }
float decimate_hz(float v) { return 100.0f * enaga::dsp::exp2(v * (8.9069f / 200.0f)); }
float creep_hz(float v) {
    const float a = v < 0 ? -v : v;
    if (a < 0.5f) return 0.0f;
    const float hz = (1.0f / 600.0f) * enaga::dsp::exp2((a - 1.0f) * (9.2288f / 99.0f));   // 600 = 2^9.2288
    return v < 0 ? -hz : hz;
}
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
// With TUNE on (user: the project's kTune, as the track pages give it), the note: +7 up a fifth, <+7 backwards.
void fmt_speed(int v, char *out, int size, void *user) {
    const int tune = user ? *static_cast<const volatile int16_t *>(user) : 0;
    int note = 0;
    if (!tune || (v < 0 ? -v : v) * 16 < 100) {   // off, or too slow to tune
        Line().fixed(v, 2).copy_to(out, size);
        return;
    }
    tuned_speed(float(v) * 0.01f, tune, &note);
    Line text;
    if (v < 0) text.add('<');
    text.add(note < 0 ? '-' : '+').number(note < 0 ? -note : note);
    text.copy_to(out, size);
}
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
void fmt_creep(int v, char *out, int size, void *) {   // how long the segment's length takes to go by: ">30S", "<2M"
    const float hz = creep_hz(float(v));
    if (hz == 0.0f) { Line("OFF").copy_to(out, size); return; }
    const float s = 1.0f / (hz < 0 ? -hz : hz);
    Line line;
    line.add(hz < 0 ? '<' : '>');
    if (s >= 59.5f) line.number(int(s / 60.0f + 0.5f)).add('M');
    else if (s >= 9.95f) line.number(int(s + 0.5f)).add('S');
    else line.fixed(int(s * 10.0f + 0.5f), 1).add('S');
    line.copy_to(out, size);
}
void fmt_track(int v, char *out, int size, void *) { Line("TRK ").number(v + 1).copy_to(out, size); }
void fmt_from(int v, char *out, int size, void *) {
    if (v) fmt_track(v - 1, out, size, nullptr);
    else Line("OWN").copy_to(out, size);
}

const char *const kModes[] = {"DRONE", "SEQ"};
const char *const kDivisions[] = {"1/1", "1/2", "1/4", "1/4D", "1/8", "1/8D", "1/8T", "1/16", "1/16T"};
const char *const kFilters[] = {"LP", "HP", "BP", "LPG", "NOTCH"};
const char *const kModTypes[] = {"WAVE", "TURING", "ENV"};
const char *const kShapes[] = {"SINE", "TRI", "SAW", "SQR", "EXP", "DRIFT"};
const char *const kSyncs[] = {"FREE", "TEMPO", "TRIG"};
const char *const kModDivs[] = {"1/32", "1/16", "1/8", "1/4", "1/2", "1BAR", "2BAR", "4BAR"};
const char *const kRanges[] = {"BI", "UNI"};
const char *const kScales[] = {"OFF", "CHROM", "MAJOR", "MINOR", "PMAJ", "PMIN"};
const char *const kSegModes[] = {"REL", "ABS"};
const char *const kOffOn[] = {"OFF", "ON"};
const char *const kInserts[kInsertTypes] = {"OFF", "CHIME", "TWIN", "DUST", "TONE", "HALO", "VOWEL", "BOUNCE"};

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
    {.name = "MODE", .min = 0, .max = 1, .initial = 0, .labels = kModes},
    {.name = "DIVISION", .min = 0, .max = kDivisionCount - 1, .initial = 4, .labels = kDivisions},
    {.name = "SPEED", .min = -200, .max = 200, .initial = 100, .format = fmt_speed},
    {.name = "LEVEL", .min = 0, .max = 100, .initial = 50, .unit = "%"},
    {.name = "PERLIN X", .min = 0, .max = 60, .initial = 0, .format = fmt_window},
    {.name = "PERLIN Y", .min = 0, .max = 60, .initial = 0, .format = fmt_window},
    {.name = "THRESHOLD", .min = 0, .max = 100, .initial = 50, .format = fmt_hundredths},
    {.name = "SCALE", .min = 1, .max = 50, .initial = 10, .format = fmt_hundredths},
    {.name = "FILTER", .min = 0, .max = kFilterTypes - 1, .initial = 0, .labels = kFilters},
    {.name = "CUTOFF", .min = 0, .max = 200, .initial = 200, .format = fmt_cutoff},
    {.name = "RESONANCE", .min = 0, .max = 100, .initial = 0, .unit = "%"},
    {.name = "PAN", .min = -100, .max = 100, .initial = 0, .format = fmt_pan},
    {.name = "DECIMATE", .min = 0, .max = 200, .initial = 200, .format = fmt_decimate},
    {.name = "BITS", .min = 1, .max = 16, .initial = 16, .format = fmt_bits},
    {.name = "DRIVE", .min = 0, .max = 100, .initial = 0, .unit = "%"},
    {.name = "TONE", .min = 0, .max = 100, .initial = 50, .unit = "%"},
    {.name = "DELAY SEND", .min = 0, .max = 100, .initial = 0, .unit = "%"},
    {.name = "REVERB SEND", .min = 0, .max = 100, .initial = 0, .unit = "%"},
    {.name = "INSERT", .min = 0, .max = kInsertTypes - 1, .initial = 0, .labels = kInserts},
    {.name = "INSERT A", .min = 0, .max = 100, .initial = 50, .unit = "%"},
    {.name = "INSERT B", .min = 0, .max = 100, .initial = 50, .unit = "%"},
    {.name = "INSERT MIX", .min = 0, .max = 100, .initial = 50, .unit = "%"},
    {.name = "CREEP", .min = -100, .max = 100, .initial = 0, .format = fmt_creep},
    {.name = "BODY", .min = 0, .max = 100, .initial = 0, .unit = "%"},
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
void fmt_halo_blur(int v, char *out, int size, void *) { fmt_seconds(halo_blur_s(float(v) * 0.01f), out, size); }
void fmt_bounce_gap(int v, char *out, int size, void *) {   // "30MS"-"600MS"
    Line().number(int(bounce_gap_s(float(v) * 0.01f) * 1000.0f + 0.5f)).add("MS").copy_to(out, size);
}
void fmt_vowel(int v, char *out, int size, void *) {   // the nearest vowel; "OA" on the way from one to the next
    static const char kLetters[] = "UOAEI";
    const int k = v * 4 / 100, part = v * 4 % 100;
    char text[3] = {kLetters[k], 0, 0};
    if (k < 4 && part >= 25 && part < 75) text[1] = kLetters[k + 1];
    else if (k < 4 && part >= 75) text[0] = kLetters[k + 1];
    Line(text).copy_to(out, size);
}
}  // namespace

enaga::ui::Param insert_param(int type, int p) {
    static const Param kA[kInsertTypes] = {
        {.name = "", .min = 0, .max = 0, .initial = 0},
        {.name = "NOTE", .min = 0, .max = 100, .initial = 50, .format = fmt_chime_note},
        {.name = "DRIFT", .min = 0, .max = 100, .initial = 50, .format = fmt_twin_drift},
        {.name = "DENSITY", .min = 0, .max = 100, .initial = 50, .format = fmt_dust_rate},
        {.name = "PITCH", .min = 0, .max = 100, .initial = 50, .format = fmt_tone_note},
        {.name = "BLUR", .min = 0, .max = 100, .initial = 50, .format = fmt_halo_blur},
        {.name = "VOWEL", .min = 0, .max = 100, .initial = 50, .format = fmt_vowel},
        {.name = "GAP", .min = 0, .max = 100, .initial = 50, .format = fmt_bounce_gap},
    };
    static const Param kB[kInsertTypes] = {
        {.name = "", .min = 0, .max = 0, .initial = 0},
        {.name = "RING", .min = 0, .max = 100, .initial = 50, .format = fmt_chime_ring},
        {.name = "WIDTH", .min = 0, .max = 100, .initial = 50, .unit = "%"},
        {.name = "GRAIN", .min = 0, .max = 100, .initial = 50, .unit = "%"},
        {.name = "HOLD", .min = 0, .max = 100, .initial = 50, .format = fmt_tone_hold},
        {.name = "SOFT", .min = 0, .max = 100, .initial = 50, .unit = "%"},
        {.name = "SIZE", .min = 0, .max = 100, .initial = 50, .unit = "%"},
        {.name = "GRAVITY", .min = 0, .max = 100, .initial = 50, .unit = "%"},
    };
    const int t = type < 0 || type >= kInsertTypes ? 0 : type;
    return p == kInsertA ? kA[t] : kB[t];
}

float lpg_decay_s(int value) { return 0.04f * enaga::dsp::exp2(float(value) * 0.06f); }

namespace {
void fmt_lpg_decay(int v, char *out, int size, void *) {   // "40MS"-"2.6S"
    const float s = lpg_decay_s(v);
    Line line;
    if (s < 1.0f) line.number(int(s * 1000.0f + 0.5f)).add("MS");
    else line.fixed(int(s * 10.0f + 0.5f), 1).add('S');
    line.copy_to(out, size);
}
}  // namespace

enaga::ui::Param filter_param(int type) {
    static const Param kDecay = {.name = "DECAY", .min = 0, .max = 100, .initial = 0, .format = fmt_lpg_decay};
    static const Param kWidth = {.name = "WIDTH", .min = 0, .max = 100, .initial = 0, .unit = "%"};
    return type == kLowPassGate ? kDecay : type == kNotch ? kWidth : kTrackParams[kFilterD];
}

// NOTCH: two notches, WIDTH spreading them from CUTOFF (together: one deep gap) to an octave either side (a wide
// hollow), RESO narrowing each. The others: two stages of the type, staggered Qs for a 24 dB slope, RESO raising both.
void filter_design(int type, float hz, float resonance, float d, enaga::dsp::BiquadCoefficients &c1,
                   enaga::dsp::BiquadCoefficients &c2) {
    using enaga::dsp::BiquadCoefficients;
    if (type == kNotch) {
        const float spread = enaga::dsp::exp2(d), q = 0.5f + 6.0f * resonance;
        const float lo = hz / spread, hi = hz * spread;
        c1 = BiquadCoefficients::make(BiquadCoefficients::notch, lo < 20.0f ? 20.0f : lo, q, 48000.0f);
        c2 = BiquadCoefficients::make(BiquadCoefficients::notch, hi > 20000.0f ? 20000.0f : hi, q, 48000.0f);
        return;
    }
    const BiquadCoefficients::Type t = type == kHighPass  ? BiquadCoefficients::high_pass
                                       : type == kBandPass ? BiquadCoefficients::band_pass
                                                           : BiquadCoefficients::low_pass;
    const float q = 1.0f + 3.0f * resonance;
    c1 = BiquadCoefficients::make(t, hz, 0.54f * q, 48000.0f);
    c2 = BiquadCoefficients::make(t, hz, 1.31f * q, 48000.0f);
}

const char *const kTrackGroupNames[] = {"PLAY", "SEQUENCE", "FILTER", "COLOUR", "SENDS"};

// 1/1 1/2 1/4 1/4D 1/8 1/8D 1/8T 1/16 1/16T
const int kDivisionTicks[kDivisionCount] = {384, 192, 96, 144, 48, 72, 32, 24, 16};
bool division_swings(int d) { return d == 1 || d == 2 || d == 4 || d == 7; }


const Param kModParams[kModParamCount] = {
    {.name = "TYPE", .min = 0, .max = 2, .initial = 0, .labels = kModTypes},
    {.name = "SHAPE", .min = 0, .max = 5, .initial = 0, .labels = kShapes},
    {.name = "SYNC", .min = 0, .max = 2, .initial = 0, .labels = kSyncs},
    {.name = "RATE", .min = 0, .max = 198, .initial = 120, .format = fmt_rate},
    {.name = "DIVISION", .min = 0, .max = 7, .initial = 4, .labels = kModDivs},
    {.name = "FOLD", .min = 0, .max = 100, .initial = 0, .unit = "%"},
    {.name = "WARP", .min = 0, .max = 100, .initial = 50, .unit = "%"},
    {.name = "RANGE", .min = 0, .max = 1, .initial = 0, .labels = kRanges},
    {.name = "PROBABILITY", .min = 0, .max = 100, .initial = 100, .unit = "%"},
    {.name = "SMOOTH", .min = 0, .max = 100, .initial = 0, .unit = "%"},
    {.name = "LENGTH", .min = 2, .max = 16, .initial = 8},
    {.name = "SCALE", .min = 0, .max = 5, .initial = 0, .labels = kScales},
    {.name = "SOURCE", .min = 0, .max = 7, .initial = 0, .format = fmt_track},
    {.name = "SEED", .min = 0, .max = 32767, .initial = 0xACE},
    {.name = "FROM", .min = 0, .max = 8, .initial = 0, .format = fmt_from},   // 8: kTracks
};
const float kModDivQuarters[8] = {0.125f, 0.25f, 0.5f, 1, 2, 4, 8, 16};

const char *const kQuantizeNames[4] = {"OFF", "STEP", "BEAT", "BAR"};
const int kQuantizeTicks[4] = {0, 24, 96, 384};
const int kTakePastBars[4] = {0, 4, 8, 16};
static const char *const kTakePastNames[4] = {"OFF", "4", "8", "16"};

const Param kGlobalParams[kGlobalParamCount] = {
    {.name = "BPM", .min = 20, .max = 300, .initial = 120},
    {.name = "SWING", .min = 50, .max = 80, .initial = 50, .unit = "%"},
    {.name = "MASTER", .min = 0, .max = 100, .initial = 100, .unit = "%"},
    {.name = "SEG MODE", .min = 0, .max = 1, .initial = 0, .labels = kSegModes},
    {.name = "SEG MIN", .min = 0, .max = 7, .initial = 1, .format = fmt_segment},
    {.name = "SEG MAX", .min = 0, .max = 7, .initial = 3, .format = fmt_segment},
    {.name = "DELAY LEVEL", .min = 0, .max = 100, .initial = 100, .unit = "%"},
    {.name = "REVERB LEVEL", .min = 0, .max = 100, .initial = 100, .unit = "%"},
    {.name = "DELAY TIME", .min = 0, .max = kDelaySynced + 99, .initial = 7, .format = fmt_delay_time},   // 1/8D
    {.name = "DLY FEEDBACK", .min = 0, .max = 95, .initial = 30, .unit = "%"},
    {.name = "DELAY TONE", .min = 0, .max = 100, .initial = 60, .unit = "%"},
    {.name = "PING PONG", .min = 0, .max = 1, .initial = 0, .labels = kOffOn},
    {.name = "LOSS", .min = 0, .max = 100, .initial = 0, .unit = "%"},
    {.name = "WOBBLE", .min = 0, .max = 100, .initial = 0, .unit = "%"},
    {.name = "SKIP", .min = 0, .max = 100, .initial = 0, .unit = "%"},
    {.name = "SMEAR", .min = 0, .max = 100, .initial = 0, .unit = "%"},
    {.name = "REVERB SIZE", .min = 0, .max = 100, .initial = 50, .unit = "%"},
    {.name = "REVERB DECAY", .min = 0, .max = 100, .initial = 50, .format = fmt_decay},
    {.name = "REVERB TONE", .min = 0, .max = 100, .initial = 50, .unit = "%"},
    {.name = "REVERB RATE", .min = 0, .max = 100, .initial = 60, .format = fmt_space_rate},
    {.name = "ERODE", .min = 0, .max = 100, .initial = 0, .unit = "%"},
    {.name = "HOLD", .min = 0, .max = 100, .initial = 0, .unit = "%"},
    {.name = "GLITCH", .min = 0, .max = 1, .initial = 1, .labels = kOffOn},
    {.name = "FLASH", .min = 0, .max = 1, .initial = 1, .labels = kOffOn},
    {.name = "AUTOPLAY", .min = 0, .max = 1, .initial = 1, .labels = kOffOn},
    {.name = "SCENES", .min = 0, .max = 3, .initial = 0, .labels = kQuantizeNames},
    {.name = "SKIP", .min = 0, .max = 100, .initial = 15, .format = fmt_perf_skip},
    {.name = "REVERSE", .min = 0, .max = 100, .initial = 25, .format = fmt_perf_reverse},
    {.name = "DROPOUT", .min = 0, .max = 100, .initial = 40, .unit = "%"},
    {.name = "FREEZE", .min = 0, .max = 100, .initial = 0, .unit = "%"},
    {.name = "SEEK", .min = 0, .max = 100, .initial = 30, .format = fmt_perf_seek},
    {.name = "PHASE", .min = 0, .max = 100, .initial = 30, .unit = "%"},
    {.name = "AGE", .min = 0, .max = 100, .initial = 40, .unit = "%"},
    {.name = "PRESSURE", .min = 0, .max = 100, .initial = 100, .unit = "%"},
    {.name = "DRIFT", .min = 0, .max = 100, .initial = 0, .format = fmt_drift},
    {.name = "STRAY", .min = 0, .max = 100, .initial = 25, .unit = "%"},
    {.name = "TRAIL", .min = 0, .max = 100, .initial = 60, .unit = "%"},
    {.name = "STIR", .min = 0, .max = 100, .initial = 55, .unit = "%"},
    {.name = "TEAR", .min = 0, .max = 100, .initial = 35, .unit = "%"},
    {.name = "POUR", .min = 0, .max = 100, .initial = 50, .unit = "%"},
    {.name = "LATHE", .min = 0, .max = 100, .initial = 0, .unit = "%"},
    {.name = "TUNE", .min = 0, .max = 5, .initial = 0, .labels = kScales},
    {.name = "PAST", .min = 0, .max = 3, .initial = 2, .labels = kTakePastNames},
    {.name = "MUTATE", .min = 0, .max = 100, .initial = 100, .unit = "%"},
    {.name = "LOCKS", .min = 0, .max = 255, .initial = 0},
};

const int8_t kScaleDegrees[6][13] = {
    {-1},
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, -1},
    {0, 2, 4, 5, 7, 9, 11, -1},
    {0, 2, 3, 5, 7, 8, 10, -1},
    {0, 2, 4, 7, 9, -1},
    {0, 3, 5, 7, 10, -1},
};

float tuned_speed(float speed, int tune, int *note) {
    if (note) *note = 0;
    const float size = speed < 0.0f ? -speed : speed;
    if (tune <= 0 || tune > 5 || size < 1.0f / 16.0f) return speed;
    const float semis = 12.0f * enaga::dsp::log2(size);
    const int octave = int(semis * (1.0f / 12.0f) + 8.0f) - 8;          // floor, from four octaves down
    const float within = semis - 12.0f * float(octave);                  // 0-12
    int best = 12;                                                       // the next octave's root
    float best_d = 12.0f - within;
    for (const int8_t *d = kScaleDegrees[tune]; *d >= 0; d++) {
        const float diff = within > float(*d) ? within - float(*d) : float(*d) - within;
        if (diff < best_d) { best_d = diff; best = *d; }
    }
    const int n = 12 * octave + best;
    if (note) *note = n;
    const float tuned = enaga::dsp::semitones(float(n));
    return speed < 0.0f ? -tuned : tuned;
}

}  // namespace ceremony

// Used by fmt_bipolar_pct's users (the modulation routing page).
namespace ceremony { void format_depth(int v, char *out, int size, void *) { fmt_bipolar_pct(v, out, size); } }
