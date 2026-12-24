// An entry of ours, "More Settings", in the game's own Options screen (below Subtitles) and in its pause menu (below Options).
//
// The game's scripts build a menu anew every frame: one call of the text routine at 0x12D310 per line, which appends a record to a list
// that is drawn later; 0x12C4C8 empties the list. The translation calls game_hook() at the start of both (hooks/SLUS_216.61.txt). With the line ours belongs
// under, a record of ours goes into the list too, and the menu lines that follow move one row down.
//
// The game does not know the entry, so its highlight stays on the line above while ours is lit. filter_pad() keeps the presses that belong
// to the entry. Everything here depends only on the game's memory and on the pad state of the frame, never on the host: a recording plays
// the same on every machine, and so will two linked ones. That is also why the text is the same in every language of the quick menu.
//
// The memory card is a file of the runner that is always there, so the game's screens about it are dealt with here as well: a new card is
// formatted and gets its save file without a question, and the notices "Checking...", "Do not remove..." and the one about the auto save
// are not shown. What the player has to see stays: a damaged card or save, a full card, and whether a save may be overwritten.
#include "ps2/game_menu.hpp"

#include "ps2/cpu.hpp"
#include "ps2/generated.hpp"
#include "ps2/memory.hpp"
#include "ps2/system.hpp"

#include <atomic>
#include <bit>
#include <cstring>

