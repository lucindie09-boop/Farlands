#include "doctest.h"

// Before doctest's stringification of a string_view: MSVC's <string_view> needs <ostream>
// to have been seen (the same order test_settings_dim.cpp uses).
#include <ostream>
#include <string_view>

// The menu screen's engine-free state machine (`ui/menu_screen.hpp`): which screen is up,
// whether a page remembers it came from the pause column, the pause entries and the
// actions they name, the footer's focus walk, the frame-cap floor and the page-turn clamp.
// This is the decision half of V1's `Menu` (`src/client/ui/vk_menu*.cpp`), covered here without
// a Vulkan device.

#include "ui/menu_screen.hpp"
#include "ui/settings_schema.hpp"

#include <cstdint>

namespace {

using farlands::ui::menu_screen::clamp_page_turn;
using farlands::ui::menu_screen::cycle_footer;
using farlands::ui::menu_screen::Footer;
using farlands::ui::menu_screen::kMenuMinFps;
using farlands::ui::menu_screen::kPauseRowCount;
using farlands::ui::menu_screen::kPauseRows;
using farlands::ui::menu_screen::menu_frame_cap;
using farlands::ui::menu_screen::pause_action_of;
using farlands::ui::menu_screen::PauseAction;
using farlands::ui::menu_screen::PressEdge;
using farlands::ui::menu_screen::ScreenFlow;
using farlands::ui::menu_screen::ScreenMode;

} // namespace

TEST_CASE("menu screen: the pause column is the game's five entries, in order") {
    CHECK(kPauseRowCount == 5);
    CHECK(std::string_view(kPauseRows[0].key) == "pause_resume");
    CHECK(std::string_view(kPauseRows[1].key) == "pause_settings");
    CHECK(std::string_view(kPauseRows[2].key) == "pause_shaders");
    CHECK(std::string_view(kPauseRows[3].key) == "pause_controls");
    CHECK(std::string_view(kPauseRows[4].key) == "pause_tools");
    for (const farlands::ui::Row& row : kPauseRows) {
        CHECK(row.kind == farlands::ui::RowKind::kAction);
    }
}

TEST_CASE("menu screen: each pause key names its action, and nothing else does") {
    CHECK(pause_action_of("pause_resume") == PauseAction::kResume);
    CHECK(pause_action_of("pause_settings") == PauseAction::kSettings);
    CHECK(pause_action_of("pause_shaders") == PauseAction::kShaders);
    CHECK(pause_action_of("pause_controls") == PauseAction::kControls);
    CHECK(pause_action_of("pause_tools") == PauseAction::kTools);
    CHECK(pause_action_of("pause_quit") == PauseAction::kQuit);
    CHECK(pause_action_of("graphics_fps") == PauseAction::kNone);
    CHECK(pause_action_of("") == PauseAction::kNone);
    CHECK(pause_action_of("pause_") == PauseAction::kNone);
}

TEST_CASE("menu screen: open starts closed on settings, open_pause on the column") {
    ScreenFlow flow;
    CHECK_FALSE(flow.is_open());
    CHECK(flow.mode() == ScreenMode::kSettings);
    CHECK_FALSE(flow.pause_back());
    CHECK(flow.take_pause_action() == PauseAction::kNone);

    flow.open_pause();
    CHECK(flow.is_open());
    CHECK(flow.mode() == ScreenMode::kPause);
    CHECK_FALSE(flow.pause_back());

    flow.open();
    CHECK(flow.is_open());
    CHECK(flow.mode() == ScreenMode::kSettings);
    CHECK_FALSE(flow.pause_back());
}

TEST_CASE("menu screen: a page from pause remembers it; one from the top does not") {
    ScreenFlow flow;
    flow.open_pause();
    flow.enter_settings();
    CHECK(flow.is_open());
    CHECK(flow.mode() == ScreenMode::kSettings);
    CHECK(flow.pause_back());

    // Back goes to the column and clears the memory.
    flow.back_to_pause();
    CHECK(flow.mode() == ScreenMode::kPause);
    CHECK_FALSE(flow.pause_back());

    // A second entry remembers again; close forgets everything.
    flow.enter_settings();
    CHECK(flow.pause_back());
    flow.close();
    CHECK_FALSE(flow.is_open());
    CHECK(flow.mode() == ScreenMode::kSettings);
    CHECK_FALSE(flow.pause_back());
}

