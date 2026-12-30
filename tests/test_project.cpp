#include <cstdio>
#include <cstring>
#include <cstdlib>
#include "../project.hpp"
using namespace ceremony;
static bool same_snap(const Snapshot &a, const Snapshot &b) {
    if (a.used != b.used) return false;
    for (int t = 0; t < kTracks; t++) {
        const TrackSnapshot &x = a.tracks[t], &y = b.tracks[t];
        if (memcmp(x.values, y.values, sizeof x.values) || memcmp(x.mods, y.mods, sizeof x.mods) ||
            memcmp(x.route, y.route, sizeof x.route) || memcmp(x.depth, y.depth, sizeof x.depth) ||
            x.segment_start != y.segment_start || x.segment_end != y.segment_end || x.mute != y.mute || x.solo != y.solo) return false;
    }
    return true;
}
static void fill(Snapshot &s) {
    s.used = rand() & 1;
    for (auto &t : s.tracks) {
        for (auto &v : t.values) v = int16_t(rand() % 400 - 200);
        for (auto &m : t.mods) for (auto &v : m) v = int16_t(rand());
        for (auto &v : t.route) v = int8_t(rand() % 5 - 1);
        for (auto &v : t.depth) v = int8_t(rand() % 201 - 100);
        t.segment_start = uint32_t(rand()) * 7; t.segment_end = uint32_t(rand()) * 13; t.mute = rand() & 1; t.solo = rand() & 1;
    }
}
int main() {
    static Project a, b;
    strcpy(a.sample_path, "/SAMPLES/Long name with spaces.wav");
    for (auto &g : a.global) g = int16_t(rand() % 300);
    fill(a.current); for (auto &s : a.scenes) fill(s);
    a.active_scene = 7;
    a.sample_first = 123456789;
    static uint8_t buf[Project::kMaxBytes];
    uint32_t n = a.write(buf, sizeof buf);
    printf("bytes %u\n", n);
    if (!n || !b.read(buf, n)) { puts("FAIL read"); return 1; }
    bool ok = !strcmp(a.sample_path, b.sample_path) && !memcmp(a.global, b.global, sizeof a.global) && a.active_scene == b.active_scene && a.sample_first == b.sample_first && same_snap(a.current, b.current);
    for (int i = 0; i < kScenes; i++) ok = ok && same_snap(a.scenes[i], b.scenes[i]);
    if (b.read(buf, n - 1)) { puts("FAIL truncated accepted"); return 1; }
    // A file from before sample_first ends at the scenes: read, its window at the file's start.
    if (!b.read(buf, n - 4) || b.sample_first != 0 || !same_snap(a.scenes[kScenes - 1], b.scenes[kScenes - 1])) {
        puts("FAIL a file without sample_first");
        return 1;
    }
    buf[0] = 'X'; if (b.read(buf, n)) { puts("FAIL bad magic accepted"); return 1; }
    puts(ok ? "PASS roundtrip" : "FAIL mismatch");
    return ok ? 0 : 1;
}
