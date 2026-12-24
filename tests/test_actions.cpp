// `src/client/player/vk_actions.hpp` and `src/client/platform/vk_keys.hpp`: the names, the defaults, the
// conflict rule and the text a controls file is written in.
//
// The point of these is the round trip. A name that cannot be read back is a binding that
// cannot be saved, and a default that differs from the table below is a player who presses a
// key and does nothing. The file's own fallback is tested through `load_text`, which is the
// same parser `load_file` runs on the bytes it read.

#include "doctest.h"

#include "src/client/player/vk_actions.hpp"

#include <string>

namespace {

using vk1::Action;
using vk1::ActionMap;
using vk1::Binding;

bool same_binding(Binding a, Binding b) { return a == b; }

} // namespace

TEST_CASE("actions: every key name round trips, and an unknown name is refused") {
    for (int32_t i = 1; i < static_cast<int32_t>(vk1::Key::kKeyCount); ++i) {
        const vk1::Key key = vk1::key_at(i);
        const char* name = vk1::key_name(key);
        CHECK(std::string(name) != "Unknown");
        CHECK(vk1::key_from_name(name) == key);
    }
    CHECK(vk1::key_from_name("NoSuchKey") == vk1::Key::kUnknown);
    // A person's own spelling is accepted and prints V1's.
    CHECK(vk1::key_from_name("Ctrl") == vk1::Key::kLeftControl);
    CHECK(std::string(vk1::key_name(vk1::key_from_name("Control"))) == "LeftControl");
    CHECK(vk1::key_from_name("Shift") == vk1::Key::kLeftShift);
}

TEST_CASE("actions: a binding round trips through its own text") {
    const Binding keys[] = {Binding::of_key(vk1::Key::kW), Binding::of_key(vk1::Key::kSpace),
                            Binding::of_key(vk1::Key::kLeftShift),
                            Binding::of_key(vk1::Key::kF5), Binding::of_key(vk1::Key::k4),
                            Binding::of_mouse(vk1::MouseButton::kLeft),
                            Binding::of_mouse(vk1::MouseButton::kRight)};
    for (const Binding& binding : keys) {
        Binding back;
        CHECK(Binding::from_name(binding.name(), back));
        CHECK(back == binding);
    }
    CHECK(std::string(Binding::of_mouse(vk1::MouseButton::kRight).name()) == "Mouse:Right");
    // The middle button is a real binding too: the game's wand_menu action is button 3.
    Binding middle;
    CHECK(Binding::from_name("Mouse:Middle", middle));
    CHECK(middle == Binding::of_mouse(vk1::MouseButton::kMiddle));
    Binding unused;
    CHECK_FALSE(Binding::from_name("", unused));
    CHECK_FALSE(unused.valid());
}

TEST_CASE("actions: the fourteen defaults match the game's project.godot") {
    ActionMap map;
    CHECK(same_binding(map.binding(Action::kMoveForward), Binding::of_key(vk1::Key::kW)));
    CHECK(same_binding(map.binding(Action::kMoveBack), Binding::of_key(vk1::Key::kS)));
    CHECK(same_binding(map.binding(Action::kMoveLeft), Binding::of_key(vk1::Key::kA)));
    CHECK(same_binding(map.binding(Action::kMoveRight), Binding::of_key(vk1::Key::kD)));
    CHECK(same_binding(map.binding(Action::kJump), Binding::of_key(vk1::Key::kSpace)));
    // The game's pair (project.godot): Ctrl sprints, Shift sneaks.
    CHECK(same_binding(map.binding(Action::kSprint), Binding::of_key(vk1::Key::kLeftControl)));
    CHECK(same_binding(map.binding(Action::kSneak), Binding::of_key(vk1::Key::kLeftShift)));
    CHECK(same_binding(map.binding(Action::kMouseLeft), Binding::of_mouse(vk1::MouseButton::kLeft)));
    CHECK(same_binding(map.binding(Action::kMouseRight),
                       Binding::of_mouse(vk1::MouseButton::kRight)));
    CHECK(same_binding(map.binding(Action::kFlyToggle), Binding::of_key(vk1::Key::kF)));
    CHECK(same_binding(map.binding(Action::kToggleInventory), Binding::of_key(vk1::Key::kE)));
    CHECK(same_binding(map.binding(Action::kDropItem), Binding::of_key(vk1::Key::kQ)));
    CHECK(same_binding(map.binding(Action::kToggleChat), Binding::of_key(vk1::Key::kT)));
    CHECK(same_binding(map.binding(Action::kToggleThirdPerson), Binding::of_key(vk1::Key::kF5)));

    // Every action has a default, and its name round trips.
    for (int32_t i = 0; i < vk1::kActionCount; ++i) {
        const auto action = static_cast<Action>(i);
        CHECK(map.binding(action).valid());
        CHECK(vk1::action_from_name(vk1::action_name(action)) == action);
    }
    // V1's nine slots are in the map too, one key each, in the digits' own order. They are the
    // only actions here the game does not have.
    for (int32_t slot = 0; slot < 9; ++slot) {
        const Action action = vk1::hotbar_action(slot);
        CHECK(action != Action::kCount);
        CHECK(same_binding(map.binding(action), Binding::of_key(vk1::key_digit(slot))));
        CHECK(vk1::action_from_name(vk1::action_name(action)) == action);
    }
    CHECK(vk1::hotbar_action(9) == Action::kCount);
    CHECK(vk1::hotbar_action(-1) == Action::kCount);

    CHECK(vk1::action_from_name("no_such_action") == Action::kCount);
    // A row key names its action, and a key that is not a row names none.
    CHECK(vk1::action_from_row_key(vk1::bind_row_key(Action::kJump)) == Action::kJump);
    CHECK(vk1::action_from_row_key("render_distance") == Action::kCount);
}

