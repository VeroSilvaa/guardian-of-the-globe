// The LAN game's network (see lan.hpp and docs/LAN-2-jogadores.md).
//
// One port, 9160. TCP carries the room (names, the check that both run the same program and disc) and the host's state; a side that goes away is
// noticed by it. UDP carries the search and, while playing, the commands. The host stands in the middle: a client sends its commands to the host, the
// host answers with the finished set of each frame, and a set is final. So all play the same even when somebody drops out (the host's sets say from
// which frame on that controller is gone), and only the host must be reachable. Every packet carries all that the other side has not confirmed, so a
// lost one costs nothing but time.
//
// A command is for frame + delay; the first `delay` frames after a start use still controllers. exchange() waits for the set of the frame it plays.
#include "ps2/lan.hpp"

#include "ps2/coop3.hpp"
#include "ps2/disc.hpp"
#include "ps2/os.hpp"
#include "ps2/system.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <random>
#include <thread>
#include <utility>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
using Socket = SOCKET;
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
using Socket = int;
#define INVALID_SOCKET (-1)
#endif

namespace ps2::lan {
namespace {

using Bytes = std::vector<std::uint8_t>;
using Clock = std::chrono::steady_clock;
using std::chrono::milliseconds;

constexpr std::uint32_t kMagic = 0x4C303142;  // "B10L"
constexpr std::uint16_t kProtocol = 2;
constexpr std::size_t kRing = 256;            // frames kept
constexpr std::size_t kMostCommands = 40;     // in one packet
constexpr std::size_t kMostState = 200u << 20, kMostSmall = 4096;
constexpr auto kSilence = std::chrono::seconds(10);

enum Kind : std::uint8_t { kSearch = 1, kFound, kCommands, kSets };                                 // UDP
enum Message : std::uint8_t { kHello = 1, kWelcome, kRefuse, kRoom, kState, kPing, kPong, kLoaded };  // TCP

// select() takes no socket above FD_SETSIZE (Android ends a program that tries)
bool fits(Socket s) {
#ifdef _WIN32
    return s != INVALID_SOCKET;
#else
    return s >= 0 && s < FD_SETSIZE;
#endif
}

#ifdef _WIN32
bool would_block() { return WSAGetLastError() == WSAEWOULDBLOCK; }
void shut(Socket s) { closesocket(s); }
void prepare(Socket s) {
    u_long yes = 1;
    ioctlsocket(s, FIONBIO, &yes);
}
constexpr int kNoSignal = 0;
#else
bool would_block() { return errno == EWOULDBLOCK || errno == EAGAIN || errno == EINPROGRESS; }
void shut(Socket s) { close(s); }
void prepare(Socket s) { fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK); }
constexpr int kNoSignal = MSG_NOSIGNAL;
#endif

struct Out {
    Bytes b;
    template <class T> Out &pod(const T &v) {
        const auto *p = reinterpret_cast<const std::uint8_t *>(&v);
        b.insert(b.end(), p, p + sizeof v);
        return *this;
    }
    Out &text(const std::string &t) {
        const auto n = static_cast<std::uint8_t>(std::min<std::size_t>(t.size(), 40));
        pod(n);
        b.insert(b.end(), t.begin(), t.begin() + n);
        return *this;
    }
};

struct In {  // never reads past the end: everything here comes from the network
    const std::uint8_t *at, *end;
    bool ok = true;
    template <class T> T pod() {
        T v{};
        if (static_cast<std::size_t>(end - at) < sizeof v) ok = false, at = end;
        else std::memcpy(&v, at, sizeof v), at += sizeof v;
        return v;
    }
    std::string text() {
        const std::size_t n = pod<std::uint8_t>();
        if (static_cast<std::size_t>(end - at) < n) return ok = false, std::string();
        std::string t(reinterpret_cast<const char *>(at), n);
        at += n;
        for (char &c : t)
            if (static_cast<unsigned char>(c) < 32) c = '?';
        return t;
    }
};

struct Identity {  // what must be the same on both sides
    std::uint16_t protocol = kProtocol;
    std::uint64_t program = 0;  // the sources it was built from (set_build): another build may play another way
    std::uint64_t disc = 0;
    std::uint8_t coop3 = 0, widescreen = 0;
};

struct Peer {
    Socket s = INVALID_SOCKET;
    sockaddr_in udp{};
    bool udp_known = false;
    std::uint32_t token = 0;
    std::string name;
    bool welcome = false, connecting = false, gone = false;
    int player = 0;
    Bytes in;
    std::deque<std::shared_ptr<const Bytes>> out;
    std::size_t out_at = 0;
    Clock::time_point heard = Clock::now(), pinged{};
    double rtt = 0;  // the worst of late: for the log
    double trips[8] = {};   // the newest times there and back, in a ring
    unsigned timed = 0;     // how many were measured
    // Measured anew at each start, one every 15 ms as in the game: the Wi-Fi of two phones took 230 ms for a moment as one joined, 4 ms afterwards, and the
    // whole game kept 12 frames of delay. A start waits up to three seconds for such a moment to pass.
    bool counting = false;
    Clock::time_point counted{};
    void count() { counting = true, timed = 0, counted = Clock::now(); }
    bool measured() const { return counting && ((timed >= 24 && usual_trip() < 35) || Clock::now() - counted > std::chrono::seconds(3)); }
    double usual_trip() const {  // three in four are no longer than this: one hiccup of the Wi-Fi (a phone's radio waking up as it joins) must not set the delay of a whole game
        const std::size_t n = std::min<std::size_t>(timed, std::size(trips));
        if (!n) return rtt;
        double sorted[std::size(trips)];
        std::copy_n(trips, n, sorted);
        std::sort(sorted, sorted + n);
        return sorted[(n - 1) * 3 / 4];
    }
    // the lockstep, on the host
    bool plays = false;
    std::uint64_t have = 0;   // its commands are here up to this frame
    std::uint64_t acked = 0;  // it has the sets up to this frame
    Pad pads[kRing];
    struct {
        std::uint64_t frame = 0;
        std::uint32_t value = 0;
    } checks[8];
};

struct Set {
    Pad pad[kPlayers];
};

struct State {
    std::mutex m;
    std::condition_variable cv;
    bool running = false, network = false;
    std::uint16_t port = 9160;
    Status st;
    std::string name;
    Socket udp = INVALID_SOCKET, listen = INVALID_SOCKET;
    std::vector<std::unique_ptr<Peer>> peers;  // on a client: the host
    std::vector<std::pair<Host, Clock::time_point>> found;
    Clock::time_point searched{};
    std::mt19937 dice{std::random_device{}()};
    // the lockstep
    Want want = Want::none;
    bool active = false;  // exchange() works
    bool begun = false;   // the host has started once: who comes back gets the state at once
    bool foreign = false; // the game in memory is the shared one: at its end this machine goes back to where it was before (the main menu)
    std::uint32_t game = 0;
    std::uint64_t first = 0, next = 0, mine_to = 0, sets_to = 0, mine_acked = 0;
    int delay = 3;
    Pad mine[kRing];
    Set sets[kRing];
    Clock::time_point sent{};
    Bytes arrived;  // client: the message with the host's state
    struct {
        std::uint64_t frame = 0;
        std::uint32_t value = 0;
    } seen[64], newest;
    std::uint64_t same_to = 0, told = 0;
    bool differed = false;
    int resyncs = 0;
    double waited = 0;
    // the worse network of the tests
    int loss = 0, lag = 0, jitter = 0;
    struct Late {
        Clock::time_point at;
        sockaddr_in to;
        Bytes b;
    };
    std::vector<Late> late;
};
// never destroyed: the network thread may still run when the program ends
State &g = *new State;

int env_int(const char *name, int fallback) {
    const std::string v = os::env(name);
    return v.empty() ? fallback : std::atoi(v.c_str());
}

void changed() { ++g.st.version; }

std::string text_of(const sockaddr_in &a) {
    char t[64] = "";
    inet_ntop(AF_INET, &a.sin_addr, t, sizeof t);
    return t;
}

std::uint64_t mix(std::uint64_t h, std::uint64_t v) {
    h = (h ^ v) * 0x9E3779B97F4A7C15ull;
    return h ^ (h >> 29);
}

std::uint64_t g_build = 0;

const Identity &identity() {
    static const Identity id = [] {
        Identity i;
        if (g_build) {
            i.program = g_build;
        } else {
#ifdef _WIN32
        std::wstring file(32768, L'\0');
        file.resize(GetModuleFileNameW(nullptr, file.data(), static_cast<DWORD>(file.size())));
        std::ifstream in(std::filesystem::path(file), std::ios::binary);
#else
        std::ifstream in("/proc/self/exe", std::ios::binary);
#endif
        Bytes b(1 << 20);
        std::uint64_t h = 1;
        while (in.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(b.size())), in.gcount() > 0) {
            const auto n = static_cast<std::size_t>(in.gcount());
            for (std::size_t at = 0; at < n; at += 8) {
                std::uint64_t w = 0;
                std::memcpy(&w, b.data() + at, std::min<std::size_t>(8, n - at));
                h = mix(h, w);
            }
        }
        i.program = h;
        }
        std::error_code error;
        const auto disc = std::filesystem::file_size(os::path(g_options.disc_path), error);
        i.disc = mix(7, error ? 0 : disc);
        for (const char c : os::utf8(os::path(g_options.program_path).filename())) i.disc = mix(i.disc, static_cast<std::uint8_t>(c));
        i.coop3 = coop3::on();
        i.widescreen = g_options.widescreen;
        return i;
    }();
    return id;
}

