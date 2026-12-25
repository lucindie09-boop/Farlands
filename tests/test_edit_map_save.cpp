#include "core/edit_map.hpp"
#include "core/block_types.hpp"
#include "core/platform.hpp"

#include "doctest.h"

#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

// =========================================================================
// Edit-map file save and recovery through the shared core helpers.
//
// ChunkWorld::load_edit_map_from_disk and write_edit_map_file_locked call
// load_edit_map_from_file and save_edit_map_to_file; these cases drive the
// same functions with a platform that can make the write fail on demand, so
// the failure paths are tested without a full disk.
// =========================================================================

using namespace VoxelEngine;

namespace {

namespace fs = std::filesystem;

// A StdPlatform whose two write stages can be made to fail, to model a full
// disk (stage) or a failed rename (commit).
class FailingPlatform : public farlands::StdPlatform {
public:
    bool fail_stage = false;
    bool fail_commit = false;

    [[nodiscard]] bool stage_atomic_write(std::string_view path, const void* data,
                                          size_t size) override {
        if (fail_stage) return false;
        return farlands::StdPlatform::stage_atomic_write(path, data, size);
    }

    [[nodiscard]] bool commit_staged_write(std::string_view path) override {
        if (fail_commit) return false;
        return farlands::StdPlatform::commit_staged_write(path);
    }
};

fs::path fresh_root(const char* name) {
    const fs::path root = fs::temp_directory_path() / (std::string("farlands_edit_save_") + name);
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root, ec);
    return root;
}

void purge(const fs::path& root) {
    std::error_code ec;
    fs::remove_all(root, ec);
}

EditMap make_map(BlockID block) {
    EditMap m;
    m.set_block(3, 4, 5, block);
    m.set_block(10, 10, 10, BlockIDs::GRASS);
    m.set_block(31, 0, 31, BlockIDs::LIGHT_BLOCK);
    return m;
}

bool maps_equal(const EditMap& a, const EditMap& b) {
    return a.edits == b.edits;
}

std::vector<uint8_t> encode(const EditMap& m) {
    std::vector<uint8_t> out;
    serialize_edit_map(m, out);
    return out;
}

std::vector<uint8_t> corrupt(const std::vector<uint8_t>& data) {
    std::vector<uint8_t> out = data;
    if (out.size() > 12) out[12 + (out.size() - 12) / 2] ^= 0xFF;
    return out;
}

void put_file(const fs::path& path, const std::vector<uint8_t>& data) {
    farlands::StdPlatform fs_impl;
    CHECK(fs_impl.write_bytes(path.string(), data.data(), data.size()));
}

std::vector<uint8_t> get_file(const fs::path& path) {
    farlands::StdPlatform fs_impl;
    std::vector<uint8_t> out;
    (void)fs_impl.read_bytes(path.string(), out);
    return out;
}

} // namespace

TEST_CASE("edit map save: corrupt .edit recovers from .bak when the rewrite fails") {
    BlockRegistry::get_instance().initialize_default_blocks();
    const fs::path root = fresh_root("recover_fail");
    const std::string edit_path = (root / "chunk_0_0_0.edit").string();
    const std::string bak_path = edit_path + ".bak";

    const EditMap good = make_map(BlockIDs::STONE);
    put_file(edit_path, corrupt(encode(good)));
    put_file(bak_path, encode(good));

    FailingPlatform platform;
    farlands::install_platform(&platform);

    // The recovery load wins from .bak, then tries to write .edit again; the
    // stage fails (a full disk). The good .bak must still be on disk.
    platform.fail_stage = true;
    EditMap loaded;
    CHECK(load_edit_map_from_file(platform, edit_path, loaded, BlockRegistry::get_instance()));
    CHECK(maps_equal(loaded, good));
    CHECK(fs::exists(bak_path));
    CHECK(get_file(bak_path) == encode(good));

    // The backup still decodes on its own, so the next load recovers again.
    EditMap from_bak;
    const std::vector<uint8_t> bak_bytes = get_file(bak_path);
    CHECK(deserialize_edit_map(bak_bytes.data(), bak_bytes.size(), from_bak,
                               BlockRegistry::get_instance()));
    CHECK(maps_equal(from_bak, good));
    EditMap again;
    CHECK(load_edit_map_from_file(platform, edit_path, again, BlockRegistry::get_instance()));
    CHECK(maps_equal(again, good));

    // A failed rename (commit) is the other half of the same failure: the
    // backup still stays.
    platform.fail_stage = false;
    platform.fail_commit = true;
    EditMap via_failed_commit;
    CHECK(load_edit_map_from_file(platform, edit_path, via_failed_commit,
                                  BlockRegistry::get_instance()));
    CHECK(maps_equal(via_failed_commit, good));
    CHECK(get_file(bak_path) == encode(good));

    farlands::install_platform(nullptr);
    purge(root);
}

