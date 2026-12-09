#include "gfx.hpp"

namespace ceremony::gfx {

namespace {

constexpr int W = Canvas::width, H = Canvas::height;

inline void put(Canvas &c, int x, int y, int grey) {
    if (unsigned(x) < unsigned(W) && unsigned(y) < unsigned(H)) c.data()[y * W + x] = uint8_t(grey);
}

// 3 x 5 glyphs, rows top to bottom, '#' lit.
struct Tiny {
    char ch;
    const char *rows;   // 15 characters: five rows of three
};
constexpr Tiny kTiny[] = {
    {'0', "####.##.##.####"},
    {'1', ".#.##..#..#.###"},
    {'2', "###..#####..###"},
    {'3', "###..#.##..####"},
    {'4', "#.##.####..#..#"},
    {'5', "####..###..####"},
    {'6', "####..####.####"},
    {'7', "###..#.#..#..#."},
    {'8', "####.#####.####"},
    {'9', "####.####..####"},
    {'A', ".#.#.#####.##.#"},
    {'B', "##.#.###.#.###."},
    {'C', ".###..#..#...##"},
    {'D', "##.#.##.##.###."},
    {'E', "####..##.#..###"},
    {'F', "####..##.#..#.."},
    {'G', ".###..#.##.#.##"},
    {'H', "#.##.#####.##.#"},
    {'I', "###.#..#..#.###"},
    {'J', "..#..#..##.#.#."},
    {'K', "#.##.###.#.##.#"},
    {'L', "#..#..#..#..###"},
    {'M', "#.########.##.#"},
    {'N', "##.#.##.##.##.#"},
    {'O', ".#.#.##.##.#.#."},
    {'P', "##.#.###.#..#.."},
    {'Q', ".#.#.##.###..##"},
    {'R', "##.#.###.#.##.#"},
    {'S', ".###...#...###."},
    {'T', "###.#..#..#..#."},
    {'U', "#.##.##.##.####"},
    {'V', "#.##.##.##.#.#."},
    {'W', "#.##.########.#"},
    {'X', "#.##.#.#.#.##.#"},
    {'Y', "#.##.#.#..#..#."},
    {'Z', "###..#.#.#..###"},
    {'.', ".............#."},
    {'-', "......###......"},
    {'+', "....#.###.#...."},
    {'/', "..#..#.#.#..#.."},
    {':', "....#.....#...."},
    {'%', "#.#..#.#.#..#.#"},
    {'<', "..#.#.#...#...#"},
    {'>', "#...#...#.#.#.."},
    {'x', "...#.#.#.#.#..."},
    {'\'', ".#..#.........."},
};

const char *tiny_rows(char ch) {
    if (ch >= 'a' && ch <= 'z' && ch != 'x') ch = char(ch - 'a' + 'A');
    for (const Tiny &t : kTiny)
        if (t.ch == ch) return t.rows;
    return nullptr;
}

// Rounded 7 x 11 numerals; narrower glyphs pad their rows with nothing past their width.
struct Big {
    char ch;
    int w;
    const char *rows[11];
};
constexpr Big kBig[] = {
    {'0', 7, {".#####.", "##...##", "##...##", "##...##", "##...##", "##...##", "##...##", "##...##", "##...##",
              "##...##", ".#####."}},
    {'1', 6, {"..##..", ".###..", "####..", "..##..", "..##..", "..##..", "..##..", "..##..", "..##..", "..##..",
              "######"}},
    {'2', 7, {".#####.", "##...##", ".....##", ".....##", "....##.", "...##..", "..##...", ".##....", "##.....",
              "##.....", "#######"}},
    {'3', 7, {".#####.", "##...##", ".....##", ".....##", "..####.", ".....##", ".....##", ".....##", ".....##",
              "##...##", ".#####."}},
    {'4', 7, {"....##.", "...###.", "..####.", ".##.##.", "##..##.", "##..##.", "#######", "....##.", "....##.",
              "....##.", "....##."}},
    {'5', 7, {"#######", "##.....", "##.....", "######.", ".....##", ".....##", ".....##", ".....##", ".....##",
              "##...##", ".#####."}},
    {'6', 7, {"..####.", ".##....", "##.....", "##.....", "######.", "##...##", "##...##", "##...##", "##...##",
              "##...##", ".#####."}},
    {'7', 7, {"#######", ".....##", ".....##", "....##.", "....##.", "...##..", "...##..", "..##...", "..##...",
              "..##...", "..##..."}},
    {'8', 7, {".#####.", "##...##", "##...##", "##...##", ".#####.", "##...##", "##...##", "##...##", "##...##",
              "##...##", ".#####."}},
    {'9', 7, {".#####.", "##...##", "##...##", "##...##", "##...##", ".######", ".....##", ".....##", ".....##",
              "....##.", ".####.."}},
    {'.', 2, {"..", "..", "..", "..", "..", "..", "..", "..", "..", "##", "##"}},
    {'-', 5, {".....", ".....", ".....", ".....", ".....", "#####", ".....", ".....", ".....", ".....", "....."}},
    {'+', 6, {"......", "......", "......", "..##..", "..##..", "######", "..##..", "..##..", "......", "......",
              "......"}},
    {'/', 5, {"....#", "....#", "...##", "...#.", "..##.", "..#..", ".##..", ".#...", "##...", "#....", "#...."}},
    {'x', 5, {".....", ".....", ".....", ".....", "##.##", ".###.", "..#..", ".###.", "##.##", ".....", "....."}},
    {' ', 3, {"...", "...", "...", "...", "...", "...", "...", "...", "...", "...", "..."}},
};

const Big *big_glyph(char ch) {
    for (const Big &b : kBig)
        if (b.ch == ch) return &b;
    return nullptr;
}

constexpr uint8_t kBayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

}  // namespace

void hline(Canvas &c, int x, int y, int w, int grey) { for (int i = 0; i < w; i++) put(c, x + i, y, grey); }
void vline(Canvas &c, int x, int y, int h, int grey) { for (int i = 0; i < h; i++) put(c, x, y + i, grey); }

void frame(Canvas &c, int x, int y, int w, int h, int grey) {
    hline(c, x, y, w, grey);
    hline(c, x, y + h - 1, w, grey);
    vline(c, x, y, h, grey);
    vline(c, x + w - 1, y, h, grey);
}

void round_rect(Canvas &c, int x, int y, int w, int h, int grey) {
    for (int j = 0; j < h; j++) {
        const bool edge = j == 0 || j == h - 1;
        for (int i = edge ? 1 : 0; i < (edge ? w - 1 : w); i++) put(c, x + i, y + j, grey);
    }
}

void round_frame(Canvas &c, int x, int y, int w, int h, int grey) {
    hline(c, x + 1, y, w - 2, grey);
    hline(c, x + 1, y + h - 1, w - 2, grey);
    vline(c, x, y + 1, h - 2, grey);
    vline(c, x + w - 1, y + 1, h - 2, grey);
}

bool dither_on(int x, int y, float level) { return level * 16.0f > float(kBayer[y & 3][x & 3]) + 0.5f; }

void dither(Canvas &c, int x, int y, int w, int h, float level, int grey) {
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++)
            if (dither_on(i, j, level)) put(c, i, j, grey);
}

