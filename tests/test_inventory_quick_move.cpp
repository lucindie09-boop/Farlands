#include "doctest.h"

// The shift-click's plan, `ui/inventory_quick_move.hpp`: the game's
// `quick_transfer_slot`/`quick_transfer_to_zone` as writes a caller applies. The rules it
// pins are the ones a player feels -- same-block slots fill first in slot order, only ONE
// empty slot is used, and what does not fit stays behind.

#include "ui/inventory_layout.hpp"
#include "ui/inventory_quick_move.hpp"

#include <array>
#include <cstdint>

using farlands::ui::inventory_layout::kHotbarSize;
using farlands::ui::inventory_layout::kInventorySize;
using farlands::ui::inventory_layout::kTotalSlots;
using farlands::ui::quick_move::Plan;
using farlands::ui::quick_move::Range;
using farlands::ui::quick_move::Stack;

namespace {

using Slots = std::array<Stack, kTotalSlots>;

// The read the plan asks for: the slots as they stand, with the plan's own writes already
// visible to `stack_at` (the header's second pass must see the first fill).
struct Reader {
    const Slots& slots;
    Stack operator()(int32_t slot) const { return slots[static_cast<size_t>(slot)]; }
};

const farlands::ui::quick_move::Write* write_of(const Plan& plan, int32_t slot) {
    for (int32_t i = 0; i < plan.count; ++i) {
        if (plan.writes[i].slot == slot) return &plan.writes[i];
    }
    return nullptr;
}

} // namespace

TEST_CASE("quick move: the ranges are the screen's order") {
    CHECK(farlands::ui::quick_move::range_of(0) == Range::kHotbar);
    CHECK(farlands::ui::quick_move::range_of(kHotbarSize - 1) == Range::kHotbar);
    CHECK(farlands::ui::quick_move::range_of(kHotbarSize) == Range::kPack);
    CHECK(farlands::ui::quick_move::range_of(kTotalSlots - 1) == Range::kPack);
    CHECK(farlands::ui::quick_move::other(Range::kHotbar) == Range::kPack);
    CHECK(farlands::ui::quick_move::other(Range::kPack) == Range::kHotbar);
    CHECK(farlands::ui::quick_move::zone_begin(Range::kHotbar) == 0);
    CHECK(farlands::ui::quick_move::zone_begin(Range::kPack) == kHotbarSize);
    CHECK(farlands::ui::quick_move::zone_size(Range::kHotbar) == kHotbarSize);
    CHECK(farlands::ui::quick_move::zone_size(Range::kPack) == kInventorySize);
    CHECK(farlands::ui::quick_move::in_zone(8, Range::kHotbar));
    CHECK_FALSE(farlands::ui::quick_move::in_zone(9, Range::kHotbar));
    CHECK(farlands::ui::quick_move::in_zone(9, Range::kPack));
}

TEST_CASE("quick move: a hotbar stack lands in the pack's first slot") {
    Slots slots{};
    slots[3] = Stack{5, 64};
    const Reader read{slots};
    const Plan plan = farlands::ui::quick_move::transfer_stack(3, 64, read);
    CHECK(plan.moved == 64);
    CHECK_FALSE(plan.empty());
    const auto* first = write_of(plan, kHotbarSize);
    CHECK(first != nullptr);
    if (first == nullptr) return;
    CHECK(first->id == 5);
    CHECK(first->count == 64);
    const auto* source = write_of(plan, 3);
    CHECK(source != nullptr);
    if (source == nullptr) return;
    CHECK(source->id == 0);
    CHECK(source->count == 0);
}

