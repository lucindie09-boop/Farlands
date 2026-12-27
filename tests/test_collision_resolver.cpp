#include "doctest.h"
#include "chunk_map_fixture.hpp"
#include "engine/collision_resolver.hpp"
#include "core/chunk_map.hpp"
#include "core/chunk_types.hpp"
#include "core/block_types.hpp"
#include <cstring>

using namespace VoxelEngine;

using chunktest::make_test_chunk;

TEST_CASE("CollisionResolver empty world") {
    BlockRegistry::get_instance().initialize_default_blocks();
    ChunkMap cm;
    CollisionResolver cr(&cm);

    farlands::Vec3 pos(0.5f, 100.0f, 0.5f);
    farlands::Vec3 motion(0.0f, -1.0f, 0.0f);
    farlands::Vec3 size(0.6f, 1.8f, 0.6f);

    auto result = cr.resolve(pos, motion, size);
    CHECK(result.position.y == doctest::Approx(99.0f).epsilon(0.01f));
    CHECK(result.on_floor == false);
}

TEST_CASE("CollisionResolver is_block_solid basic") {
    BlockRegistry::get_instance().initialize_default_blocks();
    ChunkMap cm;
    cm.insert(cm.get_chunk_key(0, 0, 0),
              make_test_chunk([] {
                  auto d = std::make_unique<ChunkData>();
                  d->set_block(0, 0, 0, BlockIDs::STONE);
                  return d;
              }()));
    CHECK(cm.size() == 1);
    CHECK(cm.is_block_solid(0, 0, 0) == true);
    CHECK(cm.is_block_solid(1, 0, 0) == false);
    CHECK(cm.is_block_solid(0, 1, 0) == false);
}

TEST_CASE("CollisionResolver is_aabb_solid basic") {
    BlockRegistry::get_instance().initialize_default_blocks();
    ChunkMap cm;
    cm.insert(cm.get_chunk_key(0, 0, 0),
              make_test_chunk([] {
                  auto d = std::make_unique<ChunkData>();
                  d->set_block(0, 0, 0, BlockIDs::STONE);
                  return d;
              }()));
    CollisionResolver cr(&cm);

    farlands::Aabb solid_aabb(farlands::Vec3{0.0f, 0.0f, 0.0f}, farlands::Vec3{0.5f, 0.5f, 0.5f});
    CHECK(cr.is_aabb_solid(solid_aabb) == true);

    farlands::Aabb air_aabb(farlands::Vec3{2.0f, 2.0f, 2.0f}, farlands::Vec3{0.5f, 0.5f, 0.5f});
    CHECK(cr.is_aabb_solid(air_aabb) == false);
}

TEST_CASE("CollisionResolver flat floor stop") {
    BlockRegistry::get_instance().initialize_default_blocks();
    ChunkMap cm;
    {
        auto d = std::make_unique<ChunkData>();
        for (int x = 0; x < 32; ++x)
            for (int z = 0; z < 32; ++z)
                d->set_block(x, 0, z, BlockIDs::STONE);
        cm.insert(cm.get_chunk_key(0, 0, 0), make_test_chunk(std::move(d)));
    }
    CollisionResolver cr(&cm);

    farlands::Vec3 pos(0.5f, 1.0f, 0.5f);
    farlands::Vec3 motion(0.0f, -1.0f, 0.0f);
    farlands::Vec3 size(0.6f, 1.8f, 0.6f);

    auto result = cr.resolve(pos, motion, size);
    CHECK(result.on_floor == true);
    CHECK(result.collided_y == true);
    CHECK(result.position.y >= 0.99f);
}

TEST_CASE("CollisionResolver wall stop X") {
    BlockRegistry::get_instance().initialize_default_blocks();
    ChunkMap cm;
    {
        auto d = std::make_unique<ChunkData>();
        for (int y = 0; y < 3; ++y)
            for (int z = 0; z < 32; ++z)
                d->set_block(5, y, z, BlockIDs::STONE);
        cm.insert(cm.get_chunk_key(0, 0, 0), make_test_chunk(std::move(d)));
    }
    CollisionResolver cr(&cm);

    farlands::Vec3 pos(3.0f, 1.0f, 0.5f);
    farlands::Vec3 motion(5.0f, 0.0f, 0.0f);
    farlands::Vec3 size(0.6f, 1.8f, 0.6f);

    auto result = cr.resolve(pos, motion, size);
    CHECK(result.collided_x == true);
    CHECK(result.position.x + size.x / 2.0f <= 5.01f);
}

