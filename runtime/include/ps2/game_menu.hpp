#pragma once
// Entries of ours in the menus of Ben 10: Protector of Earth (SLUS_216.61): "More Settings" (Options and pause) and "LAN" (main menu), which
// open the runner's own panels; the language (main menu), changed on the spot; and the game's text in Portuguese. See runtime/src/game_menu.cpp.
#include <cstdint>

namespace ps2::game_menu {

// The pad state the game is about to get (emulation thread, once per frame): our entry takes the presses that are meant for it.
void filter_pad(std::uint16_t &buttons, std::uint8_t &left_y, bool replaying);
enum class Entry { none, settings, lan, language };
Entry take_open_request();  // the host asks: which of our entries was chosen? (once)
bool in_front_end();        // one of the menus outside the levels is on the screen; asked while the game waits
void set_portuguese(bool on);
// where the game is, for the list of slow places (host/perfmon.cpp); emulation thread
struct Place {
    char level[32] = {};  // the name the game gives it, "L2_MesaVerde"; empty in the menus and on the map
    int players = 0;      // in the level now, the third one of coop3.cpp included
};
Place place();
bool art_ready();          // the game has drawn a menu, so its fonts and menu pictures are in memory

}