void put_identity(Out &o) {
    const Identity &i = identity();
    o.pod(i.protocol).pod(i.program).pod(i.disc).pod(i.coop3).pod(i.widescreen);
}

}  // namespace
void set_build(std::uint64_t id) { g_build = id; }
bool automatic() {
    static const bool on = env_int("PS2_LAN_AUTO", 0) != 0 && !os::env("PS2_LAN").empty();
    return on;
}
namespace {

Why compare_identity(In &in) {  // (reads all of it: the name comes next)
    const Identity &i = identity();
    const auto protocol = in.pod<std::uint16_t>();
    const auto program = in.pod<std::uint64_t>(), disc = in.pod<std::uint64_t>();
    const auto coop = in.pod<std::uint8_t>(), wide = in.pod<std::uint8_t>();
    if (protocol != i.protocol || program != i.program) return Why::version;
    if (disc != i.disc) return Why::disc;
    return coop != i.coop3 || wide != i.widescreen ? Why::options : Why::none;
}

// --- sending ---

void queue(Peer &p, Message kind, const Bytes &body) {
    auto b = std::make_shared<Bytes>();
    b->reserve(body.size() + 5);
    const auto n = static_cast<std::uint32_t>(body.size());
    for (int i = 0; i < 4; ++i) b->push_back(static_cast<std::uint8_t>(n >> 8 * i));
    b->push_back(kind);
    b->insert(b->end(), body.begin(), body.end());
    p.out.push_back(std::move(b));
}

void put_out(const Bytes &b, const sockaddr_in &to) {
    sendto(g.udp, reinterpret_cast<const char *>(b.data()), static_cast<int>(b.size()), 0, reinterpret_cast<const sockaddr *>(&to), sizeof to);
}

void send_game(const Bytes &b, const sockaddr_in &to) {
    if (g.loss && static_cast<int>(g.dice() % 100) < g.loss) return;
    if (g.lag || g.jitter) {
        const int ms = g.lag + (g.jitter ? static_cast<int>(g.dice() % static_cast<unsigned>(g.jitter + 1)) : 0);
        g.late.push_back({Clock::now() + milliseconds(ms), to, b});
        return;
    }
    put_out(b, to);
}

void send_commands() {  // client
    if (g.peers.empty()) return;
    Peer &host = *g.peers.front();
    const std::uint64_t from = std::max(g.mine_acked, g.first + static_cast<std::uint64_t>(g.delay) - 1) + 1;
    const std::size_t n = g.mine_to >= from ? std::min<std::size_t>(kMostCommands, g.mine_to - from + 1) : 0;
    Out o;
    o.pod(kMagic).pod(kCommands).pod(host.token).pod(g.game).pod(g.sets_to).pod(g.newest.frame).pod(g.newest.value).pod(from).pod(static_cast<std::uint8_t>(n));
    for (std::size_t i = 0; i < n; ++i) o.pod(g.mine[(from + i) % kRing]);
    send_game(o.b, host.udp);
}

void send_sets(Peer &p) {  // host
    if (!p.udp_known) return;
    const std::uint64_t from = p.acked + 1;
    const std::size_t n = g.sets_to >= from ? std::min<std::size_t>(kMostCommands, g.sets_to - from + 1) : 0;
    Out o;
    o.pod(kMagic).pod(kSets).pod(p.token).pod(g.game).pod(p.have).pod(from).pod(static_cast<std::uint8_t>(n));
    for (std::size_t i = 0; i < n; ++i) o.pod(g.sets[(from + i) % kRing]);
    send_game(o.b, p.udp);
}

void send_lockstep() {
    g.sent = Clock::now();
    if (!g.st.host) return send_commands();
    for (auto &p : g.peers)
        if (p->plays) send_sets(*p);
}

// host: the sets that are complete now
bool finish_sets() {
    bool any = false;
    for (;;) {
        const std::uint64_t f = g.sets_to + 1;
        if (g.mine_to < f) break;
        bool all = true;
        for (auto &p : g.peers) all &= !p->plays || p->have >= f;
        if (!all) break;
        Set s;
        s.pad[0] = g.mine[f % kRing];
        for (auto &p : g.peers)
            if (p->plays) s.pad[p->player] = p->pads[f % kRing];
        g.sets[f % kRing] = s;
        g.sets_to = f;
        any = true;
    }
    if (any) g.cv.notify_all();
    return any;
}

// --- the room ---

void tell_room() {
    Out o;
    for (const std::string &n : g.st.names) o.text(n);
    for (auto &p : g.peers)
        if (p->welcome) queue(*p, kRoom, o.b);
    changed();
}

void stop_playing() {
    if (!g.active && g.want == Want::none && !g.st.playing) return;
    g.active = false;
    g.st.playing = false;
    g.st.waiting.clear();
    g.st.percent = -1;
    g.arrived.clear();
    g.want = g.foreign ? Want::restore : Want::none;
    changed();
    g.cv.notify_all();
}

void close_all() {
    for (auto &p : g.peers)
        if (p->s != INVALID_SOCKET) shut(p->s);
    g.peers.clear();
    if (g.udp != INVALID_SOCKET) shut(g.udp);
    if (g.listen != INVALID_SOCKET) shut(g.listen);
    g.udp = g.listen = INVALID_SOCKET;
    g.found.clear();
    g.late.clear();
    g.st.hosts.clear();
    for (std::string &n : g.st.names) n.clear();
    g.st.phase = Phase::off;
    g.st.can_start = false;
    g.begun = false;
    changed();
}

void end_with(Why why) {
    stop_playing();
    close_all();
    g.st.why = why;
}

void update_start() {
    bool can = false;
    for (auto &p : g.peers) can |= p->welcome && !p->plays;
    g.st.can_start = g.st.host && can;
    changed();
}

void drop(Peer &p, Why why) {
    if (p.gone) return;
    p.gone = true;
    if (!g.st.host) return;  // (the caller ends the client's side)
    if (!p.welcome) return;
    std::fprintf(stderr, "[lan] %s (player %d) is gone\n", p.name.c_str(), p.player + 1);
    p.plays = p.welcome = false;
    g.st.names[p.player].clear();
    g.st.why = why;
    bool left = false;
    for (auto &q : g.peers) left |= q->plays;
    if (g.active && left) {
        if (finish_sets()) send_lockstep();
    } else {
        stop_playing();
    }
    tell_room();
    update_start();
}

int places() { return 1 + std::min(kMaxClients, coop3::on() ? 2 : 1); }

void message(Peer &p, std::uint8_t kind, Bytes body) {
    In in{body.data(), body.data() + body.size()};
    if (kind == kPing) return queue(p, kPong, body);
    if (kind == kPong) {
        const auto then = in.pod<std::int64_t>();
        const double ms = static_cast<double>(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count() - then) / 1000.0;
        if (in.ok && ms >= 0 && ms < 5000) p.trips[p.timed++ % std::size(p.trips)] = ms;
        if (in.ok && ms >= 0 && ms < 5000) p.rtt = p.rtt == 0 ? ms : std::max(ms, p.rtt * 0.8 + ms * 0.2);  // up at once, down slowly
        return;
    }
    if (g.st.host) {
        if (kind == kHello && !p.welcome) {
            Why no = in.pod<std::uint32_t>() == kMagic ? compare_identity(in) : Why::version;
            const std::string name = in.text();
            if (!in.ok) no = Why::version;
            else if (no != Why::none && automatic()) {
                std::fprintf(stderr, "[lan] debugging: %s has another %s, let in all the same\n", name.c_str(), no == Why::version ? "version" : no == Why::disc ? "disc" : "set of options");
                no = Why::none;
            }
            int place = 0;
            for (int i = 1; i < places() && !place; ++i)
                if (g.st.names[i].empty()) place = i;
            if (no == Why::none && !place) no = Why::full;
            if (no != Why::none) {
                std::fprintf(stderr, "[lan] %s was refused (reason %d)\n", text_of(p.udp).c_str(), static_cast<int>(no));
                queue(p, kRefuse, Out{}.pod(static_cast<std::uint8_t>(no)).b);
                return;
            }
            p.welcome = true;
            p.player = place;
            p.name = name.empty() ? "?" : name;
            p.token = static_cast<std::uint32_t>(g.dice()) | 1u;
            g.st.names[place] = p.name;
            g.st.why = Why::none;
            queue(p, kWelcome, Out{}.pod(p.token).pod(static_cast<std::uint8_t>(place)).b);
            std::fprintf(stderr, "[lan] player %d joined: %s (%s)\n", place + 1, p.name.c_str(), text_of(p.udp).c_str());
            tell_room();
            update_start();
            if (g.begun) g.want = Want::share, g.st.playing = true;  // back in a game that goes on
        } else if (kind == kLoaded && in.pod<std::uint32_t>() == g.game) {
            std::fprintf(stderr, "[lan] %s has the state\n", p.name.c_str());
        }
        return;
    }
    if (kind == kRefuse) {
        const auto why = in.pod<std::uint8_t>();
        return end_with(why > static_cast<int>(Why::none) && why <= static_cast<int>(Why::lost) ? static_cast<Why>(why) : Why::version);
    }
    if (kind == kWelcome) {
        p.token = in.pod<std::uint32_t>();
        const int player = in.pod<std::uint8_t>();
        if (!in.ok || player < 1 || player >= kPlayers) return end_with(Why::version);
        p.welcome = true;
        g.st.player = player;
        g.st.phase = Phase::room;
        std::fprintf(stderr, "[lan] in the room of %s, player %d\n", text_of(p.udp).c_str(), player + 1);
        return changed();
    }
    if (kind == kRoom) {
        for (std::string &n : g.st.names) n = in.text();
        p.name = g.st.names[0];
        return changed();
    }
    if (kind == kState && p.welcome) {
        g.active = false;  // (a state in the middle of a game: the old lockstep is over)
        g.arrived = std::move(body);
        g.want = Want::take;
        g.st.playing = true;
        g.st.percent = 100;
        changed();
        g.cv.notify_all();
    }
}

void read_messages(Peer &p) {
    std::size_t at = 0;
    while (!p.gone && p.in.size() - at >= 5) {
        std::uint32_t n;
        std::memcpy(&n, p.in.data() + at, 4);
        const std::uint8_t kind = p.in[at + 4];
        if (n > (!g.st.host && kind == kState ? kMostState : kMostSmall)) {
            p.gone = true;
            return;
        }
        if (kind == kState) {
            if (!g.st.playing) g.st.playing = true, changed();
            g.st.percent = static_cast<int>((p.in.size() - at - 5) * 100 / std::max(n, 1u));
            if (p.in.capacity() < n + 5u) p.in.reserve(n + 5u);
        }
        if (p.in.size() - at - 5 < n) break;
        Bytes body(p.in.begin() + static_cast<std::ptrdiff_t>(at + 5), p.in.begin() + static_cast<std::ptrdiff_t>(at + 5 + n));
        at += 5u + n;
        message(p, kind, std::move(body));
        if (g.peers.empty()) return;  // the room was closed: p is gone
    }
    p.in.erase(p.in.begin(), p.in.begin() + static_cast<std::ptrdiff_t>(at));
}

void say_hello(Peer &p) {
    Out o;
    o.pod(kMagic);
    put_identity(o);
    o.text(g.name);
    queue(p, kHello, o.b);
}

// false: the connection is over
bool serve_peer(Peer &p, bool readable, bool writable, bool failed) {
    if (p.connecting) {
        if (failed) return false;
        if (!writable) return Clock::now() - p.heard < std::chrono::seconds(6);
        int error = 0;
#ifdef _WIN32
        int size = sizeof error;
#else
        socklen_t size = sizeof error;
#endif
        getsockopt(p.s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char *>(&error), &size);
        if (error) return false;
        p.connecting = false;
        p.heard = Clock::now();
        say_hello(p);
    }
    while (!p.out.empty()) {
        const Bytes &b = *p.out.front();
        const int n = static_cast<int>(send(p.s, reinterpret_cast<const char *>(b.data() + p.out_at), static_cast<int>(std::min<std::size_t>(b.size() - p.out_at, 256u << 10)), kNoSignal));
        if (n <= 0) {
            if (would_block()) break;
            return false;
        }
        p.heard = std::max(p.heard, Clock::now() - kSilence / 2);  // it takes what is sent
        p.out_at += static_cast<std::size_t>(n);
        if (p.out_at == b.size()) p.out.pop_front(), p.out_at = 0;
    }
    if (readable) {
        static Bytes block(256u << 10);
        for (int i = 0; i < 16; ++i) {
            const int n = static_cast<int>(recv(p.s, reinterpret_cast<char *>(block.data()), static_cast<int>(block.size()), 0));
            if (n == 0) return false;
            if (n < 0) {
                if (would_block()) break;
                return false;
            }
            p.heard = Clock::now();
            p.in.insert(p.in.end(), block.begin(), block.begin() + n);
        }
        read_messages(p);
        if (g.peers.empty()) return true;
        if (p.gone) return false;
    }
    const auto now = Clock::now();
    if (now - p.pinged > milliseconds(p.counting && !p.measured() ? 15 : p.timed < 12 ? 100 : 1000)) {
        p.pinged = now;
        queue(p, kPing, Out{}.pod(static_cast<std::int64_t>(std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count())).b);
    }
    return now - p.heard < kSilence;
}

// --- the packets ---

void compare_checks(Peer &p) {
    for (auto &c : p.checks) {
        if (!c.frame || g.differed) continue;
        const auto &mine = g.seen[c.frame / 15 % 64];
        if (mine.frame != c.frame) continue;
        if (mine.value == c.value) {
            g.same_to = std::max(g.same_to, c.frame);
        } else {
            std::fprintf(stderr, "[lan] DIFFERENT: the game of %s went another way between frame %llu and frame %llu (%08x here, %08x there)\n", p.name.c_str(),
                         static_cast<unsigned long long>(g.same_to), static_cast<unsigned long long>(c.frame), mine.value, c.value);
            g.differed = true;
            ++g.resyncs;
            g.want = Want::share;
        }
        c.frame = 0;
    }
}

std::atomic<bool> g_in_menus{true}, g_film{false}, g_plays{false};
const std::uint32_t kRoomId = std::random_device{}();

void packet(const std::uint8_t *data, std::size_t size, const sockaddr_in &from) {
    In in{data, data + size};
    if (in.pod<std::uint32_t>() != kMagic) return;
    const auto kind = in.pod<std::uint8_t>();
    if (kind == kSearch && g.st.host) {
        Out o;
        int here = 0;
        for (const std::string &n : g.st.names) here += !n.empty();
        o.pod(kMagic).pod(kFound).pod(static_cast<std::uint8_t>(here)).pod(static_cast<std::uint8_t>(places())).text(g.name).pod(kRoomId);
        put_out(o.b, from);
        return;
    }
    if (kind == kFound && g.st.phase == Phase::searching) {
        Host h;
        h.players = in.pod<std::uint8_t>();
        h.places = in.pod<std::uint8_t>();
        h.name = in.text();
        h.id = in.pod<std::uint32_t>();
        h.address = text_of(from);
        if (!in.ok) return;
        // this very machine answers under each of its addresses
        for (auto &[known, when] : g.found) {
            if (known.id != h.id && known.address != h.address) continue;
            if (known.id == h.id) h.address = known.address;
            when = Clock::now();
            if (known.players != h.players || known.name != h.name || known.id != h.id) known = h, changed();
            return;
        }
        if (g.found.size() < 8) g.found.emplace_back(h, Clock::now()), changed();
        return;
    }
    const auto token = in.pod<std::uint32_t>();
    const auto game = in.pod<std::uint32_t>();
    if (kind == kCommands && g.st.host) {
        for (auto &p : g.peers) {
            if (!p->welcome || p->token != token) continue;
            if (from.sin_addr.s_addr != p->udp.sin_addr.s_addr) return;
            p->udp = from;
            p->udp_known = true;
            if (game != g.game || !p->plays) return;
            const auto acked = in.pod<std::uint64_t>(), check_frame = in.pod<std::uint64_t>();
            const auto check_value = in.pod<std::uint32_t>();
            const auto first = in.pod<std::uint64_t>();
            const int n = in.pod<std::uint8_t>();
            if (!in.ok) return;
            if (acked <= g.sets_to) p->acked = std::max(p->acked, acked);
            const std::uint64_t had = p->have;
            for (int i = 0; i < n; ++i) {
                const Pad pad = in.pod<Pad>();
                if (!in.ok) break;
                const std::uint64_t f = first + static_cast<std::uint64_t>(i);
                if (f == p->have + 1 && f < g.next + kRing / 2) p->pads[f % kRing] = pad, p->have = f;
            }
            if (check_frame) {
                auto &c = p->checks[check_frame / 15 % 8];
                if (check_frame > c.frame && check_frame > g.same_to) c.frame = check_frame, c.value = check_value, compare_checks(*p);
            }
            if (g.active && p->have != had && finish_sets()) send_lockstep();
            return;
        }
        return;
    }
    if (kind == kSets && !g.st.host && !g.peers.empty()) {
        Peer &host = *g.peers.front();
        if (host.token != token || game != g.game || !g.active || from.sin_addr.s_addr != host.udp.sin_addr.s_addr) return;
        const auto acked = in.pod<std::uint64_t>(), first = in.pod<std::uint64_t>();
        const int n = in.pod<std::uint8_t>();
        if (!in.ok) return;
        if (acked <= g.mine_to) g.mine_acked = std::max(g.mine_acked, acked);
        bool any = false;
        for (int i = 0; i < n; ++i) {
            const Set s = in.pod<Set>();
            if (!in.ok) break;
            const std::uint64_t f = first + static_cast<std::uint64_t>(i);
            if (f == g.sets_to + 1 && f < g.next + kRing / 2) g.sets[f % kRing] = s, g.sets_to = f, any = true;
        }
        if (any) g.cv.notify_all();
    }
}

std::vector<std::uint32_t> own_addresses() {  // in network order
    std::vector<std::uint32_t> all;
#ifndef _WIN32
    // (the name of an Android device leads only to 127.0.0.1.) The mobile network is no broadcast one: nobody to play with is there
    ifaddrs *found = nullptr;
    if (getifaddrs(&found) != 0) return all;
    for (const ifaddrs *a = found; a; a = a->ifa_next)
        if (a->ifa_addr && a->ifa_addr->sa_family == AF_INET && a->ifa_flags & IFF_UP && a->ifa_flags & IFF_BROADCAST && !(a->ifa_flags & IFF_LOOPBACK))
            all.push_back(reinterpret_cast<const sockaddr_in *>(a->ifa_addr)->sin_addr.s_addr);
    freeifaddrs(found);
#else
    char host[256] = "";
    gethostname(host, sizeof host - 1);
    addrinfo hints{}, *list = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(host, nullptr, &hints, &list) == 0) {
        for (const addrinfo *a = list; a; a = a->ai_next) all.push_back(reinterpret_cast<const sockaddr_in *>(a->ai_addr)->sin_addr.s_addr);
        freeaddrinfo(list);
    }
#endif
    return all;
}

