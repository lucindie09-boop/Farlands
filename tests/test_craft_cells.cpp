// The crafting cells' click rules, which two screens share. Every case here is a
// case the two nodes used to implement twice, so the test is the contract both
// now satisfy: merging clamps the CELL, a right click takes half rounded up, and
// the one-unit moves report whether anything happened.
#include "ui/craft_cells.hpp"

#include "doctest.h"

using namespace farlands::ui::craft_cells;

namespace {

Stack cell(int32_t id, int32_t count) { return Stack{id, count}; }

constexpr int32_t kMax = 64;

} // namespace

TEST_CASE("a hand is empty when its count ran out, whatever the id says") {
    CHECK_FALSE(holding(Stack{}));
    CHECK_FALSE(holding(cell(7, 0)));
    CHECK_FALSE(holding(cell(0, 5)));
    CHECK(holding(cell(7, 1)));
    Stack held = cell(7, 3);
    clear(held);
    CHECK(held.id == 0);
    CHECK(held.count == 0);
}

TEST_CASE("an empty hand picks the whole cell up and leaves it empty") {
    Stack at = cell(5, 12);
    Stack held;
    left_click(at, held, kMax);
    CHECK(held.id == 5);
    CHECK(held.count == 12);
    CHECK(at.id == 0);
    CHECK(at.count == 0);
}

TEST_CASE("an empty cell takes the whole hand") {
    Stack at;
    Stack held = cell(5, 12);
    left_click(at, held, kMax);
    CHECK(at.id == 5);
    CHECK(at.count == 12);
    CHECK_FALSE(holding(held));
}

TEST_CASE("a same-block merge past the limit fills the cell and keeps the rest in hand") {
    Stack at = cell(5, 30);
    Stack held = cell(5, 40);
    left_click(at, held, kMax);
    CHECK(at.count == kMax);
    CHECK(held.id == 5);
    CHECK(held.count == 6);
}

TEST_CASE("a merge that fits empties the hand") {
    Stack at = cell(5, 30);
    Stack held = cell(5, 20);
    left_click(at, held, kMax);
    CHECK(at.count == 50);
    CHECK_FALSE(holding(held));
}

TEST_CASE("a merge landing exactly on the limit empties the hand") {
    Stack at = cell(5, 32);
    Stack held = cell(5, 32);
    left_click(at, held, kMax);
    CHECK(at.count == 64);
    CHECK_FALSE(holding(held));
}

TEST_CASE("a different block swaps the two stacks") {
    Stack at = cell(5, 3);
    Stack held = cell(9, 11);
    left_click(at, held, kMax);
    CHECK(at.id == 9);
    CHECK(at.count == 11);
    CHECK(held.id == 5);
    CHECK(held.count == 3);
}

TEST_CASE("a left click into an empty cell with an empty hand changes nothing") {
    Stack at;
    Stack held;
    left_click(at, held, kMax);
    CHECK(at.id == 0);
    CHECK_FALSE(holding(held));
}

TEST_CASE("a right click with an empty hand takes half rounded up") {
    Stack at = cell(5, 5);
    Stack held;
    right_click(at, held, kMax);
    CHECK(held.id == 5);
    CHECK(held.count == 3);
    CHECK(at.id == 5);
    CHECK(at.count == 2);

    Stack even = cell(5, 8);
    Stack even_held;
    right_click(even, even_held, kMax);
    CHECK(even_held.count == 4);
    CHECK(even.count == 4);

    // A single item has no half to leave behind.
    Stack one = cell(5, 1);
    Stack one_held;
    right_click(one, one_held, kMax);
    CHECK(one_held.count == 1);
    CHECK(one.id == 0);
    CHECK(one.count == 0);
}

TEST_CASE("a right click with a hand places one unit") {
    Stack at;
    Stack held = cell(5, 4);
    right_click(at, held, kMax);
    CHECK(at.id == 5);
    CHECK(at.count == 1);
    CHECK(held.count == 3);
}

TEST_CASE("placing one unit into an empty cell spends one from the hand") {
    Stack at;
    Stack held = cell(5, 2);
    CHECK(place_one(at, held, kMax));
    CHECK(at.id == 5);
    CHECK(at.count == 1);
    CHECK(held.count == 1);
}

TEST_CASE("placing the last unit empties the hand") {
    Stack at;
    Stack held = cell(5, 1);
    CHECK(place_one(at, held, kMax));
    CHECK(at.count == 1);
    CHECK_FALSE(holding(held));
}

TEST_CASE("placing one unit fails on another block, a full cell, or an empty hand") {
    Stack other = cell(9, 1);
    Stack held = cell(5, 4);
    CHECK_FALSE(place_one(other, held, kMax));
    CHECK(other.id == 9);
    CHECK(held.count == 4);

    Stack full = cell(5, kMax);
    Stack full_held = cell(5, 4);
    CHECK_FALSE(place_one(full, full_held, kMax));
    CHECK(full.count == kMax);
    CHECK(full_held.count == 4);

    Stack empty_cell;
    Stack empty_hand;
    CHECK_FALSE(place_one(empty_cell, empty_hand, kMax));
    CHECK(empty_cell.id == 0);
}

TEST_CASE("collecting sweeps the cell into the hand up to the stack limit") {
    Stack at = cell(5, 10);
    Stack held = cell(5, 60);
    CHECK(collect_from_cell(at, held, kMax));
    CHECK(held.count == kMax);
    CHECK(at.id == 5);
    CHECK(at.count == 6);
}

TEST_CASE("collecting a whole cell empties it") {
    Stack at = cell(5, 10);
    Stack held = cell(5, 50);
    CHECK(collect_from_cell(at, held, kMax));
    CHECK(held.count == 60);
    CHECK(at.id == 0);
    CHECK(at.count == 0);
}

TEST_CASE("collecting fails on a full hand, another block, or an empty cell") {
    Stack at = cell(5, 10);
    Stack full_hand = cell(5, kMax);
    CHECK_FALSE(collect_from_cell(at, full_hand, kMax));
    CHECK(at.count == 10);
    CHECK(full_hand.count == kMax);

    Stack other = cell(5, 10);
    Stack other_hand = cell(9, 1);
    CHECK_FALSE(collect_from_cell(other, other_hand, kMax));
    CHECK(other.count == 10);

    Stack empty_cell;
    Stack hand = cell(5, 1);
    CHECK_FALSE(collect_from_cell(empty_cell, hand, kMax));
    CHECK(hand.count == 1);
}
