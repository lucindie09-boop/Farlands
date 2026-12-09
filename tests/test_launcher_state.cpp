#include "doctest.h"

#include "ui/launcher_state.hpp"

using namespace farlands::ui;
using launcher::Action;
using launcher::Item;
using launcher::State;
using launcher::World;

namespace {

// A frame of input at one point. `update` needs the extent set first, because the hit
// test reads the same layout the drawing does.
void aim(State& state, const Input& input, bool back = false) {
    state.set_extent(1152.0f, 648.0f);
    state.update(input, back);
}

// A full click (press, then release, both inside the same row) that reports the action
// the release frame returned, which is what the tests assert on.
Action click_action(State& state, float x, float y) {
    Input down;
    down.x = x;
    down.y = y;
    down.down = true;
    down.pressed = true;
    state.set_extent(1152.0f, 648.0f);
    const Action press = state.update(down, false);
    Input up;
    up.x = x;
    up.y = y;
    up.released = true;
    state.set_extent(1152.0f, 648.0f);
    const Action release = state.update(up, false);
    CHECK(press == Action::kNone);
    return release;
}

// The centre of a row, so a test does not repeat the layout's own numbers.
void centre(const State& state, int32_t row, float& x, float& y) {
    const launcher::Layout layout = state.layout();
    x = layout.rows[row].x + layout.rows[row].w * 0.5f;
    y = layout.rows[row].y + layout.rows[row].h * 0.5f;
}

} // namespace

TEST_CASE("launcher: a first run says PLAY, never a greyed-out Continue") {
    State state;
    CHECK_FALSE(state.world().exists);
    CHECK(state.primary_is_continue() == false);
    CHECK(std::string(state.primary_label()) == "PLAY");
    // The column is the five rows the geometry allows, in the doc's order.
    CHECK(state.row_count() == 5);
    CHECK(launcher::State::item_at(0) == Item::kPrimary);
    CHECK(launcher::State::item_at(1) == Item::kWorlds);
    CHECK(launcher::State::item_at(2) == Item::kMultiplayer);
    CHECK(launcher::State::item_at(3) == Item::kSettings);
    CHECK(launcher::State::item_at(4) == Item::kQuit);
    // Focus arrives on the primary action, not on a disabled row.
    CHECK(state.focus() == 0);
    CHECK(std::string(state.label(0)) == "PLAY");
}

TEST_CASE("launcher: a save makes the primary CONTINUE and the footer name the seed") {
    State state;
    World world;
    world.exists = true;
    world.seed = 12345;
    state.set_world(world);
    CHECK(state.primary_is_continue());
    CHECK(std::string(state.primary_label()) == "CONTINUE");
    CHECK(std::string(state.label(0)) == "CONTINUE");
    CHECK(state.footer() == "v0.1 \xc2\xb7 seed 12345");

    // Back to a first run: the label follows the world, not the other way round.
    State fresh;
    CHECK(fresh.footer() == "v0.1");
    CHECK(std::string(fresh.label(0)) == "PLAY");
}

TEST_CASE("launcher: a click starts the world from the primary row") {
    State state;
    state.set_extent(1152.0f, 648.0f);
    float x = 0.0f;
    float y = 0.0f;
    centre(state, 0, x, y);
    CHECK(click_action(state, x, y) == Action::kStart);
}

TEST_CASE("launcher: hovering moves focus; a press that leaves the row does not click") {
    State state;
    state.set_extent(1152.0f, 648.0f);
    float x = 0.0f;
    float y = 0.0f;
    centre(state, 3, x, y);
    Input hover;
    hover.x = x;
    hover.y = y;
    aim(state, hover);
    CHECK(state.focus() == 3);

    Input down;
    down.x = x;
    down.y = y;
    down.down = true;
    down.pressed = true;
    aim(state, down);
    // Release over the primary row: the drag off cancels the press.
    centre(state, 0, x, y);
    Input up;
    up.x = x;
    up.y = y;
    up.released = true;
    state.set_extent(1152.0f, 648.0f);
    CHECK(state.update(up, false) == Action::kNone);
    CHECK(state.screen() == launcher::Screen::kTitle);
}

TEST_CASE("launcher: Escape never quits and it backs out of the world list") {
    State state;
    Input none;
    state.set_extent(1152.0f, 648.0f);
    CHECK(state.update(none, true) == Action::kNone);
    CHECK(state.screen() == launcher::Screen::kTitle);

    World world;
    world.exists = true;
    world.seed = 12345;
    world.name = "MY WORLD";
    world.when = "2 h ago";
    state.set_world(world);
    // SINGLEPLAYER, by keyboard: focus down to the row, then Enter.
    Input next;
    next.focus_next = true;
    state.set_extent(1152.0f, 648.0f);
    state.update(next, false);
    CHECK(state.focus() == 1);
    Input enter;
    enter.activate = true;
    state.set_extent(1152.0f, 648.0f);
    CHECK(state.update(enter, false) == Action::kOpenWorlds);
    CHECK(state.screen() == launcher::Screen::kWorlds);
    // One save and BACK.
    CHECK(state.row_count() == 2);
    CHECK(state.world_label(0) == "MY WORLD");
    CHECK(state.world_label(1) == "BACK");
    CHECK(state.footer().find("seed 12345") == 0);

    state.set_extent(1152.0f, 648.0f);
    CHECK(state.update(none, true) == Action::kCloseWorlds);
    CHECK(state.screen() == launcher::Screen::kTitle);
    CHECK(state.focus() == 0);
}

