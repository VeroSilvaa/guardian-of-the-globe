#pragma once
#ifdef _WIN32
#include <filesystem>

namespace ps2::host {
// Asks GitHub for a newer version of the fork (host/update_win.cpp). True: the player chose to update, the updater is running and the program must end.
bool offer_update(const std::filesystem::path &here);
}
#endif
