// The world API: block reads and writes, the camera ray, selection boxes, voxel
// collision, path requests and their polling, plus the editor-scenario calls that
// touch the rendering server directly. Kept apart from godot_bindings/chunk_manager.cpp
// (the node's lifecycle and its bindings) so the GDScript-facing world surface is one
// file to read.

#include "godot_bindings/chunk_manager.hpp"
#include "fluids/generated_water_wake.hpp"

#include "godot_bindings/cached_node.hpp"
#include "godot_bindings/mob_body.hpp"
#include "core/light_packing.hpp"
#include "core/item_registry.hpp"
#include "debug/crash_dump.hpp"
#include "engine/voxel_engine_controller.hpp"
#include "mesh/mesh_builder_types.hpp"
#include "pathfinding/nav_field_service.hpp"
#include "pathfinding/path_service.hpp"
#include "render/entity_lights.hpp"
#include "render/multimesh_instance_layout.hpp"
#include "godot_bindings/render_device_godot.hpp"
#include "world/block_editor.hpp"
#include "godot_bindings/convert.hpp"

#include <godot_cpp/core/object.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector4.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace {

// One mapping from the editor's ray result to the dictionary GDScript reads, for both rays: the
// result is core Vec3, and this is the one place it becomes the engine's Vector3.
namespace cv = VoxelEngine::convert;
godot::Dictionary ray_to_dictionary(const VoxelEngine::RaycastResult& rr) {
    godot::Dictionary result;
    if (!rr.success) return result;
    result["success"] = true;
    result["position"] = cv::to_godot(rr.position);
    result["place_position"] = cv::to_godot(rr.place_position);
    result["block_id"] = rr.block_id;
    result["hit_normal"] = cv::to_godot(rr.hit_normal);
    result["hit_point"] = cv::to_godot(rr.hit_point);
    return result;
}

} // namespace

using namespace godot;
using namespace VoxelEngine;

void ChunkManager::set_chunk_scenario(int32_t chunk_x, int32_t chunk_y, int32_t chunk_z) {
    ChunkRenderData* render_data = controller->get_chunk_world().get_chunk_render_data(chunk_x, chunk_y, chunk_z);
    if (!render_data) return;
    if (!render_data->instance().is_valid()) return;
    Node3D* owner3d = Object::cast_to<Node3D>(this);
    Ref<World3D> world = owner3d ? owner3d->get_world_3d() : Ref<World3D>();
    if (!world.is_valid()) {
        if (is_inside_tree()) {
            call_deferred("set_chunk_scenario", chunk_x, chunk_y, chunk_z);
        }
        return;
    }
    // The device owns scenario membership: pointing it at this world re-points it.
    auto* device = static_cast<GodotRenderDevice*>(render::installed_device());
    if (device == nullptr) return;
    device->set_scenario(world->get_scenario());
    device->set_drawable_visible(render_data->instance(), true);
}

void ChunkManager::clear_editor_chunks() {
    controller->clear_editor_chunks();
}

void ChunkManager::set_editor_enabled(bool enabled) {
    controller->set_editor_enabled(enabled);
    if (ready_for_auto_update && enabled && controller->get_auto_update()) {
        update_chunks();
    }
}
bool ChunkManager::get_editor_enabled() const { return controller->get_editor_enabled(); }

void ChunkManager::set_editor_render_distance(int32_t distance) { controller->set_editor_render_distance(distance); }
int32_t ChunkManager::get_editor_render_distance() const { return controller->get_editor_render_distance(); }

Dictionary ChunkManager::raycast_from_camera(double max_distance) {
    Dictionary result;
    result["success"] = false;

    if (player_path.is_empty()) return result;
    Node* player_node = get_node_or_null(player_path);
    if (!player_node) return result;
    Node3D* player = Object::cast_to<Node3D>(player_node);
    if (!player) return result;

    // vanilla targets blocks from the player's EYE along the LOOK direction
    // (eye-origin ray trace along the look direction), never from the camera:
    // the third-person camera sits 4 blocks back, so a camera-based ray
    // diverges from the eye-ray and flips which block is targeted at close
    // range. Ask the PlayerController for the eye ray; fall back to the camera
    // for scenes without one (e.g. the editor).
    Vector3 ray_origin;
    Vector3 ray_dir;
    bool have_eye_ray = false;
    if (player->has_method("get_aim_origin") && player->has_method("get_aim_direction")) {
        const Variant origin_v = player->call("get_aim_origin");
        const Variant dir_v = player->call("get_aim_direction");
        if (origin_v.get_type() == Variant::VECTOR3 && dir_v.get_type() == Variant::VECTOR3) {
            ray_origin = origin_v;
            ray_dir = dir_v;
            have_eye_ray = true;
        }
    }
    if (!have_eye_ray) {
        Camera3D* camera = resolve_cached<Camera3D>(cached_camera_id);
        if (!camera) {
            camera = Object::cast_to<Camera3D>(player->get_node_or_null(NodePath("Camera3D")));
            if (camera) cache_object(cached_camera_id, camera);
        }
        if (!camera) return result;
        ray_origin = camera->get_global_position();
        ray_dir = -camera->get_global_transform().basis.get_column(2).normalized();
    }

    return ray_to_dictionary(controller->get_block_editor().raycast_from_ray(
        cv::to_farlands(ray_origin), cv::to_farlands(ray_dir), max_distance));
}

