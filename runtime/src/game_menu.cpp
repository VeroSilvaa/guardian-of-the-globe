// Entries of ours in the game's own menus: "More Settings" in the Options screen (below Subtitles) and in the pause menu (below Options),
// and "LAN" in the main menu (below Continue). And the game's lines in Brazilian Portuguese, when that is the language chosen.
//
// The game's scripts build a menu anew every frame: one call of the text routine at 0x12D310 per line, which appends a record to a list
// that is drawn later; 0x12C4C8 empties the list. The translation calls game_hook() at the start of both (hooks/SLUS_216.61.txt). With the line ours belongs
// under, a record of ours goes into the list too, and the menu lines that follow move one row down.
//
// The game does not know the entry, so its highlight stays on the line above while ours is lit. filter_pads() keeps the presses that belong
// to the entry. Everything here depends only on the game's memory and on the pad state of the frame, never on the host: a recording plays
// the same on every machine, and so will two linked ones. The language is the one exception: a line is exchanged as it is drawn, so the list
// in memory differs. Recordings are therefore made and played in English, and linked machines must agree on the language.
//
// The memory card is a file of the runner that is always there, so the game's screens about it are dealt with here as well: a new card is
// formatted and gets its save file without a question, and the notices "Checking...", "Do not remove..." and the one about the auto save
// are not shown. What the player has to see stays: a damaged card or save, a full card, and whether a save may be overwritten.
#include "ps2/game_menu.hpp"

#include "ps2/cpu.hpp"
#include "ps2/generated.hpp"
#include "ps2/memory.hpp"
#include "ps2/system.hpp"

#include <cctype>
#include <algorithm>
#include <atomic>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <initializer_list>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>

