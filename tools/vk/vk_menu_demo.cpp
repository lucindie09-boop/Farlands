// `--ui-demo`: a fixed script through the settings screen's own entry points -- the same
// `Menu::pointer`, `type_char`, `reset_row`, `jump_to_section` and footer presses the frame loop
// calls -- with the state printed after each step beside a hand-worked prediction.
//
// The prediction is the point. A run without a window has to check the screen, not only watch
// it: every step prints `got` and `expect`, and a mismatch makes the process exit 1. The
// expected numbers are worked out from the table, not recorded from the code --
// 4 + 15 + 16 + 10 + 6 + 15 = 66 game rows and 5 V1 rows, 8 headings, and 45 lines of two
// columns: 3 + 9 + 10 + 6 + 4 + 9 + 4.
//
// The script, in the brief's order: open, click a rail button, type a search, reset a row,
// Back, Done.

#include "tools/vk/vk_menu.hpp"

#include "tools/vk/vk_menu_internal.hpp"
#include "ui/ui_scale.hpp"

#include <cstdio>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

int failures = 0;
int checks = 0;

void check_text(const char* step, const char* what, const std::string& got,
                const std::string& want) {
    const bool ok = got == want;
    ++checks;
    std::printf("[v1] ui-demo: %-12s %-10s got=%-10s expect=%-10s %s\n", step, what,
                got.c_str(), want.c_str(), ok ? "PASS" : "FAIL");
    if (!ok) ++failures;
}

void check_int(const char* step, const char* what, int got, int want) {
    check_text(step, what, std::to_string(got), std::to_string(want));
}

// Drains the changes a step produced, so the next step starts clean and a change is not counted
// twice. The demo prints nothing about them: the applied table is `vk_menu_apply.cpp`'s.
void drain(Menu& menu) {
    std::vector<Menu::Change> changes;
    menu.take_changes(changes);
}

// The page's own state, printed the same way for every step.
void state(const char* step, const Menu& menu) {
    std::printf("[v1] ui-demo: %-12s page=%d/%d mode=%s categories=%d rows=%d visible=%d "
                "selected=%d active=%d search='%s' open=%d\n",
                step, menu.page_index() + 1, menu.page_count(),
                menu.is_pause() ? "pause" : "page", menu.section_count(), menu.row_count(),
                menu.visible_rows(), menu.selected(), menu.active_section(),
                menu.search_text().c_str(), menu.is_open() ? 1 : 0);
}

void click(Menu& menu, const farlands::ui::Rect& rect) {
    const float x = rect.x + rect.w * 0.5f;
    const float y = rect.y + rect.h * 0.5f;
    menu.pointer(x, y, true, true, false);
    menu.pointer(x, y, false, false, true);
}

} // namespace

