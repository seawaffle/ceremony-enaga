// What a scene or a project holds, and the project file: the sample's path, the project parameters, the current
// state of the tracks and the sixteen scenes. The file stores how many parameters of each kind it was written
// with, so a later version with more parameters still reads it (the new ones take their defaults). What was added
// since goes after the scenes, where a version before it stops reading: sample_first (absent: 0).
#pragma once

#include <stdint.h>

#include "engine.hpp"

namespace ceremony {

constexpr int kScenes = 16;               // STEP 1-16

struct TrackSnapshot {
    int16_t values[kTrackParamCount];
    int16_t mods[kMods][kModParamCount];
    int8_t route[kTrackParamCount];
    int8_t depth[kTrackParamCount];
    uint32_t segment_start, segment_end;
    uint8_t mute, solo;

    // Every value inside its range, the segment inside a sample of `frames` (0: none loaded, left as it is).
    void clamp(uint32_t frames);
};

struct Snapshot {
    bool used = false;
    TrackSnapshot tracks[kTracks];

    void capture(const Engine &engine);
    void defaults();
};

struct Project {
    char sample_path[256] = {};
    uint32_t sample_first = 0;            // of a sample too long to hold whole: the file's frame the window starts at
    int16_t global[kGlobalParamCount];
    Snapshot current;
    Snapshot scenes[kScenes];
    int active_scene = -1;

    static constexpr uint32_t kMaxBytes = 64 * 1024;
    // To / from file bytes: the size written, or 0; whether the bytes were a project.
    uint32_t write(uint8_t *out, uint32_t max) const;
    bool read(const uint8_t *in, uint32_t bytes);
};

}  // namespace ceremony
