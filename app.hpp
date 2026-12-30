// ceremony for Enaga: a glitch sampler. One sample, eight tracks, each playing a random segment of it as a drone
// or as one-shots triggered by a perlin noise pattern, through crushers, overdrive and a filter, with four
// modulators per track, sixteen scenes and projects on the card. A port of ceremony (Rust, terminal) to the
// Enaga devices (SmplTrek, Lofi-12 XT, CyDrums); see PLAN.md for the controls.
//
// Two contexts (docs/api.md, "The two contexts"): everything here runs in the main context except audio(),
// which hands the block to the Engine. They share the Engine's single-word values.
//
// The app's state and its member functions' declarations; the functions themselves are in app.cpp (the
// lifecycle, the main loop, input, pages, tracks and takes), app_roll.cpp (rolling a screen, and its undo),
// app_scenes.cpp (scenes and DRIFT), app_bench.cpp, app_files.cpp (samples, projects, the browser and its
// preview), app_screens.cpp (drawing every screen, and the LEDs) and app_visual.cpp.
#pragma once

#include <enaga/app.hpp>
#include <enaga/clock.hpp>
#include <enaga/dsp/fft.hpp>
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

namespace cer_app {

// The track pads: the lower row of eight, left to right (the even pads; docs/hardware.md "Panel MCU" in Enaga).
constexpr int kTrackPads[kTracks] = {0, 2, 4, 6, 8, 10, 12, 14};

inline int track_of_pad(int pad) {
    for (int t = 0; t < kTracks; t++)
        if (kTrackPads[t] == pad) return t;
    return -1;
}

inline void copy_text(char *out, const char *in, size_t max) {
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

inline int screen_of_pad(int pad) {
    for (int s = 0; s < kTrackScreens; s++)
        if (kScreenPads[s] == pad) return s;
    return -1;
}

// The track screens' knobs A-D (-1 none). MOD has a page of its own.
constexpr int kTrackKnobs[kTrackScreens][4] = {
    {kMode, kDivision, kSpeed, kLevel},
    {-1, -1, -1, -1},
    {kPerlinX, kPerlinY, kThreshold, kScale},
    {kFilterType, kCutoff, kResonance, kFilterD},
    {kDecimate, kBits, kDrive, kTone},
    {kLevel, kPan, kDelaySend, kReverbSend},
    {-1, -1, -1, -1},
};

// The global screens' parameters, in groups of four (-1 a blank); SELECT LEFT / RIGHT flips the groups.
constexpr int kOverviewSlots[] = {kBpm, kSwing, kMaster, kMutate};
constexpr int kProjectSlots[] = {kBpm, kSwing, kMaster, kTune,
                                 kGlitch, kFlash, kAutoplay, kSceneQuantize,    // the project's settings
                                 kTakePast, -1, -1, -1};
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
inline const char *short_name(const char *name) {
    for (const ShortName &n : kShortNames)
        if (strcmp(n.name, name) == 0) return n.label;
    return name;
}

constexpr int kModPageMax = int(kModParamCount) + int(kTrackParamCount) + 4;

}  // namespace cer_app

using namespace cer_app;

class Ceremony : public enaga::App {
public:
    bool init() override;
    void stop() override;

    // ---------------------------------------------------------------- main loop  (app.cpp)

    void update(uint32_t ms) override;
    void audio(const float *in, float *out, uint32_t frames) override;
    void mix_preview(float *out, uint32_t frames);

    // ---------------------------------------------------------------- input  (app.cpp)

    void on_key(int key, bool down) override;
    void on_encoder(int encoder, int delta) override;
    static int coarse_step(const enaga::ui::Param &p);
    void select_mod(int m);
    void on_pad_press(int pad, int) override;
    void on_pad_release(int pad) override;
    void on_pad_pressure(int pad, int pressure) override;

    // ---------------------------------------------------------------- the performance page  (app.cpp)
    //
    // The upper pads, left to right, hold PerformEffect's effects; the lower choose the tracks that feed them (none:
    // all). Knob A is where the effect last pressed starts, B how far pressure pushes it. Of the effects that read the
    // ring, the last pressed is heard; let go, the one held before it comes back.

    bool performing() const;
    static bool perform_reads(int e);
    void perform_press(int e);
    void perform_release(int e);
    void perform_release_all();
    void perform_pick_reader();

    // ---------------------------------------------------------------- drawing  (app_screens.cpp)