void dots(Canvas &c, int x, int y, int w, int gap, int grey) {
    for (int i = 0; i < w; i += gap) put(c, x + i, y, grey);
}

int tiny(Canvas &c, int x, int y, const char *text, int grey) {
    for (; *text; text++, x += 4) {
        const char *rows = tiny_rows(*text);
        if (!rows) continue;   // space, or a character it lacks
        for (int j = 0; j < 5; j++)
            for (int i = 0; i < 3; i++)
                if (rows[j * 3 + i] == '#') put(c, x + i, y + j, grey);
    }
    return x;
}

int tiny_width(const char *text) {
    int n = 0;
    while (text[n]) n++;
    return n ? n * 4 - 1 : 0;
}

int big(Canvas &c, int x, int y, const char *text, int grey, int shadow) {
    for (; *text; text++) {
        const Big *g = big_glyph(*text);
        if (!g) continue;
        for (int pass = shadow ? 0 : 1; pass < 2; pass++) {
            const int o = pass == 0 ? 1 : 0, colour = pass == 0 ? shadow : grey;
            for (int j = 0; j < 11; j++)
                for (int i = 0; i < g->w; i++)
                    if (g->rows[j][i] == '#') put(c, x + i + o, y + j + o, colour);
        }
        x += g->w + 2;
    }
    return x;
}

int big_width(const char *text) {
    int w = 0;
    for (; *text; text++)
        if (const Big *g = big_glyph(*text)) w += g->w + 2;
    return w ? w - 2 : 0;
}

void slip(Canvas &c, int y, int h, int dx) {
    dx = ((dx % W) + W) % W;
    if (!dx) return;
    uint8_t row[W];
    for (int j = y; j < y + h; j++) {
        if (unsigned(j) >= unsigned(H)) continue;
        uint8_t *p = c.data() + j * W;
        for (int i = 0; i < W; i++) row[(i + dx) % W] = p[i];
        for (int i = 0; i < W; i++) p[i] = row[i];
    }
}

}  // namespace ceremony::gfx
