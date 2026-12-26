#include "lan_page.hpp"

#include "ps2/os.hpp"
#include "ps2/system.hpp"

#include <algorithm>
#include <cstdio>

using ps2::game_menu::Press;
using ps2::lan::Phase;
using ps2::lan::Status;
using ps2::lan::Why;

std::string LanPage::why(Why why, bool portuguese) {
    const auto say = [&](const char *english, const char *own) { return std::string(portuguese ? own : english); };
    switch (why) {
    case Why::none: return "";
    case Why::port: return say("The LAN port is in use here", "J\u00e1 h\u00e1 um jogo criado aqui");
    case Why::network: return say("No network", "Sem rede");
    case Why::address: return say("That is no IP", "Esse IP n\u00e3o existe");
    case Why::no_answer: return say("No answer from that IP", "Ningu\u00e9m respondeu nesse IP");
    case Why::version: return say("The games are different versions", "As vers\u00f5es do jogo s\u00e3o diferentes");
    case Why::disc: return say("The ISOs are different", "As ISOs s\u00e3o diferentes");
    case Why::options: return say("The options are different", "As op\u00e7\u00f5es s\u00e3o diferentes");
    case Why::full: return say("The room is full", "A sala est\u00e1 cheia");
    case Why::host_left: return say("The host left", "O host saiu");
    case Why::client_left: return say("The other player left", "O outro jogador saiu");
    case Why::lost: return say("Connection lost", "Conex\u00e3o perdida");
    }
    return "";
}

void LanPage::load() {
    own_ = ps2::lan::own_address();
    if (loaded_) return;
    loaded_ = true;
    if (std::FILE *f = ps2::os::open(ps2::quick_folder("lan.ini"), "rb")) {
        char line[160], value[100];
        while (std::fgets(line, sizeof line, f)) {
            if (std::sscanf(line, " nome = %99[^\r\n]", value) == 1) name_ = value;
        }
        std::fclose(f);
    }
    if (name_.empty()) name_ = ps2::os::env("COMPUTERNAME");
    if (name_.empty()) name_ = ps2::os::env("PS2_DEVICE_NAME");  // Android (GameActivity.java)
    if (name_.empty()) name_ = "Ben 10";
    if (name_.size() > 20) {
        std::size_t end = 20;
        while (end > 0 && (static_cast<unsigned char>(name_[end]) & 0xC0) == 0x80) --end;  // not in the middle of a letter
        name_.resize(end);
    }
    save();  // so that there is a file to write another name into
}

void LanPage::save() const {
    if (std::FILE *f = ps2::os::open(ps2::quick_folder("lan.ini"), "wb")) {
        std::fprintf(f, "# LAN: o nome que o outro jogador ve\nnome = %s\n", name_.c_str());
        std::fclose(f);
    }
}

void LanPage::open() {
    ps2::lan::leave();
    load();
    open_ = true;
    lit_ = 0;
    phase_ = Phase::off;
}

void LanPage::close() {
    open_ = false;
    shown_.clear();
    ps2::game_menu::set_page({});
}

std::vector<LanPage::Line> LanPage::entries(const Status &s) const {
    std::vector<Line> list;
    if (s.phase == Phase::off) {
        list = {{Entry::create, say("Create Game", "Criar Jogo")}, {Entry::join, say("Join Game", "Entrar no Jogo")}, {Entry::back, say("Back", "Voltar")}};
    } else if (s.phase == Phase::searching) {
        for (std::size_t i = 0; i < std::min<std::size_t>(s.hosts.size(), 3); ++i)
            list.push_back({Entry::host, s.hosts[i].name + " " + std::to_string(s.hosts[i].players) + "/" + std::to_string(s.hosts[i].places)});
        list.push_back({Entry::back, say("Back", "Voltar")});
    } else {
        if (s.can_start) list.push_back({Entry::start, say("Play", "Jogar")});
        list.push_back({Entry::leave, say("Leave", "Sair")});
    }
    return list;
}

