#include "sample.hpp"

#include <new>

#include <enaga/app.hpp>
#include <enaga/bytes.hpp>
#include <enaga/dsp/math.h>
#include <enaga/wav.hpp>

namespace ceremony {

namespace {

// One sample of the file's encoding at p, as a 16-bit value.
int16_t convert(const uint8_t *p, uint32_t bytes, uint32_t encoding) {
    if (encoding == enaga::wav::floating) {
        float f = enaga_bits_float(enaga::bytes::load_le32(p));
        f = f > 1.0f ? 1.0f : f < -1.0f ? -1.0f : f;
        return int16_t(f * 32767.0f);
    }
    switch (bytes) {
    case 1: return int16_t((int(p[0]) - 128) << 8);
    case 2: return int16_t(enaga::bytes::load_le16(p));
    case 3: return int16_t(uint16_t(p[1] | p[2] << 8));
    default: return int16_t(uint16_t(p[2] | p[3] << 8));
    }
}

}  // namespace

bool SampleLoader::start(const char *path, uint32_t first) {
    cancel();
    first_ = first;
    anywhere_ = false;
    return open(path);
}

bool SampleLoader::start_anywhere(const char *path, uint32_t roll) {
    cancel();
    roll_ = roll;
    anywhere_ = true;
    return open(path);
}

bool SampleLoader::open(const char *path) {
    file_frames_ = 0;
    truncated_ = false;
    if (!buffer_) buffer_ = new (std::nothrow) uint8_t[kChunk];
    if (!buffer_) { fail("NOT ENOUGH MEMORY"); return false; }
    if (file_.open(path, ENAGA_FILE_READ) < 0) { fail("CANNOT OPEN"); return false; }
    state_ = reading_header;
    if (file_.read<&SampleLoader::header_read>(buffer_, kChunk, this) < 0) { fail("READ ERROR"); return false; }
    return true;
}

void SampleLoader::cancel() {
    file_.close();      // pending requests end with CANCELLED; the callbacks check the state
    delete[] sample_.data;
    sample_ = Sample{};
    state_ = idle;
}

void SampleLoader::fail(const char *why) {
    file_.close();
    delete[] sample_.data;
    sample_ = Sample{};
    error_ = why;
    state_ = error;
}

void SampleLoader::header_read(int32_t result) {
    if (state_ != reading_header) return;
    if (result <= 0) { fail("READ ERROR"); return; }
    enaga::wav::Format format;
    if (!enaga::wav::parse(buffer_, uint32_t(result), format)) { fail("NOT A WAV"); return; }
    uint32_t data_bytes = format.data_bytes;
    uint32_t file_size = uint32_t(file_.size());
    if (data_bytes == 0 || format.data_offset + data_bytes > file_size) data_bytes = file_size - format.data_offset;
    file_channels_ = format.channels;
    bytes_per_sample_ = format.bits / 8u;
    encoding_ = format.encoding;
    uint32_t frame_bytes = format.frame_bytes();
    if (frame_bytes == 0) { fail("BAD FORMAT"); return; }
    uint32_t frames = data_bytes / frame_bytes;
    sample_.channels = file_channels_ >= 2 ? 2 : 1;
    file_frames_ = frames;
    const uint32_t room = max_samples_ / sample_.channels;
    truncated_ = frames > room;
    if (truncated_) {   // a window of it: the place asked for, or any (a file of 2 GiB or more: of its first 2 GiB)
        const uint32_t spare = frames - room;
        first_ = anywhere_ ? roll_ % (spare + 1) : first_ > spare ? spare : first_;
        frames = room;
    } else {
        first_ = 0;
    }
    if (frames < 64) { fail("TOO SHORT"); return; }
    sample_.frames = frames;
    sample_.rate = format.rate;
    data_offset_ = format.data_offset;
    allocate();
}

// nothrow: the previous sample is still held until the engine lets go of it, and a plain new that finds no room
// stops the app. Without room the load waits for retry().
void SampleLoader::allocate() {
    sample_.data = new (std::nothrow) int16_t[sample_.frames * sample_.channels];
    if (!sample_.data) { state_ = waiting_for_room; return; }
    frames_read_ = 0;
    if (file_.seek(data_offset_ + first_ * file_channels_ * bytes_per_sample_) < 0) { fail("SEEK ERROR"); return; }
    state_ = reading_data;
    next_chunk();
}

void SampleLoader::retry() {
    if (state_ != waiting_for_room) return;
    allocate();
    if (state_ == waiting_for_room) fail("NOT ENOUGH MEMORY");
}

void SampleLoader::next_chunk() {
    uint32_t frame_bytes = file_channels_ * bytes_per_sample_;
    uint32_t frames = kChunk / frame_bytes;
    if (frames > sample_.frames - frames_read_) frames = sample_.frames - frames_read_;
    if (file_.read<&SampleLoader::chunk_read>(buffer_, frames * frame_bytes, this) < 0) fail("READ ERROR");
}

void SampleLoader::chunk_read(int32_t result) {
    if (state_ != reading_data) return;
    if (result <= 0) { fail("READ ERROR"); return; }
    uint32_t frame_bytes = file_channels_ * bytes_per_sample_;
    uint32_t frames = uint32_t(result) / frame_bytes;
    int16_t *out = sample_.data + frames_read_ * sample_.channels;
    const uint8_t *in = buffer_;
    for (uint32_t i = 0; i < frames; i++, in += frame_bytes) {
        *out++ = convert(in, bytes_per_sample_, encoding_);
        if (sample_.channels == 2) *out++ = convert(in + bytes_per_sample_, bytes_per_sample_, encoding_);
    }
    frames_read_ += frames;
    if (frames_read_ >= sample_.frames || frames == 0) {
        sample_.frames = frames_read_;
        file_.close();
        state_ = sample_.frames >= 64 ? finished : error;
        if (state_ == error) { error_ = "TOO SHORT"; delete[] sample_.data; sample_ = Sample{}; }
        return;
    }
    next_chunk();
}

uint32_t SampleLoader::progress_percent() const {
    if (state_ != reading_data || sample_.frames == 0) return state_ == finished ? 100 : 0;
    return uint32_t(float(frames_read_) * 100.0f / float(sample_.frames));
}

Sample SampleLoader::take() {
    Sample s = sample_;
    sample_ = Sample{};
    state_ = idle;
    return s;
}

}  // namespace ceremony