namespace ps2 {
namespace quick {
bool replaying();
bool recording();
}  // namespace quick
namespace {

struct Short {
    const char *english, *portuguese;
};
struct Paragraph {
    const char *start;
    int length;
    const char *portuguese;
};
#include "game_text_pt.inc"

constexpr std::uint32_t kNewList = 0x12C4C8, kAddText = 0x12D310;
constexpr std::uint32_t kListStart = 0x281A50, kListSize = 0x2000, kListEnd = 0x25541C, kListCount = 0x255420;
constexpr float kRise = 13.0f;     // a line drawn at scale s starts (s - 1) * this much higher, so that it grows around its middle
constexpr std::uint32_t kLine = 0x9F000;  // a translated line on its way into the list: memory of the console's kernel, which is not there
constexpr float kMainRow = 38.0f, kMainScale = 1.2f;  // the lines of the main menu
constexpr float kOwnRow = 32.0f, kSmaller = 0.86f;       // the same with our two entries among them: five lines where the game has three
constexpr float kSaidRow = 23.0f, kSaidScale = 0.72f, kMostWide = 236.0f;  // the LAN page: what is said, and the room in the green field
constexpr std::uint16_t kUp = 0x10, kDown = 0x40, kLeft = 0x80, kSides = 0xA0, kCross = 0x4000;

struct Screen {
    float row = 0;    // the distance of two lines
    float scale = 1;  // of a line that is not lit
};

std::uint32_t g_list = 0;      // counts the lists the game builds (one per picture it draws)
std::uint32_t g_paused = 0;    // the list with the heading "Game Paused"
std::uint32_t g_main = 0;      // the list with the main menu's lines
std::atomic<bool> g_want_portuguese{std::getenv("PS2_LANGUAGE") && std::strcmp(std::getenv("PS2_LANGUAGE"), "pt") == 0};  // (for tests without a window)
std::atomic<int> g_shared_language{-1};
struct OurMenu {
    game_menu::Entry entry = game_menu::Entry::none;  // the first of ours
    int count = 1;                                    // how many are ours: "LAN" and the language stand together
    Screen screen;
    bool known = false;
    std::uint32_t list = 0, font = 0;
    std::uint64_t frame = 0;
    bool above = false, first = false, next = false, followed = false;  // which of the game's lines is lit: the one above ours, the menu's first, the one below ours
} g_menu;
int g_ours = 0;               // which entry of ours is lit, from 1; 0: none (the game's own highlight is on the line above, or on its way there)
std::uint64_t g_until = 0;    // the frame by which the game's highlight must have come to the line above ours
int g_quiet = 0;               // frames after a LAN hand-over in which nothing is pressed: the first ones come without the buttons that are held
std::uint16_t g_eaten = 0;    // buttons taken from the game until they are let go
std::uint16_t g_before = 0;   // the buttons and stick directions of the frame before
std::atomic<game_menu::Entry> g_open{game_menu::Entry::none};
std::atomic<int> g_open_port{0};  // the controller that chose it
std::atomic<bool> g_art{false};

float real(std::uint32_t bits) { return std::bit_cast<float>(bits); }
std::uint32_t bits(float v) { return std::bit_cast<std::uint32_t>(v); }

bool is(std::uint32_t text, const char *what) {
    for (std::uint32_t i = 0;; ++i) {
        if (ld8(text + i) != static_cast<std::uint8_t>(what[i])) return false;
        if (!what[i]) return true;
    }
}

bool starts(std::uint32_t text, const char *with) {
    for (std::uint32_t i = 0; with[i]; ++i)
        if (ld8(text + i) != static_cast<std::uint8_t>(with[i])) return false;
    return true;
}

enum class Card { none, wait, go_on, yes };  // a screen about the card: just hidden, left with Cross, answered with Yes
struct CardScreen {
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

// --- text ---

std::string read_text(std::uint32_t at) {
    std::string t;
    for (std::uint32_t i = 0; i < 300 && ld8(at + i); ++i) t += static_cast<char>(ld8(at + i));
    return t;
}

int letters(std::string_view t) {  // without spaces and the console's button signs, as the paragraphs' lengths are counted
    return static_cast<int>(std::count_if(t.begin(), t.end(), [](char c) { return static_cast<unsigned char>(c) > 32; }));
}

std::uint32_t next_code(const std::string &t, std::size_t &i) {
    const auto at = [&](std::size_t k) { return k < t.size() ? static_cast<std::uint32_t>(static_cast<unsigned char>(t[k])) : 0u; };
    const std::uint32_t c = at(i);
    const int more = c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    std::uint32_t code = more == 2 ? c & 0x0F : more ? c & 0x1F : c;
    for (int k = 1; k <= more; ++k) code = code << 6 | (at(i + static_cast<std::size_t>(k)) & 0x3F);
    i += static_cast<std::size_t>(more) + 1;
    return code;
}

float advance(std::uint32_t font, std::uint32_t code) {
    const std::uint32_t glyphs = ld32(font + 4), count = std::min(ld32(font + 8), 256u);
    for (std::uint32_t g = 0; g < count; ++g)
        if (ld16(glyphs + g * 28 + 24) == code)
            return static_cast<float>(static_cast<std::int32_t>(ld32(glyphs + g * 28)) - static_cast<std::int16_t>(ld16(glyphs + g * 28 + 26)));
    return 0;
}

float text_width(std::uint32_t font, const std::string &t) {  // at scale 1
    float sum = 0;
    for (std::size_t i = 0; i < t.size();) sum += advance(font, next_code(t, i));
    return sum;
}

// The game's fonts have no accented letters: the letter is drawn plain, and the font's own mark is put over (or under) it as a line of its
// own. Boxes of the letters and marks in the two fonts, in pixels from the top left of the letter at scale 1.
struct Accent {
    std::uint32_t code;
    char base, mark;
};
constexpr Accent kAccents[] = {{0xE1, 'a', '\''}, {0xE0, 'a', '`'}, {0xE2, 'a', '^'}, {0xE3, 'a', '~'}, {0xE7, 'c', ','}, {0xE9, 'e', '\''}, {0xEA, 'e', '^'}, {0xED, 'i', '\''},
                               {0xF3, 'o', '\''}, {0xF4, 'o', '^'}, {0xF5, 'o', '~'}, {0xFA, 'u', '\''}, {0xC1, 'A', '\''}, {0xC0, 'A', '`'}, {0xC2, 'A', '^'}, {0xC3, 'A', '~'},
                               {0xC7, 'C', ','}, {0xC9, 'E', '\''}, {0xCA, 'E', '^'}, {0xCD, 'I', '\''}, {0xD3, 'O', '\''}, {0xD4, 'O', '^'}, {0xD5, 'O', '~'}, {0xDA, 'U', '\''}};
struct Mark {
    char mark;
    float middle, top, bottom, scale;
};
constexpr Mark kMarks[2][5] = {{{'\'', 2.5f, 7, 11, 1.3f}, {'`', 3.5f, 7, 9, 1}, {'^', 5, 7, 11, 0.9f}, {'~', 6.5f, 14, 17, 0.9f}, {',', 3, 18, 22, 1}},
                               {{'\'', 6, 5, 11, 1.25f}, {'`', 7, 5, 8, 1}, {'^', 8, 9, 21, 0.55f}, {'~', 9, 12, 18, 0.8f}, {',', 4.5f, 21, 28, 0.7f}}};
struct Letter {
    char base;
    float middle, top, bottom;
};
constexpr Letter kLetters[2][11] = {{{'a', 6.5f, 11, 20}, {'e', 6.5f, 11, 20}, {'i', 3, 8, 20}, {'o', 6.5f, 11, 20}, {'u', 6.5f, 11, 20}, {'c', 6, 11, 20},
                                     {'A', 7, 7, 20}, {'C', 7, 7, 20}, {'E', 7, 7, 20}, {'O', 7, 7, 20}, {'U', 7, 7, 20}},
                                    {{'a', 10.5f, 9, 25}, {'e', 10, 9, 25}, {'i', 8, 5, 25}, {'o', 10, 9, 25}, {'u', 10.5f, 9, 25}, {'c', 7, 9, 25},
                                     {'A', 12, 5, 25}, {'C', 9, 5, 25}, {'E', 9, 5, 25}, {'O', 11, 5, 25}, {'U', 11, 5, 25}}};

// a record of ours in the list, with the font's clipping window; colours as the text routine takes them
void append(Cpu &c, const std::string &t, float x, float y, float scale, std::uint32_t red, std::uint32_t green, std::uint32_t blue) {
    const std::uint32_t font = c.r[4].w[0], at = ld32(kListEnd), bytes = (static_cast<std::uint32_t>(t.size()) + 0x30) & ~3u;
    if (at < kListStart || at + bytes + 0x200 >= kListStart + kListSize) return;  // (room is left for the game's own next lines)
    const std::uint32_t before = ld32(font), clip = before ? before : kListStart;
    st32(at, before);
    st32(at + 0x04, bits(x));
    st32(at + 0x08, bits(y));
    st32(at + 0x0C, bits(scale));
    st32(at + 0x10, c.f[15]);
    st32(at + 0x14, c.f[16]);
    for (std::uint32_t i = 0x18; i < 0x28; i += 4) st32(at + i, ld32(clip + i));  // the clipping window of the line before
    st8(at + 0x28, static_cast<std::uint8_t>(red));
    st8(at + 0x29, static_cast<std::uint8_t>(green));
    st8(at + 0x2A, static_cast<std::uint8_t>(blue));
    st8(at + 0x2B, static_cast<std::uint8_t>(c.r[7].w[0]));
    for (std::uint32_t i = 0; i <= t.size(); ++i) st8(at + 0x2C + i, i < t.size() ? static_cast<std::uint8_t>(t[i]) : 0);
    st32(font, at);
    st32(kListEnd, at + bytes);
    st32(kListCount, ld32(kListCount) + 1);
}

// takes the accents off a line that starts at x, y and puts their marks into the list
std::string plain(Cpu &c, const std::string &t, float x, float y, float scale, std::uint32_t red, std::uint32_t green, std::uint32_t blue) {
    const std::uint32_t font = c.r[4].w[0];
    const int kind = advance(font, 'a') > 12.0f ? 1 : 0;  // the heading's font, or the lines'
    std::string out;
    for (std::size_t i = 0; i < t.size();) {
        const std::size_t from = i;
        const std::uint32_t code = next_code(t, i);
        const auto accent = std::find_if(std::begin(kAccents), std::end(kAccents), [&](const Accent &a) { return a.code == code; });
        if (accent == std::end(kAccents)) {
            out += t.substr(from, i - from);
            x += advance(font, code) * scale;
            continue;
        }
        out += accent->base;
        const auto letter = std::find_if(std::begin(kLetters[kind]), std::end(kLetters[kind]), [&](const Letter &l) { return l.base == accent->base; });
        const auto mark = std::find_if(std::begin(kMarks[kind]), std::end(kMarks[kind]), [&](const Mark &m) { return m.mark == accent->mark; });
        if (letter != std::end(kLetters[kind]) && mark != std::end(kMarks[kind])) {
            const float down = accent->mark == ',' ? letter->bottom - 1 - mark->top * mark->scale : letter->top - 1 - mark->bottom * mark->scale;
            append(c, std::string(1, accent->mark), x + (letter->middle - mark->middle * mark->scale) * scale, y + down * scale, scale * mark->scale, red, green, blue);
        }
        x += advance(font, static_cast<std::uint32_t>(accent->base)) * scale;
    }
    return out;
}

std::string without_accents(const std::string &t) {
    std::string out;
    for (std::size_t i = 0; i < t.size();) {
        const std::size_t from = i;
        const std::uint32_t code = next_code(t, i);
        const auto accent = std::find_if(std::begin(kAccents), std::end(kAccents), [&](const Accent &a) { return a.code == code; });
        if (accent == std::end(kAccents)) out += t.substr(from, i - from);
        else out += accent->base;
    }
    return out;
}

// PS2_LANGUAGE=pt keeps it on in a replay too: a recording made while playing in Portuguese only repeats that way.
bool portuguese() {
    static const bool asked = std::getenv("PS2_LANGUAGE") && std::strcmp(std::getenv("PS2_LANGUAGE"), "pt") == 0;
    if (const int shared = g_shared_language.load(std::memory_order_relaxed); shared >= 0) return shared != 0;
    return g_want_portuguese.load(std::memory_order_relaxed) && (asked || (!quick::replaying() && !quick::recording()));
}

const char *in_portuguese(const std::string &line) {
    static const std::unordered_map<std::string_view, const char *> table = [] {
        std::unordered_map<std::string_view, const char *> t;
        for (const Short &s : kShort) t.emplace(s.english, s.portuguese);
        return t;
    }();
    const auto it = table.find(line);
    return it == table.end() ? nullptr : it->second;
}

// The game breaks a paragraph into lines before it gets here. Each of its lines gets the words of the Portuguese one that belong to the
// same stretch of it, by length.
struct ParagraphAt {
    const Paragraph *now = nullptr;
    std::uint32_t list = 0;
    int done = 0;
} g_paragraph;

std::string words_between(const std::string &t, int from, int to, int of) {
    const int all = letters(t);
    std::string out;
    int before = 0;
    for (std::size_t i = 0; i < t.size();) {
        std::size_t end = t.find(' ', i);
        if (end == std::string::npos) end = t.size();
        const std::string word = t.substr(i, end - i);
        const int n = letters(word), middle = (2 * before + n) * of;  // twice the word's middle, in the English text's length
        if (middle >= 2 * from * all && (middle < 2 * to * all || to >= of)) out += (out.empty() ? "" : " ") + word;
        before += n;
        i = end + 1;
    }
    return out;
}

bool paragraph_line(const std::string &line, std::string &out, float &size) {
    const std::string part = line.substr(0, line.find('\x1F'));
    const int n = letters(part);
    if (!n) return false;
    const std::size_t first = part.find_first_not_of(' ');
    const std::string_view view = std::string_view(part).substr(first == std::string::npos ? 0 : first);
    const Paragraph *found = nullptr;
    const bool goes_on = g_paragraph.now && g_paragraph.list == g_list && g_paragraph.done + n <= g_paragraph.now->length;
    for (const Paragraph &p : kParagraphs)
        if (!goes_on && view.starts_with(p.start) && n <= p.length && (!found || std::strlen(p.start) > std::strlen(found->start))) found = &p;
    if (found) g_paragraph = {found, g_list, 0};
    else if (!goes_on) return false;
    const Paragraph &p = *g_paragraph.now;
    const std::string all = p.portuguese;
    out = words_between(all, g_paragraph.done, g_paragraph.done + n, p.length);
    g_paragraph.done += n;
    size = std::clamp(1.06f * static_cast<float>(p.length) / static_cast<float>(letters(without_accents(all))), 0.88f, 1.0f);
    return true;
}

// The line the text routine was called with, exchanged for the Portuguese one: around the same middle, or from the same left edge in the
// tables (the moves, the saved games).
void translate(Cpu &c) {
    if (!portuguese()) return;
    const std::uint32_t font = c.r[4].w[0];
    const std::string line = read_text(c.r[5].w[0]);
    std::string own;
    float size = 1;
    if (const char *known = in_portuguese(line)) {
        own = known;
    } else if (!paragraph_line(line, own, size)) {
        static std::set<std::string> missing;  // named once, to be added to game_text_pt.inc
        if (letters(line) > 2 && line.find_first_of("abcdefghijklmnopqrstuvwxyz") != std::string::npos && missing.size() < 500 && missing.insert(line).second)
            std::fprintf(stderr, "[text] no Portuguese for '%s'\n", line.c_str());
        return;
    }
    const float x = real(c.f[12]), scale = real(c.f[14]) * size;
    const bool from_left = x == 144.0f || x == 442.0f || x == 180.0f;
    const float left = from_left ? x : x + (text_width(font, line) * real(c.f[14]) - text_width(font, without_accents(own)) * scale) * 0.5f;
    own = plain(c, own, left, real(c.f[13]), scale, c.r[8].w[0], c.r[9].w[0], c.r[10].w[0]);
    if (own.size() > 250) own.resize(250);
    for (std::uint32_t i = 0; i <= own.size(); ++i) st8(kLine + i, i < own.size() ? static_cast<std::uint8_t>(own[i]) : 0);
    c.r[5].w[0] = kLine;
    c.r[6].w[0] = static_cast<std::uint32_t>(own.size());
    c.f[12] = bits(left);
    c.f[14] = bits(scale);
}

// --- the entries ---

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

// our entry, the index-th from 1, goes under the line the text routine was called with
void add_entry(Cpu &c, const Screen &screen, int index, const char *english) {
    const std::uint32_t font = c.r[4].w[0];
    const char *known = portuguese() ? in_portuguese(english) : nullptr;
    const std::string label = known ? known : english, line = read_text(c.r[5].w[0]);
    const float scale = real(c.f[14]), middle = real(c.f[12]) + text_width(font, line) * scale * 0.5f;
    const float y = real(c.f[13]) + (scale - screen.scale) * kRise;
    const bool lit = g_ours == index;
    const float own = lit ? scale : screen.scale;  // the game's highlight pulses: ours takes the size of its line
    const float x = middle - text_width(font, without_accents(label)) * own * 0.5f, own_y = y + screen.row * static_cast<float>(index) - (own - screen.scale) * kRise;
    const std::uint32_t blue = lit ? 0x00 : 0x80;
    append(c, plain(c, label, x, own_y, own, 0x80, 0x80, blue), x, own_y, own, 0x80, 0x80, blue);
}

// the line the text routine was called with, at another size around the same middle
void resize(Cpu &c, float scale) {
    const float before = real(c.f[14]);
    c.f[12] = bits(real(c.f[12]) + text_width(c.r[4].w[0], read_text(c.r[5].w[0])) * (before - scale) * 0.5f);
    c.f[13] = bits(real(c.f[13]) + (before - scale) * kRise);
    c.f[14] = bits(scale);
}

void begin_entries(Cpu &c, game_menu::Entry entry, bool lit, bool first, std::initializer_list<const char *> labels) {
    if (g_menu.entry != entry) g_ours = 0;
    g_menu.entry = entry;
    g_menu.count = static_cast<int>(labels.size());
    g_menu.list = g_list;
    g_menu.font = c.r[4].w[0];
    g_menu.frame = frames_run();
    g_menu.above = lit;
    g_menu.first = first;
    g_menu.followed = g_menu.next = false;
    if (!lit && frames_run() >= g_until) g_ours = 0;
    int index = 0;
    for (const char *label : labels) add_entry(c, g_menu.screen, ++index, label);
    if (g_ours) {  // the game lights the line above, but one of ours is the chosen one
        resize(c, g_menu.screen.scale);
        c.r[10].w[0] = 0x80;
    }
    g_art.store(true, std::memory_order_release);
}

struct {
    std::mutex lock;
    std::vector<game_menu::PageLine> lines;
    std::deque<game_menu::Press> presses;
    std::uint32_t drawn = 0;       // the list that has them
    float pulse = kMainScale;      // the size of the game's lit line now
} g_page;

bool page_on() {
    if (g_shared_language.load(std::memory_order_relaxed) >= 0) return false;  // a LAN game
    const std::lock_guard<std::mutex> hold(g_page.lock);
    return !g_page.lines.empty();
}

// The page's lines around the point x, y. The first one takes the place of the line the text routine was called with: the others copy its window.
void draw_page(Cpu &c, float middle, float centre) {
    const std::uint32_t font = c.r[4].w[0];
    std::vector<game_menu::PageLine> lines;
    {
        const std::lock_guard<std::mutex> hold(g_page.lock);
        lines = g_page.lines;
    }
    float high = 0;
    for (const auto &l : lines) high += l.entry ? kOwnRow : kSaidRow;
    float y = centre - high / 2;
    for (const auto &l : lines) {
        const float row = l.entry ? kOwnRow : kSaidRow, usual = l.entry ? kMainScale * kSmaller : kSaidScale;
        std::string text = without_accents(l.text);
        std::erase(text, '\x0E');
        const float width = std::max(1.0f, text_width(font, text));
        const float fits = std::min(usual, kMostWide / width), scale = l.lit ? fits * g_page.pulse / (kMainScale * kSmaller) : fits;
        float x = middle - width * scale / 2;
        const float top = y + row / 2 - kRise * scale;
        // plain pieces, and the lit letter of an address
        for (std::size_t at = 0; at < l.text.size();) {
            const bool one = l.text[at] == '\x0E';
            if (one) ++at;
            const std::size_t end = one ? std::min(at + 1, l.text.size()) : std::min(l.text.find('\x0E', at), l.text.size());
            const std::string piece = l.text.substr(at, end - at);
            const std::uint32_t blue = one || (l.lit && l.text.find('\x0E') == std::string::npos) ? 0x00 : 0x80;
            append(c, plain(c, piece, x, top, scale, 0x80, 0x80, blue), x, top, scale, 0x80, 0x80, blue);
            x += text_width(font, without_accents(piece)) * scale;
            at = end;
        }
        y += row;
    }
}

struct {
    bool first_lit = false, main_first = false;
    std::uint32_t first_font = 0, main_font = 0;
    float main_y = 0;  // where New Game stands, not lit
    std::uint64_t cancel = 0;  // the last frame in which Cancel was lit
} g_hook;

}  // namespace

void game_hook(Cpu &c, std::uint32_t pc) {
    auto &[first_lit, main_first, first_font, main_font, main_y, cancel] = g_hook;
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
    if (is(text, "New Game") && real(c.f[14]) > 1.1f && real(c.f[13]) > 150.0f && real(c.f[13]) < 200.0f) {
        g_main = g_list;
        main_font = font;
        main_first = lit;
        main_y = real(c.f[13]) + (real(c.f[14]) - kMainScale) * kRise;
    }
    const bool main = g_main == g_list && main_font == font && ld8(text) >= 0x20;
    if (main && lit) g_page.pulse = real(c.f[14]) * kSmaller;
    if (main && page_on()) {
        g_menu.known = true;
        g_menu.frame = frames_run();
        g_menu.list = 0;
        if (!is(text, "New Game") && g_page.drawn != g_list) {  // (New Game's own record is in the list, with the window the others copy)
            g_page.drawn = g_list;
            const std::uint32_t made = ld32(font);
            if (made >= kListStart && made < kListStart + kListSize) st8(made + 0x2B, 0);  // New Game itself: not seen
            const float middle = real(c.f[12]) + text_width(font, read_text(text)) * real(c.f[14]) * 0.5f;
            const std::uint32_t visible = c.r[7].w[0];
            draw_page(c, middle, g_hook.main_y + kMainRow + kRise * kMainScale);
            c.r[7].w[0] = visible;
            g_art.store(true, std::memory_order_release);
        }
        if (!is(text, "New Game")) c.r[5].w[0] = 0;
        return;
    }
    if (main) {  // five lines instead of three, around the same middle and closer together
        const float line = is(text, "New Game") ? -1.0f : is(text, "Continue") ? 0.0f : 1.0f;
        resize(c, real(c.f[14]) * kSmaller);
        const bool shared = g_shared_language.load(std::memory_order_relaxed) >= 0;  // a LAN game: three lines, and Cancel in place of Options
        c.f[13] = bits(real(c.f[13]) - kMainRow * line + kOwnRow * (shared ? line : line - 1.0f));
        if (shared) {
            g_menu.known = true;
            g_menu.frame = frames_run();
            g_menu.list = g_list;
            g_menu.count = 0;
            g_menu.above = g_menu.first = g_menu.followed = g_menu.next = false;
            g_ours = 0;
            if (line == 1.0f) {
                if (lit) cancel = frames_run();
                const std::string label = portuguese() ? "Cancelar" : "Cancel";
                const float scale = real(c.f[14]), y = real(c.f[13]);
                const float x = real(c.f[12]) + (text_width(font, read_text(text)) - text_width(font, label)) * scale * 0.5f;
                const std::uint32_t blue = lit ? 0x00 : 0x80;
                append(c, plain(c, label, x, y, scale, 0x80, 0x80, blue), x, y, scale, 0x80, 0x80, blue);
                c.r[5].w[0] = 0;
                return;
            }
            translate(c);
            return;
        }
    }
    if (starts(text, "Game Paused")) {
        g_paused = g_list;
    } else if (main && is(text, "Continue")) {
        g_menu.known = true;
        g_menu.screen = {kOwnRow, kMainScale * kSmaller};
        begin_entries(c, game_menu::Entry::lan, lit, main_first, {"LAN", portuguese() ? "Português" : "English"});
    } else if (starts(text, "Subtitles: ") || (paused && is(text, "Options"))) {
        g_menu.known = measure(c, lit, g_menu.screen);
        if (g_menu.known) begin_entries(c, game_menu::Entry::settings, lit, paused && first_lit, {"More Settings"});
    } else if (g_menu.known && g_menu.list == g_list && g_menu.font == font && ld8(text) >= 0x20) {  // (a hint like "Exit" starts with a button)
        if (!g_menu.followed) g_menu.next = lit;
        g_menu.followed = true;
        c.f[13] = bits(real(c.f[13]) + g_menu.screen.row * static_cast<float>(g_menu.count));
    }
    translate(c);
}

namespace game_menu {

static std::uint16_t directions(std::uint16_t buttons, std::uint8_t left_y) {
    return static_cast<std::uint16_t>(buttons | (left_y < 0x40 ? kUp : 0) | (left_y > 0xC0 ? kDown : 0));
}

void filter_pads(std::uint16_t *const (&buttons)[2], std::uint8_t *const (&left_y)[2], bool replaying) {
    const auto only = [&](std::uint16_t first) {  // the game gets this from the first controller, and nothing else
        *buttons[0] = first, *buttons[1] = 0;
        *left_y[0] = *left_y[1] = 0x80;
    };
    if (g_card.kind != Card::none && g_card.frame + 4 >= frames_run() && frames_run() - g_card.since <= kCardPatience) {
        only(card_buttons());
        return;
    }
    const std::uint16_t second = directions(*buttons[1], *left_y[1]), held = directions(*buttons[0], *left_y[0]) | second;
    const std::uint16_t pressed = held & ~g_before;
    g_before = held;
    if (g_quiet > 0) --g_quiet, g_eaten = 0xFFFF;
    else g_eaten &= held;
    if (on_screen() && page_on()) {
        const std::lock_guard<std::mutex> hold(g_page.lock);
        using enum Press;
        constexpr std::pair<std::uint16_t, Press> kKeys[] = {{kUp, up}, {kDown, down}, {kLeft, left}, {0x20, right}, {kCross, choose}, {0x1000, back}, {0x2000, back}, {0x0008, start}};
        for (const auto &[bit, press] : kKeys)
            if (pressed & bit && g_page.presses.size() < 16) g_page.presses.push_back(press);
        g_eaten = held;  // nothing reaches the game, nor when the page closes with a button held
        // behind the page the game's own light goes up to New Game, where the host then begins
        only(!g_hook.main_first && frames_run() % 16 < 4 ? kUp : 0);
        return;
    }
    if (g_hook.cancel && g_hook.cancel + 8 >= frames_run() && pressed & kCross) {
        g_eaten |= kCross;
        if (!replaying) g_open_port.store(0), g_open.store(Entry::cancel, std::memory_order_release);
    }
    if (on_screen()) {
        if (g_ours) {
            const Entry chosen = g_menu.entry == Entry::lan && g_ours == 2 ? Entry::language : g_menu.entry;
            if (pressed & kUp) {
                --g_ours;
                g_eaten |= kUp;
            } else if (pressed & kDown) {
                if (g_ours < g_menu.count) {
                    ++g_ours;
                    g_eaten |= kDown;
                } else {
                    g_ours = 0;  // the game goes on to its own next line by itself
                }
            } else if (pressed & (chosen == Entry::language ? kCross | kSides : kCross)) {
                g_eaten |= pressed & kCross;
                if (!replaying) g_open_port.store(pressed & second ? 1 : 0), g_open.store(chosen, std::memory_order_release);
            }
            if (g_ours) g_eaten |= held & kSides;
        } else if (g_menu.above && (pressed & kDown)) {
            g_ours = 1;
            g_eaten |= kDown;
        } else if ((g_menu.followed ? g_menu.next : g_menu.first) && (pressed & kUp)) {
            g_ours = g_menu.count;  // the game goes to the line above ours meanwhile
            g_until = frames_run() + 30;
        }
    } else {
        g_ours = 0;
    }
    for (int p = 0; p < 2; ++p) {
        *buttons[p] &= static_cast<std::uint16_t>(~g_eaten);
        if ((g_eaten & kUp && *left_y[p] < 0x40) || (g_eaten & kDown && *left_y[p] > 0xC0)) *left_y[p] = 0x80;
    }
}

Entry take_open_request(int &port) {
    const Entry e = g_open.exchange(Entry::none, std::memory_order_acq_rel);
    port = g_open_port.load();
    return e;
}
bool in_front_end() { return on_screen() && g_paused != g_menu.list; }
void set_portuguese(bool on) { g_want_portuguese.store(on, std::memory_order_relaxed); }
void set_page(const std::vector<PageLine> &lines) {
    const std::lock_guard<std::mutex> hold(g_page.lock);
    if (lines.empty() || g_page.lines.empty()) g_page.presses.clear();
    g_page.lines = lines;
}
Press take_page_press() {
    const std::lock_guard<std::mutex> hold(g_page.lock);
    if (g_page.presses.empty()) return Press::none;
    const Press p = g_page.presses.front();
    g_page.presses.pop_front();
    return p;
}
bool speaks_portuguese() { return portuguese(); }
void set_shared_language(int on) { g_shared_language.store(on, std::memory_order_relaxed); }
void restart() {
    g_list = 1;
    g_paused = g_main = 0;
    g_menu = {};
    g_ours = 0;
    g_until = 0;
    g_quiet = 20;
    g_eaten = g_before = 0xFFFF;  // what is held now (the press on Play) is not for the menu that comes: it counts once it was let go
    g_card = {};
    g_paragraph = {};
    g_hook = {};
}
bool art_ready() { return g_art.load(std::memory_order_acquire); }

}  // namespace game_menu

game_menu::Place game_menu::place() {
    constexpr std::uint32_t kLevelName = 0x1BF0B45, kGlobals = 0x222594, kPlayers[] = {0x7043, 0x7044, 0x73FC};  // the scripts' variables that hold the players (coop3.cpp)
    game_menu::Place p;
    std::string name;
    for (std::uint32_t a = kLevelName; name.size() < 31; ++a) {
        const char c = static_cast<char>(ld8(a));
        if (!c) break;
        if (c == ' ') {  // "12_99 L4_SanFrancisco": the name is the last word
            name.clear();
            continue;
        }
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-') return p;  // something else is there: no level is loaded
        name += c;
    }
    for (const char *extra : {"Shared_", "_Shared"})
        if (const std::size_t at = name.find(extra); at != std::string::npos) name.erase(at, 7);
    if (name.size() < 3) return p;
    std::copy(name.begin(), name.end(), p.level);
    const std::uint32_t globals = ld32(kGlobals);
    if (globals < 0x100000 || globals >= kRamSize - 0x3000) return p;
    for (const std::uint32_t id : kPlayers) p.players += ld32(globals + 0x1004 + 4 * (id - 0x7000)) != 0;
    for (int i = 0; i < 2; ++i) {  // (the table of objects: object() of coop3.cpp)
        const std::uint32_t handle = ld32(globals + 0x1004 + 4 * (kPlayers[i] - 0x7000));
        const std::uint32_t entry = globals + 8 * (handle & 511);
        if (!handle || entry < 0x100000 || entry >= kRamSize - 16 || ld32(entry) != handle) continue;
        const std::uint32_t body = ld32(entry + 4);
        if (body < 0x100000 || body >= kRamSize - 0x400) continue;
        for (std::uint32_t k = 0; k < 3; ++k) p.at[i][k] = std::bit_cast<float>(ld32(body + 0x50 + 4 * k));
        p.form[i] = ld32(body + 0x1E8);
    }
    return p;
}

}  // namespace ps2
