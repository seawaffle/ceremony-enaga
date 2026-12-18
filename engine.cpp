#include "engine.hpp"

#include <enaga/app.hpp>
#include <enaga/clock.hpp>

#include "loops.h"
#include "project.hpp"

namespace ceremony {

using namespace enaga::dsp;

namespace {

constexpr float kRate = float(ENAGA_SAMPLE_RATE);
constexpr int kBlock = ENAGA_BLOCK_FRAMES;
constexpr int kFadeFrames = 32;              // de-click on retrigger
constexpr int kStrikeBlocks = 3;             // LPG: how long a strike listens for how loud it is (4 ms)
constexpr uint32_t kSeepMost = 45000;        // blocks: 60 s
constexpr int kBarTicks = 4 * 96;
constexpr float kTiltC = 0.90058f;           // exp(-2 pi 800 / 48000), the overdrive's tone split
constexpr float kGateStep = 1.0f / 240.0f;   // the transport fade: 5 ms

inline float square_root(float x) { return x > 1e-20f ? exp2(0.5f * log2(x)) : 0.0f; }

}  // namespace

void Engine::init() {
    for (int p = 0; p < kTrackParamCount; p++) {
        const enaga::ui::Param &d = kTrackParams[p];
        param_lo_[p] = float(d.min);
        param_hi_[p] = float(d.max);
        param_range_[p] = float(d.max - d.min);
        param_can_[p] = modulatable(p) ? 1 : 0;
    }
    // ceremony's crusher for bits 1-15, tabulated over -1..1: mu-law compress, quantise to 2^bits, expand.
    crush_tables_ = new int16_t[15 * (kCrushSize + 1)];
    for (int bits = 1; bits <= 15; bits++) {
        int16_t *table = crush_tables_ + (bits - 1) * (kCrushSize + 1);
        const float levels = float(1 << bits), inv_levels = reciprocal(levels);
        const float c0 = float(16 - bits) * (1.0f / 15.0f);
        const float mu = 255.0f * c0 * c0 * 0.4f;
        const float log_1mu = log2(1.0f + mu), inv_log = reciprocal(log_1mu), inv_mu = reciprocal(mu);
        for (int i = 0; i <= kCrushSize; i++) {
            float x = float(i) * (2.0f / kCrushSize) - 1.0f;
            float sign = x < 0 ? -1.0f : 1.0f;
            float v = sign * log2(1.0f + mu * x * sign) * inv_log;
            float q = float(floor_int((v + 1.0f) * 0.5f * levels)) * inv_levels * 2.0f - 1.0f;
            float qs = q < 0 ? -1.0f : 1.0f;
            float y = clamp(qs * (exp2(q * qs * log_1mu) - 1.0f) * inv_mu, -1.0f, 1.0f);
            table[i] = int16_t(floor_int(y * 32767.0f + 0.5f));
        }
    }
    perform_.init();
    delay_.init();
    reverb_.init();
    for (int t = 0; t < kTracks; t++) {
        tracks_[t].mods.reset(uint32_t(42 + t) * 2654435761u);
        tracks_[t].insert.init(uint32_t(42 + t) * 2246822519u);
        for (int p = 0; p < kTrackParamCount; p++) {
            track[t].values[p] = int16_t(kTrackParams[p].initial);
            track[t].route[p] = -1;
        }
        for (int m = 0; m < kMods; m++)
            for (int p = 0; p < kModParamCount; p++) track[t].mods[m][p] = int16_t(kModParams[p].initial);
    }
    for (int p = 0; p < kGlobalParamCount; p++) global[p] = int16_t(kGlobalParams[p].initial);
}

void Engine::reset_dsp(Track &tr) {
    for (float &x : tr.srr) x = 0;
    tr.tilt[0] = tr.tilt[1] = 0;
    tr.fade = kFadeFrames;
    tr.strike = kStrikeBlocks;   // LPG: a hit, or a drone from its start
    tr.insert.strike();          // BOUNCE
}

void Engine::load_track(int t, const TrackSnapshot &s, bool gates) {
    TrackShared &sh = track[t];
    for (int p = 0; p < kTrackParamCount; p++) {
        sh.values[p] = s.values[p];
        sh.route[p] = s.route[p];
        sh.depth[p] = s.depth[p];
    }
    for (int m = 0; m < kMods; m++)
        for (int p = 0; p < kModParamCount; p++) sh.mods[m][p] = s.mods[m][p];
    if (!gates) return;
    sh.mute = s.mute;
    sh.solo = s.solo;
}

// The serials are the main context's to write: here the tracks' own copies are put out of step with them instead,
// which the block then sees as a new segment and a reset.
void Engine::take_cue() {
    const TrackSnapshot *scene = cue_;
    PerlinGrid *const *grids = cue_grids_;
    for (int t = 0; t < kTracks; t++) {
        change_track(t, scene[t], grids[t], true);
        tracks_[t].reset_serial = track[t].reset_serial - 1;
    }
    cue_ = nullptr;
    cues_taken_ = cues_taken_ + 1;
}

// One track, without the reset: its level and pan glide, its filter rings on.
void Engine::take_seep(int t) {
    change_track(t, *seep_[t], seep_grid_[t], false);
    seep_[t] = nullptr;
    seeps_taken_[t] = seeps_taken_[t] + 1;
}

void Engine::change_track(int t, const TrackSnapshot &s, PerlinGrid *grid, bool gates) {
    TrackShared &sh = track[t];
    load_track(t, s, gates);
    sh.segment_start = s.segment_start;
    sh.segment_end = s.segment_end;
    if (grid) sh.grid = grid;
    tracks_[t].serial = sh.segment_serial - 1;
    tracks_[t].pending = -1;   // a swung trigger still to come was the old one's
    changes_ = changes_ + 1;
}

void Engine::settings_for(int t, Settings &s, const float *mod) {
    TrackShared &sh = track[t];
    float v[kTrackParamCount];
    static_assert(kMods == 4, "cer_settings takes routes 0-3");
    // Read once a block, and in a kernel compiled apart (no caching across calls): volatile isn't needed in it.
    cer_settings(const_cast<const int16_t *>(sh.values), const_cast<const int8_t *>(sh.route),
                 const_cast<const int8_t *>(sh.depth), param_can_, mod, param_lo_, param_hi_, param_range_, v,
                 const_cast<int16_t *>(sh.effective), kTrackParamCount);
    s.sequence = v[kMode] >= 0.5f;
    s.division = int(v[kDivision]);
    if (s.division >= kDivisionCount) s.division %= kDivisionCount;   // never, from the knob: no divide each block
    s.rate = tuned_speed(v[kSpeed] * 0.01f, global[kTune]);   // the knob and its modulator's together: a melody
    if (global[kTune]) sh.effective[kSpeed] = int16_t(s.rate * 100.0f + (s.rate < 0.0f ? -0.5f : 0.5f));
    s.wx = int(v[kPerlinX] + 0.5f);
    s.wy = int(v[kPerlinY] + 0.5f);
    if (s.wx > kMaxWindowPos) s.wx = kMaxWindowPos;
    if (s.wy > kMaxWindowPos) s.wy = kMaxWindowPos;
    s.threshold = v[kThreshold] * 0.01f;
    s.filter = int(v[kFilterType]);
    s.cutoff = cutoff_hz(v[kCutoff]);
    s.resonance = v[kResonance] * 0.01f;
    s.filter_d = v[kFilterD] * 0.01f;
    s.drive = v[kDrive] * 0.01f;
    s.tone = v[kTone] * 0.01f;
    s.bits = int(v[kBits]);             // truncated, as ceremony does
    s.decimate = v[kDecimate] >= 199.5f ? kRate : decimate_hz(v[kDecimate]);
    s.level = v[kLevel] * 0.01f;
    s.pan = v[kPan] * 0.01f;
    s.send_d = v[kDelaySend] * 0.01f;
    s.send_r = v[kReverbSend] * 0.01f;
    s.insert = int(v[kInsert]);
    s.insert_a = v[kInsertA] * 0.01f;
    s.insert_b = v[kInsertB] * 0.01f;
    s.insert_mix = v[kInsertMix] * 0.01f;
    s.creep = v[kCreep];
}

float Engine::sweep(int t, uint32_t start, uint32_t end) const {
    if (end <= start) return 0.0f;
    const float rate = track[t].rate;
    return (rate < 0 ? -rate : rate) * (0.05f * kRate) / float(end - start);
}

void Engine::trail(int t, uint32_t start, uint32_t end, int w, float *out) const {
    for (int x = 0; x < w; x++) out[x] = 0.0f;
    if (end <= start || w <= 0) return;
    const float scale = float(w) / float(end - start);
    const float move = track[t].rate * float(ENAGA_BLOCK_FRAMES) * scale;   // columns a block
    const bool once = track[t].effective[kMode] != 0;                       // a sequence's hit doesn't loop round
    const uint32_t count = trail_count_;
    float light = 1.65f;   // held at 1 for 25 ms, so that a loop up to that long is lit evenly
    for (uint32_t age = 1; age <= kTrailRead && age <= count; age++, light *= 0.9737f) {   // exp(-1.33 / 50 ms)
        const uint32_t at = trail_[(count - age) % kTrailBlocks][t];
        if (at < start || at >= end) continue;   // silent, or from the segment before this one
        const float a = float(at - start) * scale;
        float lo = move < 0 ? a + move : a, hi = move < 0 ? a : a + move;
        if (hi - lo >= float(w)) { lo = 0; hi = float(w - 1); }   // all the way round
        const int first = floor_int(lo), last = floor_int(hi);
        for (int c = first; c <= last; c++) {
            int x = c;
            if (x < 0 || x >= w) {
                if (once) continue;
                x += x < 0 ? w : -w;
            }
            if (x >= 0 && x < w && out[x] < light) out[x] = light < 1.0f ? light : 1.0f;
        }
    }
}

void Engine::segment_now(int t, uint32_t &start, uint32_t &end) const {
    const TrackShared &sh = track[t];
    start = sh.segment_start;
    end = sh.segment_end;
    const uint32_t a = sh.now_start, b = sh.now_end;
    // Taken up, and whole (the audio context may have come in between the two reads): the same length.
    if (sh.now_serial == sh.segment_serial && b > a && b - a == end - start) { start = a; end = b; }
}

// CREEP: the segment slides through the sample, its own length going by from once in 10 minutes to once a second, and
// wraps round at either end of the sample. While the step is short of a segment the playhead stays on the frame it was
// on, so the loop only changes where it comes round (no click); the jump at a wrap is heard.
void Engine::creep(Track &tr, float amount, uint32_t frames, int n) {
    const uint32_t len = tr.home_end > tr.home_start ? tr.home_end - tr.home_start : 0;
    const float hz = creep_hz(amount);
    if (len == 0 || len >= frames || hz == 0.0f) return;
    const uint32_t span = frames - len + 1;   // the starts a segment can have
    if (tr.home_start >= span) return;
    tr.creep_frac += hz * float(len) * float(n) * (1.0f / kRate);
    const int whole = floor_int(tr.creep_frac);
    if (!whole) return;
    tr.creep_frac -= float(whole);
    int32_t c = int32_t(tr.creep) + whole;   // a step is far short of the sample: once round at most
    while (c < 0) c += int32_t(span);
    while (c >= int32_t(span)) c -= int32_t(span);
    tr.creep = uint32_t(c);
    uint32_t start = tr.home_start + tr.creep;
    if (start >= span) start -= span;
    const int32_t d = int32_t(start) - int32_t(tr.start);
    tr.start = start;
    tr.end = start + len;
    if (d <= -int32_t(len) || d >= int32_t(len)) return;
    const float flen = float(len);
    float *const indices[2] = {&tr.index, &tr.twin_index};
    for (float *index : indices) {
        *index -= float(d);
        if (*index < 0.0f) *index += flen;
        else if (*index >= flen) *index -= flen;
    }
}

// Plays the segment into l[from..to), r[from..to).
void Engine::play(Track &tr, const Settings &s, float *l, float *r, int from, int to) {
    const Sample *sample = sample_;
    const uint32_t len = tr.end > tr.start ? tr.end - tr.start : 0;
    if (!sample || len == 0 || (s.sequence && tr.idle) || to <= from) {
        for (int i = from; i < to; i++) l[i] = r[i] = 0;
        return;
    }
    const float flen = float(len);
    if (tr.index < 0 || tr.index >= flen) tr.index = 0;
    const float rate = s.rate * float(sample->rate) * (1.0f / kRate);
    int count = to - from;
    bool ends = false;
    if (s.sequence && rate != 0) {   // a one-shot: how many frames are left before it runs off the segment
        float left = rate > 0 ? (flen - tr.index) * reciprocal(rate) : tr.index * reciprocal(-rate) + 1.0f;
        int m = rate > 0 ? -floor_int(-left) : floor_int(left);
        if (m <= count) { count = m < 0 ? 0 : m; ends = true; }   // =: or one that ends with the block starts again
    }
    const int16_t *base = sample->data + tr.start * sample->channels;
    const float before = tr.index;
    if (sample->channels == 2) cer_play_stereo(base, len, &tr.index, rate, l + from, r + from, count);
    else cer_play_mono(base, len, &tr.index, rate, l + from, r + from, count);
    if (!s.sequence && (rate > 0 ? tr.index < before : tr.index > before)) {   // round again
        tr.strike = kStrikeBlocks;
        tr.insert.strike();
    }
    if (tr.index < 0 || tr.index >= flen) tr.index = 0;   // a rate beyond a tiny segment's length
    for (int i = from; i < from + count && tr.fade > 0; i++, tr.fade--) {
        const float g = 1.0f - float(tr.fade) * (1.0f / kFadeFrames);
        l[i] *= g;
        r[i] *= g;
    }
    if (ends) {
        tr.idle = true;
        for (int i = from + count; i < to; i++) l[i] = r[i] = 0;
    }
}

// The TWIN insert: the segment again from a playhead of its own, a little faster (DRIFT), so it slides out of step with
// the first and, over a loop, back in. WIDTH parts them, the first to the left and the twin to the right.
void Engine::play_twin(Track &tr, const Settings &s, float *l, float *r, int from, int to) {
    if (s.insert != kInsertTwin || to <= from) return;
    float tl[kBlock], tr_[kBlock];
    const float index = tr.index;
    const bool idle = tr.idle;
    const int fade = tr.fade;
    tr.index = tr.twin_index;
    tr.idle = tr.twin_idle;
    tr.fade = tr.twin_fade;
    Settings twin = s;
    twin.rate = s.rate * (1.0f + twin_drift(s.insert_a));
    play(tr, twin, tl, tr_, from, to);
    tr.twin_index = tr.index;
    tr.twin_idle = tr.idle;
    tr.twin_fade = tr.fade;
    tr.index = index;
    tr.idle = idle;
    tr.fade = fade;
    const float apart = 1.0f - s.insert_b, mix = s.insert_mix;
    const float own_l = 1.0f - 0.3f * mix, own_r = own_l * (1.0f - mix + mix * apart), other_l = mix * apart;
    for (int i = from; i < to; i++) {
        l[i] = own_l * l[i] + other_l * tl[i];
        r[i] = own_r * r[i] + mix * tr_[i];
    }
}

void Engine::fire(int t, Track &tr, const Settings &s) {
    tr.step = (tr.step + 1) % kSteps;    // a pattern starting over (-1) plays its first step
    PerlinGrid *grid = track[t].grid;
    if (!grid || !perlin_trigger(*grid, s.wx, s.wy, tr.step, s.threshold)) return;
    const uint32_t len = tr.end > tr.start ? tr.end - tr.start : 0;
    tr.index = s.rate >= 0 || len == 0 ? 0.0f : float(len) - 1.0f;
    tr.idle = false;
    reset_dsp(tr);
    tr.twin_index = tr.index;
    tr.twin_idle = false;
    tr.twin_fade = tr.fade;
    for (int k = 0; k < kTracks; k++) tracks_[k].mods.trigger(t, k, track[k].mods);   // its own, and any following it
    track[t].triggers = track[t].triggers + 1;
}

// Sample-rate reduction, bit crushing, overdrive with its tone tilt, then the filter.
void Engine::colour(Track &tr, const Settings &s, float *l, float *r, int n) {
    if (s.decimate < kRate) {
        const float target = clamp(s.decimate, 100.0f, kRate);
        const float x = 1.0f - target * (1.0f / kRate);
        cer_reduce(l, r, n, kRate * reciprocal(target), x * x * 0.3f, clamp(3.0f * target * (1.0f / kRate), 0.5f, 1.0f),
                   tr.srr);
    }
    if (s.bits < 16) {   // the mu-law crusher, from its table
        const int16_t *table = crush_tables_ + (s.bits < 1 ? 0 : s.bits - 1) * (kCrushSize + 1);
        cer_crush(l, n, table, kCrushSize);
        cer_crush(r, n, table, kCrushSize);
    }
    {   // the clamp (16 bits: the crusher clamps for itself), the overdrive, never bypassed, and the tilt
        const float a = s.drive, d = 1.0f + 9.0f * a;
        const float makeup = reciprocal(1.0f + 0.1f * (d - 1.0f));
        const float lo = 2.0f * (1.0f - s.tone), hi = 2.0f * s.tone;
        // TONE 50 tilts nothing (lp + (y - lp) is y), so its lowpass is left out; it restarts from the last sample
        // when TONE moves off 50, where the difference that makes is scaled by how little it moved.
        const bool tilt = lo != 1.0f || hi != 1.0f;
        cer_drive_stereo(l, r, n, a, d, makeup, tilt, kTiltC, lo, hi, tr.tilt);
        if (!tilt) { tr.tilt[0] = l[n - 1]; tr.tilt[1] = r[n - 1]; }
    }
    if (&tr - tracks_ == scope_track) {   // FILTER's spectrum
        uint32_t at = scope_at;
        for (int i = 0; i < n; i++, at++) scope[at & (kScope - 1)] = 0.5f * (l[i] + r[i]);
        scope_at = at;
    }

    // LPG: struck (a hit, a drone's loop come round), the gate opens as far as the cut is loud, then closes over
    // DECAY, taking the cutoff down from the knob's toward 40 Hz and the level with it, as one.
    const bool lpg = s.filter == kLowPassGate;
    const float was = tr.lpg;
    float cutoff = s.cutoff;
    if (lpg) {
        if (tr.strike > 0) {
            tr.strike--;
            const float open = clamp(0.3f + 0.9f * cer_peak2(l, r, n), 0.0f, 1.0f);
            if (open > tr.lpg) tr.lpg = open;
        } else {
            tr.lpg *= exp2(-float(n) * reciprocal(kRate * 0.6931f * lpg_decay_s(int(s.filter_d * 100.0f + 0.5f))));
        }
        cutoff = cutoff > 40.0f ? 40.0f * exp2(tr.lpg * log2(cutoff * (1.0f / 40.0f))) : cutoff;
    } else {
        tr.strike = 0;
    }
    const float width = s.filter == kNotch ? s.filter_d : 0.0f;   // (the only knob D in the curve)
    if (s.filter != tr.filter_type || cutoff - tr.cutoff > 0.1f || tr.cutoff - cutoff > 0.1f ||
        s.resonance - tr.resonance > 0.01f || tr.resonance - s.resonance > 0.01f || width != tr.width) {
        tr.filter_type = s.filter;
        tr.cutoff = cutoff;
        tr.resonance = s.resonance;
        tr.width = width;
        filter_design(s.filter, cutoff, s.resonance, width, tr.c1, tr.c2);
    }
    const float k1[5] = {tr.c1.b0, tr.c1.b1, tr.c1.b2, tr.c1.a1, tr.c1.a2};
    const float k2[5] = {tr.c2.b0, tr.c2.b1, tr.c2.b2, tr.c2.a1, tr.c2.a2};
    if (s.filter <= kBandPass && s.filter_d > 0.0f) {   // BODY: a saturator after the first stage, in its own loop too
        const float body = s.filter_d, k = 1.0f + 7.0f * body, c = 0.25f * body * body;   // drive, and a lean
        const float fc = c - c * c * c * (1.0f / 6.75f), slope = 1.0f - c * c * (1.0f / 2.25f);
        cer_biquad2_body_stereo(l, r, n, k1, k2, tr.filter_state, k, c, fc, reciprocal(k * slope));
    } else {
        cer_biquad2_stereo(l, r, n, k1, k2, tr.filter_state);
    }
    if (lpg) {   // the level with the gate, glided across the block
        const float step = (tr.lpg - was) * (1.0f / float(n));
        for (int i = 0; i < n; i++) {
            const float g = was + step * float(i + 1);
            l[i] *= g;
            r[i] *= g;
        }
    }
}

void Engine::render(const float *, float *out, uint32_t frames) {
    const int n = int(frames) > kBlock ? kBlock : int(frames);
    sample_seen_ = sample_serial_;
    const Sample *sample = sample_;

    enaga::clock::State clock = enaga::clock::state();
    const enaga::clock::Tick *ticks = block_ticks;
    const uint32_t tick_count = enaga::clock::ticks(block_ticks, 32);
    block_tick_count = tick_count;
    block_running = clock.running != 0;
    const float tempo = clock.tempo > 1.0f ? clock.tempo : 120.0f;
    const float frames_per_tick = kRate * 60.0f * reciprocal(tempo * 96.0f);
    const float swing = (float(global[kSwing]) - 50.0f) * (1.0f / 50.0f);

    // Tick 0 is the transport started from the top (going on from where it stopped skips it): every track starts over,
    // muted ones too, so a piece begins the same way each time.
    bool from_top = false;
    for (uint32_t k = 0; k < tick_count; k++) from_top = from_top || ticks[k].tick == 0;

    if (cue_) {   // a scene waiting: in the block its tick falls in, or once stopped and faded out
        bool now = !clock.running && gate_ <= 0.0f;
        for (uint32_t k = 0; k < tick_count; k++) now = now || ticks[k].tick % cue_every_ == 0;
        if (now) take_cue();
    }

    bool any_solo = false;
    for (int t = 0; t < kTracks; t++) any_solo = any_solo || track[t].solo;

    float mix_l[kBlock] = {}, mix_r[kBlock] = {};
    // The performance effects' bus: the mix itself while every track feeds them.
    const uint32_t feed = perform_feed;
    float feed_l[kBlock], feed_r[kBlock];
    for (int i = 0; i < n && feed; i++) feed_l[i] = feed_r[i] = 0;
    float del_l[kBlock] = {}, del_r[kBlock] = {}, rev_l[kBlock] = {}, rev_r[kBlock] = {};
    float rms[kTracks];

    // The transport fade for the block, applied to the master and to the tracks sent to the computer.
    const float gate_target = clock.running ? 1.0f : 0.0f;
    float gate[kBlock];
    for (int i = 0; i < n; i++) {
        gate_ += gate_ < gate_target ? kGateStep : gate_ > gate_target ? -kGateStep : 0.0f;
        gate_ = clamp(gate_, 0.0f, 1.0f);
        gate[i] = gate_;
    }
    // Out 1-8 on the computer's Multitrack device: each track after its level and pan, without the sends' returns
    // or the master. Only while a computer records them, and not while the transport is silent.
    const bool stems = enaga::usb::outputs() >= kTracks && (gate[0] > 0.0f || gate[n - 1] > 0.0f);

    for (int t = 0; t < kTracks; t++) {
        TrackShared &sh = track[t];
        Track &tr = tracks_[t];
        sh.grid_seen = sh.grid_serial;
        rms[t] = 0;
        trail_[trail_count_ % kTrailBlocks][t] = kSilent;

        const bool audible = (any_solo ? sh.solo : !sh.mute) && sample;
        if (!seep_[t]) {
            if (tr.leaving) tr.fade = kFadeFrames;   // called off with its loop faded out: in again
            tr.leaving = false;
            tr.seep_blocks = 0;
        } else if (clock.running && audible) {
            bool round = tr.leaving;
            if (sh.values[kMode] && (tr.step < 0 || tr.step == kSteps - 1)) {   // its next step would be the first
                const uint32_t div = uint32_t(kDivisionTicks[sh.values[kDivision]]);
                for (uint32_t k = 0; k < tick_count; k++) round = round || ticks[k].tick % kBarTicks % div == 0;
            }
            if (round) { take_seep(t); tr.leaving = false; tr.seep_blocks = 0; }
            else tr.seep_blocks++;
        }

        if (sh.segment_serial != tr.serial) {
            tr.serial = sh.segment_serial;
            tr.start = tr.home_start = sh.segment_start;
            tr.end = tr.home_end = sh.segment_end;
            tr.creep = 0;
            tr.creep_frac = 0;
            tr.index = 0;
            tr.idle = true;
            tr.step = -1;
            tr.fade = kFadeFrames;
            tr.twin_on = false;
            tr.insert.recatch();
        }
        if (from_top) {
            tr.start = tr.home_start;   // CREEP from home again: a piece begins the same way each time
            tr.end = tr.home_end;
            tr.creep = 0;
            tr.creep_frac = 0;
            tr.index = 0;
            tr.idle = true;
            tr.step = -1;
            tr.pending = -1;
            reset_dsp(tr);
            tr.mods.restart();
            tr.insert.reset();
            tr.twin_on = false;
        }
        if (sample) {   // keep a stale segment inside a new sample (home, and creep from there again)
            if (tr.home_end > sample->frames || tr.end > sample->frames) {
                if (tr.home_end > sample->frames) tr.home_end = sample->frames;
                if (tr.home_start >= tr.home_end) tr.home_start = tr.home_end > 0 ? tr.home_end - 1 : 0;
                tr.start = tr.home_start;
                tr.end = tr.home_end;
                tr.creep = 0;
                tr.creep_frac = 0;
            }
        } else {
            tr.start = tr.end = tr.home_start = tr.home_end = 0;
            tr.creep = 0;
        }
        if (sh.reset_serial != tr.reset_serial) {
            tr.reset_serial = sh.reset_serial;
            reset_dsp(tr);
            tr.snap = true;
        }

        sh.now_start = tr.start;
        sh.now_end = tr.end;
        sh.now_serial = tr.serial;
        if (!audible) {   // ceremony skips inaudible tracks entirely
            sh.sounding = false;
            sh.peak = 0;
            tr.pending = -1;
            continue;
        }

        float mod[kMods];
        tr.mods.step(sh.mods, uint32_t(n), tempo, rms_, mod);
        for (int m = 0; m < kMods; m++) sh.mod_out[m] = mod[m];
        Settings s;
        settings_for(t, s, mod);

        if (tr.mode != int(s.sequence)) {
            tr.mode = int(s.sequence);
            tr.index = 0;
            tr.twin_on = false;
            tr.idle = s.sequence;
        }
        if (s.wx != tr.wx || s.wy != tr.wy) {   // a new window starts its pattern over
            tr.wx = s.wx;
            tr.wy = s.wy;
            tr.step = -1;
        }
        if (clock.running) {   // only while playing: stopped, the segments stay put
            creep(tr, s.creep, sample->frames, n);
            sh.now_start = tr.start;
            sh.now_end = tr.end;
        }

        // The block's trigger points, in frames.
        int events[40];
        int event_count = 0;
        if (s.sequence && clock.running) {
            if (tr.pending >= 0) {
                if (tr.pending < n) { events[event_count++] = tr.pending; tr.pending = -1; }
                else tr.pending -= n;
            }
            const int div_ticks = kDivisionTicks[s.division];
            for (uint32_t k = 0; k < tick_count && event_count < 32; k++) {
                const uint32_t pos = ticks[k].tick % kBarTicks;
                if (pos % uint32_t(div_ticks) != 0) continue;
                const uint32_t idx = pos / uint32_t(div_ticks);
                int frame = int(ticks[k].frame);
                if ((idx & 1) && swing > 0 && division_swings(s.division))
                    frame += int(swing * float(div_ticks) * 0.5f * frames_per_tick);
                if (frame < n) events[event_count++] = frame;
                else tr.pending = frame - n;
            }
            for (int a = 1; a < event_count; a++)       // in order (a swung one may come after a later tick)
                for (int b = a; b > 0 && events[b] < events[b - 1]; b--) {
                    int x = events[b]; events[b] = events[b - 1]; events[b - 1] = x;
                }
        } else {
            tr.pending = -1;
        }

        if (s.insert == kInsertTwin && !tr.twin_on) {   // it sets out from where the first is
            tr.twin_index = tr.index;
            tr.twin_idle = tr.idle;
            tr.twin_fade = tr.fade;
        }
        tr.twin_on = s.insert == kInsertTwin;

        float l[kBlock], r[kBlock];
        int at = 0;
        for (int e = 0; e < event_count; e++) {
            play(tr, s, l, r, at, events[e]);
            play_twin(tr, s, l, r, at, events[e]);
            at = events[e];
            fire(t, tr, s);
        }
        if (!(s.sequence && tr.idle)) trail_[trail_count_ % kTrailBlocks][t] = tr.start + uint32_t(tr.index > 0 ? tr.index : 0);
        // A drone with a change waiting: the block its loop comes round in is its last, faded out (from 60 s on, any
        // block: a modulated SPEED can keep a loop from ever ending).
        if (seep_[t] && clock.running && !s.sequence) {
            const float rate = s.rate * float(sample->rate) * (1.0f / kRate), len = float(tr.end - tr.start);
            tr.leaving = tr.seep_blocks >= kSeepMost || rate == 0.0f ||
                         (rate > 0.0f ? tr.index + rate * float(n) >= len : tr.index + rate * float(n) < 0.0f);
        }
        play(tr, s, l, r, at, n);
        play_twin(tr, s, l, r, at, n);
        if (tr.leaving) {
            for (int i = 0; i < n; i++) {
                const float g = float(n - 1 - i) * (1.0f / kBlock);
                l[i] *= g;
                r[i] *= g;
            }
        }
        if (s.insert != kInsertOff) tr.insert.before(s.insert, s.insert_a, s.insert_b, s.insert_mix, l, r, n);
        colour(tr, s, l, r, n);
        if (s.insert == kInsertChime || s.insert >= kInsertHalo) tr.insert.after(s.insert, s.insert_a, s.insert_b, s.insert_mix, l, r, n);

        // Level and pan: smoothed per block (20 ms), ramped across it.
        const float a = tr.snap ? 0.0f : 0.9355f;   // exp(-1 / (0.02 s x 750 blocks a second))
        tr.snap = false;
        tr.level = a * tr.level + (1.0f - a) * s.level;
        tr.pan = a * tr.pan + (1.0f - a) * s.pan;
        const float angle = (tr.pan + 1.0f) * 0.125f;   // turns: (pan + 1) pi / 4
        const float target_l = tr.level * cos_turns(angle), target_r = tr.level * sin_turns(angle);
        if (a == 0.0f) { tr.gain_l = target_l; tr.gain_r = target_r; }
        const float inv_n = reciprocal(float(n));
        const float step_l = (target_l - tr.gain_l) * inv_n, step_r = (target_r - tr.gain_r) * inv_n;
        if (stems) {
            float stereo[2 * kBlock];
            cer_stem(l, r, n, tr.gain_l, tr.gain_r, step_l, step_r, gate, stereo);
            enaga::usb::send(t + 1, stereo, uint32_t(n));
        }
        float peak = 0;
        const bool fed = (feed >> t) & 1u;
        const float sum = cer_mix(l, r, n, &tr.gain_l, &tr.gain_r, step_l, step_r, s.send_d, s.send_r,
                                  fed ? feed_l : mix_l, fed ? feed_r : mix_r,
                                  del_l, del_r, rev_l, rev_r, &peak);
        rms[t] = square_root(sum * 0.5f * inv_n);
        sh.peak = peak;
        sh.step = tr.step < 0 ? 0 : tr.step;
        sh.sounding = !(s.sequence && tr.idle) && sample;
        sh.playhead = tr.start + uint32_t(tr.index > 0 ? tr.index : 0);
        sh.rate = s.rate * float(sample->rate) * (1.0f / kRate);
    }
    trail_count_ = trail_count_ + 1;
    for (int t = 0; t < kTracks; t++) rms_[t] = rms[t];

    bool freeze;
    float frozen_wear;   // FREEZE: how much more than its own WEAR eats the loop, and ERODE the reverb
    // The performance effects, before the delay and reverb return: a skip cuts up the tracks, not their echoes.
    const uint32_t held = perform_held;
    {
        Perform::Settings ps;
        ps.held = held;
        ps.reader = perform_reader;
        ps.beat = frames_per_tick * 96.0f;
        const float reach = float(global[kPerfPush]) * (0.01f / 127.0f);
        for (int e = 0; e < kPerformEffects; e++) {
            const bool on = (held >> e) & 1u;
            perform_push_[e] = on ? perform_push_[e] + 0.05f * (float(perform_pressure[e]) * reach - perform_push_[e]) : 0.0f;
            ps.amount[e] = clamp(float(global[kPerfSkip + e]) * 0.01f + perform_push_[e], 0.0f, 1.0f);
        }
        perform_.process(feed ? feed_l : mix_l, feed ? feed_r : mix_r, n, ps);
        freeze = (held >> kPfFreeze) & 1u;
        frozen_wear = ps.amount[kPfFreeze];
    }
    if (feed) for (int i = 0; i < n; i++) { mix_l[i] += feed_l[i]; mix_r[i] += feed_r[i]; }

    // The shared delay and reverb.
    {
        Echo::Settings es;
        const int time = global[kDelayTime];
        es.seconds = delay_time_s(time, float(global[kBpm]));
        if (time < kDelaySynced) es.seconds = Echo::fit(es.seconds);   // slow tempos: halved until it fits
        es.feedback = float(global[kDelayFeedback]) * 0.01f;
        es.tone = float(global[kDelayTone]) * 0.01f;
        es.ping_pong = global[kDelayPingPong] != 0;
        es.loss = float(global[kDelayLoss]) * 0.01f;
        es.wobble = float(global[kDelayWobble]) * 0.01f;
        es.skip = float(global[kDelaySkip]) * 0.01f;
        es.smear = float(global[kDelaySmear]) * 0.01f;
        es.freeze = freeze;
        if (freeze) {
            es.loss = clamp(es.loss + 0.5f * frozen_wear, 0.0f, 1.0f);
            es.skip = clamp(es.skip + 0.6f * frozen_wear, 0.0f, 1.0f);
        }
        delay_.set(es);
    }
    {
        Space::Settings rs;
        rs.size = float(global[kReverbSize]) * 0.01f;
        rs.decay_s = reverb_decay_s(global[kReverbDecay]);
        rs.tone = float(global[kReverbTone]) * 0.01f;
        rs.rate = reverb_rate_hz(global[kReverbRate]);
        rs.erode = float(global[kReverbErode]) * 0.01f;
        rs.hold = float(global[kReverbHold]) * 0.01f;
        rs.freeze = freeze;
        if (freeze) rs.erode = clamp(rs.erode + 0.7f * frozen_wear, 0.0f, 1.0f);
        reverb_.set(rs);
    }
    const float delay_return = float(global[kDelayReturn]) * 0.01f;
    const float reverb_return = float(global[kReverbReturn]) * 0.01f;
    float *buses[6] = {del_l, del_r, rev_l, rev_r, mix_l, mix_r};
    for (int b = 0; b < 4; b++) cer_dc_block(buses[b], n, dc_[b]);
    if (delay_return > 0) delay_.process(del_l, del_r, mix_l, mix_r, n, delay_return);
    if (reverb_return > 0) reverb_.process(rev_l, rev_r, mix_l, mix_r, n, reverb_return);

    // Master, clip, transport fade.
    for (int b = 4; b < 6; b++) cer_dc_block(buses[b], n, dc_[b]);
    const float master = float(global[kMaster]) * 0.01f;
    float pl = 0, pr = 0;
    for (int i = 0; i < n; i++) {
        const float yl = soft_clip(mix_l[i] * master) * gate[i], yr = soft_clip(mix_r[i] * master) * gate[i];
        out[2 * i] = yl;
        out[2 * i + 1] = yr;
        const float al = yl < 0 ? -yl : yl, ar = yr < 0 ? -yr : yr;
        if (al > pl) pl = al;
        if (ar > pr) pr = ar;
    }
    for (uint32_t i = uint32_t(n); i < frames; i++) out[2 * i] = out[2 * i + 1] = 0;
    master_peak[0] = pl;
    master_peak[1] = pr;
}

}  // namespace ceremony
