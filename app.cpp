// ceremony for Enaga: a glitch sampler. One sample, eight tracks, each playing a random segment of it as a drone
// or as one-shots triggered by a perlin noise pattern, through crushers, overdrive and a filter, with four
// modulators per track, sixteen scenes and projects on the card. A port of ceremony (Rust, terminal) to the
// Enaga devices (SmplTrek, Lofi-12 XT, CyDrums); see PLAN.md for the controls.
//
// Two contexts (docs/api.md, "The two contexts"): everything here runs in the main context except audio(),
// which hands the block to the Engine. They share the Engine's single-word values.
#include <enaga/app.hpp>
#include <enaga/clock.hpp>
#include <enaga/files.hpp>
#include <enaga/settings.hpp>
#include <enaga/string.h>
#include <enaga/ui.hpp>
#include <enaga/wav.hpp>

#include "bench.hpp"
#include "dice.hpp"
#include "drift.hpp"
#include "engine.hpp"
#include "gfx.hpp"
#include "project.hpp"
#include "take.hpp"
#include "visual.hpp"

using namespace ceremony;
using enaga::ui::Action;
using enaga::ui::Line;

namespace {

// The track pads: the lower row of eight, left to right (the even pads; docs/hardware.md "Panel MCU" in Enaga).
constexpr int kTrackPads[kTracks] = {0, 2, 4, 6, 8, 10, 12, 14};

int track_of_pad(int pad) {
    for (int t = 0; t < kTracks; t++)
        if (kTrackPads[t] == pad) return t;
    return -1;
}

void copy_text(char *out, const char *in, size_t max) {
    size_t i = 0;
    for (; in[i] && i + 1 < max; i++) out[i] = in[i];
    out[i] = 0;
}

// The sample browser's preview: the file under the cursor plays from the card once the cursor has rested on it,
// with the tracks ducked meanwhile.
constexpr uint32_t kPreviewRing = 1u << 18;     // 1.4 s of 16-bit stereo at 48 kHz
constexpr uint32_t kPreviewDelayMs = 250;       // resting time before it starts, so scrolling past stays quiet
constexpr float kPreviewDuck = 0.25f;           // the tracks' level while a preview sounds
constexpr float kPreviewSlew = 0.001f;          // per frame: about 20 ms to duck and to come back

// A slot that fills out a group of four on a page: no name, nothing to turn.
const char *const kBlankLabel[] = {""};
constexpr enaga::ui::Param kBlank = {.name = "", .min = 0, .max = 0, .initial = 0, .labels = kBlankLabel};

// The mixer page, in columns: the eight levels, the eight pans, then the master and the effect returns.
const char *const kTrackNames[kTracks] = {"TRK1", "TRK2", "TRK3", "TRK4", "TRK5", "TRK6", "TRK7", "TRK8"};
const char *const kMixerTitles[] = {"LEVEL 1-4", "LEVEL 5-8", "PAN 1-4", "PAN 5-8", "OUTPUT"};
constexpr int kMixerCount = 2 * kTracks + 3;

// The screens. The upper pads open the track screens, left to right; F2-F4 and F6-F8 the global ones.
enum Screen {
    kPlay, kSlice, kPattern, kFilter, kColour, kMix, kMod,     // the track's
    kOverview, kProject, kSample, kFx, kMixer, kSceneList,        // the whole piece's
    kMenu, kBrowser, kBench,
    kPerform,                                                   // F1 + F6: the pads play effects
    kVisual,                                                    // F1 + F2: the visualizer, the pads as on PERFORM
};
constexpr int kTrackScreens = 7;
constexpr int kScreenPads[kTrackScreens] = {1, 3, 5, 7, 9, 11, 13};   // the upper row, left to right
const char *const kScreenNames[] = {"PLAY", "SLICE", "PATTERN", "FILTER", "COLOUR", "MIX", "MOD",
                                    "OVERVIEW", "PROJECT", "SAMPLE", "FX", "MIXER", "SCENES", "FILE", "FILES", "BENCH",
                                    "PERFORM", "VISUAL"};

int screen_of_pad(int pad) {
    for (int s = 0; s < kTrackScreens; s++)
        if (kScreenPads[s] == pad) return s;
    return -1;
}

// The track screens' knobs A-D (-1 none). MOD has a page of its own.
constexpr int kTrackKnobs[kTrackScreens][4] = {
    {kMode, kDivision, kSpeed, kLevel},
    {-1, -1, -1, -1},
    {kPerlinX, kPerlinY, kThreshold, kScale},
    {kFilterType, kCutoff, kResonance, -1},
    {kDecimate, kBits, kDrive, kTone},
    {kLevel, kPan, kDelaySend, kReverbSend},
    {-1, -1, -1, -1},
};

// The global screens' parameters, in groups of four (-1 a blank); SELECT LEFT / RIGHT flips the groups.
constexpr int kOverviewSlots[] = {kBpm, kSwing, kMaster, -1};
constexpr int kProjectSlots[] = {kBpm, kSwing, kMaster, kTune,
                                 kGlitch, kFlash, kAutoplay, kSceneQuantize};   // the project's settings
constexpr int kSampleSlots[] = {kSegMode, kSegMin, kSegMax, -1};
// A slot from kTrackSlot on is the selected track's parameter (slot - kTrackSlot), not a project one.
constexpr int kTrackSlot = 1000;
constexpr int kSliceSlots[] = {kSegMode, kSegMin, kSegMax, kTrackSlot + kCreep};
constexpr int kFxSlots[] = {kDelayTime, kDelayFeedback, kDelayTone, kDelayPingPong,
                            kDelayLoss, kDelayWobble, kDelaySkip, kDelaySmear,
                            kReverbSize, kReverbDecay, kReverbTone, kReverbRate,
                            kReverbErode, kReverbHold, -1, -1};   // the returns: MIXER, OUTPUT
const char *const kFxGroups[] = {"DELAY", "WEAR", "REVERB", "GRAIN"};
constexpr int kSceneSlots[] = {kSceneDrift, kSceneStray, -1, -1};
constexpr int kVisualSlots[] = {kVisTrail, kVisStir, kVisTear, kVisPour};
constexpr int kMaxGlobalSlots = 16;

const char *const kFileMenuItems[] = {"LOAD SAMPLE", "LOAD PROJECT", "SAVE PROJECT", "SAVE PROJECT AS", "BENCH"};

// Short names for the knob strip's labels (six characters of the 3 x 5 font fit a cell); others are cut.
struct ShortName { const char *name, *label; };
constexpr ShortName kShortNames[] = {
    {"DIVISION", "DIV"}, {"PERLIN X", "X"}, {"PERLIN Y", "Y"}, {"THRESHOLD", "THRESH"}, {"FILTER", "TYPE"},
    {"RESONANCE", "RESO"}, {"DECIMATE", "RATE"}, {"DELAY SEND", "DELAY"}, {"REVERB SEND", "REVERB"},
    {"PROBABILITY", "PROB"}, {"SEG MODE", "SLICES"}, {"SEG MIN", "MIN"}, {"SEG MAX", "MAX"},
    {"DELAY LEVEL", "DELAY"}, {"REVERB LEVEL", "REVERB"}, {"DELAY TIME", "TIME"}, {"DLY FEEDBACK", "FEEDBK"},
    {"DELAY TONE", "TONE"}, {"PING PONG", "PINGPG"}, {"REVERB DECAY", "DECAY"}, {"REVERB SIZE", "SIZE"},
    {"REVERB TONE", "TONE"}, {"REVERB RATE", "RATE"}, {"WOBBLE", "WOBBLE"}, {"AUTOPLAY", "AUTOPL"}, {"DROPOUT", "DROP"}, {"REVERSE", "REVRSE"}, {"PRESSURE", "PRESS"}, {"INSERT A", "INS A"}, {"INSERT B", "INS B"}, {"INSERT MIX", "MIX"}, {"DENSITY", "DENSE"},
};
const char *short_name(const char *name) {
    for (const ShortName &n : kShortNames)
        if (strcmp(n.name, name) == 0) return n.label;
    return name;
}

constexpr int kModPageMax = int(kModParamCount) + int(kTrackParamCount) + 4;

}  // namespace

