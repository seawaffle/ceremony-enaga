#include "take.hpp"

#include <new>

#include <enaga/files.hpp>
#include <enaga/string.h>

namespace ceremony {

namespace {

constexpr uint32_t kBar = 4 * enaga::clock::ppqn;

}  // namespace

bool Take::init() {
    if (!ring_) ring_ = new (std::nothrow) uint8_t[kRingBytes];
    if (!past_) past_ = new (std::nothrow) uint8_t[kPastFrames * kFrameBytes];
    pcm_ = enaga_pcm_format(enaga::wav::pcm, 24);   // as the file: 24-bit stereo
    return ring_ && past_;
}

int32_t Take::arm(const char *path, int past, int *back) {
    if (back) *back = -1;
    if (!ring_ || !past_) return ENAGA_FILE_BUSY;
    if (state_ != kIdle) return ENAGA_FILE_BUSY;
    enaga::wav::Format format;
    format.bits = 24;
    const int32_t r = writer_.create(path, format, ring_, kRingBytes);
    if (r != ENAGA_FILE_OK) return r;
    size_t i = 0;
    for (; path[i] && i < sizeof path_ - 1; i++) path_[i] = path[i];
    path_[i] = 0;
    lost_ = 0;
    reading_ = false;
    bars_ = 0;
    // The bar under way and up to `past` before it, if the transport has been running since: from that bar line.
    const uint32_t count = mark_count_, first = first_mark_, head = head_;
    if (past > 0 && enaga::clock::running() && count != first) {
        int n = int(count - first) - 1;               // whole bars before this one since the transport started
        if (n > past) n = past;
        if (n > kMarks - 2) n = kMarks - 2;
        while (n > 0 && head - marks_[(count - 1 - uint32_t(n)) % kMarks] > kPastMax) n--;
        const uint32_t from = marks_[(count - 1 - uint32_t(n)) % kMarks];
        if (head - from <= kPastMax) {
            start_ = from;
            bars_ = n + 1;
            state_ = kRecording;                      // (the audio context only counts bars from here)
            if (back) *back = n;
            return ENAGA_FILE_OK;
        }
    }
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
    const int state = state_;
    if (state == kIdle) return false;
    const int32_t card = writer_.status().state;
    if (card < 0) {   // the card failed or filled: what was written is kept
        state_ = kIdle;
        writer_.close();
        result = card;
        return true;
    }
    if (state == kArmed) return false;
    if (!reading_) { read_ = start_; reading_ = true; }
    const uint32_t head = head_;
    if (head - read_ > kPastFrames - kPastFrames / 8) {   // the card fell behind further than the history reaches
        const uint32_t skip = head - read_ - (kPastFrames - kPastFrames / 8);
        lost_ += skip;
        read_ += skip;
    }
    const uint32_t last = state == kDone ? end_ : head;   // (end_ is set before kDone)
    for (;;) {
        uint32_t n = last - read_;
        if (!n || n > kPastFrames) break;                 // (> : an end before read_ cannot happen; never wrap past it)
        const uint32_t at = read_ % kPastFrames, room = (kRingBytes - writer_.status().buffered) / kFrameBytes;
        if (n > kPastFrames - at) n = kPastFrames - at;   // to the history's end, then from its start
        if (n > room) n = room;
        if (!n) break;
        const uint32_t taken = writer_.write_bytes(past_ + at * kFrameBytes, n * kFrameBytes);
        read_ += taken;
        if (taken < n) break;
    }
    if (state != kDone || read_ != end_) return false;
    state_ = kIdle;
    result = writer_.close();
    return true;
}

void Take::close_now() {
    if (state_ == kIdle) return;
    state_ = kIdle;
    writer_.close();
}

void Take::remember(const float *stereo, uint32_t frames) {
    const uint32_t head = head_;
    uint32_t done = 0;
    while (done < frames) {
        const uint32_t at = (head + done) % kPastFrames;
        uint32_t n = frames - done;
        if (n > kPastFrames - at) n = kPastFrames - at;
        enaga_float_to_pcm(stereo + 2 * done, past_ + at * kFrameBytes, pcm_, int(2 * n));
        done += n;
    }
    head_ = head + frames;   // published after the frames are in
}

void Take::process(const float *stereo, uint32_t frames, const enaga::clock::Tick *ticks, uint32_t tick_count,
                   bool running) {
    if (!past_) return;
    int bar_frame = -1;   // where a bar starts in this block
    for (uint32_t i = 0; i < tick_count && bar_frame < 0; i++)
        if (ticks[i].tick % kBar == 0 && ticks[i].frame < frames) bar_frame = int(ticks[i].frame);
    const uint32_t head = head_;
    // The past starts again with the transport, and when it jumps back (F1 + F5 restarts without stopping): a take
    // reaching back stays in whole bars of what played in order.
    bool again = running && !was_running_;
    for (uint32_t i = 0; i < tick_count; i++) {
        if (ticks[i].tick < last_tick_) again = true;
        last_tick_ = ticks[i].tick;
    }
    if (again) first_mark_ = mark_count_;
    was_running_ = running;

    // The history: while the transport runs, and the fade after it stops.
    uint32_t keep = frames;
    if (running) {
        tail_left_ = kTailFrames;
        if (bar_frame >= 0) {
            marks_[mark_count_ % kMarks] = head + uint32_t(bar_frame);
            mark_count_ = mark_count_ + 1;
        }
    } else {
        keep = tail_left_ < frames ? tail_left_ : frames;
        tail_left_ -= keep;
    }
    if (keep) remember(stereo, keep);

    switch (state_) {
    case kArmed:
        if (!running || bar_frame < 0) return;
        start_ = head + uint32_t(bar_frame);
        bars_ = 1;
        state_ = kRecording;
        return;
    case kRecording:
    case kEnding:
        if (!running) {   // the transport stopped: this block, the rest of the fade, then the end
            end_ = head + kTailFrames;
            state_ = kDone;
            return;
        }
        if (state_ == kEnding && bar_frame >= 0) {
            end_ = head + uint32_t(bar_frame);
            state_ = kDone;
            return;
        }
        if (bar_frame >= 0) bars_ = bars_ + 1;
        return;
    default:
        return;
    }
}

}  // namespace ceremony