void ask_for_hosts(const std::vector<std::uint32_t> &own) {
    const Bytes b = Out{}.pod(kMagic).pod(kSearch).b;
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(g.port);
    to.sin_addr.s_addr = htonl(INADDR_BROADCAST);
    put_out(b, to);
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // another copy on this machine
    put_out(b, to);
    for (const std::uint32_t a : own) {  // the first one only leaves by one adapter
        to.sin_addr.s_addr = a | htonl(0xFF);
        put_out(b, to);
    }
#ifndef _WIN32
    // Phones that save power, and some routers, lose what goes to everybody: every third second each neighbour is asked by itself
    static unsigned times = 0;
    if (times++ % 3) return;
    for (const std::uint32_t a : own) {
        const std::uint32_t h = ntohl(a), net = h & ~0xFFu;
        if (h >> 24 != 10 && h >> 16 != 0xC0A8 && h >> 20 != 0xAC1) continue;  // home networks only
        for (std::uint32_t last = 1; last < 255; ++last) {
            if ((net | last) == h) continue;
            to.sin_addr.s_addr = htonl(net | last);
            put_out(b, to);
        }
    }
#endif
}

void network_thread() {
    std::vector<std::uint32_t> own;
    std::unique_lock<std::mutex> hold(g.m);
    for (;;) {
        fd_set readable, writable, failed;
        FD_ZERO(&readable);
        FD_ZERO(&writable);
        FD_ZERO(&failed);
        Socket most = 0;
        int sockets = 0;
        const auto watch = [&](Socket s, bool write) {
            if (s == INVALID_SOCKET) return;
            FD_SET(s, &readable);
            FD_SET(s, &failed);
            if (write) FD_SET(s, &writable);
            most = std::max(most, s);
            ++sockets;
        };
        watch(g.udp, false);
        watch(g.listen, false);
        for (auto &p : g.peers) watch(p->s, p->connecting || !p->out.empty());
        const int wait_ms = !sockets ? 20 : g.late.empty() ? 4 : 1;
        const bool searching = g.st.phase == Phase::searching && Clock::now() - g.searched > std::chrono::seconds(1);
        const Socket udp = g.udp;
        hold.unlock();
        if (searching) own = own_addresses();  // (it can take a moment)
        int ready = 0;
        if (sockets) {
            timeval t{0, wait_ms * 1000};
            ready = select(static_cast<int>(most) + 1, &readable, &writable, &failed, &t);
        } else {
            std::this_thread::sleep_for(milliseconds(wait_ms));
        }
        hold.lock();
        if (ready < 0) {  // a socket was closed meanwhile
            FD_ZERO(&readable);
            FD_ZERO(&writable);
            FD_ZERO(&failed);
        }
        if (udp != g.udp) continue;                                              // another room: the sets are of the old sockets
        if (g.udp == INVALID_SOCKET) continue;
        if (searching && g.st.phase == Phase::searching) {
            g.searched = Clock::now();
            ask_for_hosts(own);
        }
        const auto now = Clock::now();
        if (const auto old = std::remove_if(g.found.begin(), g.found.end(), [&](const auto &h) { return now - h.second > std::chrono::seconds(6); }); old != g.found.end())
            g.found.erase(old, g.found.end()), changed();
        for (std::size_t i = 0; i < g.late.size();) {
            if (g.late[i].at > now) {
                ++i;
                continue;
            }
            put_out(g.late[i].b, g.late[i].to);
            g.late.erase(g.late.begin() + static_cast<std::ptrdiff_t>(i));
        }
        for (;;) {
            std::uint8_t b[2048];
            sockaddr_in from{};
#ifdef _WIN32
            int size = sizeof from;
#else
            socklen_t size = sizeof from;
#endif
            const int n = static_cast<int>(recvfrom(g.udp, reinterpret_cast<char *>(b), sizeof b, 0, reinterpret_cast<sockaddr *>(&from), &size));
            if (n < 0) {
#ifdef _WIN32
                if (WSAGetLastError() == WSAECONNRESET) continue;  // the answer of a machine without the game to an earlier packet
#endif
                break;
            }
            packet(b, static_cast<std::size_t>(n), from);
        }
        if (g.listen != INVALID_SOCKET && FD_ISSET(g.listen, &readable)) {
            sockaddr_in from{};
#ifdef _WIN32
            int size = sizeof from;
#else
            socklen_t size = sizeof from;
#endif
            const Socket s = accept(g.listen, reinterpret_cast<sockaddr *>(&from), &size);
            if (s != INVALID_SOCKET) {
                if (g.peers.size() >= 8 || !fits(s)) {
                    shut(s);
                } else {
                    prepare(s);
                    const int yes = 1;
                    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&yes), sizeof yes);
                    auto p = std::make_unique<Peer>();
                    p->s = s;
                    p->udp = from;
                    g.peers.push_back(std::move(p));
                }
            }
        }
        const std::size_t before = g.peers.size();
        for (std::size_t i = 0; i < std::min(before, g.peers.size()); ++i) {
            Peer &p = *g.peers[i];
            const bool set = ready > 0;
            if (serve_peer(p, set && FD_ISSET(p.s, &readable), set && FD_ISSET(p.s, &writable), set && FD_ISSET(p.s, &failed))) {
                if (g.peers.empty()) break;
                continue;
            }
            if (g.st.host) {
                const Why why = Clock::now() - p.heard >= kSilence ? Why::lost : Why::client_left;
                const bool over = g.st.playing && p.plays;
                drop(p, why);
                if (over) {  // the game ends for all: a message, and back to the main menu
                    end_with(why);
                    break;
                }
            } else {
                std::fprintf(stderr, "[lan] the connection to the host is over\n");
                end_with(!p.welcome ? Why::no_answer : Clock::now() - p.heard >= kSilence ? Why::lost : Why::host_left);
                break;
            }
        }
        std::erase_if(g.peers, [](const std::unique_ptr<Peer> &p) {
            if (p->gone && p->s != INVALID_SOCKET) shut(p->s);
            return p->gone;
        });
        if (g.active && now - g.sent > milliseconds(12)) send_lockstep();
    }
}