TEST_CASE("actions: a key another action holds is refused and named") {
    ActionMap map;
    Action conflict = Action::kCount;
    CHECK_FALSE(map.bind(Action::kJump, Binding::of_key(vk1::Key::kW), &conflict));
    CHECK(conflict == Action::kMoveForward);
    // The refused action keeps what it had.
    CHECK(same_binding(map.binding(Action::kJump), Binding::of_key(vk1::Key::kSpace)));
    CHECK_FALSE(map.bind(Action::kJump, Binding::of_mouse(vk1::MouseButton::kLeft), &conflict));
    CHECK(conflict == Action::kMouseLeft);

    // A free binding is taken, and its own old binding stays free for something else.
    CHECK(map.bind(Action::kJump, Binding::of_key(vk1::Key::kEnter), &conflict));
    CHECK(conflict == Action::kCount);
    CHECK(same_binding(map.binding(Action::kJump), Binding::of_key(vk1::Key::kEnter)));
    CHECK(map.bind(Action::kMoveForward, Binding::of_key(vk1::Key::kSpace)));

    // An empty binding is refused, and the map does not change.
    CHECK_FALSE(map.bind(Action::kJump, Binding{}));
    CHECK(same_binding(map.binding(Action::kJump), Binding::of_key(vk1::Key::kEnter)));

    // Reset All puts every default back.
    map.reset_to_defaults();
    CHECK(same_binding(map.binding(Action::kMoveForward), Binding::of_key(vk1::Key::kW)));
    CHECK(same_binding(map.binding(Action::kJump), Binding::of_key(vk1::Key::kSpace)));
}

TEST_CASE("actions: the file's bad lines fall back to the default") {
    ActionMap map;
    const char* text = "# a comment\n"
                       "jump=Enter\n"
                       "no_such_action=W\n"
                       "sneak=NoSuchKey\n"
                       "garbage with no equals\n"
                       "look_sensitivity=3\n";
    const int32_t rejected = map.load_text(text);
    // The four that cannot apply are counted; the one that can is applied.
    CHECK(rejected == 4);
    CHECK(same_binding(map.binding(Action::kJump), Binding::of_key(vk1::Key::kEnter)));
    CHECK(same_binding(map.binding(Action::kSneak), Binding::of_key(vk1::Key::kLeftShift)));
    CHECK(same_binding(map.binding(Action::kMoveForward), Binding::of_key(vk1::Key::kW)));

    // A line that names a key another action holds is refused, and no action loses its own.
    ActionMap second;
    CHECK(second.load_text("jump=W\n") == 1);
    CHECK(same_binding(second.binding(Action::kJump), Binding::of_key(vk1::Key::kSpace)));
    CHECK(same_binding(second.binding(Action::kMoveForward), Binding::of_key(vk1::Key::kW)));

    // What the map writes is what it reads: a saved file restores the same fourteen.
    CHECK(second.load_text(second.to_text()) == 0);
    ActionMap third;
    CHECK(third.bind(Action::kSprint, Binding::of_key(vk1::Key::kF1), nullptr));
    CHECK(third.load_text(third.to_text()) == 0);
    CHECK(same_binding(third.binding(Action::kSprint), Binding::of_key(vk1::Key::kF1)));

    // An exchange applied as one set is legal: the two lines are checked against the state
    // they both land in, not against each other's old binding.
    ActionMap swapped;
    CHECK(swapped.load_text("sprint=LeftShift\nsneak=LeftControl\n") == 0);
    CHECK(same_binding(swapped.binding(Action::kSprint),
                       Binding::of_key(vk1::Key::kLeftShift)));
    CHECK(same_binding(swapped.binding(Action::kSneak),
                       Binding::of_key(vk1::Key::kLeftControl)));
    // And the file it writes reads back to the same exchange.
    CHECK(swapped.load_text(swapped.to_text()) == 0);
    CHECK(same_binding(swapped.binding(Action::kSneak),
                       Binding::of_key(vk1::Key::kLeftControl)));
}

TEST_CASE("actions: the state a source sets is what a reader sees") {
    ActionMap map;
    CHECK_FALSE(map.down(Action::kJump));
    map.set_down(Action::kJump, true);
    CHECK(map.down(Action::kJump));
    CHECK(map.pressed(Action::kJump));
    // Still held is not a second press.
    map.set_down(Action::kJump, true);
    CHECK(map.pressed(Action::kJump) == false);
    map.set_down(Action::kJump, false);
    CHECK_FALSE(map.down(Action::kJump));
    map.set_down(Action::kJump, true);
    CHECK(map.pressed(Action::kJump));
}
