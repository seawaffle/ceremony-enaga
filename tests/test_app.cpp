// The whole app, driven as a player would: keys, pads and VALUE, with a card in memory. Loading, saving, scenes and
// undo together, where the engine's own tests don't reach. Each case runs in a fresh process (the app is one
// object), and looks only at what the app leaves on the card: the autosave its stop() writes, and saved projects.
#include <enaga/testing.hpp>

#include <sys/wait.h>
#include <unistd.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "../params.hpp"
#include "../project.hpp"
#include "../sample.hpp"

extern "C" const enaga_app_t *enaga_app_main(void);

using namespace enaga::testing;
using namespace ceremony;

namespace {

const std::string kData = "/ENAGA/DATA/TEST";
const enaga_app_t *g_app = nullptr;
uint32_t g_ms = 0;
bool g_hold = false;                         // the card's background requests wait (a slow card, mid-load)

// ---- Driving the app

void event(uint16_t type, uint16_t id, int32_t value) {
    enaga_event_t e{type, id, value, g_ms};
    g_app->event(g_app->context, &e);
}
// A few passes of the main loop, the card answering and the audio running between them.
void pump(int passes = 4) {
    static float in[2 * 64], out[2 * 64];
    for (int i = 0; i < passes; i++) {
        if (!g_hold) run_files();
        g_ms += 20;
        set_ms(g_ms);
        g_app->update(g_app->context, g_ms);
        g_app->audio(g_app->context, in, out, 64);
    }
}
void key(int k) { event(ENAGA_EVENT_KEY, uint16_t(k), 1); pump(1); event(ENAGA_EVENT_KEY, uint16_t(k), 0); pump(1); }
void with_f1(int k) {
    event(ENAGA_EVENT_KEY, ENAGA_KEY_F1, 1); pump(1);
    key(k);
    event(ENAGA_EVENT_KEY, ENAGA_KEY_F1, 0); pump(1);
}
void value(int detents) { event(ENAGA_EVENT_ENCODER, 4, detents); pump(1); }
void pad(int p) { event(ENAGA_EVENT_PAD_PRESS, uint16_t(p), 100); pump(1); event(ENAGA_EVENT_PAD_RELEASE, uint16_t(p), 0); pump(1); }
int step(int scene) { return ENAGA_KEY_STEP1 + scene - 1; }
// F1 + OK on OVERVIEW: every track rolled (on SAMPLE or PROJECT, OK opens a browser or the file menu instead).
void roll_tracks() { key(ENAGA_KEY_F2); with_f1(ENAGA_KEY_OK); }

// PROJECT, OK: the file menu, then entry `item`.
enum { kLoadSample, kLoadProject, kSaveProject, kSaveProjectAs };
void file_menu(int item) {
    key(ENAGA_KEY_F3);
    key(ENAGA_KEY_OK);
    if (item) value(item);
    key(ENAGA_KEY_OK);
    pump();                                  // the browser lists the folder
}
// In the browser: the `index`th entry, OK, and OK again for the dialog when a sample is already loaded.
void choose(int index, bool confirm) {
    if (index) value(index);
    key(ENAGA_KEY_OK);
    if (confirm) key(ENAGA_KEY_OK);
}
// /SAMPLES lists A.WAV, B.WAV, BAD.WAV.
enum { kA, kB, kBad };
void load_sample(int index, bool confirm) { file_menu(kLoadSample); choose(index, confirm); pump(40); }
// The data folder lists JUNK.CMY, P.CMY, then PROJECT1.CMY once saved, then Q.CMY.
enum { kJunk, kP, kProject1, kQ };
void load_project(int index) { file_menu(kLoadProject); choose(index, true); pump(60); }
// SAVE PROJECT AS, keeping the name offered (PROJECT1, with none yet).
void save_as() { file_menu(kSaveProjectAs); key(ENAGA_KEY_OK); pump(); }

// ---- The card

std::vector<uint8_t> wav(float hz) {          // half a second of a sine, 16-bit mono, 48 kHz
    const uint32_t frames = 24000, bytes = frames * 2;
    std::vector<uint8_t> w(44 + bytes);
    auto put32 = [&](int at, uint32_t v) { for (int i = 0; i < 4; i++) w[at + i] = uint8_t(v >> 8 * i); };
    auto put16 = [&](int at, uint32_t v) { w[at] = uint8_t(v); w[at + 1] = uint8_t(v >> 8); };
    std::memcpy(&w[0], "RIFF", 4); put32(4, 36 + bytes); std::memcpy(&w[8], "WAVEfmt ", 8);
    put32(16, 16); put16(20, 1); put16(22, 1); put32(24, 48000); put32(28, 96000); put16(32, 2); put16(34, 16);
    std::memcpy(&w[36], "data", 4); put32(40, bytes);
    for (uint32_t i = 0; i < frames; i++) put16(44 + 2 * int(i), uint16_t(int16_t(8000 * std::sin(6.2831853f * hz * i / 48000))));
    return w;
}

// A file too long to hold whole: 8-bit mono, kLongSpare frames more than the loader keeps. Only the cases that
// load it put it on the card (40 MiB); in /SAMPLES it lists after BAD.WAV.
constexpr uint32_t kLongSpare = 1000000;
enum { kLong = 3 };
void long_wav() {
    const uint32_t frames = SampleLoader::kMaxSamples + kLongSpare;
    std::vector<uint8_t> w(44 + frames, 128);
    auto put32 = [&](int at, uint32_t v) { for (int i = 0; i < 4; i++) w[at + i] = uint8_t(v >> 8 * i); };
    auto put16 = [&](int at, uint32_t v) { w[at] = uint8_t(v); w[at + 1] = uint8_t(v >> 8); };
    std::memcpy(&w[0], "RIFF", 4); put32(4, 36 + frames); std::memcpy(&w[8], "WAVEfmt ", 8);
    put32(16, 16); put16(20, 1); put16(22, 1); put32(24, 48000); put32(28, 48000); put16(32, 1); put16(34, 8);
    std::memcpy(&w[36], "data", 4); put32(40, frames);
    card_file("/SAMPLES/LONG.WAV", w);
}

// A project of `sample` at `bpm`: every track as a new project's, and scene 2 stored as they are.
Project *make_project(const char *sample, int bpm) {
    Project *p = new Project;
    std::strcpy(p->sample_path, sample);
    for (int g = 0; g < kGlobalParamCount; g++) p->global[g] = int16_t(kGlobalParams[g].initial);
    p->global[kBpm] = int16_t(bpm);
    p->current.defaults();
    for (Snapshot &s : p->scenes) s.defaults();
    p->scenes[1] = p->current;
    p->scenes[1].used = true;
    p->active_scene = -1;
    return p;
}
void put_project(const std::string &path, const Project &p) {
    static uint8_t bytes[Project::kMaxBytes];
    const uint32_t n = p.write(bytes, sizeof bytes);
    card_file(path, std::vector<uint8_t>(bytes, bytes + n));
}
bool read_project(const std::string &path, Project &out) {
    auto bytes = card_contents(path);
    return bytes && out.read(bytes->data(), uint32_t(bytes->size()));
}

Project *g_p = make_project("/SAMPLES/B.WAV", 77);        // P.CMY
Project *g_q = make_project("/SAMPLES/GONE.WAV", 55);     // Q.CMY: its sample isn't on the card

bool same_track(const TrackSnapshot &x, const TrackSnapshot &y) {
    return !std::memcmp(x.values, y.values, sizeof x.values) && !std::memcmp(x.mods, y.mods, sizeof x.mods)
           && !std::memcmp(x.route, y.route, sizeof x.route) && !std::memcmp(x.depth, y.depth, sizeof x.depth)
           && x.segment_start == y.segment_start && x.segment_end == y.segment_end && x.mute == y.mute && x.solo == y.solo;
}
bool same_snapshot(const Snapshot &a, const Snapshot &b) {
    if (a.used != b.used) return false;
    for (int t = 0; t < kTracks; t++) if (!same_track(a.tracks[t], b.tracks[t])) return false;
    return true;
}
// Only what a player set: two different projects' values differ somewhere in here.
bool same_values(const Snapshot &a, const Snapshot &b) {
    for (int t = 0; t < kTracks; t++)
        if (std::memcmp(a.tracks[t].values, b.tracks[t].values, sizeof a.tracks[t].values)) return false;
    return true;
}

// ---- Cases

void start(const std::function<void()> &before_init) {
    insert_card();
    card_file("/SAMPLES/A.WAV", wav(220));
    card_file("/SAMPLES/B.WAV", wav(330));
    card_file("/SAMPLES/BAD.WAV", std::vector<uint8_t>(400, 0x5A));   // not a WAV
    put_project(kData + "/P.CMY", *g_p);
    put_project(kData + "/Q.CMY", *g_q);
    card_file(kData + "/JUNK.CMY", std::vector<uint8_t>(300, 0x33));   // not a project
    if (before_init) before_init();
    g_app = enaga_app_main();
    if (g_app->init(g_app->context) != 0) std::puts("FAIL init");
    pump(10);
}
// Stops the app (it autosaves) and reads the autosave; false if there is none.
bool finish(Project &autosave) {
    g_app->stop(g_app->context);
    return read_project(kData + "/AUTOSAVE.CMY", autosave);
}

int g_failed = 0, g_cases = 0;
// Runs `body` in a child, so each case starts from a fresh app.
void isolated(const char *name, const std::function<int(Checks &)> &body,
              const std::function<void()> &before_init = nullptr) {
    std::fflush(stdout);
    const pid_t pid = fork();
    if (pid == 0) {
        start(before_init);
        Checks c;
        const int r = body(c);
        std::fflush(stdout);
        std::_Exit(r ? r : c.finish());
    }
    int status = 0;
    waitpid(pid, &status, 0);
    const bool ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    std::printf("%s %s\n", ok ? "ok:  " : "FAIL:", name);
    g_cases++;
    g_failed += !ok;
}

}  // namespace