std::vector<std::string> LanPage::said(const Status &s) const {
    std::vector<std::string> t;
    if (s.phase == Phase::off) {
        if (s.why != Why::none) t.push_back(why(s.why, portuguese_));
        else if (own_.empty()) t.push_back(say("No network", "Sem rede"));
    } else if (s.phase == Phase::searching) {
        t.push_back(s.hosts.empty() ? say("Looking for games...", "Procurando jogos...") : say("Choose the game", "Escolha o jogo"));
    } else if (s.phase == Phase::joining) {
        t.push_back(say("Connecting...", "Conectando..."));
    } else {
        if (!s.host) t.push_back(say("Waiting for the host", "Aguardando o host"));
        else if (s.can_start) t.push_back(say("Player connected", "Jogador conectado"));
        else t.push_back(s.why != Why::none ? why(s.why, portuguese_) : say("Waiting for player 2", "Aguardando o jogador 2"));
        for (int i = 0; i < ps2::lan::kPlayers; ++i)
            if (!s.names[i].empty()) t.push_back(std::to_string(i + 1) + ". " + s.names[i]);
    }
    return t;
}

void LanPage::choose(const Status &s) {
    const std::vector<Line> list = entries(s);
    switch (list[static_cast<std::size_t>(std::clamp(lit_, 0, static_cast<int>(list.size()) - 1))].entry) {
    case Entry::create: return ps2::lan::open_room(name_);
    case Entry::join: return ps2::lan::search(name_);
    case Entry::host: return ps2::lan::join(name_, s.hosts[static_cast<std::size_t>(lit_)].address);
    case Entry::start: return ps2::lan::start();
    case Entry::leave: case Entry::back: return back(s);
    }
}

void LanPage::back(const Status &s) {
    if (s.phase == Phase::off) close();
    else ps2::lan::leave();
}

void LanPage::update(const Status &now, bool portuguese) {
    if (!open_) return;
    portuguese_ = portuguese;
    if (now.playing) return close();
    Status s = now;
    for (Press p; open_ && (p = ps2::game_menu::take_page_press()) != Press::none; s = ps2::lan::status()) {
        if (p == Press::back) {
            back(s);
        } else if (p == Press::choose || p == Press::start) {
            choose(s);
        } else if (p == Press::up || p == Press::down) {
            const int n = static_cast<int>(entries(s).size());
            lit_ = (lit_ + (p == Press::down ? 1 : n - 1)) % n;
            lit_entry_ = entries(s)[static_cast<std::size_t>(lit_)].entry;
        }
        if (const Status after = ps2::lan::status(); after.phase != phase_) phase_ = after.phase, lit_ = 0, lit_entry_ = entries(after).front().entry;
    }
    if (!open_ || s.playing) return;
    if (s.phase != phase_) phase_ = s.phase, lit_ = 0, lit_entry_ = entries(s).front().entry;
    const std::vector<Line> list = entries(s);
    // the light stays on its entry when hosts come and go; the first host, and Start once the player is there, take it
    const auto same = std::find_if(list.begin(), list.end(), [&](const Line &l) { return l.entry == lit_entry_; });
    static std::size_t hosts = 0;
    if (lit_entry_ != Entry::host || same == list.end()) lit_ = same == list.end() ? 0 : static_cast<int>(same - list.begin());
    if ((hosts == 0 && !s.hosts.empty() && lit_entry_ == Entry::back) || (list.front().entry == Entry::start && list.size() == 2 && lit_entry_ == Entry::leave && !shown_start_)) lit_ = 0;
    hosts = s.hosts.size();
    shown_start_ = list.front().entry == Entry::start;
    lit_ = std::clamp(lit_, 0, static_cast<int>(list.size()) - 1);
    lit_entry_ = list[static_cast<std::size_t>(lit_)].entry;
    std::vector<ps2::game_menu::PageLine> lines;
    for (const std::string &t : said(s)) lines.push_back({t, false, false});
    for (std::size_t i = 0; i < list.size(); ++i) lines.push_back({list[i].text, true, static_cast<int>(i) == lit_});
    if (lines == shown_) return;
    shown_ = lines;
    ps2::game_menu::set_page(lines);
}
