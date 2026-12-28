// The campfire's rules, engine-free: the book's parse, and `cook_tick`'s six
// behaviours -- light only with fuel and something to cook, the flame draining,
// the arrow filling while lit, the result landing, the arrow resetting when the
// input or the output stops it, and a lit fire burning on after the slots empty.
//
// The fixtures are the built-in table's own blocks, resolved through
// `initialize_default_blocks()` -- the same first call the early tests make, so
// the BlockIDs constants keep their meaning. The registry appends on load and
// treats the JSON index as the id, so a test that loads the JSON table or
// `register_block`s its own names before the defaults run shifts every later
// id and breaks the tests that follow it.

#include "doctest.h"
#include "core/campfire.hpp"
#include "core/block_types.hpp"

#include <string>

using namespace VoxelEngine;

namespace {

CampfireBook fixture_book() {
    BlockRegistry::get_instance().initialize_default_blocks();
    CampfireBook book;
    std::string error;
    const std::string text = R"json({
        "fuels": { "wood": 10.0, "gravel": 5.0 },
        "recipes": [ { "input": "sand", "output": "dirt", "seconds": 4.0 } ]
    })json";
    REQUIRE(book.load_from_json(text, &error));
    return book;
}

int32_t block_id(const char* name) {
    return static_cast<int32_t>(
        BlockRegistry::get_instance().get_block_id_by_name(name));
}

CampfireState& fire_with(CampfireStore& store, int32_t input_id, int32_t fuel_id) {
    CampfireState& fire = store.at(1, 64, -2);
    fire.input.id = input_id;
    fire.input.count = 3;
    fire.fuel.id = fuel_id;
    fire.fuel.count = 2;
    return fire;
}

} // namespace

TEST_CASE("campfire book parses fuels and recipes") {
    const CampfireBook book = fixture_book();
    CHECK(book.fuel_seconds(block_id("wood")) == doctest::Approx(10.0f));
    CHECK(book.fuel_seconds(block_id("gravel")) == doctest::Approx(5.0f));
    CHECK(book.fuel_seconds(block_id("sand")) == 0.0f);
    const CampfireRecipe* recipe = book.recipe_for(block_id("sand"));
    REQUIRE(recipe != nullptr);
    CHECK(recipe->output == block_id("dirt"));
    CHECK(recipe->seconds == doctest::Approx(4.0f));
    CHECK(book.recipe_for(block_id("dirt")) == nullptr);
}

TEST_CASE("a fire lights only with fuel and something to cook") {
    const CampfireBook book = fixture_book();
    const int32_t sand = block_id("sand");
    const int32_t fuel = block_id("wood");

    CampfireStore store;
    // Fuel but no cookable input: no light, no fuel spent.
    CampfireState& dry = store.at(0, 0, 0);
    dry.fuel.id = fuel;
    dry.fuel.count = 1;
    cook_tick(dry, 0.1f, book);
    CHECK(dry.fuel.count == 1);
    CHECK_FALSE(dry.lit());

    // Cookable input but no fuel: the arrow holds, nothing burns.
    CampfireState& unfed = store.at(1, 0, 0);
    unfed.input.id = sand;
    unfed.input.count = 1;
    cook_tick(unfed, 0.1f, book);
    CHECK(unfed.cook_left == 0.0f);
    CHECK_FALSE(unfed.lit());

    // Both: one fuel is spent and the flame is lit for the piece's own length.
    CampfireState& lit = fire_with(store, sand, fuel);
    cook_tick(lit, 0.1f, book);
    CHECK(lit.fuel.count == 1);
    CHECK(lit.burn_total == doctest::Approx(10.0f));
    CHECK(lit.burn_left > 9.0f);
    CHECK(lit.lit());
}

TEST_CASE("the arrow fills while lit and the result lands when full") {
    const CampfireBook book = fixture_book();
    const int32_t sand = block_id("sand");
    const int32_t fuel = block_id("wood");
    const int32_t dirt = block_id("dirt");

    CampfireStore store;
    CampfireState& fire = fire_with(store, sand, fuel);
    // Burn through to lit, then run past one item's 4 seconds.
    cook_tick(fire, 0.1f, book);
    cook_tick(fire, 4.5f, book);
    CHECK(fire.input.count == 2);
    CHECK(fire.output.id == dirt);
    CHECK(fire.output.count == 1);
    CHECK(fire.cook_left < fire.cook_total);
}

TEST_CASE("the arrow resets when the input or the output stops it") {
    const CampfireBook book = fixture_book();
    const int32_t sand = block_id("sand");
    const int32_t fuel = block_id("wood");
    const int32_t dirt = block_id("dirt");

    CampfireStore store;
    CampfireState& fire = fire_with(store, sand, fuel);
    cook_tick(fire, 0.1f, book);
    cook_tick(fire, 2.0f, book);
    CHECK(fire.cook_left > 0.0f);

    // The input is lifted out: progress resets, the flame keeps burning.
    fire.input.id = 0;
    fire.input.count = 0;
    cook_tick(fire, 0.1f, book);
    CHECK(fire.cook_left == 0.0f);
    CHECK(fire.cook_total == 0.0f);
    CHECK(fire.lit());

    // The output fills with something else: still nothing cooks, still burning.
    fire.input.id = sand;
    fire.input.count = 1;
    fire.output.id = fuel;
    fire.output.count = 64;
    cook_tick(fire, 0.1f, book);
    CHECK(fire.cook_left == 0.0f);
    CHECK(fire.lit());

    // Room again: cooking resumes on the same lit fire.
    fire.output.id = dirt;
    fire.output.count = 0;
    cook_tick(fire, 0.1f, book);
    CHECK(fire.cook_left > 0.0f);
    CHECK(fire.lit());
}

TEST_CASE("wipe empties a fire but keeps its position") {
    const CampfireBook book = fixture_book();
    CampfireStore store;
    CampfireState& fire = fire_with(store, block_id("sand"), block_id("wood"));
    cook_tick(fire, 0.1f, book);
    cook_tick(fire, 2.0f, book);
    REQUIRE(fire.lit());
    REQUIRE(fire.cook_left > 0.0f);

    fire.wipe();
    CHECK(fire.x == 1);
    CHECK(fire.y == 64);
    CHECK(fire.z == -2);
    CHECK(fire.input.count == 0);
    CHECK(fire.fuel.count == 0);
    CHECK(fire.output.count == 0);
    CHECK(fire.burn_left == 0.0f);
    CHECK(fire.cook_left == 0.0f);
    CHECK_FALSE(fire.lit());
    // The entry is still there: that is what lets the sync pass downgrade a
    // lit block when the chunk reloads.
    CHECK(store.find(1, 64, -2) == &fire);
}

TEST_CASE("the store keys a fire by position and drops it on erase") {
    CampfireStore store;
    CampfireState& fire = store.at(-300, 64, 700);
    fire.input.count = 1;
    CHECK(store.find(-300, 64, 700) == &fire);
    CHECK(store.find(0, 0, 0) == nullptr);
    CHECK(store.size() == 1);
    store.erase(-300, 64, 700);
    CHECK(store.find(-300, 64, 700) == nullptr);
    CHECK(store.size() == 0);
}
