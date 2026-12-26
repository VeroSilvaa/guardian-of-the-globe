#pragma once
// The LAN game (docs/LAN-2-jogadores.md): every machine runs the whole game, and only the controllers of each frame go over the network
// (lockstep). The host is player 1. When it starts, it sends the state of its game and its memory card, so all go on from the same frame.
// A thread of its own keeps the network; the window shows status() and the emulation calls exchange(), check() and the hand-over below.
//
// Tests without a window:
//   PS2_LAN=host | join:<address>[:port], PS2_LAN_PORT (9160)
//   PS2_LAN_START=<frame>    the host starts by itself at that frame or later, once a client is in
//   PS2_LAN_DELAY=<frames>   how far ahead the commands are sent (else it follows the measured network)
//   PS2_LAN_LOSS=<percent>, PS2_LAN_LAG=<ms>, PS2_LAN_JITTER=<ms>   a worse network for the packets of the lockstep that this side sends
#include <cstdint>
#include <string>
#include <vector>

namespace ps2::lan {

constexpr int kPlayers = 3;     // room for them in the protocol
constexpr int kMaxClients = 1;  // allowed now: one host and one client. The second client comes when two players are done

struct Pad {
    std::uint16_t buttons = 0;
    std::uint8_t axes[4] = {0x80, 0x80, 0x80, 0x80};
    std::uint8_t l2 = 0xFF, r2 = 0xFF;
    std::uint8_t connected = 0;
    std::uint8_t unused = 0;
};
static_assert(sizeof(Pad) == 10);

// --- the window ---
enum class Phase { off, searching, joining, room };
enum class Why { none, port, network, address, no_answer, version, disc, options, full, host_left, client_left, lost };
struct Host {
    std::string name, address;
    int players = 1, places = 2;
    std::uint32_t id = 0;  // of the room: one machine answers under each of its addresses
};
struct Status {
    Phase phase = Phase::off;
    bool host = false;
    bool playing = false;       // the lockstep runs, or its state is on the way
    bool can_start = false;
    int player = 0;             // this machine's, from 0
    std::string names[kPlayers];  // empty: not there
    std::vector<Host> hosts;    // searching
    Why why = Why::none;        // why the last attempt or game ended
    int percent = -1;           // of the host's state received so far; -1: none on its way
    std::string waiting;        // the game stands still for this player (for more than half a second)
    unsigned version = 0;       // changes with everything above but percent
};
Status status();
void open_room(const std::string &name);  // host
void search(const std::string &name);
void join(const std::string &name, const std::string &address);
// the LAN game is in the menus outside the levels, where only the host's buttons count
void set_in_menus(bool on, bool film, bool plays);
bool plays();  // this machine's player is in the level, or comes into it without Start
bool in_menus();
bool film();  // a film plays there (the end of a level): everybody watches it
// debugging, PS2_LAN_AUTO=1 with PS2_LAN=host or join[:address]: the two find each other and begin by themselves, again after either was closed;
// no pages, no "Please Wait", and other versions, discs or options are only noted in the log
bool automatic();
void leave();
void start();                // host: at the next safe point the state goes out
std::string own_address();   // empty: no network
void set_build(std::uint64_t id);  // the number of this program's sources (cmake/lan_build_id.cmake), before main(); without it the program's file counts

// --- the emulation ---
void configure_from_environment(std::uint64_t frame);  // each frame: PS2_LAN and PS2_LAN_START
bool playing();
bool hosting();              // playing, as the host
int player();
void resync(const char *why);  // host: the state goes out again
// The pads of `frame` for all players: `local` is this machine's controller, given to the game a few frames later on every side. Waits for the
// commands of this frame. False: there is no LAN game (any more), `out` was not written.
bool exchange(std::uint64_t frame, const Pad &local, Pad (&out)[kPlayers]);
void check(std::uint64_t frame, std::uint32_t digest);  // the host compares them, and sends its state again when they differ
double take_waited_ms();     // how long exchange() waited since the last call

// what the emulation must do at its next safe point
enum class Want { none, share, take, restore };
Want wanted();
struct Shared {
    std::uint64_t frame = 0, rtc = 0;
    std::uint8_t pace = 1, portuguese = 0, pal = 0, unused[5] = {};
    std::vector<std::uint8_t> state, card;
};
bool share(const Shared &s);  // host: sent to the client; the lockstep begins at frame + 1. False: nobody is there any more
bool take(Shared &s);         // client: what arrived; the lockstep begins once taken() is called
void taken(bool ok);
void restored();              // client: its own game is back

// for tests (tests/lan_test.cpp)
std::vector<std::uint8_t> pack(const std::vector<std::uint8_t> &in);
bool unpack(const std::uint8_t *in, std::size_t size, std::vector<std::uint8_t> &out, std::size_t expect);

}  // namespace ps2::lan