bool open_sockets(bool host) {
    if (!g.running) {
#ifdef _WIN32
        WSADATA wsa;
        g.network = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
#else
        g.network = true;
#endif
        g.port = static_cast<std::uint16_t>(std::clamp(env_int("PS2_LAN_PORT", 9160), 1, 65535));
        g.loss = std::clamp(env_int("PS2_LAN_LOSS", 0), 0, 90);
        g.lag = std::clamp(env_int("PS2_LAN_LAG", 0), 0, 1000);
        g.jitter = std::clamp(env_int("PS2_LAN_JITTER", 0), 0, 1000);
        g.running = true;
        std::thread(network_thread).detach();
    }
    if (!g.network) return g.st.why = Why::network, false;
    g.udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (!fits(g.udp)) {
        close_all();
        return g.st.why = Why::network, false;
    }
    const int yes = 1;
    setsockopt(g.udp, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char *>(&yes), sizeof yes);
    sockaddr_in me{};
    me.sin_family = AF_INET;
    me.sin_addr.s_addr = htonl(INADDR_ANY);
    me.sin_port = htons(host ? g.port : 0);
    bool ok = bind(g.udp, reinterpret_cast<const sockaddr *>(&me), sizeof me) == 0;
    prepare(g.udp);
    if (ok && host) {
        g.listen = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        ok = fits(g.listen);
#ifndef _WIN32
        if (ok) setsockopt(g.listen, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
#endif
        ok = ok && bind(g.listen, reinterpret_cast<const sockaddr *>(&me), sizeof me) == 0 && ::listen(g.listen, 4) == 0;
        if (ok) prepare(g.listen);
    }
    if (ok) return true;
    std::fprintf(stderr, "[lan] port %u cannot be used\n", g.port);
    close_all();
    g.st.why = Why::port;
    return false;
}

void begin_lockstep(std::uint64_t frame) {  // the state is of `frame`
    g.first = g.next = frame + 1;
    g.sets_to = g.mine_to = g.mine_acked = frame + static_cast<std::uint64_t>(g.delay);
    Set still;
    still.pad[0].connected = 1;
    for (int i = 1; i < kPlayers; ++i) still.pad[i].connected = !g.st.names[i].empty();
    for (std::uint64_t f = g.first; f <= g.sets_to; ++f) g.sets[f % kRing] = still;
    for (auto &s : g.seen) s = {};
    g.newest = {};
    g.same_to = frame;
    g.told = frame;
    g.differed = false;
    g.active = true;
    g.st.playing = true;
    g.st.percent = -1;
    g.sent = {};
    changed();
}

}  // namespace

