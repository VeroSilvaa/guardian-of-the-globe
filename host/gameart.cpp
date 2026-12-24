#include "gameart.hpp"

#include "ps2/memory.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace gameart {
namespace {

constexpr std::uint32_t kTextFont = 0x266840, kTitleFont = 0x266890;  // the game's font objects
constexpr std::uint32_t kTextureClass = 0x00236780;                  // the first word of every texture object
constexpr std::uint32_t kT8 = 0x13, kT4 = 0x14;

Art g_art;

bool inside(std::uint32_t a, std::uint64_t bytes) { return a >= 0x100000 && a + bytes <= ps2::kRamSize; }
template <typename T>
T get(std::uint32_t a) {
    T v{};
    if (inside(a, sizeof v)) std::memcpy(&v, ps2::g_ram + a, sizeof v);
    return v;
}

// 8-bit pictures are sent to the graphics memory as 32-bit ones of half the size, so in main memory their bytes lie in the order the
// graphics chip's blocks give them (GS manual, "PSMCT32" and "PSMT8" page layouts).
constexpr int kBlocks[4][8] = {{0, 1, 4, 5, 16, 17, 20, 21}, {2, 3, 6, 7, 18, 19, 22, 23}, {8, 9, 12, 13, 24, 25, 28, 29}, {10, 11, 14, 15, 26, 27, 30, 31}};
constexpr int kColumn32[2][8] = {{0, 1, 4, 5, 8, 9, 12, 13}, {2, 3, 6, 7, 10, 11, 14, 15}};
constexpr int kColumn8[2][4][16] = {
    {{0, 4, 16, 20, 32, 36, 48, 52, 2, 6, 18, 22, 34, 38, 50, 54},
     {8, 12, 24, 28, 40, 44, 56, 60, 10, 14, 26, 30, 42, 46, 58, 62},
     {33, 37, 49, 53, 1, 5, 17, 21, 35, 39, 51, 55, 3, 7, 19, 23},
     {41, 45, 57, 61, 9, 13, 25, 29, 43, 47, 59, 63, 11, 15, 27, 31}},
    {{32, 36, 48, 52, 0, 4, 16, 20, 34, 38, 50, 54, 2, 6, 18, 22},
     {40, 44, 56, 60, 8, 12, 24, 28, 42, 46, 58, 62, 10, 14, 26, 30},
     {1, 5, 17, 21, 33, 37, 49, 53, 3, 7, 19, 23, 35, 39, 51, 55},
     {9, 13, 25, 29, 41, 45, 57, 61, 11, 15, 27, 31, 43, 47, 59, 63}}};

std::vector<std::uint8_t> indices8(const std::uint8_t *data, int w32, int h32) {
    const int pages_w = std::max(1, (w32 + 63) / 64), pages_h = std::max(1, (h32 + 31) / 32);
    std::vector<std::uint8_t> memory(static_cast<std::size_t>(pages_w) * pages_h * 8192), out(static_cast<std::size_t>(w32) * h32 * 4);
    for (int y = 0; y < h32; ++y)
        for (int x = 0; x < w32; ++x) {
            const int at = (y / 32 * pages_w + x / 64) * 8192 + kBlocks[y % 32 / 8][x % 64 / 8] * 256 + y % 8 / 2 * 64 + kColumn32[y % 2][x % 8] * 4;
            std::memcpy(&memory[at], data + (static_cast<std::size_t>(y) * w32 + x) * 4, 4);
        }
    const int w = w32 * 2, h = h32 * 2;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int column = y % 16 / 4;
            const int at = (y / 64 * pages_w + x / 128) * 8192 + kBlocks[y % 64 / 16][x % 128 / 16] * 256 + column * 64 + kColumn8[column & 1][y % 4][x % 16];
            out[static_cast<std::size_t>(y) * w + x] = memory[at];
        }
    return out;
}

// a texture object as a picture; empty when it is not one this file can read
Image texture(std::uint32_t t) {
    Image out;
    if (t % 16 || get<std::uint32_t>(t) != kTextureClass) return out;
    const std::uint32_t kind = get<std::uint8_t>(t + 0x0E), w = get<std::uint32_t>(t + 0x38), h = get<std::uint32_t>(t + 0x3C);
    const std::uint32_t pixels = get<std::uint32_t>(t + 0x40) + 32, palette = get<std::uint32_t>(get<std::uint32_t>(t + 0x28) + 0x28) + 32;
    if ((kind != kT8 && kind != kT4) || w < 4 || h < 4 || w > 1024 || h > 1024) return out;
    const std::uint32_t colors = kind == kT8 ? 256 : 16, bytes = kind == kT8 ? w * h * 4 : w * h / 2;
    if (!inside(pixels, bytes) || !inside(palette, colors * 4)) return out;
    std::uint32_t color[256];
    for (std::uint32_t i = 0; i < colors; ++i) {
        const std::uint32_t from = colors == 256 ? (i & 0xE7) | (i & 8) << 1 | (i & 16) >> 1 : i;
        const std::uint32_t c = get<std::uint32_t>(palette + from * 4);
        color[i] = (c & 0xFFFFFF) | std::min(255u, (c >> 24) * 2) << 24;  // 128 is opaque on the console
    }
    std::vector<std::uint8_t> index;
    if (kind == kT8) {
        index = indices8(ps2::g_ram + pixels, static_cast<int>(w), static_cast<int>(h));
        out.w = static_cast<int>(w * 2);
        out.h = static_cast<int>(h * 2);
    } else {
        index.resize(w * h);
        for (std::uint32_t i = 0; i < w * h; ++i) index[i] = ps2::g_ram[pixels + i / 2] >> (i % 2 * 4) & 15;
        out.w = static_cast<int>(w);
        out.h = static_cast<int>(h);
    }
    out.px.resize(index.size());
    for (std::size_t i = 0; i < index.size(); ++i) out.px[i] = color[index[i]];
    return out;
}

