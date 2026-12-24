#pragma once
// The fonts and menu pictures of the game itself, read from the console's memory while the game runs, for the quick menu
// (host/quickmenu.cpp). Nothing of them is in this repository or written to a file: without the game there are none, and the menu then
// uses its own pixel font. Known for Ben 10: Protector of Earth (SLUS_216.61).
#include <cstdint>
#include <string>
#include <vector>

namespace gameart {

struct Image {
    int w = 0, h = 0;
    std::vector<std::uint32_t> px;  // straight RGBA, red in the low byte
    bool empty() const { return px.empty(); }
};

struct Glyph {
    int code = 0;
    float advance = 0;  // to the next letter
    Image image;        // the right way up
    int left = 0, right = 0, top = 0, bottom = 0;  // the box of the letter's bright pixels (without its shadow); right and bottom are past the end
};

struct Font {
    int line = 0;
    std::vector<Glyph> glyphs;
    const Glyph *find(int code) const;
};

struct Art {
    Font text, title;  // the Options screen's lines and its heading
    Image frame;       // the upper left corner of the pause menu's frame, 64 x 64
    Image hero;        // the picture at the left of the Options screen
    Image backdrop;    // the menus' background
    bool fonts() const { return !text.glyphs.empty() && !title.glyphs.empty(); }
};

const Art &art();
void look();  // reads what is still missing; what was found once is kept

}  // namespace gameart
