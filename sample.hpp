// The master sample: a WAV file read from the card in the background and kept as 16-bit frames at the file's
// own rate (playback scales its speed by rate / 48 kHz, so nothing is resampled).
#pragma once

#include <stdint.h>

#include <enaga/files.hpp>

namespace ceremony {

struct Sample {
    int16_t *data = nullptr;      // interleaved, `channels` per frame
    uint32_t frames = 0;
    uint32_t channels = 0;        // 1 or 2
    uint32_t rate = 48000;
};

// Reads one WAV into a new Sample, in chunks, from the main context. poll() until done() or failed().
class SampleLoader {
public:
    static constexpr uint32_t kMaxSamples = 40u * 1024 * 1024;   // 80 MiB of int16: ~7 minutes of 48 kHz stereo

    // false if it could not open the file. A file too long to hold whole (more than kMaxSamples) gives a window of
    // it: from frame `first` (a project's; brought back inside the file), or anywhere in it, `roll` (any number,
    // a random one) choosing where.
    bool start(const char *path, uint32_t first = 0);
    bool start_anywhere(const char *path, uint32_t roll);
    bool busy() const { return state_ == reading_header || state_ == reading_data || state_ == waiting_for_room; }
    bool done() const { return state_ == finished; }
    bool failed() const { return state_ == error; }
    const char *error_text() const { return error_; }
    // No room on the heap for the frames: the load waits, the file still open, until the caller has freed what it
    // can (the sample playing, say) and calls retry(); if there is still no room, it fails (NOT ENOUGH MEMORY).
    bool waiting_room() const { return state_ == waiting_for_room; }
    void retry();
    // The file's whole length in frames, whether only a window of it was kept (more than kMaxSamples), and the
    // frame of the file the window starts at (0 for a file kept whole).
    uint32_t file_frames() const { return file_frames_; }
    bool truncated() const { return truncated_; }
    uint32_t first_frame() const { return first_; }
    void limit(uint32_t samples) { max_samples_ = samples; }   // for the tests: a long file without 80 MiB of one
    uint32_t progress_percent() const;
    // The result, once done(); the caller owns `data` from then on.
    Sample take();
    void cancel();

private:
    enum State { idle, reading_header, reading_data, waiting_for_room, finished, error };
    bool open(const char *path);
    void allocate();
    void header_read(int32_t result);
    void chunk_read(int32_t result);
    void fail(const char *why);
    void next_chunk();

    static constexpr uint32_t kChunk = 64 * 1024;
    State state_ = idle;
    enaga::files::File file_;
    uint8_t *buffer_ = nullptr;
    Sample sample_;
    uint32_t file_channels_ = 0, bytes_per_sample_ = 0, encoding_ = 0;
    uint32_t frames_read_ = 0, file_frames_ = 0, data_offset_ = 0;
    uint32_t max_samples_ = kMaxSamples, first_ = 0, roll_ = 0;
    bool truncated_ = false, anywhere_ = false;
    const char *error_ = "";
};

}  // namespace ceremony
