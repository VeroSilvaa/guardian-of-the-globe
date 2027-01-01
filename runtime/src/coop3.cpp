// The third player (docs/COOP-3-jogadores.md). The game's scripts are words in memory: one of them copies both controllers into lists with an entry
// for each player, another makes player 2 when the second controller presses Start. Here, in memory only and only with PS2_COOP3=1:
//   - the lists move to a free place with room for three entries;
//   - the script's loop over the controllers goes to three, and its calls go to the functions below, which answer for the third one and pass the
//     first two on to the game's own;
//   - the script that makes player 2 gets a copy of that part for player 3;
//   - every character's script, which takes player 2's life and energy when its number is not 0, asks a function below for them, and builds
//     player 3's panel with the part for player 1 (the left side), its height changed to the bottom of the screen.
// Everything the third player adds lives in the game's memory, so a saved state holds it.
#include "ps2/coop3.hpp"

#include "ps2/generated.hpp"
#include "ps2/os.hpp"
#include "ps2/system.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <initializer_list>

namespace ps2::coop3 {
namespace {

constexpr std::uint32_t kFree = 0xC0000;            // memory the game leaves alone
constexpr std::uint32_t kLists = kFree;             // 16 lists of 32 bytes
constexpr std::uint32_t kPad = kFree + 0x400;       // the third controller: held, pressed, released, connected, left x, y, right x, y
constexpr std::uint32_t kJoin = kFree + 0x800;      // the script that makes players 2 and 3
constexpr std::uint32_t kChange = kFree + 0xA00;    // what that script does when player 3 changes into an alien
constexpr std::uint32_t kDrop = kFree + 0xA40;      // and when player 3 leaves
constexpr std::uint32_t kPause = kFree + 0xB00;     // the pause menu's additions
constexpr std::uint32_t kButton = kFree + 0xE00;    // its line "Drop Player Three"
constexpr std::uint32_t kLeave = 0x1C4DA159, kSend = 0x16C660, kAlive = 0x16FF88;
constexpr std::uint32_t kHold = 0x85839BF7;
// A scene's messages to the players, always to each of them: held (2) and let go (3), and what goes with it. They must reach 2 and 3 alike.
constexpr bool scene_message(std::uint32_t what) { return what == kHold || what == 0x6F3C2BDF || what == 0x776FF74C || what == 0x945DA9E5; }
constexpr std::uint32_t kHidePanels = 0xD4A91EC4, kShowPanels = 0xD491FEC9;  // the messages that hide the players' panels (a talk) and bring them back  // the message that holds a player in a scene (2) and lets it go (3)
constexpr std::uint32_t kSendStub = 0xC1000 + 4 * 21;  // kStubs + 4 * 21: through it, a hold to player 2 also holds player 3  // the message that ends a character, the calls that send one and ask for one
constexpr std::uint32_t kBack = kFree + 0xEC0;     // what the script that makes the players does a while after player 3 fell
constexpr std::uint32_t kFallen = kFree + 0xF80;   // who else fell meanwhile, one bit each, and that script's object
constexpr std::uint32_t kSpawn = kFree + 0xFA0;    // players 2 and 3 (place_new): their object, the frames it was missing, the frames still to wait
constexpr std::uint32_t kStubs = kFree + 0x1000;    // addresses the script calls; the code is third_pad below
constexpr std::uint32_t kGlobals = 0x222594;        // points at the scripts' global block
constexpr std::uint32_t kVariables = 0x1004;        // variable 0x7000 in that block
constexpr std::uint32_t kThird = 0x73FC;            // a variable no script uses: player 3
constexpr std::uint32_t kThirdData = 0x73FD;        // another: what player 3 keeps from one character to the next (0x7047 and 0x7048 for the others)
constexpr std::uint32_t kDataKind = 0x781814, kDataHash = 0x3F61B67A;  // what those are made of
constexpr std::uint32_t kPauseThird = 0x73FE;       // player 3 for the pause (frame): not yet when it came into a level by itself
constexpr std::uint32_t kSecondHere = 0x73FA;       // what other scripts take for player 2: player 3 when 2 is not playing
constexpr std::uint32_t kSecondFar = 0x73F9;        // for the camera, which keeps two in the picture: of the two farthest apart, the second
constexpr std::uint32_t kFirstFar = 0x73F7;         // and the first (the camera's reads of player 1)
constexpr std::uint32_t kMiddle = 0x17F260;         // only the camera calls it with the players
constexpr std::uint32_t kSecondNear = 0x73FB;       // and what one that measures distances does: the nearer of the two to the character that asks
constexpr std::uint32_t kCharacter = 0xCF00;        // how far before that place a character's script begins, at the most
constexpr std::uint32_t kLevelScripts = 0x800000;  // the ones before it are always there: they look after the controllers and the discs
constexpr std::uint32_t kScriptsEnd = 0x1B00000;    // no script was seen past it
constexpr std::uint32_t kPlace = 0x50;              // in a character's object, which is also its script's context: x, y, z
constexpr std::uint32_t kDistance = 0x17E9D0;
constexpr std::uint32_t kFrame = 504;               // in a script's context: its registers. A character's first one is its player's number, 0 to 2
constexpr std::uint32_t kSprite = 0x179410;         // makes a picture of the panel: which one, x, y (0 is the middle, down is positive)
constexpr std::uint32_t kComboKeys = 0x16E2B0, kMake = 0x169320;  // a text at a place (the move's buttons); makes an object
constexpr std::uint32_t kMoveSprite = 0x179828;     // moves one: the picture, x, y
constexpr std::uint32_t kRumble = 0x184DA0;          // a rumble: controller (0 or 1), strength, fade a frame
int g_rumble = 0, g_rumble_fade = 1;                   // the third controller's: strength now (0 to 255), and what goes each frame
constexpr std::uint32_t kTouch = 0x168128;          // is a character touching this thing (a plate to press, ...)
constexpr std::uint32_t kMeasure = 0x17E308;        // what a thing of the level calls with a player (the fire Heatblast takes in): through kMeasureStub
constexpr std::uint32_t kGround = 0x166200;        // gives a character what is drawn under it: the red ring, the blue one or a plain shadow
constexpr std::uint32_t kEvent = kFree + 0x3000;    // the boss's event for one player (patch_event), up to kFree + 0x4000
constexpr std::uint32_t kRing = kFree + 0x2000;     // the green ring: a copy of the red one
constexpr std::uint32_t kRings[] = {kRing, kFree + 0x5000};  // two of them, by the model each was made from (at +4); kRingSize + 0x20 each
constexpr std::uint32_t kLastRing = kFree + 0x4F3C;  // the one given last
constexpr std::uint32_t kRingSize = 0xB60, kShadowName = 0x64616853, kRingsName = 0x676E6972;  // "Shad", "ring"
constexpr float kPanelDown = 316.0f;                // from the top panel's place to the third one's

// what the controller script calls, in the order of its calls; each takes the number of the controller
constexpr std::array<std::uint32_t, 10> kReads = {0x177238, 0x177290, 0x1772E8, 0x177340, 0x177398, 0x177400, 0x177468, 0x1775C0, 0x177628, 0x177690};

struct Pad {
    std::uint16_t buttons = 0;
    std::uint8_t axes[4] = {0x80, 0x80, 0x80, 0x80};
    bool connected = false;
};
Pad g_pad;
// where the search for the scripts is, and what it found (frame, look_for_scripts), and which rings this run made (ground)
constexpr unsigned kNoLevel = 300;  // a fall and the way back take under 2 seconds; without the level's scripts each frame counts for five
struct Search {
    std::uint32_t loop = 0, join = 0, pause = 0, at = 0x100000, level_at = 0x800000;
    unsigned rings_made = 0, absent = kNoLevel;  // frames without player 1's character
};
Search g_search;
std::uint32_t g_characters[8] = {};  // where each character's script reads its player's data

std::uint32_t word(float v) {
    std::uint32_t w;
    std::memcpy(&w, &v, 4);
    return w;
}
float real(std::uint32_t w) {
    float v;
    std::memcpy(&v, &w, 4);
    return v;
}

// the game's own curve (0x18D7B0): nothing within 40 of the middle, then up to 1
float tilt(int x) {
    int v = 128 - x;
    if (v < 0) --v;
    if (v >= -40 && v <= 40) return 0.0f;
    v = (v > 0 ? v - 40 : v + 40) * 128 / 88;
    return static_cast<float>(v) / 128.0f;
}

// Player 3 fell and waits to be made again (the script's r0A is 2, or its bit in kFallen): its Start would make it at once a second time, where the
// level makes player 2, and then the fall's script makes another one (two of player 3, one left over). Players 1 and 2 cannot join while down.
bool third_down() {
    if (ld32(kFallen) & 4u) return true;
    const std::uint32_t script = ld32(kFallen + 4);
    if (script < 0x100000 || script >= kRamSize - 0x400) return false;
    const std::uint32_t regs = ld32(script + kFrame);
    return regs >= 0x100000 && regs < kRamSize - 0x400 && ld32(regs + 4 * 0x0A) == 2;
}

std::uint32_t variable(std::uint32_t id);
std::uint32_t object(std::uint32_t handle);
unsigned g_auto_start = 0;  // frames left of Start pressed for player 3 by itself: it was in the last level, and comes into the next one
unsigned g_start_ago = 1000;   // frames since player 3 held Start: the pause, which reads a list the level makes again, opened by itself after a fall
bool g_came_alone = false;      // that Start has just brought it in
std::uint32_t g_auto_from = 0;  // player 3's handle when that began: a new one (it is made) ends it at once, before a second Start pauses the game
std::uint32_t variable(std::uint32_t id);
std::uint32_t object(std::uint32_t handle);

void take_pad() {
    const std::uint32_t before = ld32(kPad);
    std::uint32_t held = g_pad.connected ? static_cast<std::uint32_t>((g_pad.buttons & 0xFFu) << 8 | g_pad.buttons >> 8) : 0u;  // in the game's order of the two bytes
    if (g_auto_start && (ld32(variable(kThird)) != g_auto_from || object(ld32(variable(kThird))))) g_auto_start = 0, g_came_alone = true;
    if (g_auto_start && g_pad.connected) held |= (--g_auto_start % 90) >= 80 ? 0x0800u : 0u;  // 10 frames in each 1.5 s, until it is in (a second Start would pause)
    if (third_down()) held &= ~0x0800u;  // no Start while down
    g_start_ago = held & 0x0800u ? 0 : std::min(g_start_ago + 1, 1000u);
    st32(kPad, held);
    st32(kPad + 4, held & ~before);
    st32(kPad + 8, before & ~held);
    st32(kPad + 12, g_pad.connected ? 3u : 0u);
    static const bool trace = std::getenv("PS2_COOP3_TRACE") != nullptr;
    if (trace && ((held & ~before) & 0x0800u)) std::fprintf(stderr, "[coop3] player 3 pressed Start\n");
    static bool was = false;
    if (trace && was != g_pad.connected) std::fprintf(stderr, "[coop3] third controller %s\n", g_pad.connected ? "connected" : "gone");
    was = g_pad.connected;
    const std::uint8_t *a = g_pad.axes;
    const bool there = g_pad.connected;
    st32(kPad + 16, word(there ? tilt(255 - a[2]) : 0.0f));
    st32(kPad + 20, word(there ? tilt(a[3]) : 0.0f));
    st32(kPad + 24, word(there ? tilt(255 - a[0]) : 0.0f));
    st32(kPad + 28, word(there ? tilt(a[1]) : 0.0f));
}

std::uint32_t length(std::uint32_t at) {
    const float x = real(ld32(at)), y = real(ld32(at + 4));
    return word(std::min(1.0f, std::sqrt(x * x + y * y)));
}

// The controller script keeps, for each player, lists of its own (the button style, the buttons it maps, ...) with room for two: the third
// player's entry went past the end, over the next list (the style of player 3 over the header of the button list, so a button was taken for
// another: the boss's event saw the wrong one). Each of them with two entries is copied to a place with three, the third as the second.
constexpr std::uint32_t kOwnLists = kFree + 0x4800, kOwnListsEnd = kFree + 0x4F00;
std::uint32_t variable(std::uint32_t id);
std::uint32_t object(std::uint32_t handle);
std::uint32_t g_lists_fixed = 0;
// The panels are hidden (a talk, a scene: "hide" went to player 1, "show" not yet), and to which player 3 that was told. A player 3 who comes in
// meanwhile (Start in a talk, back after a fall) is told too, from its controller's read (third_pad).
// The game's list of pictures on the screen (0x179410 makes one): the first at +4104, each one's next at +4, its owner at +8, its kind at +0x10 and, for
// a flat one (kFlat), what is drawn of it at +0x14. Those are in a list of their own, in the order they were made: +0x50 the one under it, +0x54 the one
// over it, +0x58 the list (the lowest, the highest). Player 3's panel, at the bottom, is made again in each change, over the box of a talk that was there:
// while a talk is shown, what of the panel is over the box goes right under it (players 1 and 2 have theirs at the top, away from it).
constexpr std::uint32_t kPictures = 0x270000 - 1440, kFlat = 0x2363E8;
constexpr std::uint32_t kTalkLine = 0x266840;  // the line of a talk being shown, 0 with none
void panel_under_talks(std::uint32_t own1, std::uint32_t own2, std::uint32_t own3) {
    static const bool off = std::getenv("PS2_COOP3_PANEL_FRONT") != nullptr;
    if (off || !own3 || !ld32(kTalkLine)) return;
    const auto valid = [](std::uint32_t a) { return a >= 0x100000 && a < kRamSize - 0x100 && !(a & 3); };
    std::array<std::uint32_t, 64> mine{};
    std::size_t count = 0;
    std::uint32_t boxes[16], list = 0;
    std::size_t others = 0;
    std::uint32_t at = ld32(kPictures + 4104);
    for (int n = 0; valid(at) && n < 1000; ++n, at = ld32(at + 4)) {
        const std::uint32_t owner = ld32(at + 8), drawn = ld32(at + 0x14);
        if (ld32(at + 0x10) != kFlat || !valid(drawn)) continue;
        if (owner == own3) {
            if (count < mine.size()) mine[count++] = drawn;
            list = ld32(drawn + 0x58);
        } else if (owner != own1 && owner != own2 && others < std::size(boxes)) {
            const float y = real(ld32(drawn + 8)) / 16.0f - 2048.0f;  // the box: in the lower part of the screen, and not transparent
            if (y > 60.0f && y < 224.0f && ld32(drawn + 0xC0) >> 24) boxes[others++] = drawn;
        }
    }
    if (!count || !others || !valid(list)) return;
    const auto own = [&](std::uint32_t d) { return std::find(mine.begin(), mine.begin() + count, d) != mine.begin() + count; };
    std::uint32_t lowest = 0;  // the lowest part of the box, from the top of the list down; and what of the panel is over it, in that order
    std::array<std::uint32_t, 64> over{};
    std::size_t moves = 0, before = 0;
    std::uint32_t d = ld32(list + 4);
    for (int n = 0; valid(d) && n < 1000; ++n, d = ld32(d + 0x50)) {
        if (own(d) && moves < over.size()) over[moves++] = d;
        else if (std::find(boxes, boxes + others, d) != boxes + others) lowest = d, before = moves;
    }
    if (!lowest || d) return;  // (the list ends with 0: anything else is no such list)
    std::uint32_t place = lowest;
    for (std::size_t i = 0; i < before; ++i) {
        const std::uint32_t node = over[i], under = ld32(node + 0x50), above = ld32(node + 0x54);
        st32(above ? above + 0x50 : list + 4, under);
        st32(under ? under + 0x54 : list, above);
        const std::uint32_t next = ld32(place + 0x50);
        st32(node + 0x50, next), st32(node + 0x54, place), st32(place + 0x50, node);
        st32(next ? next + 0x54 : list, node);
        place = node;
    }
}
constexpr std::uint32_t kTalkTo = kFree + 0x4F20;  // the player 3 whose panel a talk hid (older versions; a saved state keeps it)
// PS2_COOP3_NO_PANELS=1: player 3's panel stays when player 1's is hidden. How many hides player 1 has (its panel shows at 0), the player 3 hidden with it
bool panels_to_three() {
    static const bool on = !std::getenv("PS2_COOP3_NO_PANELS");
    return on;
}
constexpr std::uint32_t kHideCount = kFree + 0x4F24, kHiddenTo = kFree + 0x4F28;
constexpr std::uint32_t kMessage = 0xC0000 + 0x4F00;  // the message given then: to, what, 0, 0 (and the answer)  // the controller script whose lists were last looked at (forgotten when a state is loaded)
void widen_lists(std::uint32_t regs) {
    if (regs < 0x100000 || regs >= kRamSize - 0x400) return;
    // The header: a count of users, then the words of one entry (high half) and the entries (low half). An entry of player 3 already written
    // past the end (a state saved before this) left the next list's header zero: that one is taken to be of the same kind as the list before it.
    static std::uint32_t next = kOwnLists;
    std::uint32_t &fixed_regs = g_lists_fixed;
    // Where the game makes them (from the registers) and of what kind: a header player 3 wrote over (in a state saved before this version: the
    // button map r11 under the end of r10, so the square was no longer the square) is written again, when the script is this one
    struct Made { std::uint8_t k; std::uint16_t at, kind; };
    static constexpr Made kMade[] = {{0x1B, 0x238, 1}, {0x0B, 0x248, 1}, {0x0D, 0x258, 1}, {0x0C, 0x268, 1}, {0x04, 0x278, 1}, {0x05, 0x288, 1},
        {0x03, 0x298, 1}, {0x02, 0x2A8, 1}, {0x08, 0x2B8, 1}, {0x09, 0x2C8, 1}, {0x07, 0x2D8, 1}, {0x06, 0x2E8, 1}, {0x0E, 0x2F8, 1},
        {0x1D, 0x308, 3}, {0x1E, 0x328, 3}, {0x0F, 0x348, 1}, {0x14, 0x358, 0x14}, {0x10, 0x400, 0xC}, {0x11, 0x468, 4}, {0x12, 0x490, 1}, {0x13, 0x4A0, 4}};
    if (regs != fixed_regs) {
        // copies a saved state already has: the next ones go after them
        next = kOwnLists;
        for (std::uint32_t k = 0; k < 0x60; ++k) {
            const std::uint32_t v = ld32(regs + 4 * k);
            if (v < kOwnLists + 8 || v >= kOwnListsEnd) continue;
            const std::uint32_t end = v - 8 + ((8 + 3 * 4 * (ld32(v - 4) >> 16) + 15) & ~15u);
            next = std::max(next, end);
        }
        int same = 0;
        for (const Made &m : kMade) same += ld32(regs + 4 * m.k) == regs + m.at;
        for (const Made &m : kMade) {
            const std::uint32_t old = regs + m.at;
            if (same < 2 || ld32(regs + 4 * m.k) != old || ld32(old - 4) == (static_cast<std::uint32_t>(m.kind) << 16 | 2)) continue;
            st32(old - 8, 1), st32(old - 4, static_cast<std::uint32_t>(m.kind) << 16 | 2);
            // under r10's third entry (12 words) are r11 and r12 whole: what the game puts there (triangle, circle, cross, square for each)
            if (m.k == 0x11) for (std::uint32_t i = 0; i < 8; ++i) st32(old + 4 * i, 0x10u << (i & 3));
            if (m.k == 0x12) st32(old, 0), st32(old + 4, 0);
            if (std::getenv("PS2_COOP3_TRACE")) std::fprintf(stderr, "[coop3] the controller script's list r%02X had its header written over: made again\n", m.k);
        }
    }
    std::uint32_t last_end = 0, last_kind = 0, moves = 0, from[48], into[48];
    // The controller lists of the game's variables 0x7028 to 0x7036 (held, pressed, ..., the actions) are these registers of that script: it
    // writes some of them through the register (the action of the boss's event button, in r0E). They are the lists move_lists made, with room
    // for three: the register and every other word that pointed at the old list (or at the copy an older version made) point there.
    static constexpr std::pair<std::uint8_t, std::uint16_t> kVariables[] = {{0x1B, 0x7028}, {0x0B, 0x7029}, {0x0D, 0x702A}, {0x0C, 0x702B},
        {0x04, 0x702C}, {0x05, 0x702D}, {0x03, 0x702E}, {0x02, 0x702F}, {0x08, 0x7030}, {0x09, 0x7031}, {0x07, 0x7032}, {0x06, 0x7033}, {0x0E, 0x7036}};
    static constexpr std::uint16_t kWhereOf[0x20] = {0, 0, 0x2A8, 0x298, 0x278, 0x288, 0x2E8, 0x2D8, 0x2B8, 0x2C8, 0, 0x248, 0x268, 0x258, 0x2F8, 0,
                                                     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x238, 0, 0, 0, 0};
    for (const auto &[k, id] : kVariables) {
        const std::uint32_t list = ld32(variable(id)), now = ld32(regs + 4 * k), old = regs + kWhereOf[k];
        if (list < kLists || list >= kLists + 0x200 || now == list) continue;
        if (now >= 0x100000 && now != old && moves < std::size(from)) from[moves] = now, into[moves] = list, ++moves;
        if ((now >= kOwnLists && now < kOwnListsEnd) || now == old) {
            if (moves < std::size(from)) from[moves] = old, into[moves] = list, ++moves;
            if (now >= kOwnLists && now < kOwnListsEnd && moves < std::size(from)) from[moves] = now, into[moves] = list, ++moves;
        }
        st32(regs + 4 * k, list);
    }
    for (std::uint32_t k = 0; k < 0x60; ++k) {
        const std::uint32_t v = ld32(regs + 4 * k);
        if (v < 0x100008 || v >= kRamSize - 0x200 || (v & 3) || (v >= kOwnLists && v < kOwnListsEnd)) continue;
        std::uint32_t head = ld32(v - 4);
        if (head == 0 && ld32(v - 8) == 0 && last_kind && v - 8 == last_end) head = last_kind << 16 | 2;
        const std::uint32_t kind = head >> 16;
        if ((head & 0xFFFF) != 2 || kind == 0 || kind > 0x40 || ld32(v - 8) > 0x10) continue;
        const std::uint32_t size = 8 + 3 * 4 * kind;
        if (next + size > kOwnListsEnd) next = kOwnLists;  // (a script made again: its old copies are no longer used)
        const std::uint32_t to = next;
        next += (size + 15) & ~15u;
        st32(to, 1), st32(to + 4, kind << 16 | 3);
        for (std::uint32_t i = 0; i < kind; ++i) {
            st32(to + 8 + 4 * i, ld32(v + 4 * i));
            st32(to + 8 + 4 * (kind + i), ld32(v + 4 * (kind + i)));
            st32(to + 8 + 4 * (2 * kind + i), ld32(v + 4 * (kind + i)));  // player 3 as player 2
        }
        last_end = v + 2 * 4 * kind, last_kind = kind;
        st32(regs + 4 * k, to + 8);
        if (moves < std::size(from)) from[moves] = v, into[moves] = to + 8, ++moves;
        if (std::getenv("PS2_COOP3_TRACE")) std::fprintf(stderr, "[coop3] the controller script's list r%02X (%X, kind %X) has room for three\n", k, v, head >> 16);
    }
    // A state saved by the version that moved them without the rest (below): the lists it left behind are where the game made them
    if (regs != fixed_regs) {
        static constexpr std::pair<std::uint8_t, std::uint16_t> kWhere[] = {{0x1B, 0x238}, {0x0B, 0x248}, {0x0D, 0x258}, {0x0C, 0x268}, {0x04, 0x278},
            {0x05, 0x288}, {0x03, 0x298}, {0x02, 0x2A8}, {0x08, 0x2B8}, {0x09, 0x2C8}, {0x07, 0x2D8}, {0x06, 0x2E8}, {0x0E, 0x2F8}, {0x1D, 0x308},
            {0x1E, 0x328}, {0x0F, 0x348}, {0x14, 0x358}, {0x10, 0x400}, {0x13, 0x4A0}};
        for (const auto &[k, off] : kWhere) {
            const std::uint32_t now = ld32(regs + 4 * k), old = regs + off;
            if (now < kOwnLists || now >= kOwnListsEnd || old >= kRamSize - 16) continue;
            const std::uint32_t kind = ld32(now - 4) >> 16, head = ld32(old - 4);
            if (head != (kind << 16 | 2) && head != 0) continue;
            if (moves < std::size(from)) from[moves] = old, into[moves] = now, ++moves;
        }
    }
    fixed_regs = regs;
    // Other scripts keep the same lists (the boss's event reads the button there): every word that points at a list moved points at its copy
    if (!moves) return;
    std::uint32_t lo = ~0u, hi = 0;
    for (std::uint32_t i = 0; i < moves; ++i) lo = std::min(lo, from[i]), hi = std::max(hi, from[i]);
    int changed = 0;
    for (std::uint32_t p = 0x100000; p + 4 <= kRamSize; p += 4) {
        const std::uint32_t x = ld32(p);
        if (x < lo || x > hi) continue;
        for (std::uint32_t i = 0; i < moves; ++i)
            if (x == from[i]) { st32(p, into[i]), ++changed; break; }
    }
    if (std::getenv("PS2_COOP3_TRACE")) std::fprintf(stderr, "[coop3] %d words pointed at the controller lists moved (%u lists)\n", changed, moves);
}

// Called from player 3's own script, each frame (its bars move).
void talk_panel(Cpu &c, std::uint32_t depth) {
    // a player 3 who came in (or changed into an alien) while player 1's panel is hidden: hidden too
    if (ld32(kHideCount) && panels_to_three()) {
        const std::uint32_t three = ld32(variable(kThird));
        if (three && object(three) && three != ld32(kHiddenTo)) {
            st32(kHiddenTo, three);
            const auto r4 = c.r[4], r5 = c.r[5], r6 = c.r[6], r31 = c.r[31];
            st32(kMessage, three), st32(kMessage + 4, kHidePanels), st32(kMessage + 8, 0), st32(kMessage + 12, 0);
            c.r[5].w[0] = kMessage, c.r[6].w[0] = kMessage;
            call(c, kSend, depth + 1);
            if (c.pc & kUnwind) return;
            c.r[4] = r4, c.r[5] = r5, c.r[6] = r6, c.r[31] = r31;
            if (std::getenv("PS2_COOP3_TRACE")) std::fprintf(stderr, "[coop3] player 3 came in while the panels were hidden: its panel hidden too\n");
        }
    }
    // (a state saved by the version that hid the panel in a talk: back)
    if (const std::uint32_t to = ld32(kTalkTo)) {
        st32(kTalkTo, 0);
        if (!object(to)) return;
        const auto r4 = c.r[4], r5 = c.r[5], r6 = c.r[6], r31 = c.r[31];
        st32(kMessage, to), st32(kMessage + 4, kShowPanels), st32(kMessage + 8, 0), st32(kMessage + 12, 0);
        c.r[5].w[0] = kMessage, c.r[6].w[0] = kMessage;
        call(c, kSend, depth + 1);
        if (c.pc & kUnwind) return;
        c.r[4] = r4, c.r[5] = r5, c.r[6] = r6, c.r[31] = r31;
    }
}

// r5: where the answer goes, r6: the arguments (as every function a script calls)
void third_pad(Cpu &c, std::uint32_t entry, std::uint32_t depth) {
    const std::uint32_t which = entry - 1;
    if (which == 0 && ld32(c.r[6].w[0]) == 0) widen_lists(ld32(c.r[4].w[0] + kFrame));
    if (ld32(c.r[6].w[0]) != 2) {
        call(c, kReads[which], depth + 1);
        return;
    }
    std::uint32_t answer = 0;
    switch (which) {
    case 0:  // the script asks for this one first, once in each of the game's frames
        take_pad();
        answer = ld32(kPad + 12);
        break;
    case 1: case 2: case 3:
        answer = ld32(kPad + 4 * (which - 1));
        break;
    case 4: case 5: answer = ld32(kPad + 16 + 4 * (which - 4)); break;
    case 6: answer = length(kPad + 16); break;
    case 7: case 8: answer = ld32(kPad + 24 + 4 * (which - 7)); break;
    default: answer = length(kPad + 24); break;
    }
    st32(c.r[5].w[0], answer);
    c.budget -= 20;
    c.pc = c.r[31].w[0];
}

std::uint32_t variable(std::uint32_t id) { return ld32(kGlobals) + kVariables + 4 * (id - 0x7000); }

// the number of the player whose character runs the script that calls
std::uint32_t player_of(const Cpu &c) { return ld32(ld32(c.r[4].w[0] + kFrame)); }

// The rings are models with a colour at each corner. The script names them in a list: red, blue, plain, 0x20 bytes apart. It gives a ring only when the
// other of the first two players is there, so player 1 or 2 alone with player 3 gets it here.
void ground(Cpu &c) {
    const std::uint32_t at = ld32(c.r[5].w[0]), player = player_of(c);
    if (at < 0x100040 || at >= kRamSize - 64) return;
    const std::uint32_t red = at - 0x40;
    const auto ring = [](std::uint32_t m, std::uint32_t name) {
        return m >= 0x100000 && m < kRamSize - kRingSize && ld32(m + 16) == name && ld32(m + 0x34) == kRingSize;
    };
    // the first two are rings: "Shadow" for most, "rings" and "Shadow" for Heatblast (whose plain one is a fire of its own). The green one is made from
    // a "Shadow": the other model is drawn in another way, and the colours of a Shadow are known
    if (!ring(ld32(red), kShadowName) && !ring(ld32(red), kRingsName)) return;  // not the plain one
    const std::uint32_t model = ring(ld32(red), kShadowName) ? ld32(red) : ld32(red + 0x20);
    if (!ring(model, kShadowName)) return;
    if (player < 2) {
        // with player 3 there, player 1 or 2 gets its ring (the red one, the blue one) even when the other of the two is not playing; Heatblast too
        // (its blue ring was missing when player 1 had left)
        if (ld32(variable(kThird))) st32(c.r[5].w[0], red + 0x20 * player);
        return;
    }
    // one green ring for each model it is made from: a character that is going away may still draw the one it had
    std::uint32_t slot = 0;
    for (const std::uint32_t r : kRings)
        if (ld32(r + 4) == model) slot = r;
    unsigned &made = g_search.rings_made;  // the copies are made again once each run: a saved state may hold ones made in another way
    if (!slot || !(made & 1u << (slot == kRings[1]))) {
        // An empty place, or the one not handed out last: that one may still be drawn. Which one it was is in the game's memory, so that a loaded state
        // knows it too (the ring of Heatblast was written over the one being drawn, and the game stood still for good).
        if (!slot) slot = !ld32(kRings[0] + 4) ? kRings[0] : !ld32(kRings[1] + 4) || ld32(kLastRing) != kRings[1] ? kRings[1] : kRings[0];
        made |= 1u << (slot == kRings[1]);
        for (std::uint32_t i = 0; i < kRingSize; i += 4) {
            std::uint32_t w = ld32(model + i);
            if (w >= model && w < model + kRingSize) w += slot + 0x20 - model;                                    // points into itself
            else if (i >= 0x140 && (w & 0xFFFFFF00) == 0x80000000 && w != 0x80000000) w = 0x80000000 | (w & 0xFF) * 0x140 / 0x100 << 8;  // red to green
            else if (i >= 0x140 && w >> 24 == 0x80 && (w >> 16 & 0xFF) >= 0x40)  // Heatblast's is blue: blue to green
                w = 0x80000000 | (w & 0xFF) << 16 | (w >> 16 & 0xFF) << 8 | (w & 0xFF);
            st32(slot + 0x20 + i, w);
        }
        st32(slot, slot + 0x20);
        st32(slot + 4, model);
    }
    st32(kLastRing, slot);
    st32(c.r[5].w[0], slot);
}

// The object of a handle, or 0. The table is at the start of the scripts' global block.
std::uint32_t object(std::uint32_t handle) {
    if (!handle) return 0;
    const std::uint32_t entry = ld32(kGlobals) + 8 * (handle & 511);
    const std::uint32_t at = ld32(entry) == handle ? ld32(entry + 4) : 0;
    return at >= 0x100000 && at < kRamSize - 0x400 ? at : 0;
}

float away(std::uint32_t a, std::uint32_t b) {
    float sum = 0;
    for (std::uint32_t i = 0; i < 12; i += 4) {
        const float d = real(ld32(a + kPlace + i)) - real(ld32(b + kPlace + i));
        sum += d * d;
    }
    return sum;
}

// The joint blast: an alien who presses the special near a partner who has just pressed it too (its [F04F] is not 0) does it with that one, and both watches pay.
// The script knew one partner for each: player 2 for player 1, player 1 for anyone else, so 2 and 3 never did it together, and 1 and 3 only in one
// order. Now it is the nearest one who waits for it. The two are kept until it is over, as each asks for its partner again during the blast.
constexpr std::uint32_t kPair = kFree + 0x4F40;  // the two characters and the frames left
constexpr std::uint32_t kPairFrames = 300;

// What a character shows to the others, [F...]: each script lists them (the number, the register, how many), as the game's own 0x186D70 reads it.
std::uint32_t shown(std::uint32_t obj, std::uint32_t what) {
    const std::uint32_t script = ld32(obj + 0x1E8), regs = ld32(obj + kFrame);
    if (script < 0x100000 || script >= kRamSize - 0x40 || regs < 0x100000 || regs >= kRamSize - 0x1000) return 0;
    const std::uint32_t count = ld32(script + 0x1C) >> 16, list = ld32(script + 0x20);
    if (list < 0x100000 || list >= kRamSize - 8 * count) return 0;
    for (std::uint32_t i = 0; i < count; ++i)
        if (ld32(list + 8 * i) == what) return ld32(regs + 4 * (ld32(list + 8 * i + 4) & 0x3FF));
    return 0;
}

// Where a character keeps "held by a scene": the register is another one in each script, and is read in the part that takes the messages (at +0xC of
// the script): if (the message is 2) rX = 1, then r = [701D].
std::uint32_t hold_mark(std::uint32_t obj) {
    const std::uint32_t script = ld32(obj + 0x1E8), regs = ld32(obj + kFrame);
    if (script < 0x100000 || script >= kRamSize - 0x40 || regs < 0x100000 || regs >= kRamSize - 0x1000) return 0;
    const std::uint32_t from = ld32(script + 0xC);
    if (from < 0x100000 || from >= kRamSize - 0x840 || (from & 3)) return 0;
    for (std::uint32_t at = from; at < from + 0x800; at += 4)
        if ((ld32(at) & 0xFFFF00FF) == 0xD1FF0002 && ld32(at + 4) == 0x60 && (ld32(at + 8) & 0xFF00FFFF) == 0x3200FF01 && (ld32(at + 16) & 0xFF00FFFF) == 0x4200701D)
            return regs + 4 * (ld32(at + 8) >> 16 & 0xFF);
    return 0;
}

std::uint32_t partner(std::uint32_t asks) {
    if (ld32(kPair + 8))
        for (std::uint32_t i = 0; i < 8; i += 4)
            if (object(ld32(kPair + i)) == asks && object(ld32(kPair + 4 - i))) return ld32(kPair + 4 - i);
    return ld32(asks + kFrame) && ld32(ld32(asks + kFrame)) == 0 ? ld32(variable(kSecondHere)) : ld32(variable(0x7043));
}

std::uint32_t blast_partner(std::uint32_t asks) {
    constexpr float kReach = 3.5f * 3.5f;  // the script's own limit
    std::uint32_t self = 0, pick = 0;
    float best = kReach;
    for (const std::uint32_t id : {0x7043u, 0x7044u, kThird}) {
        const std::uint32_t handle = ld32(variable(id)), obj = object(handle);
        if (!obj) continue;
        if (obj == asks) {
            self = handle;
            continue;
        }
        if (!shown(obj, 0x04F)) continue;
        if (const float d = away(asks, obj); d < best) best = d, pick = handle;
    }
    if (!self || !pick) return partner(asks);
    st32(kPair, self), st32(kPair + 4, pick), st32(kPair + 8, kPairFrames);
    return pick;
}

// PS2_COOP3_TARGETS=1: which of players 2 and 3 each character that measures distances picks, written to the log now and then (nothing changes in the game)
bool trace_targets() {
    static const bool yes = std::getenv("PS2_COOP3_TARGETS") != nullptr;
    return yes;
}

void count_target(std::uint32_t asks, bool third) {
    struct Count {
        std::uint32_t who, two, three;
    };
    static std::array<Count, 64> counts{};
    static std::uint32_t calls = 0;
    for (Count &c : counts)
        if (c.who == asks || c.who == 0) {
            c.who = asks;
            ++(third ? c.three : c.two);
            break;
        }
    if (++calls % 200 != 0) return;
    int askers = 0, chose_three = 0, only_two = 0;
    for (const Count &c : counts) {
        if (!c.who) continue;
        ++askers;
        if (c.three) ++chose_three;
        else ++only_two;
    }
    std::fprintf(stderr, "[coop3] targets: %d characters measured the players, %d picked player 3 at least once, %d only player 2\n", askers, chose_three, only_two);
    for (const Count &c : counts)
        if (c.who) std::fprintf(stderr, "[coop3]   0x%X: player 2 %u times, player 3 %u times\n", c.who, c.two, c.three);
}

void choose_second(std::uint32_t asks) {
    const std::uint32_t two = ld32(variable(0x7044)), three = ld32(variable(kThird));
    const std::uint32_t a = object(two), b = object(three);
    const std::uint32_t pick = !b ? two : !a ? three : away(asks, b) < away(asks, a) ? three : two;
    st32(variable(kSecondNear), pick);
    if (trace_targets() && a && b) count_target(asks, pick == three);
}

// A player who joins, or comes back after a fall, appears where the level's script puts player 2, which can be far from player 1: a few frames
// later it is put beside player 1. Only an object that was missing for kAbsent frames (a change into an alien makes the new one at once, in the
// same place). What it keeps is in the game's memory (kSpawn), so a saved state and a replay do the same. PS2_COOP3_SPAWN=0 leaves them where they are.
constexpr std::uint32_t kAbsent = 30, kSettleFrames = 8;
constexpr float kBesideFar = 36.0f;  // squared distance from player 1 that counts as far

// The place is kept in many copies (the object's own, its body for the collisions, what is drawn): every one that holds the same x and z, bit for bit,
// gets the new place, but none inside player 1 or the other partner, who may stand on the very same spot. A level may put the player at a place like
// 0, -2, numbers found all over the memory (the scripts, the program's own data: writing there stopped the game at Mount Rushmore): a copy also has
// about the same height (its middle is up to 3 over its feet), and at round numbers only the memory of the objects is looked through.
int move_body(std::uint32_t obj, std::uint32_t ref, std::uint32_t other, const std::uint32_t (&to)[3]) {
    const std::uint32_t x = ld32(obj + kPlace), z = ld32(obj + kPlace + 8);
    const float y = real(ld32(obj + kPlace + 4));
    const auto round = [](std::uint32_t w) { return real(w) * 2.0f == std::floor(real(w) * 2.0f); };
    const bool common = round(x) && round(z);
    int moved = 0;
    for (std::uint32_t p = 0x280000; p + 12 <= kRamSize; p += 4) {
        if (ld32(p) != x || ld32(p + 8) != z) continue;
        if ((p >= ref && p < ref + 0x800) || (other && p >= other && p < other + 0x800)) continue;
        const float h = real(ld32(p + 4));
        if (!(h > y - 1.0f && h < y + 3.0f)) continue;
        if (common && ((h == 0.0f && y != 0.0f) || p < 0x500000 || (p >= 0x540000 && p < 0x1300000) || (p >= 0x1A00000 && p < 0x1B80000) || p >= 0x1F90000)) continue;
        st32(p, to[0]), st32(p + 4, to[1]), st32(p + 8, to[2]);
        ++moved;
    }
    return moved;
}

void place_new(std::uint32_t one, std::uint32_t obj, int slot) {
    static const bool off = os::env("PS2_COOP3_SPAWN") == "0";
    const std::uint32_t at = kSpawn + 12 * static_cast<std::uint32_t>(slot);
    std::uint32_t last = ld32(at), missing = ld32(at + 4), wait = ld32(at + 8);
    if (!obj) {
        st32(at, 0), st32(at + 4, std::min<std::uint32_t>(missing + 1, 100000u)), st32(at + 8, 0);
        return;
    }
    if (obj != last) {
        wait = missing >= kAbsent || wait ? kSettleFrames : 0;  // made again at once (the join makes it twice): still the same arrival
        if (std::getenv("PS2_COOP3_TRACE") && one)
            std::fprintf(stderr, "[coop3] player %d appears after %u frames away: at %.2f %.2f %.2f, player 1 at %.2f %.2f %.2f (squared distance %.1f)\n", slot + 2, missing,
                         real(ld32(obj + kPlace)), real(ld32(obj + kPlace + 4)), real(ld32(obj + kPlace + 8)), real(ld32(one + kPlace)), real(ld32(one + kPlace + 4)),
                         real(ld32(one + kPlace + 8)), away(one, obj));
    }
    if (wait == 1 && std::getenv("PS2_COOP3_TRACE") && one)
        std::fprintf(stderr, "[coop3] player %d, where the game put it: %.2f %.2f %.2f (squared distance from player 1 %.1f)\n", slot + 2, real(ld32(obj + kPlace)),
                     real(ld32(obj + kPlace + 4)), real(ld32(obj + kPlace + 8)), away(one, obj));
    if (wait && --wait == 0 && one && !off && away(one, obj) > kBesideFar) {
        // Where the game put it is on firm ground, and so is player 1 when standing at the same height: the new place is on the line between
        // the two, a little way from player 1, so it is not put over the edge of a platform (beside player 1 it fell off, and again after each
        // return). Player 1 in the air, or on another level, leaves it where the game put it.
        const float gx = real(ld32(obj + kPlace)), gy = real(ld32(obj + kPlace + 4)), gz = real(ld32(obj + kPlace + 8));
        const float px = real(ld32(one + kPlace)), py = real(ld32(one + kPlace + 4)), pz = real(ld32(one + kPlace + 8));
        const float dx = gx - px, dz = gz - pz, length = std::sqrt(dx * dx + dz * dz);
        if (length > 3.0f) {
            // At player 1's height (that was right on the ground), 1.5 back along the way to the game's place: the way player 1 came, so on the
            // platform. Beside player 1 (x + 3) it could be over an edge, and with the game's place on another level it was left there, far ahead.
            (void)gy;
            const float ux = dx / length, uz = dz / length, back = slot == 0 ? 1.5f : 2.5f;
            const std::uint32_t to[3] = {word(px + back * ux), ld32(one + kPlace + 4), word(pz + back * uz)};
            const int moved = move_body(obj, one, ld32(kSpawn + 12 * static_cast<std::uint32_t>(1 - slot)), to);
            if (std::getenv("PS2_COOP3_TRACE")) std::fprintf(stderr, "[coop3] player %d put near player 1 (%d copies of its place)\n", slot + 2, moved);
        } else if (std::getenv("PS2_COOP3_TRACE")) {
            std::fprintf(stderr, "[coop3] player %d left where the game put it (player 1 %.1f higher)\n", slot + 2, py - gy);
        }
    }
    st32(at, obj), st32(at + 4, 0), st32(at + 8, wait);
}

// Player 3 left behind: the level keeps the ground of the parts where players 1 and 2 are, so far behind them player 3 went through it and stood
// under it, held fast (in a cave, or after a saved state was loaded). When it is 2 or more under the one it is put beside, its stick is pushed and
// it has not moved for 1.5 s, it is put beside that one (as one who joins). PS2_COOP3_RESCUE=0 leaves it.
// The lowest place the reference player stood on in the last 30 s: one sample a second, kept only when its height changed by less than 1 since the
// one before (walking, standing; not falling). Player 2 or 3 well under it is under the level; under the reference now is only a part further down.
float g_low_samples[30] = {};
int g_low_count = 0, g_low_next = 0;
float g_low_last = 0;
std::uint32_t g_low_tick = 0;
void sample_low(std::uint32_t ref) {
    if (!ref || ++g_low_tick % 60 != 0) return;
    const float y = real(ld32(ref + kPlace + 4));
    const bool steady = std::fabs(y - g_low_last) < 1.0f;
    g_low_last = y;
    if (!steady) return;
    g_low_samples[g_low_next] = y;
    g_low_next = (g_low_next + 1) % 30;
    g_low_count = std::min(g_low_count + 1, 30);
}
float lowest_stood(float now) {
    float low = now;
    for (int i = 0; i < g_low_count; ++i) low = std::min(low, g_low_samples[i]);
    return low;
}

// Also player 2 or 3 far under the others (24 or more: the refinery has a floor 20.7 under its deck, with a ladder) for 3 s, moving or not: under the level, where the camera showed only the blue sky.
void rescue(std::uint32_t ref, std::uint32_t obj, std::uint32_t other, int slot) {
    static const bool off = os::env("PS2_COOP3_RESCUE") == "0";
    static std::uint32_t last_objs[2] = {}, stucks[2] = {}, deeps[2] = {};
    static float lxs[2] = {}, lys[2] = {}, lzs[2] = {};
    std::uint32_t &last_obj = last_objs[slot], &stuck = stucks[slot], &deep = deeps[slot];
    float &lx = lxs[slot], &ly = lys[slot], &lz = lzs[slot];
    if (off || !ref || !obj) return void(stuck = deep = 0);
    const float x = real(ld32(obj + kPlace)), y = real(ld32(obj + kPlace + 4)), z = real(ld32(obj + kPlace + 8));
    const float ry = real(ld32(ref + kPlace + 4));
    const bool pushed = slot == 1 && g_pad.connected && (std::abs(static_cast<int>(g_pad.axes[2]) - 128) > 64 || std::abs(static_cast<int>(g_pad.axes[3]) - 128) > 64);  // the left stick
    const bool still = obj == last_obj && std::fabs(x - lx) < 0.02f && std::fabs(y - ly) < 0.02f && std::fabs(z - lz) < 0.02f;
    last_obj = obj, lx = x, ly = y, lz = z;
    stuck = still && pushed && y < ry - 2.0f ? stuck + 1 : 0;
    // a player's body in play (the object table's marks); in a scene the game takes them off and puts the players where it likes (under the ground too)
    const auto in_play = [](std::uint32_t o) { return (ld32(o + 0xC) & 0x800) && (ld32(o + 0x10) & 0x200); };
    deep = y < ry - 24.0f && y < lowest_stood(ry) - 8.0f && in_play(obj) && in_play(ref) ? deep + 1 : 0;
    if (stuck < 90 && deep < 180) return;
    stuck = deep = 0;
    const float px = real(ld32(ref + kPlace)), pz = real(ld32(ref + kPlace + 8));
    const float dx = x - px, dz = z - pz, length = std::max(std::sqrt(dx * dx + dz * dz), 0.001f);
    const std::uint32_t to[3] = {word(px + 1.5f * dx / length), ld32(ref + kPlace + 4), word(pz + 1.5f * dz / length)};
    const int moved = move_body(obj, ref, other, to);
    std::fprintf(stderr, "[coop3] player %d was under the ground (%.1f, the others at %.1f): put beside them (%d copies of its place)\n", slot + 2, y, ry, moved);
}

std::uint32_t g_fallen_three = 0;  // player 3's body that fell (no_second_return)

// A player fell. The game's rule for two: it is over when another one is already down or nobody else plays. With three it is over when nobody is left
// standing. The script makes one player again at a time (r0A: who, or -1), so the others wait in kFallen. Answers whether it is over.
bool fell(std::uint32_t script, std::uint32_t dying) {
    const std::uint32_t regs = ld32(script + kFrame);
    const std::uint32_t down = ld32(regs + 4 * 0x0A);
    const std::uint32_t players[] = {object(ld32(variable(0x7043))), object(ld32(variable(0x7044))), object(ld32(variable(kThird)))};
    std::uint32_t fallen = ld32(kFallen) | (down < 3 ? 1u << down : 0);
    int who = -1;
    for (int i = 0; i < 3; ++i)
        if (players[i] && players[i] == object(dying)) who = i;
    if (who >= 0) fallen |= 1u << who;
    if (who == 2) g_fallen_three = object(dying);
    bool standing = false;
    for (int i = 0; i < 3; ++i) standing |= players[i] && !(fallen >> i & 1);
    st32(kFallen + 4, script);
    if (std::getenv("PS2_COOP3_TRACE"))
        std::fprintf(stderr, "[coop3] fell: player %d (%X), r0A %d, waiting %X, someone standing: %s\n", who + 1, dying, static_cast<int>(down), fallen, standing ? "yes" : "no");
    if (!standing) {
        st32(kFallen, 0);
        return true;
    }
    if (who >= 0 && down >= 3) st32(regs + 4 * 0x0A, static_cast<std::uint32_t>(who));
    else if (who >= 0 && down != static_cast<std::uint32_t>(who)) st32(kFallen, ld32(kFallen) | 1u << who);
    return false;
}

// Player 3's body that fell. A new body of player 3 made meanwhile by something else (the alien it was turns back into Ben as it falls) is player
// 3 already: the script's own return of player 3 is then called off, or there would be two.
void no_second_return() {
    const std::uint32_t script = ld32(kFallen + 4);
    if (!g_fallen_three || script < 0x100000 || script >= kRamSize - 0x400) return;
    const std::uint32_t regs = ld32(script + kFrame);
    if (regs < 0x100000 || regs >= kRamSize - 0x400) return;
    const std::uint32_t three = object(ld32(variable(kThird)));
    const bool waiting = ld32(regs + 4 * 0x0A) == 2 || (ld32(kFallen) & 4);
    if (!waiting) return;
    if (!three || three == g_fallen_three) return;
    if (ld32(regs + 4 * 0x0A) == 2) st32(regs + 4 * 0x0A, ~0u);
    st32(kFallen, ld32(kFallen) & ~4u);
    g_fallen_three = 0;
    std::fprintf(stderr, "[coop3] player 3 is back already (a body made meanwhile): its return after the fall called off\n");
}

// The one that was down is back: the next in the line.
void next_fallen(std::uint32_t join) {
    const std::uint32_t fallen = ld32(kFallen), script = ld32(kFallen + 4);
    if (!fallen) return;
    const std::uint32_t pc = script >= 0x100000 && script < kRamSize - 0x400 ? ld32(script + 496) : 0;
    const std::uint32_t regs = pc ? ld32(script + kFrame) : 0;
    const bool same = (pc >= join - 0x1000 && pc < join + 0x1000) || (pc >= kFree && pc < kStubs);
    if (!same || regs < 0x100000 || regs >= kRamSize - 0x400) return st32(kFallen, 0);  // another level
    if (ld32(regs + 4 * 0x0A) != ~0u) return;
    std::uint32_t who = 0;
    while (!(fallen >> who & 1)) ++who;
    st32(kFallen, fallen & ~(1u << who));
    st32(regs + 4 * 0x0A, who);
}

// The boss's event (patch_event): r96 is the player who does it, r97 "the other one". A message to the other one also goes to the third player;
// one to player 2 for both (the panels go, they come back) also to player 3. 0: nobody else.
std::uint32_t also(const Cpu &c, std::uint32_t to) {
    const std::uint32_t regs = ld32(c.r[4].w[0] + kFrame), actor = ld32(regs + 4 * 0x96), other = ld32(regs + 4 * 0x97);
    const std::uint32_t one = ld32(variable(0x7043)), two = ld32(variable(0x7044)), three = ld32(variable(kThird));
    if (other && to == other) {
        for (const std::uint32_t p : {one, two, three})
            if (p && object(p) && p != actor && p != other) return p;
        return 0;
    }
    return to && to == ld32(variable(kSecondHere)) && three != to && object(three) ? three : 0;
}

void stub(Cpu &c, std::uint32_t entry, std::uint32_t depth) {
    if (entry <= kReads.size()) return third_pad(c, entry, depth);
    if (entry == 31) {  // the card's checksum (0x184AD8: [0x220468] into [r5]): the one the game kept, when it kept one, so that newer saves
        const std::uint32_t kept = ld32(variable(0x7063));  // on the card (going back to a quick save) do not make it "another card"
        st32(c.r[5].w[0], kept ? kept : ld32(0x220468));
        c.budget -= 10;
        c.pc = c.r[31].w[0];
        return;
    }
    if (entry == 30) {  // "was the card switched?" (0x184AE8 answers in [r5]): no. Going back to a quick save leaves the card with newer saves,
        st32(c.r[5].w[0], 0);  // which the game took for another card ("switched! Press X") and stopped there, the game's own saving left off
        c.budget -= 10;
        c.pc = c.r[31].w[0];
        return;
    }
    if (entry == 32 || entry == 33) {  // a character's partner: in the joint blast, and the one it may begin it with
        st32(c.r[5].w[0], entry == 32 ? partner(c.r[4].w[0]) : blast_partner(c.r[4].w[0]));
        c.budget -= 40;
        c.pc = c.r[31].w[0];
        return;
    }
    if (entry == 11) {  // the data that player keeps
        st32(c.r[5].w[0], ld32(variable(player_of(c) == 2 ? kThirdData : 0x7047 + (player_of(c) != 0))));
        c.budget -= 20;
        c.pc = c.r[31].w[0];
        return;
    }
    if (entry == 16) {
        st32(c.r[5].w[0], fell(c.r[4].w[0], ld32(c.r[6].w[0])));
        c.budget -= 20;
        c.pc = c.r[31].w[0];
        return;
    }
    if (entry == 17) {  // a message of the boss's event to one player: who else gets it (patch_event)
        const std::uint32_t to = ld32(c.r[6].w[0]), more = also(c, to);
        st32(c.r[5].w[0], more);
        if (std::getenv("PS2_COOP3_TRACE")) {
            const std::uint32_t regs = ld32(c.r[4].w[0] + kFrame);
            std::fprintf(stderr, "[coop3] event message to %X: also %X (r96 %X r97 %X rA1 %X r69 %X; players %X %X %X, second %X)\n", to, more, ld32(regs + 4 * 0x96),
                         ld32(regs + 4 * 0x97), ld32(regs + 4 * 0xA1), ld32(regs + 4 * 0x69), ld32(variable(0x7043)), ld32(variable(0x7044)), ld32(variable(kThird)),
                         ld32(variable(kSecondHere)));
        }
        c.budget -= 20;
        c.pc = c.r[31].w[0];
        return;
    }
    if (entry == 18) {  // is player 3 there for the boss's event, and not already player 2's turn (with no player 2, 0x73FA is player 3)
        static int n = 0;
        if (std::getenv("PS2_COOP3_TRACE") && n++ % 30 == 0) std::fprintf(stderr, "[coop3] event: player 3's turn (arg %X)\n", ld32(c.r[6].w[0]));
        if (ld32(variable(kSecondHere)) == ld32(variable(kThird))) {
            st32(c.r[5].w[0], 0);
            c.budget -= 20;
            c.pc = c.r[31].w[0];
            return;
        }
        return call(c, kAlive, depth + 1);
    }
    if (entry == 19) {  // the boss's life bar moves to its place, r04 (190): 215, also for a bar made before (a saved state)
        const std::uint32_t regs = ld32(c.r[4].w[0] + kFrame);
        if (regs >= 0x100000 && regs < kRamSize - 0x400 && ld32(regs + 4 * 4) == 0x433E0000) st32(regs + 4 * 4, 0x43570000);
        return call(c, kMoveSprite, depth + 1);
    }
    if (entry == 14) {
        ground(c);
        return call(c, kGround, depth + 1);
    }
    if (entry == 15) {  // an enemy is about to look at the players
        choose_second(c.r[4].w[0]);
        return call(c, kAlive, depth + 1);
    }
    if (entry >= 25 && entry <= 29) {  // debugging (PS2_COOP3_TRACE_TEXT): the game's text on the screen, who writes it and where
        static constexpr std::uint32_t kText[] = {0x16DBC0, 0x16DEE8, 0x16DFC8, 0x16E390, 0x16E558};
        const std::uint32_t a = c.r[6].w[0], obj = c.r[4].w[0], pc = ld32(obj + 496);
        static std::uint32_t seen[512];
        static unsigned count = 0;
        const std::uint32_t key = pc ^ player_of(c) << 28 ^ ld32(obj + 504 + 4) << 20;
        bool known = false;
        for (unsigned i = 0; i < count && !known; ++i) known = seen[i] == key;
        if (!known && count < 512) {
            seen[count++] = key;
            char text[40] = {};
            const std::uint32_t t = ld32(a + 8);
            if (t > 0x100000 && t < kRamSize - 40)
                for (int i = 0; i < 39 && ld8(t + i) >= 32 && ld8(t + i) < 127; ++i) text[i] = static_cast<char>(ld8(t + i));
            std::fprintf(stderr, "[coop3] text %X from the script at %X (player %u, r01 %X r02 %.1f r03 %.1f): %.1f %.1f \"%s\"\n", kText[entry - 25], pc, player_of(c), ld32(obj + 508),
                         real(ld32(obj + 512)), real(ld32(obj + 516)), real(ld32(a)), real(ld32(a + 4)), text);
        }
        return call(c, kText[entry - 25], depth + 1);
    }
    if (entry == 23 || entry == 24) {  // player 3's move: the buttons (0x16E2B0: x, y, text) and its name (0x169320 makes "ComboName": kind, 4, text, side, x, y)
        const std::uint32_t a = c.r[6].w[0];
        if (player_of(c) == 2) {
            if (entry == 23) st32(a + 4, word(real(ld32(a + 4)) + kPanelDown * real(ld32(variable(0x7006)))));
            else if (ld32(a + 4) == 4 && ld32(a + 12) == 2 && real(ld32(a + 16)) == -195.0f) st32(a + 20, word(real(ld32(a + 20)) + kPanelDown));
        }
        return call(c, entry == 23 ? kComboKeys : kMake, depth + 1);
    }
    if (entry == 22) {  // a message (0x16C660): "hold" (a scene, a talk: no panel, no control) to player 2 also goes to player 3, to player 1 too with no player 2
        const std::uint32_t a = c.r[6].w[0], to = ld32(a), what = ld32(a + 4);
        const std::uint32_t one = ld32(variable(0x7043)), two = ld32(variable(0x7044)), three = ld32(variable(kThird));
        if (std::getenv("PS2_COOP3_TRACE") && (to == one || to == two) && to) {
            static int n = 0;
            if (n++ < 200) std::fprintf(stderr, "[coop3] message %X to %X (%s; args %X %X)%s\n", what, to, to == one ? "player 1" : "player 2", ld32(a + 8), ld32(a + 12),
                                        what == kHold ? ": hold" : "");
        }
        // player 1's panel hidden (a new enemy's window, a scene): player 3's too, once, and back when player 1's comes back
        std::uint32_t also = 0;
        if ((what == kHidePanels || what == kShowPanels) && to && to == one && panels_to_three()) {
            const std::uint32_t n = ld32(kHideCount);
            st32(kHideCount, what == kHidePanels ? std::min<std::uint32_t>(n + 1, 16) : n ? n - 1 : 0);
            if (what == kHidePanels && three && object(three) && three != to && !ld32(kHiddenTo)) also = three, st32(kHiddenTo, three);
            if (what == kShowPanels && !ld32(kHideCount) && ld32(kHiddenTo)) {
                if (object(ld32(kHiddenTo))) also = ld32(kHiddenTo);
                st32(kHiddenTo, 0);
            }
        }
        if (also) {
            const auto r4 = c.r[4], r5 = c.r[5], r6 = c.r[6], r31 = c.r[31];
            st32(a, also);
            call(c, kSend, depth + 1);
            st32(a, to);
            if (c.pc & kUnwind) return;
            c.r[4] = r4, c.r[5] = r5, c.r[6] = r6, c.r[31] = r31;
            return call(c, kSend, depth + 1);
        }
        if (scene_message(what) && three && object(three) && to && to != three && (to == two || (to == one && !(two && object(two))))) {
            const auto r4 = c.r[4], r5 = c.r[5], r6 = c.r[6], r31 = c.r[31];
            st32(a, three);
            call(c, kSend, depth + 1);
            st32(a, to);
            if (c.pc & kUnwind) return;
            c.r[4] = r4, c.r[5] = r5, c.r[6] = r6, c.r[31] = r31;
        }
        return call(c, kSend, depth + 1);
    }
    if (entry == 21) {  // a character's rumble (0x184DA0: controller, strength, how fast it fades): player 3's went to controller 2
        const std::uint32_t a = c.r[6].w[0];
        if (player_of(c) == 2 && ld32(a) == 1) {
            const std::int32_t level = static_cast<std::int16_t>(ld32(a + 4) & 0xFFFF), fade = static_cast<std::int32_t>(ld32(a + 8));
            g_rumble = std::clamp(level, 0, 255);
            g_rumble_fade = fade < 0 ? -fade : fade > 0 ? fade : 1;
            c.budget -= 20;
            c.pc = c.r[31].w[0];
            return;
        }
        return call(c, kRumble, depth + 1);
    }
    if (entry == 20) {  // a thing of the level that measures player 1 and then player 2 with 0x17E308 (the fire Heatblast takes in): the same choice
        choose_second(c.r[4].w[0]);
        return call(c, kMeasure, depth + 1);
    }
    if (player_of(c) == 2) {
        const auto r6 = c.r[6];
        talk_panel(c, depth);
        if (c.pc & kUnwind) return;
        c.r[6] = r6;
        st32(c.r[6].w[0] + 8, word(real(ld32(c.r[6].w[0] + 8)) + kPanelDown));  // the argument is a passing value of the script
    }
    call(c, entry == 12 ? kSprite : kMoveSprite, depth + 1);
}

constexpr std::uint16_t kEntries[33] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33};
constexpr std::uint32_t kCardChanged = 0x184AE8, kCardStub = kStubs + 4 * 29;
constexpr std::uint32_t kCardSum = 0x184AD8, kCardSumStub = kStubs + 4 * 30;  // the card's checksum, which the game compares with [7063], the one of its last save  // "the card was switched": never, the emulated card is never taken out
constexpr std::uint32_t kComboKeysStub = kStubs + 4 * 22, kMakeStub = kStubs + 4 * 23;  // player 3's move texts, under its own panel
constexpr std::uint32_t kDataStub = kStubs + 4 * 10, kSpriteStub = kStubs + 4 * 11, kMoveStub = kStubs + 4 * 12, kGroundStub = kStubs + 4 * 13, kLookStub = kStubs + 4 * 14, kFellStub = kStubs + 4 * 15;
constexpr std::uint32_t kAlsoStub = kStubs + 4 * 16, kThirdHereStub = kStubs + 4 * 17, kBarStub = kStubs + 4 * 18, kMeasureStub = kStubs + 4 * 19, kRumbleStub = kStubs + 4 * 20;
constexpr std::uint32_t kPartnerStub = kStubs + 4 * 31, kBlastStub = kStubs + 4 * 32;
constexpr UnitInfo kUnit = {0, 132, stub, kEntries};
constexpr ModuleInfo kModule = {"coop3", kStubs, 132, nullptr, 0, &kUnit, 1};

// The question before a move's buttons, "if the number is not 0, on the right": the number is in another register in each character's script
// (r89 is only Ben's), the jump over the left side's two calls is always 0x98. And as it is once changed, "if it is 1".
bool move_side(std::uint32_t at) {
    const std::uint32_t w = ld32(at);
    return ld32(at + 4) == 0x98 && ((w & 0xFFFF00FF) == 0xD1FF0000 || (w & 0xFFFF00FF) == 0xD0FF0001);
}

bool matches(std::uint32_t at, const std::uint32_t *words, std::size_t count) {
    for (std::size_t i = 0; i < count; ++i)
        if (ld32(at + 4 * static_cast<std::uint32_t>(i)) != words[i]) return false;
    return true;
}

// for (n = 0; n < 2; ++n), then the first call
constexpr std::uint32_t kLoop[] = {0xD2FF5202, 0x000001A4, 0x81545200, 0x00177238};
constexpr std::uint32_t kLoopDone[] = {0xD2FF5203, 0x000001A4, 0x81545200, kStubs};
// player 2 is not there, and controller 2 pressed ...
constexpr std::uint32_t kSecond[] = {0x42147044, 0x81141400, 0x0016FF88, 0x9C141400, 0x7A140003, 0x4216702A, 0x3D151601};
constexpr std::uint32_t kSecondWords = 37;  // ... up to the message that tells player 1
// The same script begins each turn 0x290 before that by asking whether player 1 is there. Player 3 is looked for at that point: the part for player 2 is
// skipped once somebody joined.
constexpr std::uint32_t kTurnBack = 0x290;
constexpr std::uint32_t kTurn[] = {0x42147043, 0x81141400, 0x0016FF88, 0x9C141400, 0x7A140001};

bool patch_loop(std::uint32_t at) {
    st32(at, kLoopDone[0]);
    for (std::uint32_t a = at + 8; a < at + 8 + 0x1A4; a += 4) {
        if (ld32(a) != 0x81545200) continue;
        const auto read = std::find(kReads.begin(), kReads.end(), ld32(a + 4));
        if (read != kReads.end()) st32(a + 4, kStubs + 4 * static_cast<std::uint32_t>(read - kReads.begin()));
    }
    std::fprintf(stderr, "[coop3] the controller script at 0x%X reads three controllers\n", at);
    return true;
}

// words of a script, one after the other
struct Writer {
    std::uint32_t at;
    void put(std::initializer_list<std::uint32_t> words) {
        for (const std::uint32_t w : words) st32(at, w), at += 4;
    }
    // Two words: to any place. A script only has far jumps with a condition: this one holds for a register from 0 to 99.
    void jump(std::uint32_t small, std::uint32_t to) { put({0xD5FF0064 | small << 8, to - (at + 8)}); }
    // Four words: to any place, whatever the registers hold (r70 is 0, or it is not).
    void always(std::uint32_t to) {
        put({0xD1FF7000, to - (at + 8)});
        put({0xD0FF7000, to - (at + 8)});
    }
};

// One character's script (each alien has its own copy of this part). at: rX = [7048], then lines of a debug text up to the call of 0x183358.
bool patch_character(std::uint32_t at) {
    std::uint32_t end = at + 12;
    while (end < at + 0x80 && ld32(end) != 0x183358) end += 4;
    if (end == at + 0x80) return false;
    // the panel: "if the number is not 0, on to the right side's part"
    std::uint32_t side = 0;
    for (std::uint32_t a = end; a < end + 0x400 && !side; a += 4)
        if (ld32(a) == 0xD1FF0000 && ld32(a + 4) > 0x400 && ld32(a + 4) < 0x1000)
            for (std::uint32_t b = a + 8; b < a + 0x40; b += 4)
                if (ld32(b) == kSprite) side = a;
    if (!side) return false;
    st32(at, 0x81008F00 | (ld32(at) & 0xFF0000));  // rX = the function's answer
    st32(at + 4, kDataStub);
    st32(at + 8, 0x78000000 | ((end + 4 - (at + 12)) / 4));  // past the text
    st32(side, 0xD0FF0001);  // if the number is 1
    for (std::uint32_t a = at - kCharacter; a < at + 0x2600; a += 4) {  // this character's code: the bars are moved all the time
        if (ld32(a - 4) >> 25 != 0x40) continue;                    // not a call (80 and 81)
        if (ld32(a) == kSprite) st32(a, kSpriteStub);
        else if (ld32(a) == kMoveSprite) st32(a, kMoveStub);
        else if (ld32(a) == kGround) st32(a, kGroundStub);
        else if (ld32(a) == kComboKeys) st32(a, kComboKeysStub);
        else if (ld32(a) == kMake) st32(a, kMakeStub);
    }
    // the move's buttons: "if the number is not 0, on the right" (x 85): if it is 1, like the panel
    for (std::uint32_t a = at - kCharacter; a < at; a += 4) {
        if (!move_side(a)) continue;
        bool keys = false;
        for (std::uint32_t b = a + 8; b < a + 0x60 && !keys; b += 4) keys = ld32(b) == kComboKeysStub;
        if (keys) st32(a, 0xD0FF0001 | (ld32(a) & 0xFF00));
    }
    return true;
}

// One alien has a second form with a script of its own: if (the number is not 0) rX = [7048] else rX = [7047]. It gets the ring and the data too.
bool patch_form(std::uint32_t at) {
    if (ld32(at + 4) != 8 || (ld32(at + 8) & 0xFF00FFFF) != 0x42007047 || ld32(at + 12) != 0x78000001 || ld32(at + 16) != ld32(at + 8) + 1) return false;
    const std::uint32_t reg = ld32(at + 8) & 0xFF0000;
    Writer{at}.put({0x81008F00 | reg, kDataStub, 0x78000002});
    for (std::uint32_t a = at - 0xA00; a < at + 0x1000; a += 4)
        if (ld32(a) == kGround && ld32(a - 4) >> 25 == 0x40) st32(a, kGroundStub);
    return true;
}

// A player who changes into an alien is a new character: the script puts it in the variable of player 1 or 2, chosen by a table of jumps. Any other number
// went on without a word; now it stores player 3.
bool patch_change(std::uint32_t join) {
    for (std::uint32_t a = join - 0x800; a < join; a += 4) {
        if (ld32(a) >> 24 != 0x84 || ld32(a + 4) != 0 || ld32(a + 8) != 1) continue;
        const std::uint32_t first = a + 20 + ld32(a + 16), other = a + 16 + ld32(a + 12);
        if (other >= kRamSize - 4 || first >= kRamSize - 4 || (ld32(first) & 0xFF00FFFF) != 0x43007043 || ld32(other) != 0x90FFFFFF) continue;
        st32(kChange, (ld32(first) & 0xFFFF0000) | kThird);
        st32(kChange + 4, ld32(other));  // the end of that function
        st32(a + 12, kChange - (a + 16));
        return true;
    }
    return false;
}

// Leaving, in the script that makes the players: r1D is who, and it knows 0 and 1.
bool patch_drop(std::uint32_t join) {
    constexpr std::uint32_t kOne[] = {0x9C1E1D01, 0x7A1E0003, 0x421F7044};  // r1E = r1D == 1, if not past three words, ...
    for (std::uint32_t a = join - 0x800; a < join; a += 4) {
        if (!matches(a, kOne, std::size(kOne)) || ld32(a + 20) != 0xCFFF1E1F || ld32(a + 100 - 4) != 0x44007044) continue;
        Writer w{kDrop};
        w.put({0xD0FF1D02, 6 * 4, kOne[0], 0x7A1E0002});  // 2: past the next six words
        w.jump(0x1D, a + 8);
        w.jump(0x1D, a + 20);
        w.put({0x421E0000 | kThird, 0x5A1FFF00, kLeave, 0x3220FF00, 0x80FF1E00, kSend, 0x44000000 | kThird});
        w.jump(0x1D, a + 100);
        Writer{a}.jump(0x1D, kDrop);
        return true;
    }
    return false;
}

// Falling: the same script notes which player it was (r0A: 0, 1 or nobody, -1; see fell) and makes that one again after two seconds.
bool patch_dead(std::uint32_t join) {
    constexpr std::uint32_t kFell[] = {0x9E1D0A00, 0x791D0001, 0x9C1E0F00, 0xCEFF1D1E, 8, 0x3207FF01};
    std::uint32_t fall = 0, make = 0, turn = 0;
    for (std::uint32_t a = join - 0x800; a < join && !fall; a += 4)
        if (matches(a, kFell, std::size(kFell))) fall = a;
    for (std::uint32_t a = join; a < join + 0x600 && !make; a += 4)
        if (ld32(a) == 0xD1FF0A01 && ld32(a + 4) == 0x30 && ld32(a + 52) == 0x431C7044) make = a;
    // with a player 2 (r0F) go and see who has to come back, else see whether one wants to join: with player 3 as the only partner, both
    for (std::uint32_t a = join; a < join + 0x600 && !turn; a += 4)
        if ((ld32(a) & 0xFFFF0000) == 0x790F0000 && ld32(a + 4) >> 16 == 0x7A10 && ld32(a + 8) == 0x42147043) turn = a;
    if (!fall || !make || !turn || ld32(make + 20) != 0x3216FF01) return false;
    const std::uint32_t after = fall + 24 + 4 + 4 * (ld32(fall + 24) & 0xFFFF);  // where the script goes on when it is over: the end
    Writer{fall}.put({0x421D106F, 0x811D1D00, kFellStub, 0x7A1D0000 | (after - (fall + 16)) / 4, 0x78000000});  // not over: the end; over: r07 = 1
    st32(kFallen, 0);
    Writer w{kBack};
    w.put({0xD1FF0A02, 12 * 4});
    for (std::uint32_t i = 0; i < 12; ++i) {
        const std::uint32_t word = ld32(make + 8 + 4 * i);
        w.put({i == 3 ? 0x3216FF02 : i == 11 ? 0x431C0000 | kThird : word});
    }
    w.jump(0x0A, make + 0x38);
    st32(make + 4, kBack - (make + 8));
    const std::uint32_t back = turn + 4 + 4 * (ld32(turn) & 0xFFFF), none = turn + 8 + 4 * (ld32(turn + 4) & 0xFFFF), ask = w.at;
    w.put({0x7A0F0002});
    w.jump(0x0A, back);
    w.put({0xD2FF0A00, back - (ask + 20)});  // r0A >= 0
    w.put({0x79100002});
    w.jump(0x0A, none);
    w.jump(0x0A, turn + 8);
    Writer{turn}.jump(0x0A, ask);
    return true;
}

// The pause menu. Start of a player in the level opens it, and its last line lets that player leave ("Drop Player One" or "Two").
constexpr std::uint32_t kStart[] = {0x3206FF01, 0x320EFF01, 0x88FFFFFF, 0x420F7043};           // player 2 paused: r06 = 1, r0E = 1, return
constexpr std::uint32_t kLines[] = {0x42097043, 0x81090900, kAlive, 0x7A090003, 0x420A7044, 0x810A0A00, kAlive, 0xCFFF090A};  // are players 1 and 2 there
constexpr std::uint32_t kLeft[] = {0xD1FF0000, 8, 0x44027053, 0x78000001, 0x44017053};          // who goes on: player 2, or 1

bool patch_pause(std::uint32_t start) {
    const std::uint32_t none = start + 0x88;  // r0E = 0, return: nobody pressed Start
    if (ld32(none) != 0x320EFF00 || ld32(none + 4) != 0x88FFFFFF) return false;
    // look_for_scripts may have come first and turned the menu's reads of player 2 into kSecondHere: the menu asks for player 2 itself
    for (std::uint32_t a = start; a < start + 0x4000; a += 4)
        if ((ld32(a) & 0xFF00FFFF) == (0x42000000u | kSecondHere)) st32(a, (ld32(a) & 0x00FF0000) | 0x42007044);
    std::uint32_t size = 0, line = 0, left = 0;
    for (std::uint32_t a = start; a < start + 0x4000 && !(size && line && left); a += 4) {
        if (matches(a, kLines, std::size(kLines))) {
            if (!size) size = a;
            else if (!line) line = a;
        } else if (matches(a, kLeft, std::size(kLeft))) left = a;
    }
    if (!size || !line || !left || ld32(line + 36) != 0xD1FF0000 || ld32(size + 32) != 0x3C) return false;
    const std::uint32_t second = ld32(line + 0x4C);  // "Drop Player Two"
    if (ld32(line + 0x48) != 0x5A160000 || second < 0x100000 || second >= kRamSize - 0x50) return false;

    for (std::uint32_t i = 0; i < 0x50; i += 4) st32(kButton + i, ld32(second + i));
    static constexpr char kText[] = "Drop Player Three";
    for (std::uint32_t i = 0; i < sizeof kText; ++i) st8(kButton + 0x60 + i, static_cast<std::uint8_t>(kText[i]));
    st32(kButton + 8, kButton + 0x60);

    Writer w{kPause};
    w.put({0x420E0000 | kPauseThird, 0x810E0E00, kAlive, 0x7A0E000D,    // no player 3 (or just in): on to the end
           0x4210702A, 0x3D0F1002, 0x060F0F0D, 0x7A0F0009,         // Start not pressed
           0x81100000, 0x001856A0, 0x79100006, 0x420E700A, 0x790E0004,  // busy, or not now
           0x3206FF02, 0x320EFF01, 0x88FFFFFF, 0x78000000, 0x320EFF00, 0x88FFFFFF});
    Writer{none}.put({0xD4FF0D00, kPause - (none + 8)});  // r0D is the mask of the button, never 0
    // the box: the high one for player 3, who has one line more
    const std::uint32_t box = w.at;
    w.put({0xD1FF0002, 8});
    w.jump(0, size + 36);
    w.put({kLines[0], kLines[1], kLines[2]});
    w.jump(0, size + 12);
    Writer{size}.jump(0, box);
    const std::uint32_t lines = w.at;
    w.put({0xD1FF0002, 6 * 4, 0x3215FF04, 0x5A160000, kButton, 0x16160215});
    w.jump(0, line + 36 + 0x34);
    w.put({kLines[0], kLines[1], kLines[2]});
    w.jump(0, line + 12);
    Writer{line}.jump(0, lines);
    // who stays: nothing changes for the first two when player 3 leaves; else 2 for player 1 and 1 for player 2
    Writer{left}.put({0xD0FF0002, 12, 0x2C1A0002, 0x431A7053, 0x78000000});
    // the two messages that hide the panels and bring them back go to players 1 and 2: to 3 as well
    for (std::uint32_t a = start; a < start + 0x1000; a += 4) {
        const std::uint32_t reg = ld32(a) & 0xFF0000, hash = ld32(a + 24);
        if (ld32(a) != (0x42007044 | reg) || ld32(a + 8) != kAlive || (hash != 0xD4A91EC4 && hash != 0xD491FEC9) || ld32(a + 20) >> 24 != 0x5A) continue;
        const std::uint32_t back = w.at;
        const std::uint32_t first = ld32(a), ask = ld32(a + 4), next = ld32(a + 20), zero = ld32(a + 28), send = ld32(a + 32);
        w.put({0x42000000 | reg | kThird, ask, kAlive, 0x7A000006 | reg, 0x42000000 | reg | kThird, next, hash, zero, send, kSend});
        w.put({first, ask, kAlive});  // player 2, as it was: r = is there
        w.put({0xD0FF0000 | reg >> 8, a + 12 - (w.at + 8)});  // back, whatever the answer
        w.put({0xD1FF0000 | reg >> 8, a + 12 - (w.at + 8)});
        st32(a, 0x32000000 | reg | 0xFF00);
        Writer{a + 4}.jump(reg >> 16, back);
    }
    std::fprintf(stderr, "[coop3] the pause menu at 0x%X knows player 3\n", start);
    return true;
}

bool patch_join(std::uint32_t second) {
    const std::uint32_t at = second - kTurnBack;
    if (!matches(at, kTurn, std::size(kTurn)) || ld32(second + 32) != 0xCFFF1415 || ld32(second + 36) != 0x7C) return false;
    std::uint32_t words[kSecondWords];
    int makes = 0, stores = 0;
    for (std::uint32_t i = 0; i < kSecondWords; ++i) {
        std::uint32_t w = ld32(second + 4 * i);
        switch (w) {
        case 0x42147044: w = 0x42140000 | kThird; break;
        case 0x431C7044: w = 0x431C0000 | kThird, ++stores; break;
        case 0x3D151601: w = 0x3D151602; break;  // the third entry of "pressed"
        case 0x3216FF01: if (i == 13) w = 0x3216FF02, ++makes; break;  // the number of the new player (the same word further down is part of a message)
        case 0x3F001701: w = 0x3F001702; break;
        default: break;
        }
        words[i] = w;
    }
    if (makes != 1 || stores != 1) return false;
    // the game's own objects of this kind come from the script that is always there, so that a new level leaves them alone
    const std::uint32_t kind = ld32(kDataKind + 16) == kDataHash ? kDataKind : 0;
    if (!kind) return false;
    const std::uint32_t data[] = {0x42140000 | kThirdData, 0x81141400, 0x0016FF88, 0x79140006,  // there already: on
                                  0x5A140000, kind, 0x3215FF00, 0x81161400, 0x00169320, 0x43160000 | kThirdData};
    constexpr std::uint32_t kDataWords = std::size(data);
    words[9] = 4 * (kSecondWords - 10 + kDataWords);  // nothing pressed: on to the end of this part
    std::uint32_t p = kJoin;
    st32(p, 0x7A100000 | (kSecondWords + kDataWords)), p += 4;  // before the level has its first player nobody joins
    for (std::uint32_t i = 0; i < kSecondWords; ++i) {
        if (i == 10)  // pressed: player 3's data first, made once like the other two's
            for (const std::uint32_t w : data) st32(p, w), p += 4;
        st32(p, words[i]), p += 4;
    }
    for (int i = 0; i < 3; ++i) st32(p, kTurn[i]), p += 4;
    st32(p, 0x88FFFFFF);  // return
    st32(at, 0x7E000000);  // a call: it keeps the way back on the script's small stack, so it must be left with a return
    st32(at + 4, kJoin - (at + 8));
    st32(at + 8, 0x78000000);  // a jump of nothing, in the place of the third word
    if (!patch_dead(at)) std::fprintf(stderr, "[coop3] player 3 does not come back after a fall: that part of the script was not found\n");
    if (!patch_drop(at)) std::fprintf(stderr, "[coop3] player 3 cannot leave: that part of the script was not found\n");
    if (!patch_change(at)) std::fprintf(stderr, "[coop3] the change into an alien was not found: player 3 is lost there\n");
    std::fill(std::begin(g_characters), std::end(g_characters), 0u);
    int characters = 0;  // they come with the same level, in the same block
    for (std::uint32_t a = at; a < std::min<std::uint32_t>(at + (2u << 20), kRamSize - 0x1400); a += 4)
        if (characters < 8 && (ld32(a) & 0xFF00FFFF) == 0x42007048 && ld32(a + 4) == 0x80FF0000 && ld32(a + 8) == 0x183348 && patch_character(a)) g_characters[characters++] = a;
        else if (ld32(a) == 0xD1FF0000) patch_form(a);
    std::fprintf(stderr, "[coop3] the script at 0x%X makes a third player; %d characters know player 3\n", at, characters);
    return true;
}

// The lists have two entries each: {1, 0x10002, first, second}, the variable points at the first.
void move_lists() {
    if (ld32(kGlobals) < 0x100000 || ld32(kGlobals) >= kRamSize - 0x3000) return;
    for (std::uint32_t id = 0x7028; id <= 0x7036; ++id) {
        const std::uint32_t old = ld32(variable(id));
        if (old < 0x100000 || old >= kRamSize - 16 || (old & 3) || ld32(old - 4) != 0x10002) continue;
        const std::uint32_t to = kLists + 32 * (id - 0x7028);
        st32(to, ld32(old - 8));
        st32(to + 4, 0x10003);
        st32(to + 8, ld32(old));
        st32(to + 12, ld32(old + 4));
        st32(to + 16, 0);
        st32(variable(id), to + 8);
    }
}

// The boss's event: near the boss, on the ground, in human form, the first player who presses the button does it alone (the others leave the
// picture). The level's script asks player 1 and player 2 in turn; this is player 2's turn, which ends when the loop waits for the next frame.
constexpr std::uint32_t kEventTurn[] = {0x82010000, 0x42700000, 0x82010100, 0x81707000, kAlive, 0x7A70000D, 0x82010000, 0x42710000, 0x42715011, 0x42720000, 0x42725013};
constexpr std::uint32_t kEventTurnSize = 0x1AC;
constexpr std::uint32_t kEventWho[] = {0xD1FFA101, 0x0C, 0x42967043, 0x42970000, 0x78000007, 0x82000000, 0xD1FFA102, 0x0C, 0x42960000, 0x42977043, 0x78000001, 0x86969700};

bool second_load(std::uint32_t w) { return w >> 24 == 0x42 && ((w & 0xFFFF) == 0x7044 || (w & 0xFFFF) == kSecondHere); }

bool event_turn(std::uint32_t at) {
    for (std::size_t i = 0; i < std::size(kEventTurn); ++i) {
        const std::uint32_t w = ld32(at + 4 * i);
        if (i == 1 || i == 7 || i == 9 ? !second_load(w) || (w & 0xFFFF0000) != kEventTurn[i] : w != kEventTurn[i]) return false;
    }
    return ld32(at + 0x140) == 0x32A1FF02 && ld32(at + 0xD8) == 0x3D707101 && ld32(at + kEventTurnSize) == 0x82000000 && ld32(at + kEventTurnSize + 4) == 0x47FFFF00;  // patched: at holds a jump
}

void patch_event(std::uint32_t turn) {
    Writer w{kEvent};
    // player 3's turn: player 2's, with player 3, the third controller and "player 3 does it" (rA1 = 3)
    const std::uint32_t mine = w.at;  // (event_turn no longer matches: turn holds a jump)
    for (std::uint32_t i = 0; i < kEventTurnSize; i += 4) {
        std::uint32_t x = ld32(turn + i);
        if (second_load(x)) x = (x & 0xFFFF0000) | kThird;
        else if (x == 0x3D707101) x = 0x3D707102;
        else if (x == 0x32A1FF02) x = 0x32A1FF03;
        else if (x == kAlive && ld32(turn + i - 4) == 0x81707000) x = kThirdHereStub;
        w.put({x});
    }
    // then player 2's turn, from its start: the script waits for the next frame in its own code, never here
    w.put({ld32(turn), (ld32(turn + 4) & 0xFFFF0000) | kSecondHere, ld32(turn + 8), ld32(turn + 12), ld32(turn + 16)});
    w.always(turn + 20);
    Writer{turn}.always(mine);
    // who does it: r96 the player, r97 the other one; with rA1 = 3, player 3 and player 1
    const std::uint32_t lo = turn > 0x10000 ? turn - 0x10000 : 0, hi = turn + 0x10000;
    for (std::uint32_t a = lo; a < hi; a += 4) {
        if (ld32(a) != kEventWho[0] || ld32(a + 44) != kEventWho[11] || ld32(a + 20) != kEventWho[5] || ld32(a + 24) != kEventWho[6]) continue;
        const std::uint32_t three = w.at;
        w.put({0xD1FFA103, 24, 0x42960000 | kThird, 0x42977043});  // rA1 not 3: on to "nobody"
        w.always(a + 48);
        w.put({0x86969700});
        w.always(a + 48);
        st32(a + 28, three - (a + 32));  // rA1 not 2: here, not to "nobody"
        break;
    }
    // the messages to the other one and to player 2 for both: once more for the third player (also, above)
    int sends = 0;
    for (std::uint32_t a = lo; a < hi && w.at < kEvent + 0xF80; a += 4) {
        if (a >= turn - kEventTurnSize - 0x40 && a < turn + kEventTurnSize + 8) continue;  // the turns of players 1 and 2
        const std::uint32_t first = ld32(a);
        if ((first & 0xFF00FFFF) != 0x0A00FF97 && !second_load(first)) continue;
        if (ld32(a + 4) >> 24 != 0x5A) continue;
        switch (ld32(a + 8)) {  // only these: the other one leaves the picture, the panels go and come back, the players come back
        case 0x85839BF7: case 0x6F3C2BDF: case 0x776FF74C: case 0x945DA9E5: case 0xD4A91EC4: case 0xD491FEC9: break;
        default: continue;
        }
        std::uint32_t call = 0;
        for (std::uint32_t b = a + 12; b < a + 0x28 && !call; b += 4)
            if ((ld32(b) == kSend || ld32(b) == kSendStub) && ld32(b - 4) >> 24 == 0x80) call = b;
        const std::uint32_t reg = first >> 16 & 0xFF;
        if (!call || call < a + 16 || ld32(call - 4) != (0x80FF0000 | reg << 8)) continue;
        const std::uint32_t load = second_load(first) ? (first & 0xFFFF0000) | kSecondHere : first;
        const std::uint32_t code = w.at;
        w.put({ld32(a - 4) >> 24 == 0x82 ? ld32(a - 4) : 0x82010000u, load});  // the window again: the jump here does not keep it
        for (std::uint32_t b = a + 4; b <= call; b += 4) w.put({ld32(b)});
        // the register windows (0x82...) as the script sets them for a load, a call with an answer and a message
        w.put({0x82010000, load, 0x82010100, 0x81000000 | reg << 16 | reg << 8, kAlsoStub, 0x7A000000 | reg << 16 | ((call - a) / 4 + 1), 0x82010000});
        for (std::uint32_t b = a + 4; b <= call; b += 4) w.put({ld32(b)});
        w.always(call + 4);
        Writer{a}.always(code);
        ++sends;
    }
    std::fprintf(stderr, "[coop3] the boss's event at 0x%X knows player 3 (%d messages)\n", turn, sends);
}

// A thing of the level that does a whole turn for player 1 and then the same for player 2: r = player, rN = n, call a part of its own, then what it does
// with the answer (the fire Heatblast takes in: the part finds a flame at that player, and the turn ends it). Player 3 gets a turn of its own: the
// turn of player 2 goes to a copy of it for player 3, then to one for player 2, and back. at: the read of player 2. The copies are kept in kTurns,
// one place each, with the place they came from at its start (a saved state may hold some: those places stay theirs).
constexpr std::uint32_t kTurns = kFree + 0x1800, kTurnSlot = 0xC0, kTurnSlots = 0x800 / kTurnSlot;
bool patch_turns(std::uint32_t at) {
    const std::uint32_t w = ld32(at), reg = w & 0x00FF0000;
    constexpr std::uint32_t kSize = 0x44;  // one turn
    const std::uint32_t first = at - kSize;
    if (ld32(first) != (0x42007043 | reg) || ld32(at + 4) != ld32(first + 4) || ld32(at + 4) >> 24 != 0x32 || ld32(at + 8) != 0x7E000000 || ld32(first + 8) != 0x7E000000)
        return false;
    if (ld32(at + 12) + at != ld32(first + 12) + first) return false;  // both call the same part
    for (std::uint32_t i = 16; i < kSize; i += 4) {  // the rest of the two turns is the same, but for calls of their own parts
        if (ld32(at + i) == ld32(first + i)) continue;
        if (ld32(at + i - 4) == 0x7E000000 && ld32(at + i) + at == ld32(first + i) + first) continue;
        return false;
    }
    std::uint32_t slot = 0;
    for (std::uint32_t s = kTurns; s < kTurns + kTurnSlots * kTurnSlot && !slot; s += kTurnSlot) {
        const std::uint32_t site = ld32(s);
        const bool taken = site >= kLevelScripts && site < kScriptsEnd && ld32(site) == 0xD1FF7000 && ld32(site + 4) == s + 4 - (site + 8);
        if (!taken) slot = s;
    }
    if (!slot) return false;
    st32(slot, at);
    Writer t{slot + 4};
    for (const std::uint32_t who : {0x42000000u | reg | kThird, 0x42000000u | reg | 0x7044u}) {
        const std::uint32_t copy = t.at;
        for (std::uint32_t i = 0; i < kSize; i += 4) {
            std::uint32_t v = ld32(at + i);
            if (i == 0) v = who;
            else if (ld32(at + i - 4) == 0x7E000000) v = v + (at + i + 4) - (copy + i + 4);  // a call of its own part: from the copy
            st32(copy + i, v);
        }
        t.at = copy + kSize;
    }
    t.always(at + kSize);
    Writer{at}.always(slot + 4);
    std::fprintf(stderr, "[coop3] the turns at 0x%X (for player 1, then 2) get one for player 3\n", first);
    return true;
}

// Every other script that looks at player 2 - the enemies, the camera, what is in the level. They come and go with the parts of a level, so a piece of the
// memory is looked through in every frame.
void look_for_scripts(std::uint32_t join, std::uint32_t pause) {
    std::uint32_t &at = g_search.level_at;
    const std::uint32_t end = std::min<std::uint32_t>(at + (512u << 10), kScriptsEnd);
    static const bool undo = std::getenv("PS2_COOP3_UNDO") != nullptr;  // debugging: the level's scripts as the game made them (player 2 only)
    for (; at < end; at += 4) {
        const std::uint32_t w = ld32(at);
        if (undo) {
            const std::uint32_t v = w & 0xFFFF;
            if (w >> 24 == 0x42 && (v == kSecondHere || v == kSecondNear || v == kSecondFar)) st32(at, (w & 0xFFFF0000) | 0x7044);
            if (w >> 24 == 0x42 && v == kFirstFar) st32(at, (w & 0xFFFF0000) | 0x7043);
            if (w == kLookStub) st32(at, kAlive);
            if (w == kRumbleStub) st32(at, kRumble);
            if (w == kSendStub) st32(at, kSend);
            if (w == kCardStub) st32(at, kCardChanged);
            if (w == kCardSumStub) st32(at, kCardSum);
            continue;
        }
        static const bool camera_old = std::getenv("PS2_COOP3_CAMERA_OLD") != nullptr;
        if (camera_old && w >> 24 == 0x42 && (w & 0xFFFF) == kFirstFar) st32(at, (w & 0xFFFF0000) | 0x7043);  // (a state saved with the new camera)
        if (w == kEventTurn[0] && event_turn(at)) patch_event(at);
        if (w == kRumble && ld32(at - 4) >> 16 == 0x80FF) st32(at, kRumbleStub);
        if (w == kSend && (ld32(at - 4) >> 25) == 0x40 && std::getenv("PS2_COOP3_HOLD")) st32(at, kSendStub);
        static const bool trace_text = std::getenv("PS2_COOP3_TRACE_TEXT") != nullptr, move_text = !std::getenv("PS2_COOP3_NO_MOVE_TEXT");
        // player 3's move texts (also in states saved before): the name is made with x -195, the buttons come after "if the number is not 0"
        if (w == kMake && (ld32(at - 4) >> 25) == 0x40) st32(at, kMakeStub);
        static const bool card_switch = std::getenv("PS2_COOP3_CARD_SWITCH") != nullptr;
        if (w == kCardChanged && !card_switch && (ld32(at - 4) >> 25) == 0x40) st32(at, kCardStub);
        if (w == kCardSum && !card_switch && (ld32(at - 4) >> 25) == 0x40) st32(at, kCardSumStub);
        if ((w == kComboKeys || w == kComboKeysStub) && move_text && (ld32(at - 4) >> 25) == 0x40)  // the stub: a state of 1.1.1, with only Ben's side right
            for (std::uint32_t a = at - 0xA0; a < at; a += 4)
                if (move_side(a)) {
                    st32(a, 0xD0FF0001 | (ld32(a) & 0xFF00));
                    st32(at, kComboKeysStub);
                    break;
                }
        if (trace_text && (ld32(at - 4) >> 25) == 0x40) {
            static constexpr std::uint32_t kText[] = {0x16DBC0, 0x16DEE8, 0x16DFC8, 0x16E390, 0x16E558};
            for (unsigned i = 0; i < 5; ++i)
                if (w == kText[i]) st32(at, kStubs + 4 * (24 + i));
        }
        if (w == kSend && (ld32(at - 4) >> 25) == 0x40 && !std::getenv("PS2_COOP3_NO_PANELS"))  // the panels' hide and show, to anyone: stub 22
            for (std::uint32_t a = at - 8; a >= at - 0x18; a -= 4)
                if (ld32(a) == kHidePanels || ld32(a) == kShowPanels) {
                    st32(at, kSendStub);
                    break;
                }  // a hold to player 2 also to player 3 (stub 22)
        // the boss's life bar: y = 190, or 215 in the other picture mode (0x701D = 16). Always 215, under player 3's panel
        if (w == 0x5A05FF00 && ld32(at + 4) == 0x433E0000 && ld32(at + 8) == 0x420D701D && ld32(at + 20) == 0x5A05FF00 && ld32(at + 24) == 0x43570000)
            st32(at + 4, 0x43570000);
        // and where the bar is moved in each frame (r11 = r08, ..., r13 = r03, move): the place it goes to, r04, is checked there
        if (w == 0x0A11FF08 && ld32(at + 4) == 0x5D120100 && ld32(at + 8) == 0x43480000 && ld32(at + 20) == 0x0A13FF03 && ld32(at + 24) == 0x80FF1100 &&
            ld32(at + 28) == kMoveSprite && !std::getenv("PS2_COOP3_NO_BAR"))
            st32(at + 28, kBarStub);
        // a character's partner: rX = [7043], is it there, ry = [106D] (me), ...: the whole choice is made in stub 31
        if ((w & 0xFF00FFFF) == 0x42007043 && ld32(at + 12) == kAlive && (ld32(at + 20) & 0xFF00FFFF) == 0x4200106D && ld32(at + 32) == kAlive &&
            ld32(at + 36) == 0x82000202 && ld32(at + 40) >> 24 == 0xC9 && ld32(at + 56) == 0x88FFFFFF) {
            st32(at + 12, kPartnerStub);
            st32(at + 16, 0x88FFFFFF);
            continue;
        }
        // and the question before a joint blast: rX = partner (a call, then r6B = r20), is it there, does it wait ([F04F]), is it near
        if ((w & 0xFF00FFFF) == 0x4200F04F && ld32(at - 40) == 0x7E000000 && ld32(at - 32) == 0x82010002 && ld32(at - 28) >> 24 == 0x0A &&
            ld32(at - 24) == 0x82010100 && ld32(at - 16) == kAlive) {
            const std::uint32_t reg = ld32(at - 28) >> 16 & 0xFF;
            Writer{at - 40}.put({0x82010100, 0x81000000 | reg << 16 | reg << 8, kBlastStub, 0x82010000});
            continue;
        }
        // the camera's read of player 1: the first of the two farthest apart (frame); player 2's read there is the second (kSecondFar, below)
        if ((w & 0xFF00FFFF) == 0x42007043 && !std::getenv("PS2_COOP3_CAMERA_OLD")) {
            if ((join && at >= join - 0x800 && at < join + 0x600) || (pause && at >= pause - 0x400 && at < pause + 0x4000)) continue;
            bool character = false, camera = false;
            for (const std::uint32_t c : g_characters) character |= c && at >= c - kCharacter && at < c + 0x2800;
            for (std::uint32_t a = at - 0x140; a < at + 0x140 && !camera; a += 4) camera = ld32(a) == kMiddle;
            if (camera && !character) st32(at, (w & 0xFFFF0000) | kFirstFar);
            continue;
        }
        // a panels' hide or show that an older version gave to the nearer of 2 and 3 (saved states): back to player 2, and on below
        if ((w & 0xFF00FFFF) == (0x42000000u | kSecondNear)) {
            bool panels = false;
            for (std::uint32_t a = at + 4; a < at + 0x24 && !panels; a += 4) panels = ld32(a) == kHidePanels || ld32(a) == kShowPanels;
            for (std::uint32_t a = at + 4; a < at + 0x18 && !panels; a += 4) panels = scene_message(ld32(a)) && ld32(a - 4) >> 24 >= 0x5A && ld32(a - 4) >> 24 <= 0x7D;
            if (!panels) continue;
            st32(at, (w & 0xFFFF0000) | 0x7044);
            continue;
        }
        // player 2's own variable, or kSecondHere written by an older version (a saved state of before the nearer one): looked at again, so it is upgraded
        if ((w & 0xFF00FFFF) != 0x42007044 && (w & 0xFF00FFFF) != (0x42000000u | kSecondHere)) continue;
        if (join && at >= join - 0x800 && at < join + 0x600) continue;
        if (pause && at >= pause - 0x400 && at < pause + 0x4000) continue;
        if (patch_turns(at)) continue;
        bool character = false;
        for (const std::uint32_t c : g_characters) character |= c && at >= c - kCharacter && at < c + 0x2800;
        switch (ld32(at + 4) >> 24) {  // what follows in a script; anything else is no script
        case 0x0A: case 0x27: case 0x32: case 0x42: case 0x5A: case 0x78: case 0x80: case 0x81: case 0x82: break;
        default:
            if (ld32(at - 4) >> 24 != 0x78) continue;
        }
        bool near = false, camera = false;
        for (std::uint32_t a = at - 0x140; a < at + 0x140; a += 4) near |= ld32(a) == kDistance, camera |= ld32(a) == kMiddle;
        std::uint32_t ask = 0;  // a character looks for its partner: player 2, or player 3 without a player 2
        for (std::uint32_t a = at - 4; near && !character && a > at - 0x140 && !ask; a -= 4)
            if ((ld32(a) == kAlive || ld32(a) == kLookStub) && ld32(a - 4) >> 25 == 0x40) ask = a;
        // A thing of the level that does the same for player 1 and then player 2 (is player 1 there, ...; is player 2 there, ...): the fire the
        // Heatblast takes in, and the like. Player 3 has no turn of its own there: the nearer of 2 and 3 to the thing takes player 2's turn, as
        // with the characters. Only when player 1's check comes right before it, and never near something drawn (the panels).
        static std::uint32_t pair_end = 0;  // the next reads of the same turn (the check is often made twice) go the same way
        // a read that sends the panels' "hide" or "show" (a talk, a scene): to player 2 itself, and the send through stub 22, which tells player 3 too
        bool panels = false;
        for (std::uint32_t a = at + 4; a < at + 0x24 && !panels; a += 4) panels = ld32(a) == kHidePanels || ld32(a) == kShowPanels;
        if (panels && !character) {
            for (std::uint32_t a = at + 8; a < at + 0x30; a += 4)
                if (ld32(a) == kSend && ld32(a - 4) >> 25 == 0x40) {
                    st32(a, kSendStub);
                    break;
                }
            st32(at, (w & 0xFFFF0000) | kSecondHere);
            continue;
        }
        // a scene that holds the players, or lets them go: to player 2 itself and through stub 22 to player 3. It went to the nearer of the two: the
        // one who was nearer when the scene began stayed held when the other was nearer at its end.
        bool scene = false;
        for (std::uint32_t a = at + 4; a < at + 0x18 && !scene; a += 4) scene = scene_message(ld32(a)) && ld32(a - 4) >> 24 >= 0x5A && ld32(a - 4) >> 24 <= 0x7D;
        if (scene && !character) {
            for (std::uint32_t a = at + 8; a < at + 0x30; a += 4)
                if ((ld32(a) == kSend || ld32(a) == kSendStub) && ld32(a - 4) >> 25 == 0x40) {
                    st32(a, kSendStub);
                    break;
                }
            st32(at, (w & 0xFFFF0000) | kSecondHere);
            continue;
        }
        // "is player 2 there, and touching this?" (0x168128: a plate that wants a weight, the alien that may press it): the nearer of 2 and 3 to it
        static std::uint32_t touch_end = 0;  // the next reads of the same check, and the message to the one on it
        if (!character && at < touch_end) {
            touch_end = at + 0x40;
            st32(at, (w & 0xFFFF0000) | kSecondNear);
            continue;
        }
        if (!character && !ask && ld32(at + 8) == kAlive && ld32(at + 4) >> 25 == 0x40 && !std::getenv("PS2_COOP3_NO_TOUCH")) {
            bool touch = false;
            for (std::uint32_t a = at + 12; a < at + 0x60 && !touch; a += 4) touch = ld32(a) == kTouch && ld32(a - 4) >> 25 == 0x40;
            if (touch) {
                st32(at + 8, kLookStub);
                st32(at, (w & 0xFFFF0000) | kSecondNear);
                touch_end = at + 0x40;
                continue;
            }
        }
        if (!ask && !near && !character && !camera) {
            if (at < pair_end) {
                pair_end = at + 0x30;
                st32(at, (w & 0xFFFF0000) | kSecondNear);
                continue;
            }
            bool drawn = false;
            for (std::uint32_t a = at - 0x140; a < at + 0x140; a += 4) drawn |= ld32(a) == kMoveSprite || ld32(a) == kSprite || ld32(a) == kSpriteStub || ld32(a) == kMoveStub;
            for (std::uint32_t a = at - 4; !drawn && a > at - 0x28 && !ask; a -= 4)
                if ((ld32(a) == kAlive || ld32(a) == kLookStub || ld32(a) == kMeasure || ld32(a) == kMeasureStub) && ld32(a - 4) >> 25 == 0x40) {
                    // player 1 read just before the call, maybe with a step or two of 0x82 between (which block the registers are in)
                    for (std::uint32_t b = a - 8, n = 0; n < 3 && !ask; b -= 4, ++n) {
                        if ((ld32(b) & 0xFF00FFFF) == 0x42007043) ask = a;
                        else if (ld32(b) >> 24 != 0x82) break;
                    }
                }
            if (ask) pair_end = at + 0x30;
        }
        if (ask) st32(ask, ld32(ask) == kMeasure || ld32(ask) == kMeasureStub ? kMeasureStub : kLookStub);
        if (trace_targets()) {  // once for each place: how this script was given player 2
            static std::array<std::uint32_t, 512> told{};
            const auto free_slot = std::find(told.begin(), told.end(), 0u);
            if (free_slot != told.end() && std::find(told.begin(), told.end(), at) == told.end()) {
                *free_slot = at;
                std::fprintf(stderr, "[coop3] script at 0x%X reads player 2 as %s (measures distances: %s, character: %s)\n", at,
                             ask ? "the nearer of 2 and 3" : camera && !character ? "the farther (camera)" : "player 2 only", near ? "yes" : "no", character ? "yes" : "no");
            }
        }
        st32(at, (w & 0xFFFF0000) | (ask ? kSecondNear : camera && !character ? kSecondFar : kSecondHere));
    }
    if (at >= kScriptsEnd) at = kLevelScripts;
}

}  // namespace

