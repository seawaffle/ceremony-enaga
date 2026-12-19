// ceremony: drawing every screen, and the panel's LEDs.
#include "app.hpp"

void Ceremony::draw(enaga::Canvas &canvas) {
    canvas.clear();
    if (text_.active()) {
        text_.draw(canvas);
    } else {
        switch (page_) {
        case kPlay: draw_play(canvas); break;
        case kSlice: draw_slice(canvas); break;
        case kPattern: draw_pattern_screen(canvas); break;
        case kFilter: draw_filter(canvas); break;
        case kColour: draw_colour(canvas); break;
        case kMix: draw_mix(canvas); break;
        case kMod: draw_mod(canvas); break;
        case kOverview: draw_overview(canvas); break;
        case kProject: draw_project(canvas); break;
        case kSample: draw_sample(canvas); break;
        case kFx: draw_fx(canvas); break;
        case kMixer: draw_mixer(canvas); break;
        case kSceneList: draw_scenes(canvas); break;
        case kMenu:
            draw_header(canvas, false);
            list_.draw(canvas, kStageTop, enaga::ui::body_bottom);
            enaga::ui::hint_line(canvas, "OK: CHOOSE  CLR: BACK");
            break;
        case kBrowser:
            draw_header(canvas, false);
            browser_.draw(canvas, kStageTop, enaga::ui::body_bottom);
            if (preview_on_ && preview_.frames()) {   // where the preview is, of how long
                const uint32_t rate = preview_.format().rate;
                enaga::ui::hint_line(canvas, Line().add(mm_ss(preview_.position(), rate).text()).add('/')
                                                 .add(mm_ss(preview_.frames(), rate).text()).add("  OK: OPEN"));
            } else {
                enaga::ui::hint_line(canvas, "OK: OPEN  CLR: BACK");
            }
            break;
        case kBench: draw_bench(canvas); break;
        case kPerform: draw_perform(canvas); break;
        case kVisual: draw_visual(canvas); break;
        }
    }
    draw_glitch(canvas);
    notice_.draw(canvas);
    dialog_.draw(canvas);
}

void Ceremony::update_leds() {
    bool any_solo = false;
    for (int t = 0; t < kTracks; t++) any_solo = any_solo || engine_.track[t].solo;
    for (int t = 0; t < kTracks; t++) {
        const TrackShared &sh = engine_.track[t];
        if (sh.triggers != seen_triggers_[t]) {
            seen_triggers_[t] = sh.triggers;
            flash_ms_[t] = now_;
            // The screen's row slip: a trigger sets one off by chance (about one in six), never sooner than
            // 300 ms after the last, so it stays a surprise rather than a pulse.
            if (now_ - slip_ms_ >= 300 && glitch_random_.next() % 6 == 0) {
                slip_ms_ = now_ ? now_ : 1;
                slip_seed_ = glitch_random_.next();
                slip_track_ = t;
            }
        }
        const bool flash = engine_.global[kFlash] && now_ - flash_ms_[t] < 70;
        const bool audible = any_solo ? sh.solo : !sh.mute;
        int r = 0, g = 0, b = 0;
        if (!audible) r = 2;
        else if (sh.values[kMode]) g = flash ? 10 : 2;       // sequence: green, flashing on triggers
        else b = sh.sounding ? 3 : 1;                       // drone: blue
        if (sh.solo) { r = 0; g = 6; b = 6; }
        if (performing()) {   // the tracks that feed the effects, warm; with none chosen, all of them, faintly
            const uint32_t feed = engine_.perform_feed;
            const int glow = !feed ? 2 : (feed >> t) & 1u ? 8 : 0;
            r = glow; g = glow / 2; b = 0;
            if (!audible) { r = glow / 4; g = 0; }
        } else if (t == track_) { r += 4; g += 4; b += 4; }
        int rgb[3] = {r > 10 ? 10 : r, g > 10 ? 10 : g, b > 10 ? 10 : b};
        if (rgb[0] != led_[t][0] || rgb[1] != led_[t][1] || rgb[2] != led_[t][2]) {
            enaga::pad_led(kTrackPads[t], rgb[0], rgb[1], rgb[2]);
            for (int c = 0; c < 3; c++) led_[t][c] = rgb[c];
        }
    }
    for (int s = 0; s < kScenes; s++) {
        int level = s == active_scene_ ? 10 : scenes_[s].used ? 2 : 0;
        if (engine_.global[kSceneDrift]) {   // by how many tracks are there
            level = scenes_[s].used ? 2 : 0;
            for (int t = 0; t < kTracks; t++) level += drift_.at(t) == s;
        }
        if (s == cue_scene_) level = cue_blink() ? 10 : 0;
        if (level != step_led_[s]) {
            step_led_[s] = level;
            enaga::step_led(s + 1, 0, level);
        }
    }
    const int playing = enaga::clock::running() ? 1 : 0;
    if (playing != play_led_) {
        play_led_ = playing;
        enaga::button_led(ENAGA_KEY_F5, 0, playing ? 8 : 0);
    }
    // The upper pads: the open track screen warm and bright, the others a faint glow. The F keys: the open
    // global screen's lit. (Enaga sends only the LEDs that change.)
    for (int sc = 0; sc < kTrackScreens; sc++) {
        if (performing()) {
            const bool held = (engine_.perform_held >> sc) & 1u;
            enaga::pad_led(kScreenPads[sc], held ? 10 : 1, held ? 10 : 1, held ? 10 : 3);
        } else if (sc == page_) enaga::pad_led(kScreenPads[sc], 10, 5, 1);
        else enaga::pad_led(kScreenPads[sc], 1, 1, 1);
    }
    static const int kGlobalKeys[][2] = {{ENAGA_KEY_F2, kOverview}, {ENAGA_KEY_F3, kProject}, {ENAGA_KEY_F4, kSample},
                                         {ENAGA_KEY_F6, kFx}, {ENAGA_KEY_F7, kMixer}, {ENAGA_KEY_F8, kSceneList}};
    for (const auto &k : kGlobalKeys) {
        const bool open = page_ == k[1] || (k[1] == kFx && page_ == kPerform) || (k[1] == kOverview && page_ == kVisual) || (k[1] == kProject && (page_ == kMenu || (page_ == kBrowser && browse_project_)))
                          || (k[1] == kSample && page_ == kBrowser && !browse_project_);
        if (k[0] == ENAGA_KEY_F4 && take_.state() != Take::kIdle) {
            const bool lit = take_.state() != Take::kArmed || (now_ / 250) % 2;
            enaga::button_led(k[0], lit ? 12 : 0, 0);
        } else {
            enaga::button_led(k[0], open ? 6 : 0, open ? 4 : 0);
        }
    }
}

float Ceremony::clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }

bool Ceremony::cue_blink() const { return (now_ / 120) % 2 != 0; }

float Ceremony::track_peak(int t) const { return engine_.track[t].peak; }

bool Ceremony::triggered_lately(int t, uint32_t ms) const { return now_ - flash_ms_[t] < ms && flash_ms_[t] != 0; }

void Ceremony::draw_header(enaga::Canvas &canvas, bool track) {
    int x = 0;
    if (track) {
        // The badge breathes with the track's level.
        float p = track_peak(track_);
        int grey = 9 + int(clamp01(p * 1.5f) * 6.0f);
        if (engine_.track[track_].mute) grey = 4;
        gfx::round_rect(canvas, 0, 0, 13, 10, grey);
        canvas.text(4, 1, Line().number(track_ + 1), 0);
        x = 17;
    } else {
        // The global mark: a small field of four cells.
        gfx::round_rect(canvas, 0, 1, 4, 4, 12);
        gfx::round_rect(canvas, 5, 1, 4, 4, 5);
        gfx::round_rect(canvas, 0, 6, 4, 4, 5);
        gfx::round_rect(canvas, 5, 6, 4, 4, 12);
        x = 13;
    }
    canvas.text(x, 2, kScreenNames[page_], 15);
    // The bar: four beats, the one playing lit; dim and still when stopped.
    const enaga::clock::State clock = enaga::clock::state();
    const int beat = int((clock.position / 96u) % 4u);
    for (int b = 0; b < 4; b++) {
        const int bx = 106 + b * 6;
        if (!clock.running) gfx::round_frame(canvas, bx, 3, 5, 5, 4);
        else gfx::round_rect(canvas, bx, 3, 5, 5, b == beat ? 15 : 3);
    }
    int scene_x = 92;
    const Take::State take = take_.state();
    if (take != Take::kIdle) {   // the take: REC and its bar, solid while recording, blinking while armed
        Line rec("REC");
        if (take != Take::kArmed) rec.add(' ').number(take_.bar());
        const int w = gfx::tiny_width(rec) + 3, rx = 103 - w;
        if (take == Take::kArmed) {
            if ((now_ / 250) % 2) gfx::round_frame(canvas, rx, 1, w, 9, 12);
            gfx::tiny(canvas, rx + 2, 3, rec, 12);
        } else {
            gfx::round_rect(canvas, rx, 1, w, 9, take == Take::kRecording ? 15 : 9);
            gfx::tiny(canvas, rx + 2, 3, rec, 0);
        }
        scene_x = rx - 12;
    }
    if (cue_scene_ >= 0) {   // the one waiting, blinking
        if (cue_blink()) gfx::tiny(canvas, scene_x, 3, Line("S").number(cue_scene_ + 1), 15);
    } else if (active_scene_ >= 0) {
        gfx::tiny(canvas, scene_x, 3, Line("S").number(active_scene_ + 1), 7);
    }
    gfx::dots(canvas, 0, 11, 128, 2, 3);
}

