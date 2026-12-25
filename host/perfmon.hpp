#pragma once
// PS2_PERF=1: what the processor, the graphics chip and the memory do while the game runs, once a second, to find what to make faster.
// One line per second in the log ("[perf] ...") and one row in desempenho/perf_<date>.csv next to the memory card.
// scripts/android/relatorio_desempenho.py reads that file. Linux and Android; elsewhere it does nothing.
#include <string>

namespace perfmon {

void start(const std::string &folder);
void stop();
bool on();
// the emulation thread, once per emulated frame, after its two waits: for the window thread (pictures not drawn yet) and for the clock
// or the sound (the time to spare)
// stretched_ms, silent_ms: of the sound played since the start, what was played slower than it was made and what was missing
void emulation_frame(double window_wait_ms, double pace_wait_ms, double sound_queued_ms, double stretched_ms, double silent_ms);
// what only the Java side can ask: graphics memory in KB, thermal state (0 none to 6 shutdown), battery temperature in 0.1 degrees; -1 unknown
void device(int graphics_kb, int thermal, int battery_decidegrees);
std::string overlay();  // the newest numbers in a few short lines
void set_portuguese(bool on);  // of overlay()

}