// --- packing: runs and repeats, as LZ4 does it; a state is mostly zeros ---

Bytes pack(const Bytes &in) {
    Bytes out;
    out.reserve(in.size() / 3 + 64);
    std::vector<std::uint32_t> table(1u << 16, 0);  // position + 1
    const std::size_t size = in.size();
    std::size_t at = 0, from = 0;
    const auto word = [&](std::size_t i) {
        std::uint32_t w;
        std::memcpy(&w, in.data() + i, 4);
        return w;
    };
    const auto extra = [&](std::size_t n) {
        for (n -= 15; n >= 255; n -= 255) out.push_back(255);
        out.push_back(static_cast<std::uint8_t>(n));
    };
    const auto put = [&](std::size_t length, std::size_t back) {  // the literals since `from`, then a repeat (0: none, the end)
        const std::size_t plain = at - from, code = length ? length - 4 : 0;
        out.push_back(static_cast<std::uint8_t>(std::min<std::size_t>(plain, 15) << 4 | std::min<std::size_t>(code, 15)));
        if (plain >= 15) extra(plain);
        out.insert(out.end(), in.begin() + static_cast<std::ptrdiff_t>(from), in.begin() + static_cast<std::ptrdiff_t>(at));
        if (!length) return;
        out.push_back(static_cast<std::uint8_t>(back));
        out.push_back(static_cast<std::uint8_t>(back >> 8));
        if (code >= 15) extra(code);
    };
    while (at + 4 <= size) {
        const std::uint32_t w = word(at);
        std::uint32_t &slot = table[w * 2654435761u >> 16];
        const std::size_t old = slot;
        slot = static_cast<std::uint32_t>(at + 1);
        if (!old || at - (old - 1) > 0xFFFF || word(old - 1) != w) {
            at += 1 + std::min<std::size_t>((at - from) / 64, 32);  // faster through what does not repeat
            if (at > size) at = size;
            continue;
        }
        const std::size_t back = at - (old - 1);
        std::size_t n = 4;
        while (at + n + 8 <= size && std::memcmp(in.data() + at + n, in.data() + at + n - back, 8) == 0) n += 8;
        while (at + n < size && in[at + n] == in[at + n - back]) ++n;
        put(n, back);
        at += n;
        from = at;
    }
    at = size;
    put(0, 0);
    return out;
}

