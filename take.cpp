#include "take.hpp"

#include <new>

#include <enaga/files.hpp>
#include <enaga/string.h>

namespace ceremony {

namespace {

constexpr uint32_t kBar = 4 * enaga::clock::ppqn;

}  // namespace

bool Take::init() {
    ring_ = new (std::nothrow) uint8_t[kRingBytes];
    return ring_ != nullptr;
}

int32_t Take::arm(const char *path) {
    if (!ring_) return ENAGA_FILE_BUSY;
    if (state_ != kIdle) return ENAGA_FILE_BUSY;
    enaga::wav::Format format;
    format.bits = 24;
    const int32_t r = writer_.create(path, format, ring_, kRingBytes);
    if (r != ENAGA_FILE_OK) return r;
    size_t i = 0;
    for (; path[i] && i < sizeof path_ - 1; i++) path_[i] = path[i];
    path_[i] = 0;
    bars_ = 0;
    state_ = kArmed;
    return ENAGA_FILE_OK;
}

void Take::cancel() {
    if (state_ != kArmed) return;
    state_ = kIdle;   // the audio context writes nothing from here (it never runs inside the main context's calls)
    writer_.close();
    enaga::files::remove(path_);
}

bool Take::poll(int32_t &result) {
    if (state_ == kIdle) return false;
    const int32_t card = writer_.status().state;
    if (card < 0) {   // the card failed or filled: what was written is kept
        state_ = kIdle;
        writer_.close();
        result = card;
        return true;
    }
    if (state_ != kDone) return false;
    state_ = kIdle;
    result = writer_.close();
    return true;
}

void Take::close_now() {
    if (state_ == kIdle) return;
    state_ = kIdle;
    writer_.close();
}

void Take::process(const float *stereo, uint32_t frames, const enaga::clock::Tick *ticks, uint32_t tick_count,
                   bool running) {
    const int state = state_;
    if (state == kIdle || state == kDone) return;
    int bar_frame = -1;   // where a bar starts in this block
    for (uint32_t i = 0; i < tick_count && bar_frame < 0; i++)
        if (ticks[i].tick % kBar == 0 && ticks[i].frame < frames) bar_frame = int(ticks[i].frame);

    switch (state) {
    case kArmed:
        if (!running || bar_frame < 0) return;
        writer_.write(stereo + 2 * bar_frame, frames - uint32_t(bar_frame));
        bars_ = 1;
        state_ = kRecording;
        return;
    case kRecording:
    case kEnding:
        if (!running) {   // the transport stopped: the fade, then the end
            writer_.write(stereo, frames);
            tail_ = kTailFrames > frames ? kTailFrames - frames : 0;
            state_ = tail_ ? kTail : kDone;
            return;
        }
        if (state == kEnding && bar_frame >= 0) {
            writer_.write(stereo, uint32_t(bar_frame));
            state_ = kDone;
            return;
        }
        writer_.write(stereo, frames);
        if (bar_frame >= 0) bars_ = bars_ + 1;
        return;
    case kTail: {
        const uint32_t n = tail_ < frames ? tail_ : frames;
        writer_.write(stereo, n);
        tail_ -= n;
        if (!tail_) state_ = kDone;
        return;
    }
    default:
        return;
    }
}

}  // namespace ceremony
