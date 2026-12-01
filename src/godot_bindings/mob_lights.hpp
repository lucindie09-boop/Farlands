#ifndef FARLANDS_GODOT_BINDINGS_MOB_LIGHTS_HPP
#define FARLANDS_GODOT_BINDINGS_MOB_LIGHTS_HPP

#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/plane.hpp>
#include <godot_cpp/variant/string_name.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <cstdint>
#include <vector>

// The moving entity lights: the torches carried by goblins, gathered from both
// hands every frame and handed to ChunkManager::set_entity_lights.
//
// Ported from scripts/mob_lights.gd (deleted once the port was proven). The node does
// not light the world itself; it keeps the crowd list and the carrier list,
// rejects carriers by their body sphere, then by each drawn hand's sphere, and
// sends the nearest MAX_ENTITY_LIGHTS pairs. All layout and timing rules are
// the script's: a 10 Hz carrier rescan, a 120 Hz gather, a negative
// process_priority so the cache exists before the bodies' own _process, and a
// push only when the positions or ids changed.
class MobLights : public godot::Node3D {
    GDCLASS(MobLights, godot::Node3D)

public:
    static constexpr int32_t kMaxEntityLights = 4;
    static constexpr double kEntityLightRadius = 7.0;
    static constexpr int32_t kGatherPriority = -10;
    static constexpr double kRescanSeconds = 0.1;
    static constexpr double kLightHz = 120.0;
    static constexpr double kHandReach = 2.0;

    MobLights() = default;

    void _ready() override;
    void _process(double delta) override;

    // The script's own methods, kept callable by name for probes and the
    // debug screen.
    void process_lights(double delta);
    void rebuild_bodies();
    void refresh_carriers();
    [[nodiscard]] bool light_in_frustum(const godot::Array& planes, const godot::Vector3& at,
                                       double radius) const;
    [[nodiscard]] int32_t hand_id(godot::Node3D* node, const godot::StringName& field,
                                  const godot::StringName& getter) const;
    void remember(const godot::PackedVector3Array& positions,
                  const godot::PackedInt32Array& ids);
    void send(const godot::PackedVector3Array& positions,
              const godot::PackedInt32Array& ids);

    [[nodiscard]] int64_t get_process_usec() const { return process_usec_; }
    [[nodiscard]] int64_t get_process_frames() const { return process_frames_; }
    [[nodiscard]] int64_t get_push_usec() const { return push_usec_; }
    [[nodiscard]] int64_t get_push_count() const { return push_count_; }
    [[nodiscard]] int32_t get_frustum_pass() const { return frustum_pass_; }
    [[nodiscard]] int32_t get_frustum_seen() const { return frustum_seen_; }
    [[nodiscard]] godot::PackedVector3Array get_last_positions() const {
        return last_positions_;
    }
    [[nodiscard]] godot::PackedInt32Array get_last_ids() const { return last_ids_; }
    [[nodiscard]] bool get_pushed() const { return pushed_; }

protected:
    static void _bind_methods();

private:
    void on_node_added(godot::Node* node);
    void on_node_removed(godot::Node* node);
    [[nodiscard]] godot::Node* chunk_manager() const;
    [[nodiscard]] bool light_in_frustum_planes(const std::vector<godot::Plane>& planes,
                                               const godot::Vector3& at, double radius) const;

    std::uint64_t chunk_id_ = 0;
    godot::PackedVector3Array last_positions_;
    godot::PackedInt32Array last_ids_;
    bool pushed_ = false;

    std::vector<std::uint64_t> body_ids_;
    bool bodies_valid_ = false;

    int64_t process_usec_ = 0;
    int64_t process_frames_ = 0;

    godot::PackedVector3Array positions_;
    godot::PackedInt32Array ids_;
    std::vector<godot::Plane> frustum_planes_;

    std::vector<std::uint64_t> carrier_ids_;
    std::vector<std::int32_t> carrier_main_;
    std::vector<std::int32_t> carrier_off_;

    double rescan_ = 0.0;
    double wait_ = 0.0;
    int64_t push_usec_ = 0;
    int64_t push_count_ = 0;
    int32_t frustum_pass_ = 0;
    int32_t frustum_seen_ = 0;
};

#endif // FARLANDS_GODOT_BINDINGS_MOB_LIGHTS_HPP
