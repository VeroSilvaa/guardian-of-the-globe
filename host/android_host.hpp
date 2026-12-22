#pragma once
// Android only (host/android_main.cpp): what the Java activity and the window code tell each other.
#include <cstdint>

namespace android_host {

// adds what the on-screen controls hold down to the first controller; a stick that is already pushed is left alone
void read_touch_pad(std::uint16_t &pressed, std::uint8_t &lx, std::uint8_t &ly, std::uint8_t &rx, std::uint8_t &ry);
void finish_activity();  // before the process ends, or the system would take it for a crash
bool menu_is_open();     // host/window.cpp

}