static void keep_players() {
    // Who was in the level goes on into the next one. The map's choice of the next place starts it with the one whose controller chose
    // (pressed[0]: player 1, any other: player 2 alone, [7053]), and player 3 waits for Start: players 1 and 2 are made as they were
    // ([7053]: 1, 2 or 3, also when player 3 chose), and player 3 who was there is given Start. In the game's memory (kFree+0x4F2C: who, +0x4F30: frames with
    // nobody, +0x4F38: player 3 is still to come in), so that a quick save between two levels keeps it. PS2_COOP3_LEVEL_ALONE leaves the game's own way.
    if (ld32(kGlobals) >= 0x100000 && ld32(kGlobals) < kRamSize - 0x3000 && !std::getenv("PS2_COOP3_LEVEL_ALONE")) {
        constexpr std::uint32_t kWho = kFree + 0x4F2C, kNobody = kFree + 0x4F30, kGone = kFree + 0x4F34, kWaits = kFree + 0x4F38;
        const bool p1 = object(ld32(variable(0x7043))), p2 = object(ld32(variable(0x7044))), p3 = object(ld32(variable(kThird)));
        const std::uint32_t who = ld32(kWho) & 7, nobody = ld32(kNobody);
        if (p1 || p2 || p3) {
            if (nobody >= 60) {  // a level begins
                st32(kWaits, (who & 4) && !p3 ? 1 : 0);
                std::fprintf(stderr, "[coop3] a level begins: players %s%s%s were in the last one%s\n", who & 1 ? "1 " : "", who & 2 ? "2 " : "", who & 4 ? "3 " : "",
                             (who & 4) && !p3 ? "; player 3 comes in" : "");
            }
            st32(kNobody, 0);
            if (p3) {
                if (g_auto_start || ld32(kWaits)) g_came_alone = true;
                g_auto_start = 0, st32(kWaits, 0);
            } else if (ld32(kWaits) && g_pad.connected && !g_auto_start) {
                // Until it is in: a level that opens with a scene, a talk or a notice takes nobody in before these end, however long they are.
                g_auto_start = 90, g_auto_from = ld32(variable(kThird));
            }
            const bool waits = ld32(kWaits) && g_pad.connected;
            // in: kept; out for 10 s while the others play (left the game, not a fall): no longer
            std::uint32_t gone = ld32(kGone), now = who | (p1 ? 1 : 0) | (p2 ? 2 : 0) | (p3 ? 4 : 0);
            for (int i = 0; i < 3; ++i) {
                const bool in = i == 0 ? p1 : i == 1 ? p2 : p3;
                const std::uint32_t shift = 10 * i, n = gone >> shift & 0x3FF;
                const std::uint32_t m = in || (i == 2 && waits) ? 0 : std::min<std::uint32_t>(n + 1, 0x3FF);
                gone = (gone & ~(0x3FFu << shift)) | m << shift;
                if (m >= 600) now &= ~(1u << i);
            }
            st32(kGone, gone);
            st32(kWho, now);
        } else {
            st32(kNobody, std::min<std::uint32_t>(nobody + 1, 100000));
            st32(kGone, 0);
            const std::uint32_t chose = ld32(variable(0x7053));
            if (nobody >= 60 && (who & 3) && chose >= 1 && chose <= 3 && chose != (who & 3)) st32(variable(0x7053), who & 3);  // 1, 2 or both, as they were
        }
    }
}

