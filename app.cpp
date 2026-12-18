// ceremony for Enaga: a glitch sampler. One sample, eight tracks, each playing a random segment of it as a drone
// or as one-shots triggered by a perlin noise pattern, through crushers, overdrive and a filter, with four
// modulators per track, sixteen scenes and projects on the card. A port of ceremony (Rust, terminal) to the
// Enaga devices (SmplTrek, Lofi-12 XT, CyDrums); see PLAN.md for the controls.
//
// Two contexts (docs/api.md, "The two contexts"): everything here runs in the main context except audio(),
// which hands the block to the Engine. They share the Engine's single-word values.
#include "app.hpp"

bool Ceremony::init() {
    engine_.init();
    for (int t = 0; t < kTracks; t++) {
        for (PerlinGrid *&g : grids_[t]) g = new PerlinGrid;
        grids_[t][0]->generate(track_noise_seed(t), float(kTrackParams[kScale].initial) * 0.01f);
        grid_scale_[t] = kTrackParams[kScale].initial;
        engine_.track[t].grid = grids_[t][0];
    }
    io_ = new uint8_t[Project::kMaxBytes];
    preview_ring_ = new (std::nothrow) uint8_t[kPreviewRing];   // without it, the browser just lists
    take_.init();   // without its ring, F1 + F4 says so
    if (fft_.init(kFftSize)) {   // without them, FILTER draws the curve alone
        spectrum_work_ = new (std::nothrow) SpectrumWork;
        if (spectrum_work_) enaga::dsp::Fft::hann(spectrum_work_->window, kFftSize);
    }
    for (float &db : spectrum_) db = -120.0f;
    project_ = new Project;
    incoming_ = new Project;
    for (Snapshot &s : scenes_) s.defaults();
    for (int &led : step_led_) led = -1;
    drift_.seed(0x51A7D3u);

    for (int t = 0; t < kTracks; t++) {
        mixer_params_[t] = kTrackParams[kLevel];
        mixer_params_[t].name = kTrackNames[t];
        mixer_params_[kTracks + t] = kTrackParams[kPan];
        mixer_params_[kTracks + t].name = kTrackNames[t];
    }
    mixer_params_[2 * kTracks] = kGlobalParams[kMaster];
    mixer_params_[2 * kTracks].name = "MASTR";
    mixer_params_[2 * kTracks + 1] = kGlobalParams[kDelayReturn];
    mixer_params_[2 * kTracks + 1].name = "DELAY";
    mixer_params_[2 * kTracks + 2] = kGlobalParams[kReverbReturn];
    mixer_params_[2 * kTracks + 2].name = "REVRB";
    mixer_page_.set(mixer_title_, mixer_params_, kMixerCount, mixer_vals_);
    mixer_page_.set_columns(true);
    knobs_.set_acceleration(false);
    global_page_.set_acceleration(false);
    knobs_.set_user(const_cast<int16_t *>(&engine_.global[kTune]));   // SPEED shows its note with TUNE on
    global_page_.set_user(const_cast<int16_t *>(&engine_.global[kTune]));
    mod_page_.set_acceleration(false);
    mixer_page_.set_acceleration(false);
    open_page(kPlay);

    settings_.load();
    // Pick up where the last session left off.
    if (!load_project(autosave_path(), false)) notice_.show("F4, OK: LOAD A SAMPLE", 4000);
    return true;
}

void Ceremony::stop() {
    if (bench_step_ != BenchStep::off) bench_restore();   // the user's project is what gets saved
    take_.close_now();   // a take still running is closed whole
    if (sample_.data) {
        check_unsaved();
        settings_.set("UNSAVED", unsaved_ ? "1" : "0");   // the autosave restores the changes, not the save
        save_project(autosave_path());
    }
    settings_.save();
}

