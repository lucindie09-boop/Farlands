// The items.json `pose` reader: names match in either case, an unposed item is kNone, a pose
// the game does not define is kNone, and a malformed document changes nothing.

#include "doctest.h"

#include "core/item_pose_table.hpp"

#include <string>

using VoxelEngine::ItemPose;
using VoxelEngine::ItemPoseTable;
using VoxelEngine::pose_name;

namespace {

constexpr const char* kDocument = R"({
  "items": [
    { "name": "water_bucket", "pose": "item2" },
    { "name": "fishing_rod", "pose": "ITEM3" },
    { "name": "stick", "pose": "item" },
    { "name": "pebble" },
    { "name": "wand", "pose": "item9" }
  ]
})";

} // namespace

TEST_CASE("an item's pose is found by name, in either case") {
    ItemPoseTable table;
    std::string error;
    CHECK(table.load_from_json(kDocument, &error));
    CHECK(error.empty());
    CHECK(table.size() == 3);
    CHECK(table.pose_for_name("water_bucket") == ItemPose::kItem2);
    CHECK(table.pose_for_name("WATER_BUCKET") == ItemPose::kItem2);
    CHECK(table.pose_for_name("fishing_rod") == ItemPose::kItem3);
    CHECK(table.pose_for_name("stick") == ItemPose::kItem);
}

TEST_CASE("no pose, an unknown name and a pose the game does not define are all kNone") {
    ItemPoseTable table;
    CHECK(table.load_from_json(kDocument));
    CHECK(table.pose_for_name("pebble") == ItemPose::kNone);  // unposed item
    CHECK(table.pose_for_name("nothing") == ItemPose::kNone);
    CHECK(table.pose_for_name("") == ItemPose::kNone);
    CHECK(table.pose_for_name("wand") == ItemPose::kNone);  // "item9" is not a pose
}

TEST_CASE("a malformed document fails and leaves the table alone") {
    ItemPoseTable table;
    CHECK(table.load_from_json(kDocument));
    const int32_t before = table.size();
    std::string error;
    CHECK_FALSE(table.load_from_json("{\"items\": [", &error));
    CHECK_FALSE(error.empty());
    CHECK(table.size() == before);
    CHECK(table.pose_for_name("water_bucket") == ItemPose::kItem2);

    ItemPoseTable fresh;
    CHECK_FALSE(fresh.load_from_json("not json"));
    CHECK(fresh.size() == 0);
}

TEST_CASE("a document with no items list is an empty table, not a failure") {
    ItemPoseTable table;
    CHECK(table.load_from_json("{}"));
    CHECK(table.size() == 0);
    CHECK(table.pose_for_name("water_bucket") == ItemPose::kNone);
}

TEST_CASE("pose_name spells the file's own words, upper-cased") {
    CHECK(std::string(pose_name(ItemPose::kNone)).empty());
    CHECK(std::string(pose_name(ItemPose::kItem)) == "ITEM");
    CHECK(std::string(pose_name(ItemPose::kItem2)) == "ITEM2");
    CHECK(std::string(pose_name(ItemPose::kItem3)) == "ITEM3");
}

TEST_CASE("a block id and an id the registry does not know are kNone") {
    ItemPoseTable table;
    CHECK(table.load_from_json(kDocument));
    CHECK(table.pose_for_id(0) == ItemPose::kNone);   // air
    CHECK(table.pose_for_id(7) == ItemPose::kNone);   // a block's id
}
