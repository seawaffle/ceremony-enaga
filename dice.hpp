// The big roll (F1 + CLR on OVERVIEW): every setting of a track at once. Rolled evenly, most tracks would be filtered,
// crushed, driven and drenched all together; so each starts plain and picks up an oddity here and there. The odds are
// the tables at the top of dice.cpp, to be tuned by ear.
#pragma once

#include <enaga/dsp.hpp>

#include "project.hpp"

namespace ceremony {

// Rolls track t's sound, pattern and modulators. Left alone: its segment, MODE and DIVISION (roll them first: OK's
// dice), its LEVEL, mute and solo. `sequences`: a bit for each track in sequence mode, whose triggers a modulator may
// now and then be rolled to follow. `scratch` is written over (the noise the pattern is chosen from). Main context.
void roll_track(TrackSnapshot &s, int t, enaga::dsp::Random &random, PerlinGrid &scratch, uint32_t sequences);

// MUTATE (OVERVIEW's knob D, under 100 %): track t moved from where it is by `strength` (0-1): which settings change
// grows with it, and how far (pan, cutoff, the insert's knobs, the modulators that move something); from about 20 %
// the pattern to a nearby window with a few hits different, the segment along by a part of its length and SPEED by
// a detune or an interval; from 50 % now and then DIVISION, the insert's type and, seldom, MODE. LEVEL, mute and solo
// are left alone. False if nothing changed. `frames`: the sample's. `scratch` as roll_track's.
bool mutate_track(TrackSnapshot &s, int t, float strength, uint32_t frames, enaga::dsp::Random &random,
                  PerlinGrid &scratch);

}  // namespace ceremony
