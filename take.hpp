// A take: the main mix recorded to a 24-bit stereo WAV on the card, from bar line to bar line. Armed in the main
// context, it starts at the next bar the clock plays (the transport started from the top if it was stopped);
// asked to end, it records to the end of the bar it is in; the transport stopping ends it after the fade.
#pragma once

#include <stdint.h>

#include <enaga/clock.hpp>
#include <enaga/wav.hpp>

namespace ceremony {

class Take {
public:
    enum State { kIdle, kArmed, kRecording, kEnding, kTail, kDone };
    static constexpr uint32_t kRingBytes = 1u << 18;   // 256 KiB: 0.9 s of 24-bit stereo, for the card's slow moments
    static constexpr uint32_t kTailFrames = 480;       // 10 ms after the transport stops: its 5 ms fade, whole

    // ---- main context ----
    bool init();                                       // the ring, from the heap
    // Opens the file and waits for the next bar. ENAGA_FILE_OK or the file's error.
    int32_t arm(const char *path);
    void end() { if (state_ == kRecording) state_ = kEnding; }   // at the end of this bar
    // Closes the file of a take armed but not started, and removes it.
    void cancel();
    // A finished take (or one the card failed) closed: true once, with ENAGA_FILE_OK or an error.
    bool poll(int32_t &result);
    void close_now();                                  // app stop(): whatever is recording, closed whole
    State state() const { return State(state_); }
    uint32_t frames() const { return writer_.frames(); }
    uint32_t frames_lost() const { return writer_.frames_lost(); }
    int bar() const { return bars_; }                  // the bar recording, from 1
    const char *path() const { return path_; }

    // ---- audio context ----
    // After the mix is made: this block's interleaved stereo, its clock ticks and whether the clock ran.
    void process(const float *stereo, uint32_t frames, const enaga::clock::Tick *ticks, uint32_t tick_count,
                 bool running);

private:
    enaga::wav::Writer writer_;
    uint8_t *ring_ = nullptr;
    volatile int state_ = kIdle;
    volatile int bars_ = 0;
    uint32_t tail_ = 0;
    char path_[64] = {};
};

}  // namespace ceremony
