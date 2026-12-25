#pragma once
#include <cstdint>

namespace ps2 {
// Display-only options, independent of emulated GS state and save states.
// bit 0: edge antialiasing.
// bit 2: sharp enlargement (cubic plus light contrast-adaptive sharpening), the other two bits are not used with it.
// bit 1: soft enlargement (a smooth blend everywhere) instead of the sharp one (hard pixels, only their borders blend).
void set_video_options(std::uint32_t options);
std::uint32_t video_options();
void set_video_scale(std::uint32_t scale);
std::uint32_t video_scale();
// How many pictures a second are drawn (the game itself always runs at its own speed): 60 every one, 30 at most every second one, 0 every one the graphics chip has time for.
// With 30 and 0 a whole picture is left out when the game falls behind the clock (set_behind), so its speed and its sound hold. PS2_PICTURES=60|30|auto.
void set_picture_limit(int limit);
int picture_limit();
void set_behind(float ms, float two);  // how late the frame that just ended was, and the lesser of the last two (host, pace)
float behind_two();  // a game with a picture every two frames works in one and rests in the other: only what the second does not make up for is late
float behind();
std::uint64_t pictures_drawn();  // pictures begun and not left out (runtime/src/gs/gpu/gpu.cpp, leave_out)
void count_picture();
void set_fill_screen(bool on);  // the picture fills the window, whatever its shape, instead of keeping 4:3
bool fill_screen();
}