bool on() {
    static const bool yes = os::env("PS2_COOP3") == "1";
    return yes;
}

void set_pad(std::uint16_t buttons, const std::uint8_t (&axes)[4], bool connected) {
    g_pad.buttons = buttons;
    std::copy(std::begin(axes), std::end(axes), std::begin(g_pad.axes));
    g_pad.connected = connected;
}

void start() {
    static bool ready = false;
    if (ready) return;
    ready = true;
    add_modules(&kModule, 1);
    std::fprintf(stderr, "[coop3] three players: the third controller joins with Start\n");
}

void look_for_level(bool front_end) {
    if (front_end) st32(kFree + 0x4F2C, 0), st32(kFree + 0x4F38, 0);  // another game: player 2 comes in with Start again
    keep_players();
    auto &second = g_search.join, &at = g_search.at;
    if (second && !matches(second, kSecond, std::size(kSecond))) second = 0;
    if (!second) {  // the script that makes player 2, as the game wrote it: 2 MB are looked through each frame
        for (const std::uint32_t end = std::min<std::uint32_t>(at + (2u << 20), kRamSize - 0x400); at < end && !second; at += 4)
            if (ld32(at) == kSecond[0] && matches(at, kSecond, std::size(kSecond)) && matches(at - kTurnBack, kTurn, std::size(kTurn))) second = at;
        if (at >= kRamSize - 0x400) at = 0x100000;
    }
    const std::uint32_t globals = ld32(kGlobals);
    const bool one = second && globals >= 0x100000 && globals < kRamSize - 0x3000 && object(ld32(variable(0x7043)));
    g_search.absent = one ? 0 : std::min(g_search.absent + (second ? 1 : 5), kNoLevel);
}

