// Tests for the in-game half of the planner: the sampler that reads the live
// chunk map.
//
// Three things here are worth guarding. First, the ranged column read batches a
// whole column into one lock, which is only correct if the chunk and local
// coordinates line up exactly across chunk boundaries — hence the cross-check
// against a raw block query, and the equivalence check against the per-cell
// sampler. Second, neither read path may hold a lock between calls: a held shard
// lock blocks generation from writing that shard, and in the worst case (the
// same thread writing) it deadlocks outright. Third, the source must never
// report ungenerated space as air: that is the difference between routing around
// a cliff and routing straight through one.

#include "doctest.h"
#include "chunk_map_fixture.hpp"
#include "core/block_types.hpp"
#include "pathfinding/chunk_nav_source.hpp"
#include "pathfinding/pathfinder.hpp"
#include "schematic/minimal_json.hpp"

#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace VoxelEngine;
namespace nav = VoxelEngine::nav;
using chunktest::insert_chunk;
using chunktest::insert_floor_chunk;

namespace {

// The placed torch's shape and properties: a 2/16 post that the raycast and the
// outline still need, with no `Solid` property, so the collider walks a body
// through it. `solid` gives the same post the property a fence carries, which is
// the comparison that keeps the shape rule honest.
BlockID register_nav_post(bool solid) {
    BlockRegistry& reg = BlockRegistry::get_instance();
    reg.initialize_default_blocks();
    BlockType post{};
    post.name = solid ? "test_nav_solid_post" : "test_nav_torch_post";
    post.properties = BlockProperty::NoOcclusion | BlockProperty::Emissive;
    if (solid) post.properties = post.properties | BlockProperty::Solid;
    post.visible_faces = {true, true, true, true, true, true};
    BlockAABB box;
    box.min[0] = 0.4375f;
    box.min[1] = 0.0f;
    box.min[2] = 0.4375f;
    box.max[0] = 0.5625f;
    box.max[1] = 0.625f;
    box.max[2] = 0.5625f;
    post.selection_boxes = {box};
    post.full_cube_ = false;
    post.greedy_mergeable = false;
    return reg.register_block(post);
}

// The definitions and the shared shapes, read the way the tools read them. A unit
// test has no engine to open a godot::FileAccess with, so the real files are parsed
// with the same engine-free reader data/minecraft_blocks.json uses.
std::string read_data_file(const char* path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

BlockProperty property_bit(const std::string& flag) {
    if (flag == "Solid") return BlockProperty::Solid;
    if (flag == "Transparent") return BlockProperty::Transparent;
    if (flag == "Opaque") return BlockProperty::Opaque;
    if (flag == "Liquid") return BlockProperty::Liquid;
    if (flag == "RenderAllFaces") return BlockProperty::RenderAllFaces;
    if (flag == "NoOcclusion") return BlockProperty::NoOcclusion;
    if (flag == "Emissive") return BlockProperty::Emissive;
    return BlockProperty::None;
}

// `slab/bottom` names one variant of the shared `slab` family, while `torch` is a
// whole family that is its own variant. Both spellings are a lookup here.
const schematic::JsonValue* shape_variant(const schematic::JsonValue& shapes,
                                          const std::string& name) {
    const size_t slash = name.find('/');
    const schematic::JsonValue* family = shapes.member(name.substr(0, slash));
    if (family == nullptr || slash == std::string::npos) return family;
    return family->member(name.substr(slash + 1));
}

std::vector<BlockAABB> boxes_from(const schematic::JsonValue* list) {
    std::vector<BlockAABB> boxes;
    if (list == nullptr || !list->is_array()) return boxes;
    for (const schematic::JsonValue& item : list->items()) {
        if (!item.is_array() || item.items().size() != 6u) continue;
        BlockAABB box{};
        for (int axis = 0; axis < 3; ++axis) {
            box.min[axis] = static_cast<float>(item.items()[axis].as_number());
            box.max[axis] = static_cast<float>(item.items()[axis + 3].as_number());
        }
        boxes.push_back(box);
    }
    return boxes;
}

} // namespace

TEST_CASE("ChunkMapNavSource reads across a chunk boundary exactly like a raw query") {
    BlockRegistry::get_instance().initialize_default_blocks();
    ChunkMap cm;
    insert_floor_chunk(cm, 0, 0, 0);  // stone floor at world y=0
    insert_chunk(cm, 0, 1, 0, [](ChunkData& d) {
        for (int32_t x = 0; x < CHUNK_WIDTH; ++x)
            for (int32_t z = 0; z < CHUNK_DEPTH; ++z)
                d.set_block(x, 0, z, BlockIDs::STONE);  // world y=32
        d.set_block(2, 5, 3, BlockIDs::DIRT);           // world y=37, one cell only
    });
    nav::ChunkMapNavSource src(cm);

    // Every cell in a window straddling the y=32 boundary must classify the same
    // as reading the block straight out of the map.
    int32_t mismatches = 0;
    for (int32_t x = 0; x < 6; ++x) {
        for (int32_t z = 0; z < 6; ++z) {
            for (int32_t y = 28; y <= 40; ++y) {
                const nav::Cell got = src.sample(x, y, z);
                const nav::Cell want =
                    nav::classify_block(static_cast<BlockID>(cm.get_block_world(x, y, z)));
                if (got.cls != want.cls || got.lo != want.lo || got.hi != want.hi) ++mismatches;
            }
        }
    }
    CHECK(mismatches == 0);

    // The lone block in the upper chunk is read at its own coordinates and
    // nowhere else: a y-offset or local-coordinate slip would show up here.
    CHECK(src.sample(2, 37, 3).blocks_body());
    CHECK_FALSE(src.sample(3, 37, 3).blocks_body());
    CHECK_FALSE(src.sample(2, 36, 3).blocks_body());
}

TEST_CASE("The ranged column read answers exactly like the per-cell sampler") {
    BlockRegistry::get_instance().initialize_default_blocks();
    ChunkMap cm;
    insert_floor_chunk(cm, 0, 0, 0);
    insert_floor_chunk(cm, 0, 1, 0);
    insert_chunk(cm, 0, 2, 0, [](ChunkData& d) {
        for (int32_t x = 0; x < 8; ++x)
            for (int32_t z = 0; z < 8; ++z) {
                d.set_block(x, 0, z, BlockIDs::STONE);
                d.set_block(x, 1, z, BlockIDs::STONE);  // a two-block step at y=64
            }
    });
    nav::ChunkMapNavSource src(cm);

    // A range spanning three chunk heights, including the ungenerated column
    // beside it and the world-height edges.
    int32_t mismatches = 0;
    int32_t cells = 0;
    for (const auto& col : {std::pair<int32_t, int32_t>{3, 4}, {40, 5}, {70, 6}, {120, 7}}) {
        std::vector<nav::Cell> out(60);
        src.read_column(col.first, col.second, 50, 109, out.data());
        for (int32_t y = 50; y <= 109; ++y) {
            const nav::Cell want = src.sample(col.first, y, col.second);
            const nav::Cell got = out[static_cast<size_t>(y - 50)];
            if (got.cls != want.cls || got.lo != want.lo || got.hi != want.hi) ++mismatches;
            ++cells;
        }
    }
    CHECK(cells == 240);
    CHECK(mismatches == 0);

    // Out of the world's vertical range: unknown, not air, and indexed the way
    // the caller asked for.
    std::vector<nav::Cell> edge(3);
    src.read_column(3, 4, -1, 1, edge.data());
    CHECK(edge[0].cls == nav::CellClass::Unknown);  // y = -1
    CHECK(edge[1].blocks_body());                   // y = 0, the floor
    CHECK(edge[2].cls == nav::CellClass::Air);      // y = 1
}

TEST_CASE("ChunkMapNavSource reports ungenerated space as Unknown, never as air") {
    BlockRegistry::get_instance().initialize_default_blocks();
    ChunkMap cm;
    insert_floor_chunk(cm, 0, 0, 0);
    nav::ChunkMapNavSource src(cm);

    CHECK(src.sample(4, 0, 4).cls != nav::CellClass::Unknown);

    // A raw block query answers air for a chunk that was never generated, which
    // is exactly the answer the planner must not accept.
    CHECK(cm.get_block_world(96, 0, 96) == static_cast<int>(BlockIDs::AIR));
    CHECK(src.sample(96, 0, 96).cls == nav::CellClass::Unknown);

    std::vector<nav::Cell> out(4);
    src.read_column(96, 96, 0, 3, out.data());
    for (const nav::Cell& c : out) CHECK(c.cls == nav::CellClass::Unknown);
}

TEST_CASE("ChunkMapNavSource freezes the residency it saw when the search started") {
    BlockRegistry::get_instance().initialize_default_blocks();
    ChunkMap cm;
    nav::ChunkMapNavSource src(cm);

    CHECK(src.sample(40, 0, 4).cls == nav::CellClass::Unknown);

    // The chunk streams in mid-search — while the source is alive and mid-read,
    // which is also the case that deadlocks if a lock is held between calls.
    insert_floor_chunk(cm, 1, 0, 0);
    CHECK(src.sample(40, 0, 4).cls == nav::CellClass::Unknown);

    std::vector<nav::Cell> out(2);
    src.read_column(40, 4, 0, 1, out.data());
    CHECK(out[0].cls == nav::CellClass::Unknown);

    // A source created after the chunk loaded does see it — the data is there,
    // it is the in-flight search that refuses to change its mind.
    nav::ChunkMapNavSource fresh(cm);
    CHECK(fresh.sample(40, 0, 4).cls != nav::CellClass::Unknown);
}

TEST_CASE("ChunkMapNavSource locks once per column read, not once per cell") {
    BlockRegistry::get_instance().initialize_default_blocks();
    ChunkMap cm;
    insert_floor_chunk(cm, 0, 0, 0);  // world y 0..31
    insert_floor_chunk(cm, 0, 1, 0);  // world y 32..63
    nav::ChunkMapNavSource src(cm);

    // One column, 41 cells, spanning both chunks: a single locked pass.
    std::vector<nav::Cell> out(41);
    src.read_column(5, 5, 20, 60, out.data());
    CHECK(src.cells_read() == 41);
    CHECK(src.lock_acquisitions() == 1);

    // The per-cell path is the honest one-lock-per-cell one, and that is what it
    // charges for — the cost the ranged read exists to avoid.
    const size_t before_cells = src.cells_read();
    const size_t before_locks = src.lock_acquisitions();
    for (int32_t y = 20; y >= 0; --y) (void)src.sample(6, y, 5);
    CHECK(src.cells_read() == before_cells + 21);
    CHECK(src.lock_acquisitions() == before_locks + 21);

    // A tall range over four chunk heights costs a single lock, so the cost
    // still scales with columns rather than cells.
    std::vector<nav::Cell> tall(97);
    src.read_column(9, 9, 1, 97, tall.data());
    CHECK(src.lock_acquisitions() == before_locks + 21 + 1);
}

TEST_CASE("A plan over the in-game chunk source never crosses ungenerated space") {
    BlockRegistry::get_instance().initialize_default_blocks();
    ChunkMap cm;
    insert_floor_chunk(cm, 0, 0, 0);  // world x 0..31
    insert_floor_chunk(cm, 1, 0, 0);  // world x 32..63
    nav::ChunkMapNavSource src(cm);

    const nav::NavBox box{0, 0, 0, 95, 63, 31};
    nav::NavView view(box,
                      [&src](int32_t x, int32_t y, int32_t z) { return src.sample(x, y, z); },
                      nav::NavCosts{},
                      [&src](int32_t x, int32_t z, int32_t y_lo, int32_t y_hi, nav::Cell* out) {
                          src.read_column(x, z, y_lo, y_hi, out);
                      });
    nav::Pathfinder finder(view, nav::NavCosts{});

    nav::NavQuery q;
    q.start = nav::NavNode{2, 5, 2};   // handed in above the floor, snapped down
    q.goal = nav::NavNode{40, 5, 2};
    const nav::NavPath path = finder.search(q);

    CHECK(path.found);
    CHECK_FALSE(path.truncated);
    CHECK(path.nodes.front() == nav::NavNode{2, 1, 2});
    CHECK(path.nodes.back().x == 40);
    for (const nav::NavNode& n : path.nodes) CHECK(n.x < 64);

    // A plan is dominated by column resolution, so the ranged read has to show up
    // over a whole search: many cells read per lock taken.
    CHECK(src.lock_acquisitions() * 2 <= src.cells_read());

    // The same plan with a goal in the never-generated chunk next door: the
    // planner refuses to end on unknown ground rather than routing into it.
    nav::ChunkMapNavSource src2(cm);
    nav::NavView view2(box,
                       [&src2](int32_t x, int32_t y, int32_t z) { return src2.sample(x, y, z); },
                       nav::NavCosts{},
                       [&src2](int32_t x, int32_t z, int32_t y_lo, int32_t y_hi, nav::Cell* out) {
                           src2.read_column(x, z, y_lo, y_hi, out);
                       });
    nav::Pathfinder finder2(view2, nav::NavCosts{});

    nav::NavQuery q2;
    q2.start = nav::NavNode{2, 5, 2};
    q2.goal = nav::NavNode{80, 5, 2};
    const nav::NavPath path2 = finder2.search(q2);

    CHECK_FALSE(path2.found);
    CHECK_FALSE(path2.truncated);
    CHECK(finder2.last_error() == "goal column has no navigable surface");
}

TEST_CASE("A block that stops no body is air to the planner, whatever it draws") {
    const BlockID torch = register_nav_post(false);
    const BlockID post = register_nav_post(true);
    if (torch == BlockIDs::AIR || post == BlockIDs::AIR) {
        CHECK(false);
        return;
    }

    // The placed torch has collision geometry for the raycast and the outline, but
    // it does not stop a body. Classifying by shape made it a 0.625-high surface
    // the goblins climbed at and a wall they walked around, while the collider
    // walked them straight through it.
    const nav::Cell ghost = nav::classify_block(torch);
    CHECK(ghost.cls == nav::CellClass::Air);
    CHECK_FALSE(ghost.blocks_body());
    CHECK(ghost.lo == 0.0f);
    CHECK(ghost.hi == 0.0f);

    // The same post with Solid on it is the ordinary partial obstacle, so the
    // shape rule still applies to a block that does stop a body.
    const nav::Cell wall = nav::classify_block(post);
    CHECK(wall.cls == nav::CellClass::Partial);
    CHECK(wall.blocks_body());
    CHECK(wall.hi == doctest::Approx(0.625f));

    // ...and the live sampler answers with it, so a route crosses the torch cell.
    ChunkMap cm;
    insert_chunk(cm, 0, 0, 0, [torch](ChunkData& d) {
        for (int32_t x = 0; x < CHUNK_WIDTH; ++x)
            for (int32_t z = 0; z < CHUNK_DEPTH; ++z)
                d.set_block(x, 0, z, BlockIDs::STONE);
        d.set_block(3, 1, 3, torch);
    });
    nav::ChunkMapNavSource src(cm);
    CHECK(src.sample(3, 1, 3).cls == nav::CellClass::Air);
    CHECK(src.sample(3, 0, 3).blocks_body());
}

TEST_CASE("Every block in the definitions agrees with the collider about stopping a body") {
    schematic::JsonValue definitions;
    schematic::JsonValue shapes;
    std::string error;
    CHECK_MESSAGE(schematic::parse_json(read_data_file("data/block_definitions.json"),
                                        definitions, &error), error);
    CHECK_MESSAGE(schematic::parse_json(read_data_file("data/block_shapes.json"), shapes,
                                        &error), error);

    // The file is a bare array (the loader parses one too); a `blocks` key is
    // accepted as well so an object wrapper would not silently walk nothing.
    const schematic::JsonValue* blocks = definitions.is_array()
                                             ? &definitions
                                             : definitions.member("blocks");
    CHECK(blocks != nullptr);
    if (blocks == nullptr || !blocks->is_array()) return;

    // The definitions ARE the save format's ids: an entry's index is the id the
    // engine's registry gives that block, which is what makes the generated
    // ocean's water the same id here as in a running game.
    int walked = 0;
    for (const schematic::JsonValue& entry : blocks->items()) {
        BlockType block{};
        block.id = static_cast<BlockID>(walked);
        ++walked;

        const schematic::JsonValue* name_node = entry.member("name");
        if (name_node == nullptr) continue;  // a `_comment` entry
        const std::string& name = name_node->as_string();
        block.name = name.c_str();

        if (const schematic::JsonValue* props = entry.member("properties"); props != nullptr) {
            for (const schematic::JsonValue& flag : props->items()) {
                block.properties = block.properties | property_bit(flag.as_string());
            }
        }
        if (const schematic::JsonValue* fluid = entry.member("fluid"); fluid != nullptr) {
            if (const schematic::JsonValue* kind = fluid->member("kind"); kind != nullptr) {
                block.fluid_kind = fluid_kind_from_name(kind->as_string().c_str());
            }
        }
        if (const schematic::JsonValue* shape = entry.member("shape"); shape != nullptr) {
            const schematic::JsonValue* variant = shape_variant(shapes, shape->as_string());
            CHECK_MESSAGE(variant != nullptr, name << " names the unknown shape "
                                                   << shape->as_string());
            if (variant == nullptr) continue;
            block.selection_boxes = boxes_from(variant->member("selection_boxes"));
            block.collision_boxes = boxes_from(variant->member("collision_boxes"));
            block.full_cube_ = false;
        }

        const nav::Cell cell = nav::classify_type(block);

        // The one question both sides answer: does a body standing in this cell
        // meet the block? A shape alone must never make one side say yes and the
        // other no -- that is what had goblins walk around a torch.
        CHECK_MESSAGE(cell.blocks_body() == block.stops_bodies(),
                      name << " stops no body but the planner classifies it as "
                           << static_cast<int>(cell.cls));

        // ...and a block that does stop a body needs geometry for the collider to
        // find, or the planner is routing around a phantom.
        if (block.stops_bodies()) {
            const bool has_geometry =
                block.is_full_cube() || !block.get_collision_boxes().empty();
            CHECK_MESSAGE(has_geometry, name << " is Solid but draws nothing to collide with");
        }
        if (cell.cls == nav::CellClass::Partial) {
            CHECK(cell.lo < cell.hi);
            CHECK(cell.hi <= 1.5f);  // a wall is 1.5 high to walk into
        }

        // Liquids: the collider passes through all of them, so the question is
        // which ones a route may enter. Water may -- poured water and the
        // generated ocean alike -- and lava and acid may not.
        if (HasProperty(block.properties, BlockProperty::Liquid)) {
            CHECK(cell.cls == nav::CellClass::Liquid);
            const bool water = block.fluid_kind == FluidKind::Water ||
                               block.id == BlockIDs::SURFACE_WATER;
            CHECK_MESSAGE(cell.wade == water,
                          name << " is " << (water ? "water" : "a hazard")
                               << " but the planner makes wade " << cell.wade);
            if (name == "surface_water") CHECK(cell.wade);
        }
    }

    MESSAGE("walked " << walked << " block definitions");
    CHECK(walked == static_cast<int>(blocks->items().size()));
}