// The four knob cells. `effective` (or null) gives the value after modulation, for the pip.
void Ceremony::draw_knob_strip(enaga::Canvas &canvas, ParamPage &page, const int *effective) {
    const int group = page.group();
    for (int k = 1; k < 4; k++)   // dotted rules between the cells
        for (int y = kStripTop + 2; y < 128; y += 3) canvas.pixel(k * 32 - 1, y, 2);
    for (int k = 0; k < 4; k++) {
        const int x = k * 32, index = group * 4 + k;
        const enaga::ui::Param *param = index < page_param_count(page) ? &page_param(page, index) : nullptr;
        if (!param || param->max == param->min) {   // an empty cell: a quiet placeholder
            gfx::dots(canvas, x + 2, kStripTop + 19, 28, 4, 2);
            continue;
        }
        const bool touched = turned_ms_[k] && now_ - turned_ms_[k] < 1200;
        if (touched) gfx::round_rect(canvas, x, kStripTop, 31, 32, now_ - turned_ms_[k] < 600 ? 3 : 2);
        char label[8];
        const char *name = short_name(param->name);
        int n = 0;
        for (; name[n] && n < 7; n++) label[n] = name[n];
        label[n] = 0;
        gfx::tiny(canvas, x + 2, kStripTop + 2, label, touched ? 12 : 7);
        char value[16];
        page.format(index, value, sizeof value);
        value[5] = 0;
        canvas.text(x + 2, kStripTop + 9, value, 15);
        // The ruler: ticks every two pixels, filled from the start (or the centre, for a value either side of 0).
        const int v = page.value(index), span = param->max - param->min;
        const float f = clamp01(float(v - param->min) / float(span));
        const bool bipolar = param->min < 0 && param->max > 0;
        const int rx = x + 2, ry = kStripTop + 20, rw = 28;
        gfx::dots(canvas, rx, ry + 2, rw, 2, 3);
        const int at = int(f * float(rw - 1) + 0.5f);
        const int from = bipolar ? rw / 2 : 0;
        const int lo = at < from ? at : from, hi = at < from ? from : at;
        for (int i = lo; i <= hi; i += 2) gfx::vline(canvas, rx + i, ry, 3, 11);
        gfx::vline(canvas, rx + at, ry - 1, 5, 15);
        if (bipolar) gfx::vline(canvas, rx + rw / 2, ry + 4, 2, 6);
        if (effective) {   // the value after modulation, when a modulator moves it
            const float e = clamp01(float(effective[k] - param->min) / float(span));
            const int ex = int(e * float(rw - 1) + 0.5f);
            if (ex != at) {
                gfx::hline(canvas, rx + ex - 1, ry + 6, 3, 15);
                canvas.pixel(rx + ex, ry + 5, 15);
            }
        }
    }
}

// ParamPage keeps its parameters private; the knob screens know theirs.
int Ceremony::page_param_count(ParamPage &page) const {
    if (&page == &knobs_) return knob_count_;
    if (&page == &global_page_) return global_count_;
    if (&page == &mod_page_) return mod_count_;
    return kMixerCount;
}

const enaga::ui::Param &Ceremony::page_param(ParamPage &page, int i) const {
    if (&page == &knobs_) return knob_params_[i];
    if (&page == &global_page_) return global_params_[i];
    if (&page == &mod_page_) return mod_params_[i];
    return mixer_params_[i];
}

void Ceremony::track_knob_strip(enaga::Canvas &canvas) {
    int effective[4];
    const int first = knobs_.group() * 4;
    for (int k = 0; k < 4; k++)
        effective[k] = knob_map_[first + k] < 0 ? 0 : engine_.track[track_].effective[knob_map_[first + k]];
    draw_knob_strip(canvas, knobs_, effective);
}

// The loudest sample (0-1) of frames a to b.
float Ceremony::column_level(uint32_t a, uint32_t b) const {
    const uint32_t ch = sample_.channels;
    if (b <= a) b = a + 1;
    if (b > sample_.frames) b = sample_.frames;
    const uint32_t stride = (b - a) / 24 + 1;
    int peak = 0;
    for (uint32_t f = a; f < b; f += stride) {
        int v = sample_.data[f * ch];
        if (v < 0) v = -v;
        if (v > peak) peak = v;
    }
    return float(peak) * (1.0f / 32768.0f);
}

// Each of `w` columns' loudness over the stretch, scaled so the loudest fills the height (at most +30 dB, so
// near-silence stays dark), then (`lift`) square-rooted so the quiet parts show: 0-1 in `out`. Returns the gain.
// Kept in level_cache_, as a stretch's levels change only with its segment or the sample: worked out afresh
// every frame, OVERVIEW's eight lanes alone read about 17,000 scattered samples a frame (cache misses that
// cost the unit ~150 cycles each and push the audio's data out of L2; tools/profile.py).
float Ceremony::normalized_levels(uint32_t start, uint32_t len, int w, float *out, bool lift) const {
    if (w > 128) w = 128;
    level_clock_++;
    LevelCache *slot = &level_cache_[0];
    for (LevelCache &c : level_cache_) {
        if (c.used && c.start == start && c.len == len && c.w == w && c.lift == lift && c.serial == waveform_serial_) {
            c.used = level_clock_;
            for (int x = 0; x < w; x++) out[x] = c.levels[x];
            return c.gain;
        }
        if (c.used < slot->used) slot = &c;   // the least recently used, for a miss
    }
    // Column x starts at len * x / w, stepped without a 64-bit divide: a modulated segment misses the cache
    // every frame, and OVERVIEW's eight lanes then spent 13 % of the processor in __c6xabi_divull.
    const uint32_t step = len / uint32_t(w), rest = len % uint32_t(w);
    uint32_t a = start, carry = 0;
    float loudest = 0;
    for (int x = 0; x < w; x++) {
        uint32_t b = a + step;
        carry += rest;
        if (carry >= uint32_t(w)) { carry -= uint32_t(w); b++; }
        out[x] = column_level(a, b);
        if (out[x] > loudest) loudest = out[x];
        a = b;
    }
    const float gain = loudest > 0.0316f ? 1.0f / loudest : 31.6f;
    for (int x = 0; x < w; x++)
        out[x] = out[x] <= 0 ? 0.0f : lift ? clamp01(enaga::dsp::sqrt(out[x] * gain)) : clamp01(out[x] * gain);
    *slot = LevelCache{start, len, waveform_serial_, w, lift, gain, level_clock_, {}};
    for (int x = 0; x < w; x++) slot->levels[x] = out[x];
    return gain;
}

// The normalising gain, small, at the top right of a waveform: how far it was lifted.
void Ceremony::draw_gain(enaga::Canvas &canvas, float gain, int right, int y) {
    const int db = int(20.0f * 0.30103f * enaga::dsp::log2(gain) + 0.5f);
    if (db < 1) return;
    Line label("+");
    label.number(db).add("DB");
    const int w = gfx::tiny_width(label);
    canvas.rect(right - w - 2, y, w + 2, 7, 0);
    gfx::tiny(canvas, right - w - 1, y + 1, label, 6);
}

// The segment as a barcode: a column a slice of it, its grey and height its loudness, with the playhead.
void Ceremony::draw_barcode(enaga::Canvas &canvas, int t, int x0, int y0, int w, int h, bool detailed) {
    const TrackShared &sh = engine_.track[t];
    if (!sample_.data) {
        gfx::dither(canvas, x0, y0, w, h, 0.12f, 3);
        if (detailed) gfx::tiny(canvas, x0 + 4, y0 + h / 2 - 2, "NO SAMPLE", 8);
        return;
    }
    uint32_t start, end;
    engine_.segment_now(t, start, end);
    if (end > sample_.frames) end = sample_.frames;
    if (end <= start) return;
    const uint32_t len = end - start;
    const int mid = y0 + h / 2;
    float levels[128];
    const float gain = normalized_levels(start, len, w, levels, detailed);   // lanes stay linear: contrast
    for (int x = 0; x < w; x++) {
        const float shaped = levels[x];
        const int half = int(shaped * float(h / 2));
        if (detailed) gfx::vline(canvas, x0 + x, y0, h, (x & 1) ? 1 : 0);   // the faint raster behind
        gfx::vline(canvas, x0 + x, mid - half, 2 * half + 1, 3 + int(shaped * 12.0f));
    }
    draw_time_scale(canvas, len, x0, y0, w, h, detailed);
    // What has just been played lights its bars, fading; the less a loop can be followed, the softer. Only the
    // bars: the whole height would make a bigger flash of a short hit than the line did.
    const float sweep = engine_.sweep(t, start, end);
    const float head = playhead_focus(sweep);
    float lit[128];
    engine_.trail(t, start, end, w, lit);
    for (int x = 0; x < w; x++) {
        const int g = int(lit[x] * trail_grey(head) + 0.5f), half = int(levels[x] * float(h / 2));
        if (g > 0) for (int y = mid - half; y <= mid + half; y++) gfx::brighten(canvas, x0 + x, y, g);
    }
    if (detailed) draw_gain(canvas, gain, x0 + w, y0);
    if (head > 0 && sh.sounding && sh.playhead >= start && sh.playhead < end) {
        const int px = x0 + int(uint64_t(sh.playhead - start) * uint32_t(w) / len);
        // The playhead blooms on each bar's downbeat and settles over the bar.
        const float glow = bar_pulse() * head;
        const int top = y0 - (detailed ? 3 : 0), height = h + (detailed ? 3 : 0);
        for (int d = 1; d <= (detailed ? 3 : 1); d++) {
            const int g = int(glow * float(detailed ? 14 - 4 * d : 9));
            if (g <= 0) continue;
            for (int y = top; y < top + height; y++) {
                gfx::brighten(canvas, px - d, y, g);
                gfx::brighten(canvas, px + d, y, g);
            }
        }
        const int line = int(15.0f * head + 0.5f);
        for (int y = top; y < top + height; y++) gfx::brighten(canvas, px, y, line);
        if (detailed) gfx::hline(canvas, px - 1 - int(glow * 2.0f), y0 - 3, 3 + 2 * int(glow * 2.0f), line);
    }
}

// How sharp the playhead is drawn, from how much of its segment it plays between two frames of the screen: 1 up
// to a tenth (a loop of half a second), 0 from four tenths (an eighth), where a line would only jump about.
float Ceremony::playhead_focus(float sweep) { return clamp01((0.4f - sweep) * (1.0f / 0.3f)); }

float Ceremony::trail_grey(float focus) { return 5.0f + 5.0f * focus; }