bool plays(int player) {
    if (player < 0 || player > 2 || ld32(kGlobals) < 0x100000 || ld32(kGlobals) >= kRamSize - 0x3000) return false;
    constexpr std::uint32_t kHandles[] = {0x7043, 0x7044, kThird};
    return object(ld32(variable(kHandles[player]))) || (ld32(kFree + 0x4F2C) >> player & 1);
}

bool in_level() { return g_search.absent < kNoLevel; }

std::uint16_t rumble() { return g_rumble >= 16 ? static_cast<std::uint16_t>(g_rumble << 8) : 0; }

void restart() {
    g_search = {};
    g_lists_fixed = 0;
    std::fill(std::begin(g_characters), std::end(g_characters), 0u);
}

void frame() {
    g_rumble = std::max(0, g_rumble - g_rumble_fade);
    start();
    static const bool trace_lists = std::getenv("PS2_COOP3_TRACE_LISTS") != nullptr;
    if (trace_lists && ld32(kGlobals) >= 0x100000) {  // debugging: the pressed and held lists while something is pressed
        const std::uint32_t pr = ld32(variable(0x702A)), hd = ld32(variable(0x7036)), dn = ld32(variable(0x7028));
        if (pr >= kFree && pr < kRamSize - 16 && (ld32(pr) | ld32(pr + 4) | ld32(pr + 8)))
            std::fprintf(stderr, "[coop3] lists: 702A %X: %X %X %X; 7036 %X: %X %X %X; 7028 %X: %X %X %X\n", pr, ld32(pr), ld32(pr + 4), ld32(pr + 8), hd, ld32(hd), ld32(hd + 4), ld32(hd + 8), dn,
                         ld32(dn), ld32(dn + 4), ld32(dn + 8));
    }
    // Between two levels (no player there at all) the second controller brings player 2 back only with Start: the game keeps any button it pressed
    // (square, X...) and makes player 2 with it when the next level begins, also a player 2 who had left.
    if (ld32(kGlobals) >= 0x100000 && ld32(kGlobals) < kRamSize - 0x3000 && !std::getenv("PS2_COOP3_ANY_BUTTON")) {
        const std::uint32_t one = ld32(variable(0x7043)), two = ld32(variable(0x7044)), three = ld32(variable(kThird));
        const std::uint32_t pressed = ld32(variable(0x702A));
        if (!(one && object(one)) && !(two && object(two)) && !(three && object(three)) && pressed >= 0x100000 - 0x40000 && pressed < kRamSize - 8 && !(pressed & 3)) {
            const std::uint32_t w = ld32(pressed + 4);
            if (w & ~0x0800u) {
                st32(pressed + 4, w & 0x0800u);
                static int told = 0;
                if (told++ < 20) std::fprintf(stderr, "[coop3] between levels: the second controller's buttons %X kept as %X (only Start brings player 2 back)\n", w, w & 0x0800u);
            }
        }
    }
    keep_players();
    // The Start that brings player 3 in also opens the pause, which tells everybody that it came, as with player 2. Only when it comes into the next
    // level by itself (keep_players presses Start for it) the pause, which asks for it in kPauseThird, does not see it for 30 frames.
    if (ld32(kGlobals) >= 0x100000 && ld32(kGlobals) < kRamSize - 0x3000) {
        static std::uint32_t was = 0, since = 0;
        static bool quiet = false;
        const std::uint32_t three = ld32(variable(kThird)), here = object(three) ? three : 0;
        if (here && here != was) quiet = g_auto_start || g_came_alone, g_came_alone = false;
        since = here && here == was ? std::min<std::uint32_t>(since + 1, 1000) : 0;
        was = here;
        st32(variable(kPauseThird), here && (since >= 30 || !quiet) && g_start_ago < 30 ? here : 0);
        if (ld32(kPause) == (0x420E0000u | kThird)) st32(kPause, 0x420E0000u | kPauseThird);  // a state saved before
    }
    // The scripts come with each level, at a place of their own: 2 MB are looked through each frame until both are found, and again when a level replaced them.
    auto &loop = g_search.loop, &join = g_search.join, &pause = g_search.pause, &at = g_search.at;
    if (loop && !matches(loop, kLoopDone, std::size(kLoopDone))) loop = 0;
    if (join && (ld32(join) != 0x7E000000 || ld32(join + 4) != kJoin - (join + 8))) join = 0;
    if (pause && ld32(pause + 0x88) != 0xD4FF0D00) pause = 0;
    if (!loop || !join || !pause) {
        for (const std::uint32_t end = std::min<std::uint32_t>(at + (2u << 20), kRamSize - 0x400); at < end; at += 4) {
            const std::uint32_t w = ld32(at);
            if (w == kLoop[0] && matches(at, kLoop, std::size(kLoop)) && patch_loop(at)) loop = at;
            else if (w == kLoopDone[0] && matches(at, kLoopDone, std::size(kLoopDone))) loop = at;  // a saved state that has it
            else if (w == kSecond[0] && matches(at, kSecond, std::size(kSecond)) && patch_join(at)) join = at - kTurnBack;
            else if (w == kStart[0] && matches(at, kStart, std::size(kStart)) && (ld32(at + 0x88) == 0xD4FF0D00 || patch_pause(at))) pause = at;
            else if (w == 0x7E000000 && ld32(at + 4) == kJoin - (at + 8)) {
                join = at;  // the same: the characters are where they were
                int n = 0;
                for (std::uint32_t a = at; a < std::min<std::uint32_t>(at + (2u << 20), kRamSize) && n < 8; a += 4)
                    if ((ld32(a) & 0xFF00FFFF) == 0x81008F00 && ld32(a + 4) == kDataStub) g_characters[n++] = a;
            }
        }
        if (at >= kRamSize - 0x400) at = 0x100000;
    }
    g_search.absent = join && object(ld32(variable(0x7043))) ? 0 : std::min(g_search.absent + (join ? 1 : 5), kNoLevel);
    if (loop) move_lists();
    if (const std::uint32_t left = ld32(kPair + 8)) st32(kPair + 8, left > kPairFrames ? 0 : left - 1);
    if (join) {
        next_fallen(join);
        if (!std::getenv("PS2_COOP3_TWO_RETURNS")) no_second_return();
        const std::uint32_t two = ld32(variable(0x7044)), three = ld32(variable(kThird));
        const std::uint32_t one = object(ld32(variable(0x7043))), a = object(two), b = object(three);
        st32(variable(kSecondHere), a || !b ? two : three);
        // the one a new player is put beside: player 1, or with player 1 out of the game (Drop Player One) the other partner
        place_new(one ? one : b, a, 0);
        place_new(one ? one : a, b, 1);
        sample_low(one ? one : a ? a : b);
        panel_under_talks(one, a, b);
        rescue(one ? one : b, a, one ? b : 0, 0);
        rescue(one ? one : a, b, one ? a : 0, 1);
        // A scene holds the players (a message with 2, and 3 lets go), and some scenes let go only of players 1 and 2: player 3 stood held, with no
        // panel, no ring and no control. When the others are free for a second, player 3 is let go too, and player 2
        // in the same way (a state saved when the message had gone to the other).
        if (b && !std::getenv("PS2_COOP3_NO_RELEASE")) {
            static unsigned held[2] = {};
            const std::uint32_t h1 = one ? hold_mark(one) : 0, h2 = a ? hold_mark(a) : 0, h3 = hold_mark(b);
            const auto free_now = [](std::uint32_t h) { return !h || !ld32(h); };
            const auto let_go = [&](int i, std::uint32_t h, bool others) {
                held[i] = h && ld32(h) == 1 && others ? held[i] + 1 : 0;
                if (held[i] < 60) return;
                held[i] = 0;
                st32(h, 0);
                std::fprintf(stderr, "[coop3] player %d was still held by a scene the others had left: let go\n", i + 2);
            };
            let_go(0, h2, h1 && free_now(h1) && free_now(h3));
            let_go(1, h3, (h1 || h2) && free_now(h1) && free_now(h2));
        }
        if (std::getenv("PS2_COOP3_TRACE")) {  // where the three are, every second
            static std::uint32_t frames = 0;
            if (++frames % 60 == 0) {
                // the player characters in the object table (0x200 in +0x10): more than the players is a copy left over
                int bodies = 0;
                const std::uint32_t globals = ld32(kGlobals);
                for (std::uint32_t i = 0; globals >= 0x100000 && globals < kRamSize - 0x2000 && i < 512; ++i) {
                    const std::uint32_t h = ld32(globals + 8 * i), o = ld32(globals + 8 * i + 4);
                    if (h && o >= 0x100000 && o < kRamSize - 0x400 && (ld32(o + 0xC) & 0x800) && (ld32(o + 0x10) & 0x200)) ++bodies;
                }
                const auto at = [](std::uint32_t o, int k) { return o ? real(ld32(o + kPlace + 4 * k)) : 0.0f; };
                const auto hold = [](std::uint32_t o) { const std::uint32_t h = o ? hold_mark(o) : 0; return h ? ld32(h) : 9u; };
                std::fprintf(stderr, "[coop3] held: %X %X %X\n", hold(one), hold(a), hold(b));
                std::fprintf(stderr, "[coop3] players: 1 %s%.1f %.1f %.1f; 2 %s%.1f %.1f %.1f; 3 %s%.1f %.1f %.1f; %d player bodies; kept data 1 %X, 2 %X, 3 %X\n", one ? "" : "absent ",
                             at(one, 0), at(one, 1), at(one, 2), a ? "" : "absent ", at(a, 0), at(a, 1), at(a, 2), b ? "" : "absent ", at(b, 0), at(b, 1), at(b, 2), bodies,
                             ld32(variable(0x7047)), ld32(variable(0x7048)), ld32(variable(kThirdData)));
            }
        }
        // The camera keeps two in the picture, and nobody walks out of it: the two of the three who are farthest apart (the third is between them).
        // A change takes 1.2 times the distance, or two pairs that are as far would take turns.
        {
            const std::uint32_t first_h = ld32(variable(0x7043));
            const std::uint32_t handles[3] = {first_h, two, three}, objs[3] = {one, a, b};
            int pick_i = 0, pick_j = 1;  // as the game has it
            float best = -1.0f;
            const std::uint32_t cur_i = ld32(variable(kFirstFar)), cur_j = ld32(variable(kSecondFar));
            float current = -1.0f;
            for (int i = 0; i < 3; ++i)
                for (int j = i + 1; j < 3; ++j) {
                    if (!objs[i] || !objs[j]) continue;
                    const float d = away(objs[i], objs[j]);
                    if ((handles[i] == cur_i && handles[j] == cur_j) || (handles[i] == cur_j && handles[j] == cur_i)) current = d;
                    if (d > best) best = d, pick_i = i, pick_j = j;
                }
            if (best < 0.0f) {  // fewer than two: the one there, and player 2 as the game reads it
                pick_i = one ? 0 : a ? 1 : 2, pick_j = 1;
                if (pick_i == 1) pick_j = 2;
            } else if (current >= 0.0f && best <= current * 1.44f) {
                pick_i = -1;  // keep the pair
            }
            if (pick_i >= 0) {
                st32(variable(kFirstFar), handles[pick_i]);
                st32(variable(kSecondFar), handles[pick_j]);
            }
        }
        look_for_scripts(join, pause);
        {  // the game's own scripts below the level's (0x77xxxx: the save after a level) ask "was the card switched?" too
            static const bool card_switch = std::getenv("PS2_COOP3_CARD_SWITCH") != nullptr;
            static std::uint32_t frames = 0;
            if (!card_switch && frames++ % 120 == 0)
                for (std::uint32_t p = 0x100004; p < kLevelScripts; p += 4)
                    if ((ld32(p) == kCardChanged || ld32(p) == kCardSum) && (ld32(p - 4) >> 25) == 0x40) st32(p, ld32(p) == kCardSum ? kCardSumStub : kCardStub);
        }
        if (std::getenv("PS2_COOP3_COUNT")) {  // how the level's scripts read player 2, every 10 seconds
            static std::uint32_t frames = 0;
            if (++frames % 600 == 0) {
                int plain = 0, here = 0, nearer = 0, farther = 0, look = 0;
                for (std::uint32_t p = kLevelScripts; p < kScriptsEnd; p += 4) {
                    const std::uint32_t w = ld32(p);
                    if (w == kLookStub) ++look;
                    if (w >> 24 != 0x42) continue;
                    const std::uint32_t v = w & 0xFFFF;
                    plain += v == 0x7044, here += v == kSecondHere, nearer += v == kSecondNear, farther += v == kSecondFar;
                }
                std::fprintf(stderr, "[coop3] the level's scripts read player 2 as: 0x7044 %d, here %d, nearer %d, farther %d; distance checks that ask us %d\n", plain, here, nearer, farther, look);
                for (std::uint32_t p = kLevelScripts; p < kScriptsEnd; p += 4) {  // the ones that take player 2 only, but measure distances near by
                    const std::uint32_t w = ld32(p);
                    if (w >> 24 != 0x42 || ((w & 0xFFFF) != kSecondHere && (w & 0xFFFF) != 0x7044)) continue;
                    bool near = false;
                    for (std::uint32_t a = p - 0x140; a < p + 0x140; a += 4) near |= ld32(a) == kDistance;
                    bool character = false;
                    for (const std::uint32_t c : g_characters) character |= c && p >= c - kCharacter && p < c + 0x2800;
                    if (near) std::fprintf(stderr, "[coop3]   0x%X reads %s next to a distance check (character: %s)\n", p, (w & 0xFFFF) == 0x7044 ? "0x7044" : "here", character ? "yes" : "no");
                }
            }
        }    }
}