TEST_CASE("menu screen: a page opened from the settings screen does not pause-back") {
    ScreenFlow flow;
    flow.open();
    flow.enter_settings();
    CHECK(flow.is_open());
    CHECK(flow.mode() == ScreenMode::kSettings);
    CHECK_FALSE(flow.pause_back());

    // Entering settings while already in settings mode keeps whatever it had, but a
    // fresh top-level open never remembers pause.
    flow.back_to_pause();
    CHECK(flow.mode() == ScreenMode::kPause);
    flow.close();
    flow.open();
    flow.enter_settings();
    CHECK_FALSE(flow.pause_back());
}

TEST_CASE("menu screen: the pending pause action is reported then taken once") {
    ScreenFlow flow;
    flow.open_pause();
    CHECK(flow.take_pause_action() == PauseAction::kNone);

    flow.report_pause_action(PauseAction::kTools);
    CHECK(flow.take_pause_action() == PauseAction::kTools);
    // Taken once: the second read is empty, so a held Tools press cannot repeat.
    CHECK(flow.take_pause_action() == PauseAction::kNone);

    // The pending action survives the screen moves the press itself causes.
    flow.report_pause_action(PauseAction::kSettings);
    flow.enter_settings();
    CHECK(flow.take_pause_action() == PauseAction::kSettings);
}

TEST_CASE("menu screen: the footer focus walks none, Back, Done and back") {
    CHECK(cycle_footer(Footer::kNone, 1) == Footer::kBack);
    CHECK(cycle_footer(Footer::kBack, 1) == Footer::kDone);
    CHECK(cycle_footer(Footer::kDone, 1) == Footer::kNone);
    CHECK(cycle_footer(Footer::kNone, -1) == Footer::kDone);
    CHECK(cycle_footer(Footer::kDone, -1) == Footer::kBack);
    CHECK(cycle_footer(Footer::kBack, -1) == Footer::kNone);
    // A zero direction still steps forward, the same answer the menu's old formula gave.
    CHECK(cycle_footer(Footer::kNone, 0) == Footer::kBack);
}

TEST_CASE("menu screen: a press edge is true only on the frame the key went down") {
    PressEdge edge;
    CHECK_FALSE(edge.pressed(false));
    CHECK(edge.pressed(true));
    CHECK_FALSE(edge.pressed(true));   // held: no second press
    CHECK_FALSE(edge.pressed(false));
    CHECK(edge.pressed(true));         // released and pressed again: a new edge
    edge.release();
    CHECK(edge.pressed(true));         // a release the edge missed still counts once
}

TEST_CASE("menu screen: the frame cap floor only applies while a menu is open") {
    CHECK(menu_frame_cap(false, 30) == 30);
    CHECK(menu_frame_cap(true, 0) == 0);      // uncapped stays uncapped
    CHECK(menu_frame_cap(true, 30) == kMenuMinFps);
    CHECK(menu_frame_cap(true, 144) == 144);
    CHECK(menu_frame_cap(true, kMenuMinFps) == kMenuMinFps);
    CHECK(kMenuMinFps == 60);
}

TEST_CASE("menu screen: the page turn clamps at both ends and ignores direction 0") {
    CHECK(clamp_page_turn(0, 1, 3) == 1);
    CHECK(clamp_page_turn(1, 1, 3) == 2);
    CHECK(clamp_page_turn(2, 1, 3) == 2);   // last page: stays
    CHECK(clamp_page_turn(0, -1, 3) == 0);  // first page: stays
    CHECK(clamp_page_turn(2, -1, 3) == 1);
    CHECK(clamp_page_turn(1, 0, 3) == 1);
    CHECK(clamp_page_turn(0, 1, 0) == 0);   // no pages: stays
    CHECK(clamp_page_turn(5, 1, 3) == 2);   // an out-of-range page still lands inside
}
