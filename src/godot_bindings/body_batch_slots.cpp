#include "godot_bindings/body_batch.hpp"

#include "godot_bindings/variant_util.hpp"

#include <godot_cpp/classes/geometry_instance3d.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/multi_mesh.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

MultiMeshInstance3D* as_drawn(const Variant& value) {
    Object* const object = value;
    return Object::cast_to<MultiMeshInstance3D>(object);
}

Ref<MultiMesh> multi_of(const Dictionary& parts, const String& part) {
    MultiMeshInstance3D* const drawn = as_drawn(parts.get(part, Variant()));
    return drawn != nullptr ? drawn->get_multimesh() : Ref<MultiMesh>();
}

MultiMeshInstance3D* drawn_at(const Array& draw, int64_t index) {
    return as_drawn(draw[index]);
}

} // namespace

// --------------------------------------------------------------------------
// Slots
// --------------------------------------------------------------------------

int64_t BodyBatch::register_rig(const Dictionary& meshes, const Ref<Material>& material) {
    if (parts_.is_empty()) {
        material_ = material;
        const Array names = meshes.keys();
        for (int64_t index = 0; index < names.size(); ++index) {
            const String part = names[index];
            MultiMesh* multi = memnew(MultiMesh);
            // ORDER MATTERS: these describe the buffers, and `instance_count` is what allocates
            // them. Set afterwards, they would be ignored.
            multi->set_transform_format(MultiMesh::TRANSFORM_3D);
            // The per-instance light rides this: a MultiMesh has no instance uniforms, so
            // `INSTANCE_CUSTOM` is where a body's cell light goes.
            multi->set_use_custom_data(true);
            const Ref<Mesh> mesh = meshes[part];
            multi->set_mesh(mesh);
            MultiMeshInstance3D* drawn = memnew(MultiMeshInstance3D);
            drawn->set_name(part);
            drawn->set_multimesh(multi);
            drawn->set_material_override(material);
            // No shadow pass: this project draws the sun's shadow map off, and a crowd's bounds are
            // what its one culling test uses.
            drawn->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
            add_child(drawn);
            parts_[part] = as_variant(drawn);
            order_.push_back(part);
            draw_.push_back(as_variant(drawn));
        }
    }
    int32_t slot = used_;
    if (!free_.is_empty()) {
        slot = static_cast<int32_t>(free_[free_.size() - 1]);
        free_.remove_at(free_.size() - 1);
    } else {
        ++used_;
        ensure_capacity(used_);
    }
    blank(slot);
    return slot;
}

void BodyBatch::unregister(int64_t slot) {
    if (slot < 0) {
        return;
    }
    if (slot < slot_model_.size()) {
        slot_model_.set(slot, Variant());
        if (slot < slot_owner_.size()) {
            slot_owner_.set(slot, Variant());
        }
        const int64_t parts = draw_.size();
        for (int64_t part = 0; part < parts; ++part) {
            slot_nodes_.set(slot * parts + part, Variant());
        }
    }
    blank(static_cast<int32_t>(slot));
    free_.push_back(slot);
    while (used_ > 0 && free_.has(static_cast<int64_t>(used_ - 1))) {
        free_.erase(static_cast<int64_t>(used_ - 1));
        --used_;
    }
    show();
}

void BodyBatch::set_slot_body(int64_t slot, Node3D* model, const Array& nodes) {
    const int64_t parts = draw_.size();
    if (slot < 0 || slot >= slot_model_.size()) {
        return;
    }
    slot_model_.set(slot, as_variant(model));
    if (slot < slot_owner_.size()) {
        slot_owner_.set(slot, Variant());
    }
    for (int64_t part = 0; part < parts; ++part) {
        slot_nodes_.set(slot * parts + part, part < nodes.size() ? nodes[part] : Variant());
    }
}

void BodyBatch::set_slot_owner(int64_t slot, Node* who) {
    if (slot < 0 || slot >= slot_owner_.size()) {
        return;
    }
    slot_owner_.set(slot, as_variant(who));
}

void BodyBatch::set_slot_hands(int64_t slot, Node* off_item, const Ref<Material>& off_material,
                               Node* main_item, const Ref<Material>& main_material) {
    // The bound is in SLOTS, not in the flat array: a slot needs all four of its entries.
    if (slot < 0 || slot * 4 + 3 >= slot_hands_.size()) {
        return;
    }
    slot_hands_.set(slot * 4, as_variant(off_item));
    slot_hands_.set(slot * 4 + 1, as_variant(off_material.ptr()));
    slot_hands_.set(slot * 4 + 2, as_variant(main_item));
    slot_hands_.set(slot * 4 + 3, as_variant(main_material.ptr()));
}