// 1 at a bar's downbeat, falling to 0 by its end; 0 while stopped.
float Ceremony::bar_pulse() const {
    const enaga::clock::State clock = enaga::clock::state();
    if (!clock.running) return 0.0f;
    const float phase = float(clock.position % 384u) * (1.0f / 384.0f);
    const float fall = 1.0f - phase;
    return fall * fall * fall;
}

// A fixed scale of time under a stretched segment, so its length can be read: ticks every 10 ms, taller every
// 100 ms, tallest every second, each level shown only where its ticks are at least 3 pixels apart. A short
// segment shows sparse small ticks; a long one, tall second marks. The coarsest level shown also rules faint
// lines behind the waveform.
void Ceremony::draw_time_scale(enaga::Canvas &canvas, uint32_t len, int x0, int y0, int w, int h, bool detailed) {
    const uint32_t rate = sample_.rate ? sample_.rate : 48000u;
    static const struct { uint32_t ms; int height, grey; } kLevels[] = {{1000, 5, 15}, {100, 3, 10}, {10, 2, 7}};
    bool ruled = false;
    const int base = y0 + h + 6;   // the scale's baseline; ticks rise from it
    if (detailed) gfx::dots(canvas, x0, base, w, 2, 3);
    for (const auto &level : kLevels) {
        const uint32_t frames = uint32_t(uint64_t(rate) * level.ms / 1000u);
        if (frames == 0 || uint64_t(frames) * uint32_t(w) < 3u * uint64_t(len)) continue;   // too dense
        if (frames >= len) continue;   // no tick of this level inside the segment
        const float scale = float(w) / float(len);   // a float: a 64-bit divide a tick cost the main loop
        for (uint32_t f = frames; f < len; f += frames) {
            const int x = x0 + int(float(f) * scale);
            if (detailed) {
                if (!ruled) for (int y = y0; y < y0 + h; y += 2) gfx::brighten(canvas, x, y, 5);
                gfx::vline(canvas, x, base - level.height, level.height + 1, level.grey);
            } else if (!ruled) {
                canvas.pixel(x, y0 + h, level.ms >= 1000 ? 12 : level.ms >= 100 ? 7 : 4);
            }
        }
        ruled = true;
    }
}

// The whole sample as a ruler, every track's segment a faint mark on it and this track's a bright one.
void Ceremony::draw_sample_ruler(enaga::Canvas &canvas, int y) {
    gfx::dots(canvas, 0, y + 2, 128, 2, 3);
    for (int x = 0; x < 128; x += 16) { canvas.pixel(x, y + 1, 5); canvas.pixel(x, y + 3, 5); }
    if (!sample_.data) return;
    for (int t = 0; t < kTracks; t++) {
        uint32_t start, end;
        engine_.segment_now(t, start, end);
        const int a = int(uint64_t(start) * 128 / sample_.frames);
        int b = int(uint64_t(end) * 128 / sample_.frames);
        if (b <= a) b = a + 1;
        if (t == track_) canvas.rect(a, y + 1, b - a, 3, 15);
        else gfx::dots(canvas, a, y + 5, b - a, 2, 6);
    }
}

// Seconds as "12.43S".
void Ceremony::seconds_text(Line &line, uint32_t frames, uint32_t rate) {
    const uint32_t hundredths = uint32_t(uint64_t(frames) * 100u / (rate ? rate : 48000u));
    line.number(int(hundredths / 100)).add('.');
    if (hundredths % 100 < 10) line.add('0');
    line.number(int(hundredths % 100)).add('S');
}

void Ceremony::draw_play(enaga::Canvas &canvas) {
    draw_header(canvas, true);
    const TrackShared &sh = engine_.track[track_];
    const bool seq = sh.values[kMode] != 0;
    // Where the segment sits in the sample, and how long it is.
    draw_sample_ruler(canvas, kStageTop + 1);
    if (sample_.data) {
        uint32_t start, end;
        engine_.segment_now(track_, start, end);
        Line where;
        seconds_text(where, start, sample_.rate);
        gfx::tiny(canvas, 0, kStageTop + 8, where, 7);
        Line length("+");
        seconds_text(length, end - start, sample_.rate);
        gfx::tiny(canvas, 128 - gfx::tiny_width(length), kStageTop + 8, length, 11);
    }
    draw_barcode(canvas, track_, 0, kStageTop + 19, 128, 26, true);
    // The speed, large, with its direction.
    const int speed = sh.effective[kSpeed];
    Line big;
    const int mag = speed < 0 ? -speed : speed;
    if (speed < 0) big.add('-');
    big.number(mag / 100).add('.');
    if (mag % 100 < 10) big.add('0');
    big.number(mag % 100);
    const int by = kStageTop + 54;
    const int end = gfx::big(canvas, 1, by, big, 15, 4);
    gfx::tiny(canvas, end + 1, by + 6, "x", 9);
    // Mode and division as chips.
    gfx::round_rect(canvas, 84, by, 44, 9, seq ? 13 : 4);
    canvas.text(seq ? 97 : 91, by + 1, seq ? "SEQ" : "DRONE", seq ? 0 : 13);
    const char *div = kTrackParams[kDivision].labels[sh.values[kDivision]];
    gfx::tiny(canvas, 128 - gfx::tiny_width(div), by + 12, div, seq ? 12 : 5);
    gfx::tiny(canvas, 84, by + 12, "DIV", 5);
    // Sixteen steps: which fire (sequence), or a slow pulse along them (drone).
    const PerlinGrid *g = sh.grid;
    const int sy = kStageTop + 71;
    for (int s = 0; s < kSteps; s++) {
        const int x = s * 8;
        if (seq && g) {
            const bool on = perlin_trigger(*g, sh.effective[kPerlinX], sh.effective[kPerlinY], s,
                                           float(sh.effective[kThreshold]) * 0.01f);
            const bool now = s == sh.step && enaga::clock::running();
            if (on) gfx::round_rect(canvas, x + 1, sy, 6, 6, now ? 15 : 9);
            else gfx::round_frame(canvas, x + 1, sy, 6, 6, now ? 12 : 3);
        } else {
            canvas.pixel(x + 4, sy + 3, sh.sounding ? 6 : 3);
        }
    }
    track_knob_strip(canvas);
}

void Ceremony::draw_pattern_screen(enaga::Canvas &canvas) {
    draw_header(canvas, true);
    const TrackShared &sh = engine_.track[track_];
    const PerlinGrid *g = sh.grid;
    if (!g) return;
    const int wx = sh.effective[kPerlinX], wy = sh.effective[kPerlinY];
    const float th = float(sh.effective[kThreshold]) * 0.01f;
    // The whole 64 x 64 field: above the threshold in greys, below it a sparse dither, so the threshold is
    // seen carving the field.
    const int fx = 0, fy = kStageTop + 1;
    for (int y = 0; y < kGridSize; y++)
        for (int x = 0; x < kGridSize; x++) {
            const float v = g->get(x, y);
            if (v > th) canvas.pixel(fx + x, fy + y, 5 + int((v - th) / (1.0f - th + 1e-6f) * 9.0f));
            else if (gfx::dither_on(x, y, v * 0.5f)) canvas.pixel(fx + x, fy + y, 2);
        }
    // The window: a bright frame, with hairlines out to the field's edges.
    gfx::dots(canvas, fx, fy + wy + 1, kGridSize, 2, 7);
    gfx::dots(canvas, fx + wx + 1, fy, 1, 1, 0);
    for (int y = 0; y < kGridSize; y += 2) canvas.pixel(fx + wx + 1, fy + y, 7);
    gfx::frame(canvas, fx + wx - 1, fy + wy - 1, 6, 6, 15);
    Line coords;
    coords.add("X").number(wx).add(" Y").number(wy);
    gfx::tiny(canvas, 0, fy + 67, coords, 8);
    // The sixteen steps, large: each cell's grey its value, lit above the threshold, the current step ringed.
    const int cx = 72, cy = kStageTop + 1, cell = 12, gap = 2;
    const bool running = enaga::clock::running() && sh.values[kMode] != 0;
    for (int s = 0; s < kSteps; s++) {
        const int x = cx + (s % 4) * (cell + gap), y = cy + (s / 4) * (cell + gap);
        const float v = g->get(wx + s % 4, wy + s / 4);
        const bool on = v > th, now = running && s == sh.step;
        if (on) {
            gfx::round_rect(canvas, x, y, cell, cell, now && triggered_lately(track_, 120) ? 15 : 5 + int(v * 9.0f));
        } else {
            gfx::round_frame(canvas, x, y, cell, cell, 3);
            gfx::dither(canvas, x + 2, y + 2, cell - 4, cell - 4, v * 0.6f, 3);
        }
        if (now) gfx::round_frame(canvas, x - 1, y - 1, cell + 2, cell + 2, 15);
    }
    // The step number, large, and the threshold as a level.
    Line step;
    const int shown = sh.values[kMode] ? sh.step + 1 : 0;
    if (shown < 10) step.add('0');
    step.number(shown);
    const int by = kStageTop + 60;
    const int end = gfx::big(canvas, cx, by, step, sh.values[kMode] ? 15 : 5, 4);
    gfx::tiny(canvas, end + 2, by + 6, "/16", 6);
    gfx::tiny(canvas, 108, by, "TH", 6);
    canvas.rect(108, by + 7, int(th * 20.0f), 3, 11);
    gfx::dots(canvas, 108, by + 11, 20, 2, 3);
    track_knob_strip(canvas);
}

