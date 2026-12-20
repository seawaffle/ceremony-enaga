// ceremony: the visualizer screen (visual.hpp draws the ink).
#include "app.hpp"

void Ceremony::open_visual() {
    if (!visual_ready_) visual_ready_ = visual_.init(0x1A4Bu);
    visual_.clear();
    for (int t = 0; t < kTracks; t++) {
        visual_triggers_[t] = engine_.track[t].triggers;
        visual_serial_[t] = engine_.track[t].segment_serial;
        visual_level_[t] = 0.0f;
    }
    visual_ms_ = now_;
    enaga::system::frame_rate(30);
    if (!visual_ready_) notice_.show("NOT ENOUGH MEMORY");
}

void Ceremony::draw_visual(enaga::Canvas &canvas) {
    Visual::Track tracks[kTracks];
    bool any_solo = false;
    for (int t = 0; t < kTracks; t++) any_solo = any_solo || engine_.track[t].solo;
    const bool playing = enaga::clock::running();
    for (int t = 0; t < kTracks; t++) {
        const TrackShared &sh = engine_.track[t];
        const bool audible = playing && (any_solo ? sh.solo : !sh.mute);
        const float now = audible ? clamp01(enaga::dsp::sqrt(sh.peak) * 2.0f) : 0.0f;
        visual_level_[t] = now > visual_level_[t] ? now : visual_level_[t] * 0.8f;
        Visual::Track &v = tracks[t];
        v.level = visual_level_[t];
        v.drone = sh.values[kMode] == 0;
        v.crush = sh.effective[kBits] <= 12 || sh.effective[kDecimate] <= 180;
        const float mix = float(sh.effective[kInsertMix]) * 0.01f;   // as heard, its modulator's too
        v.halo = sh.values[kInsert] == kInsertHalo ? mix : 0.0f;
        v.dust = sh.values[kInsert] == kInsertDust ? mix : 0.0f;
        v.hit = audible && sh.triggers != visual_triggers_[t];
        v.cross = audible && sh.segment_serial != visual_serial_[t];
        visual_triggers_[t] = sh.triggers;
        visual_serial_[t] = sh.segment_serial;
    }
    const uint32_t held = engine_.perform_held;
    float held_s[kPerformEffects], amount[kPerformEffects];
    const float push = float(engine_.global[kPerfPush]) * (0.01f / 127.0f);
    for (int e = 0; e < kPerformEffects; e++) {   // amount: as PERFORM's cells show it, the knob and the pressure
        amount[e] = float(engine_.global[kPerfSkip + e]) * 0.01f;
        if ((held >> e) & 1u) amount[e] = clamp01(amount[e] + float(engine_.perform_pressure[e]) * push);
        if (!((held >> e) & 1u)) visual_held_ms_[e] = 0;
        else if (!visual_held_ms_[e]) visual_held_ms_[e] = now_ ? now_ : 1;
        held_s[e] = visual_held_ms_[e] ? float(now_ - visual_held_ms_[e]) * 0.001f : 0.0f;
    }
    const Visual::Knobs knobs = {float(engine_.global[kVisTrail]) * 0.01f, float(engine_.global[kVisStir]) * 0.01f,
                                 float(engine_.global[kVisTear]) * 0.01f, float(engine_.global[kVisPour]) * 0.01f,
                                 float(engine_.global[kVisLathe]) * 0.01f};
    visual_.frame(tracks, knobs, held, held_s, amount, float(now_ - visual_ms_) * 0.001f, canvas.data());
    visual_ms_ = now_;
    int last = -1;   // the knob (or VALUE) last turned, along the bottom
    for (int k = 0; k < 5; k++)
        if (turned_ms_[k] && now_ - turned_ms_[k] < 1200 && (last < 0 || turned_ms_[k] > turned_ms_[last])) last = k;
    if (last >= 0) {
        const int g = last < 4 ? kVisualSlots[last] : kVisLathe;
        const Line line = Line(kGlobalParams[g].name).add(' ').number(engine_.global[g]).add('%');
        canvas.rect(0, 117, 128, 11, 0);
        gfx::tiny(canvas, (128 - gfx::tiny_width(line)) / 2, 120, line, 12);
    }
}

