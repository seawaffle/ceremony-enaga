// ceremony's drawing vocabulary, on top of Enaga's Canvas: hairlines and rulers, rounded cells, ordered dither,
// a 3 x 5 data font for dense annotations, rounded 7 x 11 numerals for the values that matter, and the row slip
// that marks a trigger. Main context only.
#pragma once

#include <stdint.h>

#include <enaga/app.hpp>

namespace ceremony::gfx {

using enaga::Canvas;

void hline(Canvas &c, int x, int y, int w, int grey);
void vline(Canvas &c, int x, int y, int h, int grey);
void frame(Canvas &c, int x, int y, int w, int h, int grey);          // a 1-pixel outline
void round_rect(Canvas &c, int x, int y, int w, int h, int grey);     // filled, the corner pixels left out
void round_frame(Canvas &c, int x, int y, int w, int h, int grey);    // its outline
// A 4 x 4 ordered dither of `level` (0-1) in `grey` over what is there: a soft fill on a two-tone screen.
void dither(Canvas &c, int x, int y, int w, int h, float level, int grey);
bool dither_on(int x, int y, float level);
// A dotted line: one pixel every `gap`.
void dots(Canvas &c, int x, int y, int w, int gap, int grey);

// The 3 x 5 font: A-Z, 0-9 and . - + / : % < > x; 4 pixels a character. Returns the x after the text.
int tiny(Canvas &c, int x, int y, const char *text, int grey);
int tiny_width(const char *text);
// Rounded 7 x 11 numerals and . - + / x, proportional, with a one-pixel shadow in `shadow` (0: none).
int big(Canvas &c, int x, int y, const char *text, int grey, int shadow = 0);
int big_width(const char *text);

// Raises a pixel to `grey` if it is darker (a glow that never dims what it passes over).
inline void brighten(Canvas &c, int x, int y, int grey) {
    if (unsigned(x) < unsigned(Canvas::width) && unsigned(y) < unsigned(Canvas::height)) {
        uint8_t &p = c.data()[y * Canvas::width + x];
        if (p < grey) p = uint8_t(grey);
    }
}

// Moves rows y..y+h-1 by dx pixels (wrapping): the trace a trigger leaves.
void slip(Canvas &c, int y, int h, int dx);

// A small deterministic noise for textures that must not shimmer frame to frame.
inline uint32_t hash(uint32_t x) {
    x ^= x >> 16; x *= 0x7FEB352Du; x ^= x >> 15; x *= 0x846CA68Bu; x ^= x >> 16;
    return x;
}

}  // namespace ceremony::gfx
