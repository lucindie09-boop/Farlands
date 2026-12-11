// The player's signals, as the one thing both renderers can be held to: a count per signal
// under the names the game node declares them with.

#include "doctest.h"

#include "core/player_events.hpp"

#include <string>

using VoxelEngine::PlayerEvent;
using VoxelEngine::PlayerEvents;

TEST_CASE("player events: the names are the node's own signal names") {
    CHECK(std::string(PlayerEvents::name(PlayerEvent::kPlace)) == "block_placed");
    CHECK(std::string(PlayerEvents::name(PlayerEvent::kPunch)) == "swung");
    CHECK(std::string(PlayerEvents::name(PlayerEvent::kBreak)) == "block_broken");
    CHECK(std::string(PlayerEvents::name(PlayerEvent::kSwap)) == "item_swapped");
    CHECK(std::string(PlayerEvents::name(PlayerEvent::kDamaged)) == "damaged");
    CHECK(std::string(PlayerEvents::name(PlayerEvent::kDied)) == "died");
    CHECK(std::string(PlayerEvents::name(PlayerEvent::kRespawned)) == "respawned");
    CHECK(std::string(PlayerEvents::name(PlayerEvent::kCount)).empty());
}

TEST_CASE("player events: nothing fired reads as nothing") {
    const PlayerEvents events;
    CHECK(events.total() == 0);
    CHECK(events.summary().empty());
    CHECK(events.count(PlayerEvent::kPlace) == 0);
}

TEST_CASE("player events: an emit increments only its own counter") {
    PlayerEvents events;
    events.emit(PlayerEvent::kPunch);
    events.emit(PlayerEvent::kPunch);
    events.emit(PlayerEvent::kBreak);
    CHECK(events.count(PlayerEvent::kPunch) == 2);
    CHECK(events.count(PlayerEvent::kBreak) == 1);
    CHECK(events.count(PlayerEvent::kPlace) == 0);
    CHECK(events.count(PlayerEvent::kDied) == 0);
    CHECK(events.total() == 3);
}

TEST_CASE("player events: the summary lists only what fired, in declaration order") {
    PlayerEvents events;
    events.emit(PlayerEvent::kPunch);
    events.emit(PlayerEvent::kPlace);
    CHECK(events.summary() == "block_placed 1, swung 1");

    events.emit(PlayerEvent::kRespawned);
    CHECK(events.summary() == "block_placed 1, swung 1, respawned 1");
}

TEST_CASE("player events: the sentinel is not a counter") {
    PlayerEvents events;
    events.emit(PlayerEvent::kCount);
    CHECK(events.total() == 0);
    CHECK(events.count(PlayerEvent::kCount) == 0);
}