// --------------------------------------------------------------------------
// Per-part writes and readbacks
// --------------------------------------------------------------------------

void BodyBatch::write(int64_t slot, const String& part, const Transform3D& where, const Vector4& light) {
    const Ref<MultiMesh> multi = multi_of(parts_, part);
    if (multi.is_null() || slot < 0 || slot >= multi->get_instance_count()) {
        return;
    }
    multi->set_instance_transform(slot, where);
    multi->set_instance_custom_data(slot, Color(light.x, light.y, light.z, light.w));
}

void BodyBatch::write_parts(int64_t slot, const Array& nodes, const Vector4& light) {
    if (slot < 0) {
        return;
    }
    const Color custom(light.x, light.y, light.z, light.w);
    const int64_t count = std::min<int64_t>(draw_.size(), nodes.size());
    for (int64_t part = 0; part < count; ++part) {
        MultiMeshInstance3D* const drawn = drawn_at(draw_, part);
        if (drawn == nullptr) {
            continue;
        }
        const Ref<MultiMesh> multi = drawn->get_multimesh();
        if (multi.is_null() || slot >= multi->get_instance_count()) {
            continue;
        }
        Node3D* const node = Object::cast_to<Node3D>(nodes[part]);
        if (node == nullptr) {
            continue;
        }
        multi->set_instance_transform(slot, node->get_global_transform());
        multi->set_instance_custom_data(slot, custom);
    }
}

Array BodyBatch::part_order() const {
    return order_.duplicate();
}

Variant BodyBatch::read_transform(int64_t slot, const String& part) const {
    const Ref<MultiMesh> multi = multi_of(parts_, part);
    if (multi.is_null() || slot < 0 || slot >= multi->get_instance_count()) {
        return Variant();
    }
    return multi->get_instance_transform(slot);
}

Variant BodyBatch::read_light(int64_t slot, const String& part) const {
    const Ref<MultiMesh> multi = multi_of(parts_, part);
    if (multi.is_null() || slot < 0 || slot >= multi->get_instance_count()) {
        return Variant();
    }
    return multi->get_instance_custom_data(slot);
}

// --------------------------------------------------------------------------
// Buffers
// --------------------------------------------------------------------------

void BodyBatch::ensure_capacity(int32_t count) {
    if (count <= capacity_) {
        show();
        return;
    }
    const double steps = std::ceil(static_cast<double>(count) / static_cast<double>(kSlotChunk));
    const int32_t grown = static_cast<int32_t>(steps) * kSlotChunk;
    slot_model_.resize(grown);
    slot_owner_.resize(grown);
    slot_hands_.resize(static_cast<int64_t>(grown) * 4);
    slot_nodes_.resize(grown * draw_.size());
    for (int64_t index = 0; index < draw_.size(); ++index) {
        MultiMeshInstance3D* const drawn = drawn_at(draw_, index);
        if (drawn != nullptr && drawn->get_multimesh().is_valid()) {
            drawn->get_multimesh()->set_instance_count(grown);
        }
    }
    capacity_ = grown;
    for (int32_t slot = 0; slot < grown; ++slot) {
        blank(slot);
    }
    show();
}

// Growing reallocates (and the new slots are born at the origin, at full size), so the whole range
// is blanked: a zero-scaled instance at the origin draws nothing.
void BodyBatch::blank(int32_t slot) {
    const Transform3D nowhere(Basis().scaled(Vector3(0.0, 0.0, 0.0)), Vector3());
    const Color dark(0.0, 0.0, 0.0, 0.0);
    for (int64_t index = 0; index < draw_.size(); ++index) {
        MultiMeshInstance3D* const drawn = drawn_at(draw_, index);
        if (drawn == nullptr) {
            continue;
        }
        const Ref<MultiMesh> multi = drawn->get_multimesh();
        if (multi.is_null() || slot >= multi->get_instance_count()) {
            continue;
        }
        multi->set_instance_transform(slot, nowhere);
        multi->set_instance_custom_data(slot, dark);
    }
}

void BodyBatch::show() {
    for (int64_t index = 0; index < draw_.size(); ++index) {
        MultiMeshInstance3D* const drawn = drawn_at(draw_, index);
        if (drawn != nullptr && drawn->get_multimesh().is_valid()) {
            drawn->get_multimesh()->set_visible_instance_count(used_);
        }
    }
}