// Enemies that come near the players and take none of them as their target (a test: PS2_ENEMY_WATCH=1 switches it on). Every half second the game's object
// table is looked through: a character (0x800 in +0xC) that is no player (0x200 in +0x10) has a target when one of its script's registers holds the
// number of a player. One that stays within 10 of a player for 10 s without one gets a line in states/gargalos/inimigos.txt and a save state of that
// moment (quick_slow_save), once for each enemy. Only reads the game's memory: a replay and the LAN stay the same.
// a block: 'DIAR', frame, the number of objects, three players' handles; each object: handle, address, kind, flags, x, y, z, a sum of its 0x400 bytes, a sum
// of its script's registers; each player who is there: his handle, 0x400 bytes of the object, 0x400 of the registers, 0x100 of what he keeps between characters
void diary(std::uint64_t frame) {
    static std::FILE *const file = [] {
        const std::string path = os::env("PS2_DIARY");
        return path.empty() ? nullptr : os::open(path, "wb");
    }();
    if (!file || frame % 5 != 0) return;
    const std::uint32_t globals = ld32(kGlobals);
    if (globals < 0x100000 || globals >= kRamSize - 0x2000) return;
    const auto inside = [](std::uint32_t at) { return at >= 0x100000 && at < kRamSize - 0x400; };
    const auto sum = [&](std::uint32_t at) {
        std::uint32_t h = 2166136261u;
        for (std::uint32_t i = 0; inside(at) && i < 0x400; i += 4) h = (h ^ ld32(at + i)) * 16777619u;
        return h;
    };
    std::vector<std::uint32_t> out = {0x52414944, static_cast<std::uint32_t>(frame), 0, ld32(variable(0x7043)), ld32(variable(0x7044)), ld32(variable(kThird))};
    for (std::uint32_t i = 0; i < 512; ++i) {
        const std::uint32_t handle = ld32(globals + 8 * i), at = ld32(globals + 8 * i + 4);
        if (!handle || !inside(at)) continue;
        ++out[2];
        out.insert(out.end(), {handle, at, ld32(at + 0xC), ld32(at + 0x10), ld32(at + kPlace), ld32(at + kPlace + 4), ld32(at + kPlace + 8), sum(at), sum(ld32(at + 0x1F8))});
    }
    constexpr std::uint32_t kKept[] = {0x7047, 0x7048, kThirdData};
    for (int p = 0; p < 3; ++p) {
        const std::uint32_t at = object(out[3 + static_cast<std::size_t>(p)]), regs = at ? ld32(at + 0x1F8) : 0;
        if (!at) continue;
        const std::uint32_t kept = object(ld32(variable(kKept[p])));
        out.push_back(out[3 + static_cast<std::size_t>(p)]);
        for (std::uint32_t i = 0; i < 0x400; i += 4) out.push_back(ld32(at + i));
        for (std::uint32_t i = 0; i < 0x400; i += 4) out.push_back(inside(regs) ? ld32(regs + i) : 0);
        for (std::uint32_t i = 0; i < 0x100; i += 4) out.push_back(kept ? ld32(kept + i) : 0);
    }
    std::fwrite(out.data(), 4, out.size(), file);
    std::fflush(file);
}