void Ceremony::update(uint32_t ms) {
    now_ = ms;
    if (loader_.waiting_room()) make_room();
    if (loader_.done()) sample_loaded();
    if (loader_.failed()) {
        notice_.show(loader_.error_text());
        loader_.cancel();
        pending_project_ = false;
    }
    if (old_sample_ && engine_.sample_released()) { delete[] old_sample_; old_sample_ = nullptr; }
    service_cue();
    service_lock();
    service_drift();
    for (int t = 0; t < kTracks; t++) regenerate_grid(t);
    if (ms - last_leds_ >= 33) { last_leds_ = ms; update_leds(); }
    engine_.scope_track = page_ == kFilter && spectrum_work_ ? track_ : -1;
    const int bpm = engine_.global[kBpm];
    if (bpm != tempo_set_) { tempo_set_ = bpm; enaga::clock::set_tempo(float(bpm)); }
    enaga::system::set_busy(enaga::clock::running() || take_.state() != Take::kIdle);
    int32_t take_result;
    if (take_.poll(take_result)) take_finished(take_result);
    service_bench();
    service_preview(ms);
    if (page_ == kProject && ms - unsaved_ms_ >= 500) { unsaved_ms_ = ms; check_unsaved(); }
}

void Ceremony::audio(const float *in, float *out, uint32_t frames) {
    // BENCH: the last block's load (Enaga's figure for it, per mille), while armed; then says it let go.
    const int arm = bench_arm_;
    if (arm == 1) bench_meter_->add(enaga::audio_load());
    else if (arm == 2) bench_arm_ = 3;
    engine_.render(in, out, frames);
    take_.process(out, frames, engine_.block_ticks, engine_.block_tick_count, engine_.block_running);
    mix_preview(out, frames);   // after the take: a recording keeps the tracks as they were, unducked
}

// The preview added over the tracks, ducked while it sounds, at the master level.
void Ceremony::mix_preview(float *out, uint32_t frames) {
    const float target = preview_on_ ? kPreviewDuck : 1.0f;
    if (target == 1.0f && duck_ == 1.0f) return;
    const float gain = float(engine_.global[kMaster]) * 0.01f, rate = preview_.rate_for(0.0f);
    float l[64], r[64];
    for (uint32_t done = 0; done < frames;) {
        const uint32_t n = frames - done < 64 ? frames - done : 64;
        for (uint32_t i = 0; i < n; i++) l[i] = r[i] = 0.0f;
        preview_.render_add(l, r, int(n), rate, gain, gain);
        for (uint32_t i = 0; i < n; i++) {
            duck_ += (target - duck_) * kPreviewSlew;
            float *o = out + 2 * (done + i);
            o[0] = enaga_clamp(o[0] * duck_ + l[i], -1.0f, 1.0f);
            o[1] = enaga_clamp(o[1] * duck_ + r[i], -1.0f, 1.0f);
        }
        done += n;
    }
    if (target == 1.0f && duck_ > 0.9999f) duck_ = 1.0f;
}

