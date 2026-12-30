#include "project.hpp"


#include <enaga/bytes.hpp>
#include <enaga/string.h>

namespace ceremony {

namespace {

constexpr uint8_t kMagic[4] = {'C', 'R', 'M', 'Y'};
constexpr uint16_t kVersion = 2;

class Writer {
public:
    Writer(uint8_t *out, uint32_t max) : out_(out), max_(max) {}
    void u8(uint32_t v) { if (room(1)) out_[at_++] = uint8_t(v); }
    void u16(uint32_t v) { if (room(2)) { enaga::bytes::store_le16(out_ + at_, uint16_t(v)); at_ += 2; } }
    void u32(uint32_t v) { if (room(4)) { enaga::bytes::store_le32(out_ + at_, v); at_ += 4; } }
    void raw(const void *p, uint32_t n) { if (room(n)) { memcpy(out_ + at_, p, n); at_ += n; } }
    uint32_t size() const { return ok_ ? at_ : 0; }

private:
    bool room(uint32_t n) { ok_ = ok_ && at_ + n <= max_; return ok_; }
    uint8_t *out_;
    uint32_t max_, at_ = 0;
    bool ok_ = true;
};

class Reader {
public:
    Reader(const uint8_t *in, uint32_t n) : in_(in), n_(n) {}
    uint32_t u8() { return room(1) ? in_[at_++] : 0; }
    uint32_t u16() { if (!room(2)) return 0; uint32_t v = enaga::bytes::load_le16(in_ + at_); at_ += 2; return v; }
    uint32_t u32() { if (!room(4)) return 0; uint32_t v = enaga::bytes::load_le32(in_ + at_); at_ += 4; return v; }
    void raw(void *p, uint32_t n) { if (room(n)) { memcpy(p, in_ + at_, n); at_ += n; } }
    bool ok() const { return ok_; }
    uint32_t left() const { return ok_ ? n_ - at_ : 0; }

private:
    bool room(uint32_t n) { ok_ = ok_ && at_ + n <= n_; return ok_; }
    const uint8_t *in_;
    uint32_t n_, at_ = 0;
    bool ok_ = true;
};

struct Counts { uint32_t track, mod, global; };

void write_snapshot(Writer &w, const Snapshot &s) {
    w.u8(s.used);
    for (const TrackSnapshot &t : s.tracks) {
        for (int16_t v : t.values) w.u16(uint16_t(v));
        for (const auto &m : t.mods) for (int16_t v : m) w.u16(uint16_t(v));
        for (int8_t v : t.route) w.u8(uint8_t(v));
        for (int8_t v : t.depth) w.u8(uint8_t(v));
        w.u32(t.segment_start);
        w.u32(t.segment_end);
        w.u8(t.mute);
        w.u8(t.solo);
    }
}

// Reads a snapshot written with counts `c`; parameters the file lacks keep the defaults already in `s`.
void read_snapshot(Reader &r, Snapshot &s, const Counts &c) {
    s.used = r.u8() != 0;
    for (TrackSnapshot &t : s.tracks) {
        for (uint32_t p = 0; p < c.track; p++) { int16_t v = int16_t(r.u16()); if (p < kTrackParamCount) t.values[p] = v; }
        for (int m = 0; m < kMods; m++)
            for (uint32_t p = 0; p < c.mod; p++) { int16_t v = int16_t(r.u16()); if (p < kModParamCount) t.mods[m][p] = v; }
        for (uint32_t p = 0; p < c.track; p++) { int8_t v = int8_t(r.u8()); if (p < kTrackParamCount) t.route[p] = v; }
        for (uint32_t p = 0; p < c.track; p++) { int8_t v = int8_t(r.u8()); if (p < kTrackParamCount) t.depth[p] = v; }
        t.segment_start = r.u32();
        t.segment_end = r.u32();
        t.mute = uint8_t(r.u8());
        t.solo = uint8_t(r.u8());
    }
}

}  // namespace

void TrackSnapshot::clamp(uint32_t frames) {
    auto within = [](int v, const enaga::ui::Param &d) { return int16_t(v < d.min ? d.min : v > d.max ? d.max : v); };
    for (int p = 0; p < kTrackParamCount; p++) {
        values[p] = within(values[p], kTrackParams[p]);
        if (route[p] < 0 || route[p] >= kMods || !modulatable(p)) route[p] = -1;
        depth[p] = int8_t(depth[p] < -100 ? -100 : depth[p] > 100 ? 100 : depth[p]);
    }
    for (auto &m : mods)
        for (int p = 0; p < kModParamCount; p++) m[p] = within(m[p], kModParams[p]);
    if (frames) {
        if (segment_end > frames) segment_end = frames;
        if (segment_start >= segment_end) segment_start = segment_end > 0 ? segment_end - 1 : 0;
    }
}

void Snapshot::defaults() {
    used = false;
    for (TrackSnapshot &t : tracks) {
        for (int p = 0; p < kTrackParamCount; p++) {
            t.values[p] = int16_t(kTrackParams[p].initial);
            t.route[p] = -1;
            t.depth[p] = 0;
        }
        for (auto &m : t.mods)
            for (int p = 0; p < kModParamCount; p++) m[p] = int16_t(kModParams[p].initial);
        t.segment_start = t.segment_end = 0;
        t.mute = t.solo = 0;
    }
}

void Snapshot::capture(const Engine &engine) {
    used = true;
    const uint32_t before = engine.changes();
    for (int i = 0; i < kTracks; i++) {
        const TrackShared &sh = engine.track[i];
        TrackSnapshot &t = tracks[i];
        for (int p = 0; p < kTrackParamCount; p++) {
            t.values[p] = sh.values[p];
            t.route[p] = sh.route[p];
            t.depth[p] = sh.depth[p];
        }
        for (int m = 0; m < kMods; m++)
            for (int p = 0; p < kModParamCount; p++) t.mods[m][p] = sh.mods[m][p];
        t.segment_start = sh.segment_start;
        t.segment_end = sh.segment_end;
        t.mute = sh.mute;
        t.solo = sh.solo;
    }
    if (engine.changes() != before) capture(engine);   // a track changed under it: half of each, so again
}

uint32_t Project::write(uint8_t *out, uint32_t max) const {
    Writer w(out, max);
    w.raw(kMagic, 4);
    w.u16(kVersion);
    w.u16(kTrackParamCount);
    w.u16(kModParamCount);
    w.u16(kGlobalParamCount);
    w.u16(kScenes);
    w.u16(uint16_t(active_scene));
    w.raw(sample_path, sizeof sample_path);
    for (int16_t v : global) w.u16(uint16_t(v));
    write_snapshot(w, current);
    for (const Snapshot &s : scenes) write_snapshot(w, s);
    w.u32(sample_first);
    return w.size();
}

bool Project::read(const uint8_t *in, uint32_t bytes) {
    Reader r(in, bytes);
    uint8_t magic[4] = {};
    r.raw(magic, 4);
    if (memcmp(magic, kMagic, 4) != 0 || r.u16() != kVersion) return false;
    Counts c;
    c.track = r.u16();
    c.mod = r.u16();
    c.global = r.u16();
    const uint32_t scene_count = r.u16();
    int scene = int16_t(r.u16());
    r.raw(sample_path, sizeof sample_path);
    sample_path[sizeof sample_path - 1] = 0;
    for (int p = 0; p < kGlobalParamCount; p++) global[p] = int16_t(kGlobalParams[p].initial);
    for (uint32_t p = 0; p < c.global; p++) { int16_t v = int16_t(r.u16()); if (p < kGlobalParamCount) global[p] = v; }
    current.defaults();
    read_snapshot(r, current, c);
    for (Snapshot &s : scenes) s.defaults();
    for (uint32_t i = 0; i < scene_count; i++) {   // scenes past ours are read and dropped
        Snapshot spare;
        Snapshot &s = i < uint32_t(kScenes) ? scenes[i] : spare;
        read_snapshot(r, s, c);
    }
    active_scene = scene >= 0 && scene < kScenes ? scene : -1;
    sample_first = r.left() ? r.u32() : 0;   // a file from before it ends here; a few bytes more are a file cut short
    return r.ok();
}

}  // namespace ceremony