int run_ui_demo(Menu& menu, VkExtent2D extent) {
    failures = 0;
    checks = 0;
    menu.open();
    menu.begin(extent, farlands::ui::ui_scale::screen_scale(-1));
    std::printf("[v1] ui-demo: %ux%u, the merged Settings page\n", extent.width, extent.height);
    std::printf("[v1] ui-demo: prediction page=1/4 categories=7 rows=71 lines=45 active=0\n");
    state("open", menu);
    check_int("open", "page", menu.page_index() + 1, 1);
    check_int("open", "pages", menu.page_count(), 4);
    check_int("open", "categories", menu.section_count(), 7);
    check_int("open", "rows", menu.row_count(), 71);
    check_int("open", "lines", menu.line_count(), 45);
    check_int("open", "active", menu.active_section(), 0);

    // Keyboard: the first row is GUI Scale, a choice of four opened at 2x (index 1). Right
    // moves it one option; Left puts it back.
    check_text("keys", "scale", menu.display_row(0), "2 / 4");
    menu.adjust(1);
    drain(menu);
    check_text("keys", "right", menu.display_row(0), "3 / 4");
    menu.adjust(-1);
    drain(menu);
    check_text("keys", "left", menu.display_row(0), "2 / 4");
    menu.move_selection(1);
    check_int("keys", "down", menu.selected(), 1);
    menu.move_selection(-1);
    check_int("keys", "up", menu.selected(), 0);

    // The scrollbar, before anything moves the selection: a press on the track pages by the
    // body's height, a press on the grabber drags it, and a press above the grabber pages back
    // up. The two things the game's VScrollBar does.
    const farlands::ui::Rect track = menu.scrollbar_rect();
    const float body_h = menu.body_height_px();
    const float limit = menu.scroll_limit_px();
    menu.pointer(track.x + track.w * 0.5f, track.y + track.h - 2.0f, true, true, false);
    check_int("scrollbar", "page", static_cast<int>(std::lround(menu.scroll_px())),
              static_cast<int>(std::lround(body_h)));
    menu.pointer(track.x + track.w * 0.5f, track.y + track.h - 2.0f, false, false, true);
    const farlands::ui::Rect grab = menu.scroll_grabber_rect();
    menu.pointer(grab.x + grab.w * 0.5f, grab.y + grab.h * 0.5f, true, true, false);
    menu.pointer(track.x + track.w * 0.5f, track.y + track.h * 0.5f, true, false, false);
    check_int("scrollbar", "drag", static_cast<int>(std::lround(menu.scroll_px())),
              static_cast<int>(std::lround(limit * 0.5f)));
    menu.pointer(track.x + track.w * 0.5f, track.y + track.h * 0.5f, false, false, true);
    menu.pointer(track.x + track.w * 0.5f, track.y + 2.0f, true, true, false);
    menu.pointer(track.x + track.w * 0.5f, track.y + 2.0f, false, false, true);
    // A page back up from half the list: one body's height, not the head of the page.
    check_int("scrollbar", "up", static_cast<int>(std::lround(menu.scroll_px())),
              static_cast<int>(std::lround(limit * 0.5f - body_h)));

    // A drag a step at a time to the bottom of the track: the page follows every step and the
    // list reaches its end. A view held back by the selection stops part way, which is a drag
    // that goes no further however far the pointer moves.
    const farlands::ui::Rect grab2 = menu.scroll_grabber_rect();
    // From where the press lands, the grabber's middle, so every step moves the list one way.
    const float grab_x = grab2.x + grab2.w * 0.5f;
    const float grab_y = grab2.y + grab2.h * 0.5f;
    menu.pointer(grab_x, grab_y, true, true, false);
    float last_view = menu.view_scroll_px();
    int32_t backwards = 0;
    for (int32_t step = 1; step <= 20; ++step) {
        const float y = grab_y + (track.bottom() - grab_y) * static_cast<float>(step) / 20.0f;
        menu.pointer(grab_x, y, true, false, false);
        if (menu.view_scroll_px() < last_view - 0.5f) ++backwards;
        last_view = menu.view_scroll_px();
    }
    check_int("scrollbar", "drag-view", static_cast<int>(std::lround(menu.view_scroll_px())),
              static_cast<int>(std::lround(limit)));
    check_int("scrollbar", "drag-back", backwards, 0);
    menu.pointer(grab_x, track.bottom(), false, false, true);

    // A rail press: Sky is category 3 (General, Block Outline, Crosshair, Sky, Render,
    // Advanced Rendering, Vulkan), whose first row is 4 + 15 + 16 = 35. Lighting's rows are
    // Sky's now; Advanced Rendering is its own category and comes after Render.
    click(menu, menu.rail_rect(3));
    state("rail", menu);
    check_int("rail", "active", menu.active_section(), 3);
    check_int("rail", "selected", menu.selected(), 35);
    check_text("rail", "title", menu.section_title(menu.active_section()), "Sky");

    // Typing into the search field: the game's field takes the keyboard on a press, so a press
    // on it comes first. "fog" is on one label only, the Render page's Fog Mode, so one row is
    // shown and the headings of the other categories go with their rows.
    click(menu, menu.search_rect());
    menu.type_char('f');
    menu.type_char('o');
    menu.type_char('g');
    state("search", menu);
    check_text("search", "text", menu.search_text(), "fog");
    check_int("search", "visible", menu.visible_rows(), 1);
    check_text("search", "hit", menu.row_key(menu.index_of("fog_mode")), "fog_mode");
    check_int("search", "nothing", menu.visible_rows() == 0 ? 1 : 0, 0);

    // Backspace back to the page as it was.
    menu.search_backspace();
    menu.search_backspace();
    menu.search_backspace();
    check_text("clear", "text", menu.search_text(), "");
    check_int("clear", "visible", menu.visible_rows(), 71);

    // A reset arrow: Block Outline's Outline Opacity is set to half and put back to its default
    // of 1.0. Its row is 4 + 3 = 7, and it is on screen once the rail has jumped to Block
    // Outline (category 1, heading line 3).
    click(menu, menu.rail_rect(1));
    const int32_t opacity = menu.index_of("outline_opacity");
    check_int("reset", "row", opacity, 7);
    menu.set_number("outline_opacity", 0.5);
    drain(menu);
    check_text("reset", "set", menu.display_row(opacity), "0.50");
    click(menu, menu.reset_rect(opacity));
    state("reset", menu);
    check_text("reset", "default", menu.display_row(opacity), "1.00");

    // Back: the game's own button, to the pause column. The page is kept, the mode is not.
    click(menu, menu.footer_rect(Menu::Footer::kBack));
    state("back", menu);
    check_int("back", "pause", menu.is_pause() ? 1 : 0, 1);
    check_int("back", "rows", menu.row_count(), 6);

    // Back to the page from the pause column, through the pause action the game's own Settings
    // entry runs (row 1 of the pause column).
    menu.move_selection(1);
    menu.activate();
    state("settings", menu);
    check_int("settings", "page", menu.page_index() + 1, 1);
    check_int("settings", "from pause", menu.settings_from_pause() ? 1 : 0, 1);

    // Done closes the screen onto the world; the footer press is the same one the pointer makes.
    click(menu, menu.footer_rect(Menu::Footer::kDone));
    state("done", menu);
    check_int("done", "open", menu.is_open() ? 1 : 0, 0);
    check_text("done", "reported", menu.take_footer() == Menu::Footer::kDone ? "done" : "other",
               "done");

    std::printf("[v1] ui-demo: %d checks, %d failed\n", checks, failures);
    std::fflush(stdout);
    return failures == 0 ? 0 : 1;
}

} // namespace detail
} // namespace vk1