    void draw(enaga::Canvas &canvas) override;

private:
    using ParamPage = enaga::ui::ParamPage;
    using Page = Screen;

    // ---------------------------------------------------------------- pages  (app.cpp)

    static bool track_screen(Page p);
    ParamPage *current_page();
    void open_page(Page page);
    void name_type_knobs();
    const char *target_name(int p) const;
    void refresh_page();
    void page_changed(int p);
    void build_mod_page();
    void mod_changed(int i);

    // ---------------------------------------------------------------- rolling a screen  (app_roll.cpp)
    //
    // F1 + CLR: the four knobs on screen (the group shown) to random values over their whole range. Spared, so a
    // roll can't silence or blast anything: LEVEL, MASTER, the returns, BPM; the project's settings; on a modulator
    // its TYPE and SYNC (they decide what the page shows); CREEP, and a modulator's depth on it (the big roll's only). A depth on a modulator's destinations is 0 half the time, or every roll
    // routes it onto all four. CLR puts back what the last roll changed (one level); turning a knob since doesn't
    // stop it, but that knob's turn is undone too if the roll had moved it.

    enum class RollKind : uint8_t { global, value, mod, route };
    struct RollEntry { RollKind kind; int8_t track, mod; int16_t index, old, old_depth; };
    static constexpr int kRollMax = 4;

    void roll_page();
    bool roll_target(int i, RollEntry &e);
    void undo_roll();
    void roll_all();
    void undo_roll_all();
    // OK (one track) and F1 + OK (all eight): a new segment, MODE and DIVISION; CLR puts those three back.
    void roll_segments(bool all);
    void undo_segments();
    struct SegmentBefore { int16_t mode, division; uint32_t start, end; };

    // ---------------------------------------------------------------- tracks  (app.cpp)

    void select_track(int t);

    // A new segment, mode and division for a track (ceremony's randomize_segment).
    struct Roll { uint32_t start, end; int16_t mode, division; };
    Roll roll();
    void randomize(int t);
    void set_segment(int t, uint32_t start, uint32_t end);
    void regenerate_grid(int t);

    // ---------------------------------------------------------------- takes  (app.cpp)

    void take_key();
    bool free_take_path(char *out);
    void take_finished(int32_t result);

    // ---------------------------------------------------------------- scenes  (app_scenes.cpp)

    void apply_snapshot(const Snapshot &s);
    void apply_snapshot(const Snapshot &s, uint32_t frames);
    void store_scene(int n);
    void undo_store();
    void recall_scene(int n);
    void scene_recalled(int n);
    void cue_scene(int n, int quantize);
    void service_cue();
    void cue_taken();
    bool drop_cue();

    // ---------------------------------------------------------------- drift (drift.hpp)  (app_scenes.cpp)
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

    void service_drift();
    void arm_seep(int t);
    void seep_taken(int t);
    void drop_seep(int t);
    void drop_seeps();
    void touch(int t);

    // ---------------------------------------------------------------- bench (bench.hpp)  (app_bench.cpp)
    //
    // A step per update(), never a wait. start: the user's project kept in RAM, the transport stopped, the bench's
    // sample made and handed to the engine. Then for each case: its project applied, PLAY, one bar not measured,
    // kBenchBars measured (every block into bench_meter_), the audio side let go, STOP. Last: BENCH.TXT written, the
    // user's sample and project put back (transport stopped), the bench's sample freed once the engine let go.

    enum class BenchStep : uint8_t { off, apply, settle, measure, closing };
    static constexpr uint32_t kBenchBarTicks = 4 * 96;

    void bench_start();
    void service_bench();
    void bench_stop();
    void bench_finish();
    void bench_restore();
    void draw_bench(enaga::Canvas &canvas);

    // ---------------------------------------------------------------- files  (app_files.cpp)

    const char *autosave_path();
    void open_file_menu();
    void menu_chosen();
    void service_preview(uint32_t ms);
    void open_sample_browser();
    void file_chosen();
    void load_sample(const char *path);
    bool load_project(const char *path, bool report);
    static Line mm_ss(uint32_t frames, uint32_t rate);
    void make_room();
    void sample_loaded();
    bool save_project(const char *path);
    // Unsaved changes: the bytes a save would write now, against those of the last load or save (a digest). The
    // project's state goes into project_ and io_, as a save does: bytes written.
    uint32_t write_project();
    uint32_t project_digest();
    void check_unsaved();
    static void project_path(char *path, size_t size, const char *name);
    void save_as_asking(const char *name);
    void save_as(const char *name);

