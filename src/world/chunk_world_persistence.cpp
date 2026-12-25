#include "world/chunk_world.hpp"
#include "core/base_types.hpp"
#include "core/edit_map.hpp"
#include "core/block_types.hpp"
#include "core/platform.hpp"

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace VoxelEngine {

namespace {

// All file access goes through the platform seam (core/platform.hpp): the Godot
// implementation resolves `user://`, the std one takes an OS path. The save layout is
// unchanged -- the engine's little-endian store order is written down explicitly.
constexpr const char* kChunksDir = "user://chunks";
constexpr const char* kWorldMetaPath = "user://chunks/world.meta";
constexpr const char* kInventoryPath = "user://chunks/inventory.bin";

void put_u32(std::vector<uint8_t>& out, uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) {
        out.push_back(static_cast<uint8_t>((value >> shift) & 0xFFu));
    }
}

void put_float(std::vector<uint8_t>& out, float value) {
    static_assert(sizeof(uint32_t) == sizeof(float), "float is not 32 bits");
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    put_u32(out, bits);
}

class ByteReader {
public:
    explicit ByteReader(const std::vector<uint8_t>& bytes)
        : data_(bytes.data()), size_(bytes.size()) {}
    bool read_u32(uint32_t& value) {
        if (size_ - pos_ < 4) return false;
        value = 0;
        for (int i = 0; i < 4; ++i) value |= static_cast<uint32_t>(data_[pos_ + i]) << (i * 8);
        pos_ += 4;
        return true;
    }
    bool read_float(float& value) {
        uint32_t bits = 0;
        if (!read_u32(bits)) return false;
        std::memcpy(&value, &bits, sizeof(value));
        return true;
    }
    bool skip_floats(int count) {
        for (int i = 0; i < count; ++i) {
            float ignored = 0.0f;
            if (!read_float(ignored)) return false;
        }
        return true;
    }
private:
    const uint8_t* data_;
    size_t size_;
    size_t pos_ = 0;
};

std::string edit_map_path(int32_t chunk_x, int32_t chunk_y, int32_t chunk_z) {
    return farlands::format("%s/chunk_%d_%d_%d.edit", kChunksDir, static_cast<int>(chunk_x),
                            static_cast<int>(chunk_y), static_cast<int>(chunk_z));
}

// Atomic, flushed, failure-reporting write shared by the metadata, inventory
// and edit-map files: promote an existing primary to .bak when asked, then
// temp -> flush -> rename (and parent-directory fsync on POSIX), logging and
// returning any stage that fails instead of dropping it.
[[nodiscard]] bool save_atomic_file(const char* path, const std::vector<uint8_t>& data,
                                    bool keep_backup = false) {
    farlands::Platform& platform = farlands::active_platform();
    if (!platform.create_directories(kChunksDir)) {
        farlands::active_log_sink()->write(
            farlands::LogLevel::kError,
            farlands::format("save: could not create %s", kChunksDir));
        return false;
    }
    if (keep_backup && platform.stat(path).exists) {
        const std::string backup = std::string(path) + ".bak";
        if (platform.stat(backup).exists && !platform.remove_file(backup)) {
            farlands::active_log_sink()->write(
                farlands::LogLevel::kError,
                farlands::format("save: could not remove backup: %s", backup.c_str()));
            return false;
        }
        if (!platform.rename_file(path, backup)) {
            farlands::active_log_sink()->write(
                farlands::LogLevel::kError,
                farlands::format("save: could not promote backup: %s", path));
            return false;
        }
    }
    if (!platform.atomic_write_bytes(path, data.data(), data.size())) {
        farlands::active_log_sink()->write(
            farlands::LogLevel::kError, farlands::format("save: write failed: %s", path));
        return false;
    }
    return true;
}

// godot::String's two name helpers, over std::string, so the edit-file scan reads
// the same names the same way it did before the platform took over the listing.
bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle.data(), 0, needle.size()) != std::string::npos;
}

std::string slice(const std::string& text, char separator, size_t index) {
    size_t start = 0;
    for (size_t i = 0; i < index; ++i) {
        const size_t next = text.find(separator, start);
        if (next == std::string::npos) return std::string();
        start = next + 1;
    }
    const size_t end = text.find(separator, start);
    return text.substr(start, end == std::string::npos ? std::string::npos : end - start);
}

