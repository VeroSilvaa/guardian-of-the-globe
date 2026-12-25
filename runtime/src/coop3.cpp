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
#include <cstring>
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
constexpr std::uint32_t kLeave = 0x1C4DA159, kSend = 0x16C660, kAlive = 0x16FF88;  // the message that ends a character, the calls that send one and ask for one
constexpr std::uint32_t kBack = kFree + 0xEC0;     // what the script that makes the players does a while after player 3 fell
constexpr std::uint32_t kFallen = kFree + 0xF80;   // who else fell meanwhile, one bit each, and that script's object
constexpr std::uint32_t kStubs = kFree + 0x1000;    // addresses the script calls; the code is third_pad below
constexpr std::uint32_t kGlobals = 0x222594;        // points at the scripts' global block
constexpr std::uint32_t kVariables = 0x1004;        // variable 0x7000 in that block
constexpr std::uint32_t kThird = 0x73FC;            // a variable no script uses: player 3
constexpr std::uint32_t kThirdData = 0x73FD;        // another: what player 3 keeps from one character to the next (0x7047 and 0x7048 for the others)
constexpr std::uint32_t kDataKind = 0x781814, kDataHash = 0x3F61B67A;  // what those are made of
constexpr std::uint32_t kSecondHere = 0x73FA;       // what other scripts take for player 2: player 3 when 2 is not playing
constexpr std::uint32_t kSecondFar = 0x73F9;        // for the camera, which keeps two in the picture: the farther of the two from player 1
constexpr std::uint32_t kMiddle = 0x17F260;         // only the camera calls it with the players
constexpr std::uint32_t kSecondNear = 0x73FB;       // and what one that measures distances does: the nearer of the two to the character that asks
constexpr std::uint32_t kCharacter = 0xCF00;        // how far before that place a character's script begins, at the most
constexpr std::uint32_t kLevelScripts = 0x800000;  // the ones before it are always there: they look after the controllers and the discs
constexpr std::uint32_t kScriptsEnd = 0x1B00000;    // no script was seen past it
constexpr std::uint32_t kPlace = 0x50;              // in a character's object, which is also its script's context: x, y, z
constexpr std::uint32_t kDistance = 0x17E9D0;
constexpr std::uint32_t kFrame = 504;               // in a script's context: its registers. A character's first one is its player's number, 0 to 2
constexpr std::uint32_t kSprite = 0x179410;         // makes a picture of the panel: which one, x, y (0 is the middle, down is positive)
constexpr std::uint32_t kMoveSprite = 0x179828;     // moves one: the picture, x, y
constexpr std::uint32_t kGround = 0x166200;         // gives a character what is drawn under it: the red ring, the blue one or a plain shadow
constexpr std::uint32_t kRing = kFree + 0x2000;     // the green ring: a copy of the red one
constexpr std::uint32_t kRingSize = 0xB60, kShadowName = 0x64616853;
constexpr float kPanelDown = 316.0f;                // from the top panel's place to the third one's

// what the controller script calls, in the order of its calls; each takes the number of the controller
constexpr std::array<std::uint32_t, 10> kReads = {0x177238, 0x177290, 0x1772E8, 0x177340, 0x177398, 0x177400, 0x177468, 0x1775C0, 0x177628, 0x177690};

struct Pad {
    std::uint16_t buttons = 0;
    std::uint8_t axes[4] = {0x80, 0x80, 0x80, 0x80};
    bool connected = false;
};
Pad g_pad;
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

