#pragma once
// The LAN pages, opened by "LAN" in the game's main menu: create or join, the games found, the room. They are lines of that very menu
// (ps2/game_menu.hpp, set_page), so their letters, their light and what moves behind them are the game's own. The network is ps2/lan.hpp.
#include "ps2/game_menu.hpp"
#include "ps2/lan.hpp"

#include <string>
#include <vector>

class LanPage {
public:
    void open();
    bool is_open() const { return open_; }
    void update(const ps2::lan::Status &s, bool portuguese);  // each pass of the window thread
    static std::string why(ps2::lan::Why why, bool portuguese);

private:
    enum class Entry { create, join, host, start, leave, back };
    struct Line {
        Entry entry;
        std::string text;
    };
    void close();
    void load();
    void save() const;
    void choose(const ps2::lan::Status &s);
    void back(const ps2::lan::Status &s);
    std::vector<Line> entries(const ps2::lan::Status &s) const;
    std::vector<std::string> said(const ps2::lan::Status &s) const;
    const char *say(const char *english, const char *portuguese) const { return portuguese_ ? portuguese : english; }

    bool open_ = false, portuguese_ = false, loaded_ = false, shown_start_ = false;
    int lit_ = 0;
    Entry lit_entry_ = Entry::create;
    ps2::lan::Phase phase_ = ps2::lan::Phase::off;
    std::string name_, own_;  // lan.ini beside the memory card: nome; this machine's address (none: no network)
    std::vector<ps2::game_menu::PageLine> shown_;
};