void Ceremony::on_key(int key, bool down) {
    if (page_ == kBench) {   // while it runs only CLR does anything (it stops it); after, any key goes back
        if (!down) return;
        if (bench_step_ != BenchStep::off) { if (key == ENAGA_KEY_CLR) bench_stop(); }
        else open_page(kProject);
        return;
    }
    if (key == ENAGA_KEY_F1) { func_ = down; return; }
    if (dialog_.active()) {
        if (dialog_.key(key, down) == Action::yes) {
            switch (asking_) {
            case Ask::load_project: open_page(kProject); load_project(pending_path_, true); break;
            case Ask::load_sample: load_sample(pending_path_); open_page(kSample); break;
            case Ask::save_over: save_as(pending_path_); break;
            }
        }
        return;
    }
    if (text_.active()) {
        Action a = text_.key(key, down);
        if (a == Action::chosen) save_as_asking(text_.text());
        return;
    }
    if (page_ == kMenu) {
        Action a = list_.key(key, down);
        if (a == Action::chosen) menu_chosen();
        else if (a == Action::back) open_page(kProject);
        if (a != Action::none || !down) return;
    }
    if (page_ == kBrowser) {
        Action a = browser_.key(key, down);
        if (a == Action::chosen) file_chosen();
        else if (a == Action::back) { if (browse_project_) open_file_menu(); else open_page(kSample); }
        if (a != Action::none || !down) return;
    }
    if (!down) return;

    if (key >= ENAGA_KEY_STEP1 && key < ENAGA_KEY_STEP1 + kScenes) {
        int scene = key - ENAGA_KEY_STEP1;
        if (func_) store_scene(scene);
        else recall_scene(scene);
        return;
    }
    switch (key) {
    case ENAGA_KEY_CLR:   // F1 + CLR: what is on screen rolled, the knobs or all tracks; CLR: the last roll undone
        if (func_ && page_ == kOverview) roll_all();
        else if (func_) roll_page();
        else undo_roll();
        return;
    case ENAGA_KEY_F2: open_page(func_ ? kVisual : kOverview); return;
    case ENAGA_KEY_F3: open_page(kProject); return;
    case ENAGA_KEY_F4: if (func_) take_key(); else open_page(kSample); return;
    case ENAGA_KEY_F6: open_page(func_ ? kPerform : kFx); return;
    case ENAGA_KEY_F7: open_page(kMixer); return;
    case ENAGA_KEY_F8: open_page(kSceneList); return;
    case ENAGA_KEY_F5:
        if (func_) {   // F1 + F5: from the top of the bar
            enaga::clock::stop();
            enaga::clock::locate(0);
            enaga::clock::start();
        } else if (enaga::clock::running()) {
            enaga::clock::stop();
        } else {
            enaga::clock::start();
        }
        return;
    case ENAGA_KEY_OK:
        if (page_ == kProject) { open_file_menu(); return; }
        if (page_ == kSample) { open_sample_browser(); return; }
        roll_segments(func_);
        return;
    case ENAGA_KEY_LEFT:
    case ENAGA_KEY_RIGHT:
        if (page_ == kMod) { select_mod(mod_ + (key == ENAGA_KEY_RIGHT ? 1 : kMods - 1)); return; }
        select_track((track_ + (key == ENAGA_KEY_RIGHT ? 1 : kTracks - 1)) % kTracks);
        return;
    default: break;
    }
    if (ParamPage *page = current_page()) {
        if (page->key(key, down) == Action::changed) {   // a knob push: back to its initial value
            page_changed(page->changed());
            if (key >= ENAGA_KEY_PUSH_A && key <= ENAGA_KEY_PUSH_D) turned_ms_[key - ENAGA_KEY_PUSH_A] = now_;
        }
    }
}

void Ceremony::on_encoder(int encoder, int delta) {
    if (dialog_.active() || page_ == kBench) return;
    if (text_.active()) { text_.encoder(encoder, delta); return; }
    if (page_ == kMenu) { list_.encoder(encoder, delta); return; }
    if (page_ == kBrowser) { browser_.encoder(encoder, delta); return; }
    if (encoder == 4 && page_ == kVisual) {   // VALUE: LATHE (F1: in fives)
        const enaga::ui::Param &p = kGlobalParams[kVisLathe];
        const int v = engine_.global[kVisLathe] + delta * (func_ ? 5 : 1);
        engine_.global[kVisLathe] = int16_t(v < p.min ? p.min : v > p.max ? p.max : v);
        turned_ms_[4] = now_;
        return;
    }
    if (encoder == 4) {   // VALUE: the track
        select_track(((track_ + delta) % kTracks + kTracks) % kTracks);
        return;
    }
    ParamPage *page = current_page();
    if (!page || encoder > 3) return;
    bool changed;
    if (func_) {   // F1 + turn: coarse, from one round value to the next
        const int i = page->group() * 4 + encoder;
        if (i >= page_param_count(*page)) return;
        const int c = coarse_step(page_param(*page, i)), v = page->value(i);
        int base = (v >= 0 ? v : v - c + 1) / c * c;   // the round value at or below
        if (delta < 0 && base != v) delta++;          // already below v: that's one step down
        changed = page->set_value(i, base + delta * c);
    } else {
        changed = page->encoder(encoder, delta) == Action::changed;
    }
    if (changed) {
        page_changed(page->changed());
        turned_ms_[encoder] = now_;
    }
}

