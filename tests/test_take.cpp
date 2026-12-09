// Takes: the main mix to a 24-bit WAV on the card, from the bar line after arming to the end of the bar in which
// it was asked to end; the transport stopping ends it after the fade; an armed take cancelled leaves no file.
#include <enaga/testing.hpp>

#include <cmath>
#include <cstdio>
#include <vector>

#include "../take.hpp"

using namespace enaga::testing;
using namespace ceremony;

namespace {

constexpr uint32_t kBarFrames = 96000;   // a bar at 120 BPM

// Each frame's left sample says which frame it is (its place in a 4800-frame ramp), the right its negative.
float marker(uint64_t frame) { return float(frame % 4800) / 4800.0f * 0.5f; }

uint64_t g_frame = 0;   // frames played since the clock started

// One block through the take, as the app's audio() does after the mix.
void block(Take &take, uint32_t n = ENAGA_BLOCK_FRAMES) {
    float stereo[2 * ENAGA_BLOCK_FRAMES];
    for (uint32_t i = 0; i < n; i++) {
        stereo[2 * i] = marker(g_frame + i);
        stereo[2 * i + 1] = -marker(g_frame + i);
    }
    enaga::clock::Tick ticks[32];
    const uint32_t count = enaga::clock::ticks(ticks, 32);
    take.process(stereo, n, ticks, count, enaga::clock::running());
    g_frame += n;
}

void play(Take &take, double seconds) {
    for (size_t f = 0; f < frames(seconds); f += ENAGA_BLOCK_FRAMES) block(take);
}

bool read_take(const char *path, Buffer &samples) {
    auto bytes = card_contents(path);
    if (!bytes) return false;
    const std::string file = output("take.wav");
    FILE *f = std::fopen(file.c_str(), "wb");
    std::fwrite(bytes->data(), 1, bytes->size(), f);
    std::fclose(f);
    int channels = 0;
    uint32_t rate = 0;
    return read_wav(file, samples, channels, rate) && channels == 2 && rate == 48000;
}

}  // namespace

int main() {
    Checks t;
    insert_card();
    enaga::files::make_folder("/SAMPLES");
    static Take take;
    t.check("ring allocated", take.init());

    // Armed a little into the first bar: it waits for bar 2, which starts at frame 96000.
    run_clock(120.0f);
    g_frame = 0;
    play(take, 0.3);
    t.check("arms", take.arm("/SAMPLES/T1.WAV") == ENAGA_FILE_OK);
    t.check("waits for the bar", take.state() == Take::kArmed);
    play(take, 2.0);
    t.check("recording from the bar", take.state() == Take::kRecording && take.bar() == 1);
    // Asked to end in its first bar (frame ~110000): it records to the end of that bar, frame 192000.
    take.end();
    play(take, 2.5);
    int32_t result = -1;
    t.check("finished", take.poll(result) && result == ENAGA_FILE_OK);
    t.check("idle after", take.state() == Take::kIdle);
    t.check("nothing lost", take.frames_lost() == 0);
    Buffer s;
    t.check("a 24-bit stereo WAV", read_take("/SAMPLES/T1.WAV", s));
    std::printf("take 1: %zu frames (want %u), first %.6f %.6f\n", s.size() / 2, kBarFrames, s.size() ? s[0] : -1.0f,
                s.size() > 2 ? s[2] : -1.0f);
    t.check("exactly one bar long", s.size() == 2 * kBarFrames);
    if (s.size() == 2 * kBarFrames) {
        double worst = 0;
        for (uint32_t i = 0; i < kBarFrames; i++)
            worst = std::fmax(worst, std::fabs(s[2 * i] - marker(kBarFrames + i)));
        t.below("starts on the bar line, every frame in place", worst, 1e-6);
    }

    // The transport stopping mid-take ends it 10 ms later, and the file is whole.
    play(take, 0.1);
    t.check("arms again", take.arm("/SAMPLES/T2.WAV") == ENAGA_FILE_OK);
    play(take, 3.0);   // starts at the next bar, frame 288000
    t.check("recording", take.state() == Take::kRecording);
    stop_clock();
    play(take, 0.1);
    t.check("transport stop ends it", take.poll(result) && result == ENAGA_FILE_OK);
    t.check("second file", read_take("/SAMPLES/T2.WAV", s));
    std::printf("take 2: %zu frames\n", s.size() / 2);
    // Armed at frame 235200, so from bar 4 (frame 288000) to the stop (379200), then the 480-frame tail.
    t.check("runs from the bar to the stop plus the tail", s.size() / 2 == 379200 - 288000 + Take::kTailFrames);

    // Armed with the transport stopped and cancelled: no file, and a new take can arm.
    t.check("arms while stopped", take.arm("/SAMPLES/T3.WAV") == ENAGA_FILE_OK);
    play(take, 0.2);
    t.check("still waiting", take.state() == Take::kArmed);
    take.cancel();
    t.check("cancel removes the file", !card_contents("/SAMPLES/T3.WAV"));
    t.check("idle after cancel", take.state() == Take::kIdle);

    // From the top: the clock started at tick 0 starts the take at its first frame.
    t.check("arms for the top", take.arm("/SAMPLES/T4.WAV") == ENAGA_FILE_OK);
    run_clock(120.0f, 0);
    g_frame = 0;
    play(take, 0.5);
    take.end();
    play(take, 2.0);
    t.check("from the top finished", take.poll(result) && result == ENAGA_FILE_OK);
    t.check("third file", read_take("/SAMPLES/T4.WAV", s));
    t.check("from the top: one bar", s.size() == 2 * kBarFrames);
    t.below("from the top: first frame is frame 0", std::fabs(s.size() ? s[2] - marker(1) : 1.0f), 1e-6);

    // A card error mid-take ends it with the error; what was written is closed.
    t.check("arms before the failure", take.arm("/SAMPLES/T5.WAV") == ENAGA_FILE_OK);
    play(take, 2.5);
    fail_card(ENAGA_FILE_FULL);
    play(take, 0.1);
    t.check("card full ends the take", take.poll(result) && result == ENAGA_FILE_FULL);
    fail_card(0);
    t.check("idle after the failure", take.state() == Take::kIdle);
    return t.finish();
}