bool unpack(const std::uint8_t *in, std::size_t size, Bytes &out, std::size_t expect) {
    out.clear();
    if (expect > kMostState) return false;
    out.reserve(expect);
    const std::uint8_t *const end = in + size;
    const auto more = [&](std::size_t &n) {
        for (;;) {
            if (in == end || n > expect) return false;
            const std::uint8_t b = *in++;
            n += b;
            if (b != 255) return true;
        }
    };
    while (in < end) {
        const std::uint8_t token = *in++;
        std::size_t plain = token >> 4, n = token & 15;
        if (plain == 15 && !more(plain)) return false;
        if (static_cast<std::size_t>(end - in) < plain || plain > expect - out.size()) return false;
        out.insert(out.end(), in, in + plain);
        in += plain;
        if (in == end) break;
        if (end - in < 2) return false;
        const std::size_t back = static_cast<std::size_t>(in[0] | in[1] << 8);
        in += 2;
        if (n == 15 && !more(n)) return false;
        n += 4;
        if (!back || back > out.size() || n > expect - out.size()) return false;
        const std::size_t at = out.size();
        out.resize(at + n);
        std::uint8_t *to = out.data() + at;
        if (back >= n) std::memcpy(to, to - back, n);
        else if (back == 1) std::memset(to, to[-1], n);
        else
            for (std::size_t i = 0; i < n; ++i) to[i] = to[static_cast<std::ptrdiff_t>(i) - static_cast<std::ptrdiff_t>(back)];
    }
    return out.size() == expect;
}

// --- the window ---

Status status() {
    const std::lock_guard<std::mutex> hold(g.m);
    g.st.hosts.clear();
    for (const auto &h : g.found) g.st.hosts.push_back(h.first);
    return g.st;
}

void open_room(const std::string &name) {
    identity();  // (reads the program's file: before the lock)
    const std::lock_guard<std::mutex> hold(g.m);
    stop_playing();
    close_all();
    g.name = name;
    g.st.host = true;
    g.st.player = 0;
    g.st.why = Why::none;
    if (!open_sockets(true)) return changed();
    g.st.phase = Phase::room;
    g.st.names[0] = name;
    changed();
    std::fprintf(stderr, "[lan] the room is open on port %u, %d places\n", g.port, places());
}