class Ceremony : public enaga::App {
public:
    bool init() override {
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

    void stop() override {
        if (bench_step_ != BenchStep::off) bench_restore();   // the user's project is what gets saved
        take_.close_now();   // a take still running is closed whole
        if (sample_.data) save_project(autosave_path());
        settings_.save();
    }

    // ---------------------------------------------------------------- main loop

    void update(uint32_t ms) override {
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
        service_drift();
        for (int t = 0; t < kTracks; t++) regenerate_grid(t);
        if (ms - last_leds_ >= 33) { last_leds_ = ms; update_leds(); }
        const int bpm = engine_.global[kBpm];
        if (bpm != tempo_set_) { tempo_set_ = bpm; enaga::clock::set_tempo(float(bpm)); }
        enaga::system::set_busy(enaga::clock::running() || take_.state() != Take::kIdle);
        int32_t take_result;
        if (take_.poll(take_result)) take_finished(take_result);
        service_bench();
        service_preview(ms);
    }

    void audio(const float *in, float *out, uint32_t frames) override {
        // BENCH: the last block's load (Enaga's figure for it, per mille), while armed; then says it let go.
        const int arm = bench_arm_;
        if (arm == 1) bench_meter_->add(enaga::audio_load());
        else if (arm == 2) bench_arm_ = 3;
        engine_.render(in, out, frames);
        take_.process(out, frames, engine_.block_ticks, engine_.block_tick_count, engine_.block_running);
        mix_preview(out, frames);   // after the take: a recording keeps the tracks as they were, unducked
    }

    // The preview added over the tracks, ducked while it sounds, at the master level.
    void mix_preview(float *out, uint32_t frames) {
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

    // ---------------------------------------------------------------- input

    void on_key(int key, bool down) override {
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
            if (!sample_.data) { notice_.show("NO SAMPLE LOADED"); return; }
            if (func_) {
                drop_seeps();
                drift_.release();   // all of it new: nothing of anyone's to keep
                for (int t = 0; t < kTracks; t++) randomize(t);
                notice_.show("ALL TRACKS RANDOMIZED");
            } else { touch(track_); randomize(track_); notice_.show("TRACK RANDOMIZED"); }
            refresh_page();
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

    void on_encoder(int encoder, int delta) override {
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
    static int coarse_step(const enaga::ui::Param &p) {
        const int step = p.step > 0 ? p.step : 1, steps = (p.max - p.min) / step;
        int coarse = 1;
        for (int nice = 1; nice * 20 <= steps; nice *= 10)
            for (int m = 1; m <= 5; m += m == 1 ? 1 : 3) if (nice * m * 20 <= steps) coarse = nice * m;   // 1, 2, 5
        return coarse * step;
    }

    void select_mod(int m) {
        mod_ = m % kMods;
        build_mod_page();
    }

    // The lower row picks the track (F1: mutes it; on the mixer a pad mutes, F1 + pad solos); the upper row opens
    // the track's screens.
    void on_pad_press(int pad, int) override {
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
    }

    void on_pad_release(int pad) override {
        const int effect = screen_of_pad(pad);
        if (effect >= 0) perform_release(effect);   // whatever page is open: an effect never outlives its press
    }

    void on_pad_pressure(int pad, int pressure) override {
        const int effect = screen_of_pad(pad);
        if (effect >= 0 && ((engine_.perform_held >> effect) & 1u)) engine_.perform_pressure[effect] = uint8_t(pressure);
    }

    // ---------------------------------------------------------------- the performance page
    //
    // The upper pads, left to right, hold PerformEffect's effects; the lower choose the tracks that feed them (none:
    // all). Knob A is where the effect last pressed starts, B how far pressure pushes it. Of the effects that read the
    // ring, the last pressed is heard; let go, the one held before it comes back.

    bool performing() const { return page_ == kPerform || page_ == kVisual; }

    static bool perform_reads(int e) { return e == kPfSkip || e == kPfReverse || e == kPfSeek || e == kPfPhase; }

    void perform_press(int e) {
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

    void perform_release(int e) {
        if (!((engine_.perform_held >> e) & 1u)) return;
        engine_.perform_held = engine_.perform_held & ~(1u << e);
        perform_pick_reader();
    }

    void perform_release_all() {
        engine_.perform_held = 0;
        engine_.perform_reader = -1;
    }

    void perform_pick_reader() {
        int reader = -1;
        for (int e = 0; e < kPerformEffects; e++)
            if (((engine_.perform_held >> e) & 1u) && perform_reads(e) && (reader < 0 || perform_order_[e] > perform_order_[reader]))
                reader = e;
        engine_.perform_reader = reader;
    }

    // ---------------------------------------------------------------- drawing

    void draw(enaga::Canvas &canvas) override {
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

private:
    using ParamPage = enaga::ui::ParamPage;
    using Page = Screen;

    // ---------------------------------------------------------------- pages

    static bool track_screen(Page p) { return p < kTrackScreens; }

    ParamPage *current_page() {
        switch (page_) {
        case kMod: return &mod_page_;
        case kMixer: return &mixer_page_;
        case kOverview: case kProject: case kSample: case kFx: case kSlice: case kPerform: case kSceneList: case kVisual:
            return &global_page_;
        case kMenu: case kBrowser: case kBench: return nullptr;
        default: return &knobs_;
        }
    }

    void open_page(Page page) {
        if (page != page_) for (uint32_t &t : turned_ms_) t = 0;
        if (performing() && page != kPerform && page != kVisual) perform_release_all();   // its pads mean something else now
        if (page == kVisual && page_ != kVisual) open_visual();
        if (page_ == kVisual && page != kVisual) enaga::system::frame_rate(20);
        page_ = page;
        if (track_screen(page) && page != kMod && page != kSlice) {
            static const int kInsertKnobs[4] = {kInsert, kInsertA, kInsertB, kInsertMix};
            knob_count_ = page == kColour ? 8 : 4;
            for (int k = 0; k < knob_count_; k++) {
                const int p = k < 4 ? kTrackKnobs[page][k] : kInsertKnobs[k - 4];
                knob_map_[k] = p;
                knob_params_[k] = p < 0 ? kBlank : kTrackParams[p];
            }
            name_insert_knobs();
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

    // COLOUR's second set: what its knobs are depends on the type in the slot.
    void name_insert_knobs() {
        if (page_ != kColour) return;
        const int type = engine_.track[track_].values[kInsert];
        knob_params_[5] = insert_param(type, kInsertA);
        knob_params_[6] = insert_param(type, kInsertB);
        knob_params_[7] = type == kInsertOff ? kBlank : kTrackParams[kInsertMix];
    }

    // A track parameter's name as a modulator's destination: the insert's knobs go by what they are in the slot's type.
    const char *target_name(int p) const {
        const int type = engine_.track[track_].values[kInsert];
        return (p == kInsertA || p == kInsertB) && type != kInsertOff ? insert_param(type, p).name : kTrackParams[p].name;
    }

    // Reloads the current page's values from the engine (after a track switch, a scene, a randomize). The pages
    // keep pointing at the same value arrays, so they keep their group.
    void refresh_page() {
        if (current_page() == &knobs_) {
            name_insert_knobs();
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

    void page_changed(int p) {
        if (current_page() == &knobs_) {
            touch(track_);
            if (knob_map_[p] >= 0) engine_.track[track_].values[knob_map_[p]] = int16_t(knob_vals_[p]);
            if (knob_map_[p] == kInsert) name_insert_knobs();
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
    void build_mod_page() {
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

    void mod_changed(int i) {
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

    // ---------------------------------------------------------------- rolling a screen
    //
    // F1 + CLR: the four knobs on screen (the group shown) to random values over their whole range. Spared, so a
    // roll can't silence or blast anything: LEVEL, MASTER, the returns, BPM; the project's settings; on a modulator
    // its TYPE and SYNC (they decide what the page shows); CREEP, and a modulator's depth on it (the big roll's only). A depth on a modulator's destinations is 0 half the time, or every roll
    // routes it onto all four. CLR puts back what the last roll changed (one level); turning a knob since doesn't
    // stop it, but that knob's turn is undone too if the roll had moved it.

    enum class RollKind : uint8_t { global, value, mod, route };
    struct RollEntry { RollKind kind; int8_t track, mod; int16_t index, old, old_depth; };
    static constexpr int kRollMax = 4;

    void roll_page() {
        ParamPage *page = current_page();
        if (!page) return;
        if (page == &knobs_ || page == &mod_page_) touch(track_);
        roll_count_ = 0;
        roll_all_tracks_ = 0;
        stored_scene_ = -1;
        const int first = page->group() * 4, count = page_param_count(*page);
        for (int i = first; i < first + 4 && i < count; i++) {
            const enaga::ui::Param &p = page_param(*page, i);
            RollEntry e{};
            e.track = int8_t(track_);
            e.mod = int8_t(mod_);
            if (!roll_target(i, e) || p.max <= p.min) continue;
            const int step = p.step > 0 ? p.step : 1, steps = (p.max - p.min) / step;
            int v = p.min + int(random_.next() % uint32_t(steps + 1)) * step;
            if (e.kind == RollKind::route && (random_.next() & 1)) v = 0;
            roll_[roll_count_++] = e;
            if (page->set_value(i, v)) page_changed(i);
        }
        refresh_page();
        notice_.show(roll_count_ ? "RANDOMIZED  CLR: UNDO" : "NOTHING TO RANDOMIZE");
    }

    // What knob i of the page shown drives, with its value now, in `e`; false if it isn't rolled.
    bool roll_target(int i, RollEntry &e) {
        const TrackShared &sh = engine_.track[track_];
        ParamPage *page = current_page();
        int g = -1;
        if (page == &knobs_) {
            const int p = knob_map_[i];
            if (p < 0 || p == kLevel) return false;
            e.kind = RollKind::value; e.index = int16_t(p); e.old = sh.values[p];
            return true;
        }
        if (page == &global_page_) g = global_map_[i];
        else if (page == &mixer_page_) {
            if (i < kTracks || i >= 2 * kTracks) return false;   // the levels, MASTER and the returns
            e.kind = RollKind::value; e.track = int8_t(i - kTracks); e.index = kPan;
            e.old = engine_.track[i - kTracks].values[kPan];
            return true;
        } else if (page == &mod_page_) {
            const int index = mod_map_[i];
            if (index < 0 || index == kModType || index == kModSync) return false;
            if (index == 100 + kCreep) return false;   // CREEP is the big roll's only
            if (index >= 100) {
                e.kind = RollKind::route; e.index = int16_t(index - 100);
                e.old = sh.route[index - 100]; e.old_depth = sh.depth[index - 100];
            } else {
                e.kind = RollKind::mod; e.index = int16_t(index); e.old = sh.mods[mod_][index];
            }
            return true;
        }
        if (g >= kTrackSlot) return false;          // CREEP, on SLICE: the big roll's only
        if (g < 0 || g == kBpm || g == kMaster || g == kTune || g == kDelayReturn || g == kReverbReturn) return false;
        if (g == kGlitch || g == kFlash || g == kAutoplay || g == kSceneQuantize) return false;
        if (g == kSceneDrift || g == kSceneStray) return false;
        e.kind = RollKind::global; e.index = int16_t(g); e.old = engine_.global[g];
        return true;
    }

    void undo_roll() {
        if (stored_scene_ >= 0) { undo_store(); return; }
        if (roll_all_tracks_) { undo_roll_all(); return; }
        for (int k = 0; k < roll_count_; k++) if (roll_[k].kind != RollKind::global) touch(roll_[k].track);
        if (!roll_count_) { notice_.show("NOTHING TO UNDO"); return; }
        for (int k = roll_count_ - 1; k >= 0; k--) {
            const RollEntry &e = roll_[k];
            TrackShared &sh = engine_.track[e.track];
            switch (e.kind) {
            case RollKind::global: engine_.global[e.index] = e.old; break;
            case RollKind::value: sh.values[e.index] = e.old; break;
            case RollKind::mod: sh.mods[e.mod][e.index] = e.old; break;
            case RollKind::route: sh.route[e.index] = int8_t(e.old); sh.depth[e.index] = int8_t(e.old_depth); break;
            }
        }
        roll_count_ = 0;
        refresh_page();
        notice_.show("UNDONE");
    }

    // F1 + CLR on OVERVIEW: all of every track (dice.hpp) but its LEVEL, mute and solo, all at once as a scene comes in.
    // What was is kept whole, for CLR.
    void roll_all() {
        if (!sample_.data) { notice_.show("NO SAMPLE LOADED"); return; }
        if (pending_project_) return;        // a project is coming in, about to replace it all
        drop_cue();
        drop_seeps();
        drift_.release();
        roll_count_ = 0;
        stored_scene_ = -1;
        before_roll_.capture(engine_);
        roll_all_tracks_ = (1u << kTracks) - 1;
        Snapshot &next = project_->current;  // (no room for one on the stack)
        next = before_roll_;
        uint32_t sequences = 0;   // every track's MODE first, so a modulator can be rolled to follow another's triggers
        for (int t = 0; t < kTracks; t++) {
            TrackSnapshot &s = next.tracks[t];
            const Roll r = roll();
            s.values[kMode] = r.mode;
            s.values[kDivision] = r.division;
            s.segment_start = r.start;
            s.segment_end = r.end;
            if (r.mode && !s.mute) sequences |= 1u << t;   // a muted one fires nothing
        }
        for (int t = 0; t < kTracks; t++) roll_track(next.tracks[t], t, random_, roll_grid_, sequences);
        apply_snapshot(next);
        refresh_page();
        notice_.show("ALL ROLLED  CLR: UNDO");
    }

    // Back to what was, but for the tracks that have drifted elsewhere since, and the levels, mutes and solos: the roll
    // left those alone, so any change to them is the player's.
    void undo_roll_all() {
        if (pending_project_) return;
        drop_cue();
        drop_seeps();
        if (!roll_all_tracks_) { notice_.show("NOTHING TO UNDO"); return; }   // (a scene, or the last track, came in just now)
        drift_.release();
        Snapshot &next = project_->current;
        next.capture(engine_);
        for (int t = 0; t < kTracks; t++) {
            if (!(roll_all_tracks_ >> t & 1)) continue;
            const TrackSnapshot now = next.tracks[t];
            next.tracks[t] = before_roll_.tracks[t];
            next.tracks[t].values[kLevel] = now.values[kLevel];
            next.tracks[t].mute = now.mute;
            next.tracks[t].solo = now.solo;
        }
        roll_all_tracks_ = 0;
        apply_snapshot(next);
        refresh_page();
        notice_.show("UNDONE");
    }

    // ---------------------------------------------------------------- tracks

    void select_track(int t) {
        track_ = t;
        refresh_page();
    }

    // A new segment, mode and division for a track (ceremony's randomize_segment).
    struct Roll { uint32_t start, end; int16_t mode, division; };
    Roll roll() {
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

    void randomize(int t) {
        if (!sample_.data) return;
        const Roll r = roll();
        TrackShared &sh = engine_.track[t];
        sh.values[kMode] = r.mode;
        sh.values[kDivision] = r.division;
        set_segment(t, r.start, r.end);
    }

    void set_segment(int t, uint32_t start, uint32_t end) {
        TrackShared &sh = engine_.track[t];
        sh.segment_start = start;
        sh.segment_end = end;
        sh.segment_serial = sh.segment_serial + 1;
    }

    // Regenerates a track's grid when its SCALE changed, into the spare grid once the engine has let go of it.
    void regenerate_grid(int t) {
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

    // ---------------------------------------------------------------- takes

    // F1 + F4: arm a take (it starts at the next bar; from the top if stopped), cancel one armed, or end one
    // recording at the end of its bar.
    void take_key() {
        switch (take_.state()) {
        case Take::kIdle: {
            char path[40];
            if (!free_take_path(path)) { notice_.show("NO FREE TAKE NAME"); return; }
            const int32_t r = take_.arm(path);
            if (r != ENAGA_FILE_OK) { notice_.show(r == ENAGA_FILE_BUSY ? "NO MEMORY FOR TAKES" : enaga::files::error_name(r)); return; }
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
    bool free_take_path(char *out) {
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

    void take_finished(int32_t result) {
        const char *slash = strrchr(take_.path(), '/');
        Line text;
        if (result != ENAGA_FILE_OK) text.add("REC: ").add(enaga::files::error_name(result));
        else if (take_.frames_lost()) text.add("SAVED, LOST ").number(int(take_.frames_lost()));
        else text.add("SAVED ").add(slash ? slash + 1 : take_.path());
        text.copy_to(take_notice_, sizeof take_notice_);
        notice_.show(take_notice_);
    }

    // ---------------------------------------------------------------- scenes

    void apply_snapshot(const Snapshot &s) { apply_snapshot(s, sample_.data ? sample_.frames : 0); }
    // `frames`: the sample it is for (its segments are kept inside it; 0: none loaded).
    void apply_snapshot(const Snapshot &s, uint32_t frames) {
        for (int t = 0; t < kTracks; t++) {
            TrackSnapshot ts = s.tracks[t];
            ts.clamp(frames);
            engine_.load_track(t, ts);
            set_segment(t, ts.segment_start, ts.segment_end);
            engine_.track[t].reset_serial = engine_.track[t].reset_serial + 1;
        }
    }

    // F1 + STEP. What the cell held is kept, for CLR: the last thing undone, a store or a roll (one level).
    void store_scene(int n) {
        if (n == cue_scene_) drop_cue();   // what waits is no longer what is stored
        drop_seeps();
        drift_.settle(n);                  // kept, so tracks held by hand may move on
        before_store_ = scenes_[n];
        stored_scene_ = n;
        active_before_store_ = active_scene_;
        roll_count_ = 0;
        roll_all_tracks_ = 0;
        scenes_[n].capture(engine_);
        active_scene_ = n;
        notice_.show(Line("STORED ").number(n + 1).add("  CLR: UNDO"));
    }

    void undo_store() {
        const int n = stored_scene_;
        stored_scene_ = -1;
        if (n == cue_scene_) drop_cue();   // it would bring in what is being taken back
        scenes_[n] = before_store_;
        if (active_scene_ == n) active_scene_ = active_before_store_;
        notice_.show(Line("SCENE ").number(n + 1).add(before_store_.used ? " PUT BACK" : " EMPTY AGAIN"));
    }

    void recall_scene(int n) {
        if (!scenes_[n].used) {
            notice_.show(Line("SCENE ").number(n + 1).add(" IS EMPTY"));
            return;
        }
        drop_seeps();
        const bool again = n == cue_scene_, called_off = drop_cue();
        if (again) {   // the one waiting: called off (or it has just come in)
            if (called_off) notice_.show(Line("SCENE ").number(n + 1).add(" CANCELLED"));
            return;
        }
        const int quantize = engine_.global[kSceneQuantize];
        if (quantize && enaga::clock::running()) { cue_scene(n, quantize); return; }
        apply_snapshot(scenes_[n]);
        scene_recalled(n);
    }

    void scene_recalled(int n) {
        active_scene_ = n;
        roll_all_tracks_ = 0;                // CLR would take the scene away again
        drift_.settle(n);
        scene_ms_ = now_ ? now_ : 1;
        refresh_page();
        notice_.show(Line("SCENE ").number(n + 1));
    }

    // A recall that waits (the project's SCENES setting): its tracks copied and clamped here, the noise grids its
    // SCALEs need made, then handed to the engine, which changes over on the tick (Engine::cue).
    void cue_scene(int n, int quantize) {
        for (int t = 0; t < kTracks; t++) {
            cue_tracks_[t] = scenes_[n].tracks[t];
            cue_tracks_[t].clamp(sample_.data ? sample_.frames : 0);
            cue_grids_[t] = nullptr;
        }
        cue_scene_ = n;
        cue_quantize_ = quantize;
        cue_armed_ = false;
        notice_.show(Line("SCENE ").number(n + 1).add(" AT NEXT ").add(kQuantizeNames[quantize]));
        service_cue();
    }

    void service_cue() {
        if (cue_scene_ < 0) return;
        if (cue_armed_) {
            if (engine_.cues_taken() != cue_taken_) cue_taken();
            return;
        }
        for (int t = 0; t < kTracks; t++) {
            const int scale = cue_tracks_[t].values[kScale];
            if (scale == grid_scale_[t] || cue_grids_[t]) continue;
            const TrackShared &sh = engine_.track[t];
            if (sh.grid_seen != sh.grid_serial) return;   // the spare is still being let go of: the next update
            PerlinGrid *spare = sh.grid == grids_[t][0] ? grids_[t][1] : grids_[t][0];
            spare->generate(track_noise_seed(t), float(scale) * 0.01f);
            cue_grids_[t] = spare;
        }
        cue_taken_ = engine_.cues_taken();
        cue_armed_ = true;
        engine_.cue(cue_tracks_, cue_grids_, uint32_t(kQuantizeTicks[cue_quantize_]));
    }

    // The engine has changed over to the waiting scene: the rest of the recall.
    void cue_taken() {
        for (int t = 0; t < kTracks; t++)
            if (cue_grids_[t]) grid_scale_[t] = cue_tracks_[t].values[kScale];
        const int n = cue_scene_;
        cue_scene_ = -1;
        scene_recalled(n);
    }

    // Nothing waits any more: called off (true), or, if its tick came just before, finished.
    bool drop_cue() {
        if (cue_scene_ < 0) return false;
        engine_.uncue();
        if (cue_armed_ && engine_.cues_taken() != cue_taken_) { cue_taken(); return false; }
        cue_scene_ = -1;
        return true;
    }

    // ---------------------------------------------------------------- drift (drift.hpp)
    //
    // A track on its way to another cell: what it will be is made here (the scene's track, or itself with the dice
    // rolled), its noise grid too if the SCALE differs, then the engine changes it over when its loop comes round.

    struct Seep {
        bool armed = false;                  // handed to the engine
        uint32_t taken = 0;                  // Engine::seeps_taken() when it was
        int scale = 0;
        TrackSnapshot track;
        PerlinGrid *grid = nullptr;
    };

    void service_drift() {
        for (int t = 0; t < kTracks; t++) {
            if (drift_.going(t) < 0) continue;
            Seep &p = seeps_[t];
            if (!p.armed) arm_seep(t);
            else if (engine_.seeps_taken(t) != p.taken) seep_taken(t);
        }
        // Only tracks that are heard move: one muted is as it was when it comes back.
        bool any_solo = false;
        uint32_t can = 0;
        for (int t = 0; t < kTracks; t++) any_solo = any_solo || engine_.track[t].solo;
        for (int t = 0; t < kTracks; t++)
            if (any_solo ? engine_.track[t].solo : !engine_.track[t].mute) can |= 1u << t;
            else if (drift_.going(t) >= 0) drop_seep(t);
        const int drift = engine_.global[kSceneDrift];
        if (!drift) drop_seeps();
        if (!sample_.data || !enaga::clock::running() || cue_scene_ >= 0 || pending_project_ || bench_step_ != BenchStep::off) can = 0;
        int t;
        if (!drift_.step(now_, drift, engine_.global[kSceneStray], can, t)) return;

        Seep &p = seeps_[t];
        const int to = drift_.going(t);
        if (scenes_[to].used) {
            p.track = scenes_[to].tracks[t];
        } else {                             // an empty cell: OK pressed on the track
            Snapshot &now = project_->current;   // (its own place for a whole one: no room on the stack)
            now.capture(engine_);
            p.track = now.tracks[t];
            const Roll r = roll();
            p.track.values[kMode] = r.mode;
            p.track.values[kDivision] = r.division;
            p.track.segment_start = r.start;
            p.track.segment_end = r.end;
        }
        p.track.clamp(sample_.frames);
        p.armed = false;
        arm_seep(t);
    }

    void arm_seep(int t) {
        Seep &p = seeps_[t];
        const TrackShared &sh = engine_.track[t];
        p.grid = nullptr;
        p.scale = p.track.values[kScale];
        if (p.scale != grid_scale_[t]) {
            if (sh.grid_seen != sh.grid_serial) return;   // the spare is still being let go of: the next update
            p.grid = sh.grid == grids_[t][0] ? grids_[t][1] : grids_[t][0];
            p.grid->generate(track_noise_seed(t), float(p.scale) * 0.01f);
        }
        p.taken = engine_.seeps_taken(t);
        p.armed = true;
        engine_.seep(t, &p.track, p.grid);
    }

    // Track t has crossed.
    void seep_taken(int t) {
        if (seeps_[t].grid) grid_scale_[t] = seeps_[t].scale;
        drift_.arrived(t);
        const int cell = drift_.together();
        active_scene_ = cell >= 0 && scenes_[cell].used ? cell : -1;
        for (int k = 0; k < roll_count_; k++)   // CLR would put the old track's values on the new one
            if (roll_[k].kind != RollKind::global && roll_[k].track == t) { roll_count_ = 0; break; }
        roll_all_tracks_ &= ~(1u << t);
        if (t == track_ || page_ == kMixer) refresh_page();
    }

    // Track t stays where it is (or, if its loop has just come round, has crossed).
    void drop_seep(int t) {
        if (drift_.going(t) < 0) return;
        engine_.unseep(t);
        if (seeps_[t].armed && engine_.seeps_taken(t) != seeps_[t].taken) seep_taken(t);
        drift_.stay(t);
    }
    void drop_seeps() { for (int t = 0; t < kTracks; t++) drop_seep(t); }

    // Track t was worked on by hand: it stays put for a while.
    void touch(int t) {
        drop_seep(t);
        drift_.touch(t, now_);
    }

    // ---------------------------------------------------------------- bench (bench.hpp)
    //
    // A step per update(), never a wait. start: the user's project kept in RAM, the transport stopped, the bench's
    // sample made and handed to the engine. Then for each case: its project applied, PLAY, one bar not measured,
    // kBenchBars measured (every block into bench_meter_), the audio side let go, STOP. Last: BENCH.TXT written, the
    // user's sample and project put back (transport stopped), the bench's sample freed once the engine let go.

    enum class BenchStep : uint8_t { off, apply, settle, measure, closing };
    static constexpr uint32_t kBenchBarTicks = 4 * 96;

    void bench_start() {
        open_page(kBench);
        bench_note_ = nullptr;
        if (take_.state() != Take::kIdle) { bench_note_ = "A TAKE IS RECORDING"; return; }
        if (loader_.busy() || pending_project_) { bench_note_ = "A SAMPLE IS LOADING"; return; }
        if (enaga::clock::source() != ENAGA_CLOCK_INTERNAL) { bench_note_ = "EXTERNAL CLOCK: CAN'T"; return; }
        if (!bench_meter_) bench_meter_ = new (std::nothrow) BenchMeter;
        if (!bench_saved_) bench_saved_ = new (std::nothrow) Project;
        if (!bench_project_) bench_project_ = new (std::nothrow) Project;
        if (!bench_data_ && engine_.sample_released()) {   // (not while a freed one is still being let go of)
            bench_data_ = new (std::nothrow) int16_t[2 * kBenchFrames];
            if (bench_data_) bench_fill(bench_data_, kBenchFrames);
        }
        if (!bench_meter_ || !bench_saved_ || !bench_project_ || !bench_data_) { bench_note_ = "NOT ENOUGH MEMORY"; return; }
        drop_cue();
        drop_seeps();
        if (enaga::clock::running()) enaga::clock::stop();
        for (int g = 0; g < kGlobalParamCount; g++) bench_saved_->global[g] = engine_.global[g];
        bench_saved_->current.capture(engine_);
        bench_feed_ = engine_.perform_feed;
        for (BenchResult &r : bench_results_) r = BenchResult{};
        bench_sample_.data = bench_data_;
        bench_sample_.frames = kBenchFrames;
        bench_sample_.channels = 2;
        bench_sample_.rate = 48000;
        engine_.set_sample(&bench_sample_);
        bench_case_ = 0;
        bench_step_ = BenchStep::apply;
    }

    void service_bench() {
        if (bench_free_ && engine_.sample_released()) { delete[] bench_data_; bench_data_ = nullptr; bench_free_ = false; }
        switch (bench_step_) {
        case BenchStep::off: return;
        case BenchStep::apply: {
            bench_project(bench_case_, *bench_project_, kBenchFrames);
            for (int g = 0; g < kGlobalParamCount; g++) engine_.global[g] = bench_project_->global[g];
            apply_snapshot(bench_project_->current, kBenchFrames);
            tempo_set_ = kBenchTempo;
            enaga::clock::set_tempo(float(kBenchTempo));
            perform_release_all();
            if (bench_case_ == kBenchMax) {
                for (int e = 0; e < kPerformEffects; e++) engine_.perform_pressure[e] = 127;
                engine_.perform_feed = 0;     // every track
                engine_.perform_reader = (kBenchHeld >> kBenchReader) & 1u ? kBenchReader : -1;
                engine_.perform_held = kBenchHeld;
            }
            enaga::clock::locate(0);
            enaga::clock::start();
            bench_step_ = BenchStep::settle;
            return;
        }
        case BenchStep::settle:
            if (enaga::clock::position() < kBenchBarTicks) return;
            bench_meter_->reset();
            bench_arm_ = 1;
            bench_step_ = BenchStep::measure;
            return;
        case BenchStep::measure:
            if (enaga::clock::position() < uint32_t(1 + kBenchBars) * kBenchBarTicks) return;
            bench_arm_ = 2;
            bench_step_ = BenchStep::closing;
            return;
        case BenchStep::closing:
            if (bench_arm_ != 3) return;
            bench_results_[bench_case_] = BenchResult::from(*bench_meter_);
            bench_arm_ = 0;
            enaga::clock::stop();
            if (++bench_case_ < kBenchCases) { bench_step_ = BenchStep::apply; return; }
            bench_finish();
            return;
        }
    }

    // CLR while it runs: the cases done are written, the rest SKIPPED.
    void bench_stop() {
        bench_arm_ = 0;
        if (enaga::clock::running()) enaga::clock::stop();
        bench_finish();
    }

    void bench_finish() {
        char path[ENAGA_FILE_PATH_MAX + 1];
        copy_text(path, enaga::files::data_folder(), sizeof path);
        copy_text(path + strlen(path), "/BENCH.TXT", sizeof path - strlen(path));
        static char text[600];
        const int n = bench_report(text, int(sizeof text), bench_results_, kBenchBars, kBenchTempo);
        bench_note_ = enaga::files::save(path, text, uint32_t(n)) == ENAGA_FILE_OK ? "WRITTEN TO BENCH.TXT"
                                                                                  : "NOT WRITTEN: NO CARD?";
        enaga::log(text);
        bench_restore();
    }

    // The user's sample and project back, as they were (the transport stopped).
    void bench_restore() {
        bench_arm_ = 0;
        bench_step_ = BenchStep::off;
        perform_release_all();
        engine_.perform_feed = bench_feed_;
        engine_.set_sample(sample_.data ? &sample_ : nullptr);
        bench_free_ = true;   // the bench's sample, once the engine has let go of it
        for (int g = 0; g < kGlobalParamCount; g++) engine_.global[g] = bench_saved_->global[g];
        apply_snapshot(bench_saved_->current);
    }

    void draw_bench(enaga::Canvas &canvas) {
        draw_header(canvas, false);
        const int top = kStageTop + 2;
        gfx::tiny(canvas, 0, top, "CASE", 5);
        gfx::tiny(canvas, 40, top, "PEAK", 5);
        gfx::tiny(canvas, 68, top, "MEAN", 5);
        gfx::tiny(canvas, 96, top, "P99", 5);
        const bool running = bench_step_ != BenchStep::off;
        const uint32_t pos = running ? enaga::clock::position() : 0;
        for (int c = 0; c < kBenchCases; c++) {
            const int y = top + 10 + c * 12;
            const BenchResult &r = bench_results_[c];
            const bool now = running && c == bench_case_;
            canvas.text(0, y, kBenchCaseNames[c], now || r.done ? 15 : 6);
            if (r.done) {
                const uint32_t v[3] = {r.peak, r.mean, r.p99};
                for (int k = 0; k < 3; k++)
                    canvas.text(40 + 28 * k, y, Line().fixed(int(v[k]), 1), k == 0 ? 15 : 11);
            } else if (now) {   // the bars so far: the first, not measured, dim
                const int total = (1 + kBenchBars) * int(kBenchBarTicks);
                const int done = int(pos) < total ? int(pos) : total;
                gfx::dots(canvas, 40, y + 3, 84, 2, 3);
                for (int x = 0; x < done * 84 / total; x += 2)
                    gfx::vline(canvas, 40 + x, y + 1, 5, x < 84 / (1 + kBenchBars) ? 7 : 13);
            } else {
                gfx::tiny(canvas, 40, y + 1, running ? "WAITING" : "-", 4);
            }
        }
        if (bench_note_) gfx::tiny(canvas, 0, top + 12 + kBenchCases * 12, bench_note_, 10);
        enaga::ui::hint_line(canvas, running ? "CLR: STOP" : "ANY KEY: BACK");
    }

    // ---------------------------------------------------------------- files

    const char *autosave_path() {
        // The data folder is longer than a Line holds: build the path in place.
        copy_text(autosave_, enaga::files::data_folder(), sizeof autosave_);
        copy_text(autosave_ + strlen(autosave_), "/AUTOSAVE.CMY", sizeof autosave_ - strlen(autosave_));
        return autosave_;
    }

    void open_file_menu() {
        page_ = kMenu;
        list_.set_title("");
        list_.set_items(kFileMenuItems, 5);
        list_.select(0);
    }

    void menu_chosen() {
        switch (list_.cursor()) {
        case 0: open_sample_browser(); break;
        case 1:
            browse_project_ = true;
            browser_.open(enaga::files::data_folder(), ".CMY");
            page_ = kBrowser;
            break;
        case 2:
            open_page(kProject);
            if (project_name_[0]) save_as(project_name_);
            else text_.open("PROJECT NAME", "PROJECT1", 8);
            break;
        case 3:
            open_page(kProject);
            text_.open("PROJECT NAME", project_name_[0] ? project_name_ : "PROJECT1", 8);
            break;
        case 4: bench_start(); break;
        }
    }

    // Main context: follows the browser's cursor. A .WAV rested on for kPreviewDelayMs plays once from the top;
    // moving off it, or leaving the browser, stops it.
    void service_preview(uint32_t ms) {
        char want[enaga::ui::FileBrowser::path_bytes] = "";
        if (page_ == kBrowser && !browse_project_ && preview_ring_ && !browser_.loading() && browser_.count() > 0
            && !browser_.is_folder(browser_.cursor())) {
            const char *folder = browser_.folder(), *name = browser_.name(browser_.cursor());
            const size_t n = strlen(folder), slash = n && folder[n - 1] == '/' ? 0 : 1;
            if (n + slash + strlen(name) < sizeof want) {
                copy_text(want, folder, sizeof want);
                if (slash) want[n] = '/';
                copy_text(want + n + slash, name, sizeof want - n - slash);
            }
        }
        if (strcmp(want, preview_path_) != 0) {
            preview_.close();
            preview_opened_ = false;
            copy_text(preview_path_, want, sizeof preview_path_);
            preview_since_ = ms;
        }
        if (preview_path_[0] && !preview_opened_ && ms - preview_since_ >= kPreviewDelayMs) {
            // Once a landing, even if it fails (not a WAV it can play); busy (the last one still letting go): again.
            preview_opened_ = preview_.open(preview_path_, preview_ring_, kPreviewRing) != ENAGA_FILE_BUSY;
        }
        const int32_t state = preview_opened_ ? preview_.state() : 0;
        preview_on_ = state == enaga::wav::StreamPlayer::opening || state == enaga::wav::StreamPlayer::filling
                      || state == enaga::wav::StreamPlayer::playing;
    }

    void open_sample_browser() {
        browse_project_ = false;
        browser_.open("/SAMPLES", ".WAV");
        page_ = kBrowser;
    }

    // A sample or a project replaces what is playing: with a sample loaded, asked first.
    void file_chosen() {
        copy_text(pending_path_, browser_.path(), sizeof pending_path_);
        asking_ = browse_project_ ? Ask::load_project : Ask::load_sample;
        if (sample_.data) {
            dialog_.open(browse_project_ ? "LOAD THIS PROJECT?\nUNSAVED CHANGES\nWILL BE LOST"
                                         : "LOAD THIS SAMPLE?\nUNSAVED CHANGES\nWILL BE LOST", "LOAD", "KEEP");
        } else if (browse_project_) {
            open_page(kProject);
            load_project(pending_path_, true);
        } else {
            load_sample(pending_path_);
            open_page(kSample);
        }
    }

    void load_sample(const char *path) {
        pending_project_ = false;
        if (!loader_.start(path)) { notice_.show(loader_.error_text()); return; }
        copy_text(loading_path_, path, sizeof loading_path_);   // the project's own once it has loaded
        notice_.show("LOADING...", 60000);
    }

    // Reads a project into incoming_; its sample loads in the background, and only once it has do the project's
    // state, sample path and name replace what is playing (sample_loaded). Until then the old project stays whole,
    // so a save meanwhile saves it as it is.
    bool load_project(const char *path, bool report) {
        int32_t n = enaga::files::read_all(path, io_, Project::kMaxBytes);
        if (n <= 0 || !incoming_->read(io_, uint32_t(n))) {
            if (report) notice_.show("NOT A PROJECT");
            return false;
        }
        if (!loader_.start(incoming_->sample_path)) {
            if (report) notice_.show("SAMPLE MISSING");
            return false;
        }
        copy_text(loading_path_, incoming_->sample_path, sizeof loading_path_);
        // The project's own name, unless it is the autosave (which keeps the name it was saved under).
        const char *slash = strrchr(path, '/');
        const char *base = slash ? slash + 1 : path;
        if (strcmp(base, "AUTOSAVE.CMY") != 0) {
            copy_text(incoming_name_, base, sizeof incoming_name_);
            if (char *dot = strchr(incoming_name_, '.')) *dot = 0;
        } else {
            copy_text(incoming_name_, settings_.text("NAME"), sizeof incoming_name_);
        }
        pending_project_ = true;
        notice_.show("LOADING...", 60000);
        return true;
    }

    // A length as m:ss ("7:16"), rounded down to the second.
    static Line mm_ss(uint32_t frames, uint32_t rate) {
        const uint32_t s = rate ? frames / rate : 0;
        return Line().number(int(s / 60u)).add(':').number(int(s % 60u), 2, '0');
    }

    // The loader found no room for the new sample beside the one playing: that one goes (silence until the new one
    // is in), and once the engine has let go of it and it is freed, the loader tries again.
    void make_room() {
        if (old_sample_) return;   // one let go of before is still waiting to be freed (update frees it)
        if (sample_.data) {
            enaga::log("NO ROOM: SAMPLE FREED");
            old_sample_ = sample_.data;
            sample_ = Sample{};
            engine_.set_sample(nullptr);
            waveform_serial_++;
            return;
        }
        loader_.retry();           // nothing more to free: it fits now or fails (update shows NOT ENOUGH MEMORY)
    }

    void sample_loaded() {
        drop_cue();                           // a scene of the old sample's
        drop_seeps();
        roll_all_tracks_ = 0;
        roll_count_ = 0;                      // a page's roll undone now would put the old values on the new
        Sample s = loader_.take();
        old_sample_ = sample_.data;           // freed once the engine has let go of it
        sample_ = s;
        engine_.set_sample(&sample_);
        copy_text(sample_path_, loading_path_, sizeof sample_path_);
        waveform_serial_++;                   // every cached waveform is of the old sample
        stored_scene_ = -1;                   // the scenes are all replaced
        if (pending_project_) {
            pending_project_ = false;
            for (int g = 0; g < kGlobalParamCount; g++) {
                const enaga::ui::Param &d = kGlobalParams[g];
                int v = incoming_->global[g];
                engine_.global[g] = int16_t(v < d.min ? d.min : v > d.max ? d.max : v);
            }
            apply_snapshot(incoming_->current);
            for (int i = 0; i < kScenes; i++) scenes_[i] = incoming_->scenes[i];
            active_scene_ = incoming_->active_scene;
            copy_text(project_name_, incoming_name_, sizeof project_name_);
            settings_.set("NAME", project_name_);
            drift_.settle(active_scene_);
            notice_.show("PROJECT LOADED");
        } else {
            // A new sample: every track gets a random segment, as ceremony does.
            for (int t = 0; t < kTracks; t++) randomize(t);
            for (Snapshot &sc : scenes_) sc.defaults();
            active_scene_ = -1;
            drift_.settle(-1);
            project_name_[0] = 0;
            settings_.set("NAME", "");
            if (loader_.truncated()) {   // only the start was kept: say how much of how long
                notice_.show(Line().add("LOADED ").add(mm_ss(sample_.frames, sample_.rate).text()).add(" OF ")
                                 .add(mm_ss(loader_.file_frames(), sample_.rate).text()), 4000);
            } else {
                notice_.show("SAMPLE LOADED");
            }
        }
        if (engine_.global[kAutoplay]) enaga::clock::start();   // off: the transport stays as it was
        open_page(page_ == kBrowser || page_ == kMenu ? kOverview : page_);
    }

    bool save_project(const char *path) {
        if (!sample_.data) return false;
        copy_text(project_->sample_path, sample_path_, sizeof project_->sample_path);
        for (int g = 0; g < kGlobalParamCount; g++) project_->global[g] = engine_.global[g];
        project_->current.capture(engine_);
        for (int i = 0; i < kScenes; i++) project_->scenes[i] = scenes_[i];
        project_->active_scene = active_scene_;
        uint32_t n = project_->write(io_, Project::kMaxBytes);
        return n && enaga::files::save(path, io_, n) == ENAGA_FILE_OK;
    }

    // A project's file in the data folder: <folder>/<name>.CMY.
    static void project_path(char *path, size_t size, const char *name) {
        copy_text(path, enaga::files::data_folder(), size);
        size_t n = strlen(path);
        copy_text(path + n, "/", size - n);
        copy_text(path + n + 1, name, size - n - 1);
        n = strlen(path);
        copy_text(path + n, ".CMY", size - n);
    }

    // SAVE PROJECT AS: over another project already on the card only once asked (this one's own name saves at once).
    void save_as_asking(const char *name) {
        if (!sample_.data) { notice_.show("NOTHING TO SAVE"); return; }
        if (!name[0]) return;
        char path[ENAGA_FILE_PATH_MAX + 1];
        project_path(path, sizeof path, name);
        enaga::files::Info info;
        if (strcmp(name, project_name_) != 0 && enaga::files::info(path, info) == ENAGA_FILE_OK) {
            copy_text(pending_path_, name, sizeof pending_path_);
            asking_ = Ask::save_over;
            char message[48];                  // (more than a Line holds; the dialog copies it)
            copy_text(message, name, sizeof message);
            copy_text(message + strlen(message), " IS THERE\nSAVE OVER IT?", sizeof message - strlen(message));
            dialog_.open(message, "SAVE", "KEEP");
            return;
        }
        save_as(name);
    }

    void save_as(const char *name) {
        if (!sample_.data) { notice_.show("NOTHING TO SAVE"); return; }
        if (!name[0]) return;
        char path[ENAGA_FILE_PATH_MAX + 1];
        project_path(path, sizeof path, name);
        if (save_project(path)) {
            copy_text(project_name_, name, sizeof project_name_);
            settings_.set("NAME", project_name_);
            notice_.show("SAVED");
        } else {
            notice_.show("SAVE FAILED");
        }
    }

    // ---------------------------------------------------------------- LEDs

    void update_leds() {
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

    // ---------------------------------------------------------------- drawing helpers

    static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }





    // ---------------------------------------------------------------- the new screens
    //
    // Every screen: a header (0-10: the track's badge or the global mark, the screen's name, the bar), a stage
    // (13-93) and the knob strip (96-127: A-D, each a label, a value, a tick ruler and the modulated value's pip).

    static constexpr int kStageTop = 13, kStripTop = 95;

    bool cue_blink() const { return (now_ / 120) % 2 != 0; }
    float track_peak(int t) const { return engine_.track[t].peak; }

    bool triggered_lately(int t, uint32_t ms) const { return now_ - flash_ms_[t] < ms && flash_ms_[t] != 0; }

    void draw_header(enaga::Canvas &canvas, bool track) {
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
    void draw_knob_strip(enaga::Canvas &canvas, ParamPage &page, const int *effective = nullptr) {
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
    int page_param_count(ParamPage &page) const {
        if (&page == &knobs_) return knob_count_;
        if (&page == &global_page_) return global_count_;
        if (&page == &mod_page_) return mod_count_;
        return kMixerCount;
    }
    const enaga::ui::Param &page_param(ParamPage &page, int i) const {
        if (&page == &knobs_) return knob_params_[i];
        if (&page == &global_page_) return global_params_[i];
        if (&page == &mod_page_) return mod_params_[i];
        return mixer_params_[i];
    }

    void track_knob_strip(enaga::Canvas &canvas) {
        int effective[4];
        const int first = knobs_.group() * 4;
        for (int k = 0; k < 4; k++)
            effective[k] = knob_map_[first + k] < 0 ? 0 : engine_.track[track_].effective[knob_map_[first + k]];
        draw_knob_strip(canvas, knobs_, effective);
    }

    // The loudest sample (0-1) of frames a to b.
    float column_level(uint32_t a, uint32_t b) const {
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
    float normalized_levels(uint32_t start, uint32_t len, int w, float *out, bool lift = true) const {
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
    void draw_gain(enaga::Canvas &canvas, float gain, int right, int y) {
        const int db = int(20.0f * 0.30103f * enaga::dsp::log2(gain) + 0.5f);
        if (db < 1) return;
        Line label("+");
        label.number(db).add("DB");
        const int w = gfx::tiny_width(label);
        canvas.rect(right - w - 2, y, w + 2, 7, 0);
        gfx::tiny(canvas, right - w - 1, y + 1, label, 6);
    }

    // The segment as a barcode: a column a slice of it, its grey and height its loudness, with the playhead.
    void draw_barcode(enaga::Canvas &canvas, int t, int x0, int y0, int w, int h, bool detailed) {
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
    static float playhead_focus(float sweep) { return clamp01((0.4f - sweep) * (1.0f / 0.3f)); }
    static float trail_grey(float focus) { return 5.0f + 5.0f * focus; }

    // 1 at a bar's downbeat, falling to 0 by its end; 0 while stopped.
    float bar_pulse() const {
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
    void draw_time_scale(enaga::Canvas &canvas, uint32_t len, int x0, int y0, int w, int h, bool detailed) {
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
    void draw_sample_ruler(enaga::Canvas &canvas, int y) {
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
    static void seconds_text(Line &line, uint32_t frames, uint32_t rate) {
        const uint32_t hundredths = uint32_t(uint64_t(frames) * 100u / (rate ? rate : 48000u));
        line.number(int(hundredths / 100)).add('.');
        if (hundredths % 100 < 10) line.add('0');
        line.number(int(hundredths % 100)).add('S');
    }

    void draw_play(enaga::Canvas &canvas) {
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

    void draw_pattern_screen(enaga::Canvas &canvas) {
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
    void draw_overview(enaga::Canvas &canvas) {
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
    void draw_glitch(enaga::Canvas &canvas) {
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

    // ---------------------------------------------------------------- track screens

    // FILTER: the response of the two biquads as the engine sets them (after modulation), on a log frequency
    // axis from 30 Hz to 16 kHz and +18 to -42 dB, filled beneath; the cutoff large.
    void draw_filter(enaga::Canvas &canvas) {
        draw_header(canvas, true);
        const TrackShared &sh = engine_.track[track_];
        const int type = sh.effective[kFilterType], cut = sh.effective[kCutoff], res = sh.effective[kResonance];
        if (type != response_type_ || cut != response_cut_ || res != response_res_) {
            response_type_ = type; response_cut_ = cut; response_res_ = res;
            using enaga::dsp::BiquadCoefficients;
            const BiquadCoefficients::Type t = type == kHighPass  ? BiquadCoefficients::high_pass
                                               : type == kBandPass ? BiquadCoefficients::band_pass
                                                                   : BiquadCoefficients::low_pass;
            const float hz = cutoff_hz(float(cut)), q = 1.0f + 3.0f * float(res) * 0.01f;
            const BiquadCoefficients c1 = BiquadCoefficients::make(t, hz, 0.54f * q, 48000.0f);
            const BiquadCoefficients c2 = BiquadCoefficients::make(t, hz, 1.31f * q, 48000.0f);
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
        // The curve, filled with a soft dither beneath.
        int last = y_of(response_[0]);
        for (int x = 0; x < 128; x++) {
            const int y = y_of(response_[x]);
            for (int j = y + 1; j <= top + height; j++)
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
        static const char *const kTypes[] = {"LOW PASS", "HIGH PASS", "BAND PASS"};
        const char *name = kTypes[type < 0 ? 0 : type > 2 ? 2 : type];
        const int w = gfx::tiny_width(name) + 8;
        gfx::round_rect(canvas, 128 - w, by + 2, w, 9, 12);
        gfx::tiny(canvas, 128 - w + 4, by + 4, name, 0);
        track_knob_strip(canvas);
    }

    static float frequency_at(int x) { return 30.0f * enaga::dsp::exp2(float(x) * (9.0581f / 127.0f)); }   // to 16 kHz
    static int x_of_frequency(float hz) { return int(enaga::dsp::log2(hz / 30.0f) * (127.0f / 9.0581f) + 0.5f); }

    static float magnitude_db(const enaga::dsp::BiquadCoefficients &c, float hz) {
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
    static float colour_curve(float x, int bits, float drive) {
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
    void draw_colour(enaga::Canvas &canvas) {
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
    void draw_insert(enaga::Canvas &canvas, const TrackShared &sh) {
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
        default:
            gfx::dither(canvas, 0, y0, 128, h, 0.08f, 3);
            gfx::tiny(canvas, (128 - gfx::tiny_width("KNOB A: CHOOSE AN INSERT")) / 2, mid - 2, "KNOB A: CHOOSE AN INSERT", 8);
            break;
        }
        track_knob_strip(canvas);
    }

    // MIX: the track in the stereo field (its place the pan, its size the level), its meter, and the sends as two
    // pipes into the shared delay and reverb.
    void draw_mix(enaga::Canvas &canvas) {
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
    void draw_mod(enaga::Canvas &canvas) {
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
    void draw_slice(enaga::Canvas &canvas) {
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
    void slice_knob_strip(enaga::Canvas &canvas) {
        int effective[4];
        for (int k = 0; k < 4; k++) {
            const int g = k < global_count_ ? global_map_[k] : -1;
            effective[k] = g < 0 ? 0 : g >= kTrackSlot ? engine_.track[track_].effective[g - kTrackSlot] : engine_.global[g];
        }
        draw_knob_strip(canvas, global_page_, effective);
    }

    // The whole sample as a barcode, the columns from `lit_a` to `lit_b` bright and the rest dim.
    void draw_whole_sample(enaga::Canvas &canvas, int x0, int y0, int w, int h, int lit_a, int lit_b) {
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

    // ---------------------------------------------------------------- global screens

    // A small row of dots after a screen's name: one per group of knobs, the shown one lit.
    void draw_group_dots(enaga::Canvas &canvas, ParamPage &page, int x) {
        const int groups = (page_param_count(page) + 3) / 4;
        if (groups < 2) return;
        for (int g = 0; g < groups; g++) canvas.rect(x + g * 5, 4, 3, 3, g == page.group() ? 15 : 4);
    }

    // PROJECT: the project's name, its sample, the tempo large with the swing drawn, and the load.
    void draw_project(enaga::Canvas &canvas) {
        draw_header(canvas, false);
        draw_group_dots(canvas, global_page_, 60);
        const int top = kStageTop + 2;
        gfx::tiny(canvas, 0, top, "NAME", 5);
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
    void draw_sample(enaga::Canvas &canvas) {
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
    void draw_fx(enaga::Canvas &canvas) {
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

    // MIXER: eight strips and the master: level as a fader, the meter beside it, pan beneath, mute and solo; the
    // strips the knobs hold now framed.
    // PERFORM: what the pads do, over a picture of the ring: its last 2.7 s, now at the right, with where each side is
    // being read. The upper cells are the upper pads, each filled to its effect's amount; the lower the tracks.
    // ---------------------------------------------------------------- the visualizer
    //
    // Ink in water (visual.hpp), the whole screen, at 30 frames a second. What it is given: each track's level as heard
    // (none while stopped), its triggers and new segments since the last frame, what it is (drone or sequence; crushed,
    // HALO, DUST); and the PERFORM effects held. A knob turned shows its name and value along the bottom for a moment.

    void open_visual() {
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

    void draw_visual(enaga::Canvas &canvas) {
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
            v.halo = sh.values[kInsert] == kInsertHalo;
            v.dust = sh.values[kInsert] == kInsertDust;
            v.hit = audible && sh.triggers != visual_triggers_[t];
            v.cross = audible && sh.segment_serial != visual_serial_[t];
            visual_triggers_[t] = sh.triggers;
            visual_serial_[t] = sh.segment_serial;
        }
        const uint32_t held = engine_.perform_held;
        float held_s[kPerformEffects];
        for (int e = 0; e < kPerformEffects; e++) {
            if (!((held >> e) & 1u)) visual_held_ms_[e] = 0;
            else if (!visual_held_ms_[e]) visual_held_ms_[e] = now_ ? now_ : 1;
            held_s[e] = visual_held_ms_[e] ? float(now_ - visual_held_ms_[e]) * 0.001f : 0.0f;
        }
        const Visual::Knobs knobs = {float(engine_.global[kVisTrail]) * 0.01f, float(engine_.global[kVisStir]) * 0.01f,
                                     float(engine_.global[kVisTear]) * 0.01f, float(engine_.global[kVisPour]) * 0.01f,
                                     float(engine_.global[kVisLathe]) * 0.01f};
        visual_.frame(tracks, knobs, held, held_s, float(now_ - visual_ms_) * 0.001f, canvas.data());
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

    void draw_perform(enaga::Canvas &canvas) {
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

    void draw_mixer(enaga::Canvas &canvas) {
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
    void draw_scenes(enaga::Canvas &canvas) {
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

    // ---------------------------------------------------------------- state

    Engine engine_;
    PerlinGrid *grids_[kTracks][2] = {};
    int grid_scale_[kTracks] = {};
    SampleLoader loader_;
    Sample sample_;
    int16_t *old_sample_ = nullptr;
    char sample_path_[256] = {};             // the sample playing's: what a save records
    char loading_path_[256] = {};            // the one loading's, until it has
    char pending_path_[256] = {};
    enum class Ask : uint8_t { load_sample, load_project, save_over };
    Ask asking_ = Ask::load_sample;       // what the dialog's OK does: pending_path_ a sample's or a project's path, or
                                          // for save_over the name to save under
    char autosave_[ENAGA_FILE_PATH_MAX + 1] = {};
    Project *project_ = nullptr;             // what a save writes from (and scratch for a whole snapshot)
    Project *incoming_ = nullptr;            // a project read, waiting for its sample
    bool pending_project_ = false;
    char project_name_[24] = {};
    char incoming_name_[24] = {};
    uint8_t *io_ = nullptr;
    enaga::Settings settings_;
    Snapshot scenes_[kScenes];
    int active_scene_ = -1;
    Drift drift_;
    Seep seeps_[kTracks];
    // A scene waiting for its bar, beat or step (-1 none): what the engine reads, left alone while it waits.
    int cue_scene_ = -1, cue_quantize_ = 0;
    bool cue_armed_ = false;                 // handed to the engine (until then its grids are being made)
    uint32_t cue_taken_ = 0;                 // Engine::cues_taken() when it was
    TrackSnapshot cue_tracks_[kTracks];
    PerlinGrid *cue_grids_[kTracks] = {};
    enaga::dsp::Random random_{0xC3E7A11u};
    enaga::dsp::Random glitch_random_{0x6117C4u};   // the screen's, apart from the music's

    Page page_ = kOverview;
    int track_ = 0, mod_ = 0;
    bool func_ = false;
    uint32_t now_ = 0;

    ParamPage knobs_, global_page_, mod_page_, mixer_page_;
    static constexpr int kKnobMax = 8;       // COLOUR has two sets, the others one
    enaga::ui::Param knob_params_[kKnobMax];
    int knob_vals_[kKnobMax] = {}, knob_map_[kKnobMax] = {-1, -1, -1, -1, -1, -1, -1, -1}, knob_count_ = 4;
    RollEntry roll_[kRollMax];   // what the last roll changed, as it was
    int roll_count_ = 0;
    Snapshot before_roll_;       // every track as it was before roll_all(),
    uint32_t roll_all_tracks_ = 0;   // and a bit for each that CLR would put back; 0: that wasn't the last roll
    PerlinGrid roll_grid_;       // roll_all()'s, to choose the patterns from
    Snapshot before_store_;      // the cell the last F1 + STEP wrote over, as it was,
    int stored_scene_ = -1;      // and which (-1: storing wasn't the last thing CLR would undo)
    int active_before_store_ = -1;
    // BENCH
    BenchStep bench_step_ = BenchStep::off;
    volatile int bench_arm_ = 0;          // 1 measuring, 2 asked to stop, 3 the audio side has stopped
    BenchMeter *bench_meter_ = nullptr;
    Project *bench_saved_ = nullptr, *bench_project_ = nullptr;   // the user's, kept; the case's
    int16_t *bench_data_ = nullptr;
    bool bench_free_ = false;
    Sample bench_sample_;
    int bench_case_ = 0;
    uint32_t bench_feed_ = 0;             // the tracks the user had feeding PERFORM (MAX feeds it all of them)
    BenchResult bench_results_[kBenchCases];
    const char *bench_note_ = nullptr;
    enaga::ui::Param global_params_[kMaxGlobalSlots];
    int global_vals_[kMaxGlobalSlots] = {}, global_map_[kMaxGlobalSlots] = {}, global_count_ = 0;
    uint32_t turned_ms_[5] = {};             // when each knob last changed something, for the strip's highlight
    enaga::ui::Param mod_params_[kModPageMax];
    int mod_map_[kModPageMax] = {};
    int mod_vals_[kModPageMax] = {};
    int mod_count_ = 0;
    char mod_title_[24] = {};
    enaga::ui::Param mixer_params_[kMixerCount];
    int mixer_vals_[kMixerCount] = {};
    char mixer_title_[24] = {};

    enaga::ui::List list_;
    enaga::ui::FileBrowser browser_;
    bool browse_project_ = false;
    enaga::wav::StreamPlayer preview_;
    uint8_t *preview_ring_ = nullptr;
    char preview_path_[enaga::ui::FileBrowser::path_bytes] = {};
    uint32_t preview_since_ = 0;
    bool preview_opened_ = false;
    volatile bool preview_on_ = false;       // main: a preview is starting or sounding; audio ducks for it
    float duck_ = 1.0f;                      // audio: the tracks' level under the preview
    enaga::ui::Dialog dialog_;
    enaga::ui::TextEntry text_;
    enaga::ui::Notice notice_;

    uint32_t last_leds_ = 0;
    uint32_t scene_ms_ = 0;
    uint32_t slip_ms_ = 0, slip_seed_ = 0;   // the last trigger slip: when it began, and its random shape
    int slip_track_ = -1;
    int mod_setup_groups_ = 1;
    struct LevelCache {                      // a waveform's columns, worked out once (normalized_levels)
        uint32_t start, len, serial;
        int w;
        bool lift;
        float gain;
        uint32_t used;                       // level_clock_ when last drawn; 0: empty
        float levels[128];
    };
    mutable LevelCache level_cache_[24] = {};   // OVERVIEW's 8 lanes, a track screen's views, SAMPLE, SCENES
    mutable uint32_t level_clock_ = 0;
    uint32_t waveform_serial_ = 1;
    Take take_;
    int next_take_ = 1;                      // where the search for a free take name starts
    char take_notice_[40] = {};               // the MOD knob groups before the depths                    // whose trigger set it off                  // when a scene was last recalled, for its glitch
    uint32_t seen_triggers_[kTracks] = {};
    uint32_t flash_ms_[kTracks] = {};
    int led_[kTracks][3] = {{-1, -1, -1}, {-1, -1, -1}, {-1, -1, -1}, {-1, -1, -1},
                            {-1, -1, -1}, {-1, -1, -1}, {-1, -1, -1}, {-1, -1, -1}};
    int step_led_[kScenes] = {};             // the STEP LEDs as last sent (-1: not yet)
    int play_led_ = -1;
    int tempo_set_ = -1;
    int perform_shown_ = kPfSkip;                   // whose amount knob A sets
    uint32_t perform_order_[kPerformEffects] = {}, perform_presses_ = 0;
    Visual visual_;
    bool visual_ready_ = false;
    uint32_t visual_ms_ = 0, visual_triggers_[kTracks] = {}, visual_serial_[kTracks] = {};
    uint32_t visual_held_ms_[kPerformEffects] = {};
    float visual_level_[kTracks] = {};
    float meter_[kTracks + 1] = {}, hold_[kTracks + 1] = {};
    uint32_t hold_ms_[kTracks + 1] = {};
    int8_t scope_[128] = {};
    float response_[128] = {};               // FILTER: the response drawn, in dB, and what it was made for
    int response_type_ = -1, response_cut_ = -1, response_res_ = -1;
    float mix_meter_ = 0, mix_hold_ = 0;     // MIX: the meter and its held peak
    uint32_t mix_hold_ms_ = 0;
    int scope_at_ = 0;
};

ENAGA_APP(Ceremony)