// OVERVIEW: the eight tracks as lanes, each its segment's barcode, its mode and its level.
void Ceremony::draw_overview(enaga::Canvas &canvas) {
    draw_header(canvas, false);
    bool any_solo = false;
    for (int t = 0; t < kTracks; t++) any_solo = any_solo || engine_.track[t].solo;
    for (int t = 0; t < kTracks; t++) {
        const TrackShared &sh = engine_.track[t];
        const int y = kStageTop + 1 + t * 10;
        const bool audible = any_solo ? sh.solo : !sh.mute;
        const bool selected = t == track_;
        if (selected) gfx::round_rect(canvas, 0, y, 9, 9, 13);
        else gfx::round_frame(canvas, 0, y, 9, 9, audible ? 6 : 3);
        gfx::tiny(canvas, 3, y + 2, Line().number(t + 1), selected ? 0 : audible ? 12 : 4);
        if (audible) {
            draw_barcode(canvas, t, 12, y + 1, 84, 7, false);
        } else {
            gfx::dither(canvas, 12, y + 1, 84, 7, 0.18f, 3);
            gfx::tiny(canvas, 46, y + 2, sh.solo ? "" : "MUTE", 6);
        }
        // A trigger lights the lane's frame, which fades: quick ones hold it lit instead of strobing.
        const uint32_t since = now_ - flash_ms_[t];
        if (flash_ms_[t] && since < 240) gfx::round_frame(canvas, 11, y, 86, 9, 10 - int(since / 24));
        // Mode: a sine-like run of dots for a drone, the division for a sequence.
        if (sh.values[kMode]) {
            gfx::tiny(canvas, 100, y + 2, kTrackParams[kDivision].labels[sh.values[kDivision]], audible ? 11 : 4);
        } else {
            static const int8_t kWave[8] = {0, -1, -2, -2, -1, 0, 1, 1};
            for (int i = 0; i < 14; i++)
                canvas.pixel(100 + i, y + 4 + kWave[(i + (now_ / 90)) % 8], audible ? 9 : 3);
        }
        if (locks() >> t & 1) {   // locked: a padlock over the meter
            static const char *const kPadlock[5] = {".###.", ".#.#.", "#####", "##.##", "#####"};
            for (int r = 0; r < 5; r++)
                for (int c = 0; c < 5; c++)
                    if (kPadlock[r][c] == '#') canvas.pixel(119 + c, y + r, audible ? 13 : 6);
        }
        // Level: a short meter at the lane's end.
        const int m = int(clamp01(enaga::ui::meter_db(sh.peak)) * 10.0f);
        gfx::hline(canvas, 117, y + 7, 10, 2);
        gfx::hline(canvas, 117, y + 7, m, 12);
        gfx::hline(canvas, 117, y + 6, m, 6);
    }
    draw_knob_strip(canvas, global_page_);
}

// The traces events leave: a scene recall slips the whole screen in bands; now and then a trigger slips a few
// rows of the stage (the track's on its screens, any track's on OVERVIEW). Where, how many, how wide, how far
// and for how long all come from the event's random seed, now and then a larger burst.
void Ceremony::draw_glitch(enaga::Canvas &canvas) {
    if (!engine_.global[kGlitch]) return;
    if (scene_ms_ && now_ - scene_ms_ < 160) {
        const uint32_t seed = gfx::hash(scene_ms_);
        for (int band = 0; band < 6; band++) {
            const uint32_t h = gfx::hash(seed + uint32_t(band));
            gfx::slip(canvas, int(h % 120), 2 + int((h >> 8) % 7), int((h >> 16) % 23) - 11);
        }
        return;
    }
    if (!slip_ms_) return;
    if (page_ != kOverview && !(track_screen(page_) && slip_track_ == track_)) return;
    const uint32_t seed = slip_seed_;
    const uint32_t lasts = 40 + seed % 80;                      // 40-120 ms
    if (now_ - slip_ms_ >= lasts) return;
    const bool burst = (seed >> 7) % 8 == 0;
    const int bands = burst ? 4 + int((seed >> 10) % 3) : 1 + int((seed >> 10) % 3);
    for (int band = 0; band < bands; band++) {
        const uint32_t h = gfx::hash(seed + uint32_t(band) * 0x9E3779B9u);
        const int height = 1 + int(h % (burst ? 8 : 5));
        const int y = kStageTop + int((h >> 4) % uint32_t(kStripTop - kStageTop - height));
        const int reach = burst ? 16 : 9;
        int dx = 1 + int((h >> 12) % uint32_t(reach));
        if ((h >> 20) & 1) dx = -dx;
        gfx::slip(canvas, y, height, dx);
    }
}

// FILTER: the response of the two biquads as the engine sets them (after modulation), on a log frequency
// axis from 30 Hz to 16 kHz and +18 to -42 dB, filled beneath; the cutoff large.
// The last kFftSize frames of the scope, windowed, to a level a column: the loudest bin in the column's span, or where
// a column is narrower than a bin (the lows), the bins either side of it in between.
void Ceremony::update_spectrum() {
    constexpr uint32_t kSpectrumMs = 33;
    constexpr float kSpectrumFall = 48.0f, kFloor = -120.0f;
    if (!spectrum_work_ || now_ - spectrum_ms_ < kSpectrumMs) return;
    const float fall = kSpectrumFall * float(now_ - spectrum_ms_) * 0.001f;
    spectrum_ms_ = now_;
    SpectrumWork &w = *spectrum_work_;
    const uint32_t end = engine_.scope_at;
    for (int i = 0; i < kFftSize; i++)
        w.frame[i] = w.window[i] * engine_.scope[(end - kFftSize + uint32_t(i)) & (Engine::kScope - 1)];
    fft_.forward(w.frame, w.frame);
    enaga::dsp::Fft::magnitudes(w.frame, w.mags, kFftSize);
    constexpr float kBin = 48000.0f / float(kFftSize), kFull = float(kFftSize) / 4.0f;   // a full-scale sine's
    for (int x = 0; x < 128; x++) {
        const float lo = frequency_at(x) * 0.9732f, hi = frequency_at(x) * 1.0275f;   // half a column either side
        int a = int(lo / kBin + 0.999f), b = int(hi / kBin);
        float most = 0.0f;
        if (a > b) {
            const float at = frequency_at(x) / kBin;
            const int k = int(at);
            most = w.mags[k] + (w.mags[k + 1] - w.mags[k]) * (at - float(k));
        } else {
            if (b > kFftSize / 2) b = kFftSize / 2;
            for (int k = a; k <= b; k++) most = w.mags[k] > most ? w.mags[k] : most;
        }
        const float m = most / kFull;
        float db = m > 1e-6f ? 6.0206f * enaga::dsp::log2(m) : kFloor;   // 20 log10
        const float held = spectrum_[x] - fall;
        spectrum_[x] = db > held ? db : held < kFloor ? kFloor : held;
    }
}

void Ceremony::draw_filter(enaga::Canvas &canvas) {
    draw_header(canvas, true);
    const TrackShared &sh = engine_.track[track_];
    const int type = sh.effective[kFilterType], cut = sh.effective[kCutoff], res = sh.effective[kResonance];
    const int width = type == kNotch ? sh.effective[kFilterD] : 0;
    if (type != response_type_ || cut != response_cut_ || res != response_res_ || width != response_width_) {
        response_type_ = type; response_cut_ = cut; response_res_ = res; response_width_ = width;
        enaga::dsp::BiquadCoefficients c1, c2;
        filter_design(type, cutoff_hz(float(cut)), float(res) * 0.01f, float(width) * 0.01f, c1, c2);
        for (int x = 0; x < 128; x++) {
            const float f = frequency_at(x);
            response_[x] = magnitude_db(c1, f) + magnitude_db(c2, f);
        }
    }
    const int top = kStageTop + 2, height = 60;
    auto y_of = [&](float db) { int y = top + int((18.0f - db) * float(height) / 60.0f); return y < top ? top : y > top + height ? top + height : y; };
    // The grid: 100 Hz, 1 kHz, 10 kHz and 0 dB.
    static const struct { float hz; const char *label; } kMarks[] = {{100, "100"}, {1000, "1K"}, {10000, "10K"}};
    for (const auto &m : kMarks) {
        const int x = x_of_frequency(m.hz);
        for (int y = top; y <= top + height; y += 3) canvas.pixel(x, y, 3);
    }
    gfx::dots(canvas, 0, y_of(0), 128, 3, 4);
    // The sound coming in: its spectrum, solid and dim, a full-scale sine reaching the 0 dB line, -72 dB the floor.
    update_spectrum();
    int heard[128];
    for (int x = 0; x < 128; x++) {
        const float db = spectrum_[x] < -72.0f ? -72.0f : spectrum_[x] > 0.0f ? 0.0f : spectrum_[x];
        heard[x] = top + height - int((db + 72.0f) * float(height - (y_of(0) - top)) / 72.0f + 0.5f);
        if (heard[x] < top + height) gfx::vline(canvas, x, heard[x], top + height - heard[x], 5);
    }
    // The curve, filled with a soft dither beneath (above the spectrum).
    int last = y_of(response_[0]);
    for (int x = 0; x < 128; x++) {
        const int y = y_of(response_[x]);
        for (int j = y + 1; j < heard[x]; j++)
            if (gfx::dither_on(x, j, 0.28f)) canvas.pixel(x, j, 4);
        const int a = y < last ? y : last, b = y < last ? last : y;
        gfx::vline(canvas, x, a, b - a + 1, 15);
        last = y;
    }
    for (const auto &m : kMarks) {   // the labels, on a dark backing so the fill doesn't hide them
        int x = x_of_frequency(m.hz) + 2;
        if (x + gfx::tiny_width(m.label) > 127) x = 127 - gfx::tiny_width(m.label);   // 10K at the edge
        canvas.rect(x - 1, top + height - 6, gfx::tiny_width(m.label) + 2, 7, 0);
        gfx::tiny(canvas, x, top + height - 5, m.label, 7);
    }
    const int cx = x_of_frequency(cutoff_hz(float(cut)));
    for (int y = top; y <= top + height; y += 2) gfx::brighten(canvas, cx, y, 8);
    // The cutoff, large, and the type as a chip.
    const float hz = cutoff_hz(float(cut));
    Line big;
    const char *unit = "HZ";
    if (hz >= 1000.0f) {
        const int tenths = int(hz / 100.0f + 0.5f);
        big.number(tenths / 10).add('.').number(tenths % 10);
        unit = "KHZ";
    } else {
        big.number(int(hz + 0.5f));
    }
    const int by = kStageTop + 66;
    const int end = gfx::big(canvas, 1, by, big, 15, 4);
    gfx::tiny(canvas, end + 2, by + 6, unit, 9);
    static const char *const kTypes[] = {"LOW PASS", "HIGH PASS", "BAND PASS", "LOW PASS GATE", "NOTCH"};
    static_assert(sizeof kTypes / sizeof kTypes[0] == kFilterTypes, "a name for each filter type");
    const char *name = kTypes[type < 0 ? 0 : type >= kFilterTypes ? kFilterTypes - 1 : type];
    const int w = gfx::tiny_width(name) + 8;
    gfx::round_rect(canvas, 128 - w, by + 2, w, 9, 12);
    gfx::tiny(canvas, 128 - w + 4, by + 4, name, 0);
    track_knob_strip(canvas);
}

