#include "quickmenu.hpp"

#include "gameart.hpp"

#include <algorithm>
#include <cmath>
#include <map>

namespace quickmenu {
namespace {

// The font: 5 x 8 pixels per letter, printable ASCII (32 to 126), drawn for this project (no font file, no licence to carry). One letter a
// line, its 8 rows from the top separated by spaces, '#' a lit pixel. Capitals and digits use rows 0 to 6; row 7 is for the tails of
// g, j, p, q, y and the comma.
constexpr const char *kFont[95] = {
    "..... ..... ..... ..... ..... ..... ..... .....",  // space
    "..#.. ..#.. ..#.. ..#.. ..#.. ..... ..#.. .....",  // !
    ".#.#. .#.#. ..... ..... ..... ..... ..... .....",  // "
    ".#.#. .#.#. ##### .#.#. ##### .#.#. .#.#. .....",  // #
    "..#.. .#### #.#.. .###. ..#.# ####. ..#.. .....",  // $
    "##... ##..# ...#. ..#.. .#... #..## ...## .....",  // %
    ".##.. #..#. #.#.. .#... #.#.# #..#. .##.# .....",  // &
    "..#.. ..#.. ..... ..... ..... ..... ..... .....",  // '
    "...#. ..#.. .#... .#... .#... ..#.. ...#. .....",  // (
    ".#... ..#.. ...#. ...#. ...#. ..#.. .#... .....",  // )
    "..... ..#.. #.#.# .###. #.#.# ..#.. ..... .....",  // *
    "..... ..#.. ..#.. ##### ..#.. ..#.. ..... .....",  // +
    "..... ..... ..... ..... ..... .##.. ..#.. .#...",  // ,
    "..... ..... ..... ##### ..... ..... ..... .....",  // -
    "..... ..... ..... ..... ..... .##.. .##.. .....",  // .
    "..... ....# ...#. ..#.. .#... #.... ..... .....",  // /
    ".###. #...# #..## #.#.# ##..# #...# .###. .....",  // 0
    "..#.. .##.. ..#.. ..#.. ..#.. ..#.. .###. .....",  // 1
    ".###. #...# ....# ...#. ..#.. .#... ##### .....",  // 2
    "##### ...#. ..#.. ...#. ....# #...# .###. .....",  // 3
    "...#. ..##. .#.#. #..#. ##### ...#. ...#. .....",  // 4
    "##### #.... ####. ....# ....# #...# .###. .....",  // 5
    "..##. .#... #.... ####. #...# #...# .###. .....",  // 6
    "##### ....# ...#. ..#.. .#... .#... .#... .....",  // 7
    ".###. #...# #...# .###. #...# #...# .###. .....",  // 8
    ".###. #...# #...# .#### ....# ...#. .##.. .....",  // 9
    "..... .##.. .##.. ..... .##.. .##.. ..... .....",  // :
    "..... .##.. .##.. ..... .##.. ..#.. .#... .....",  // ;
    "...#. ..#.. .#... #.... .#... ..#.. ...#. .....",  // <
    "..... ..... ##### ..... ##### ..... ..... .....",  // =
    ".#... ..#.. ...#. ....# ...#. ..#.. .#... .....",  // >
    ".###. #...# ....# ...#. ..#.. ..... ..#.. .....",  // ?
    ".###. #...# ....# .##.# #.#.# #.#.# .###. .....",  // @
    ".###. #...# #...# ##### #...# #...# #...# .....",  // A
    "####. #...# #...# ####. #...# #...# ####. .....",  // B
    ".###. #...# #.... #.... #.... #...# .###. .....",  // C
    "####. #...# #...# #...# #...# #...# ####. .....",  // D
    "##### #.... #.... ####. #.... #.... ##### .....",  // E
    "##### #.... #.... ####. #.... #.... #.... .....",  // F
    ".###. #...# #.... #.### #...# #...# .#### .....",  // G
    "#...# #...# #...# ##### #...# #...# #...# .....",  // H
    ".###. ..#.. ..#.. ..#.. ..#.. ..#.. .###. .....",  // I
    "..### ...#. ...#. ...#. ...#. #..#. .##.. .....",  // J
    "#...# #..#. #.#.. ##... #.#.. #..#. #...# .....",  // K
    "#.... #.... #.... #.... #.... #.... ##### .....",  // L
    "#...# ##.## #.#.# #.#.# #...# #...# #...# .....",  // M
    "#...# #...# ##..# #.#.# #..## #...# #...# .....",  // N
    ".###. #...# #...# #...# #...# #...# .###. .....",  // O
    "####. #...# #...# ####. #.... #.... #.... .....",  // P
    ".###. #...# #...# #...# #.#.# #..#. .##.# .....",  // Q
    "####. #...# #...# ####. #.#.. #..#. #...# .....",  // R
    ".#### #.... #.... .###. ....# ....# ####. .....",  // S
    "##### ..#.. ..#.. ..#.. ..#.. ..#.. ..#.. .....",  // T
    "#...# #...# #...# #...# #...# #...# .###. .....",  // U
    "#...# #...# #...# #...# #...# .#.#. ..#.. .....",  // V
    "#...# #...# #...# #.#.# #.#.# #.#.# .#.#. .....",  // W
    "#...# #...# .#.#. ..#.. .#.#. #...# #...# .....",  // X
    "#...# #...# .#.#. ..#.. ..#.. ..#.. ..#.. .....",  // Y
    "##### ....# ...#. ..#.. .#... #.... ##### .....",  // Z
    ".###. .#... .#... .#... .#... .#... .###. .....",  // [
    "..... #.... .#... ..#.. ...#. ....# ..... .....",  // backslash
    ".###. ...#. ...#. ...#. ...#. ...#. .###. .....",  // ]
    "..#.. .#.#. #...# ..... ..... ..... ..... .....",  // ^
    "..... ..... ..... ..... ..... ..... ##### .....",  // _
    ".#... ..#.. ..... ..... ..... ..... ..... .....",  // `
    "..... ..... .###. ....# .#### #...# .#### .....",  // a
    "#.... #.... #.##. ##..# #...# #...# ####. .....",  // b
    "..... ..... .###. #.... #.... #...# .###. .....",  // c
    "....# ....# .##.# #..## #...# #...# .#### .....",  // d
    "..... ..... .###. #...# ##### #.... .###. .....",  // e
    "..##. .#..# .#... ###.. .#... .#... .#... .....",  // f
    "..... ..... .#### #...# #...# .#### ....# .###.",  // g
    "#.... #.... #.##. ##..# #...# #...# #...# .....",  // h
    "..#.. ..... .##.. ..#.. ..#.. ..#.. .###. .....",  // i
    "...#. ..... ..##. ...#. ...#. ...#. #..#. .##..",  // j
    "#.... #.... #..#. #.#.. ##... #.#.. #..#. .....",  // k
    ".##.. ..#.. ..#.. ..#.. ..#.. ..#.. .###. .....",  // l
    "..... ..... ##.#. #.#.# #.#.# #.#.# #.#.# .....",  // m
    "..... ..... #.##. ##..# #...# #...# #...# .....",  // n
    "..... ..... .###. #...# #...# #...# .###. .....",  // o
    "..... ..... ####. #...# #...# ####. #.... #....",  // p
    "..... ..... .#### #...# #...# .#### ....# ....#",  // q
    "..... ..... #.##. ##..# #.... #.... #.... .....",  // r
    "..... ..... .###. #.... .###. ....# ####. .....",  // s
    ".#... .#... ###.. .#... .#... .#..# ..##. .....",  // t
    "..... ..... #...# #...# #...# #..## .##.# .....",  // u
    "..... ..... #...# #...# #...# .#.#. ..#.. .....",  // v
    "..... ..... #...# #...# #.#.# #.#.# .#.#. .....",  // w
    "..... ..... #...# .#.#. ..#.. .#.#. #...# .....",  // x
    "..... ..... #...# #...# #...# .#### ....# .###.",  // y
    "..... ..... ##### ...#. ..#.. .#... ##### .....",  // z
    "...#. ..#.. ..#.. .#... ..#.. ..#.. ...#. .....",  // {
    "..#.. ..#.. ..#.. ..#.. ..#.. ..#.. ..#.. .....",  // |
    ".#... ..#.. ..#.. ...#. ..#.. ..#.. .#... .....",  // }
    "..... ..... .#... #.#.# ...#. ..... ..... .....",  // ~
};

using gameart::Glyph;
using gameart::Image;

constexpr std::uint32_t rgba(int r, int g, int b, int a) {
    return static_cast<std::uint32_t>(r) | static_cast<std::uint32_t>(g) << 8 | static_cast<std::uint32_t>(b) << 16 | static_cast<std::uint32_t>(a) << 24;
}
constexpr std::uint32_t kWhite = rgba(255, 255, 255, 255), kYellow = rgba(255, 255, 0, 255);  // as in the game: yellow is the chosen line
constexpr std::uint32_t kGreen = rgba(70, 204, 54, 255), kPanel = rgba(4, 22, 14, 235);

// The game's screen is 640 x 448, shown 4:3; everything below is in its units.
constexpr float kScreenW = 640, kScreenH = 448;
constexpr float kMiddle = 12.5f;  // the middle of a line's letters, from the top of the line
constexpr char kCrossIcon = '\x01', kTriangleIcon = '\x02';  // the game's fonts have the console's buttons at the control codes

struct Accent {
    int code;
    char base, mark;
};
// The game's fonts have no accented letters: they are put together from the letter and the font's own marks (' is a turned `)
constexpr Accent kAccents[] = {{0xE1, 'a', '\''}, {0xE0, 'a', '`'}, {0xE2, 'a', '^'}, {0xE3, 'a', '~'}, {0xE7, 'c', ','}, {0xE9, 'e', '\''}, {0xEA, 'e', '^'},
                               {0xED, 'i', '\''}, {0xF3, 'o', '\''}, {0xF4, 'o', '^'}, {0xF5, 'o', '~'}, {0xFA, 'u', '\''}, {0xC1, 'A', '\''}, {0xC3, 'A', '~'},
                               {0xC7, 'C', ','}, {0xC9, 'E', '\''}, {0xD3, 'O', '\''}, {0xDA, 'U', '\''}};

int next_code(const std::string &t, std::size_t &i) {
    const unsigned char c = static_cast<unsigned char>(t[i++]);
    if (c < 0x80 || i >= t.size()) return c;
    return (c & 0x1F) << 6 | (static_cast<unsigned char>(t[i++]) & 0x3F);  // two bytes are enough for Portuguese
}

void over(std::uint32_t &to, std::uint32_t c, std::uint32_t alpha) {  // straight alpha over straight alpha
    if (!alpha) return;
    const std::uint32_t below = (to >> 24) * (255 - alpha) / 255, all = alpha + below;
    std::uint32_t out = all << 24;
    for (int s = 0; s < 24; s += 8) out |= ((c >> s & 0xFF) * alpha + (to >> s & 0xFF) * below) / all << s;
    to = out;
}

Glyph compose(const gameart::Font &font, const Accent &a) {
    const Glyph *base = font.find(a.base), *mark = font.find(a.mark == '\'' ? '`' : a.mark), *small = font.find('o');
    if (!base) return {};
    Glyph out = *base;
    if (!mark || !small || mark->right <= mark->left) return out;
    Image &image = out.image;
    int top = out.top;
    if (a.base == 'i') {  // the accent stands in place of the dot
        top = small->top;
        for (int y = 0; y < top; ++y) std::fill_n(image.px.begin() + static_cast<std::ptrdiff_t>(y) * image.w, image.w, 0u);
    }
    const int w = mark->right - mark->left, h = mark->bottom - mark->top;
    const int x0 = (out.left + out.right - w) / 2, y0 = a.mark == ',' ? out.bottom - 1 : std::max(0, top - h - 1);
    for (int y = -1; y <= h; ++y)
        for (int x = -1; x <= w; ++x) {
            const int from_x = mark->left + (a.mark == '\'' ? w - 1 - x : x), from_y = mark->top + y, to_x = x0 + x, to_y = y0 + y;
            if (from_x < 0 || from_y < 0 || from_x >= mark->image.w || from_y >= mark->image.h || to_x < 0 || to_y < 0 || to_x >= image.w || to_y >= image.h) continue;
            const std::uint32_t c = mark->image.px[static_cast<std::size_t>(from_y) * mark->image.w + from_x];
            over(image.px[static_cast<std::size_t>(to_y) * image.w + to_x], c, c >> 24);
        }
    return out;
}

const Glyph *letter(const gameart::Font &font, int code) {
    if (const Glyph *g = font.find(code)) return g;
    for (const Accent &a : kAccents) {
        if (a.code != code) continue;
        static std::map<std::pair<const gameart::Font *, int>, Glyph> made;
        auto it = made.find({&font, code});
        if (it == made.end()) it = made.emplace(std::pair{&font, code}, compose(font, a)).first;
        return &it->second;
    }
    return font.find('?');
}

// Draws in the units of the game's screen onto a picture of kx x ky pixels a unit.
struct Canvas {
    Picture &p;
    float kx, ky;