// godot::String::to_int: an optional sign and leading digits, 0 when there are
// none (a chunk file whose name does not parse maps to chunk 0, which is what the
// old parser did too).
int32_t to_int(const std::string& text) {
    size_t i = 0;
    while (i < text.size() && (text[i] == ' ' || text[i] == '\t' || text[i] == '\n' ||
                               text[i] == '\r')) {
        ++i;
    }
    bool negative = false;
    if (i < text.size() && (text[i] == '+' || text[i] == '-')) {
        negative = text[i] == '-';
        ++i;
    }
    int64_t value = 0;
    bool any = false;
    while (i < text.size() && text[i] >= '0' && text[i] <= '9') {
        value = value * 10 + (text[i] - '0');
        ++i;
        any = true;
    }
    if (!any) return 0;
    return static_cast<int32_t>(negative ? -value : value);
}

} // namespace

void ChunkWorld::flush_dirty_chunks(bool wait_for_completion, double timeout_sec) {
    std::vector<uint64_t> keys;
    {
        std::lock_guard<std::mutex> lock(dirty_chunks_mutex);
        keys.assign(dirty_chunks.begin(), dirty_chunks.end());
    }

    if (!thread_pool) {
        // Defensive fallback (thread pool unavailable): synchronous save.
        for (uint64_t key : keys) {
            int32_t cx = 0, cy = 0, cz = 0;
            ChunkMap::decode_chunk_key(key, cx, cy, cz);
            save_chunk_to_disk(cx, cy, cz);
        }
        {
            std::lock_guard<std::mutex> lock(dirty_chunks_mutex);
            for (uint64_t key : keys) dirty_chunks.erase(key);
        }
        return;
    }

    for (uint64_t key : keys) {
        // Periodic flush: skip chunks already being written (they stay dirty and
        // get picked up next cycle). Quit flush: supersede instead so the very
        // latest state is what actually reaches disk before teardown.
        if (!wait_for_completion && is_save_in_flight(key)) {
            continue;
        }

        int32_t cx = 0, cy = 0, cz = 0;
        ChunkMap::decode_chunk_key(key, cx, cy, cz);

        // Deep-copy the edit map so the background writer never reads a half-mutated map.
        std::unique_ptr<EditMap> snapshot;
        {
            std::lock_guard<std::mutex> lock(edit_maps_mutex);
            auto it = chunk_edit_maps.find(key);
            if (it != chunk_edit_maps.end()) {
                snapshot = std::make_unique<EditMap>();
                snapshot->edits = it->second.edits; // Deep copy the unordered_map
            }
        }
        if (!snapshot || snapshot->empty()) {
            // No edits to save — this shouldn't happen since we only mark dirty when there are edits
            std::lock_guard<std::mutex> lock(dirty_chunks_mutex);
            dirty_chunks.erase(key);
            continue;
        }

        // Snapshot is taken: safe to clear the dirty flag immediately. Any later
        // edit re-marks it through the normal edit path.
        {
            std::lock_guard<std::mutex> lock(dirty_chunks_mutex);
            dirty_chunks.erase(key);
        }

        enqueue_edit_map_save(key, cx, cy, cz, std::move(snapshot));
    }

    if (wait_for_completion) {
        wait_for_saves(timeout_sec);
    }
}

void ChunkWorld::enqueue_edit_map_save(uint64_t key, int32_t cx, int32_t cy, int32_t cz,
                                      std::unique_ptr<EditMap> snapshot) {
    if (!thread_pool) return;
    const uint64_t epoch = async_epoch.load(std::memory_order_acquire);
    const uint64_t generation = next_save_generation.fetch_add(1, std::memory_order_acq_rel);
    {
        std::lock_guard<std::mutex> lock(saves_in_flight_mutex);
        // Overwrites any older in-flight task for this chunk -> it aborts at its
        // generation gate instead of clobbering this newer snapshot.
        saves_in_flight[key] = generation;
    }
    outstanding_saves.fetch_add(1, std::memory_order_acq_rel);
    thread_pool->fire_and_forget([this, key, cx, cy, cz,
                                  snapshot = std::move(snapshot), epoch, generation]() mutable {
        save_edit_map_snapshot(key, cx, cy, cz, std::move(snapshot), epoch, generation);
    }, PoolTaskClass::Save);
}