TEST_CASE("edit map save: a failed write leaves the primary and .bak unchanged") {
    BlockRegistry::get_instance().initialize_default_blocks();
    const fs::path root = fresh_root("save_fail");
    const std::string edit_path = (root / "chunk_1_0_0.edit").string();
    const std::string bak_path = edit_path + ".bak";

    const EditMap old_primary = make_map(BlockIDs::STONE);
    const EditMap old_backup = make_map(BlockIDs::SAND);
    const EditMap newer = make_map(BlockIDs::WOOD);
    put_file(edit_path, encode(old_primary));
    put_file(bak_path, encode(old_backup));

    FailingPlatform platform;
    farlands::install_platform(&platform);

    // Full disk while staging the temp: nothing on disk changes, no temp stays.
    platform.fail_stage = true;
    CHECK_FALSE(save_edit_map_to_file(platform, edit_path, newer, true));
    CHECK(get_file(edit_path) == encode(old_primary));
    CHECK(get_file(bak_path) == encode(old_backup));
    CHECK_FALSE(fs::exists(edit_path + ".tmp"));

    // Failed rename of the temp: it fails after the old primary was rotated
    // to .bak, so .bak holds that primary and still loads; no temp stays.
    platform.fail_stage = false;
    platform.fail_commit = true;
    CHECK_FALSE(save_edit_map_to_file(platform, edit_path, newer, true));
    CHECK_FALSE(fs::exists(edit_path));
    CHECK(get_file(bak_path) == encode(old_primary));
    CHECK_FALSE(fs::exists(edit_path + ".tmp"));
    EditMap after_failed_commit;
    CHECK(load_edit_map_from_file(platform, edit_path, after_failed_commit,
                                  BlockRegistry::get_instance()));
    CHECK(maps_equal(after_failed_commit, old_primary));

    farlands::install_platform(nullptr);
    purge(root);
}

TEST_CASE("edit map save: a normal save rotates the old primary to .bak") {
    BlockRegistry::get_instance().initialize_default_blocks();
    const fs::path root = fresh_root("rotate");
    const std::string edit_path = (root / "chunk_2_0_0.edit").string();
    const std::string bak_path = edit_path + ".bak";

    farlands::StdPlatform platform;
    const EditMap first = make_map(BlockIDs::STONE);
    const EditMap second = make_map(BlockIDs::SAND);

    CHECK(save_edit_map_to_file(platform, edit_path, first, true));
    CHECK(get_file(edit_path) == encode(first));
    CHECK_FALSE(fs::exists(bak_path)); // nothing to rotate yet

    CHECK(save_edit_map_to_file(platform, edit_path, second, true));
    CHECK(get_file(edit_path) == encode(second));
    CHECK(get_file(bak_path) == encode(first));

    // The normal load prefers the primary.
    EditMap loaded;
    CHECK(load_edit_map_from_file(platform, edit_path, loaded, BlockRegistry::get_instance()));
    CHECK(maps_equal(loaded, second));

    // A successful recovery rewrite keeps .bak: the backup is only rotated by
    // a normal save, never by the heal itself.
    put_file(edit_path, corrupt(encode(second)));
    EditMap healed;
    CHECK(load_edit_map_from_file(platform, edit_path, healed, BlockRegistry::get_instance()));
    CHECK(maps_equal(healed, first)); // the backup is the last good copy now
    CHECK(get_file(edit_path) == encode(first));
    CHECK(get_file(bak_path) == encode(first)); // the backup itself was not rotated

    purge(root);
}