void Ceremony::draw_perform(enaga::Canvas &canvas) {
    draw_header(canvas, false);
    const uint32_t held = engine_.perform_held, feed = engine_.perform_feed;
    static const char *const kCells[kPerformEffects] = {"SKIP", "REV", "DROP", "FRZ", "SEEK", "PHAS", "AGE"};
    const int top = kStageTop + 1;
    for (int e = 0; e < kPerformEffects; e++) {
        const int x = e * 18 + 1, w = 17, h = 20;
        const bool on = (held >> e) & 1u;
        float amount = float(engine_.global[kPerfSkip + e]) * 0.01f;
        if (on) amount = clamp01(amount + float(engine_.perform_pressure[e]) * float(engine_.global[kPerfPush]) * (0.01f / 127.0f));
        if (on) gfx::round_rect(canvas, x, top, w, h, 13);
        else gfx::round_frame(canvas, x, top, w, h, e == perform_shown_ ? 10 : 4);
        gfx::tiny(canvas, x + 1 + (w - 1 - gfx::tiny_width(kCells[e])) / 2, top + 4, kCells[e], on ? 0 : e == perform_shown_ ? 15 : 9);
        gfx::dots(canvas, x + 2, top + 14, w - 4, 2, on ? 8 : 3);
        gfx::hline(canvas, x + 2, top + 14, int(amount * float(w - 4) + 0.5f), on ? 0 : 8);
    }
    const Perform &p = engine_.perform();
    const int wave = top + 25, height = 32, mid = wave + height / 2;
    const uint32_t at = p.at;
    const bool loops = engine_.perform_reader == kPfSkip || engine_.perform_reader == kPfPhase;
    for (int x = 0; x < Perform::kCells; x++) {   // cell `at` is the one being written
        const uint32_t cell = ((at >> 10) + 1u + uint32_t(x)) & uint32_t(Perform::kCells - 1);
        const int half = int(clamp01(enaga::dsp::sqrt(float(p.peaks[cell]) * (1.0f / 255.0f))) * float(height / 2 - 1));
        gfx::vline(canvas, x, mid - half, 2 * half + 1, loops ? 5 : 7);
    }
    gfx::vline(canvas, 127, wave, height, 4);
    if (p.reading) {
        for (int side = 0; side < 2; side++) {   // the left above, the right below
            const int x = 127 - int((at - p.head[side]) >> 10);
            if (x >= 0) gfx::vline(canvas, x, side ? mid : wave, height / 2, 15);
        }
    }
    // AGE wears the picture as it wears the mix: rows fall out of it.
    const int lost = int(p.wear * 12.0f);
    for (int k = 0; k < lost; k++) gfx::hline(canvas, 0, wave + int(gfx::hash(uint32_t(k) + 77u) % uint32_t(height)), 128, 0);
    const int lanes = wave + height + 5;
    for (int t = 0; t < kTracks; t++) {
        const int x = t * 16;
        const bool fed = !feed || ((feed >> t) & 1u), chosen = feed && fed;
        if (chosen) gfx::round_rect(canvas, x, lanes, 15, 11, 13);
        else gfx::round_frame(canvas, x, lanes, 15, 11, fed ? 6 : 2);
        gfx::tiny(canvas, x + 6, lanes + 3, Line().number(t + 1), chosen ? 0 : fed ? 10 : 4);
    }
    draw_knob_strip(canvas, global_page_);
    if ((held >> perform_shown_) & 1u) {   // in the empty cells: where pressure has taken it
        const enaga::ui::Param &param = kGlobalParams[kPerfSkip + perform_shown_];
        const int push = int(engine_.perform_pressure[perform_shown_]) * engine_.global[kPerfPush] / 127;
        int v = engine_.global[kPerfSkip + perform_shown_] + push;
        if (v > param.max) v = param.max;
        char now[16];
        if (param.format) param.format(v, now, sizeof now, nullptr);
        else Line().number(v).add('%').copy_to(now, sizeof now);
        canvas.rect(64, kStripTop, 64, 32, 0);
        gfx::tiny(canvas, 68, kStripTop + 2, "NOW", 7);
        canvas.text(68, kStripTop + 9, now, 15);
    }
}

