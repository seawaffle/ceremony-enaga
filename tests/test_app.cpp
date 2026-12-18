// The whole app, driven as a player would: keys, pads and VALUE, with a card in memory. Loading, saving and undo
// together, where the engine's own tests don't reach. Each case runs in a fresh process (the app is one object).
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

extern "C" const enaga_app_t *enaga_app_main(void);

using namespace enaga::testing;
using namespace ceremony;

namespace {

const char *const kData = "/ENAGA/DATA/TEST";
const enaga_app_t *g_app = nullptr;
uint32_t g_ms = 0;
bool g_hold = false;                         // the card's background requests wait (a slow card, mid-load)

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
void value(int detents) { event(ENAGA_EVENT_ENCODER, 4, detents); pump(1); }
void pad(int p) { event(ENAGA_EVENT_PAD_PRESS, uint16_t(p), 100); pump(1); event(ENAGA_EVENT_PAD_RELEASE, uint16_t(p), 0); pump(1); }

// PROJECT, OK: the file menu (LOAD SAMPLE, LOAD PROJECT, SAVE PROJECT, SAVE PROJECT AS, BENCH), then entry `item`.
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
void load_sample(int index, bool confirm) { file_menu(0); choose(index, confirm); pump(40); }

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

// P.CMY: B.WAV at 77 BPM, every track as a new project's.
Project *g_project = new Project;
void put_project() {
    Project &p = *g_project;
    std::strcpy(p.sample_path, "/SAMPLES/B.WAV");
    for (int g = 0; g < kGlobalParamCount; g++) p.global[g] = int16_t(kGlobalParams[g].initial);
    p.global[kBpm] = 77;
    p.current.defaults();
    for (Snapshot &s : p.scenes) s.defaults();
    p.active_scene = -1;
    static uint8_t bytes[Project::kMaxBytes];
    const uint32_t n = p.write(bytes, sizeof bytes);
    card_file(std::string(kData) + "/P.CMY", std::vector<uint8_t>(bytes, bytes + n));
}

bool read_project(const std::string &path, Project &out) {
    auto bytes = card_contents(path);
    return bytes && out.read(bytes->data(), uint32_t(bytes->size()));
}

void start() {
    insert_card();
    card_file("/SAMPLES/A.WAV", wav(220));
    card_file("/SAMPLES/B.WAV", wav(330));
    card_file("/SAMPLES/BAD.WAV", std::vector<uint8_t>(400, 0x5A));   // not a WAV
    put_project();
    g_app = enaga_app_main();
    if (g_app->init(g_app->context) != 0) std::puts("FAIL init");
    pump(10);
}
void finish() { g_app->stop(g_app->context); }

// Runs `body` in a child, so each case starts from a fresh app; true if it passed.
bool isolated(const char *name, const std::function<int()> &body) {
    std::fflush(stdout);
    const pid_t pid = fork();
    if (pid == 0) { start(); std::_Exit(body()); }
    int status = 0;
    waitpid(pid, &status, 0);
    const bool ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    std::printf("%s %s\n", ok ? "ok:  " : "FAIL:", name);
    return ok;
}

}  // namespace

int main() {
    Checks checks;

    // /SAMPLES lists A.WAV, B.WAV, BAD.WAV; the data folder P.CMY.
    checks.check("a save while a project loads keeps the project coming in, and the file it came from", isolated(
        "save during a project load", [] {
            Checks c;
            load_sample(0, false);                   // A.WAV
            file_menu(1);
            g_hold = true;                           // the card slow: B.WAV is still loading while
            choose(0, true);                         // LOAD PROJECT P
            file_menu(2);                            // SAVE PROJECT (asks for a name if it has none)
            key(ENAGA_KEY_OK);
            g_hold = false;
            pump(60);                                // B.WAV loads; the project comes in
            finish();
            Project saved, p;
            c.check("autosave read", read_project(std::string(kData) + "/AUTOSAVE.CMY", saved));
            c.check("the project's BPM came in", saved.global[kBpm] == 77);
            c.check("with its own sample", !std::strcmp(saved.sample_path, "/SAMPLES/B.WAV"));
            c.check("P.CMY read", read_project(std::string(kData) + "/P.CMY", p));
            c.check("P.CMY as it was", p.global[kBpm] == 77 && !std::strcmp(p.sample_path, "/SAMPLES/B.WAV"));
            return c.finish();
        }));

    checks.check("a WAV that fails to load leaves the project's sample as it was", isolated(
        "a bad WAV", [] {
            Checks c;
            load_sample(0, false);                   // A.WAV
            load_sample(2, true);                    // BAD.WAV: fails, A plays on
            finish();
            Project saved;
            c.check("autosave read", read_project(std::string(kData) + "/AUTOSAVE.CMY", saved));
            c.check("still A.WAV", !std::strcmp(saved.sample_path, "/SAMPLES/A.WAV"));
            return c.finish();
        }));

    checks.check("CLR after a project loads doesn't put back a roll made before it", isolated(
        "undo across a project load", [] {
            Checks c;
            load_sample(0, false);                   // A.WAV
            pad(1);                                  // PLAY
            event(ENAGA_EVENT_KEY, ENAGA_KEY_F1, 1); pump(1);
            key(ENAGA_KEY_CLR);                      // F1 + CLR: PLAY's knobs rolled
            event(ENAGA_EVENT_KEY, ENAGA_KEY_F1, 0); pump(1);
            file_menu(1); choose(0, true);           // LOAD PROJECT P
            pump(60);
            pad(1);
            key(ENAGA_KEY_CLR);                      // CLR: nothing to undo
            finish();
            Project saved;
            c.check("autosave read", read_project(std::string(kData) + "/AUTOSAVE.CMY", saved));
            bool same = true;
            for (int t = 0; t < kTracks; t++)
                same = same && !std::memcmp(saved.current.tracks[t].values, g_project->current.tracks[t].values,
                                            sizeof saved.current.tracks[t].values);
            c.check("every track as the project has it", same);
            return c.finish();
        }));

    return checks.finish();
}
