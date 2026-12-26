#pragma once
// Android only (host/android_main.cpp): what the Java activity and the window code tell each other.
#include <cstdint>
#include <string>

namespace android_host {

// adds what the on-screen controls hold down to the first controller; a stick that is already pushed is left alone
void read_touch_pad(std::uint16_t &pressed, std::uint8_t &lx, std::uint8_t &ly, std::uint8_t &rx, std::uint8_t &ry);
void finish_activity();  // before the process ends, or the system would take it for a crash
bool menu_is_open();     // host/window.cpp

// the choices of the quick menu that Java keeps (Options.java)
bool touch_controls();
bool meter();
void set_touch_controls(bool on);
void set_meter(bool on);
void menu_shown(bool on);  // the on-screen buttons step aside while the quick menu is up
void keep_wifi(bool on);    // during the LAN: no power saving, and broadcasts come in
void look_for_update(bool portuguese);  // a newer APK in the B10 folder (Updater.java); its answers come through take_note
bool take_note(std::string &text);

}
