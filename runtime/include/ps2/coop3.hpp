#pragma once
#include <cstdint>

// A third player in the game's cooperative mode (docs/COOP-3-jogadores.md). PS2_COOP3=1 switches it on; without it nothing here touches the game.
namespace ps2::coop3 {
bool on();
// the third controller as the game would get it this frame; axes: right x, right y, left x, left y
void set_pad(std::uint16_t buttons, const std::uint8_t (&axes)[4], bool connected);
// every frame, before the game goes on: finds the game's scripts and changes them in memory
void frame();
}