    // ---------------------------------------------------------------- LEDs  (app_screens.cpp)

    void update_leds();

    // ---------------------------------------------------------------- drawing helpers  (app_screens.cpp)

    static float clamp01(float x);





    // ---------------------------------------------------------------- the new screens  (app_screens.cpp)
    //
    // Every screen: a header (0-10: the track's badge or the global mark, the screen's name, the bar), a stage
    // (13-93) and the knob strip (96-127: A-D, each a label, a value, a tick ruler and the modulated value's pip).

    static constexpr int kStageTop = 13, kStripTop = 95;

    bool cue_blink() const;
    float track_peak(int t) const;
    bool triggered_lately(int t, uint32_t ms) const;
    void draw_header(enaga::Canvas &canvas, bool track);
    void draw_knob_strip(enaga::Canvas &canvas, ParamPage &page, const int *effective = nullptr);
    int page_param_count(ParamPage &page) const;
    const enaga::ui::Param &page_param(ParamPage &page, int i) const;
    void track_knob_strip(enaga::Canvas &canvas);
    float column_level(uint32_t a, uint32_t b) const;
    float normalized_levels(uint32_t start, uint32_t len, int w, float *out, bool lift = true) const;
    void draw_gain(enaga::Canvas &canvas, float gain, int right, int y);
    void draw_barcode(enaga::Canvas &canvas, int t, int x0, int y0, int w, int h, bool detailed);
    static float playhead_focus(float sweep);
    static float trail_grey(float focus);
    float bar_pulse() const;
    void draw_time_scale(enaga::Canvas &canvas, uint32_t len, int x0, int y0, int w, int h, bool detailed);
    void draw_sample_ruler(enaga::Canvas &canvas, int y);
    static void seconds_text(Line &line, uint32_t frames, uint32_t rate);
    void draw_play(enaga::Canvas &canvas);
    void draw_pattern_screen(enaga::Canvas &canvas);
    void draw_overview(enaga::Canvas &canvas);
    void draw_glitch(enaga::Canvas &canvas);

    // ---------------------------------------------------------------- track screens  (app_screens.cpp)

    void draw_filter(enaga::Canvas &canvas);
    static float frequency_at(int x);
    static int x_of_frequency(float hz);
    static float magnitude_db(const enaga::dsp::BiquadCoefficients &c, float hz);
    static float colour_curve(float x, int bits, float drive);
    void draw_colour(enaga::Canvas &canvas);
    void draw_insert(enaga::Canvas &canvas, const TrackShared &sh);
    void draw_mix(enaga::Canvas &canvas);
    void draw_mod(enaga::Canvas &canvas);
    void draw_slice(enaga::Canvas &canvas);
    void slice_knob_strip(enaga::Canvas &canvas);
    void draw_whole_sample(enaga::Canvas &canvas, int x0, int y0, int w, int h, int lit_a, int lit_b);

    // ---------------------------------------------------------------- global screens  (app_screens.cpp)

    void draw_group_dots(enaga::Canvas &canvas, ParamPage &page, int x);
    void draw_project(enaga::Canvas &canvas);
    void draw_sample(enaga::Canvas &canvas);
    void draw_fx(enaga::Canvas &canvas);

    // MIXER: eight strips and the master: level as a fader, the meter beside it, pan beneath, mute and solo; the
    // strips the knobs hold now framed.
    // PERFORM: what the pads do, over a picture of the ring: its last 2.7 s, now at the right, with where each side is
    // being read. The upper cells are the upper pads, each filled to its effect's amount; the lower the tracks.
    // ---------------------------------------------------------------- the visualizer  (app_visual.cpp)
    //
    // Ink in water (visual.hpp), the whole screen, at 30 frames a second. What it is given: each track's level as heard
    // (none while stopped), its triggers and new segments since the last frame, what it is (drone or sequence; crushed,
    // HALO, DUST); and the PERFORM effects held. A knob turned shows its name and value along the bottom for a moment.

    void open_visual();
    void draw_visual(enaga::Canvas &canvas);
    void draw_perform(enaga::Canvas &canvas);
    void draw_mixer(enaga::Canvas &canvas);
    void draw_scenes(enaga::Canvas &canvas);

    // ---------------------------------------------------------------- state