TEST_CASE("CollisionResolver no collision in open air") {
    BlockRegistry::get_instance().initialize_default_blocks();
    ChunkMap cm;
    CollisionResolver cr(&cm);

    farlands::Vec3 pos(10.0f, 100.0f, 10.0f);
    farlands::Vec3 motion(1.0f, -2.0f, 1.0f);
    farlands::Vec3 size(0.6f, 1.8f, 0.6f);

    auto result = cr.resolve(pos, motion, size);
    CHECK(result.position.x == doctest::Approx(pos.x + motion.x).epsilon(0.01f));
    CHECK(result.position.y == doctest::Approx(pos.y + motion.y).epsilon(0.01f));
    CHECK(result.position.z == doctest::Approx(pos.z + motion.z).epsilon(0.01f));
    CHECK(result.on_floor == false);
}

// Shared fixture: a flat floor (y=0 across the chunk) plus a one-block step wall
// at x=2 (occupying y=1, top at y=2.0). The player starts standing on the floor
// with feet at y=1.0 (body y in [1.0, 2.8)) and walks in +X toward the wall.
static void make_step_fixture(ChunkMap& cm) {
    auto d = std::make_unique<ChunkData>();
    for (int x = 0; x < 8; ++x)
        for (int z = 0; z < 4; ++z) {
            d->set_block(x, 0, z, BlockIDs::STONE);           // floor, top at y=1.0
            d->set_block(x, 1, z, BlockIDs::STONE);           // fill wall column
        }
    // Hollow out the floor at y=1 everywhere except the step wall at x=2.
    for (int x = 0; x < 8; ++x)
        for (int z = 0; z < 4; ++z)
            if (x != 2) d->set_block(x, 1, z, BlockIDs::AIR);
    cm.insert(cm.get_chunk_key(0, 0, 0), make_test_chunk(std::move(d)));
}

TEST_CASE("CollisionResolver step too tall") {
    BlockRegistry::get_instance().initialize_default_blocks();
    ChunkMap cm;
    make_step_fixture(cm);
    CollisionResolver cr(&cm);

    // 1-block step with step_height=0.6 (vanilla max): the raised body still
    // overlaps the wall, so stepping must be rejected and the player blocked.
    farlands::Vec3 pos(0.5f, 1.0f, 0.5f);
    farlands::Vec3 motion(2.0f, 0.0f, 0.0f);
    farlands::Vec3 size(0.6f, 1.8f, 0.6f);

    auto result = cr.resolve(pos, motion, size, 0.6f);
    CHECK(result.stepped_up == false);
    CHECK(result.collided_x == true);
    CHECK(result.on_floor == true);
    CHECK(result.position.x + size.x / 2.0f <= 2.01f);  // stopped at the wall face
}

TEST_CASE("CollisionResolver step within height") {
    BlockRegistry::get_instance().initialize_default_blocks();
    ChunkMap cm;
    make_step_fixture(cm);
    CollisionResolver cr(&cm);

    // Same 1-block step but step_height=1.0 (synthetic: no block in the game is
    // <1 tall, so proving the mechanism needs a step_height >= the full cube).
    // The raised body clears the wall, horizontal travel succeeds, and the
    // player settles on top of the step (feet at y=2.0).
    farlands::Vec3 pos(0.5f, 1.0f, 0.5f);
    farlands::Vec3 motion(2.0f, 0.0f, 0.0f);
    farlands::Vec3 size(0.6f, 1.8f, 0.6f);

    auto result = cr.resolve(pos, motion, size, 1.0f);
    CHECK(result.stepped_up == true);
    CHECK(result.on_floor == true);
    CHECK(result.position.x > 2.0f);          // cleared the wall
    CHECK(result.position.y >= 1.99f);        // settled on the step top (y=2.0)
}

// A 2.0-tall zombie jumps a 1-block step whose top leaves a 2-block gap under a ceiling.
// A jump tick moves vertically before horizontally, so the tick that reaches the step top
// sits a little into the ceiling and must still enter the gap.
TEST_CASE("a 2.0-tall body jumps a 1-block step under a 2-block ceiling") {
    BlockRegistry::get_instance().initialize_default_blocks();
    ChunkMap cm;
    {
        auto d = std::make_unique<ChunkData>();
        for (int z = 0; z < 2; ++z) d->set_block(0, 0, z, BlockIDs::STONE);
        d->set_block(0, 1, 1, BlockIDs::STONE);  // step, top y=2
        d->set_block(0, 4, 1, BlockIDs::STONE);  // ceiling, bottom y=4
        cm.insert(cm.get_chunk_key(0, 0, 0), make_test_chunk(std::move(d)));
    }
    CollisionResolver cr(&cm);
    farlands::Vec3 pos(0.5f, 1.0f, 0.7f);
    float vy = 0.42f;
    for (int i = 0; i < 12; ++i) {
        auto r = cr.resolve(pos, farlands::Vec3{0.0f, vy, 0.04f}, farlands::Vec3{0.6f, 2.0f, 0.6f});
        pos = r.position;
        if (r.collided_y) vy = 0.0f;
        vy = (vy - 0.08f) * 0.98f;
    }
    CHECK(pos.z > 1.0f);
    CHECK(pos.y > 1.99f);
}