// A block ray from anywhere, in any direction: the mobs' line of sight. It asks nothing of a
// camera or a player -- the camera form above is the player's aim, which has to come from the
// eye -- and it is the same raycast the editor's own picking and punching use, so a body that
// "sees" what this ray misses would be seeing through a different world.
godot::Dictionary ChunkManager::raycast(godot::Vector3 origin, godot::Vector3 direction,
                                        double max_distance) {
    return ray_to_dictionary(controller->get_block_editor().raycast_from_ray(
        cv::to_farlands(origin), cv::to_farlands(direction), max_distance));
}

void ChunkManager::set_block(int32_t world_x, int32_t world_y, int32_t world_z, int block_id) {
    controller->set_block_world(world_x, world_y, world_z, block_id);
}

void ChunkManager::set_water_wake_radius(int radius) {
    VoxelEngine::fluids::set_water_wake_radius_override(radius < 0 ? 0 : radius);
}

int ChunkManager::get_block(int32_t world_x, int32_t world_y, int32_t world_z) {
    return controller->get_block_world(world_x, world_y, world_z);
}

String ChunkManager::get_block_name(int block_id) {
    const auto& block = BlockRegistry::get_instance().get_block(static_cast<BlockID>(block_id));
    return String(block.name);
}

Vector4 ChunkManager::get_light_at(int32_t world_x, int32_t world_y, int32_t world_z) {
    // Mapped through kBlockBrightness HERE rather than in the item shader: that
    // is the one curve the mesher bakes into every terrain vertex, so an item
    // lit through it matches the blocks around it exactly, with no second copy
    // of the curve to drift out of step.
    const uint16_t light = controller->get_light_world(world_x, world_y, world_z);
    return Vector4(
        kBlockBrightness[unpack_r(light)],
        kBlockBrightness[unpack_g(light)],
        kBlockBrightness[unpack_b(light)],
        kBlockBrightness[unpack_sky(light)]);
}

void ChunkManager::apply_item_lighting(const Ref<ShaderMaterial>& material) {
    controller->get_environment_controller().apply_item_shader_lighting(material);
}

// The moving entity lights the world draws -- a goblin's offhand torch is the only one
// today -- resolved from item ids and a world position each. The resolution lives here so
// the shaders never see an id: the item's own `light` entry is the single source of truth
// for its level and colour (ItemRegistry owns items.json), and an item the registry does
// not know, or one that lights nothing, contributes no light rather than a black one. The
// list is clamped to the shaders' own array (render/entity_lights.hpp), and the set goes
// through the environment controller directly -- the same shortcut apply_item_lighting
// above takes, because that is the object which caches it for every material.
void ChunkManager::set_entity_lights(const PackedVector3Array& positions, const PackedInt32Array& item_ids) {
    std::array<EntityLight, kMaxEntityLights> lights{};
    const int64_t asked = std::min(positions.size(), item_ids.size());
    int32_t count = 0;
    for (int64_t i = 0; i < asked && count < kMaxEntityLights; ++i) {
        const ItemLight* light = ItemRegistry::get_instance().get_item_light(
            static_cast<BlockID>(item_ids[i]));
        if (light == nullptr || light->level <= 0) continue;
        const Vector3 at = positions[i];
        lights[static_cast<std::size_t>(count)] = pack_entity_light(
            at.x, at.y, at.z, light->level, light->r, light->g, light->b);
        ++count;
    }
    controller->get_environment_controller().set_entity_lights(lights, count);
}