float Ceremony::frequency_at(int x) { return 30.0f * enaga::dsp::exp2(float(x) * (9.0581f / 127.0f)); }   // to 16 kHz

int Ceremony::x_of_frequency(float hz) { return int(enaga::dsp::log2(hz / 30.0f) * (127.0f / 9.0581f) + 0.5f); }

float Ceremony::magnitude_db(const enaga::dsp::BiquadCoefficients &c, float hz) {
    const float turns = hz * (1.0f / 48000.0f);
    const float c1 = enaga::dsp::cos_turns(turns), s1 = enaga::dsp::sin_turns(turns);
    const float c2 = enaga::dsp::cos_turns(2.0f * turns), s2 = enaga::dsp::sin_turns(2.0f * turns);
    const float nr = c.b0 + c.b1 * c1 + c.b2 * c2, ni = -(c.b1 * s1 + c.b2 * s2);
    const float dr = 1.0f + c.a1 * c1 + c.a2 * c2, di = -(c.a1 * s1 + c.a2 * s2);
    const float num = nr * nr + ni * ni, den = dr * dr + di * di;
    if (num <= 1e-12f) return -120.0f;
    return 3.0103f * enaga::dsp::log2(num / (den > 1e-12f ? den : 1e-12f));   // 10 log10
}

// The colour chain on one value, as the engine has it: the mu-law crusher, then the overdrive.
float Ceremony::colour_curve(float x, int bits, float drive) {
    x = x < -1.0f ? -1.0f : x > 1.0f ? 1.0f : x;
    if (bits < 16) {
        const float levels = float(1 << (bits < 1 ? 1 : bits));
        const float c0 = float(16 - bits) * (1.0f / 15.0f), mu = 255.0f * c0 * c0 * 0.4f;
        const float log_1mu = enaga::dsp::log2(1.0f + mu);
        const float sign = x < 0 ? -1.0f : 1.0f;
        const float v = sign * enaga::dsp::log2(1.0f + mu * x * sign) / log_1mu;
        const float q = float(enaga::dsp::floor_int((v + 1.0f) * 0.5f * levels)) / levels * 2.0f - 1.0f;
        const float qs = q < 0 ? -1.0f : 1.0f;
        x = qs * (enaga::dsp::exp2(q * qs * log_1mu) - 1.0f) / mu;
        x = x < -1.0f ? -1.0f : x > 1.0f ? 1.0f : x;
    }
    const float d = 1.0f + 9.0f * drive;
    const float x1 = x * d + 0.15f * drive;
    const float x2 = x1 - drive * (1.0f / 3.0f) * x1 * x1 * x1;
    float u = x2 * (x2 > 0.0f ? 0.75f : 1.25f);
    u = u < -3.0f ? -3.0f : u > 3.0f ? 3.0f : u;
    return u * (27.0f + u * u) / (27.0f + 9.0f * u * u) / (1.0f + 0.1f * (d - 1.0f));
}

// COLOUR: the crusher and overdrive's transfer curve (input across, output up), a cycle of a sine through the
// sample-rate reducer, and the tone's tilt.
void Ceremony::draw_colour(enaga::Canvas &canvas) {
    draw_header(canvas, true);
    draw_group_dots(canvas, knobs_, 58);
    const TrackShared &sh = engine_.track[track_];
    if (knobs_.group() == 1) { draw_insert(canvas, sh); return; }
    const int bits = sh.effective[kBits];
    const float drive = float(sh.effective[kDrive]) * 0.01f, tone = float(sh.effective[kTone]) * 0.01f;
    // The transfer curve in a 62-pixel square.
    const int sx = 0, sy = kStageTop + 2, size = 62;
    gfx::round_frame(canvas, sx, sy, size, size, 3);
    gfx::dots(canvas, sx + 1, sy + size / 2, size - 2, 2, 3);
    for (int y = sy + 1; y < sy + size - 1; y += 2) canvas.pixel(sx + size / 2, y, 3);
    for (int i = 2; i < size - 2; i += 3) canvas.pixel(sx + i, sy + size - 1 - i, 4);   // the identity
    int last = -1;
    for (int i = 1; i < size - 1; i++) {
        const float in = float(i - 1) / float(size - 3) * 2.0f - 1.0f;
        const float out = colour_curve(in, bits, drive);
        const int y = sy + size / 2 - int(out * float(size / 2 - 2));
        if (last >= 0) {
            const int a = y < last ? y : last, b = y < last ? last : y;
            gfx::vline(canvas, sx + i, a, b - a + 1, 15);
        } else {
            canvas.pixel(sx + i, y, 15);
        }
        last = y;
    }
    gfx::tiny(canvas, sx + 2, sy + size + 3, "IN > OUT", 5);
    // The reducer: two cycles of a 750 Hz sine held at the RATE (a smooth line when off).
    const int rx = 66, ry = sy, rw = 62, rh = 30;
    gfx::round_frame(canvas, rx, ry, rw, rh, 3);
    const float rate = sh.effective[kDecimate] >= 199.5f ? 48000.0f : decimate_hz(float(sh.effective[kDecimate]));
    const float hold = 48000.0f / (rate < 100.0f ? 100.0f : rate);   // output samples a value is held
    const float samples = 128.0f;                                     // two cycles at 750 Hz
    float held = 0, next = 0;
    for (int i = 1; i < rw - 1; i++) {
        const float n = float(i - 1) / float(rw - 3) * samples;
        const float smooth = enaga::dsp::sin_turns(n / 64.0f);
        if (n >= next) { held = smooth; next = (float(int(n / hold)) + 1.0f) * hold; }
        canvas.pixel(rx + i, ry + rh / 2 - int(smooth * float(rh / 2 - 3)), 4);
        canvas.pixel(rx + i, ry + rh / 2 - int(held * float(rh / 2 - 3)), 15);
    }
    // The tone: a tilt around 800 Hz, dark on the left, bright on the right.
    const int ty = ry + rh + 4, th = 28;
    gfx::round_frame(canvas, rx, ty, rw, th, 3);
    const float lo = 2.0f * (1.0f - tone), hi = 2.0f * tone;
    const int mid = ty + th / 2;
    for (int i = 1; i < rw - 1; i++) {
        const float t = float(i) / float(rw - 1);
        const float s = t < 0.35f ? 0.0f : t > 0.65f ? 1.0f : (t - 0.35f) / 0.3f;
        const float gain = lo + (hi - lo) * s;    // 0-2
        const int y = mid - int((gain - 1.0f) * float(th / 2 - 3));
        canvas.pixel(rx + i, y, 15);
        for (int j = y + 1; j < ty + th - 1; j++)
            if (gfx::dither_on(rx + i, j, 0.25f)) canvas.pixel(rx + i, j, 4);
    }
    gfx::tiny(canvas, rx + 2, ty + th + 3, "DARK", 5);
    gfx::tiny(canvas, rx + rw - gfx::tiny_width("BRIGHT") - 1, ty + th + 3, "BRIGHT", 5);
    track_knob_strip(canvas);
}