void ChunkWorld::save_edit_map_snapshot(uint64_t key, int32_t cx, int32_t cy, int32_t cz,
                                       std::unique_ptr<EditMap> snapshot,
                                       uint64_t epoch, uint64_t generation) {
    bool wrote = false;
    // Epoch gate: abort if the world was reset while we were queued, so stale
    // data never lands in a fresh world's chunk files.
    if (async_epoch.load(std::memory_order_acquire) == epoch && snapshot) {
        // file_access_mutex serializes all writes; the generation gate is checked
        // while holding it so a superseded task aborts instead of racing a newer one.
        std::lock_guard<std::mutex> lock(file_access_mutex);
        {
            std::lock_guard<std::mutex> ilock(saves_in_flight_mutex);
            auto it = saves_in_flight.find(key);
            wrote = (it != saves_in_flight.end() && it->second == generation);
        }
        if (wrote) {
            write_edit_map_file_locked(cx, cy, cz, *snapshot);
        }
    }
    {
        std::lock_guard<std::mutex> ilock(saves_in_flight_mutex);
        auto it = saves_in_flight.find(key);
        if (it != saves_in_flight.end() && it->second == generation) {
            saves_in_flight.erase(it);
        }
    }
    {
        std::lock_guard<std::mutex> lock(saves_cv_mutex);
        outstanding_saves.fetch_sub(1, std::memory_order_acq_rel);
        saves_cv.notify_all();
    }
}

bool ChunkWorld::is_save_in_flight(uint64_t key) const {
    std::lock_guard<std::mutex> lock(saves_in_flight_mutex);
    return saves_in_flight.find(key) != saves_in_flight.end();
}

void ChunkWorld::wait_for_saves(double timeout_sec) {
    std::unique_lock<std::mutex> lock(saves_cv_mutex);
    saves_cv.wait_for(lock, std::chrono::duration<double>(timeout_sec), [this]() {
        return outstanding_saves.load(std::memory_order_acquire) == 0;
    });
}

bool ChunkWorld::is_chunk_dirty(uint64_t key) const {
    std::lock_guard<std::mutex> lock(dirty_chunks_mutex);
    return dirty_chunks.find(key) != dirty_chunks.end();
}

void ChunkWorld::save_chunk_to_disk(int32_t chunk_x, int32_t chunk_y, int32_t chunk_z) {
    uint64_t key = chunk_map.get_chunk_key(chunk_x, chunk_y, chunk_z);
    
    std::lock_guard<std::mutex> lock(edit_maps_mutex);
    auto it = chunk_edit_maps.find(key);
    if (it != chunk_edit_maps.end()) {
        save_edit_map_to_disk(chunk_x, chunk_y, chunk_z, it->second);
    }
}

bool ChunkWorld::save_world_metadata(const TerrainParams& params) {
    std::vector<uint8_t> data;
    data.reserve(44);

    // Header: magic + version
    put_u32(data, 0x574F524C); // "WORL" magic
    put_u32(data, 3);          // metadata version (v3: dormant continentalness/ocean params removed)

    // Terrain params
    put_u32(data, static_cast<uint32_t>(params.seed));
    put_float(data, params.sea_level);
    put_u32(data, static_cast<uint32_t>(params.bedrock_height));
    put_float(data, params.cave_threshold);
    put_float(data, params.cave_scale);
    put_u32(data, static_cast<uint32_t>(params.subsurface_cover_depth));
    put_float(data, params.climate_temp_scale);
    put_float(data, params.climate_humidity_scale);
    put_float(data, params.biome_size);

    // Chunk save format version (for future compatibility)
    put_u32(data, 3); // current chunk format version

    std::lock_guard<std::mutex> lock(file_access_mutex);
    return save_atomic_file(kWorldMetaPath, data);
}

