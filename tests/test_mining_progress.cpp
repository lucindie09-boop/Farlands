// The hold-to-break rule, and the table that proves it reproduces the game's numbers.
//
// The table is the point. The rule used to live in
// `src/godot_bindings/player_controller_interact.cpp` only, so nothing outside the
// adapter could show that V1 breaks a block in the same time the game does. Here every
// block in the game's own `data/block_definitions.json` is mined by every tool in
// `data/items.json` and by a synthetic tool of every class at every tier 0..4, and the
// tick loop must land within one tick of `hardness / speed` -- the closed form the
// adapter's `delta * speed / hardness` accumulates to.
//
// The data is read with the engine-free reader, and the block values are built into
// `BlockType` values here rather than registered: the shared test registry is loaded by
// other files and appending 177 entries to it would shift their ids.

#include "doctest.h"

#include "core/block_types.hpp"
#include "core/json_file.hpp"
#include "core/mining.hpp"
#include "core/mining_progress.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace VoxelEngine;
using VoxelEngine::schematic::JsonValue;

namespace {

constexpr float kTick = 1.0f / 60.0f;

float number_or(const JsonValue& entry, const char* key, float fallback) {
    const JsonValue* value = entry.member(key);
    if (value == nullptr || value->type() != JsonValue::Type::Number) return fallback;
    return static_cast<float>(value->as_number());
}

std::string text_or(const JsonValue& entry, const char* key, const char* fallback) {
    const JsonValue* value = entry.member(key);
    if (value == nullptr || value->type() != JsonValue::Type::String) return fallback;
    return value->as_string();
}

// Every block in the game's own file, with the five fields the break rule reads.
struct BlockRow {
    std::string name;
    float hardness = 1.0f;
    std::string preferred_tool;
    int32_t min_tier = 0;
    bool crushable = false;
};

std::vector<BlockRow> load_blocks(bool& ok) {
    std::vector<BlockRow> rows;
    JsonValue root;
    std::string error;
    ok = json_detail::read_json_document("data/block_definitions.json", root, &error);
    if (!ok || !root.is_array()) {
        ok = false;
        return rows;
    }
    for (const JsonValue& entry : root.items()) {
        BlockRow row;
        row.name = text_or(entry, "name", "");
        row.hardness = number_or(entry, "hardness", 1.0f);
        row.preferred_tool = text_or(entry, "preferred_tool", "");
        row.min_tier = static_cast<int32_t>(number_or(entry, "min_tier", 0.0f));
        const JsonValue* crush = entry.member("crush_result");
        row.crushable = crush != nullptr && crush->type() == JsonValue::Type::String &&
                        !crush->as_string().empty() && crush->as_string() != "air";
        rows.push_back(row);
    }
    return rows;
}

std::vector<ItemToolStats> load_tools(bool& ok) {
    std::vector<ItemToolStats> tools;
    JsonValue root;
    std::string error;
    ok = json_detail::read_json_document("data/items.json", root, &error);
    if (!ok) return tools;
    // `data/items.json` is an object with one "items" array in it.
    const JsonValue* list = root.is_array() ? &root : root.member("items");
    if (list == nullptr || !list->is_array()) return tools;
    for (const JsonValue& entry : list->items()) {
        const JsonValue* tool = entry.member("tool");
        if (tool == nullptr || !tool->is_object()) continue;
        const JsonValue* cls = tool->member("class");
        if (cls == nullptr || cls->type() != JsonValue::Type::String) continue;
        if (cls->as_string().empty()) continue;
        ItemToolStats stats;
        stats.tool_class = cls->as_string();
        const JsonValue* tier = tool->member("tier");
        stats.tier = tier != nullptr && tier->type() == JsonValue::Type::Number
                         ? static_cast<int32_t>(tier->as_number())
                         : 0;
        const JsonValue* speed = tool->member("speed");
        stats.speed = speed != nullptr && speed->type() == JsonValue::Type::Number
                          ? static_cast<float>(speed->as_number())
                          : 1.0f;
        tools.push_back(stats);
    }
    return tools;
}

BlockType to_block_type(const BlockRow& row) {
    BlockType block{};
    // Only what the rule reads: a crush_result that is not AIR is "crushable", and the
    // multiplier asks no more than that of it.
    block.crush_result = row.crushable ? BlockIDs::GRAVEL : BlockIDs::AIR;
    block.preferred_tool = row.preferred_tool;
    block.min_tier = row.min_tier;
    return block;
}

// How many ticks the rule takes to break the block, or -1 if it never does.
int32_t ticks_to_break(float hardness, float speed) {
    MiningState state;
    for (int32_t tick = 1; tick <= 20000; ++tick) {
        const MiningStep step = mine_tick(state, kTick, hardness, speed, true, true);
        if (step.broke) return tick;
    }
    return -1;
}

} // namespace