// COLOUR's second set, the insert: its type large, and a picture of what it does, from its knobs after modulation.
void Ceremony::draw_insert(enaga::Canvas &canvas, const TrackShared &sh) {
    const int type = sh.values[kInsert];
    const float a = float(sh.effective[kInsertA]) * 0.01f, b = float(sh.effective[kInsertB]) * 0.01f;
    const float mix = float(sh.effective[kInsertMix]) * 0.01f;
    const int top = kStageTop + 3, y0 = top + 14, h = 58, mid = y0 + h / 2;
    canvas.text(0, top, kTrackParams[kInsert].labels[type], type == kInsertOff ? 6 : 15);
    if (type != kInsertOff) {   // A and B as they are now, at the right
        char text[16];
        Line now;
        insert_param(type, kInsertA).format(sh.effective[kInsertA], text, sizeof text, nullptr);
        now.add(text).add("  ");
        const enaga::ui::Param pb = insert_param(type, kInsertB);
        if (pb.format) pb.format(sh.effective[kInsertB], text, sizeof text, nullptr);
        else Line().number(sh.effective[kInsertB]).add('%').copy_to(text, sizeof text);
        now.add(text);
        gfx::tiny(canvas, 127 - gfx::tiny_width(now), top + 1, now, 9);
    }
    const int lit = 5 + int(mix * 10.0f);
    const float loud = clamp01(enaga::dsp::sqrt(sh.peak));
    switch (type) {
    case kInsertChime: {   // the bar's four modes on a log axis, each a stem as tall as it is loud, its ring trailing
        static const float kRatio[Insert::kPartials] = {1.0f, 2.756f, 5.404f, 8.933f}, kTall[Insert::kPartials] = {1.0f, 0.75f, 0.55f, 0.4f};
        gfx::dots(canvas, 0, y0 + h, 128, 4, 3);
        const float ring = chime_ring_s(b);
        for (int p = 0; p < Insert::kPartials; p++) {
            const float hz = chime_hz(a) * kRatio[p];
            if (hz >= 16000.0f) continue;
            const int x = int(enaga::dsp::log2(hz * (1.0f / 100.0f)) * (110.0f / 7.35f)), tall = int(kTall[p] * float(h - 4) * (0.6f + 0.4f * loud));
            const int trail = 2 + int(ring * 6.0f / float(p + 1));
            for (int d = trail; d > 0; d--) {
                const int g = lit * (trail - d) / (2 * trail), up = tall * (trail - d) / trail;
                if (g > 0) for (int y = y0 + h - up; y < y0 + h; y += 2) gfx::brighten(canvas, x + d, y, g);
            }
            gfx::vline(canvas, x, y0 + h - tall, tall, lit);
            gfx::round_rect(canvas, x - 1, y0 + h - tall - 3, 3, 3, 15);
        }
        break;
    }
    case kInsertTwin: {    // two combs, the second a little finer: where they meet and part is the phasing
        const float gap = 6.0f, twin_gap = gap / (1.0f + 4.0f * twin_drift(a));
        const int apart = int(b * 8.0f);
        for (float x = 0; x < 128.0f; x += gap) gfx::vline(canvas, int(x), y0 + 8 - apart, 26, 9);
        for (float x = 0; x < 128.0f; x += twin_gap) gfx::vline(canvas, int(x), y0 + 24 + apart, 26, lit);
        break;
    }
    case kInsertDust: {    // specks, as many as fall in a second, about a line as loud as the track
        gfx::dots(canvas, 0, mid, 128, 3, 3);
        const int specks = 10 + int(dust_rate(a));
        const uint32_t beat = now_ / 90;
        const float reach = 3.0f + loud * float(h / 2 - 4);
        for (int k = 0; k < specks && k < 240; k++) {
            const uint32_t r = gfx::hash(beat * 251u + uint32_t(k) * 7919u);
            const float u = float((r >> 8) & 255u) * (1.0f / 255.0f), off = u * u * reach;
            const int x = int(r & 127u), y = mid + int((r >> 20) & 1u ? off : -off), g = 3 + int(float((r >> 24) & 15u) * float(lit) * (1.0f / 15.0f));
            canvas.pixel(x, y, g);
            if (b < 0.4f) { canvas.pixel(x + 1, y, g / 2); canvas.pixel(x, y + 1, g / 2); }   // dull ones are fat
        }
        break;
    }
    case kInsertTone: {    // the window, over and over: its hump as wide as it is long
        const float window = 48000.0f / tone_hz(a) * (128.0f / 4800.0f);      // the stage is 100 ms
        for (int x = 0; x < 128; x++) {
            const float phase = float(x) / window, part = phase - float(int(phase));
            const float hump = 4.0f * part * (1.0f - part);
            const int half = int((0.25f + 0.75f * loud) * hump * float(h / 2 - 2));
            gfx::vline(canvas, x, mid - half, 2 * half + 1, int(phase) == 0 ? 15 : lit - 2);
        }
        break;
    }
    case kInsertHalo: {    // a glow, as wide as the blur is long, its rings closer the softer it is
        const int reach = 6 + int(a * float(h / 2 - 9)), gap = 1 + int((1.0f - b) * 3.0f);   // (clear of the line above)
        const float glow = 0.4f + 0.6f * loud;
        for (int rad = reach; rad >= 2; rad -= gap) canvas.circle(64, mid, rad, uint8_t(1 + int(float(lit) * glow * float(reach - rad) / float(reach))));
        canvas.disc(64, mid, 2, 15);
        break;
    }
    case kInsertVowel: {   // the mouth: its three formants over a log axis (CHIME's), as tall as the track is loud
        float hz[3];
        vowel_formants(a, hz);
        const float scale = vowel_scale(b), tall = float(h - 6) * (0.5f + 0.5f * loud);
        gfx::dots(canvas, 0, y0 + h, 128, 4, 3);
        for (int x = 0; x < 128; x++) {
            const float f = 100.0f * enaga::dsp::exp2(float(x) * (7.35f / 110.0f));
            float most = 0.0f;
            for (int k = 0; k < 3; k++) {
                const float off = (f - hz[k] * scale) * enaga::dsp::reciprocal(1.5f * (80.0f + 20.0f * float(k)) * scale);
                const float g = (k == 0 ? 1.0f : k == 1 ? 0.6f : 0.4f) * enaga::dsp::reciprocal(1.0f + off * off);
                most = g > most ? g : most;
            }
            const int up = int(most * tall);
            if (up > 0) gfx::vline(canvas, x, y0 + h - up, up, most > 0.5f ? lit : lit / 2 + 1);
        }
        break;
    }
    case kInsertBounce: {   // the train: each bounce a stem, closer and lower than the last, as loud as the track
        const float ratio = bounce_ratio(b), span = 120.0f;
        float gap = bounce_gap_s(a), t = 0.0f, total = 0.0f, loud_now = kBounceLoss;
        for (float g = gap; g * 48000.0f >= 48.0f && total < 4.0f; g *= ratio) total += g;   // (its length, to fit)
        const float px = span * enaga::dsp::reciprocal(total > 0.05f ? total : 0.05f);
        const int foot = y0 + h - 2, tall = h - 6;
        gfx::dots(canvas, 0, foot + 1, 128, 4, 3);
        gfx::vline(canvas, 4, foot - tall, tall + 1, 15);   // the start
        for (int k = 0; k < 40 && loud_now >= 0.03f && gap * 48000.0f >= 48.0f; k++) {
            t += gap;
            const int x = 4 + int(t * px), up = int(float(tall) * loud_now * (0.4f + 0.6f * loud));
            if (x > 127) break;
            if (up > 0) gfx::vline(canvas, x, foot - up, up + 1, lit);
            gap *= ratio;
            loud_now *= kBounceLoss;
        }
        break;
    }
    default:
        gfx::dither(canvas, 0, y0, 128, h, 0.08f, 3);
        gfx::tiny(canvas, (128 - gfx::tiny_width("KNOB A: CHOOSE AN INSERT")) / 2, mid - 2, "KNOB A: CHOOSE AN INSERT", 8);
        break;
    }
    track_knob_strip(canvas);
}

// MIX: the track in the stereo field (its place the pan, its size the level), its meter, and the sends as two
// pipes into the shared delay and reverb.
void Ceremony::draw_mix(enaga::Canvas &canvas) {
    draw_header(canvas, true);
    const TrackShared &sh = engine_.track[track_];
    const float level = float(sh.effective[kLevel]) * 0.01f, pan = float(sh.effective[kPan]) * 0.01f;
    const int fy = kStageTop + 18, left = 8, right = 119;
    gfx::tiny(canvas, 0, fy - 2, "L", 7);
    gfx::tiny(canvas, 125, fy - 2, "R", 7);
    gfx::dots(canvas, left, fy, right - left + 1, 2, 4);
    for (int x = left; x <= right; x += 8) canvas.pixel(x, fy - 2, x == 64 ? 9 : 4);
    canvas.pixel(64, fy + 2, 9);
    const int px = 64 + int(pan * float(right - 64));
    const int r = 2 + int(level * 9.0f);
    const float glow = 0.35f + clamp01(sh.peak * 2.0f) * 0.5f;
    gfx::dither(canvas, px - r - 3, fy - r - 3, 2 * r + 7, 2 * r + 7, glow * 0.45f, 5);
    gfx::round_rect(canvas, px - r, fy - r, 2 * r + 1, 2 * r + 1, sh.mute ? 5 : 14);
    // The meter, on a decibel scale, with its peak held a second.
    const int my = kStageTop + 36;
    const float db = enaga::ui::meter_db(sh.peak);
    mix_meter_ = db > mix_meter_ ? db : mix_meter_ * 0.85f;
    if (db >= mix_hold_ || now_ - mix_hold_ms_ > 1000) { mix_hold_ = db; mix_hold_ms_ = now_; }
    gfx::dots(canvas, 0, my + 3, 128, 2, 3);
    for (int x = 0; x < int(mix_meter_ * 127.0f); x += 2) gfx::vline(canvas, x, my, 4, x > 110 ? 15 : 10);
    gfx::vline(canvas, int(mix_hold_ * 127.0f), my - 1, 6, 15);
    // The sends: from the track into the effects.
    const float sends[2] = {float(sh.effective[kDelaySend]) * 0.01f, float(sh.effective[kReverbSend]) * 0.01f};
    const char *names[2] = {"DELAY", "REVERB"};
    for (int i = 0; i < 2; i++) {
        const int y = kStageTop + 50 + i * 14;
        gfx::tiny(canvas, 0, y + 1, names[i], 7);
        gfx::round_frame(canvas, 28, y, 100, 7, 3);
        const int w = int(sends[i] * 96.0f);
        for (int x = 0; x < w; x += 2) gfx::vline(canvas, 30 + x, y + 2, 3, 11);
    }
    track_knob_strip(canvas);
}