// F1 + turn's step: about a twentieth of the range, rounded down to 1, 2 or 5 times a power of ten (a 0-100 %
// in 5s, -100-100 in 10s, BPM in 10s); short ranges keep their single step.
int Ceremony::coarse_step(const enaga::ui::Param &p) {
    const int step = p.step > 0 ? p.step : 1, steps = (p.max - p.min) / step;
    int coarse = 1;
    for (int nice = 1; nice * 20 <= steps; nice *= 10)
        for (int m = 1; m <= 5; m += m == 1 ? 1 : 3) if (nice * m * 20 <= steps) coarse = nice * m;   // 1, 2, 5
    return coarse * step;
}

void Ceremony::select_mod(int m) {
    mod_ = m % kMods;
    build_mod_page();
}

// The lower row picks the track (F1: mutes it; on the mixer a pad mutes, F1 + pad solos); the upper row opens
// the track's screens.
void Ceremony::on_pad_press(int pad, int) {
    if (text_.active() || dialog_.active() || page_ == kBench) return;
    const int screen = screen_of_pad(pad);
    if (performing() && screen >= 0) { perform_press(screen); return; }
    if (screen == kMod && page_ == kMod) { select_mod(mod_ + 1); return; }   // again: the next modulator
    if (screen >= 0) { open_page(Screen(screen)); return; }
    const int t = track_of_pad(pad);
    if (t < 0) return;
    if (page_ == kMixer) {
        if (func_) engine_.track[t].solo = !engine_.track[t].solo;
        else engine_.track[t].mute = !engine_.track[t].mute;
        return;
    }
    if (func_) { engine_.track[t].mute = !engine_.track[t].mute; return; }
    if (performing()) { engine_.perform_feed = engine_.perform_feed ^ (1u << t); return; }
    select_track(t);
    lock_pad_ = t;                    // held on: a lock (service_lock)
    lock_pad_ms_ = now_;
}

void Ceremony::on_pad_release(int pad) {
    if (track_of_pad(pad) == lock_pad_) lock_pad_ = -1;
    const int effect = screen_of_pad(pad);
    if (effect >= 0) perform_release(effect);   // whatever page is open: an effect never outlives its press
}

void Ceremony::on_pad_pressure(int pad, int pressure) {
    const int effect = screen_of_pad(pad);
    if (effect >= 0 && ((engine_.perform_held >> effect) & 1u)) engine_.perform_pressure[effect] = uint8_t(pressure);
}

bool Ceremony::performing() const { return page_ == kPerform || page_ == kVisual; }

bool Ceremony::perform_reads(int e) { return e == kPfSkip || e == kPfReverse || e == kPfSeek || e == kPfPhase; }

void Ceremony::perform_press(int e) {
    engine_.perform_pressure[e] = 0;
    perform_order_[e] = ++perform_presses_;
    engine_.perform_held = engine_.perform_held | (1u << e);
    perform_pick_reader();
    if (e != perform_shown_) {   // PERFORM's knob A is the last pressed's (the visualizer keeps its own knobs)
        perform_shown_ = e;
        turned_ms_[0] = 0;
        if (page_ == kPerform) open_page(kPerform);
    }
}

void Ceremony::perform_release(int e) {
    if (!((engine_.perform_held >> e) & 1u)) return;
    engine_.perform_held = engine_.perform_held & ~(1u << e);
    perform_pick_reader();
}

void Ceremony::perform_release_all() {
    engine_.perform_held = 0;
    engine_.perform_reader = -1;
}

void Ceremony::perform_pick_reader() {
    int reader = -1;
    for (int e = 0; e < kPerformEffects; e++)
        if (((engine_.perform_held >> e) & 1u) && perform_reads(e) && (reader < 0 || perform_order_[e] > perform_order_[reader]))
            reader = e;
    engine_.perform_reader = reader;
}

bool Ceremony::track_screen(Page p) { return p < kTrackScreens; }

Ceremony::ParamPage *Ceremony::current_page() {
    switch (page_) {
    case kMod: return &mod_page_;
    case kMixer: return &mixer_page_;
    case kOverview: case kProject: case kSample: case kFx: case kSlice: case kPerform: case kSceneList: case kVisual:
        return &global_page_;
    case kMenu: case kBrowser: case kBench: return nullptr;
    default: return &knobs_;
    }
}

