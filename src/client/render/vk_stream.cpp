// V1's streaming half, as forwards onto the game session.
//
// Everything the run used to do through `StreamedWorld::Impl` now lives in
// `VoxelEngine::WorldSession` (src/world): the wiring order, the per-frame update,
// the save path and every report line are the session's own. What stays here is the
// Vulkan driver's part of the seam -- the block table load that must precede `start`,
// the camera-to-eye translation, the water material id, and the surface count the
// device interface does not carry.

#include "src/client/render/vk_stream.hpp"

#include "core/block_table.hpp"
#include "src/client/base/vk_platform.hpp"
#include "src/client/render/vk_render_device.hpp"

#include "core/base_types.hpp"

#include <cstdio>
#include <memory>
#include <string>

namespace vk1 {
namespace detail {

StreamedWorld::StreamedWorld()
    : owned_(std::make_unique<VoxelEngine::WorldSession>()), session_(owned_.get()) {}

StreamedWorld::~StreamedWorld() = default;

bool StreamedWorld::start(VulkanRenderDevice& device, int32_t render_distance,
                          std::string& why, int32_t region_size_xz,
                          int32_t lod0_min_distance,
                          int32_t far2_lod_distance, float far2_lod_detail_level) {
    owned_ = std::make_unique<VoxelEngine::WorldSession>();
    session_ = owned_.get();
    return attach(*owned_, device, render_distance, why, region_size_xz,
                  lod0_min_distance, far2_lod_distance, far2_lod_detail_level);
}

bool StreamedWorld::attach(VoxelEngine::WorldSession& world, VulkanRenderDevice& device,
                           int32_t render_distance, std::string& why,
                           int32_t region_size_xz, int32_t lod0_min_distance,
                           int32_t far2_lod_distance, float far2_lod_detail_level) {
    // The built-in table, the same fallback bootstrap the fixed-region build uses:
    // V1 has no .pck to read data/block_definitions.json from, and the world code
    // needs a registry before it can generate anything. The session builds its fluid
    // states out of whatever table this leaves loaded.
    VoxelEngine::load_block_table();
    owned_.reset();
    session_ = &world;
    device_ = &device;
    return session_->start(device, device.water_material(), render_distance, why,
                           region_size_xz, lod0_min_distance,
                           far2_lod_distance, far2_lod_detail_level);
}

void StreamedWorld::tick(const Camera& camera, double delta) {
    if (!session_) return;
    session_->tick(farlands::Vec3{camera.x, camera.y, camera.z}, delta);
}

bool StreamedWorld::busy() {
    return session_ && session_->busy();
}

VoxelEngine::StreamTotals StreamedWorld::totals() {
    VoxelEngine::StreamTotals out =
        session_ ? session_->totals() : VoxelEngine::StreamTotals{};
    out.surfaces = device_ != nullptr ? static_cast<int32_t>(device_->drawn_surfaces()) : 0;
    return out;
}

VoxelEngine::StreamBacklog StreamedWorld::backlog() {
    return session_ ? session_->backlog() : VoxelEngine::StreamBacklog{};
}

VoxelEngine::CollisionResolver& StreamedWorld::collision_resolver() {
    return session_->collision_resolver();
}

VoxelEngine::ChunkMap& StreamedWorld::chunk_map() {
    return session_->chunk_map();
}

VoxelEngine::BlockEditor& StreamedWorld::block_editor() {
    return session_->block_editor();
}

int32_t StreamedWorld::worker_count() const {
    return session_ ? session_->worker_count() : 0;
}

VoxelEngine::ThreadPool* StreamedWorld::thread_pool() {
    return session_ ? session_->thread_pool() : nullptr;
}

int32_t StreamedWorld::far_region_size_xz() const {
    return session_ ? session_->far_region_size_xz() : 0;
}

int32_t StreamedWorld::lod0_region_min_distance() const {
    return session_ ? session_->lod0_region_min_distance() : 0;
}

int64_t StreamedWorld::world_seed() const {
    return session_ ? session_->world_seed() : 0;
}

const char* StreamedWorld::biome_name_at(int32_t x, int32_t z) const {
    return session_ ? session_->biome_name_at(x, z) : "-";
}

void StreamedWorld::print_timings(const char* label) {
    if (session_) session_->print_timings(label);
}

void StreamedWorld::print_perf_window() {
    if (session_) session_->print_perf_window();
}

void StreamedWorld::print_region_cull(const float view_projection[16]) {
    if (session_) session_->print_region_cull(view_projection);
}

void StreamedWorld::print_summary() {
    if (session_) session_->print_summary();
}

void StreamedWorld::print_water() {
    if (session_) session_->print_water();
}

void StreamedWorld::print_block(int32_t x, int32_t y, int32_t z) {
    if (session_) session_->print_block(x, y, z);
}

bool StreamedWorld::load_inventory(VoxelEngine::Inventory& inventory) {
    return session_ && session_->load_inventory(inventory);
}

bool StreamedWorld::opened_save() const {
    return session_ && session_->opened_save();
}

void StreamedWorld::save_state(const VoxelEngine::Inventory& inventory) {
    if (!session_) return;
    const detail::VkPlatform* platform = detail::VkPlatform::installed();
    session_->save_state(inventory,
                         platform != nullptr ? platform->resolve("user://chunks").c_str()
                                             : "(no host)");
}

bool StreamedWorld::set_render_distance(int32_t chunks) {
    return session_ && session_->set_render_distance(chunks);
}

int32_t StreamedWorld::render_distance() const {
    return session_ ? session_->render_distance() : 0;
}

void StreamedWorld::set_world_bend(float amount) {
    if (session_) session_->set_world_bend(amount);
}

void StreamedWorld::set_smooth_lighting(bool on) {
    if (session_) session_->set_smooth_lighting(on);
}

void StreamedWorld::set_lod_distance(int32_t chunks) {
    if (session_) session_->set_lod_distance(chunks);
}

void StreamedWorld::set_lod_detail_level(float level) {
    if (session_) session_->set_lod_detail_level(level);
}

void StreamedWorld::set_far_lod_distance(int32_t chunks) {
    if (session_) session_->set_far_lod_distance(chunks);
}

void StreamedWorld::set_far_lod_detail_level(float level) {
    if (session_) session_->set_far_lod_detail_level(level);
}

void StreamedWorld::set_far2_lod_distance(int32_t chunks) {
    if (session_) session_->set_far2_lod_distance(chunks);
}

void StreamedWorld::set_far2_lod_detail_level(float level) {
    if (session_) session_->set_far2_lod_detail_level(level);
}

} // namespace detail
} // namespace vk1
