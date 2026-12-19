// A take: the main mix recorded to a 24-bit stereo WAV on the card, in whole bars. While the transport runs, the mix
// goes into a history in memory, its bar lines marked; a take is written to the card from that history, in the
// main context, as fast as the card takes it. Armed while the transport runs, a take can start up to `past` bars
// before the bar it is in (as many whole bars as kPastMax holds, none from before the transport last started or
// jumped back);
// otherwise it starts at the next bar the clock plays (the transport started from the top if it was stopped).
// Asked to end, it records to the end of the bar it is in; the transport stopping ends it after the fade.
#pragma once

#include <stdint.h>

#include <enaga/clock.hpp>
#include <enaga/wav.hpp>

namespace ceremony {

class Take {
public:
    enum State { kIdle, kArmed, kRecording, kEnding, kDone };
    static constexpr uint32_t kRingBytes = 1u << 18;   // 256 KiB: the card's ring, 0.9 s of 24-bit stereo
    static constexpr uint32_t kTailFrames = 480;       // 10 ms after the transport stops: its 5 ms fade, whole
    static constexpr uint32_t kFrameBytes = 6;         // 24-bit stereo
    static constexpr uint32_t kPastFrames = 1u << 22;  // the history: 87 s (24 MiB); a power of two, so its place
                                                       // follows a frame count that wraps
    static constexpr uint32_t kPastMax = 64 * 48000;   // how far back a take reaches: the rest is room for a slow card
    static constexpr int kMarks = 32;                  // the bar lines remembered (more than 16 bars back, and now)

    // Whole minutes of take a card with `free_kib` free has room for.
    static uint32_t minutes_left(uint32_t free_kib) {
        return uint32_t(uint64_t(free_kib) * 1024u / (48000ull * kFrameBytes * 60u));
    }

    // ---- main context ----
    bool init();                                       // the ring and the history, from the heap
    // Opens the file. Reaching `past` bars back if it can: `*back` (if given) says how many whole bars before this
    // one it starts (recording at once), or -1 when it waits for the next bar. ENAGA_FILE_OK or the file's error.
    int32_t arm(const char *path, int past = 0, int *back = nullptr);
    void end() { if (state_ == kRecording) state_ = kEnding; }   // at the end of this bar
    // Closes the file of a take armed but not started, and removes it.
    void cancel();
    // Each main loop: writes what the card will take. A finished take (or one the card failed) closed: true once,
    // with ENAGA_FILE_OK or an error.
    bool poll(int32_t &result);
    void close_now();                                  // app stop(): what reached the card, closed whole
    State state() const { return State(state_); }
    uint32_t frames() const { return writer_.frames(); }
    uint32_t frames_lost() const { return lost_; }     // overwritten in the history before the card took them
    int bar() const { return bars_; }                  // the bar recording, from 1
    const char *path() const { return path_; }

    // ---- audio context ----
    // After the mix is made: this block's interleaved stereo, its clock ticks and whether the clock ran.
    void process(const float *stereo, uint32_t frames, const enaga::clock::Tick *ticks, uint32_t tick_count,
                 bool running);

private:
    void remember(const float *stereo, uint32_t frames);   // audio: into the history at head_

    enaga::wav::Writer writer_;
    uint8_t *ring_ = nullptr;
    uint8_t *past_ = nullptr;                          // kPastFrames frames of 24-bit stereo
    int pcm_ = -1;
    // Frames are counted since init, wrapping: only differences are used.
    volatile uint32_t head_ = 0;                       // frames in the history (written by audio)
    volatile uint32_t marks_[kMarks] = {};             // where the last bar lines fell
    volatile uint32_t mark_count_ = 0, first_mark_ = 0;   // bar lines so far; the first since the transport started
    uint32_t tail_left_ = 0;                           // audio: frames of fade still to keep after a stop
    bool was_running_ = false;
    uint32_t last_tick_ = 0;                           // audio: the clock's last tick seen
    volatile uint32_t start_ = 0, end_ = 0;            // the take's first frame, and (once kDone) the frame after its last
    uint32_t read_ = 0;                                // main: the next frame to the card
    bool reading_ = false;
    volatile int state_ = kIdle;
    volatile int bars_ = 0;
    uint32_t lost_ = 0;
    char path_[64] = {};
};

}  // namespace ceremony
