// A texture pack found on disk through the platform seam: the folder scan, the schema range and
// the pack-then-builtin resolution. The fixture is a real directory under the system temp folder,
// written and read through `StdPlatform`, so the test exercises the same calls V1 makes.

#include "doctest.h"

#include "core/platform.hpp"
#include "render/texture_pack_files.hpp"

#include <filesystem>
#include <string>
#include <vector>

// CHECK only: this tree builds with exceptions off, so REQUIRE is a compile error and the
// *_MESSAGE forms are silent no-ops (docs/testing.md).

using VoxelEngine::texture_packs::Pack;
using namespace VoxelEngine::texture_packs;

namespace {

constexpr const char* kPackJson =
    "{\"name\":\"My Pack\",\"schema\":2,\"min_supported\":1,\"max_supported\":2,"
    "\"base_resolution\":16,\"author\":\"someone\"}";

struct Fixture {
    farlands::StdPlatform platform;
    std::filesystem::path root;

    Fixture() {
        root = std::filesystem::temp_directory_path() / "farlands_texture_pack_test";
        std::filesystem::remove_all(root);
        (void)platform.create_directories((root / "packs" / "MyPack" / "assets" / "textures").string());
    }
    ~Fixture() { std::filesystem::remove_all(root); }

    std::string packs_root() const { return (root / "packs").string(); }
    std::string pack_dir() const { return (root / "packs" / "MyPack").string(); }
    std::string texture(const char* name) const {
        return (root / "packs" / "MyPack" / "assets" / "textures" / (std::string(name) + ".png"))
            .string();
    }
};

} // namespace

TEST_CASE("texture packs: a folder with pack.json is found and read") {
    Fixture fixture;
    CHECK(fixture.platform.write_text(fixture.pack_dir() + "/pack.json", kPackJson));
    CHECK(fixture.platform.write_text(fixture.texture("stone"), "png"));

    const std::vector<Pack> packs = list(fixture.platform, fixture.packs_root());
    CHECK(packs.size() == 1);
    if (packs.size() != 1) return;
    CHECK(packs[0].name == "My Pack");
    CHECK(packs[0].schema == 2);
    CHECK(packs[0].min_supported == 1);
    CHECK(packs[0].max_supported == 2);
    CHECK(packs[0].base_resolution == 16);
    CHECK(packs[0].author == "someone");
    CHECK(supported(packs[0]));

    // A name the pack carries resolves to the pack's own file; one it does not falls through.
    const auto stone = pack_texture_path(fixture.platform, packs[0], "stone");
    CHECK(stone.has_value());
    if (!stone.has_value()) return;
    // The two strings can differ in separator spelling, so compare the files, not the text.
    CHECK(std::filesystem::equivalent(*stone, fixture.texture("stone")));
    CHECK_FALSE(pack_texture_path(fixture.platform, packs[0], "dirt").has_value());
    CHECK(resolve_face(fixture.platform, &packs[0], "stone", "assets/textures/blocks") == *stone);
    CHECK(resolve_face(fixture.platform, &packs[0], "dirt", "assets/textures/blocks") ==
          "assets/textures/blocks/dirt.png");
    CHECK(resolve_face(fixture.platform, nullptr, "stone", "assets/textures/blocks") ==
          "assets/textures/blocks/stone.png");
}

TEST_CASE("texture packs: a broken pack.json is skipped, not fatal") {
    Fixture fixture;
    CHECK(fixture.platform.write_text(fixture.pack_dir() + "/pack.json", "{ not json"));
    CHECK(list(fixture.platform, fixture.packs_root()).empty());

    // A folder with no pack.json is not a pack either.
    CHECK(fixture.platform.create_directories((fixture.root / "packs" / "Empty").string()));
    CHECK(list(fixture.platform, fixture.packs_root()).empty());
}

TEST_CASE("texture packs: the schema range decides support") {
    Pack pack;
    pack.schema = 3;
    pack.min_supported = 1;
    pack.max_supported = 2;
    CHECK_FALSE(supported(pack));
    pack.max_supported = 3;
    CHECK(supported(pack));
    pack.schema = 0;
    CHECK_FALSE(supported(pack));
}

TEST_CASE("texture packs: a missing root is an empty list, not a crash") {
    farlands::StdPlatform platform;
    CHECK(list(platform, "no/such/folder/for/farlands").empty());
}