void Ceremony::open_page(Page page) {
    if (page != page_) for (uint32_t &t : turned_ms_) t = 0;
    if (performing() && page != kPerform && page != kVisual) perform_release_all();   // its pads mean something else now
    if (page == kVisual && page_ != kVisual) open_visual();
    if (page_ == kVisual && page != kVisual) enaga::system::frame_rate(20);
    if (page == kProject && page_ != kProject) check_unsaved();   // right from the first frame
    page_ = page;
    if (track_screen(page) && page != kMod && page != kSlice) {
        static const int kInsertKnobs[4] = {kInsert, kInsertA, kInsertB, kInsertMix};
        knob_count_ = page == kColour ? 8 : 4;
        for (int k = 0; k < knob_count_; k++) {
            const int p = k < 4 ? kTrackKnobs[page][k] : kInsertKnobs[k - 4];
            knob_map_[k] = p;
            knob_params_[k] = p < 0 ? kBlank : kTrackParams[p];
        }
        name_type_knobs();
        knobs_.set(kScreenNames[page], knob_params_, knob_count_, knob_vals_);
        knobs_.show_group(0);
    } else if (current_page() == &global_page_) {
        const int perform_slots[] = {kPerfSkip + perform_shown_, kPerfPush, -1, -1};
        const int *slots = page == kPerform ? perform_slots : page == kVisual ? kVisualSlots : page == kSceneList ? kSceneSlots : page == kFx ? kFxSlots : page == kSample ? kSampleSlots : page == kSlice ? kSliceSlots
                         : page == kProject ? kProjectSlots : kOverviewSlots;
        global_count_ = page == kFx ? int(sizeof kFxSlots / sizeof kFxSlots[0])
                      : page == kProject ? int(sizeof kProjectSlots / sizeof kProjectSlots[0]) : 4;
        for (int i = 0; i < global_count_; i++) {
            global_map_[i] = slots[i];
            global_params_[i] = slots[i] < 0 ? kBlank : slots[i] >= kTrackSlot ? kTrackParams[slots[i] - kTrackSlot]
                                                                 : kGlobalParams[slots[i]];
        }
        global_page_.set(kScreenNames[page], global_params_, global_count_, global_vals_);
        global_page_.set_group_names(page == kFx ? kFxGroups : nullptr);
        global_page_.show_group(0);
    }
    refresh_page();
}

// Knobs that are what a type makes them: FILTER's D by the filter's TYPE, COLOUR's second set by the insert's.
void Ceremony::name_type_knobs() {
    if (page_ == kFilter) knob_params_[3] = filter_param(engine_.track[track_].values[kFilterType]);
    if (page_ != kColour) return;
    const int type = engine_.track[track_].values[kInsert];
    knob_params_[5] = insert_param(type, kInsertA);
    knob_params_[6] = insert_param(type, kInsertB);
    knob_params_[7] = type == kInsertOff ? kBlank : kTrackParams[kInsertMix];
}

// A track parameter's name as a modulator's destination: the insert's knobs go by what they are in the slot's type.
const char *Ceremony::target_name(int p) const {
    if (p == kFilterD) return filter_param(engine_.track[track_].values[kFilterType]).name;
    const int type = engine_.track[track_].values[kInsert];
    return (p == kInsertA || p == kInsertB) && type != kInsertOff ? insert_param(type, p).name : kTrackParams[p].name;
}

// Reloads the current page's values from the engine (after a track switch, a scene, a randomize). The pages
// keep pointing at the same value arrays, so they keep their group.
void Ceremony::refresh_page() {
    if (current_page() == &knobs_) {
        name_type_knobs();
        for (int k = 0; k < knob_count_; k++) knob_vals_[k] = knob_map_[k] < 0 ? 0 : engine_.track[track_].values[knob_map_[k]];
        return;
    }
    if (current_page() == &global_page_) {
        for (int i = 0; i < global_count_; i++) {
            const int g = global_map_[i];
            global_vals_[i] = g < 0 ? 0 : g >= kTrackSlot ? engine_.track[track_].values[g - kTrackSlot] : engine_.global[g];
        }
        g_segment_mode = engine_.global[kSegMode];
        return;
    }
    switch (page_) {
    case kMod: build_mod_page(); break;
    case kMixer:
        for (int t = 0; t < kTracks; t++) {
            mixer_vals_[t] = engine_.track[t].values[kLevel];
            mixer_vals_[kTracks + t] = engine_.track[t].values[kPan];
        }
        mixer_vals_[2 * kTracks] = engine_.global[kMaster];
        mixer_vals_[2 * kTracks + 1] = engine_.global[kDelayReturn];
        mixer_vals_[2 * kTracks + 2] = engine_.global[kReverbReturn];
        break;
    default: break;
    }
}