int main() {
    // ---- Loading and saving

    isolated("a project saved comes back whole, after another sample", [](Checks &c) {
        load_sample(kA, false);
        roll_tracks();
        with_f1(step(3));                        // stored in scene 3
        roll_tracks();                           // and rolled again, so the current state isn't scene 3's
        save_as();                               // PROJECT1.CMY
        Project saved;
        c.check("PROJECT1.CMY written", read_project(kData + "/PROJECT1.CMY", saved));
        load_sample(kB, true);                   // something else entirely
        load_project(kProject1);
        Project now;
        c.check("autosave", finish(now));
        c.check("its sample", !std::strcmp(now.sample_path, "/SAMPLES/A.WAV"));
        c.check("its project settings", !std::memcmp(now.global, saved.global, sizeof now.global));
        c.check("its tracks", same_snapshot(now.current, saved.current));
        bool scenes = true;
        for (int i = 0; i < kScenes; i++) scenes = scenes && same_snapshot(now.scenes[i], saved.scenes[i]);
        c.check("its scenes", scenes);
        c.check("scene 3 stored, the others empty", saved.scenes[2].used && !saved.scenes[0].used);
        c.check("scene 3 active", now.active_scene == 2 && saved.active_scene == 2);
        return 0;
    });

    isolated("a save while a project loads keeps the project coming in, and the file it came from", [](Checks &c) {
        load_sample(kA, false);
        file_menu(kLoadProject);
        g_hold = true;                           // the card slow: B.WAV is still loading while
        choose(kP, true);                        // LOAD PROJECT P
        file_menu(kSaveProject);                 // SAVE PROJECT (asks for a name if it has none)
        key(ENAGA_KEY_OK);
        g_hold = false;
        pump(60);                                // B.WAV loads; the project comes in
        Project now, p;
        c.check("autosave", finish(now));
        c.check("the project's BPM came in", now.global[kBpm] == 77);
        c.check("with its own sample", !std::strcmp(now.sample_path, "/SAMPLES/B.WAV"));
        c.check("P.CMY read", read_project(kData + "/P.CMY", p));
        c.check("P.CMY as it was", p.global[kBpm] == 77 && !std::strcmp(p.sample_path, "/SAMPLES/B.WAV"));
        return 0;
    });

    isolated("a WAV that fails to load leaves the project's sample as it was", [](Checks &c) {
        load_sample(kA, false);
        load_sample(kBad, true);                 // fails; A plays on
        Project now;
        c.check("autosave", finish(now));
        c.check("still A.WAV", !std::strcmp(now.sample_path, "/SAMPLES/A.WAV"));
        return 0;
    });

    isolated("a project whose sample is missing changes nothing", [](Checks &c) {
        load_sample(kA, false);
        load_project(kQ);                        // GONE.WAV
        Project now;
        c.check("autosave", finish(now));
        c.check("still A.WAV", !std::strcmp(now.sample_path, "/SAMPLES/A.WAV"));
        c.check("not Q's BPM", now.global[kBpm] != 55);
        return 0;
    });

    isolated("KEEP in the dialog changes nothing", [](Checks &c) {
        load_sample(kA, false);
        file_menu(kLoadProject);
        value(kP);
        key(ENAGA_KEY_OK);                       // LOAD THIS PROJECT?
        key(ENAGA_KEY_CLR);                      // KEEP
        pump(60);
        Project now;
        c.check("autosave", finish(now));
        c.check("still A.WAV", !std::strcmp(now.sample_path, "/SAMPLES/A.WAV"));
        c.check("not P's BPM", now.global[kBpm] != 77);
        return 0;
    });

    isolated("a file that isn't a project changes nothing", [](Checks &c) {
        load_sample(kA, false);
        save_as();                               // PROJECT1.CMY: the state before
        load_project(kJunk);
        Project now, before;
        c.check("autosave", finish(now));
        c.check("PROJECT1.CMY", read_project(kData + "/PROJECT1.CMY", before));
        c.check("still A.WAV", !std::strcmp(now.sample_path, "/SAMPLES/A.WAV"));
        c.check("the tracks as they were", same_snapshot(now.current, before.current));
        return 0;
    });

    isolated("the card failing while a sample loads leaves the old one", [](Checks &c) {
        load_sample(kA, false);
        save_as();                               // PROJECT1.CMY: the state before
        file_menu(kLoadSample);
        g_hold = true;
        choose(kB, true);                        // B.WAV starts loading
        fail_card(ENAGA_FILE_CARD_ERROR);
        g_hold = false;
        pump(40);                                // its reads fail
        fail_card(0);
        pump(4);
        Project now, before;
        c.check("autosave", finish(now));
        c.check("PROJECT1.CMY", read_project(kData + "/PROJECT1.CMY", before));
        c.check("still A.WAV", !std::strcmp(now.sample_path, "/SAMPLES/A.WAV"));
        c.check("the tracks as they were", same_snapshot(now.current, before.current));
        return 0;
    });

    isolated("the autosave comes back at start", [](Checks &c) {
        Project now;
        c.check("autosave", finish(now));
        c.check("its sample", !std::strcmp(now.sample_path, "/SAMPLES/A.WAV"));
        c.check("its BPM", now.global[kBpm] == 66);
        c.check("its scene 2", now.scenes[1].used && !now.scenes[0].used);
        return 0;
    }, [] {
        Project *a = make_project("/SAMPLES/A.WAV", 66);
        put_project(kData + "/AUTOSAVE.CMY", *a);
        delete a;
    });

    isolated("with no sample there is no autosave", [](Checks &c) {
        Project now;
        c.check("none written", !finish(now));
        return 0;
    });

    // ---- Scenes

    isolated("a new sample clears the scenes", [](Checks &c) {
        load_sample(kA, false);
        with_f1(step(1));
        with_f1(step(5));
        load_sample(kB, true);
        Project now;
        c.check("autosave", finish(now));
        bool empty = true;
        for (const Snapshot &s : now.scenes) empty = empty && !s.used;
        c.check("all sixteen empty", empty);
        c.check("none active", now.active_scene == -1);
        return 0;
    });

    isolated("a scene stored, undone, and stored and recalled", [](Checks &c) {
        load_sample(kA, false);
        with_f1(step(2));
        key(ENAGA_KEY_CLR);                      // undone: scene 2 empty again
        with_f1(step(4));                        // stored in 4
        roll_tracks();
        Project rolled;
        save_as();                               // over PROJECT1 (its own name): the rolled state
        c.check("rolled saved", read_project(kData + "/PROJECT1.CMY", rolled));
        key(step(4));                            // and scene 4 recalled (quantize is off at first)
        Project now;
        c.check("autosave", finish(now));
        c.check("scene 2 empty", !now.scenes[1].used);
        c.check("scene 4 stored", now.scenes[3].used);
        c.check("the roll changed them", !same_values(rolled.current, rolled.scenes[3]));
        c.check("the tracks are scene 4's", same_values(now.current, rolled.scenes[3]));
        c.check("scene 4 active", now.active_scene == 3);
        return 0;
    });

    // ---- Undo

    isolated("CLR after a project loads doesn't put back a roll made before it", [](Checks &c) {
        load_sample(kA, false);
        pad(1);                                  // PLAY
        with_f1(ENAGA_KEY_CLR);                  // PLAY's knobs rolled
        load_project(kP);
        pad(1);
        key(ENAGA_KEY_CLR);                      // CLR: nothing to undo
        Project now;
        c.check("autosave", finish(now));
        c.check("every track as the project has it", same_values(now.current, g_p->current));
        return 0;
    });

    isolated("CLR after a project loads doesn't undo a scene stored before it", [](Checks &c) {
        load_sample(kA, false);
        with_f1(step(2));                        // stored over an empty cell
        load_project(kP);                        // whose scene 2 is stored
        key(ENAGA_KEY_CLR);                      // CLR: nothing to undo
        Project now;
        c.check("autosave", finish(now));
        c.check("P's scene 2 kept", now.scenes[1].used && same_values(now.scenes[1], g_p->scenes[1]));
        return 0;
    });

    isolated("F1 + CLR on OVERVIEW rolls every track", [](Checks &c) {
        load_sample(kA, false);
        save_as();                               // PROJECT1.CMY: the state before
        key(ENAGA_KEY_F2);                       // OVERVIEW
        with_f1(ENAGA_KEY_CLR);
        Project now, before;
        c.check("autosave", finish(now));
        c.check("PROJECT1.CMY", read_project(kData + "/PROJECT1.CMY", before));
        int changed = 0;
        for (int t = 0; t < kTracks; t++) changed += !same_track(now.current.tracks[t], before.current.tracks[t]);
        c.check("all eight tracks changed", changed == kTracks);
        return 0;
    });

    isolated("and CLR puts them back as they were", [](Checks &c) {
        load_sample(kA, false);
        save_as();                               // PROJECT1.CMY: the state before
        key(ENAGA_KEY_F2);
        with_f1(ENAGA_KEY_CLR);
        key(ENAGA_KEY_CLR);                      // undone
        Project now, before;
        c.check("autosave", finish(now));
        c.check("PROJECT1.CMY", read_project(kData + "/PROJECT1.CMY", before));
        c.check("every track as before", same_snapshot(now.current, before.current));
        return 0;
    });

    // MUTATE (OVERVIEW's knob D) under 100 %: F1 + CLR moves some tracks a little; CLR puts them back; 0 does nothing.
    auto mutate_to = [](int percent) {           // knob D from 100, one detent a point
        key(ENAGA_KEY_F2);
        event(ENAGA_EVENT_ENCODER, 3, percent - 100);
        pump(1);
    };
    isolated("F1 + CLR at MUTATE 10 % moves some tracks, not their levels", [&](Checks &c) {
        load_sample(kA, false);
        mutate_to(10);
        save_as();                               // PROJECT1.CMY: the state before
        key(ENAGA_KEY_F2);
        with_f1(ENAGA_KEY_CLR);
        Project now, before;
        c.check("autosave", finish(now));
        c.check("PROJECT1.CMY", read_project(kData + "/PROJECT1.CMY", before));
        c.check("MUTATE saved", now.global[kMutate] == 10);
        int changed = 0;
        bool small = true;
        for (int t = 0; t < kTracks; t++) {
            const TrackSnapshot &a = now.current.tracks[t], &b = before.current.tracks[t];
            changed += !same_track(a, b);
            small = small && a.values[kLevel] == b.values[kLevel] && a.segment_start == b.segment_start &&
                    a.values[kMode] == b.values[kMode] && a.values[kPerlinX] == b.values[kPerlinX];
        }
        std::printf("  MUTATE 10 %%: %d tracks changed\n", changed);
        c.check("some tracks changed, not all", changed >= 1 && changed < kTracks);
        c.check("levels, segments, modes and patterns kept", small);
        return 0;
    });
    isolated("and CLR puts them back", [&](Checks &c) {
        load_sample(kA, false);
        mutate_to(40);
        save_as();
        key(ENAGA_KEY_F2);
        with_f1(ENAGA_KEY_CLR);
        key(ENAGA_KEY_CLR);                      // undone
        Project now, before;
        c.check("autosave", finish(now));
        c.check("PROJECT1.CMY", read_project(kData + "/PROJECT1.CMY", before));
        c.check("every track as before", same_snapshot(now.current, before.current));
        return 0;
    });
    isolated("at MUTATE 0 % F1 + CLR changes nothing, and the undo before it stays", [&](Checks &c) {
        load_sample(kA, false);
        save_as();                               // before OK
        key(ENAGA_KEY_F2);
        key(ENAGA_KEY_OK);                       // the selected track's segment rolled
        mutate_to(0);
        with_f1(ENAGA_KEY_CLR);                  // nothing
        key(ENAGA_KEY_CLR);                      // OK undone
        Project now, before;
        c.check("autosave", finish(now));
        c.check("PROJECT1.CMY", read_project(kData + "/PROJECT1.CMY", before));
        c.check("every track as before", same_snapshot(now.current, before.current));
        return 0;
    });

    // Track locks: a track's pad held 0.8 s locks it; the big roll, MUTATE and F1 + OK leave it alone; a scene recall
    // doesn't.
    auto hold_pad = [](int track, int ms) {
        event(ENAGA_EVENT_PAD_PRESS, uint16_t(2 * track), 100);
        pump(ms / 20);
        event(ENAGA_EVENT_PAD_RELEASE, uint16_t(2 * track), 0);
        pump(1);
    };
    auto kept_only = [](Checks &c, const Project &now, const Project &before, int track) {
        int changed = 0;
        for (int t = 0; t < kTracks; t++) changed += !same_track(now.current.tracks[t], before.current.tracks[t]);
        c.check("the locked track as it was", same_track(now.current.tracks[track], before.current.tracks[track]));
        return changed;
    };
    isolated("a held pad locks its track: F1 + CLR rolls the other seven", [&](Checks &c) {
        load_sample(kA, false);
        key(ENAGA_KEY_F2);
        hold_pad(2, 1000);
        hold_pad(5, 300);                        // a press, not held long: no lock
        save_as();
        key(ENAGA_KEY_F2);
        with_f1(ENAGA_KEY_CLR);
        Project now, before;
        c.check("autosave", finish(now));
        c.check("PROJECT1.CMY", read_project(kData + "/PROJECT1.CMY", before));
        c.check("the lock saved, the short press not a lock", now.global[kLocks] == 1 << 2);
        c.check("the other seven rolled", kept_only(c, now, before, 2) == kTracks - 1);
        return 0;
    });
    isolated("held again, it's let go", [&](Checks &c) {
        load_sample(kA, false);
        key(ENAGA_KEY_F2);
        hold_pad(2, 1000);
        hold_pad(2, 1000);
        Project now;
        c.check("autosave", finish(now));
        c.check("no locks", now.global[kLocks] == 0);
        return 0;
    });
    isolated("F1 + OK and MUTATE leave a locked track alone, and CLR too", [&](Checks &c) {
        load_sample(kA, false);
        key(ENAGA_KEY_F2);
        hold_pad(0, 1000);
        save_as();
        key(ENAGA_KEY_F2);
        with_f1(ENAGA_KEY_OK);
        mutate_to(60);
        with_f1(ENAGA_KEY_CLR);
        Project now, before;
        c.check("autosave", finish(now));
        c.check("PROJECT1.CMY", read_project(kData + "/PROJECT1.CMY", before));
        c.check("others changed", kept_only(c, now, before, 0) >= 1);
        return 0;
    });
    isolated("DRIFT leaves a locked track where it is", [&](Checks &c) {
        load_sample(kA, false);
        key(ENAGA_KEY_F2);
        hold_pad(3, 1000);
        save_as();
        key(ENAGA_KEY_F8);                       // SCENES: DRIFT on knob A, at its quickest
        event(ENAGA_EVENT_ENCODER, 0, 100);
        pump(1);
        if (!enaga::clock::running()) key(ENAGA_KEY_F5);
        pump(6000);                              // two minutes
        Project now, before;
        c.check("autosave", finish(now));
        c.check("PROJECT1.CMY", read_project(kData + "/PROJECT1.CMY", before));
        const int moved = kept_only(c, now, before, 3);
        std::printf("  DRIFT: %d tracks moved\n", moved);
        c.check("others moved", moved >= 3);
        return 0;
    });
    isolated("a scene recall changes a locked track", [&](Checks &c) {
        load_sample(kA, false);
        key(ENAGA_KEY_F2);
        with_f1(step(1));                        // scene 1: as it is
        key(ENAGA_KEY_OK);                       // track 1's segment rolled
        hold_pad(0, 1000);                       // and locked
        key(step(1));                            // recalled
        pump(10);
        Project now;
        c.check("autosave", finish(now));
        c.check("the locked track as scene 1 has it", same_track(now.current.tracks[0], now.scenes[0].tracks[0]));
        return 0;
    });

    // OK and F1 + OK: a segment, MODE and DIVISION each; CLR puts those back and nothing else.
    auto same_segment = [](const TrackSnapshot &a, const TrackSnapshot &b) {
        return a.segment_start == b.segment_start && a.segment_end == b.segment_end &&
               a.values[kMode] == b.values[kMode] && a.values[kDivision] == b.values[kDivision];
    };

    isolated("F1 + OK rolls every track's segment", [&](Checks &c) {
        load_sample(kA, false);
        save_as();
        key(ENAGA_KEY_F2);
        with_f1(ENAGA_KEY_OK);
        Project now, before;
        c.check("autosave", finish(now));
        c.check("PROJECT1.CMY", read_project(kData + "/PROJECT1.CMY", before));
        int changed = 0;
        for (int t = 0; t < kTracks; t++) changed += !same_segment(now.current.tracks[t], before.current.tracks[t]);
        c.check("all eight segments changed", changed == kTracks);
        return 0;
    });

    isolated("and CLR puts every track back", [](Checks &c) {
        load_sample(kA, false);
        save_as();
        key(ENAGA_KEY_F2);
        with_f1(ENAGA_KEY_OK);
        key(ENAGA_KEY_CLR);
        Project now, before;
        c.check("autosave", finish(now));
        c.check("PROJECT1.CMY", read_project(kData + "/PROJECT1.CMY", before));
        c.check("every track as before", same_snapshot(now.current, before.current));
        return 0;
    });

    isolated("CLR after OK puts back that track's segment, not a knob turned since", [&](Checks &c) {
        load_sample(kA, false);
        save_as();
        key(ENAGA_KEY_F2);
        key(ENAGA_KEY_OK);                       // track 1 rolled
        key(ENAGA_KEY_F6);                       // FX: the delay's first knob turned
        event(ENAGA_EVENT_ENCODER, 0, 7);
        pump(1);
        key(ENAGA_KEY_CLR);
        Project now, before;
        c.check("autosave", finish(now));
        c.check("PROJECT1.CMY", read_project(kData + "/PROJECT1.CMY", before));
        c.check("every track as before", same_snapshot(now.current, before.current));
        c.check("the turn kept", std::memcmp(now.global, before.global, sizeof now.global) != 0);
        return 0;
    });

    isolated("a scene stored after F1 + OK takes CLR's undo", [&](Checks &c) {
        load_sample(kA, false);
        save_as();
        key(ENAGA_KEY_F2);
        with_f1(ENAGA_KEY_OK);
        with_f1(step(2));
        key(ENAGA_KEY_CLR);                      // the store undone, not the roll
        key(ENAGA_KEY_CLR);                      // and nothing more
        Project now, before;
        c.check("autosave", finish(now));
        c.check("PROJECT1.CMY", read_project(kData + "/PROJECT1.CMY", before));
        c.check("scene 2 empty again", !now.scenes[1].used);
        int changed = 0;
        for (int t = 0; t < kTracks; t++) changed += !same_segment(now.current.tracks[t], before.current.tracks[t]);
        c.check("the tracks still rolled", changed == kTracks);
        return 0;
    });

    // ---- Unsaved changes: PROJECT's mark, kept in the settings over a restart (the autosave restores the changes).
    auto unsaved = []() -> int {   // the UNSAVED setting stop() wrote: 1, 0, or -1 if none
        auto text = card_contents(kData + "/SETTINGS.TXT");
        if (!text) return -1;
        const std::string t(text->begin(), text->end());
        return t.find("UNSAVED=1") != std::string::npos ? 1 : t.find("UNSAVED=0") != std::string::npos ? 0 : -1;
    };
    auto restored_unsaved = []() {   // what a session that ended with changes unsaved leaves: A.WAV at 66 BPM
        Project *last = make_project("/SAMPLES/A.WAV", 66);
        put_project(kData + "/AUTOSAVE.CMY", *last);
        delete last;
        card_file(kData + "/SETTINGS.TXT", std::vector<uint8_t>{'N', 'A', 'M', 'E', '=', 'P', '\n', 'U', 'N', 'S',
                                                                 'A', 'V', 'E', 'D', '=', '1', '\n'});
    };

    isolated("a sample just loaded has nothing unsaved", [&](Checks &c) {
        load_sample(kA, false);
        Project now;
        c.check("autosave", finish(now));
        c.check("UNSAVED=0", unsaved() == 0);
        return 0;
    });

    isolated("a roll leaves changes unsaved", [&](Checks &c) {
        load_sample(kA, false);
        key(ENAGA_KEY_F2);                       // (on PROJECT, OK is the file menu)
        key(ENAGA_KEY_OK);
        Project now;
        c.check("autosave", finish(now));
        c.check("UNSAVED=1", unsaved() == 1);
        return 0;
    });

    isolated("saving clears it", [&](Checks &c) {
        load_sample(kA, false);
        key(ENAGA_KEY_F2);
        key(ENAGA_KEY_OK);
        save_as();
        Project now;
        c.check("autosave", finish(now));
        c.check("UNSAVED=0", unsaved() == 0);
        return 0;
    });

    isolated("changes unsaved last session stay unsaved after the autosave restores them", [&](Checks &c) {
        pump(60);                                // the autosave's sample in
        Project now;
        c.check("autosave", finish(now));
        c.check("the last session's restored", now.global[kBpm] == 66);
        c.check("UNSAVED=1", unsaved() == 1);
        return 0;
    }, restored_unsaved);

    isolated("until a project is loaded", [&](Checks &c) {
        pump(60);
        load_project(kP + 1);                    // (AUTOSAVE.CMY comes first in the list)
        Project now;
        c.check("autosave", finish(now));
        c.check("P loaded", now.global[kBpm] == 77 && !std::strcmp(now.sample_path, "/SAMPLES/B.WAV"));
        c.check("UNSAVED=0", unsaved() == 0);
        return 0;
    }, restored_unsaved);

    // ---- A file too long to hold whole

    isolated("a long file's window is kept by the project", [](Checks &c) {
        load_sample(kLong, false);
        pump(1500);
        roll_tracks();
        save_as();                               // PROJECT1.CMY
        Project saved;
        c.check("PROJECT1.CMY written", read_project(kData + "/PROJECT1.CMY", saved));
        c.check("its sample", !std::strcmp(saved.sample_path, "/SAMPLES/LONG.WAV"));
        c.check("a window inside the file", saved.sample_first <= kLongSpare);
        c.check("not the file's start", saved.sample_first > 0);
        load_sample(kA, true);                   // a short one between: no window
        load_project(kProject1);
        pump(1500);
        Project now;
        c.check("autosave", finish(now));
        c.check("the long file again", !std::strcmp(now.sample_path, "/SAMPLES/LONG.WAV"));
        c.check("the same window", now.sample_first == saved.sample_first);
        c.check("its tracks as saved", same_snapshot(now.current, saved.current));
        return 0;
    }, long_wav);

    isolated("another load of a long file finds another window", [](Checks &c) {
        load_sample(kLong, false);
        pump(1500);
        save_as();
        Project first;
        c.check("PROJECT1.CMY written", read_project(kData + "/PROJECT1.CMY", first));
        load_sample(kLong, true);
        pump(1500);
        Project now;
        c.check("autosave", finish(now));
        c.check("inside the file", now.sample_first <= kLongSpare);
        c.check("somewhere else", now.sample_first != first.sample_first);
        return 0;
    }, long_wav);

    isolated("the autosave brings a long file's window back, and one past the end goes to the end", [](Checks &c) {
        pump(1500);
        Project now;
        c.check("autosave", finish(now));
        c.check("the long file", !std::strcmp(now.sample_path, "/SAMPLES/LONG.WAV"));
        c.check("the last window", now.sample_first == kLongSpare);
        return 0;
    }, [] {
        long_wav();
        Project *last = make_project("/SAMPLES/LONG.WAV", 66);
        last->sample_first = kLongSpare + 5000;   // the file has been cut shorter since, say
        put_project(kData + "/AUTOSAVE.CMY", *last);
        delete last;
    });

    isolated("a short file has no window", [](Checks &c) {
        load_sample(kA, false);
        Project now;
        c.check("autosave", finish(now));
        c.check("sample_first 0", now.sample_first == 0);
        return 0;
    });

    std::printf("%d of %d cases passed\n", g_cases - g_failed, g_cases);
    return g_failed ? 1 : 0;
}
