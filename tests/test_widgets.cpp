#include "doctest.h"

// The widget layer and the layout rule, without a window: the input is a plain struct,
// so every case below is a hand-worked sequence of frames.

#include "ui/widgets.hpp"

#include <string>

using farlands::ui::Button;
using farlands::ui::Input;
using farlands::ui::Rect;
using farlands::ui::ScrollList;
using farlands::ui::Size;
using farlands::ui::Slider;
using farlands::ui::TextField;
using farlands::ui::Toggle;
using farlands::ui::layout_column;
using farlands::ui::layout_row;

namespace {

Input at(float x, float y) {
    Input input;
    input.x = x;
    input.y = y;
    return input;
}

Input press_at(float x, float y) {
    Input input = at(x, y);
    input.down = true;
    input.pressed = true;
    return input;
}

Input release_at(float x, float y) {
    Input input = at(x, y);
    input.released = true;
    return input;
}

} // namespace

TEST_CASE("widgets: a button clicks on a press and release inside it") {
    Button button;
    button.rect = Rect{10.0f, 10.0f, 100.0f, 20.0f};

    CHECK_FALSE(button.update(at(5.0f, 5.0f)));         // nowhere near
    CHECK(button.update(press_at(20.0f, 15.0f)) == false);  // armed, not clicked yet
    CHECK(button.armed);
    CHECK(button.update(release_at(20.0f, 15.0f)));     // the click
    CHECK(button.clicks == 1);
    CHECK_FALSE(button.update(release_at(20.0f, 15.0f)));  // a release with nothing armed
    CHECK(button.clicks == 1);
}

TEST_CASE("widgets: a button dragged off cancels") {
    Button button;
    button.rect = Rect{0.0f, 0.0f, 50.0f, 50.0f};
    button.update(press_at(10.0f, 10.0f));
    CHECK(button.armed);
    CHECK_FALSE(button.update(release_at(80.0f, 10.0f)));  // released outside
    CHECK(button.clicks == 0);
    CHECK_FALSE(button.armed);
}

TEST_CASE("widgets: a toggle flips on a click and on Enter") {
    // A toggle stands on the button rule: a click is a press AND a release inside, so a
    // drag that starts on the switch and ends elsewhere does not flip it.
    Toggle toggle;
    toggle.rect = Rect{0.0f, 0.0f, 200.0f, 17.0f};
    CHECK_FALSE(toggle.update(press_at(5.0f, 5.0f)));
    CHECK_FALSE(toggle.on);
    CHECK(toggle.update(release_at(5.0f, 5.0f)));
    CHECK(toggle.on);
    CHECK_FALSE(toggle.update(release_at(5.0f, 5.0f)));  // a release is not a click
    CHECK(toggle.on);
    CHECK_FALSE(toggle.update(press_at(5.0f, 5.0f)));
    CHECK(toggle.update(release_at(5.0f, 5.0f)));
    CHECK_FALSE(toggle.on);

    Input enter;
    enter.activate = true;
    CHECK(toggle.activate_pressed(true, enter));
    CHECK(toggle.on);
    CHECK_FALSE(toggle.activate_pressed(false, enter));  // no focus, no flip
}

TEST_CASE("widgets: a slider drags, steps and clamps") {
    Slider slider;
    slider.rect = Rect{0.0f, 0.0f, 108.0f, 17.0f};  // 100 px of travel
    slider.min = 0.0;
    slider.max = 100.0;
    slider.step = 1.0;

    // A press at the left end is 0, a drag to the right end is 100.
    slider.value = 50.0;
    CHECK(slider.update(press_at(0.0f, 8.0f)));
    CHECK(slider.value == 0.0);
    Input drag = at(104.0f, 8.0f);
    drag.down = true;
    CHECK(slider.update(drag));
    CHECK(slider.value == 100.0);

    // A drag past the end stays at the end, and a release ends the drag.
    Input beyond = at(400.0f, 8.0f);
    beyond.down = true;
    CHECK_FALSE(slider.update(beyond));
    CHECK(slider.value == 100.0);
    CHECK_FALSE(slider.update(release_at(50.0f, 8.0f)));
    CHECK_FALSE(slider.dragging);

    // The wheel and the nudge keys move one step from where it is.
    Input wheel;
    wheel.wheel = -1.0f;
    CHECK(slider.update(wheel));
    CHECK(slider.value == 99.0);
    Input left;
    left.nudge_left = true;
    CHECK(slider.update(left));
    CHECK(slider.value == 98.0);

    // Only a pointer inside the track takes the wheel; the value never leaves the range.
    slider.set_value(1000.0);
    CHECK(slider.value == 100.0);
    slider.set_value(-5.0);
    CHECK(slider.value == 0.0);
}

TEST_CASE("widgets: a slider with a step snaps and a continuous one moves by a twentieth") {
    Slider stepped;
    stepped.min = 0.0;
    stepped.max = 10.0;
    stepped.step = 2.5;
    stepped.set_value(6.4);
    CHECK(stepped.value == 7.5);  // nearest multiple of 2.5 above 6.4
    stepped.set_value(6.0);
    CHECK(stepped.value == 5.0);

    Slider smooth;
    smooth.min = 0.0;
    smooth.max = 20.0;
    smooth.step = 0.0;
    smooth.set_value(0.0);
    CHECK(smooth.stepped(1) == 1.0);
    CHECK(smooth.stepped(-1) == 0.0);
}