void Ceremony::draw_mixer(enaga::Canvas &canvas) {
    draw_header(canvas, false);
    draw_group_dots(canvas, mixer_page_, 46);
    bool any_solo = false;
    for (int t = 0; t < kTracks; t++) any_solo = any_solo || engine_.track[t].solo;
    const int group = mixer_page_.group();
    const int top = kStageTop + 1, fader_top = top + 10, fader_h = 52;
    for (int t = 0; t <= kTracks; t++) {
        const bool master = t == kTracks;
        const int x = master ? 115 : t * 14;
        const TrackShared *sh = master ? nullptr : &engine_.track[t];
        const bool audible = master || (any_solo ? sh->solo : !sh->mute);
        const bool held = master ? group == 4 : (group < 2 ? t / 4 == group : group < 4 ? t / 4 == group - 2 : false);
        if (held) gfx::round_frame(canvas, x, top, 13, 79, 4);
        if (master) gfx::tiny(canvas, x + 5, top + 2, "M", 12);
        else if (t == track_) { gfx::round_rect(canvas, x + 2, top + 1, 9, 7, 13); gfx::tiny(canvas, x + 5, top + 2, Line().number(t + 1), 0); }
        else gfx::tiny(canvas, x + 5, top + 2, Line().number(t + 1), audible ? 10 : 4);
        // The fader: a slot, filled to the level, with a cap.
        const float level = master ? float(engine_.global[kMaster]) * 0.01f : float(sh->values[kLevel]) * 0.01f;
        const int fx = x + 5, fill = int(level * float(fader_h));
        for (int y = fader_top; y < fader_top + fader_h; y += 2) canvas.pixel(fx + 1, y, 3);
        for (int y = fader_top + fader_h - fill; y < fader_top + fader_h; y += 2) gfx::hline(canvas, fx, y, 3, audible ? 8 : 3);
        gfx::hline(canvas, fx - 1, fader_top + fader_h - fill, 5, audible ? 15 : 6);
        // The meter beside it.
        const float peak = master ? (engine_.master_peak[0] > engine_.master_peak[1] ? engine_.master_peak[0] : engine_.master_peak[1])
                                  : sh->peak;
        const int m = int(clamp01(enaga::ui::meter_db(peak)) * float(fader_h));
        gfx::vline(canvas, x + 10, fader_top + fader_h - m, m, m > fader_h * 9 / 10 ? 15 : 11);
        if (master) continue;
        // Pan, then mute or solo.
        const int py = fader_top + fader_h + 4, pan = int(float(sh->values[kPan]) * 0.01f * 5.0f);
        gfx::dots(canvas, x + 1, py, 11, 2, 3);
        gfx::round_rect(canvas, x + 5 + pan, py - 1, 3, 3, audible ? 13 : 5);
        if (sh->solo) gfx::tiny(canvas, x + 5, py + 4, "S", 15);
        else if (sh->mute) gfx::tiny(canvas, x + 5, py + 4, "M", 8);
    }
    draw_knob_strip(canvas, mixer_page_);
}

// SCENES: sixteen cells for STEP 1-16. A stored scene shows its eight segments, as positions in the sample, so
// scenes can be told apart at a glance; the last recalled is framed bright.
void Ceremony::draw_scenes(enaga::Canvas &canvas) {
    draw_header(canvas, false);
    const int top = kStageTop + 1;
    for (int n = 0; n < kScenes; n++) {
        const int x = (n % 4) * 32, y = top + (n / 4) * 20, w = 30, h = 18;
        const Snapshot &sc = scenes_[n];
        const bool active = n == active_scene_;
        if (sc.used) gfx::round_rect(canvas, x, y, w, h, 1);
        gfx::round_frame(canvas, x, y, w, h, n == cue_scene_ ? (cue_blink() ? 15 : 3) : active ? 15 : sc.used ? 6 : 3);
        gfx::tiny(canvas, x + 2, y + 2, Line().number(n + 1), active ? 15 : sc.used ? 11 : 5);
        // Drifting: at the cell's right, a mark in its track's row for each track there; blinking, one on its way
        // here; dim, one held by hand.
        if (engine_.global[kSceneDrift]) {
            for (int t = 0; t < kTracks; t++) {
                int grey = drift_.at(t) == n ? (drift_.held(t, now_) ? 7 : 15) : 0;
                if (drift_.going(t) == n && cue_blink()) grey = 15;
                if (grey) gfx::hline(canvas, x + w - 4, y + 2 + t * 2, 3, grey);
            }
        }
        if (!sc.used || !sample_.data) continue;
        // The fingerprint, right of the number: a row per track, its segment's place in the sample.
        const int fx = x + 10, fw = w - 15;
        for (int t = 0; t < kTracks; t++) {
            const TrackSnapshot &ts = sc.tracks[t];
            const int ly = y + 2 + t * 2;
            const int a = int(uint64_t(ts.segment_start) * uint32_t(fw) / sample_.frames);
            int b = int(uint64_t(ts.segment_end) * uint32_t(fw) / sample_.frames);
            if (b <= a) b = a + 1;
            const int grey = ts.mute ? 3 : 5 + ts.values[kLevel] / 10;
            gfx::dots(canvas, fx, ly, fw, 4, 2);
            gfx::hline(canvas, fx + a, ly, b - a, grey > 15 ? 15 : grey);
        }
    }
    draw_knob_strip(canvas, global_page_);
    canvas.rect(65, kStripTop + 1, 63, 30, 0);   // the two cells without a knob say how scenes work
    gfx::tiny(canvas, 66, kStripTop + 6, "STEP", 12);
    gfx::tiny(canvas, 104, kStripTop + 6, "RECALL", 7);
    gfx::tiny(canvas, 66, kStripTop + 16, "F1 + STEP", 12);
    gfx::tiny(canvas, 104, kStripTop + 16, "STORE", 7);
}