    void rect(float x, float y, float w, float h, std::uint32_t color) {
        const int x0 = std::max(0, static_cast<int>(std::lround(x * kx))), y0 = std::max(0, static_cast<int>(std::lround(y * ky)));
        const int x1 = std::min(p.width, std::max(x0 + 1, static_cast<int>(std::lround((x + w) * kx)))), y1 = std::min(p.height, std::max(y0 + 1, static_cast<int>(std::lround((y + h) * ky))));
        for (int j = y0; j < y1; ++j)
            for (int i = x0; i < x1; ++i) over(p.rgba[static_cast<std::size_t>(j) * p.width + i], color, color >> 24);
    }

    // the part sx, sy, sw, sh of a picture, smoothly enlarged, its colours multiplied by `tint`
    void image(const Image &im, float sx, float sy, float sw, float sh, float x, float y, float w, float h, std::uint32_t tint = kWhite) {
        const int x0 = std::max(0, static_cast<int>(std::lround(x * kx))), y0 = std::max(0, static_cast<int>(std::lround(y * ky)));
        const int x1 = std::min(p.width, static_cast<int>(std::lround((x + w) * kx))), y1 = std::min(p.height, static_cast<int>(std::lround((y + h) * ky)));
        const float step_x = sw / (w * kx), step_y = sh / (h * ky);
        for (int j = y0; j < y1; ++j) {
            const float v = std::clamp(sy + (static_cast<float>(j) + 0.5f - y * ky) * step_y - 0.5f, 0.0f, static_cast<float>(im.h - 1));
            const int v0 = static_cast<int>(v), v1 = std::min(v0 + 1, im.h - 1), fv = static_cast<int>((v - static_cast<float>(v0)) * 256);
            for (int i = x0; i < x1; ++i) {
                const float u = std::clamp(sx + (static_cast<float>(i) + 0.5f - x * kx) * step_x - 0.5f, 0.0f, static_cast<float>(im.w - 1));
                const int u0 = static_cast<int>(u), u1 = std::min(u0 + 1, im.w - 1), fu = static_cast<int>((u - static_cast<float>(u0)) * 256);
                const std::uint32_t c[4] = {im.px[static_cast<std::size_t>(v0) * im.w + u0], im.px[static_cast<std::size_t>(v0) * im.w + u1],
                                            im.px[static_cast<std::size_t>(v1) * im.w + u0], im.px[static_cast<std::size_t>(v1) * im.w + u1]};
                const std::uint32_t weight[4] = {static_cast<std::uint32_t>((256 - fu) * (256 - fv)), static_cast<std::uint32_t>(fu * (256 - fv)),
                                                 static_cast<std::uint32_t>((256 - fu) * fv), static_cast<std::uint32_t>(fu * fv)};
                std::uint64_t alpha = 0, sum[3] = {};
                for (int k = 0; k < 4; ++k) {
                    const std::uint64_t a = static_cast<std::uint64_t>(c[k] >> 24) * weight[k];
                    alpha += a;
                    for (int s = 0; s < 3; ++s) sum[s] += (c[k] >> (8 * s) & 0xFF) * a;
                }
                if (!alpha) continue;
                std::uint32_t color = 0;
                for (int s = 0; s < 3; ++s) color |= static_cast<std::uint32_t>(sum[s] / alpha) * (tint >> (8 * s) & 0xFF) / 255 << (8 * s);
                over(p.rgba[static_cast<std::size_t>(j) * p.width + i], color, static_cast<std::uint32_t>(alpha >> 16) * (tint >> 24) / 255);
            }
        }
    }