bool ChunkWorld::load_world_metadata(TerrainParams& out_params, int32_t& out_version) {
    std::lock_guard<std::mutex> lock(file_access_mutex);

    std::vector<uint8_t> data;
    if (!farlands::active_platform().read_bytes(kWorldMetaPath, data)) return false;
    ByteReader reader(data);

    // Header: magic + version
    uint32_t magic = 0;
    if (!reader.read_u32(magic) || magic != 0x574F524C) return false; // "WORL"
    uint32_t meta_version = 0;
    if (!reader.read_u32(meta_version) || meta_version < 1 || meta_version > 3) return false;

    // Terrain params
    uint32_t seed = 0;
    if (!reader.read_u32(seed)) return false;
    out_params.seed = static_cast<int32_t>(seed);
    if (!reader.read_float(out_params.sea_level)) return false;
    if (meta_version == 1) {
        // Skip old fields for backward compatibility
        if (!reader.skip_floats(3)) return false; // base_height, height_scale, mountain_scale
    }
    uint32_t bedrock_height = 0;
    if (!reader.read_u32(bedrock_height)) return false;
    out_params.bedrock_height = static_cast<int32_t>(bedrock_height);
    if (!reader.read_float(out_params.cave_threshold)) return false;
    if (!reader.read_float(out_params.cave_scale)) return false;
    if (meta_version <= 2) {
        // Dormant continentalness/ocean params, removed in metadata v3:
        // continentalness_scale, ocean_threshold, land_threshold, shelf_width,
        // shelf_depth, deep_ocean_depth, beach_width.
        if (!reader.skip_floats(7)) return false;
    }
    uint32_t subsurface_cover_depth = 0;
    if (!reader.read_u32(subsurface_cover_depth)) return false;
    out_params.subsurface_cover_depth = static_cast<int32_t>(subsurface_cover_depth);
    if (!reader.read_float(out_params.climate_temp_scale)) return false;
    if (!reader.read_float(out_params.climate_humidity_scale)) return false;
    if (!reader.read_float(out_params.biome_size)) return false;

    // Chunk save format version
    uint32_t version = 0;
    if (!reader.read_u32(version)) return false;
    out_version = static_cast<int32_t>(version);
    return true;
}

bool ChunkWorld::save_inventory(const Inventory& inventory) {
    // Pure INVE format encode (shared with tests)
    std::vector<uint8_t> data;
    serialize_inventory(inventory, data);

    std::lock_guard<std::mutex> lock(file_access_mutex);
    return save_atomic_file(kInventoryPath, data);
}

bool ChunkWorld::load_inventory(Inventory& inventory) {
    std::lock_guard<std::mutex> lock(file_access_mutex);

    std::vector<uint8_t> data;
    if (!farlands::active_platform().read_bytes(kInventoryPath, data)) return false;
    if (data.empty()) return false;

    // Pure INVE format decode (shared with tests)
    return deserialize_inventory(data.data(), data.size(), inventory);
}

bool ChunkWorld::world_metadata_exists() const {
    return farlands::active_platform().stat(kWorldMetaPath).exists;
}

// A world with no saved edits should not pay for the question once per chunk.
// The load path takes file_access_mutex - the same lock every chunk save takes -
// and probes two paths, which measured 0.48 ms of a 2.25 ms worker body on the
// RD 32 fill, all of it for files that do not exist. One directory listing per
// world answers it for every chunk after it.
//
// `.edit.bak` counts as a hit: a crash between the atomic renames leaves the
// backup as the only copy of the edits, and skipping the load would lose it.
bool ChunkWorld::edit_file_exists_on_disk(uint64_t key) {
    if (edit_scan_.load(std::memory_order_acquire) == 0) {
        std::lock_guard<std::mutex> lock(file_access_mutex);
        if (edit_scan_.load(std::memory_order_relaxed) == 0) {
            std::lock_guard<std::mutex> keys_lock(edit_keys_mutex);
            std::vector<std::string> names;
            if (farlands::active_platform().list_directory(kChunksDir, names)) {
                for (const std::string& name : names) {
                    if (!contains(name, ".edit") || name.rfind("chunk_", 0) != 0) continue;
                    // chunk_<x>_<y>_<z>.edit[.bak]: the tail after the last
                    // underscore still carries the extensions.
                    const std::string base = name.substr(6);
                    const std::string sx = slice(base, '_', 0);
                    const std::string sy = slice(base, '_', 1);
                    const std::string sz = slice(slice(base, '_', 2), '.', 0);
                    if (sz.empty()) continue;
                    edit_file_keys.insert(chunk_map.get_chunk_key(to_int(sx), to_int(sy), to_int(sz)));
                }
            }
            edit_scan_.store(edit_file_keys.empty() ? 1 : 2, std::memory_order_release);
            if (GenerationPathProfile::enabled()) {
                farlands::active_log_sink()->write(
                    farlands::LogLevel::kInfo,
                    farlands::format("gen edit scan: saved edit chunks %lld",
                                     static_cast<long long>(edit_file_keys.size())));
            }
        }
    }
    if (edit_scan_.load(std::memory_order_acquire) == 0) return false;
    std::lock_guard<std::mutex> keys_lock(edit_keys_mutex);
    return edit_file_keys.count(key) != 0;
}

