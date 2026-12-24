#pragma once
// "More Settings" in the game's own Options screen (Ben 10: Protector of Earth, SLUS_216.61): an entry below Subtitles that opens the
// runner's quick menu, for devices without an F1 key. See runtime/src/game_menu.cpp.
#include <cstdint>

namespace ps2::game_menu {

// The pad state the game is about to get (emulation thread, once per frame): our entry takes the presses that are meant for it.
void filter_pad(std::uint16_t &buttons, std::uint8_t &left_y, bool replaying);
bool take_open_request();  // the host asks: was our entry chosen? (true once)
bool art_ready();          // the game has drawn a menu, so its fonts and menu pictures are in memory

}