// MOD: the four modulators as tabs, the chosen one's output as a trace, what it is, and where it goes.
void Ceremony::draw_mod(enaga::Canvas &canvas) {
    draw_header(canvas, true);
    for (int m = 0; m < kMods; m++) {   // the tabs, after the screen's name: LEFT / RIGHT pick
        const int x = 46 + m * 9;
        bool used = false;
        for (int q = 0; q < kTrackParamCount; q++) used = used || engine_.track[track_].route[q] == m;
        if (m == mod_) gfx::round_rect(canvas, x, 1, 8, 9, 13);
        else gfx::round_frame(canvas, x, 1, 8, 9, used ? 7 : 3);
        gfx::tiny(canvas, x + 3, 3, Line().number(m + 1), m == mod_ ? 0 : used ? 11 : 5);
    }
    const TrackShared &sh = engine_.track[track_];
    // The trace: the output over the last 128 frames drawn, filled softly to its centre line.
    scope_[scope_at_] = int8_t(clamp01((sh.mod_out[mod_] + 1.0f) * 0.5f) * 30.0f);
    scope_at_ = (scope_at_ + 1) % 128;
    const int top = kStageTop + 2, mid = top + 15;
    gfx::dots(canvas, 0, mid, 128, 2, 3);
    int last = -1;
    for (int x = 0; x < 128; x++) {
        const int y = top + 30 - scope_[(scope_at_ + x) % 128];
        const int a = y < mid ? y : mid, b = y < mid ? mid : y;
        for (int j = a; j <= b; j++)
            if (gfx::dither_on(x, j, 0.3f)) canvas.pixel(x, j, 4);
        if (last >= 0) {
            const int p = y < last ? y : last, q = y < last ? last : y;
            gfx::vline(canvas, x, p, q - p + 1, x == 127 ? 15 : 12);
        }
        last = y;
    }
    gfx::round_rect(canvas, 125, top + 30 - scope_[(scope_at_ + 127) % 128] - 1, 3, 3, 15);
    // What it is.
    const volatile int16_t *mp = sh.mods[mod_];
    Line what;
    const int type = mp[kModType], sync = mp[kModSync];
    what.add(kModParams[kModType].labels[type]);
    if (type == kWave) what.add("  ").add(kModParams[kModShape].labels[mp[kModShape]]);
    if (type != kEnvFollow) {
        what.add("  ");
        if (sync == kSyncTempo) what.add(kModParams[kModDiv].labels[mp[kModDiv]]);
        else if (sync == kSyncTrigger && mp[kModFrom]) what.add("ON T").number(mp[kModFrom]);   // another track's
        else if (sync == kSyncTrigger) what.add("ON TRIG");
        else what.add("FREE");
    } else {
        what.add("  T").number((mp[kModSource] & 7) + 1);
    }
    gfx::tiny(canvas, 0, top + 35, what, 9);
    // Which knob set is up: the modulator's setup or its depths, SELECT paging through them.
    {
        const int g = mod_page_.group(), depth_groups = mod_page_.groups() - mod_setup_groups_;
        Line knobs;
        if (g < mod_setup_groups_) knobs.add("SETUP");
        else knobs.add("DEPTH ").number(g - mod_setup_groups_ + 1).add('/').number(depth_groups);
        const int w = gfx::tiny_width(knobs);
        gfx::tiny(canvas, 128 - w, top + 35, knobs, 13);
    }
    // Where it goes: each target with its depth, either side of a centre mark.
    int n = 0;
    for (int p = 0; p < kTrackParamCount && n < 8; p++) {
        if (sh.route[p] != mod_ || !modulatable(p)) continue;
        const int x = (n % 2) * 64, y = top + 44 + (n / 2) * 8;
        gfx::tiny(canvas, x, y, short_name(target_name(p)), 10);
        const int bx = x + 30, bw = 30, c = bx + bw / 2;
        gfx::dots(canvas, bx, y + 2, bw, 2, 3);
        canvas.pixel(c, y + 1, 6);
        canvas.pixel(c, y + 3, 6);
        const int d = int(float(sh.depth[p]) * 0.01f * float(bw / 2));
        gfx::hline(canvas, d < 0 ? c + d : c, y + 2, d < 0 ? -d : d + 1, 15);
        n++;
    }
    if (n == 0) gfx::tiny(canvas, 0, top + 46, "NO TARGETS. SELECT: DEPTHS", 5);
    draw_knob_strip(canvas, mod_page_);
}

// SLICE: the whole sample with this track's segment picked out, opened up below it with its time scale.
void Ceremony::draw_slice(enaga::Canvas &canvas) {
    draw_header(canvas, true);
    const int top = kStageTop + 2;
    if (!sample_.data) {
        draw_barcode(canvas, track_, 0, top + 20, 128, 20, true);
        slice_knob_strip(canvas);
        return;
    }
    uint32_t start, end;
    engine_.segment_now(track_, start, end);
    const int a = int(uint64_t(start) * 127 / sample_.frames);
    int b = int(uint64_t(end) * 127 / sample_.frames);
    if (b <= a) b = a + 1;
    draw_whole_sample(canvas, 0, top, 128, 18, a, b);
    gfx::vline(canvas, a, top - 1, 20, 15);
    gfx::vline(canvas, b, top - 1, 20, 15);
    // The zoom: dotted lines from the segment's ends out to the full width below.
    const int zy0 = top + 20, zy1 = top + 32;
    for (int y = zy0; y <= zy1; y += 2) {
        const float t = float(y - zy0) / float(zy1 - zy0);
        canvas.pixel(a + int(t * float(0 - a)), y, 6);
        canvas.pixel(b + int(t * float(127 - b)), y, 6);
    }
    draw_barcode(canvas, track_, 0, zy1 + 3, 128, 22, true);
    Line where("AT ");
    seconds_text(where, start, sample_.rate);
    Line length("+");
    seconds_text(length, end - start, sample_.rate);
    gfx::tiny(canvas, 0, kStageTop + 76, where, 8);
    gfx::tiny(canvas, 128 - gfx::tiny_width(length), kStageTop + 76, length, 12);
    gfx::tiny(canvas, 44, kStageTop + 76, "OK: NEW", 5);
    slice_knob_strip(canvas);
}

// SLICE's knobs: the rules, and this track's CREEP as modulation has it now.
void Ceremony::slice_knob_strip(enaga::Canvas &canvas) {
    int effective[4];
    for (int k = 0; k < 4; k++) {
        const int g = k < global_count_ ? global_map_[k] : -1;
        effective[k] = g < 0 ? 0 : g >= kTrackSlot ? engine_.track[track_].effective[g - kTrackSlot] : engine_.global[g];
    }
    draw_knob_strip(canvas, global_page_, effective);
}

// The whole sample as a barcode, the columns from `lit_a` to `lit_b` bright and the rest dim.
void Ceremony::draw_whole_sample(enaga::Canvas &canvas, int x0, int y0, int w, int h, int lit_a, int lit_b) {
    const int mid = y0 + h / 2;
    float levels[128];
    normalized_levels(0, sample_.frames, w, levels);
    for (int x = 0; x < w; x++) {
        const float shaped = levels[x];
        const int half = int(shaped * float(h / 2));
        const bool lit = x >= lit_a && x <= lit_b;
        gfx::vline(canvas, x0 + x, mid - half, 2 * half + 1, lit ? 4 + int(shaped * 11.0f) : 2 + int(shaped * 3.0f));
    }
}

// A small row of dots after a screen's name: one per group of knobs, the shown one lit.
void Ceremony::draw_group_dots(enaga::Canvas &canvas, ParamPage &page, int x) {
    const int groups = (page_param_count(page) + 3) / 4;
    if (groups < 2) return;
    for (int g = 0; g < groups; g++) canvas.rect(x + g * 5, 4, 3, 3, g == page.group() ? 15 : 4);
}

// PROJECT: the project's name, its sample, the tempo large with the swing drawn, and the load.
void Ceremony::draw_project(enaga::Canvas &canvas) {
    draw_header(canvas, false);
    draw_group_dots(canvas, global_page_, 60);
    const int top = kStageTop + 2;
    gfx::tiny(canvas, 0, top, "NAME", 5);
    if (unsaved_) gfx::tiny(canvas, 22, top, "UNSAVED", 9);
    {   // the card: how many minutes of take still fit on it (Enaga counts its free space after a mount)
        uint32_t free_kib = 0, total_kib = 0;
        const int32_t r = enaga::files::space(free_kib, total_kib);
        Line card;
        bool low = false;
        if (r == ENAGA_FILE_OK) {
            const uint32_t minutes = Take::minutes_left(free_kib);
            low = minutes < 10;
            card.add("CARD ");
            if (minutes >= 100 * 60) card.add("99H+");
            else if (minutes >= 60) card.number(int(minutes / 60)).add("H ").number(int(minutes % 60)).add('M');
            else card.number(int(minutes)).add('M');
        } else {
            card.add(r == ENAGA_FILE_BUSY ? "CARD ..." : "NO CARD");
            low = r != ENAGA_FILE_BUSY;
        }
        gfx::tiny(canvas, 128 - gfx::tiny_width(card), top, card, low ? 15 : 7);
    }
    canvas.text(0, top + 7, project_name_[0] ? project_name_ : "UNTITLED", 15);
    const char *slash = strrchr(sample_path_, '/');
    gfx::tiny(canvas, 0, top + 18, "SAMPLE", 5);
    gfx::tiny(canvas, 28, top + 18, Line().shown(sample_.data ? (slash ? slash + 1 : sample_path_) : "NONE"), 10);
    // Tempo, large; the swing as eight sixteenths, the offbeats pushed late.
    const int by = top + 30;
    const int end = gfx::big(canvas, 0, by, Line().number(engine_.global[kBpm]), 15, 4);
    gfx::tiny(canvas, end + 2, by + 6, "BPM", 9);
    const float swing = float(engine_.global[kSwing] - 50) / 50.0f;
    for (int i = 0; i < 8; i++) {
        const int x = 70 + i * 7 + ((i & 1) ? int(swing * 3.5f + 0.5f) : 0);
        gfx::round_rect(canvas, x, by + 3, 4, (i & 1) ? 4 : 6, (i & 1) ? 9 : 14);
    }
    gfx::tiny(canvas, 70, by + 12, "SWING", 5);
    // The load: the average as a ruler, the most since the start as a mark.
    const int ly = top + 50;
    const int avg = int(enaga::audio_load_average()), most = int(enaga::audio_load_max());
    gfx::tiny(canvas, 0, ly, "CPU", 5);
    gfx::dots(canvas, 16, ly + 2, 80, 2, 3);
    for (int x = 0; x < avg * 80 / 1000; x += 2) gfx::vline(canvas, 16 + x, ly, 5, 10);
    gfx::vline(canvas, 16 + most * 80 / 1000, ly - 1, 7, 15);
    gfx::tiny(canvas, 100, ly, Line().number(avg / 10).add('%'), 10);
    gfx::tiny(canvas, 0, top + 62, "OK: LOAD AND SAVE", 6);
    gfx::tiny(canvas, 128 - gfx::tiny_width("SETTINGS"), top + 62, "SETTINGS", global_page_.group() == 1 ? 15 : 5);
    draw_knob_strip(canvas, global_page_);
}