namespace ps2 {
namespace {

constexpr std::uint32_t kNewList = 0x12C4C8, kAddText = 0x12D310;
constexpr std::uint32_t kListStart = 0x281A50, kListSize = 0x2000, kListEnd = 0x25541C, kListCount = 0x255420;
constexpr float kRise = 13.0f;     // a line drawn at scale s starts (s - 1) * this much higher, so that it grows around its middle
constexpr char kLabel[] = "More Settings";
constexpr std::uint16_t kUp = 0x10, kDown = 0x40, kLeft = 0x80, kSides = 0xA0, kCross = 0x4000;

struct Screen {
    float row = 0;    // the distance of two lines
    float scale = 1;  // of a line that is not lit
};

std::uint32_t g_list = 0;      // counts the lists the game builds (one per picture it draws)
std::uint32_t g_paused = 0;    // the list with the heading "Game Paused"
struct {
    Screen screen;
    bool known = false;
    std::uint32_t list = 0, font = 0;
    std::uint64_t frame = 0;
    bool above = false, first = false, next = false, followed = false;  // which of the game's lines is lit: the one above ours, the menu's first, the one below ours
} g_menu;
bool g_ours = false;          // our entry is lit (the game's own highlight is on the line above, or on its way there)
std::uint64_t g_until = 0;    // the frame by which the game's highlight must have come to the line above ours
std::uint16_t g_eaten = 0;    // buttons taken from the game until they are let go
std::uint16_t g_before = 0;   // the buttons and stick directions of the frame before
std::atomic<bool> g_open{false}, g_art{false};

float real(std::uint32_t bits) { return std::bit_cast<float>(bits); }
std::uint32_t bits(float v) { return std::bit_cast<std::uint32_t>(v); }

bool starts(std::uint32_t text, const char *with) {
    for (std::uint32_t i = 0; with[i]; ++i)
        if (ld8(text + i) != static_cast<std::uint8_t>(with[i])) return false;
    return true;
}

// the width of a line at scale 1, from the font's glyph table (28 bytes a glyph: width, height, 4 texture coordinates, code, overlap)
float width(std::uint32_t font, std::uint32_t text, const char *own) {
    const std::uint32_t glyphs = ld32(font + 4), count = ld32(font + 8);
    std::int32_t sum = 0;
    for (std::uint32_t i = 0; i < 64; ++i) {
        const std::uint32_t c = own ? static_cast<std::uint8_t>(own[i]) : ld8(text + i);
        if (!c) break;
        for (std::uint32_t g = 0; g < count && g < 256; ++g)
            if (ld16(glyphs + g * 28 + 24) == c) {
                sum += static_cast<std::int32_t>(ld32(glyphs + g * 28)) - static_cast<std::int16_t>(ld16(glyphs + g * 28 + 26));
                break;
            }
    }
    return static_cast<float>(sum);
}

enum class Card { none, wait, go_on, yes };  // a screen about the card: just hidden, left with Cross, answered with Yes
struct {
    Card kind = Card::none;
    std::uint32_t list = 0;
    std::uint64_t since = 0, frame = 0;
    float yes = 0, no = 0;  // the sizes of the two answers: the chosen one is larger
} g_card;
constexpr std::uint64_t kCardPatience = 900;  // frames after which such a screen is shown after all: something is not as expected

bool has(std::uint32_t text, const char *what) {
    for (std::uint32_t i = 0; i < 128 && ld8(text + i); ++i)
        if (starts(text + i, what)) return true;
    return false;
}

Card card_line(std::uint32_t text) {
    if (has(text, "is unformatted") || starts(text, "There is no Ben10 save") || starts(text, "Do you want to automatically")) return Card::yes;
    if (starts(text, "Format successful") || starts(text, "Save successful") || has(text, "uses an auto save feature")) return Card::go_on;
    if (starts(text, "Checking") || starts(text, "Formatting the") || starts(text, "Saving data.")) return Card::wait;
    return Card::none;
}

// true: this line belongs to a screen about the card and is not drawn
bool card_screen(Cpu &c, std::uint32_t text) {
    const std::uint64_t now = frames_run();
    if (g_card.kind == Card::none || g_card.list != g_list) {
        const Card kind = card_line(text);
        if (kind == Card::none) return false;
        if (kind != g_card.kind || g_card.frame + 8 < now) g_card.since = now;
        g_card.kind = kind;
        g_card.list = g_list;
        g_card.yes = g_card.no = 0;
        if (now - g_card.since > kCardPatience) return false;
        // the lines before this one are in the list already: make them invisible
        for (std::uint32_t at = ld32(c.r[4].w[0]), i = 0; at >= kListStart && at < kListStart + kListSize && i < 32; at = ld32(at), ++i) st8(at + 0x2B, 0);
    }
    g_card.frame = now;
    if (starts(text, "Yes")) g_card.yes = real(c.f[14]);
    if (starts(text, "No")) g_card.no = real(c.f[14]);
    return now - g_card.since <= kCardPatience;
}

// what is pressed on such a screen: short presses with pauses, as the game wants to see a button let go
std::uint16_t card_buttons() {
    const std::uint64_t since = frames_run() - g_card.since;
    if (g_card.kind == Card::wait || since < 8 || since % 16 >= 4) return 0;
    if (g_card.kind == Card::go_on) return kCross;
    if (g_card.yes == g_card.no) return 0;
    return g_card.yes > g_card.no ? kCross : kLeft;
}

bool on_screen() { return g_menu.known && g_menu.frame + 8 >= frames_run(); }

// The lines' size and distance, which differ between the main menu and a level: read off the lines the game has just made. The lit line
// pulses, so the two that are measured are ones that are not lit.
bool measure(const Cpu &c, bool lit, Screen &out) {
    struct {
        float y, scale;
        bool lit;
    } line[4] = {{real(c.f[13]), real(c.f[14]), lit}};
    std::uint32_t at = ld32(c.r[4].w[0]);
    for (int i = 1; i < 4; ++i) {
        if (at < kListStart || at >= kListStart + kListSize) return false;
        line[i] = {real(ld32(at + 8)), real(ld32(at + 0x0C)), ld8(at + 0x2A) == 0};
        at = ld32(at);
    }
    for (int i = 0; i < 3; ++i)
        if (!line[i].lit && !line[i + 1].lit) {
            out = {line[i].y - line[i + 1].y, line[i].scale};
            return out.row > 10.0f && out.row < 100.0f && out.scale > 0.1f && out.scale < 4.0f;
        }
    return false;
}

void add_entry(Cpu &c, const Screen &screen) {
    const std::uint32_t font = c.r[4].w[0], text = c.r[5].w[0], before = ld32(font), at = ld32(kListEnd);
    constexpr std::uint32_t kBytes = (sizeof kLabel - 1 + 0x30) & ~3u;
    if (at < kListStart || at + kBytes >= kListStart + kListSize) return;
    const std::uint32_t clip = before ? before : kListStart;
    const float scale = real(c.f[14]), middle = real(c.f[12]) + width(font, text, nullptr) * scale * 0.5f;
    const float line = real(c.f[13]) + (scale - screen.scale) * kRise;
    const float own = g_ours ? scale : screen.scale;  // the game's highlight pulses: ours takes the size of its line
    st32(at, before);
    st32(at + 0x04, bits(middle - width(font, 0, kLabel) * own * 0.5f));
    st32(at + 0x08, bits(line + screen.row - (own - screen.scale) * kRise));
    st32(at + 0x0C, bits(own));
    st32(at + 0x10, c.f[15]);
    st32(at + 0x14, c.f[16]);
    for (std::uint32_t i = 0x18; i < 0x28; i += 4) st32(at + i, ld32(clip + i));  // the clipping window of the line before
    st8(at + 0x28, 0x80);
    st8(at + 0x29, 0x80);
    st8(at + 0x2A, g_ours ? 0x00 : 0x80);
    st8(at + 0x2B, static_cast<std::uint8_t>(c.r[7].w[0]));
    for (std::uint32_t i = 0; i < sizeof kLabel; ++i) st8(at + 0x2C + i, static_cast<std::uint8_t>(kLabel[i]));
    st32(font, at);
    st32(kListEnd, at + kBytes);
    st32(kListCount, ld32(kListCount) + 1);
    if (g_ours) {  // the game lights the line above, but ours is the one chosen
        c.f[12] = bits(middle - width(font, text, nullptr) * screen.scale * 0.5f);
        c.f[13] = bits(line);
        c.f[14] = bits(screen.scale);
        c.r[10].w[0] = 0x80;
    }
}

}  // namespace

void game_hook(Cpu &c, std::uint32_t pc) {
    static bool first_lit = false;
    static std::uint32_t first_font = 0;
    if (pc == kNewList) {
        ++g_list;
        first_font = 0;
        return;
    }
    if (pc != kAddText) return;
    const std::uint32_t text = c.r[5].w[0], font = c.r[4].w[0];
    if (!text) return;
    if (card_screen(c, text)) {
        c.r[5].w[0] = 0;  // the routine does nothing without a text
        return;
    }
    const bool lit = c.r[10].w[0] == 0;  // yellow
    const bool paused = g_paused == g_list;
    if (paused && !first_font) {
        first_font = font;
        first_lit = lit;
    }
    if (starts(text, "Game Paused")) {
        g_paused = g_list;
    } else if (starts(text, "Subtitles: ") || (paused && starts(text, "Options"))) {
        g_menu.known = measure(c, lit, g_menu.screen);
        if (!g_menu.known) return;
        g_menu.list = g_list;
        g_menu.font = font;
        g_menu.frame = frames_run();
        g_menu.above = lit;
        g_menu.first = paused && first_lit;
        g_menu.followed = g_menu.next = false;
        if (!lit && frames_run() >= g_until) g_ours = false;
        add_entry(c, g_menu.screen);
        g_art.store(true, std::memory_order_release);
    } else if (g_menu.known && g_menu.list == g_list && g_menu.font == font && ld8(text) >= 0x20) {  // (a hint like "Exit" starts with a button)
        if (!g_menu.followed) g_menu.next = lit;
        g_menu.followed = true;
        c.f[13] = bits(real(c.f[13]) + g_menu.screen.row);
    } else if (!g_art.load(std::memory_order_relaxed) && starts(text, "New Game")) {
        g_art.store(true, std::memory_order_release);
    }
}

namespace game_menu {

void filter_pad(std::uint16_t &buttons, std::uint8_t &left_y, bool replaying) {
    if (g_card.kind != Card::none && g_card.frame + 4 >= frames_run() && frames_run() - g_card.since <= kCardPatience) {
        buttons = card_buttons();
        left_y = 0x80;
        return;
    }
    const std::uint16_t held = static_cast<std::uint16_t>(buttons | (left_y < 0x40 ? kUp : 0) | (left_y > 0xC0 ? kDown : 0));
    const std::uint16_t pressed = held & ~g_before;
    g_before = held;
    g_eaten &= held;
    if (on_screen()) {
        if (g_ours) {
            if (pressed & kUp) {
                g_ours = false;
                g_eaten |= kUp;
            } else if (pressed & kDown) {
                g_ours = false;  // the game goes on to its own next line by itself
            } else if (pressed & kCross) {
                g_eaten |= kCross;
                if (!replaying) g_open.store(true, std::memory_order_release);
            }
            if (g_ours) g_eaten |= held & kSides;
        } else if (g_menu.above && (pressed & kDown)) {
            g_ours = true;
            g_eaten |= kDown;
        } else if ((g_menu.followed ? g_menu.next : g_menu.first) && (pressed & kUp)) {
            g_ours = true;  // the game goes to the line above ours meanwhile
            g_until = frames_run() + 30;
        }
    } else {
        g_ours = false;
    }
    buttons &= static_cast<std::uint16_t>(~g_eaten);
    if ((g_eaten & kUp && left_y < 0x40) || (g_eaten & kDown && left_y > 0xC0)) left_y = 0x80;
}

bool take_open_request() { return g_open.exchange(false, std::memory_order_acq_rel); }
bool art_ready() { return g_art.load(std::memory_order_acquire); }

}  // namespace game_menu
}  // namespace ps2
