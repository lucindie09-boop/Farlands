#include "world/terrain_cache.hpp"

#include "world/terrain_cache_internal.hpp"

#include "core/platform.hpp"
#include "core/terrain_cache_manifest.hpp"

// Everything here goes through farlands::active_platform(): listings, sizes,
// removals, the manifest, and the pack reads. A pack is megabytes and the reader
// asks for one chunk at a time, which is what Platform::read_bytes_at exists for --
// the platform owns whatever handle it keeps open, and its freeze_file/thaw_file
// pair is the Windows replace path (a rename over an open pack fails there). No
// engine header is included here.
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace VoxelEngine {

namespace {

// The cache is disposable, and a second world doubles its size. Eviction only
// ever touches directories directly under user://chunks/cache.
constexpr uint64_t kTerrainCacheCapBytes = 512ull << 20;

bool terrain_cache_environment_enabled() {
    // Read once from the main thread during cache setup; nothing in this process
    // mutates the environment after startup.
    // NOLINTNEXTLINE(concurrency-mt-unsafe) - single main-thread setup read
    const char* raw = std::getenv("FARLANDS_TERRAIN_CACHE");
    if (raw == nullptr || raw[0] == '\0') return false;
    std::string value(raw);
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value == "1" || value == "true" || value == "on" || value == "yes";
}

// One chunk out of a pack, at an offset, without reloading it.
bool read_pack_bytes(const std::string& path, uint64_t offset, size_t size,
                     std::vector<uint8_t>& out) {
    return farlands::active_platform().read_bytes_at(path, offset, size, out);
}

// A pack is usable if it is there and is not a directory. The platform opens it on
// the first read, so this is the only "can it open" test the cache needs.
bool pack_present(const std::string& path) {
    const farlands::FileStat st = farlands::active_platform().stat(path);
    return st.exists && !st.is_dir;
}

bool read_data_file(const char* path, std::vector<uint8_t>& out) {
    out.clear();
    if (!farlands::active_platform().read_bytes(path, out)) return false;
    return !out.empty();
}

std::string key_directory(uint64_t key) {
    char text[32] = {};
    std::snprintf(text, sizeof(text), "%016llx", static_cast<unsigned long long>(key));
    return text;
}
uint64_t file_size_bytes(const std::string& path) {
    return farlands::active_platform().stat(path).size;
}

uint64_t directory_size(const std::string& path) {
    std::vector<std::string> files;
    if (!farlands::active_platform().list_directory(path, files)) return 0;
    uint64_t total = 0;
    for (const std::string& file : files) {
        std::string file_path = path;
        file_path += "/";
        file_path += file;
        total += file_size_bytes(file_path);
    }
    return total;
}

bool remove_world_cache(const std::string& path, const std::string& name) {
    std::vector<std::string> files;
    if (farlands::active_platform().list_directory(path, files)) {
        for (const std::string& file : files) {
            std::string file_path = path;
            file_path += "/";
            file_path += file;
            (void)farlands::active_platform().remove_file(file_path);
        }
    }
    return farlands::active_platform().remove_directory("user://chunks/cache/" + name);
}

// Least recently used world cache directories go first. The current world is
// never a candidate, and a directory without a cache.meta sorts oldest. A
// failed delete just means the cap may still be exceeded; it is a cache.
void enforce_cache_cap(const std::string& current_root, uint64_t current_bytes) {
    std::vector<std::string> names;
    if (!farlands::active_platform().list_directory("user://chunks/cache", names)) return;

    struct Candidate {
        std::string name;
        std::string path;
        uint64_t bytes = 0;
        uint64_t mtime = 0;
    };
    std::vector<Candidate> candidates;
    uint64_t total = current_bytes;

    for (const std::string& name : names) {
        Candidate candidate;
        candidate.name = name;
        candidate.path = "user://chunks/cache/" + candidate.name;
        if (candidate.path == current_root) continue;
        if (!farlands::active_platform().stat(candidate.path).is_dir) continue;
        candidate.bytes = directory_size(candidate.path);
        // The mtime of the manifest is the entry's age, and this ordering is the
        // whole point of the sweep. The platform reports it for both implementations
        // (the Godot one asks FileAccess::get_modified_time itself).
        candidate.mtime = static_cast<uint64_t>(
            farlands::active_platform().stat(candidate.path + "/cache.meta").mtime_unix);
        total += candidate.bytes;
        candidates.push_back(std::move(candidate));
    }
    if (total <= kTerrainCacheCapBytes) return;

    std::sort(candidates.begin(), candidates.end(),
              [](const Candidate& a, const Candidate& b) { return a.mtime < b.mtime; });
    for (const Candidate& candidate : candidates) {
        if (total <= kTerrainCacheCapBytes) break;
        if (!remove_world_cache(candidate.path, candidate.name)) continue;
        total -= std::min(total, candidate.bytes);
    }
}

} // namespace

bool terrain_cache_replace_pack_file(const std::string& path,
                                     const std::function<bool()>& replace) {
    if (!replace) return false;

    // The platform holds whatever read handle it keeps open for this pack: freeze
    // drops it, which is what lets Windows rename over the file at all. On success
    // it stays frozen, because the reader's in-RAM index still holds the old payload
    // offsets and a reopened handle could serve the wrong chunk; the next launch
    // reloads the new index. A failed replace thaws it, since the old bytes are still
    // the ones the offsets describe. Where nothing is held (the std platform, and
    // POSIX, whose open descriptor keeps the old file alive) both are no-ops.
#if defined(_WIN32)
    // Windows refuses the rename while another handle has the pack open, so the
    // platform's cached handle is dropped first. On POSIX the open descriptor keeps
    // the old inode alive and a reader keeps seeing the bytes its offsets describe,
    // so nothing is dropped there -- closing would only make a later merge read fail.
    farlands::active_platform().freeze_file(path);
#endif
    const bool replaced = replace();
    if (!replaced) {
        farlands::active_platform().thaw_file(path);
    }
    return replaced;
}

bool TerrainCache::ensure_open(const TerrainParams& params) {
    const uint64_t params_key = terrain_cache_key(params, {}, {}, {}, {});
    if (attempted_ && attempted_params_key_ == params_key) return reader_.is_open();

    close();
    attempted_ = true;
    attempted_params_key_ = params_key;
    env_enabled_ = terrain_cache_environment_enabled();
    if (!env_enabled_) return false;

    std::vector<uint8_t> terrain_config;
    std::vector<uint8_t> biomes;
    std::vector<uint8_t> vegetation;
    std::vector<uint8_t> block_definitions;
    if (!read_data_file("res://data/terrain_config.json", terrain_config) ||
        !read_data_file("res://data/biomes.json", biomes) ||
        !read_data_file("res://data/vegetation.json", vegetation) ||
        !read_data_file("res://data/block_definitions.json", block_definitions)) {
        return false;
    }

    key_ = terrain_cache_key(params, terrain_config, biomes, vegetation,
                             block_definitions);
    root_ = "user://chunks/cache/" + key_directory(key_);
    (void)farlands::active_platform().create_directories(root_);

    std::vector<std::string> names;
    if (!farlands::active_platform().list_directory(root_, names)) {
        key_ = 0;
        root_.clear();
        return false;
    }

    // `cache.meta` is authoritative about what is complete; a pack published
    // after it (a crash, or a reset that stopped the writer mid-publish) is
    // adopted here instead of invalidating the whole directory. Orphan `.tmp`
    // files from an interrupted write are removed for the same reason.
    std::vector<std::string> pack_paths;
    std::unordered_set<uint64_t> pack_regions;
    std::unordered_map<uint64_t, uint64_t> pack_bytes;
    uint64_t total_bytes = 0;
    for (const std::string& filename : names) {
        if (filename.size() >= 4 && filename.compare(filename.size() - 4, 4, ".tmp") == 0) {
            std::string stale_path = root_;
            stale_path += "/";
            stale_path += filename;
            (void)farlands::active_platform().remove_file(stale_path);
            continue;
        }
        int32_t region_x = 0;
        int32_t region_z = 0;
        if (!parse_terrain_cache_pack_filename(filename, region_x, region_z)) continue;
        const std::string path = root_ + "/" + filename;
        const uint64_t bytes = file_size_bytes(path);
        pack_paths.push_back(path);
        const uint64_t region_key = terrain_cache_region_key(region_x, region_z);
        pack_regions.insert(region_key);
        pack_bytes[region_key] = bytes;
        total_bytes += bytes;
    }
    std::sort(pack_paths.begin(), pack_paths.end());
    // A pack that cannot be opened makes the whole cache unusable (a missing region
    // would read as empty world). The platform opens on first read, so presence is
    // the test here.
    for (const std::string& path : pack_paths) {
        if (!pack_present(path)) {
            key_ = 0;
            root_.clear();
            return false;
        }
    }

    bool manifest_ok = false;
    uint64_t created_unix = static_cast<uint64_t>(std::time(nullptr));
    {
        std::vector<uint8_t> manifest_bytes;
        const std::string manifest_path = terrain_cache_manifest_path(root_);
        if (farlands::active_platform().read_bytes(manifest_path, manifest_bytes) &&
            manifest_bytes.size() == kTerrainCacheManifestSize) {
            TerrainCacheManifest manifest;
            if (decode_terrain_cache_manifest(manifest_bytes.data(),
                                              manifest_bytes.size(), manifest) &&
                manifest.key == key_ && manifest.pack_count == pack_paths.size() &&
                manifest.total_bytes == total_bytes) {
                manifest_ok = true;
                created_unix = manifest.created_unix;
            }
        }
    }

    auto state = std::make_shared<TerrainCacheWriterState>();
    state->root = root_;
    state->key = key_;
    state->created_unix = created_unix;
    state->packs = std::move(pack_regions);
    state->pack_bytes = std::move(pack_bytes);
    writer_ = state;
    if (!manifest_ok) terrain_cache_publish_manifest(state);

    enforce_cache_cap(root_, total_bytes);

    return reader_.open(root_, key_, pack_paths, read_pack_bytes);
}

void TerrainCache::close() {
    if (writer_) {
        writer_->stop.store(true, std::memory_order_release);
        writer_.reset();
    }
    reader_.close();
    reader_.reset_stats();
    // No handles to drop: they belong to the platform, which keeps them for the
    // process. A closed cache simply stops asking.
    key_ = 0;
    root_.clear();
    attempted_ = false;
    attempted_params_key_ = 0;
    env_enabled_ = false;
}

} // namespace VoxelEngine