TEST_CASE("quick move: same-block slots fill first, then one empty") {
    Slots slots{};
    slots[0] = Stack{5, 64};          // the hotbar source
    slots[kHotbarSize] = Stack{5, 32};  // a pack stack of the same block, half full
    // slot kHotbarSize + 1 stays empty; every later pack slot is a different block so the
    // empty-slot pass has exactly one candidate.
    for (int32_t i = kHotbarSize + 2; i < kTotalSlots; ++i) slots[static_cast<size_t>(i)] = Stack{9, 1};
    const Reader read{slots};
    const Plan plan = farlands::ui::quick_move::transfer_stack(0, 64, read);
    CHECK(plan.moved == 64);
    const auto* topped = write_of(plan, kHotbarSize);
    CHECK(topped != nullptr);
    if (topped == nullptr) return;
    CHECK(topped->count == 64);  // 32 + the 32 that fit
    const auto* empty = write_of(plan, kHotbarSize + 1);
    CHECK(empty != nullptr);
    if (empty == nullptr) return;
    CHECK(empty->id == 5);
    CHECK(empty->count == 32);  // the rest, in the ONE empty slot
    // A second empty slot is never used: the pack is otherwise empty here, and only the
    // first empty slot may take items -- one write into the pack plus the source's own.
    Slots two{};
    two[0] = Stack{7, 128};
    two[kHotbarSize + 5] = Stack{1, 1};
    const Reader read_two{two};
    const Plan plan_two = farlands::ui::quick_move::transfer_stack(0, 64, read_two);
    CHECK(plan_two.moved == 64);  // one stack into the first empty pack slot, 64 left behind
    CHECK(plan_two.count == 2);
    const auto* landed = write_of(plan_two, kHotbarSize);
    CHECK(landed != nullptr);
    if (landed == nullptr) return;
    CHECK(landed->id == 7);
    CHECK(landed->count == 64);
}

TEST_CASE("quick move: what does not fit stays in the source") {
    Slots slots{};
    slots[0] = Stack{5, 128};
    for (int32_t i = kHotbarSize; i < kTotalSlots; ++i) {
        slots[static_cast<size_t>(i)] = Stack{9, 64};  // full pack, wrong block
    }
    // Leave exactly one empty slot: the move can only place one stack there.
    slots[kHotbarSize] = Stack{};
    const Reader read{slots};
    const Plan plan = farlands::ui::quick_move::transfer_stack(0, 64, read);
    CHECK(plan.moved == 64);
    const auto* source = write_of(plan, 0);
    CHECK(source != nullptr);
    if (source == nullptr) return;
    CHECK(source->id == 5);
    CHECK(source->count == 64);
}

TEST_CASE("quick move: a pack stack goes to the hotbar the same way") {
    Slots slots{};
    slots[kHotbarSize + 11] = Stack{3, 10};
    slots[5] = Stack{3, 60};  // a hotbar stack of the same block with 4 free
    const Reader read{slots};
    const Plan plan = farlands::ui::quick_move::transfer_stack(kHotbarSize + 11, 64, read);
    CHECK(plan.moved == 10);
    const auto* topped = write_of(plan, 5);
    CHECK(topped != nullptr);
    if (topped == nullptr) return;
    CHECK(topped->count == 64);
    // The remaining 6 went to the first empty hotbar slot.
    const auto* empty = write_of(plan, 0);
    CHECK(empty != nullptr);
    if (empty == nullptr) return;
    CHECK(empty->id == 3);
    CHECK(empty->count == 6);
    const auto* source = write_of(plan, kHotbarSize + 11);
    CHECK(source != nullptr);
    if (source == nullptr) return;
    CHECK(source->count == 0);
}

TEST_CASE("quick move: a crafting cell's stack goes to the pack only") {
    Slots slots{};
    slots[kHotbarSize] = Stack{4, 20};
    const Reader read{slots};
    const Plan plan = farlands::ui::quick_move::transfer_to_pack(4, 20, 64, read);
    CHECK(plan.moved == 20);
    // The pack's first slot already holds the same block: it tops up, no source write.
    const auto* first = write_of(plan, kHotbarSize);
    CHECK(first != nullptr);
    if (first == nullptr) return;
    CHECK(first->count == 40);
    CHECK(plan.count == 1);
}

TEST_CASE("quick move: an empty slot and a full target move nothing") {
    Slots slots{};
    const Reader read{slots};
    CHECK(farlands::ui::quick_move::transfer_stack(0, 64, read).empty());
    CHECK(farlands::ui::quick_move::transfer_stack(0, 64, read).moved == 0);
    Slots full{};
    for (int32_t i = 0; i < kTotalSlots; ++i) full[static_cast<size_t>(i)] = Stack{2, 64};
    const Reader read_full{full};
    // Every slot is the same block and full: no room anywhere, nothing moves.
    const Plan plan = farlands::ui::quick_move::transfer_stack(0, 64, read_full);
    CHECK(plan.moved == 0);
}