    static float width(const std::string &t, float scale, bool title) {
        const gameart::Art &art = gameart::art();
        float w = 0;
        for (std::size_t i = 0; i < t.size();) {
            const int code = next_code(t, i);
            if (!art.fonts()) w += code < 32 ? 0.0f : 11.0f;
            else if (const Glyph *g = letter(title ? art.title : art.text, code)) w += g->advance;
        }
        return w * scale;
    }

    // y is the top of the line, as in the game's own text routine
    void text(float x, float y, float scale, const std::string &t, std::uint32_t color, bool title = false) {
        const gameart::Art &art = gameart::art();
        for (std::size_t i = 0; i < t.size();) {
            const int code = next_code(t, i);
            if (art.fonts()) {
                const Glyph *g = letter(title ? art.title : art.text, code);
                if (!g) continue;
                const Image &im = g->image;
                image(im, 0, 0, static_cast<float>(im.w), static_cast<float>(im.h), x, y, static_cast<float>(im.w) * scale, static_cast<float>(im.h) * scale, code < 32 ? kWhite : color);
                x += g->advance * scale;
                continue;
            }
            if (code < 32) continue;
            int plain = code;
            for (const Accent &a : kAccents)
                if (a.code == code) plain = a.base;
            const char *rows = kFont[(plain >= 32 && plain <= 126 ? plain : '?') - 32];
            for (int row = 0; row < 8; ++row)
                for (int col = 0; col < 5; ++col)
                    if (rows[row * 6 + col] == '#')
                        rect(x + static_cast<float>(col) * 1.8f * scale, y + (6.0f + static_cast<float>(row) * 1.8f) * scale, 1.8f * scale, 1.8f * scale, color);
            x += 11.0f * scale;
        }
    }