TEST_CASE("mining progress: progress accumulates at speed over hardness") {
    MiningState state;
    // Hardness 1.5 and bare hand: one second in is two thirds of the way through.
    for (int32_t i = 0; i < 60; ++i) {
        const MiningStep step = mine_tick(state, kTick, 1.5f, 1.0f, true, true);
        CHECK_FALSE(step.broke);
    }
    CHECK(state.progress == doctest::Approx(1.0f / 1.5f).epsilon(0.01));
    CHECK(state.stage == 6);  // floor(0.666 * 10) = 6

    // A matching tool is faster by exactly its stated multiplier.
    MiningState fast;
    for (int32_t i = 0; i < 30; ++i) {
        (void)mine_tick(fast, kTick, 1.5f, 3.0f, true, true);
    }
    // 30 ticks at 3x is as far as 90 ticks by hand: past the break, which is why the
    // state resets instead of reporting a progress over one.
    CHECK(fast.progress == doctest::Approx(0.0f));
}

TEST_CASE("mining progress: the ten stages are the game's mapping") {
    // The game maps progress [0,1) onto ten crack pictures, stage 9 nearly broken.
    CHECK(break_stage(0.0f) == 0);
    CHECK(break_stage(0.05f) == 0);
    CHECK(break_stage(0.1f) == 1);
    CHECK(break_stage(0.5f) == 5);
    CHECK(break_stage(0.96f) == 9);
    CHECK(break_stage(0.999f) == 9);
    CHECK(break_stage(1.0f) == 9);   // never 10: the break is the next event
    CHECK(break_stage(-1.0f) == 0);
    CHECK(kBreakStages == 10);

    // And the stage a tick reports is the one break_stage gives for its progress.
    MiningState state;
    for (int32_t i = 0; i < 240; ++i) {
        const MiningStep step = mine_tick(state, kTick, 1.0f, 1.0f, true, true);
        if (!step.broke) {
            CHECK(step.stage == break_stage(state.progress));
            CHECK(step.stage >= 0);
            CHECK(step.stage < kBreakStages);
        }
    }
}

TEST_CASE("mining progress: releasing the button or looking away drops the progress") {
    MiningState state;
    for (int32_t i = 0; i < 30; ++i) (void)mine_tick(state, kTick, 2.0f, 1.0f, true, true);
    CHECK(state.progress > 0.0f);
    CHECK(state.active);

    const MiningStep looked_away = mine_tick(state, kTick, 2.0f, 1.0f, false, true);
    CHECK_FALSE(looked_away.progressed);
    CHECK_FALSE(looked_away.broke);
    CHECK(state.progress == doctest::Approx(0.0f));
    CHECK_FALSE(state.active);
    CHECK(state.stage == 0);
}

TEST_CASE("mining progress: unbreakable blocks never crack") {
    MiningState state;
    for (int32_t i = 0; i < 600; ++i) {
        const MiningStep step = mine_tick(state, kTick, -1.0f, 9.0f, true, true);
        CHECK_FALSE(step.broke);
        CHECK(state.progress == doctest::Approx(0.0f));
        CHECK(state.stage == 0);
    }
    // Zero hardness is the same answer, and not a division by zero.
    const MiningStep zero = mine_tick(state, kTick, 0.0f, 1.0f, true, true);
    CHECK_FALSE(zero.broke);
    CHECK(state.progress == doctest::Approx(0.0f));
}

TEST_CASE("mining progress: no room for the drop pauses, it does not reset") {
    MiningState state;
    for (int32_t i = 0; i < 20; ++i) (void)mine_tick(state, kTick, 2.0f, 1.0f, true, true);
    const float before = state.progress;
    const int32_t stage_before = state.stage;
    CHECK(before > 0.0f);

    for (int32_t i = 0; i < 30; ++i) {
        const MiningStep step = mine_tick(state, kTick, 2.0f, 1.0f, true, false);
        CHECK_FALSE(step.progressed);
        CHECK_FALSE(step.broke);
        CHECK(step.stage == stage_before);
    }
    CHECK(state.progress == doctest::Approx(before));
}