void search(const std::string &name) {
    identity();
    const std::lock_guard<std::mutex> hold(g.m);
    stop_playing();
    close_all();
    g.name = name;
    g.st.host = false;
    if (!open_sockets(false)) return changed();
    g.searched = {};
    g.st.phase = Phase::searching;
    changed();
}

void set_in_menus(bool on, bool film, bool plays) {
    g_plays.store(plays, std::memory_order_relaxed);
    g_in_menus.store(on, std::memory_order_relaxed);
    g_film.store(film, std::memory_order_relaxed);
}
bool plays() { return g_plays.load(std::memory_order_relaxed); }
bool film() { return g_film.load(std::memory_order_relaxed); }
bool in_menus() { return g_in_menus.load(std::memory_order_relaxed); }

void join(const std::string &name, const std::string &address) {
    identity();
    const std::lock_guard<std::mutex> hold(g.m);
    stop_playing();
    close_all();
    g.name = name;
    g.st.host = false;
    g.st.why = Why::none;
    std::string ip = address;
    int port = env_int("PS2_LAN_PORT", 9160);
    if (const auto colon = ip.find(':'); colon != std::string::npos) port = std::atoi(ip.c_str() + colon + 1), ip.resize(colon);
    if (!open_sockets(false)) return changed();
    auto p = std::make_unique<Peer>();
    p->udp.sin_family = AF_INET;
    p->udp.sin_port = htons(static_cast<std::uint16_t>(port));
    p->udp_known = true;
    if (inet_pton(AF_INET, ip.c_str(), &p->udp.sin_addr) != 1) return end_with(Why::address);
    p->s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (!fits(p->s)) {
        if (p->s != INVALID_SOCKET) shut(p->s);
        return end_with(Why::network);
    }
    prepare(p->s);
    const int yes = 1;
    setsockopt(p->s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&yes), sizeof yes);
    p->connecting = true;
    if (connect(p->s, reinterpret_cast<const sockaddr *>(&p->udp), sizeof p->udp) != 0 && !would_block()) {
        shut(p->s);
        return end_with(Why::no_answer);
    }
    g.peers.push_back(std::move(p));
    g.st.phase = Phase::joining;
    changed();
}

void leave() {
    const std::lock_guard<std::mutex> hold(g.m);
    stop_playing();
    close_all();
    g.st.why = Why::none;
}

void start() {
    const std::lock_guard<std::mutex> hold(g.m);
    if (!g.st.host || !g.st.can_start || g.want != Want::none) return;
    g.want = Want::share;
    g.st.playing = true;
    changed();
}

std::string own_address() {
    {
        const std::lock_guard<std::mutex> hold(g.m);
        if (!g.running) {
#ifdef _WIN32
            WSADATA wsa;
            WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
        }
    }
    // the adapter that leads out of this machine: "connecting" a UDP socket sends nothing, it only picks the way (an address that is nobody's)
    const Socket s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    std::string out;
    if (s != INVALID_SOCKET) {
        sockaddr_in to{}, me{};
        to.sin_family = AF_INET;
        to.sin_port = htons(9);
        inet_pton(AF_INET, "203.0.113.1", &to.sin_addr);
#ifdef _WIN32
        int size = sizeof me;
#else
        socklen_t size = sizeof me;
#endif
        if (connect(s, reinterpret_cast<const sockaddr *>(&to), sizeof to) == 0 && getsockname(s, reinterpret_cast<sockaddr *>(&me), &size) == 0) out = text_of(me);
        shut(s);
    }
    if (out.empty() || out == "0.0.0.0") {
        out.clear();
        for (const std::uint32_t a : own_addresses()) {  // no way out: a cable between two machines
            const std::uint32_t h = ntohl(a);
            if (h >> 24 == 127) continue;
            sockaddr_in me{};
            me.sin_addr.s_addr = a;
            if (out.empty() || h >> 16 == 0xC0A8) out = text_of(me);
        }
    }
    return out;
}

// --- the emulation ---

void configure_from_environment(std::uint64_t frame) {
    static const std::string mode = os::env("PS2_LAN");
    if (mode.empty()) return;
    if (automatic()) {
        if (frame % 15) return;
        if (wanted() != Want::none) return;  // its own game comes back first
        const Status s = status();
        if (mode == "host") {
            if (s.phase == Phase::off) open_room("host");
            else if (s.can_start && !s.playing) start();
        } else if (s.phase == Phase::off) {
            if (mode.rfind("join:", 0) == 0) join("client", mode.substr(5));
            else search("client");
        } else if (s.phase == Phase::searching && !s.hosts.empty()) {
            join("client", s.hosts.front().address);
        }
        return;
    }
    static bool opened = false;
    static const std::uint64_t at = static_cast<std::uint64_t>(std::max(0, env_int("PS2_LAN_START", 1)));
    static bool started = false;
    if (!opened) {
        opened = true;
        if (mode == "host") open_room("host");
        else if (mode.rfind("join:", 0) == 0) join("client", mode.substr(5));
        else std::fprintf(stderr, "[lan] PS2_LAN is host or join:<address>, not %s\n", mode.c_str());
    }
    if (mode == "host" && !started && frame >= at) {
        // a run without a window is much faster than the other side's start: wait for it
        while (!status().can_start && !halted()) std::this_thread::sleep_for(milliseconds(5));
        started = true;
        start();
        while (wanted() == Want::none && status().phase != Phase::off && !halted()) std::this_thread::sleep_for(milliseconds(5));  // (the network is still being measured: the game must start at the frame asked for)
    } else if (mode != "host" && !started) {
        while (wanted() == Want::none && !halted() && status().phase != Phase::off) std::this_thread::sleep_for(milliseconds(5));
        started = true;
    }
}

bool playing() {
    const std::lock_guard<std::mutex> hold(g.m);
    return g.active;
}
bool hosting() {
    const std::lock_guard<std::mutex> hold(g.m);
    return g.active && g.st.host;
}
int player() {
    const std::lock_guard<std::mutex> hold(g.m);
    return g.st.player;
}

void resync(const char *why) {
    const std::lock_guard<std::mutex> hold(g.m);
    if (!g.active || !g.st.host) return;
    std::fprintf(stderr, "[lan] the state goes out again: %s\n", why);
    g.want = Want::share;
}

bool exchange(std::uint64_t frame, const Pad &local, Pad (&out)[kPlayers]) {
    std::unique_lock<std::mutex> hold(g.m);
    if (!g.active) return false;
    if (frame != g.next) {  // the game jumped (a loaded state): the host sends it again, a client cannot go on
        std::fprintf(stderr, "[lan] frame %llu came where %llu was due\n", static_cast<unsigned long long>(frame), static_cast<unsigned long long>(g.next));
        if (!g.st.host) {
            end_with(Why::lost);
        } else {
            g.want = Want::share;
            g.active = false;
        }
        return false;
    }
    g.mine_to = frame + static_cast<std::uint64_t>(g.delay);
    Pad &pad = g.mine[g.mine_to % kRing];
    pad = local;
    pad.connected = 1;
    if (g.st.host) finish_sets();
    send_lockstep();
    const auto began = Clock::now();
    while (g.active && g.sets_to < frame) {
        g.cv.wait_for(hold, milliseconds(20));
        if (halted()) return false;
        if (g.st.waiting.empty() && Clock::now() - began > milliseconds(500)) {
            for (auto &p : g.peers)
                if (!g.st.host || (p->plays && p->have < frame)) g.st.waiting = p->name;
            changed();
        }
    }
    g.waited += std::chrono::duration<double, std::milli>(Clock::now() - began).count();
    if (!g.st.waiting.empty()) g.st.waiting.clear(), changed();
    if (!g.active) return false;
    const Set &s = g.sets[frame % kRing];
    std::copy(std::begin(s.pad), std::end(s.pad), std::begin(out));
    g.next = frame + 1;
    return true;
}