Color ChunkManager::get_body_sky_warmth() {
    return controller->get_environment_controller().get_body_sky_warmth();
}

#ifdef DEBUG_ENABLED
void ChunkManager::debug_crash_for_test() {
    // Deliberately ignored: false means the harness was not armed, which is not
    // worth a warning in the debug build it only exists in.
    (void)debug::crash_for_test();
}

bool ChunkManager::debug_multimesh_layout_ok() {
    // The startup check again, on demand, so a probe can hold it to the engine without
    // needing a crash or a scene. Answers true in a run with no renderer, where there
    // is nothing to compare.
    std::string report;
    const bool ok = render::verify_multimesh_instance_layout(report);
    if (!ok) ERR_PRINT(String(report.c_str()));
    return ok;
}
#endif

namespace {

// A neighbour for a shape claim, read through the locking accessor: the outline
// runs outside any map lock, so this must not use a _fast variant.
struct OutlineShapeContext {
    ChunkManager* manager;
    int32_t x;
    int32_t y;
    int32_t z;
};

BlockID outline_shape_neighbor(void* ctx, ShapeFace face) {
    const OutlineShapeContext& c = *static_cast<OutlineShapeContext*>(ctx);
    switch (face) {
        case ShapeFace::Top:    return static_cast<BlockID>(c.manager->get_block(c.x, c.y + 1, c.z));
        case ShapeFace::Bottom: return static_cast<BlockID>(c.manager->get_block(c.x, c.y - 1, c.z));
        case ShapeFace::Right:  return static_cast<BlockID>(c.manager->get_block(c.x + 1, c.y, c.z));
        case ShapeFace::Left:   return static_cast<BlockID>(c.manager->get_block(c.x - 1, c.y, c.z));
        case ShapeFace::Front:  return static_cast<BlockID>(c.manager->get_block(c.x, c.y, c.z + 1));
        case ShapeFace::Back:   break;
    }
    return static_cast<BlockID>(c.manager->get_block(c.x, c.y, c.z - 1));
}

Array boxes_to_array(const ShapeBoxes& boxes) {
    Array result;
    for (uint8_t i = 0; i < boxes.count(); ++i) {
        const BlockAABB& b = boxes[i];
        PackedFloat32Array box;
        box.push_back(b.min[0]); box.push_back(b.min[1]); box.push_back(b.min[2]);
        box.push_back(b.max[0]); box.push_back(b.max[1]); box.push_back(b.max[2]);
        result.push_back(box);
    }
    return result;
}

} // namespace

Array ChunkManager::get_selection_boxes(int block_id) {
    Array result;
    const BlockType& bt = BlockRegistry::get_instance().get_block(static_cast<BlockID>(block_id));
    if (bt.selection_boxes.empty()) {
        // Default full cube
        PackedFloat32Array box;
        box.push_back(0.0f); box.push_back(0.0f); box.push_back(0.0f);
        box.push_back(1.0f); box.push_back(1.0f); box.push_back(1.0f);
        result.push_back(box);
    } else {
        for (const auto& b : bt.selection_boxes) {
            PackedFloat32Array box;
            box.push_back(b.min[0]); box.push_back(b.min[1]); box.push_back(b.min[2]);
            box.push_back(b.max[0]); box.push_back(b.max[1]); box.push_back(b.max[2]);
            result.push_back(box);
        }
    }
    return result;
}

Array ChunkManager::get_selection_boxes_at(int block_id, int32_t world_x, int32_t world_y,
                                          int32_t world_z) {
    const BlockType& bt = BlockRegistry::get_instance().get_block(static_cast<BlockID>(block_id));
    // No parts: the shape does not depend on the world, so the static list is it.
    if (bt.parts.empty()) return get_selection_boxes(block_id);

    OutlineShapeContext ctx{this, world_x, world_y, world_z};
    ShapeBoxes boxes;
    resolve_shape_boxes(bt, BlockRegistry::get_instance(),
                        ShapeNeighborFn{&outline_shape_neighbor, &ctx}, ShapeBoxKind::Selection,
                        boxes);

    Array result = boxes_to_array(boxes);
    if (result.is_empty()) {
        // Every part was claimed away (a connectable shape with nothing to
        // connect to and no unconditional geometry) — outline the cell itself
        // rather than nothing, so the block is still targetable.
        PackedFloat32Array box;
        box.push_back(0.0f); box.push_back(0.0f); box.push_back(0.0f);
        box.push_back(1.0f); box.push_back(1.0f); box.push_back(1.0f);
        result.push_back(box);
    }
    return result;
}