Font font(std::uint32_t at) {
    Font out;
    const std::uint32_t table = get<std::uint32_t>(at + 4), count = get<std::uint32_t>(at + 8);
    if (count < 32 || count > 512 || !inside(table, count * 28)) return out;
    const Image sheet = texture(get<std::uint32_t>(at + 12));
    if (sheet.empty()) return out;
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint32_t g = table + i * 28;
        // the texture coordinates give the cell with its shadow, drawn pixel for pixel; the width in the entry only counts for the next letter
        const int wide = get<std::int32_t>(g), w = static_cast<int>((get<float>(g + 16) - get<float>(g + 8)) * sheet.w + 0.5f), h = static_cast<int>((get<float>(g + 20) - get<float>(g + 12)) * sheet.h + 0.5f), x0 = static_cast<int>(get<float>(g + 8) * sheet.w + 0.5f), low = static_cast<int>(get<float>(g + 12) * sheet.h + 0.5f);
        if (w < 1 || h < 1 || w > 128 || h > 128 || x0 < 0 || low < 0 || x0 + w > sheet.w || low + h > sheet.h) continue;
        Glyph glyph;
        glyph.code = get<std::uint16_t>(g + 24);
        glyph.advance = static_cast<float>(wide - get<std::int16_t>(g + 26));
        glyph.image.w = w;
        glyph.image.h = h;
        glyph.image.px.resize(static_cast<std::size_t>(w) * h);
        glyph.left = w, glyph.top = h;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const std::uint32_t c = sheet.px[static_cast<std::size_t>(sheet.h - 1 - low - y) * sheet.w + x0 + x];  // the sheet is upside down
                glyph.image.px[static_cast<std::size_t>(y) * w + x] = c;
                if ((c >> 24) < 100 || (c >> 8 & 0xFF) < 110) continue;
                glyph.left = std::min(glyph.left, x), glyph.right = std::max(glyph.right, x + 1);
                glyph.top = std::min(glyph.top, y), glyph.bottom = std::max(glyph.bottom, y + 1);
            }
        out.line = std::max(out.line, h);
        out.glyphs.push_back(std::move(glyph));
    }
    return out;
}

std::uint32_t mark(std::uint32_t at) {  // FNV-1a of the first 4 KB
    std::uint32_t h = 2166136261u;
    for (std::uint32_t i = 0; i < 4096; ++i) h = (h ^ ps2::g_ram[at + i]) * 16777619u;
    return h;
}

}  // namespace

const Glyph *Font::find(int code) const {
    for (const Glyph &g : glyphs)
        if (g.code == code) return &g;
    return nullptr;
}

const Art &art() { return g_art; }

void look() {
    if (!g_art.fonts()) {
        g_art.text = font(kTextFont);
        g_art.title = font(kTitleFont);
    }
    struct Wanted {
        Image &into;
        std::uint32_t w, h, hash;
    } wanted[] = {{g_art.frame, 32, 32, 0x3e160f99}, {g_art.hero, 256, 128, 0xade44287}, {g_art.backdrop, 256, 256, 0xa58b690f}};
    // the pictures lie elsewhere in every scene: look for the texture object with the right size and pixels
    for (std::uint32_t a = 0x100000; a + 0x50 < ps2::kRamSize; a += 16) {
        std::uint32_t head;
        std::memcpy(&head, ps2::g_ram + a, 4);
        if (head != kTextureClass || get<std::uint8_t>(a + 0x0E) != kT8) continue;
        for (Wanted &x : wanted) {
            if (!x.into.empty() || get<std::uint32_t>(a + 0x38) != x.w || get<std::uint32_t>(a + 0x3C) != x.h) continue;
            const std::uint32_t pixels = get<std::uint32_t>(a + 0x40) + 32;
            if (inside(pixels, std::max(4096u, x.w * x.h * 4)) && mark(pixels) == x.hash) x.into = texture(a);
        }
    }
    std::fprintf(stderr, "[menu] the game's art: fonts %s, frame %s, picture %s, background %s\n", g_art.fonts() ? "yes" : "no", g_art.frame.empty() ? "no" : "yes",
                 g_art.hero.empty() ? "no" : "yes", g_art.backdrop.empty() ? "no" : "yes");
}

}  // namespace gameart