TEST_CASE("mining progress: the break happens once and clears the state") {
    MiningState state;
    int32_t breaks = 0;
    int32_t ticks = 0;
    for (int32_t i = 0; i < 200; ++i) {
        const MiningStep step = mine_tick(state, kTick, 1.0f, 1.0f, true, true);
        ++ticks;
        if (step.broke) {
            ++breaks;
            CHECK(state.progress == doctest::Approx(0.0f));
            CHECK_FALSE(state.active);
            CHECK(step.stage == 0);
            break;
        }
    }
    CHECK(breaks == 1);
    // Hardness 1.0 at bare hand is one second, and sixty additions of 1/60 in float fall a
    // rounding error short of 1.0 -- so the break lands on the sixty-first tick. The
    // game's own loop has the same arithmetic and the same answer.
    CHECK(ticks == 61);
}

TEST_CASE("mining progress: every block and tool tier lands on hardness over speed") {
    bool blocks_ok = false;
    bool tools_ok = false;
    const std::vector<BlockRow> blocks = load_blocks(blocks_ok);
    const std::vector<ItemToolStats> file_tools = load_tools(tools_ok);
    if (!blocks_ok || !tools_ok) {
        // Running outside the repository root is not a failure of the rule.
        std::printf("[mining] table SKIPPED (data/ files not readable)\n");
        return;
    }
    std::printf("[mining] table: %zu blocks, %zu tools from the files\n", blocks.size(),
                file_tools.size());
    CHECK(blocks.size() > 100);

    // One tool of every class at every tier, so the table is a grid and not whatever the
    // item file happens to contain. The speed rises with the tier, as a real one does.
    std::vector<ItemToolStats> tools = file_tools;
    for (const char* cls : {"pickaxe", "axe", "shovel", "hammer", "sword"}) {
        for (int32_t tier = 0; tier <= 4; ++tier) {
            ItemToolStats stats;
            stats.tool_class = cls;
            stats.tier = tier;
            stats.speed = 1.0f + 0.75f * static_cast<float>(tier);
            tools.push_back(stats);
        }
    }
    tools.push_back(ItemToolStats{});  // bare hand

    int32_t checked = 0;
    int32_t failures = 0;
    for (const BlockRow& row : blocks) {
        const BlockType block = to_block_type(row);
        if (!(row.hardness > 0.0f)) continue;  // unbreakable: covered above
        for (const ItemToolStats& tool : tools) {
            const float speed = tool_mining_speed(tool, block);
            const int32_t ticks = ticks_to_break(row.hardness, speed);
            const float expected = break_seconds(row.hardness, speed);
            const float actual = static_cast<float>(ticks) * kTick;
            ++checked;
            // Within one tick of the closed form: the loop stops on the tick that
            // crosses 1.0, so it can only land late, never early.
            if (ticks < 0 || actual < expected - 1e-4f || actual > expected + kTick + 1e-3f) {
                if (failures < 5) {
                    std::printf("[mining] mismatch: %s vs %s t%d speed %.2f: %d ticks (%.3f s), "
                                "expected %.3f s\n",
                                row.name.c_str(), tool.tool_class.c_str(), tool.tier,
                                static_cast<double>(speed), ticks, static_cast<double>(actual),
                                static_cast<double>(expected));
                }
                ++failures;
            }
        }
    }
    std::printf("[mining] table: %d block/tool pairs, %d mismatches\n", checked, failures);
    CHECK(failures == 0);
    CHECK(checked > 2000);
}

TEST_CASE("mining progress: a matching tool is never slower than the hand") {
    bool blocks_ok = false;
    const std::vector<BlockRow> blocks = load_blocks(blocks_ok);
    if (!blocks_ok) return;
    // The multiplier never drops below one, whatever is held and whatever the block is:
    // a wrong tool is bare-hand speed, not a penalty.
    for (const BlockRow& row : blocks) {
        const BlockType block = to_block_type(row);
        ItemToolStats pickaxe;
        pickaxe.tool_class = "pickaxe";
        pickaxe.tier = 4;
        pickaxe.speed = 2.0f;
        CHECK(tool_mining_speed(pickaxe, block) >= 1.0f);
        CHECK(tool_mining_speed(ItemToolStats{}, block) == doctest::Approx(1.0f));
    }
}