    // one line around `x`, its letters' middle at `y`; made smaller when it is wider than `most`
    void line(float x, float y, float scale, const std::string &t, std::uint32_t color, float most) {
        float w = width(t, scale, false);
        if (w > most) {
            scale *= most / w;
            w = most;
        }
        text(x - w / 2, y - kMiddle * scale, scale, t, color);
    }
};

Canvas start(Picture &out, int window_width, int window_height, float w, float h) {
    const float ky = std::min(static_cast<float>(window_height) / kScreenH, static_cast<float>(window_width) / kScreenW * 480.0f / 448.0f), kx = ky * 448.0f / 480.0f;
    out.width = std::max(1, static_cast<int>(w * kx));
    out.height = std::max(1, static_cast<int>(h * ky));
    out.x = std::max(0, (window_width - out.width) / 2);
    out.y = std::max(0, (window_height - out.height) / 2);
    out.rgba.assign(static_cast<std::size_t>(out.width) * out.height, 0u);
    return {out, kx, ky};
}

// where the frame stands, and the room inside it
constexpr float kFrameX = 10, kFrameY = 32, kFrameW = 620, kFrameH = 392;
constexpr float kInX = 28, kInY = 50, kInW = 584, kInH = 356;

void panel(Canvas &c) {
    const gameart::Art &art = gameart::art();
    const float in_right = kInX + kInW, in_bottom = kInY + kInH;
    if (art.frame.empty()) c.rect(kInX, kInY, kInW, kInH, kPanel);
    if (!art.backdrop.empty()) c.image(art.backdrop, 0, 60, 512, 336, kInX - 6, kInY - 6, kInW + 10, kInH + 12, rgba(95, 105, 95, 255));
    else if (!art.frame.empty()) c.rect(kInX - 6, kInY - 6, kInW + 10, kInH + 12, kPanel);
    if (!art.hero.empty()) {  // the texture ends at its left and lower edge, so it stands in the corner
        const float s = 0.86f;
        c.image(art.hero, 0, 0, 290, 256, kInX - 6, in_bottom - 256 * s + 4, 290 * s, 256 * s);
    }
    if (art.frame.empty()) {
        for (float y : {kInY, in_bottom - 6}) {
            c.rect(kInX, y, kInW, 2, kGreen);
            c.rect(kInX, y + 4, kInW, 2, kGreen);
        }
        return;
    }
    // As in the game's pause menu: its corner four times, mirrored, and between them the corner's last pixels drawn out into rails.
    const Image &f = art.frame;
    const float n = static_cast<float>(f.w), right = kFrameX + kFrameW, bottom = kFrameY + kFrameH;
    c.image(f, n - 1.5f, 0, 1, n, kFrameX + n, kFrameY, kFrameW - 2 * n, n);
    c.image(f, n - 1.5f, n, 1, -n, kFrameX + n, bottom - n, kFrameW - 2 * n, n);
    c.image(f, 0, n - 1.5f, n, 1, kFrameX, kFrameY + n, n, kFrameH - 2 * n);
    c.image(f, n, n - 1.5f, -n, 1, right - n, kFrameY + n, n, kFrameH - 2 * n);
    c.image(f, 0, 0, n, n, kFrameX, kFrameY, n, n);
    c.image(f, n, 0, -n, n, right - n, kFrameY, n, n);
    c.image(f, 0, n, n, -n, kFrameX, bottom - n, n, n);
    c.image(f, n, n, -n, -n, right - n, bottom - n, n, n);
}

std::string entry_text(Command command, const Values &v, bool armed) {
    const auto say = [&](const char *english, const char *portuguese) { return std::string(v.portuguese ? portuguese : english); };
    const auto on = [&](bool x) { return x ? say("On", "Sim") : say("Off", "N\u00e3o"); };
    switch (command) {
    case Command::resume: return say("Resume Game", "Voltar ao Jogo");
    case Command::save: return say("Quick Save", "Salvar R\u00e1pido");
    case Command::load: return say("Quick Load", "Carregar R\u00e1pido");
    case Command::language: return say("Language: English", "Idioma: Portugu\u00eas (BR)");
    case Command::look:
        if (v.scale >= 3) return say("Picture: Native", "Imagem: Original");  // the smoothing has no effect at these sizes
        return v.look ? say("Picture: Enhanced", "Imagem: Melhorada") : say("Picture: Native", "Imagem: Original");
    case Command::scale: {
        static const char *const names[] = {"1x (480p)", "2x (720p)", "3x (1080p)", "4x (4K)"};
        return say("Resolution: ", "Resolu\u00e7\u00e3o: ") + names[std::clamp(v.scale, 1, 4) - 1];
    }
    case Command::sharp_2d:
        return say("Text and Menus: ", "Textos e Menus: ") + (v.sharp == 0 ? say("Soft", "Suaves") : v.sharp == 2 ? say("Sharpest", "Bem N\u00edtidos") : say("Sharp", "N\u00edtidos"));
    case Command::touch: return say("Touch Controls: ", "Controles na Tela: ") + on(v.touch);
    case Command::meter: return say("Performance Meter: ", "Medidor: ") + on(v.meter);
    case Command::buttons: return say("Controller Buttons", "Bot\u00f5es do Controle");
    case Command::update: return say("Update", "Atualizar");
    case Command::quit: return armed ? say("Really Quit?", "Sair Mesmo?") : say("Quit Game", "Sair do Jogo");
    default: return "";
    }
}

}  // namespace

std::vector<Command> Menu::entries() const {
    std::vector<Command> list = {Command::resume, Command::save, Command::load, Command::language, Command::look, Command::scale, Command::sharp_2d};
    if (touch_device_) list.insert(list.end(), {Command::touch, Command::meter});
    list.push_back(Command::buttons);
    if (touch_device_) list.push_back(Command::update);
    list.push_back(Command::quit);
    return list;
}

int Menu::count() const { return buttons_ ? kButtonRows + 2 : static_cast<int>(entries().size()); }

void Menu::open() {
    open_ = true;
    buttons_ = capturing_ = armed_ = false;
    selected_ = 0;  // always starts on Resume, so a second press of the button that opened it gives the game back
}

bool Menu::back() {
    if (!buttons_) return false;
    buttons_ = capturing_ = armed_ = false;
    selected_ = main_selected_;
    return true;
}

void Menu::move(int delta) {
    armed_ = false;
    const int n = count();
    selected_ = (selected_ + delta % n + n) % n;
}

Command Menu::choose() {
    if (buttons_) {
        if (selected_ < kButtonRows) {
            capturing_ = true;
            return Command::button_edit;
        }
        if (selected_ > kButtonRows) {
            back();
            return Command::none;
        }
        armed_ = !armed_;  // asks once
        return armed_ ? Command::none : Command::button_defaults;
    }
    const Command c = entries()[selected_];
    if (c == Command::buttons) {
        main_selected_ = selected_;
        buttons_ = true;
        capturing_ = armed_ = false;
        selected_ = 0;
    } else if (c == Command::quit) {
        armed_ = !armed_;  // asks once
        return armed_ ? Command::none : c;
    }
    return c;
}

Command Menu::side() const {
    if (buttons_) return Command::none;
    const Command c = entries()[selected_];
    return c == Command::language || c == Command::look || c == Command::scale || c == Command::sharp_2d || c == Command::touch || c == Command::meter ? c : Command::none;
}

bool Menu::select_at(int x, int y) {
    if (capturing_ || entry_h_ <= 0 || x < entry_x_ || x >= entry_x_ + entry_w_ || y < entry_y_) return false;
    const int now = static_cast<int>(static_cast<float>(y - entry_y_) / entry_h_);
    if (now >= count()) return false;
    if (now != selected_) armed_ = false;
    selected_ = now;
    return true;
}

bool Menu::hint_at(int x, int y) const { return x >= entry_x_ && x < entry_x_ + entry_w_ && y >= hint_y_ && y < bottom_; }

void Menu::draw(int window_width, int window_height, const Values &v, Picture &out) {
    const auto say = [&](const char *english, const char *portuguese) { return std::string(v.portuguese ? portuguese : english); };
    const gameart::Art &art = gameart::art();
    const bool art_now = art.fonts() && !art.frame.empty();
    Canvas c = start(out, window_width, window_height, kScreenW, kScreenH);
    if (base_.width != out.width || base_.height != out.height || base_art_ != art_now || base_.rgba.empty()) {
        panel(c);
        base_ = out;
        base_art_ = art_now;
    } else {
        out.rgba = base_.rgba;
    }
    c.text(112, 26, 1.3f, buttons_ ? say("Controller", "Controle") : say("More Settings", "Mais Ajustes"), kWhite, true);

    const int n = count();
    const bool hero = !art.hero.empty();
    const float left = hero ? 300.0f : kInX + 10, wide = kInX + kInW - 14 - left, middle = left + wide / 2;
    const float first = kInY + 12, pitch = std::min(34.0f, (kInH - 26) / static_cast<float>(n)), above = first + (kInH - 26 - pitch * static_cast<float>(n)) / 2;
    const std::vector<Command> list = entries();
    for (int i = 0; i < n; ++i) {
        const bool lit = i == selected_;
        std::string t;
        if (!buttons_) t = entry_text(list[i], v, lit && armed_);
        else if (i < kButtonRows && i < static_cast<int>(v.buttons.size()))
            t = v.buttons[i].label + ": " + (lit && capturing_ ? say("Press a button", "Aperte um bot\u00e3o") : v.buttons[i].value);
        else if (i == kButtonRows) t = lit && armed_ ? say("Really Restore?", "Restaurar Mesmo?") : say("Default Buttons", "Bot\u00f5es Padr\u00e3o");
        else t = say("Back", "Voltar");
        const float size = std::min(1.0f, pitch / 30.0f);
        c.line(middle, above + pitch * (static_cast<float>(i) + 0.5f), lit ? size * 1.22f : size, t, lit ? kYellow : kWhite, wide);
    }
    const float hint = kInY + kInH + 8;
    if (!v.note.empty()) c.line(kInX + kInW / 2, hint, 0.95f, v.note, kYellow, kInW - 30);
    else c.line(middle, hint, 1.0f, std::string(1, kCrossIcon) + say(" Select   ", " Escolher   ") + kTriangleIcon + (buttons_ ? say(" Back", " Voltar") : say(" Exit", " Sair")), kWhite, wide);

    entry_x_ = out.x + static_cast<int>(left * c.kx);
    entry_w_ = static_cast<int>(wide * c.kx);
    entry_y_ = out.y + static_cast<int>(above * c.ky);
    entry_h_ = pitch * c.ky;
    hint_y_ = out.y + static_cast<int>((hint - 14) * c.ky);
    bottom_ = out.y + static_cast<int>((hint + 30) * c.ky);
}

void Menu::draw_note(int window_width, int window_height, const std::string &text, Picture &out) {
    const float w = std::min(600.0f, Canvas::width(text, 1.0f, false) + 40), h = 34;
    Canvas c = start(out, window_width, window_height, w, h);
    out.y = window_height / 20;
    c.rect(0, 0, w, h, kPanel);
    c.rect(0, 0, w, 2, kGreen);
    c.rect(0, h - 2, w, 2, kGreen);
    c.line(w / 2, h / 2, 1.0f, text, kWhite, w - 20);
}

}  // namespace quickmenu
