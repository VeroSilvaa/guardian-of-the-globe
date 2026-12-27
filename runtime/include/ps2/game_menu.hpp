#pragma once
// Entries of ours in the menus of Ben 10: Protector of Earth (SLUS_216.61): "More Settings" (Options and pause) and "LAN" (main menu), which
// open the runner's own panels; the language (main menu), changed on the spot; and the game's text in Portuguese. See runtime/src/game_menu.cpp.
#include <cstdint>
#include <string>
#include <vector>

namespace ps2::game_menu {

// The state of both controllers the game is about to get (emulation thread, once per frame): our entry takes the presses that are meant for it,
// from either one, as the game's own menus do.
void filter_pads(std::uint16_t *const (&buttons)[2], std::uint8_t *const (&left_y)[2], bool replaying);
enum class Entry { none, settings, lan, language, cancel };  // cancel: in a LAN game, whose main menu is New Game, Continue and Cancel
Entry take_open_request(int &port);  // the host asks: which of our entries was chosen, and with which controller (0, 1)? (once)
bool in_front_end();        // one of the menus outside the levels is on the screen; asked while the game waits
void set_portuguese(bool on);
bool speaks_portuguese();   // the lines are exchanged now
// The LAN game (lan.hpp): the host's language for all, 1 Portuguese, 0 English; -1: the player's own again. And what is remembered here outside the
// game's memory is forgotten, so that two machines that load the same state do the same.
void set_shared_language(int portuguese);
// The LAN page: these lines stand in the main menu in place of the game's own (none: the game's own). The player's presses then go to
// take_page_press, one after the other, and not to the game. Not during a LAN game, where the menu must be the same on all machines.
struct PageLine {
    std::string text;     // UTF-8; the letter after a \x0E is lit
    bool entry = false;   // else something said: smaller
    bool lit = false;
    bool operator==(const PageLine &) const = default;
};
void set_page(const std::vector<PageLine> &lines);
enum class Press { none, up, down, left, right, choose, back, start };
Press take_page_press();
void restart();
// where the game is, for the list of slow places (host/perfmon.cpp); emulation thread
struct Place {
    char level[32] = {};  // the name the game gives it, "L2_MesaVerde"; empty in the menus and on the map
    int players = 0;      // in the level now, the third one of coop3.cpp included
    float at[2][3] = {};  // where players 1 and 2 stand: x, y, z (0 when out)
    unsigned form[2] = {};  // the script each one's body runs: another one for Ben and for each alien
};
Place place();
bool art_ready();          // the game has drawn a menu, so its fonts and menu pictures are in memory

}
