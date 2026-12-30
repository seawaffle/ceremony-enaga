// The sample loader and files too long to hold whole: a window of the file, from a frame asked for (a project's) or
// from anywhere, and never past the file's end. The limit is set low here, so a long file is a few thousand frames.
#include <enaga/testing.hpp>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../sample.hpp"

using namespace enaga::testing;
using namespace ceremony;

namespace {

// 16-bit PCM whose frame f holds f (left) and, in stereo, -f (right): what was loaded says where it came from.
std::vector<uint8_t> counting_wav(uint32_t frames, uint32_t channels) {
    const uint32_t bytes = frames * channels * 2;
    std::vector<uint8_t> w(44 + bytes);
    auto put32 = [&](size_t at, uint32_t v) { for (int i = 0; i < 4; i++) w[at + i] = uint8_t(v >> 8 * i); };
    auto put16 = [&](size_t at, uint32_t v) { w[at] = uint8_t(v); w[at + 1] = uint8_t(v >> 8); };
    std::memcpy(&w[0], "RIFF", 4); put32(4, 36 + bytes); std::memcpy(&w[8], "WAVEfmt ", 8);
    put32(16, 16); put16(20, 1); put16(22, channels); put32(24, 48000); put32(28, 96000 * channels);
    put16(32, 2 * channels); put16(34, 16);
    std::memcpy(&w[36], "data", 4); put32(40, bytes);
    for (uint32_t f = 0; f < frames; f++)
        for (uint32_t c = 0; c < channels; c++) put16(44 + 2 * (size_t(f) * channels + c), uint16_t(c ? -int(f) : int(f)));
    return w;
}

SampleLoader g_loader;                       // one, as the app has (it keeps its chunk buffer for good)
std::vector<int16_t *> g_taken;              // what the loads gave, freed at the end

struct Loaded { bool ok = false, truncated = false; uint32_t first = 0, file_frames = 0; Sample sample; };

Loaded finish(SampleLoader &loader, bool started) {
    Loaded r;
    if (!started) return r;
    for (int i = 0; i < 1000 && loader.busy(); i++) run_files();
    if (!loader.done()) return r;
    r.ok = true;
    r.truncated = loader.truncated();
    r.first = loader.first_frame();
    r.file_frames = loader.file_frames();
    r.sample = loader.take();
    g_taken.push_back(r.sample.data);
    return r;
}
// Every frame kept is the file's frame `first` on, in order, both channels.
bool counts_from(const Sample &s, uint32_t first) {
    for (uint32_t f = 0; f < s.frames; f++) {
        if (s.data[f * s.channels] != int16_t(first + f)) return false;
        if (s.channels == 2 && s.data[f * 2 + 1] != int16_t(-int(first + f))) return false;
    }
    return true;
}

}  // namespace

int main() {
    Checks c;
    insert_card();
    card_file("/SAMPLES/SHORT.WAV", counting_wav(3000, 2));
    card_file("/SAMPLES/LONG.WAV", counting_wav(30000, 2));     // 7.5 times what is kept
    card_file("/SAMPLES/MONO.WAV", counting_wav(30000, 1));
    card_file("/SAMPLES/EDGE.WAV", counting_wav(4001, 2));      // one frame too long
    const uint32_t kKept = 4000;                                // stereo frames under this limit
    g_loader.limit(2 * kKept);

    auto load = [&](const char *path, uint32_t first) {
        return finish(g_loader, g_loader.start(path, first));
    };
    auto load_anywhere = [&](const char *path, uint32_t roll) {
        return finish(g_loader, g_loader.start_anywhere(path, roll));
    };

    {   // A file that fits is kept whole, whatever was asked for.
        Loaded a = load("/SAMPLES/SHORT.WAV", 0), b = load("/SAMPLES/SHORT.WAV", 2000), d = load_anywhere("/SAMPLES/SHORT.WAV", 777);
        c.check("short: loaded", a.ok && b.ok && d.ok);
        c.check("short: whole", a.sample.frames == 3000 && b.sample.frames == 3000 && d.sample.frames == 3000);
        c.check("short: not truncated, first 0", !a.truncated && !b.truncated && !d.truncated && !b.first && !d.first);
        c.check("short: from its start", counts_from(a.sample, 0) && counts_from(b.sample, 0) && counts_from(d.sample, 0));
    }
    {   // A long one from its start, as before.
        Loaded a = load("/SAMPLES/LONG.WAV", 0);
        c.check("long: loaded, truncated", a.ok && a.truncated && a.file_frames == 30000);
        c.check("long: the limit's frames", a.sample.frames == kKept);
        c.check("long: from its start", a.first == 0 && counts_from(a.sample, 0));
    }
    {   // From the frame asked for.
        Loaded a = load("/SAMPLES/LONG.WAV", 12345);
        c.check("window: at the frame asked for", a.ok && a.first == 12345 && a.sample.frames == kKept);
        c.check("window: those frames", counts_from(a.sample, 12345));
    }
    {   // Asked for past the last place a window fits: the file's end.
        Loaded a = load("/SAMPLES/LONG.WAV", 29999), b = load("/SAMPLES/LONG.WAV", 0xFFFFFFFFu);
        c.check("past the end: the last window", a.ok && b.ok && a.first == 26000 && b.first == 26000);
        c.check("past the end: whole", a.sample.frames == kKept && counts_from(a.sample, 26000));
    }
    {   // Anywhere: always a whole window inside the file, the roll choosing where, the ends reachable.
        bool inside = true, right = true, differ = false;
        uint32_t last = 0;
        for (uint32_t i = 0; i < 40; i++) {
            const uint32_t roll = i * 2654435761u + 12345u;
            Loaded a = load_anywhere("/SAMPLES/LONG.WAV", roll);
            inside = inside && a.ok && a.truncated && a.first <= 26000 && a.sample.frames == kKept;
            right = right && a.ok && counts_from(a.sample, a.first);
            if (i && a.first != last) differ = true;
            last = a.first;
        }
        c.check("anywhere: inside the file", inside);
        c.check("anywhere: the frames it says", right);
        c.check("anywhere: the roll moves it", differ);
        c.check("anywhere: the start", load_anywhere("/SAMPLES/LONG.WAV", 26001u * 5).first == 0);
        c.check("anywhere: the end", load_anywhere("/SAMPLES/LONG.WAV", 26000).first == 26000);
    }
    {   // Mono holds twice the frames.
        Loaded a = load("/SAMPLES/MONO.WAV", 20000);
        c.check("mono: twice the frames", a.ok && a.sample.channels == 1 && a.sample.frames == 2 * kKept);
        c.check("mono: at the frame asked for", a.first == 20000 && counts_from(a.sample, 20000));
        c.check("mono: past the end", load("/SAMPLES/MONO.WAV", 25000).first == 22000);
    }
    {   // One frame too long: two places.
        Loaded a = load("/SAMPLES/EDGE.WAV", 5);
        c.check("edge: the second of two", a.ok && a.truncated && a.first == 1 && counts_from(a.sample, 1));
    }
    for (int16_t *data : g_taken) delete[] data;
    return c.finish();
}