void take_pad() {
    const std::uint32_t before = ld32(kPad);
    const std::uint32_t held = g_pad.connected ? static_cast<std::uint32_t>((g_pad.buttons & 0xFFu) << 8 | g_pad.buttons >> 8) : 0u;  // in the game's order of the two bytes
    st32(kPad, held);
    st32(kPad + 4, held & ~before);
    st32(kPad + 8, before & ~held);
    st32(kPad + 12, g_pad.connected ? 3u : 0u);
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

// r5: where the answer goes, r6: the arguments (as every function a script calls)
void third_pad(Cpu &c, std::uint32_t entry, std::uint32_t depth) {
    const std::uint32_t which = entry - 1;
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
    case 1: case 2: case 3: answer = ld32(kPad + 4 * (which - 1)); break;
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
    const std::uint32_t red = at - 0x40, model = ld32(red);
    if (model < 0x100000 || model >= kRamSize - kRingSize || ld32(model + 16) != kShadowName || ld32(model + 0x34) != kRingSize) return;  // not the plain one
    if (player < 2) {
        if (ld32(variable(kThird))) st32(c.r[5].w[0], red + 0x20 * player);
        return;
    }
    for (std::uint32_t i = 0; i < kRingSize; i += 4) {
        std::uint32_t w = ld32(model + i);
        if (w >= model && w < model + kRingSize) w += kRing + 0x20 - model;                                  // points into itself
        else if (i >= 0x140 && (w & 0xFFFFFF00) == 0x80000000 && w != 0x80000000) w = 0x80000000 | (w & 0xFF) * 0x140 / 0x100 << 8;  // red to green
        st32(kRing + 0x20 + i, w);
    }
    st32(kRing, kRing + 0x20);
    st32(c.r[5].w[0], kRing);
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

void choose_second(std::uint32_t asks) {
    const std::uint32_t two = ld32(variable(0x7044)), three = ld32(variable(kThird));
    const std::uint32_t a = object(two), b = object(three);
    st32(variable(kSecondNear), !b ? two : !a ? three : away(asks, b) < away(asks, a) ? three : two);
}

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
    bool standing = false;
    for (int i = 0; i < 3; ++i) standing |= players[i] && !(fallen >> i & 1);
    st32(kFallen + 4, script);
    if (!standing) {
        st32(kFallen, 0);
        return true;
    }
    if (who >= 0 && down >= 3) st32(regs + 4 * 0x0A, static_cast<std::uint32_t>(who));
    else if (who >= 0 && down != static_cast<std::uint32_t>(who)) st32(kFallen, ld32(kFallen) | 1u << who);
    return false;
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

void stub(Cpu &c, std::uint32_t entry, std::uint32_t depth) {
    if (entry <= kReads.size()) return third_pad(c, entry, depth);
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
    if (entry == 14) {
        ground(c);
        return call(c, kGround, depth + 1);
    }
    if (entry == 15) {  // an enemy is about to look at the players
        choose_second(c.r[4].w[0]);
        return call(c, kAlive, depth + 1);
    }
    if (player_of(c) == 2) st32(c.r[6].w[0] + 8, word(real(ld32(c.r[6].w[0] + 8)) + kPanelDown));  // the argument is a passing value of the script
    call(c, entry == 12 ? kSprite : kMoveSprite, depth + 1);
}

constexpr std::uint16_t kEntries[17] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
constexpr std::uint32_t kDataStub = kStubs + 4 * 10, kSpriteStub = kStubs + 4 * 11, kMoveStub = kStubs + 4 * 12, kGroundStub = kStubs + 4 * 13, kLookStub = kStubs + 4 * 14, kFellStub = kStubs + 4 * 15;
constexpr UnitInfo kUnit = {0, 68, stub, kEntries};
constexpr ModuleInfo kModule = {"coop3", kStubs, 68, nullptr, 0, &kUnit, 1};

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
    w.put({0x420E0000 | kThird, 0x810E0E00, kAlive, 0x7A0E000D,    // no player 3: on to the end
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

// Every other script that looks at player 2 - the enemies, the camera, what is in the level. They come and go with the parts of a level, so a piece of the
// memory is looked through in every frame.
void look_for_scripts(std::uint32_t join, std::uint32_t pause) {
    static std::uint32_t at = kLevelScripts;
    const std::uint32_t end = std::min<std::uint32_t>(at + (512u << 10), kScriptsEnd);
    for (; at < end; at += 4) {
        const std::uint32_t w = ld32(at);
        if ((w & 0xFF00FFFF) != 0x42007044) continue;
        if (join && at >= join - 0x800 && at < join + 0x600) continue;
        if (pause && at >= pause - 0x400 && at < pause + 0x4000) continue;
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
        if (ask) st32(ask, kLookStub);
        st32(at, (w & 0xFFFF0000) | (ask ? kSecondNear : camera && !character ? kSecondFar : kSecondHere));
    }
    if (at >= kScriptsEnd) at = kLevelScripts;
}

}  // namespace

bool on() {
    static const bool yes = os::env("PS2_COOP3") == "1";
    return yes;
}

void set_pad(std::uint16_t buttons, const std::uint8_t (&axes)[4], bool connected) {
    g_pad.buttons = buttons;
    std::copy(std::begin(axes), std::end(axes), std::begin(g_pad.axes));
    g_pad.connected = connected;
}

void frame() {
    static bool ready = false;
    if (!ready) {
        ready = true;
        add_modules(&kModule, 1);
        std::fprintf(stderr, "[coop3] three players: the third controller joins with Start\n");
    }
    // The scripts come with each level, at a place of their own: 2 MB are looked through each frame until both are found, and again when a level replaced them.
    static std::uint32_t loop = 0, join = 0, pause = 0, at = 0x100000;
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
    if (loop) move_lists();
    if (join) {
        next_fallen(join);
        const std::uint32_t two = ld32(variable(0x7044)), three = ld32(variable(kThird));
        const std::uint32_t one = object(ld32(variable(0x7043))), a = object(two), b = object(three);
        st32(variable(kSecondHere), a || !b ? two : three);
        // a change takes 1.2 times the distance, or two who are as far would take turns
        const bool now_three = ld32(variable(kSecondFar)) == three;
        const bool far_three = b && (!a || (one && away(one, b) * (now_three ? 1.44f : 1.0f) > away(one, a) * (now_three ? 1.0f : 1.44f)));
        st32(variable(kSecondFar), far_three ? three : two);
        look_for_scripts(join, pause);
    }
}

}  // namespace ps2::coop3
