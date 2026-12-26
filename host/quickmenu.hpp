#pragma once

// The quick menu (F1, Select then Start / Guide on a controller, MENU on the touch screen, or "More Settings" in the game's Options): a
// panel over the game's picture, while the game waits. It looks and works like the game's own Options screen: its fonts, its frame and its
// pictures, which host/gameart.cpp reads from the running game (none of them are in this repository). Before the game has loaded them a
// built-in 5 x 8 pixel font, our own, stands in. This file only knows the entries, the highlight and the drawing; host/window.cpp opens
// the menu, holds the game, feeds it the buttons and does what an entry asks for. The game itself, its saved pictures and its save states
// never see it.

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace quickmenu {

enum class Command {
    none, resume, save, load, language, fill, look, scale, pictures, sharp_2d, touch, meter,
    buttons,          // opens the page with the controller's buttons (the menu switches page by itself)
    update, quit,
    button_edit,      // that page: the highlighted line waits for a button (capturing() is true from now on)
    button_defaults,  // that page: put back the default buttons (asked once, like Quit)
    lan_leave,  // listed only during a LAN game (host/lan_page.hpp has the rest)
    fullscreen, keys  // not listed: the program's own keys on a PC
};

// What the entries show; the window fills it in before each drawing.
struct Values {
    bool portuguese = false;
    bool fill = false;      // the picture fills the window (and so does the menu)
    bool cover = false;     // the menus' background hides the game's own menu behind the panel
    int look = 0;
    int scale = 1;          // the inner resolution
    int pictures = 60;      // pictures drawn a second: 60, 30, 0 as many as the chip can
    int sharp = 1;          // the 2D art filter (0 soft, 1 sharp, 2 sharpest) of the next start
    bool touch = true, meter = true;
    struct Row {
        std::string label, value;
    };
    std::vector<Row> buttons;  // the page of the controller's buttons
    std::string note;          // a message at the bottom, in place of the hint
};

// The panel: straight (not premultiplied) RGBA, one std::uint32_t per pixel with red in the low byte, placed at x, y in window pixels.
struct Picture {
    std::vector<std::uint32_t> rgba;
    int width = 0, height = 0, x = 0, y = 0;
};

class Menu {
public:
    explicit Menu(bool touch_device) : touch_device_(touch_device) {}
    bool is_open() const { return open_; }
    void open(bool lan_game = false);
    void close() { open_ = closing_ = false; }
    void start_closing();            // the panel folds up and leaves; it is still open until closed() says otherwise
    bool moving() const;             // the panel is on its way in or out: draw again, take no input
    bool closed() const;             // the way out is over: close() may be called
    void move(int delta);            // up (-1) and down (+1), round at the ends
    Command choose();                // Cross, a tap: what the highlighted entry does (Quit asks once: the first time it only arms itself)
    Command side() const;            // left and right: the entries that go through values, else none
    bool select_at(int x, int y);    // highlight the entry under the pointer (window pixels); false when none is
    bool hint_at(int x, int y) const;  // the pointer is on the hint line at the bottom (a tap there goes back)
    bool back();                     // from the buttons page to the main page; false when already there
    bool on_buttons_page() const { return page_ == Page::buttons; }
    bool capturing() const { return capturing_; }  // a line waits for the next controller button
    int button_row() const { return selected_; }
    void stop_capture() { capturing_ = false; }
    void draw(int window_width, int window_height, const Values &values, Picture &out);
    // A small panel with one line of text at the top of the window (for a few seconds after the menu is closed: "Saved", "Loaded")
    // the client of a LAN game, while the host is in the menus: the whole picture is covered
    static void draw_wait(int window_width, int window_height, bool fill, const std::string &title, const std::string &text, Picture &out);
    static void draw_note(int window_width, int window_height, const std::string &text, Picture &out);

private:
    using Clock = std::chrono::steady_clock;
    enum class Page { settings, buttons };
    std::vector<Command> entries() const;
    float elapsed() const;  // ms since the panel started to move
    int count() const;
    bool touch_device_;
    bool open_ = false, closing_ = false, capturing_ = false, lan_game_ = false;
    Page page_ = Page::settings;
    Clock::time_point moved_{};  // the start of the movement; none yet: the next drawing starts it
    bool armed_ = false;  // Quit or the default buttons was chosen once; anything else takes it back
    int selected_ = 0, main_selected_ = 0;
    // where the last drawing put the entries and the hint, for the pointer (window pixels)
    int entry_x_ = 0, entry_y_ = 0, entry_w_ = 0, hint_y_ = 0, bottom_ = 0;
    float entry_h_ = 0;
    // the parts of the panel, kept while neither the window nor the art changes: the background, the frame, the picture of the hero, and
    // all three together without the text
    Picture cover_, frame_, hero_, whole_;
    bool drawn_art_ = false, drawn_cover_ = false;
};

constexpr int kButtonRows = 6;

}  // namespace quickmenu