void check(std::uint64_t frame, std::uint32_t digest) {
    const std::lock_guard<std::mutex> hold(g.m);
    if (!g.active) return;
    g.seen[frame / 15 % 64] = {frame, digest};
    g.newest = {frame, digest};
    if (g.st.host)
        for (auto &p : g.peers)
            if (p->plays) compare_checks(*p);
    if (frame < g.told + 600) return;
    g.told = frame;
    if (g.st.host)
        std::fprintf(stderr, "[lan] frame %llu: the same game on both sides up to %llu (%d times sent again), %.1f ms there and back, commands %d frames ahead\n",
                     static_cast<unsigned long long>(frame), static_cast<unsigned long long>(g.same_to), g.resyncs, g.peers.empty() ? 0.0 : g.peers.front()->rtt, g.delay);
}

double take_waited_ms() {
    const std::lock_guard<std::mutex> hold(g.m);
    return std::exchange(g.waited, 0.0);
}

Want wanted() {
    const std::lock_guard<std::mutex> hold(g.m);
    if (g.want == Want::share)
        for (const auto &p : g.peers) {
            if (!p->welcome || p->plays) continue;
            if (!p->counting) p->count();
            if (!p->measured()) return Want::none;
        }
    return g.want;
}

std::string trips_of(const Peer &p) {  // oldest first, and how many were measured before them
    const std::size_t n = std::min<std::size_t>(p.timed, std::size(p.trips));
    std::string text;
    char one[24];
    for (std::size_t i = 0; i < n; ++i) std::snprintf(one, sizeof one, " %.0f", p.trips[(p.timed - n + i) % std::size(p.trips)]), text += one;
    return text + " of " + std::to_string(p.timed);
}

bool share(const Shared &s) {
    const auto began = Clock::now();
    const Bytes state = pack(s.state), card = pack(s.card);
    const double ms = std::chrono::duration<double, std::milli>(Clock::now() - began).count();
    const std::lock_guard<std::mutex> hold(g.m);
    if (g.want == Want::share) g.want = Want::none;
    double rtt = 0;
    int there = 0;
    std::string trips;
    for (auto &p : g.peers)
        if (p->welcome) rtt = std::max(rtt, p->usual_trip()), ++there, trips += trips_of(*p), p->counting = false;
    g.foreign = true;
    if (!there) {  // left meanwhile
        g.want = Want::share;
        stop_playing();
        return false;
    }
    g.delay = std::clamp(env_int("PS2_LAN_DELAY", 2 + static_cast<int>(std::ceil(rtt / 16.7))), 1, 12);
    ++g.game;
    begin_lockstep(s.frame);
    g.begun = true;
    Out o;
    o.b.reserve(state.size() + card.size() + 128);
    o.pod(g.game).pod(s.frame).pod(static_cast<std::uint8_t>(g.delay)).pod(s.rtc).pod(s.pace).pod(s.portuguese).pod(s.pal);
    o.pod(static_cast<std::uint32_t>(s.state.size())).pod(static_cast<std::uint32_t>(state.size()));
    o.pod(static_cast<std::uint32_t>(s.card.size())).pod(static_cast<std::uint32_t>(card.size()));
    o.b.insert(o.b.end(), state.begin(), state.end());
    o.b.insert(o.b.end(), card.begin(), card.end());
    for (auto &p : g.peers) {
        if (!p->welcome) continue;
        p->plays = true;
        p->have = p->acked = g.sets_to;
        for (auto &c : p->checks) c.frame = 0;
        queue(*p, kState, o.b);
    }
    std::fprintf(stderr, "[lan] game %u: the state of frame %llu goes out, %.1f MB as %.1f MB (packed in %.0f ms), commands %d frames ahead (there and back:%s ms)\n", g.game,
                 static_cast<unsigned long long>(s.frame), static_cast<double>(s.state.size() + s.card.size()) / 1048576.0, static_cast<double>(o.b.size()) / 1048576.0, ms, g.delay, trips.c_str());
    update_start();
    return true;
}

bool take(Shared &s) {
    Bytes b;
    {
        const std::lock_guard<std::mutex> hold(g.m);
        if (g.want != Want::take) return false;
        b.swap(g.arrived);
        g.want = Want::none;
        g.foreign = true;
    }
    In in{b.data(), b.data() + b.size()};
    const auto game = in.pod<std::uint32_t>();
    s.frame = in.pod<std::uint64_t>();
    const int delay = in.pod<std::uint8_t>();
    s.rtc = in.pod<std::uint64_t>();
    s.pace = in.pod<std::uint8_t>();
    s.portuguese = in.pod<std::uint8_t>();
    s.pal = in.pod<std::uint8_t>();
    const std::size_t state = in.pod<std::uint32_t>(), state_packed = in.pod<std::uint32_t>(), card = in.pod<std::uint32_t>(), card_packed = in.pod<std::uint32_t>();
    const bool ok = in.ok && delay >= 1 && delay <= 12 && s.pace >= 1 && s.pace <= 8 && static_cast<std::size_t>(in.end - in.at) == state_packed + card_packed &&
                    unpack(in.at, state_packed, s.state, state) && unpack(in.at + state_packed, card_packed, s.card, card);
    const std::lock_guard<std::mutex> hold(g.m);
    g.game = game;
    g.delay = delay;
    g.next = s.frame + 1;
    if (!ok) std::fprintf(stderr, "[lan] the host's state arrived damaged\n");
    return ok;
}

void taken(bool ok) {
    g_in_menus.store(true, std::memory_order_relaxed);  // until the first frame says otherwise
    const std::lock_guard<std::mutex> hold(g.m);
    if (!ok) return end_with(Why::lost);
    if (g.want != Want::none || g.peers.empty()) return;  // the host left, or sent a newer one, meanwhile
    begin_lockstep(g.next - 1);
    queue(*g.peers.front(), kLoaded, Out{}.pod(g.game).b);
    std::fprintf(stderr, "[lan] game %u: in step from frame %llu, commands %d frames ahead\n", g.game, static_cast<unsigned long long>(g.first), g.delay);
}

void restored() {
    const std::lock_guard<std::mutex> hold(g.m);
    if (g.want == Want::restore) g.want = Want::none;
    g.foreign = false;
}

}  // namespace ps2::lan