void Ceremony::page_changed(int p) {
    if (current_page() == &knobs_) {
        touch(track_);
        if (knob_map_[p] >= 0) engine_.track[track_].values[knob_map_[p]] = int16_t(knob_vals_[p]);
        if (knob_map_[p] == kInsert || knob_map_[p] == kFilterType) name_type_knobs();
        return;
    }
    if (current_page() == &global_page_) {
        const int g = global_map_[p];
        if (g < 0) return;
        if (g >= kTrackSlot) {
            touch(track_);
            engine_.track[track_].values[g - kTrackSlot] = int16_t(global_vals_[p]);
            return;
        }
        if (g == kSceneDrift && !engine_.global[g]) drift_.release();   // on: everything is free to go
        engine_.global[g] = int16_t(global_vals_[p]);
        // The segment lengths: five relative ones, eight absolute; MIN never above MAX.
        const int top = engine_.global[kSegMode] ? 7 : 4;
        int lo = engine_.global[kSegMin], hi = engine_.global[kSegMax];
        if (lo > top) lo = top;
        if (hi > top) hi = top;
        if (g == kSegMax && lo > hi) lo = hi;
        if (lo > hi) hi = lo;
        engine_.global[kSegMin] = int16_t(lo);
        engine_.global[kSegMax] = int16_t(hi);
        refresh_page();
        return;
    }
    switch (page_) {
    case kMod: touch(track_); mod_changed(p); break;
    case kMixer: {
        int v = mixer_vals_[p];
        if (p < 2 * kTracks) touch(p % kTracks);
        if (p < kTracks) engine_.track[p].values[kLevel] = int16_t(v);
        else if (p < 2 * kTracks) engine_.track[p - kTracks].values[kPan] = int16_t(v);
        else if (p == 2 * kTracks) engine_.global[kMaster] = int16_t(v);
        else if (p == 2 * kTracks + 1) engine_.global[kDelayReturn] = int16_t(v);
        else engine_.global[kReverbReturn] = int16_t(v);
        break;
    }
    default: break;
    }
}

// The modulator page: the modulator's settings for its type, then its depth on every modulatable parameter
// of the track. A parameter is driven by at most one modulator; giving it a depth here takes it over.
void Ceremony::build_mod_page() {
    const int group = mod_page_.group();
    const volatile int16_t *mp = engine_.track[track_].mods[mod_];
    const int type = mp[kModType], sync = mp[kModSync];
    mod_count_ = 0;
    auto add = [&](int index) {
        mod_params_[mod_count_] = kModParams[index];
        mod_map_[mod_count_] = index;
        mod_vals_[mod_count_] = mp[index];
        mod_count_++;
    };
    add(kModType);
    if (type == kWave) {
        add(kModShape); add(kModSync); add(sync == kSyncTempo ? kModDiv : kModRate);
        add(kModFold); add(kModWarp); add(kModRange);
        if (sync == kSyncTrigger) add(kModFrom);
    } else if (type == kTuring) {
        add(kModSync); add(sync == kSyncTempo ? kModDiv : kModRate); add(kModProb);
        add(kModSmooth); add(kModLength); add(kModScale); add(kModRange);
        if (sync == kSyncTrigger) add(kModFrom);
    } else {
        add(kModSource);
    }
    mod_setup_groups_ = (mod_count_ + 3) / 4;
    while (mod_count_ % 4) {   // the destinations start a group of their own
        mod_params_[mod_count_] = kBlank;
        mod_map_[mod_count_] = -1;
        mod_vals_[mod_count_] = 0;
        mod_count_++;
    }
    const TrackShared &sh = engine_.track[track_];
    for (int p = 0; p < kTrackParamCount; p++) {
        if (!modulatable(p)) continue;
        mod_params_[mod_count_] = {.name = target_name(p), .min = -100, .max = 100, .initial = 0, .format = format_depth};
        mod_map_[mod_count_] = 100 + p;
        mod_vals_[mod_count_] = sh.route[p] == mod_ ? sh.depth[p] : 0;
        mod_count_++;
    }
    Line title;
    title.add('T').number(track_ + 1).add(" MOD ").number(mod_ + 1);
    title.copy_to(mod_title_, sizeof mod_title_);
    mod_page_.set(mod_title_, mod_params_, mod_count_, mod_vals_);
    mod_page_.show_group(group);
}