int64_t ChunkManager::request_path(const Vector3& from, const Vector3& to, int32_t max_expansions,
                                   double max_ms, float body_height) {
    if (!controller) return 0;
    ThreadPool* pool = controller->get_thread_pool();
    if (pool == nullptr) return 0;
    if (!path_service) {
        path_service = std::make_unique<nav::PathService>(
            controller->get_chunk_world().get_chunk_map());
    }
    // Positions arrive as continuous feet coordinates; the planner works in
    // whole cells and re-anchors both ends onto their column's surface.
    const nav::NavNode start{static_cast<int32_t>(std::floor(from.x)),
                             static_cast<int32_t>(std::floor(from.y)),
                             static_cast<int32_t>(std::floor(from.z))};
    const nav::NavNode goal{static_cast<int32_t>(std::floor(to.x)),
                            static_cast<int32_t>(std::floor(to.y)),
                            static_cast<int32_t>(std::floor(to.z))};
    // The pool is passed in per call: clear_editor_chunks() tears the engine's
    // pool down and builds a new one, so a service holding a reference would
    // queue into freed memory after a runtime reset.
    return static_cast<int64_t>(
        path_service->submit(*pool, start, goal, max_expansions, max_ms, body_height));
}

Array ChunkManager::poll_paths() {
    Array out;
    if (!path_service) return out;
    for (const nav::PathResult& result : path_service->poll()) {
        Dictionary entry;
        entry["id"] = static_cast<int64_t>(result.id);
        entry["found"] = result.found;
        entry["truncated"] = result.truncated;
        entry["budget_exhausted"] = result.budget_exhausted;
        entry["time_exhausted"] = result.time_exhausted;
        entry["error"] = String(result.error.c_str());
        entry["ms"] = result.search_ms;
        entry["expansions"] = static_cast<int64_t>(result.stats.expansions);
        entry["columns"] = static_cast<int64_t>(result.stats.columns_resolved);
        // World-view cost: cells classified and the shard locks taken for them.
        entry["cells"] = static_cast<int64_t>(result.cells_read);
        entry["locks"] = static_cast<int64_t>(result.lock_acquisitions);
        // Block cells, not centres — the caller places an overlay cube per cell.
        PackedVector3Array nodes;
        nodes.resize(static_cast<int64_t>(result.nodes.size()));
        for (size_t i = 0; i < result.nodes.size(); ++i) {
            nodes.set(static_cast<int64_t>(i),
                      Vector3(static_cast<real_t>(result.nodes[i].x),
                              static_cast<real_t>(result.nodes[i].y),
                              static_cast<real_t>(result.nodes[i].z)));
        }
        PackedVector3Array waypoints;
        waypoints.resize(static_cast<int64_t>(result.waypoints.size()));
        for (size_t i = 0; i < result.waypoints.size(); ++i) {
            waypoints.set(static_cast<int64_t>(i),
                          Vector3(static_cast<real_t>(result.waypoints[i].x),
                                  static_cast<real_t>(result.waypoints[i].y),
                                  static_cast<real_t>(result.waypoints[i].z)));
        }
        entry["nodes"] = nodes;
        entry["waypoints"] = waypoints;
        out.append(entry);
    }
    return out;
}

int32_t ChunkManager::get_pending_paths() const {
    return path_service ? static_cast<int32_t>(path_service->pending()) : 0;
}

Dictionary ChunkManager::get_path_stats() const {
    Dictionary out;
    if (!path_service) return out;
    const nav::PathService::Stats stats = path_service->get_stats();
    out["in_flight"] = static_cast<int64_t>(stats.in_flight);
    out["max_in_flight"] = static_cast<int64_t>(stats.max_in_flight);
    out["rejected"] = static_cast<int64_t>(stats.rejected);
    out["finished"] = static_cast<int64_t>(stats.finished);
    return out;
}