TEST_CASE("widgets: a text field appends, backspaces and stops at its limit") {
    TextField field;
    field.max_length = 5;
    CHECK(field.insert('h'));
    CHECK(field.insert('e'));
    CHECK(field.insert(U'y'));  // a wide literal is the same character
    CHECK(field.text == "hey");
    CHECK(field.insert('!'));
    CHECK(field.insert('?'));
    CHECK(field.full());
    CHECK_FALSE(field.insert('x'));
    CHECK(field.text == "hey!?");
    CHECK(field.backspace());
    CHECK(field.text == "hey!");
    // Control characters and non-ASCII are refused rather than stored raw.
    CHECK_FALSE(field.insert('\n'));
    CHECK_FALSE(field.insert(0x263A));
    // A paste stops at the limit.
    TextField other;
    other.max_length = 3;
    CHECK(other.insert(std::string("abcdef")));
    CHECK(other.text == "abc");
    // A click inside focuses it, a click outside does not.
    field.rect = Rect{0.0f, 0.0f, 100.0f, 17.0f};
    field.update(press_at(10.0f, 10.0f));
    CHECK(field.focused);
    field.update(press_at(150.0f, 10.0f));
    CHECK_FALSE(field.focused);
}

TEST_CASE("widgets: a scroll list wheels by rows and keeps its selection visible") {
    ScrollList list;
    list.rect = Rect{0.0f, 100.0f, 200.0f, 68.0f};
    list.row_height = 17.0f;
    list.count = 20;
    CHECK(list.visible_rows() == 4);
    CHECK(list.first_visible() == 0);
    CHECK(list.last_visible() == 4);

    Input wheel;
    wheel.x = 5.0f;
    wheel.y = 110.0f;
    wheel.wheel = -2.0f;  // two rows down
    CHECK(list.update(wheel));
    CHECK(list.offset == 34.0f);
    CHECK(list.first_visible() == 2);
    CHECK(list.last_visible() == 6);
    CHECK(list.row_rect(2).y == 100.0f);

    // The wheel far past the end stops at the last full window.
    Input far_wheel;
    far_wheel.x = 5.0f;
    far_wheel.y = 110.0f;
    far_wheel.wheel = -50.0f;
    list.update(far_wheel);
    CHECK(list.offset == list.max_offset());
    CHECK(list.max_offset() == 20.0f * 17.0f - 68.0f);

    // Selecting row 19 scrolls the window to it.
    list.selected = 19;
    list.ensure_visible();
    CHECK(list.last_visible() == 20);
    CHECK(list.selected >= list.first_visible());

    // A click picks the row under it.
    Input click = press_at(10.0f, 110.0f);
    list.offset = 0.0f;
    CHECK(list.update(click));
    CHECK(list.selected == list.row_at(10.0f, 110.0f));
    CHECK(list.row_at(400.0f, 110.0f) == -1);
}

TEST_CASE("layout: a row of fixed and flexible sizes with gaps") {
    const Rect area{10.0f, 20.0f, 300.0f, 20.0f};
    const Size sizes[3] = {Size::fixed(50.0f), Size::flex(), Size::fixed(100.0f)};
    const std::vector<Rect> rects = layout_row(area, sizes, 3, 10.0f);
    CHECK(rects.size() == 3);
    CHECK(rects[0].x == 10.0f);
    CHECK(rects[0].w == 50.0f);
    // 300 - 50 - 100 - two 10 px gaps = 130 for the flexible entry.
    CHECK(rects[1].x == 70.0f);
    CHECK(rects[1].w == 130.0f);
    CHECK(rects[2].x == 210.0f);
    CHECK(rects[2].w == 100.0f);
    CHECK(rects[2].right() == 310.0f);
    for (const Rect& rect : rects) CHECK(rect.h == 20.0f);
}

TEST_CASE("layout: two flexible entries share the spare, and a column stacks") {
    const Rect area{0.0f, 0.0f, 100.0f, 100.0f};
    const Size sizes[2] = {Size::flex(), Size::flex()};
    const std::vector<Rect> row = layout_row(area, sizes, 2, 0.0f);
    CHECK(row[0].w == 50.0f);
    CHECK(row[1].x == 50.0f);

    const Size column_sizes[3] = {Size::fixed(10.0f), Size::flex(), Size::fixed(30.0f)};
    const std::vector<Rect> column = layout_column(area, column_sizes, 3, 5.0f);
    CHECK(column[0].y == 0.0f);
    CHECK(column[0].h == 10.0f);
    CHECK(column[1].y == 15.0f);
    // 100 - 10 - 30 - two 5 px gaps = 50.
    CHECK(column[1].h == 50.0f);
    CHECK(column[2].y == 70.0f);
    CHECK(column[2].h == 30.0f);

    // Types that do not fit shrink to nothing rather than inverting.
    const Rect tiny{0.0f, 0.0f, 10.0f, 10.0f};
    const Size too_big[2] = {Size::fixed(40.0f), Size::fixed(40.0f)};
    const std::vector<Rect> clipped = layout_row(tiny, too_big, 2, 4.0f);
    CHECK(clipped[0].w == 40.0f);
    CHECK(clipped[1].x == 44.0f);
    CHECK(layout_row(area, sizes, 0, 4.0f).empty());
}