void Ceremony::mod_changed(int i) {
    TrackShared &sh = engine_.track[track_];
    const int index = mod_map_[i], v = mod_vals_[i];
    if (index < 0) return;
    if (index >= 100) {
        const int p = index - 100;
        if (v != 0) { sh.depth[p] = int8_t(v); sh.route[p] = int8_t(mod_); }
        else if (sh.route[p] == mod_) { sh.route[p] = -1; sh.depth[p] = 0; }
        return;
    }
    if (index == kModType && v == kTuring) sh.mods[mod_][kModSeed] = int16_t(random_.next() & 0x7FFF);
    if (index == kModSync && v == kSyncTempo) {   // the division nearest the rate
        const float hz = mod_rate_hz(sh.mods[mod_][kModRate]);
        const float qn = hz > 0 ? float(engine_.global[kBpm]) / 60.0f / hz : 2.0f;
        int best = 4;
        float best_d = 1e9f;
        for (int d = 0; d < 8; d++) {
            float diff = kModDivQuarters[d] - qn;
            if (diff < 0) diff = -diff;
            if (diff < best_d) { best_d = diff; best = d; }
        }
        sh.mods[mod_][kModDiv] = int16_t(best);
    }
    sh.mods[mod_][index] = int16_t(v);
    if (index == kModType || index == kModSync) build_mod_page();   // what is shown depends on these
}

// A track's pad held long enough: it locks, or is let go.
void Ceremony::service_lock() {
    if (lock_pad_ < 0 || now_ - lock_pad_ms_ < kLockMs) return;
    const int t = lock_pad_;
    lock_pad_ = -1;
    const uint32_t now = locks() ^ (1u << t);
    engine_.global[kLocks] = int16_t(now);
    if (now >> t & 1) drop_seep(t);   // on its way to another cell: it stays
    notice_.show(Line("TRACK ").number(t + 1).add(now >> t & 1 ? " LOCKED" : " UNLOCKED"));
}

void Ceremony::select_track(int t) {
    track_ = t;
    refresh_page();
}

Ceremony::Roll Ceremony::roll() {
    Roll r;
    const uint32_t frames = sample_.frames;
    uint32_t lo, hi;
    if (engine_.global[kSegMode]) {
        auto ms_frames = [&](int ms) { return uint32_t(ms) * sample_.rate / 1000u; };
        lo = ms_frames(kSegAbsoluteMs[engine_.global[kSegMin] & 7]);
        hi = ms_frames(kSegAbsoluteMs[engine_.global[kSegMax] & 7]);
    } else {
        auto rel = [](int i) { return kSegRelativeDivisors[i > 4 ? 4 : i < 0 ? 0 : i]; };
        lo = frames / uint32_t(rel(engine_.global[kSegMin]));
        hi = frames / uint32_t(rel(engine_.global[kSegMax]));
    }
    if (lo < 1) lo = 1;
    if (hi < lo) hi = lo;
    if (hi > frames) hi = frames;
    if (lo > hi) lo = hi;
    const uint32_t size = lo + random_.next() % (hi - lo + 1);
    r.start = frames > size ? random_.next() % (frames - size + 1) : 0;
    r.end = r.start + size;
    r.mode = int16_t(random_.next() & 1);
    r.division = int16_t(random_.next() % kDivisionCount);
    return r;
}