PackedVector3Array ChunkManager::flow_route(const Vector3& goal, const Vector3& from,
                                            int32_t count, float body_height) {
    PackedVector3Array out;
    if (!controller) return out;
    ThreadPool* pool = controller->get_thread_pool();
    if (pool == nullptr) return out;
    if (!field_service) {
        field_service = std::make_unique<nav::NavFieldService>(
            controller->get_chunk_world().get_chunk_map());
    }
    // Both ends are feet positions, floored to the cell that contains them exactly as
    // request_path does — the field is keyed by feet cells, so a fractional coordinate must land
    // on the body's own node rather than on a neighbour.
    const nav::NavNode goal_node{static_cast<int32_t>(std::floor(goal.x)),
                                 static_cast<int32_t>(std::floor(goal.y)),
                                 static_cast<int32_t>(std::floor(goal.z))};
    const nav::NavNode from_node{static_cast<int32_t>(std::floor(from.x)),
                                 static_cast<int32_t>(std::floor(from.y)),
                                 static_cast<int32_t>(std::floor(from.z))};
    const std::vector<nav::NavNode> cells =
        field_service->route(*pool, from_node, goal_node, count, body_height);
    out.resize(static_cast<int64_t>(cells.size()));
    for (size_t i = 0; i < cells.size(); ++i) {
        out.set(static_cast<int64_t>(i),
                Vector3(static_cast<real_t>(cells[i].x), static_cast<real_t>(cells[i].y),
                        static_cast<real_t>(cells[i].z)));
    }
    return out;
}

Dictionary ChunkManager::get_flow_stats() const {
    Dictionary out;
    if (!field_service) return out;
    const nav::NavFieldService::Stats stats = field_service->get_stats();
    out["builds"] = static_cast<int64_t>(stats.builds);
    out["wants"] = static_cast<int64_t>(stats.wants);
    out["max_wants"] = static_cast<int64_t>(stats.max_wants);
    out["nodes"] = static_cast<int64_t>(stats.nodes);
    out["ready"] = stats.ready;
    out["building"] = stats.building;
    out["age_ms"] = stats.age_ms;
    return out;
}

Ref<MobBody> ChunkManager::make_mob_body() {
    Ref<MobBody> body;
    body.instantiate();
    // The resolver is the controller's own, so the body moves through exactly the
    // collision the player does. Without a controller the body still exists -- it can be
    // shoved and read -- it just cannot move through a world.
    if (controller) {
        body->set_resolver(&controller->get_collision_resolver());
    }
    return body;
}

Dictionary ChunkManager::resolve_voxel_collision(const godot::Vector3& position, const godot::Vector3& motion, const godot::Vector3& size) {
    auto result = controller->resolve_voxel_collision(position, motion, size);
    Dictionary dict;
    dict["position"] = convert::to_godot(result.position);  // core Vec3 -> GDScript's
    dict["collided_x"] = result.collided_x;
    dict["collided_y"] = result.collided_y;
    dict["collided_z"] = result.collided_z;
    dict["on_floor"] = result.on_floor;
    return dict;
}

Array ChunkManager::contacts_for_points(const godot::PackedVector3Array& points, float radius) {
    Array out;
    if (points.is_empty()) return out;
    std::vector<farlands::Vec3> flat;  // core vectors: the resolver takes no engine type
    flat.reserve(static_cast<size_t>(points.size()));
    for (int64_t i = 0; i < points.size(); ++i) flat.push_back(convert::to_farlands(points[i]));
    const auto contacts = controller->get_collision_resolver().contacts_for_points(
        flat.data(), flat.size(), radius);
    for (const auto& c : contacts) {
        Dictionary contact;
        contact["point"] = convert::to_godot(c.point);
        contact["normal"] = convert::to_godot(c.normal);
        contact["depth"] = c.depth;
        out.push_back(contact);
    }
    return out;
}

Dictionary ChunkManager::turned_boxes_contact(const godot::Vector3& centre,
                                             const godot::PackedVector3Array& offsets,
                                             const godot::PackedVector3Array& halves,
                                             const godot::Basis& basis) {
    std::vector<farlands::Vec3> off;
    std::vector<farlands::Vec3> hal;
    const int64_t n = std::min(offsets.size(), halves.size());
    off.reserve(static_cast<size_t>(n));
    hal.reserve(static_cast<size_t>(n));
    for (int64_t i = 0; i < n; ++i) {
        off.push_back(convert::to_farlands(offsets[i]));
        hal.push_back(convert::to_farlands(halves[i]));
    }
    const auto contact = controller->get_collision_resolver().turned_boxes_contact(
        convert::to_farlands(centre), off, hal, convert::to_farlands(basis));
    Dictionary out;
    out["into"] = contact.into;
    out["normal"] = convert::to_godot(contact.normal);
    out["depth"] = contact.depth;
    return out;
}

VoxelEngine::CollisionResolver* ChunkManager::get_collision_resolver() {
    return &controller->get_collision_resolver();
}
