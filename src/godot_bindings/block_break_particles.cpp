// The native break chips: one short CPUParticles3D burst per broken block, wearing
// the block's own side texture and the cell's own light.

#include "godot_bindings/block_break_particles.hpp"
#include "godot_bindings/variant_util.hpp"

#include "godot_bindings/block_textures.hpp"

#include <godot_cpp/classes/cpu_particles3d.hpp>
#include <godot_cpp/classes/geometry_instance3d.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/callable.hpp>
#include <godot_cpp/variant/utility_functions.hpp>
#include <godot_cpp/variant/vector4.hpp>

using namespace godot;

BlockBreakParticles::BlockBreakParticles() {
    ResourceLoader* loader = ResourceLoader::get_singleton();
    chip_shader_ = loader->load("res://assets/shaders/item_shader.gdshader");

    chip_mesh_.instantiate();
    chip_mesh_->set_size(Vector3(1, 1, 1) * kChipSize);

    // Shrink out of sight rather than blinking: at this size a hard pop is the one
    // thing the eye catches, and an opaque chip needs no alpha blend to fade.
    shrink_curve_.instantiate();
    shrink_curve_->add_point(Vector2(0.0, 1.0));
    shrink_curve_->add_point(Vector2(0.7, 1.0));
    shrink_curve_->add_point(Vector2(1.0, 0.05));
}

void BlockBreakParticles::_bind_methods() {
    ClassDB::bind_method(D_METHOD("burst", "block_id", "block"), &BlockBreakParticles::burst);
    ClassDB::bind_method(D_METHOD("_on_block_broken", "block_id", "block"),
                         &BlockBreakParticles::on_block_broken);
    ClassDB::bind_method(D_METHOD("_on_burst_finished", "chips"),
                         &BlockBreakParticles::on_burst_finished);
    ClassDB::bind_method(D_METHOD("_material_for", "block_id"), &BlockBreakParticles::material_for);
    ClassDB::bind_method(D_METHOD("get_burst_count"), &BlockBreakParticles::get_burst_count);
}

void BlockBreakParticles::_ready() {
    player_ = get_node_or_null("/root/Main/Player");
    chunk_manager_ = get_node_or_null("/root/Main/ChunkManager");

    // The player may not be up yet on a scene reload; the signal is the whole reason
    // this node exists, so a missing one is reported rather than swallowed.
    if (player_ != nullptr && player_->has_signal("block_broken")) {
        player_->connect("block_broken", Callable(this, "_on_block_broken"));
    } else {
        UtilityFunctions::push_warning(
            String("BlockBreakParticles: no Player.block_broken signal to listen to"));
    }
}

Ref<ShaderMaterial> BlockBreakParticles::material_for(int32_t block_id) {
    if (materials_.has(block_id)) {
        Object* cached = Object::cast_to<Object>(materials_.get(block_id, Variant()));
        return Ref<ShaderMaterial>(Object::cast_to<ShaderMaterial>(cached));
    }
    Ref<ShaderMaterial> material;
    const Ref<Texture2D> texture = BlockTextures::get_texture(block_id);
    if (texture.is_valid()) {
        material.instantiate();
        material->set_shader(chip_shader_);
        material->set_shader_parameter("albedo_texture", texture);
    }
    materials_[block_id] = material;
    return material;
}

void BlockBreakParticles::burst(int32_t block_id, const Vector3i& block) {
    const Ref<ShaderMaterial> material = material_for(block_id);
    if (material.is_null()) {
        return;  // no texture to wear: air, a hidden block, or a pack that lost the tile
    }

    // The world's light changes with the hour and the player's own glow moves with
    // them, so the material is refreshed per burst instead of once at load.
    if (chunk_manager_ != nullptr) {
        chunk_manager_->call("apply_item_lighting", material);
    }

    CPUParticles3D* chips = memnew(CPUParticles3D);
    chips->set_mesh(chip_mesh_);
    chips->set_material_override(material);
    chips->set_amount(kChipCount);
    chips->set_lifetime(kChipLifetime);
    chips->set_one_shot(true);
    chips->set_explosiveness_ratio(1.0);  // every chip leaves on the frame of the break
    chips->set_use_local_coordinates(false);  // chips stay where they land as it ages
    chips->set_emitting(false);

    // Out of the block's own volume, upward and sideways: a pile that sat still and
    // then fell would read as crumbling, this reads as breaking.
    chips->set_emission_shape(CPUParticles3D::EMISSION_SHAPE_BOX);
    chips->set_emission_box_extents(Vector3(0.45, 0.45, 0.45));
    chips->set_direction(Vector3(0.0, 1.0, 0.0));
    chips->set_spread(85.0);
    chips->set_param_min(CPUParticles3D::PARAM_INITIAL_LINEAR_VELOCITY, 1.4F);
    chips->set_param_max(CPUParticles3D::PARAM_INITIAL_LINEAR_VELOCITY, 2.6F);
    chips->set_gravity(Vector3(0.0, -18.0, 0.0));
    chips->set_param_min(CPUParticles3D::PARAM_DAMPING, 0.6F);
    chips->set_param_max(CPUParticles3D::PARAM_DAMPING, 1.6F);
    // No two chips land on the same face.
    chips->set_particle_flag(CPUParticles3D::PARTICLE_FLAG_ROTATE_Y, true);
    chips->set_param_curve(CPUParticles3D::PARAM_SCALE, shrink_curve_);
    chips->set_param_min(CPUParticles3D::PARAM_SCALE, 0.6F);
    chips->set_param_max(CPUParticles3D::PARAM_SCALE, 1.1F);
    chips->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
    chips->set_position(Vector3(block) + Vector3(0.5, 0.5, 0.5));
    if (chunk_manager_ != nullptr) {
        // One cell, one light: every chip in the burst carries the light of the
        // block that broke.
        const Vector4 light = chunk_manager_->call("get_light_at", block.x, block.y, block.z);
        chips->set_instance_shader_parameter("item_light", light);
    }

    add_child(chips);
    chips->connect("finished", Callable(this, "_on_burst_finished").bind(as_variant(chips)));
    bursts_.push_back(chips);
    while (static_cast<int32_t>(bursts_.size()) > kMaxBursts) {
        Node* oldest = bursts_.front();
        bursts_.erase(bursts_.begin());
        if (oldest != nullptr) {
            oldest->queue_free();
        }
    }
    chips->set_emitting(true);
}

void BlockBreakParticles::on_block_broken(int32_t block_id, const Vector3i& block) {
    burst(block_id, block);
}

void BlockBreakParticles::on_burst_finished(Node* chips) {
    for (auto it = bursts_.begin(); it != bursts_.end(); ++it) {
        if (*it == chips) {
            bursts_.erase(it);
            break;
        }
    }
    if (chips != nullptr) {
        chips->queue_free();
    }
}