void watch(std::uint64_t frame) {
    static const bool off = os::env("PS2_ENEMY_WATCH") != "1";
    if (off || frame % 30 != 0) return;
    const std::uint32_t globals = ld32(kGlobals);
    if (globals < 0x100000 || globals >= kRamSize - 0x2000) return;
    const std::uint32_t players[3] = {ld32(variable(0x7043)), ld32(variable(0x7044)), ld32(variable(kThird))};
    std::uint32_t where[3];
    for (int i = 0; i < 3; ++i) where[i] = object(players[i]);
    if (!where[0] && !where[1] && !where[2]) return;
    struct Seen {
        std::uint32_t handle = 0, object = 0;
        std::uint64_t first = 0, last = 0;
        unsigned lonely = 0;  // half seconds near a player without a target
        bool told = false, moved = false;  // moved: walked 1 or more since it appeared (spawners and props stand still)
        float x = 0, z = 0;
    };
    static std::array<Seen, 96> seen{};
    for (std::uint32_t i = 0; i < 512; ++i) {
        const std::uint32_t handle = ld32(globals + 8 * i), at = ld32(globals + 8 * i + 4);
        if (!handle || at < 0x100000 || at >= kRamSize - 0x400) continue;
        if (!(ld32(at + 0xC) & 0x800) || (ld32(at + 0x10) & 0x200)) continue;
        if (handle == players[0] || handle == players[1] || handle == players[2]) continue;
        auto it = std::find_if(seen.begin(), seen.end(), [&](const Seen &s) { return s.handle == handle && s.object == at; });
        if (it == seen.end()) {
            it = std::min_element(seen.begin(), seen.end(), [](const Seen &a, const Seen &b) { return a.last < b.last; });
            *it = Seen{handle, at, frame, frame, 0, false, false, real(ld32(at + kPlace)), real(ld32(at + kPlace + 8))};
        }
        it->last = frame;
        const float dx = real(ld32(at + kPlace)) - it->x, dz = real(ld32(at + kPlace + 8)) - it->z;
        it->moved |= dx * dx + dz * dz > 1.0f;
        float nearest = 1e30f;
        int who = -1;
        for (int p = 0; p < 3; ++p)
            if (where[p] && away(at, where[p]) < nearest) nearest = away(at, where[p]), who = p;
        const std::uint32_t regs = ld32(at + 0x1F8);
        int target = -1;
        if (regs >= 0x100000 && regs < kRamSize - 0x400)
            for (std::uint32_t r = 0x40; r < 0x100 && target < 0; ++r)
                for (int p = 0; p < 3; ++p)
                    if (players[p] && ld32(regs + 4 * r) == players[p]) target = p;
        if (target >= 0 || nearest > 100.0f || !it->moved) {
            it->lonely = 0;
            continue;
        }
        if (++it->lonely < 20 || it->told) continue;
        it->told = true;
        std::time_t now = std::time(nullptr);
        std::tm tm{};
#ifdef _WIN32
        localtime_s(&tm, &now);
#else
        localtime_r(&now, &tm);
#endif
        char name[80], line[400];
        std::strftime(name, sizeof name, "inimigo_%Y-%m-%d_%H-%M-%S", &tm);
        std::snprintf(name + std::strlen(name), sizeof name - std::strlen(name), "_f%llu", static_cast<unsigned long long>(frame));
        std::snprintf(line, sizeof line,
                      "%s quadro %llu: inimigo %X (objeto %X, tipo %X, script %X) a %.1f do jogador %d ha 10 s sem alvo; apareceu no quadro %llu; "
                      "jogadores %X %X %X; coop3 %s | ponto states/gargalos/%s.state\n",
                      name + 8, static_cast<unsigned long long>(frame), handle, at, ld32(at + 0xC), ld32(at + 0x1E8), std::sqrt(nearest), who + 1,
                      static_cast<unsigned long long>(it->first), players[0], players[1], players[2], on() ? "ligado" : "desligado", name);
        std::fprintf(stderr, "[inimigos] %s", line);
        const std::string folder = quick_folder("states") + "/gargalos";
        std::error_code error;
        std::filesystem::create_directories(os::path(folder), error);
        if (std::FILE *out = os::open(folder + "/inimigos.txt", "ab")) {
            std::fputs(line, out);
            std::fclose(out);
        }
        quick_slow_save(name);
    }
}
}  // namespace ps2::coop3