    Engine engine_;
    PerlinGrid *grids_[kTracks][2] = {};
    int grid_scale_[kTracks] = {};
    SampleLoader loader_;
    Sample sample_;
    int16_t *old_sample_ = nullptr;
    char sample_path_[256] = {};             // the sample playing's: what a save records
    uint32_t sample_first_ = 0;              // and, of a file too long to hold whole, where its window starts
    char loading_path_[256] = {};            // the one loading's, until it has
    char pending_path_[256] = {};
    enum class Ask : uint8_t { load_sample, load_project, save_over };
    Ask asking_ = Ask::load_sample;       // what the dialog's OK does: pending_path_ a sample's or a project's path, or
                                          // for save_over the name to save under
    char autosave_[ENAGA_FILE_PATH_MAX + 1] = {};
    Project *project_ = nullptr;             // what a save writes from (and scratch for a whole snapshot)
    Project *incoming_ = nullptr;            // a project read, waiting for its sample
    bool pending_project_ = false;
    bool incoming_autosave_ = false;   // the project coming in is the autosave (what the last session left)
    uint32_t saved_digest_ = 0;        // project_digest() at the last load or save
    bool unsaved_ = false;             // shown on PROJECT: changed since then
    bool unsaved_kept_ = false;        // the last session ended with changes unsaved: until the next load or save
    uint32_t unsaved_ms_ = 0;          // when check_unsaved() last ran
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
    // Track locks: a locked track is left out of the big roll, MUTATE, F1 + OK and DRIFT (a scene recall, OK and the
    // knobs still change it). Held kLockMs, a track's pad locks it or lets it go.
    static constexpr uint32_t kLockMs = 800;
    int lock_pad_ = -1;                       // the track whose pad is held, until it locks or is let go
    uint32_t lock_pad_ms_ = 0;
    uint32_t locks() const { return uint32_t(engine_.global[kLocks]) & ((1u << kTracks) - 1); }
    uint32_t unlocked() const { return ((1u << kTracks) - 1) & ~locks(); }
    void service_lock();
    void restart_tracks(const Snapshot &s, uint32_t tracks);
    bool segments_all_ = false;               // the last segment roll was F1 + OK's
    uint32_t now_ = 0;

    ParamPage knobs_, global_page_, mod_page_, mixer_page_;
    static constexpr int kKnobMax = 8;       // COLOUR has two sets, the others one
    enaga::ui::Param knob_params_[kKnobMax];
    int knob_vals_[kKnobMax] = {}, knob_map_[kKnobMax] = {-1, -1, -1, -1, -1, -1, -1, -1}, knob_count_ = 4;
    RollEntry roll_[kRollMax];   // what the last roll changed, as it was
    int roll_count_ = 0;
    Snapshot before_roll_;       // every track as it was before roll_all(),
    uint32_t roll_all_tracks_ = 0;
    bool mutated_ = false;       // the last F1 + CLR on OVERVIEW was a MUTATE (its tracks changed in place)
    void mutate_all(float strength);
    void apply_in_place(const Snapshot &next, uint32_t tracks);   // and a bit for each that CLR would put back; 0: that wasn't the last roll
    PerlinGrid roll_grid_;       // roll_all()'s, to choose the patterns from
    SegmentBefore segment_before_[kTracks];   // each track's segment, MODE and DIVISION before OK or F1 + OK,
    uint32_t segment_tracks_ = 0;             // and a bit for each that CLR would put back; 0: that wasn't the last roll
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
    float response_[128] = {};
    // FILTER: the track's spectrum before the filter, a column a pixel (dB of a full-scale sine), from an FFT of the
    // engine's scope every kSpectrumMs; peaks at once, falling at kSpectrumFall dB a second.
    static constexpr int kFftSize = 2048;
    struct SpectrumWork { float window[kFftSize], frame[kFftSize], mags[kFftSize / 2 + 1]; };
    enaga::dsp::Fft fft_;
    SpectrumWork *spectrum_work_ = nullptr;   // none: no spectrum
    float spectrum_[128] = {};
    uint32_t spectrum_ms_ = 0;
    void update_spectrum();               // FILTER: the response drawn, in dB, and what it was made for
    int response_type_ = -1, response_cut_ = -1, response_res_ = -1, response_width_ = -1;
    float mix_meter_ = 0, mix_hold_ = 0;     // MIX: the meter and its held peak
    uint32_t mix_hold_ms_ = 0;
    int scope_at_ = 0;
};
