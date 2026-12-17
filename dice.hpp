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

}  // namespace ceremony