TEST_CASE("launcher: a picked world starts the game; an empty list says so") {
    State state;
    World world;
    world.exists = true;
    world.name = "MY WORLD";
    state.set_world(world);
    float x = 0.0f;
    float y = 0.0f;
    centre(state, 1, x, y);
    CHECK(click_action(state, x, y) == Action::kOpenWorlds);
    CHECK(state.row_count() == 2);
    centre(state, 0, x, y);
    CHECK(click_action(state, x, y) == Action::kStart);

    // A first run: the list holds BACK only, and says there are no worlds.
    State empty;
    empty.set_extent(1152.0f, 648.0f);
    centre(empty, 1, x, y);
    click_action(empty, x, y);
    CHECK(empty.screen() == launcher::Screen::kWorlds);
    CHECK(empty.row_count() == 1);
    CHECK(empty.world_label(0) == "BACK");
    CHECK(empty.footer() == "NO WORLDS YET");
}

TEST_CASE("launcher: MULTIPLAYER answers in the footer instead of doing nothing") {
    State state;
    float x = 0.0f;
    float y = 0.0f;
    state.set_extent(1152.0f, 648.0f);
    centre(state, 2, x, y);
    CHECK(click_action(state, x, y) == Action::kNotice);
    CHECK(state.footer() == "MULTIPLAYER IS NOT IN THIS BUILD YET");
    // Moving the focus clears the status line again.
    centre(state, 3, x, y);
    Input hover;
    hover.x = x;
    hover.y = y;
    aim(state, hover);
    CHECK(state.footer() != "MULTIPLAYER IS NOT IN THIS BUILD YET");
}

TEST_CASE("launcher: QUIT asks first, and a press elsewhere drops the question") {
    State state;
    float x = 0.0f;
    float y = 0.0f;
    state.set_extent(1152.0f, 648.0f);
    centre(state, 4, x, y);
    CHECK(click_action(state, x, y) == Action::kNone);
    CHECK(state.quit_confirm());
    CHECK(std::string(state.label(4)) == "QUIT?");
    // A second click on the same row confirms.
    CHECK(click_action(state, x, y) == Action::kQuit);
    CHECK_FALSE(state.quit_confirm());

    // And once more, with the question dropped by a press on another row instead.
    CHECK(click_action(state, x, y) == Action::kNone);
    CHECK(state.quit_confirm());
    centre(state, 0, x, y);
    Input down;
    down.x = x;
    down.y = y;
    down.down = true;
    down.pressed = true;
    aim(state, down);
    CHECK_FALSE(state.quit_confirm());
}

TEST_CASE("launcher: SETTINGS is reported and the state comes back to the primary row") {
    State state;
    float x = 0.0f;
    float y = 0.0f;
    state.set_extent(1152.0f, 648.0f);
    centre(state, 3, x, y);
    CHECK(click_action(state, x, y) == Action::kOpenSettings);
    CHECK(state.screen() == launcher::Screen::kSettings);
    // While the settings screen is up its own keys are somebody else's: this file
    // answers Escape and nothing else.
    Input enter;
    enter.activate = true;
    state.set_extent(1152.0f, 648.0f);
    CHECK(state.update(enter, false) == Action::kNone);
    Input none;
    state.set_extent(1152.0f, 648.0f);
    CHECK(state.update(none, true) == Action::kCloseSettings);
    CHECK(state.screen() == launcher::Screen::kTitle);
    CHECK(state.focus() == 0);
}

TEST_CASE("launcher: the layout is the doc's column, and it fits a short window") {
    const launcher::Layout layout = launcher::compute_layout(1152.0f, 648.0f, 5);
    CHECK(layout.count == 5);
    CHECK(layout.rows[0].x == doctest::Approx(40.0f));
    CHECK(layout.rows[0].w == doctest::Approx(200.0f));
    CHECK(layout.rows[0].h == doctest::Approx(20.0f));
    // Rows are 20 tall, 5 apart, and go down the page in order.
    for (int32_t i = 1; i < layout.count; ++i) {
        CHECK(layout.rows[i].y == doctest::Approx(layout.rows[i - 1].y + 20.0f + 5.0f));
        CHECK(layout.rows[i].x == doctest::Approx(layout.rows[0].x));
        CHECK(layout.rows[i].w == doctest::Approx(layout.rows[0].w));
    }
    // The wordmark is above the list, on the same left edge.
    CHECK(layout.wordmark.y + layout.wordmark.h <= layout.rows[0].y);
    CHECK(layout.wordmark.x == doctest::Approx(layout.rows[0].x));
    // The footer is under the last row, on the bottom of the page.
    CHECK(layout.footer.y > layout.rows[4].y + 20.0f);
    CHECK(layout.footer.y + layout.footer.h < 648.0f);

    // A 720p screen: the margin shrinks and QUIT stays above the footer.
    const launcher::Layout small = launcher::compute_layout(1280.0f, 720.0f, 5);
    CHECK(small.rows[4].y + 20.0f < small.footer.y);
    // A window too short for the whole column pulls the list up rather than letting it
    // run into the footer.
    const launcher::Layout tiny = launcher::compute_layout(640.0f, 240.0f, 5);
    CHECK(tiny.rows[4].y + 20.0f <= tiny.footer.y + 0.01f);
    CHECK(tiny.rows[0].y >= 0.0f);
    // The world list has two rows and no fifth-row rectangle.
    const launcher::Layout worlds = launcher::compute_layout(1152.0f, 648.0f, 2);
    CHECK(worlds.count == 2);
    CHECK(worlds.rows[2].w == doctest::Approx(0.0f));
}