void Ceremony::randomize(int t) {
    if (!sample_.data) return;
    const Roll r = roll();
    TrackShared &sh = engine_.track[t];
    sh.values[kMode] = r.mode;
    sh.values[kDivision] = r.division;
    set_segment(t, r.start, r.end);
}

void Ceremony::set_segment(int t, uint32_t start, uint32_t end) {
    TrackShared &sh = engine_.track[t];
    sh.segment_start = start;
    sh.segment_end = end;
    sh.segment_serial = sh.segment_serial + 1;
}

// Regenerates a track's grid when its SCALE changed, into the spare grid once the engine has let go of it.
void Ceremony::regenerate_grid(int t) {
    TrackShared &sh = engine_.track[t];
    // The spare may be what waits' (a scene, or a track's own change), which brings its own SCALE anyway.
    if (cue_scene_ >= 0 || drift_.going(t) >= 0) return;
    const int scale = sh.values[kScale];
    if (scale == grid_scale_[t] || sh.grid_seen != sh.grid_serial) return;
    PerlinGrid *spare = sh.grid == grids_[t][0] ? grids_[t][1] : grids_[t][0];
    spare->generate(track_noise_seed(t), float(scale) * 0.01f);
    grid_scale_[t] = scale;
    sh.grid = spare;
    sh.grid_serial = sh.grid_serial + 1;
}

// F1 + F4: arm a take (reaching PAST bars back while the transport runs, else from the next bar; from the top if
// stopped), cancel one armed, or end one recording at the end of its bar.
void Ceremony::take_key() {
    switch (take_.state()) {
    case Take::kIdle: {
        char path[40];
        if (!free_take_path(path)) { notice_.show("NO FREE TAKE NAME"); return; }
        int back = -1;
        const int32_t r = take_.arm(path, kTakePastBars[engine_.global[kTakePast]], &back);
        if (r != ENAGA_FILE_OK) { notice_.show(r == ENAGA_FILE_BUSY ? "NO MEMORY FOR TAKES" : enaga::files::error_name(r)); return; }
        if (back > 0) { notice_.show(Line("REC FROM ").number(back).add(back == 1 ? " BAR BACK" : " BARS BACK")); return; }
        if (back == 0) { notice_.show("REC FROM THIS BAR"); return; }
        if (!enaga::clock::running()) {
            enaga::clock::locate(0);
            enaga::clock::start();
        }
        notice_.show("REC FROM NEXT BAR");
        return;
    }
    case Take::kArmed: take_.cancel(); notice_.show("TAKE CANCELLED"); return;
    case Take::kRecording: take_.end(); notice_.show("REC TO END OF BAR"); return;
    default: return;
    }
}

// The first free /SAMPLES/CEREMONY/TAKEnnn.WAV, counting on from the last one used.
bool Ceremony::free_take_path(char *out) {
    enaga::files::make_folder("/SAMPLES");
    enaga::files::make_folder("/SAMPLES/CEREMONY");
    static const char kFolder[] = "/SAMPLES/CEREMONY/TAKE";   // longer than a Line holds
    for (int n = next_take_; n <= 999; n++) {
        char *p = out;
        for (const char *c = kFolder; *c; c++) *p++ = *c;
        *p++ = char('0' + n / 100);
        *p++ = char('0' + n / 10 % 10);
        *p++ = char('0' + n % 10);
        for (const char *c = ".WAV"; *c; c++) *p++ = *c;
        *p = 0;
        enaga::files::Info info;
        if (enaga::files::info(out, info) == ENAGA_FILE_OK) continue;
        next_take_ = n + 1;
        return true;
    }
    return false;
}

void Ceremony::take_finished(int32_t result) {
    const char *slash = strrchr(take_.path(), '/');
    Line text;
    if (result != ENAGA_FILE_OK) text.add("REC: ").add(enaga::files::error_name(result));
    else if (take_.frames_lost()) text.add("SAVED, LOST ").number(int(take_.frames_lost()));
    else text.add("SAVED ").add(slash ? slash + 1 : take_.path());
    text.copy_to(take_notice_, sizeof take_notice_);
    notice_.show(take_notice_);
}

ENAGA_APP(Ceremony)
