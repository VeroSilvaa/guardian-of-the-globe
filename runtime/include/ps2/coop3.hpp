#pragma once
#include <cstdint>

// A third player in the game's cooperative mode (docs/COOP-3-jogadores.md). PS2_COOP3=1 switches it on; without it nothing here touches the game.
namespace ps2::coop3 {
bool on();
// the third controller as the game would get it this frame; axes: right x, right y, left x, left y
void set_pad(std::uint16_t buttons, const std::uint8_t (&axes)[4], bool connected);
// adds the functions its scripts call (0xC1000 on); before a saved state is loaded, whose scripts may be inside one already. Once only.
void start();
// What is remembered here outside the game's memory is forgotten and found again, so that two machines that load the same state do the same (lan.hpp)
void restart();
// every frame, before the game goes on: finds the game's scripts and changes them in memory
void frame();
// every frame of a LAN game instead of frame() when the third player is off: for in_level(), and who played the last level plays the next one
// without Start; in the main menu that is forgotten
void look_for_level(bool front_end);
// player 1 has a character: a level runs (not for the moment it takes to come back). The same on every machine of a LAN game.
bool in_level();
// this player (0 to 2) is in the level, or was in the last one and comes into the next by itself
bool plays(int player);
// the third controller's rumble, as iop::sio2::rumble gives the other two (large motor in the high byte)
std::uint16_t rumble();
// tests, PS2_ENEMY_WATCH=1, every frame, coop or not: enemies near the players that take none of them as a target go to states/gargalos/inimigos.txt
void watch(std::uint64_t frame);
// tests, PS2_DIARY=<file>: every 5 frames, all the level's objects and what the players have, to compare the two sides of a LAN game
void diary(std::uint64_t frame);
}
