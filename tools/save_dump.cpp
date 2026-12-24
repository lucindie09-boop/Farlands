// save_dump: a save directory as sorted, diff-friendly text.
//
// Engine-free on purpose: no Vulkan, no Godot, no link to the engine. Build it with a
// bare compiler and it prints the same lines for the same files, whatever wrote them:
//
//    g++ -std=c++17 -O2 tools/save_dump.cpp -o save_dump
//    ./save_dump <user dir>            # e.g. userdata/, or a copy the game or V1 wrote
//
// The lines are the digest `tools/save_cross_check.py` compares, and the format
// `tools/save_dump_format.hpp` documents and `tests/test_save_dump_format.cpp` pins:
//
//    save_dump 1
//    chunk_width 32
//    meta magic=WORL meta_version=3 seed=12345 sea_level=200 ...
//    inventory magic=INVE version=2 selected=0 crc=0x12345678 crc_ok=yes bytes=304
//    slot hotbar 0 id=4 count=64
//    chunk 0 -2 0 edits=21 version=1 crc=0x12345678 file_crc=0x12345678 crc_ok=yes bytes=96
//    edit 10 4 12 5
//    total chunks=1 edits=21 backups=0 settings=no
//
// Nothing here is a timestamp, a path or a raw-byte hash: the same world dumped on two
// machines, or from two writers that order their entries differently, prints the same
// bytes. A path is printed only in a `#` comment, which a comparison drops.
//
// `chunk_width` is the build knob the world was written with (32 by default, `scons
// CHUNK=`). It is printed because it is what turns the edit lines' local coordinates
// into world cells, and a caller that assumes 32 on a 64-wide save would compare the
// wrong cells.

#include "tools/save_dump_format.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

std::vector<uint8_t> read_all(const std::filesystem::path& path) {
    std::vector<uint8_t> bytes;
    std::ifstream input(path, std::ios::binary);
    if (!input) return bytes;
    input.seekg(0, std::ios::end);
    const std::streamoff size = input.tellg();
    input.seekg(0, std::ios::beg);
    if (size > 0) {
        bytes.resize(static_cast<size_t>(size));
        input.read(reinterpret_cast<char*>(bytes.data()), size);
        bytes.resize(static_cast<size_t>(input.gcount()));
    }
    return bytes;
}

struct ChunkFile {
    int32_t x = 0;
    int32_t y = 0;
    int32_t z = 0;
    std::string path;
};

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: save_dump <user dir> [--chunk-width N]\n");
        return 2;
    }
    const std::filesystem::path root(argv[1]);
    int32_t chunk_width = 32;
    for (int i = 2; i + 1 < argc; ++i) {
        if (std::strcmp(argv[i], "--chunk-width") == 0) {
            chunk_width = static_cast<int32_t>(std::atoi(argv[++i]));
            if (chunk_width <= 0) chunk_width = 32;
        }
    }
    std::error_code ec;
    if (!std::filesystem::is_directory(root, ec)) {
        std::fprintf(stderr, "save_dump: %s is not a directory\n", argv[1]);
        return 1;
    }
    const std::filesystem::path chunks = root / "chunks";

    std::printf("# %s\n", root.string().c_str());
    std::printf("save_dump 1\n");
    std::printf("chunk_width %d\n", chunk_width);

    const std::filesystem::path meta_path = chunks / "world.meta";
    std::printf("%s\n", save_dump::format_meta(read_all(meta_path)).c_str());

    const std::filesystem::path inventory_path = chunks / "inventory.bin";
    const std::vector<uint8_t> inventory_bytes = read_all(inventory_path);
    if (inventory_bytes.empty()) {
        std::printf("inventory error=missing bytes=0\n");
    } else {
        std::printf("%s\n", save_dump::format_inventory(inventory_bytes).c_str());
        std::printf("%s", save_dump::format_inventory_slots(inventory_bytes).c_str());
    }

    // The chunk files, sorted by their coordinates rather than by their names: the
    // listing order of a directory is not something any API promises.
    std::vector<ChunkFile> files;
    int32_t backups = 0;
    if (std::filesystem::is_directory(chunks, ec)) {
        for (const auto& entry : std::filesystem::directory_iterator(chunks, ec)) {
            const std::string name = entry.path().filename().string();
            const save_dump::ChunkName parsed = save_dump::parse_chunk_name(name);
            if (!parsed.matches) continue;
            if (parsed.backup) {
                ++backups;
                continue;
            }
            files.push_back(ChunkFile{parsed.x, parsed.y, parsed.z, entry.path().string()});
        }
    }
    std::sort(files.begin(), files.end(), [](const ChunkFile& a, const ChunkFile& b) {
        if (a.y != b.y) return a.y < b.y;
        if (a.z != b.z) return a.z < b.z;
        return a.x < b.x;
    });

    int64_t total_edits = 0;
    for (const ChunkFile& file : files) {
        const std::vector<uint8_t> bytes = read_all(file.path);
        std::printf("%s", save_dump::format_edit_file(file.x, file.y, file.z, bytes).c_str());
        const save_dump::EditFile parsed = save_dump::parse_edit_file(bytes);
        if (parsed.parsed) total_edits += static_cast<int64_t>(parsed.count);
    }

    const bool settings = std::filesystem::exists(root / "settings.cfg", ec);
    std::printf("total chunks=%zu edits=%lld backups=%d settings=%s\n", files.size(),
                static_cast<long long>(total_edits), backups, settings ? "yes" : "no");
    return 0;
}