// SAMPLE: the file, the whole sample with every track's segment under it, the slicing rules on the knobs.
void Ceremony::draw_sample(enaga::Canvas &canvas) {
    draw_header(canvas, false);
    const int top = kStageTop + 2;
    gfx::tiny(canvas, 128 - gfx::tiny_width("OK: LOAD"), top, "OK: LOAD", 6);
    const char *shown = loader_.busy() ? loading_path_ : sample_path_, *slash = strrchr(shown, '/');
    canvas.text(0, top, Line().shown(sample_.data || loader_.busy() ? (slash ? slash + 1 : shown) : "NO SAMPLE", 14), 15);
    if (loader_.busy()) {
        const int p = int(loader_.progress_percent());
        gfx::tiny(canvas, 0, top + 12, Line("LOADING ").number(p).add('%'), 10);
        gfx::round_frame(canvas, 0, top + 20, 128, 9, 4);
        for (int x = 0; x < p * 124 / 100; x += 2) gfx::vline(canvas, 2 + x, top + 22, 5, 12);
        draw_knob_strip(canvas, global_page_);
        return;
    }
    if (!sample_.data) { draw_knob_strip(canvas, global_page_); return; }
    Line info;
    seconds_text(info, sample_.frames, sample_.rate);
    info.add("  ").number(int(sample_.rate)).add("HZ  ").add(sample_.channels == 2 ? "STEREO" : "MONO");
    gfx::tiny(canvas, 0, top + 9, info, 8);
    draw_whole_sample(canvas, 0, top + 17, 128, 22, 0, 127);
    draw_time_scale(canvas, sample_.frames, 0, top + 17, 128, 22, true);
    // Every track's segment, a lane each, its playhead a bright pixel with its trail.
    for (int t = 0; t < kTracks; t++) {
        uint32_t start, end;
        engine_.segment_now(t, start, end);
        const int y = top + 47 + t * 4;
        const int a = int(uint64_t(start) * 127 / sample_.frames);
        int b = int(uint64_t(end) * 127 / sample_.frames);
        if (b <= a) b = a + 1;
        gfx::dots(canvas, 0, y + 1, 128, 4, 2);
        gfx::hline(canvas, a, y, b - a + 1, t == track_ ? 15 : 7);
        gfx::hline(canvas, a, y + 1, b - a + 1, t == track_ ? 9 : 4);
        float lit[128];
        engine_.trail(t, start, end, b - a + 1, lit);
        for (int x = a; x <= b; x++) {
            const int g = int(lit[x - a] * 15.0f);
            if (g > 2 && x < 128) canvas.pixel(x, y + 2, g);
        }
    }
    draw_knob_strip(canvas, global_page_);
}

// FX: the delay's echoes (ping-pong alternating above and below the line), and the reverb's tail, its highs
// dying sooner as the damping rises. The group on the knobs is lit.
void Ceremony::draw_fx(enaga::Canvas &canvas) {
    draw_header(canvas, false);
    draw_group_dots(canvas, global_page_, 30);
    const int top = kStageTop + 2, h = 60, mid = top + h / 2;
    const bool delay_group = global_page_.group() < 2;   // DELAY and WEAR are the delay's, the rest the reverb's
    gfx::tiny(canvas, 0, top, "DELAY", delay_group ? 15 : 6);
    gfx::tiny(canvas, 66, top, "REVERB", delay_group ? 6 : 15);
    // Echoes over two seconds, worn as the delay wears them, more with every repeat: LOSS breaks them into
    // dashes, WOBBLE shifts them, SKIP leaves holes, SMEAR widens them.
    const int time_value = engine_.global[kDelayTime];
    float time = delay_time_s(time_value, float(engine_.global[kBpm]));
    if (time_value < kDelaySynced) time = Echo::fit(time);
    const float feedback = float(engine_.global[kDelayFeedback]) * 0.01f;
    const float tone = float(engine_.global[kDelayTone]) * 0.01f;
    const bool ping = engine_.global[kDelayPingPong] != 0;
    const float loss = float(engine_.global[kDelayLoss]) * 0.01f, wobble = float(engine_.global[kDelayWobble]) * 0.01f;
    const float skip = float(engine_.global[kDelaySkip]) * 0.01f, smear = float(engine_.global[kDelaySmear]) * 0.01f;
    if (time_value < kDelaySynced) {   // a note value: its time now, small
        char ms[13];
        fmt_delay_ms(int(time * 1000.0f + 0.5f), ms, sizeof ms);
        gfx::tiny(canvas, 62 - gfx::tiny_width(ms), top, ms, delay_group ? 8 : 4);
    }
    gfx::dots(canvas, 0, mid, 62, 2, 3);
    float amp = 1.0f, kept = 1.0f;   // kept: the chance a repeat has no hole yet
    for (int k = 0; k < 40 && amp > 0.004f; k++) {   // to -48 dB
        if (k > 0) kept *= 1.0f - 0.45f * skip;
        const uint32_t hash = uint32_t(k + 1) * 2654435761u;
        const float worn = float(k);   // passes through the loop
        int x = 1 + int(float(k) * time * 30.0f);    // 30 pixels a second
        if (k > 0) x += int((float(int(hash >> 28)) - 7.5f) * 0.12f * wobble * worn);
        if (x > 61) break;
        amp *= k ? feedback : 1.0f;
        if (k > 0 && float((hash >> 8) & 255) < 255.0f * (1.0f - kept)) continue;
        // In dB, 48 of them over the height: quiet repeats stay visible, so their wear shows.
        const float db = amp > 0.0f ? 6.0206f * enaga::dsp::log2(amp) : -100.0f;
        int len = int((1.0f + db * (1.0f / 48.0f)) * float(h / 2 - 8));
        if (len < 1) continue;
        const int grey = k == 0 ? 15 : 6 + int(amp * 9.0f * (0.5f + 0.5f * tone));
        int y0 = mid - len, n = 2 * len + 1;   // both sides; ping-pong: alternately above and below
        if (k > 0 && ping) { n = len + 1; y0 = k & 1 ? mid - len : mid; }
        const int gap = k > 0 && loss > 0.0f ? 1 + int(loss * worn * 0.6f) : 0;   // dashes, longer gaps as it wears
        const int width = k > 0 ? int(smear * worn * 0.7f + 0.5f) : 0;
        for (int dx = -width; dx <= width; dx++) {
            const int cx = x + dx;
            if (cx < 0 || cx > 61) continue;
            const int g = dx == 0 ? grey : grey - 1 - (dx < 0 ? -dx : dx);
            if (g < 4) continue;
            for (int y = y0; y < y0 + n; y++)
                if (!gap || ((y - y0) % (gap + 2)) < 2) canvas.pixel(cx, y, uint8_t(g));
        }
    }
    if (ping) { gfx::tiny(canvas, 0, top + 9, "L", 5); gfx::tiny(canvas, 0, top + h - 6, "R", 5); }
    // The tail over its decay time, drawn in dB so its whole fall shows: stepped as coarsely as RATE and HOLD
    // make it, the highs (TONE) a brighter band inside, and cut off where ERODE's floor ends it.
    const float decay = reverb_decay_s(engine_.global[kReverbDecay]);
    const float rtone = float(engine_.global[kReverbTone]) * 0.01f;
    const float rate = reverb_rate_hz(engine_.global[kReverbRate]);
    const float hold = float(engine_.global[kReverbHold]) * 0.01f;
    const int lost = int(float(engine_.global[kReverbErode]) * 0.13f + 0.5f);
    const float floor_db = -96.0f + 6.02f * float(lost);   // where truncation stops the tail
    const int rx = 66, rw = 62, base = top + h - 4, th = h - 14;
    // Steps: one every (24 kHz / rate) x 4 pixels at most, more held as HOLD rises.
    const int stair = 1 + int(hold * (24000.0f / rate) * 3.0f);
    for (int i = 0; i < rw; i++) {
        const int si = i - i % stair;
        const float t = float(si) / float(rw) * decay * 1.2f;
        const float db = -60.0f * t / decay;
        if (db < floor_db) {   // eroded away: a few stray grains past the floor
            if (lost > 0 && (gfx::hash(uint32_t(i) * 7919u) & 15) == 0) canvas.pixel(rx + i, base - 1, 6);
            continue;
        }
        const float body = 1.0f - db / floor_db;                             // 1 at the start, 0 at the floor
        const float highs = body * (0.3f + 0.7f * rtone);
        const int hb = int(body * float(th)), hh = int(highs * float(th));
        const float grain = clamp01(float(lost) / 13.0f + (1.0f - body) * float(lost) / 13.0f);
        for (int j = 0; j < hb; j++) {
            const bool high = j < hh;
            if (lost && (gfx::hash(uint32_t(i * 131 + j)) & 255) < uint32_t(grain * 120.0f)) continue;   // grit
            if (gfx::dither_on(rx + i, base - j, high ? 0.6f : 0.25f)) canvas.pixel(rx + i, base - j, high ? 11 : 5);
        }
        canvas.pixel(rx + i, base - hb, 15);
    }
    gfx::dots(canvas, rx, base + 1, rw, 2, 3);
    char decay_text[13], rate_text[13];
    fmt_decay(engine_.global[kReverbDecay], decay_text, sizeof decay_text, nullptr);
    fmt_space_rate(engine_.global[kReverbRate], rate_text, sizeof rate_text, nullptr);
    const int dw = gfx::tiny_width(decay_text);
    gfx::tiny(canvas, 128 - dw, top, decay_text, delay_group ? 6 : 12);
    gfx::tiny(canvas, 128 - gfx::tiny_width(rate_text), top + 7, rate_text, delay_group ? 4 : 8);
    // The returns, small.
    const int ry = top + h + 4;
    const float returns[2] = {float(engine_.global[kDelayReturn]) * 0.01f, float(engine_.global[kReverbReturn]) * 0.01f};
    for (int i = 0; i < 2; i++) {
        const int x = i * 66;
        gfx::tiny(canvas, x, ry, "RETURN", 5);
        gfx::dots(canvas, x + 26, ry + 2, 34, 2, 3);
        for (int k = 0; k < int(returns[i] * 34.0f); k += 2) gfx::vline(canvas, x + 26 + k, ry, 5, 10);
    }
    draw_knob_strip(canvas, global_page_);
}