bool ChunkWorld::load_edit_map_from_disk(int32_t chunk_x, int32_t chunk_y, int32_t chunk_z, EditMap& out_edit_map, const BlockRegistry& registry) {
    const std::string filename = edit_map_path(chunk_x, chunk_y, chunk_z);
    const std::string backup_filename = filename + ".bak";

    // Probe for the file BEFORE taking the global file lock. Every generated
    // chunk used to queue on file_access_mutex just to learn there is no edit
    // file, and that lock is held across every chunk save: 15 workers on one
    // mutex is the shape of the 0.48 ms this slice measured. Only a chunk that
    // HAS edits needs the lock, and the read re-checks under it, so a save that
    // lands between probe and lock is still read correctly.
    if (!farlands::active_platform().stat(filename).exists &&
        !farlands::active_platform().stat(backup_filename).exists) {
        return false;
    }

    std::lock_guard<std::mutex> lock(file_access_mutex);

    std::vector<uint8_t> primary;
    std::vector<uint8_t> backup;
    (void)farlands::active_platform().read_bytes(filename, primary);
    (void)farlands::active_platform().read_bytes(backup_filename, backup);

    if (primary.empty() && backup.empty()) {
        return false;
    }

    // Pure shared recovery decision (see core/edit_map.*): try .edit first, and
    // on a missing/corrupt .edit fall back to .bak (the snapshot saved before the
    // overwrite — this is what survives a crash between the two renames).
    EditMapRecovery recovery = recover_edit_map(primary, backup, out_edit_map, registry);
    if (recovery.recovered && recovery.used_backup) {
        // Self-heal the crash state: promote the recovered backup back into the
        // canonical .edit/.bak layout so the next load no longer trips over the
        // missing/corrupt primary and no longer depends on the backup.
        write_edit_map_file_locked(chunk_x, chunk_y, chunk_z, out_edit_map);
    }
    return recovery.recovered;
}

void ChunkWorld::save_edit_map_to_disk(int32_t chunk_x, int32_t chunk_y, int32_t chunk_z, const EditMap& edit_map) {
    std::lock_guard<std::mutex> lock(file_access_mutex);
    write_edit_map_file_locked(chunk_x, chunk_y, chunk_z, edit_map);
}

void ChunkWorld::write_edit_map_file_locked(int32_t chunk_x, int32_t chunk_y, int32_t chunk_z, const EditMap& edit_map) {
    const std::string filename = edit_map_path(chunk_x, chunk_y, chunk_z);
    farlands::Platform& platform = farlands::active_platform();

    // An empty edit map removes both copies instead of leaving an empty primary.
    if (edit_map.empty()) {
        const std::string backup_filename = filename + ".bak";
        for (const std::string& path : {filename, backup_filename}) {
            if (platform.stat(path).exists && !platform.remove_file(path)) {
                farlands::active_log_sink()->write(
                    farlands::LogLevel::kError,
                    farlands::format("save: could not remove %s", path.c_str()));
            }
        }
        return;
    }

    std::vector<uint8_t> data;
    serialize_edit_map(edit_map, data);
    (void)save_atomic_file(filename.c_str(), data, true);
}

} // namespace VoxelEngine
