// A held item's `use` action: which kinds write a block, and which V1 can carry out.

#include "doctest.h"

#include "core/item_use.hpp"

#include <cstring>

using VoxelEngine::BlockID;
using VoxelEngine::ItemUseAction;
using VoxelEngine::use_block;
using VoxelEngine::use_description;
using VoxelEngine::use_is_supported;
using VoxelEngine::use_places_block;

namespace {

ItemUseAction action_of(const char* kind, BlockID block) {
    ItemUseAction action;
    action.kind = kind;
    action.block = block;
    return action;
}

} // namespace

TEST_CASE("item use: a pour writes its own block, a fill writes none") {
    const ItemUseAction pour = action_of("pour", 7);
    CHECK(use_places_block(pour));
    CHECK(use_block(pour) == 7);
    CHECK(use_is_supported(pour));

    const ItemUseAction fill = action_of("fill", 0);
    CHECK_FALSE(use_places_block(fill));
    CHECK(use_block(fill) == VoxelEngine::BlockIDs::AIR);
    CHECK_FALSE(use_is_supported(fill));
}

TEST_CASE("item use: a pour with no resolved block writes nothing") {
    // A name that did not resolve is a data mistake: the action must not write air.
    const ItemUseAction unresolved = action_of("pour", 0);
    CHECK_FALSE(use_places_block(unresolved));
    CHECK(use_block(unresolved) == VoxelEngine::BlockIDs::AIR);
    CHECK(use_is_supported(unresolved));
}

TEST_CASE("item use: every kind has a description, and no use is none") {
    ItemUseAction none;
    CHECK(std::strcmp(use_description(none), "none") == 0);
    CHECK_FALSE(use_is_supported(none));

    for (const char* kind : {"pour", "fill", "wand", "dummy", "goblin", "swap"}) {
        const ItemUseAction action = action_of(kind, 0);
        CHECK(use_description(action) != nullptr);
        CHECK(std::strcmp(use_description(action), kind) == 0);
        // Only a pour is carried out here; the rest need layers V1 does not have.
        CHECK(use_is_supported(action) == (std::strcmp(kind, "pour") == 0));
    }
}
