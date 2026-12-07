// The wand's ghost, its outline, the paste and the HUD line: what the tool SHOWS and
// what its left click actually writes.
//
// Split from wand.cpp (the item's clicks and the menu's state) because this is the
// engine-facing half: one MultiMesh fed from a single `preview_schematic` call, an
// ImmediateMesh outline, and the three statements the hint line makes. The menu builder
// is wand_menu.cpp.

#include "godot_bindings/wand.hpp"

#include "godot_bindings/wand_internal.hpp"

#include <godot_cpp/classes/base_material3d.hpp>
#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/immediate_mesh.hpp>
#include <godot_cpp/classes/multi_mesh.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;
using namespace WandDetail;

namespace {

constexpr const char* kChatPath = "/root/Main/HUD/Chat";
// How long a flash holds the hint line.
constexpr double kFlashSeconds = 3.0;

}  // namespace

void Wand::build_ghost() {
    Node* parent = get_tree() != nullptr ? get_tree()->get_current_scene() : nullptr;
    if (parent == nullptr) {
        parent = get_parent();
    }
    if (parent == nullptr) {
        return;
    }
    ghost_root_ = memnew(Node3D);
    ghost_root_->set_name("WandPreview");
    parent->add_child(ghost_root_);

    Ref<StandardMaterial3D> material;
    material.instantiate();
    material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
    material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
    material->set_albedo(ghost_color());
    // Both faces drawn, because the ghost is a volume you can stand inside: culling the
    // back faces made a big build's preview vanish the moment the camera was within it.
    material->set_blend_mode(BaseMaterial3D::BLEND_MODE_MIX);
    material->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
    material->set_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST, false);
    // Depth WRITTEN and drawn before the translucent things that write depth (render
    // priority -1). The liquid shader is depth_draw_always, so a ghost that wrote no
    // depth was blended UNDER any water between you and it, however far that liquid
    // was. Writing depth lets the liquid's own depth TEST hide it behind the ghost;
    // terrain still hides the ghost itself, because the depth test here stays on.
    material->set_depth_draw_mode(BaseMaterial3D::DEPTH_DRAW_ALWAYS);
    material->set_render_priority(-1);

    Ref<BoxMesh> cube;
    cube.instantiate();
    cube->set_size(Vector3(1.0, 1.0, 1.0));
    Ref<MultiMesh> multi;
    multi.instantiate();
    multi->set_transform_format(MultiMesh::TRANSFORM_3D);
    multi->set_mesh(cube);

    ghost_ = memnew(MultiMeshInstance3D);
    ghost_->set_name("Cells");
    ghost_->set_multimesh(multi);
    ghost_->set_material_override(material);
    ghost_->set_visible(false);
    ghost_root_->add_child(ghost_);

    Ref<StandardMaterial3D> outline_material;
    outline_material.instantiate();
    outline_material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
    outline_material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
    outline_material->set_albedo(outline_color());
    outline_material->set_flag(BaseMaterial3D::FLAG_DONT_RECEIVE_SHADOWS, true);
    // The volume's extent has to be readable even when the build is inside a hill: that
    // is the question the outline answers, so it draws through terrain.
    outline_material->set_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST, true);
    outline_ = memnew(MeshInstance3D);
    outline_->set_name("Volume");
    outline_->set_material_override(outline_material);
    outline_->set_visible(false);
    ghost_root_->add_child(outline_);
}

void Wand::build_hint() {
    hint_ = memnew(Label);
    hint_->set_name("WandHint");
    hint_->add_theme_font_override("font", font_);
    hint_->add_theme_font_size_override("font_size",
                                        static_cast<int32_t>(kUnitFont * ui_scale()));
    hint_->add_theme_color_override("font_color", hint_color());
    hint_->add_theme_color_override("font_shadow_color", text_shadow());
    hint_->add_theme_constant_override("shadow_offset_x", 1);
    hint_->add_theme_constant_override("shadow_offset_y", 1);
    hint_->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
    const double scale = ui_scale();
    hint_->set_anchors_preset(Control::PRESET_CENTER_BOTTOM);
    hint_->set_offset(SIDE_LEFT, -320.0 * scale);
    hint_->set_offset(SIDE_RIGHT, 320.0 * scale);
    hint_->set_offset(SIDE_TOP, -64.0 * scale);
    hint_->set_offset(SIDE_BOTTOM, -48.0 * scale);
    hint_->set_visible(false);
    add_child(hint_);
}

Dictionary Wand::anchor_preview_from_aim() {
    Dictionary failure;
    failure["ok"] = false;
    failure["error"] = "nothing in range to place against";
    if (chunk_manager_ == nullptr) {
        return failure;
    }
    const Dictionary aim = chunk_manager_->call("raycast_from_camera", kAimDistance);
    if (!static_cast<bool>(aim.get("success", false))) {
        return failure;
    }
    const Vector3 spot = aim.get("place_position", Vector3());
    return anchor_preview_at(Vector3i(static_cast<int32_t>(std::floor(spot.x)),
                                      static_cast<int32_t>(std::floor(spot.y)),
                                      static_cast<int32_t>(std::floor(spot.z))));
}

Dictionary Wand::anchor_preview_at(const Vector3i& origin) {
    Dictionary result;
    if (file_bytes_.is_empty() || file_name_.is_empty()) {
        hint_flash(String::utf8("No build chosen \u2014 middle click for the wand menu"));
        result["ok"] = false;
        result["error"] = "no build file chosen";
        return result;
    }
    if (chunk_manager_ == nullptr) {
        result["ok"] = false;
        result["error"] = "no world";
        return result;
    }
    const Dictionary info = chunk_manager_->call("preview_schematic", file_bytes_, origin.x,
                                                 origin.y, origin.z, options());
    if (!static_cast<bool>(info.get("ok", false))) {
        hint_flash(String("Cannot place this build: ") + String(info.get("error", "?")));
        return info;
    }
    preview_info_ = info;
    preview_origin_ = origin;
    preview_active_ = true;
    draw_ghost(info, origin);
    update_hint();
    return info;
}

void Wand::cancel_preview() {
    preview_active_ = false;
    preview_info_ = Dictionary();
    if (ghost_ != nullptr) {
        ghost_->set_visible(false);
    }
    if (outline_ != nullptr) {
        outline_->set_visible(false);
    }
    update_hint();
}

void Wand::draw_ghost(const Dictionary& info, const Vector3i& origin) {
    if (ghost_ == nullptr || outline_ == nullptr) {
        return;
    }
    // The instance transforms arrive ready to upload: one unit transform per cell,
    // twelve floats each, built engine-side. A loop over the same cells was a
    // `set_instance_transform` call per cell on the main thread, which is a hitch at
    // every re-aim on a big build.
    const PackedFloat32Array transforms = info.get("transforms", PackedFloat32Array());
    const int64_t count =
        static_cast<int64_t>(std::floor(static_cast<double>(transforms.size()) / 12.0));
    const Ref<MultiMesh> multi = ghost_->get_multimesh();
    multi->set_instance_count(static_cast<int32_t>(count));
    if (count > 0) {
        multi->set_buffer(transforms);
    }
    ghost_->set_visible(count > 0);

    // The volume's outline, one cube bigger than the cells' own bounds so it reads as a
    // box the build sits inside.
    const Vector3i lo = info.get("min", origin);
    const Vector3i hi = info.get("max", origin);
    Ref<ImmediateMesh> mesh;
    mesh.instantiate();
    mesh->surface_begin(Mesh::PRIMITIVE_LINES, outline_->get_material_override());
    const Vector3 a(static_cast<float>(lo.x), static_cast<float>(lo.y), static_cast<float>(lo.z));
    const Vector3 b(static_cast<float>(hi.x) + 1.0F, static_cast<float>(hi.y) + 1.0F,
                    static_cast<float>(hi.z) + 1.0F);
    const Vector3 ax(b.x, a.y, a.z);
    const Vector3 ay(a.x, b.y, a.z);
    const Vector3 az(a.x, a.y, b.z);
    const Vector3 bx(b.x, b.y, a.z);
    const Vector3 by(b.x, a.y, b.z);
    const Vector3 bz(a.x, b.y, b.z);
    // Four vertical edges, four along the bottom, four along the top.
    const Vector3 edges[24] = {
        a,  ax, a,  ay, a,  az, ax, bx, ax, by, ay, bx,
        ay, bz, az, bx, az, bz, bx, b,  by, b,  bz, b,
    };
    for (const Vector3& vertex : edges) {
        mesh->surface_add_vertex(vertex);
    }
    mesh->surface_end();
    outline_->set_mesh(mesh);
    outline_->set_visible(true);
}

Dictionary Wand::confirm_paste() {
    Dictionary result;
    if (!preview_active_) {
        hint_flash("Right click to aim the build first");
        result["ok"] = false;
        result["error"] = "nothing to place";
        return result;
    }
    const Vector3i origin = preview_origin_;
    if (chunk_manager_ == nullptr) {
        result["ok"] = false;
        result["error"] = "no world";
        return result;
    }
    result = chunk_manager_->call("paste_schematic", file_bytes_, origin.x, origin.y, origin.z,
                                  paste_options());
    cancel_preview();
    if (!static_cast<bool>(result.get("ok", false))) {
        hint_flash(String("Paste failed: ") + String(result.get("error", "?")));
        return result;
    }
    String summary = String::utf8("Placed ") + file_name_ + String(": ") +
                     String::num_int64(static_cast<int64_t>(result.get("cells", 0))) + String(" cells");
    const int64_t stilled = static_cast<int64_t>(result.get("stilled", 0));
    if (stilled > 0) {
        summary += String(" (") + String::num_int64(stilled) + String(" still liquid)");
    }
    const int64_t pending = static_cast<int64_t>(result.get("pending_cells", 0));
    if (pending > 0) {
        summary +=
            String::utf8(" \u2014 ") + String::num_int64(pending) + String(" cells waiting for chunks");
    }
    hint_flash(summary);
    report_to_chat(summary);
    return result;
}

void Wand::report_to_chat(const String& text) {
    // Chat is where every other engine answer is written down, and a paste that spanned
    // chunks finishes there minutes later; the hint line is for the gesture, the log is
    // for the record.
    Node* const chat = get_node_or_null(kChatPath);
    if (chat != nullptr && chat->has_method("_add_message")) {
        chat->call("_add_message", text, chat_green());
    }
}

// ---------------------------------------------------------------------------
// The HUD line
// ---------------------------------------------------------------------------

void Wand::hint_flash(const String& text) {
    flash_text_ = text;
    flash_until_ =
        static_cast<double>(Time::get_singleton()->get_ticks_msec()) / 1000.0 + kFlashSeconds;
}

String Wand::preview_summary() const {
    if (!preview_active_) {
        return String();
    }
    const int64_t planned = static_cast<int64_t>(preview_info_.get("planned", 0));
    const int64_t returned = static_cast<int64_t>(preview_info_.get("cells_returned", 0));
    String text = file_name_ + String(": ") + String::num_int64(planned) + String(" cells");
    if (static_cast<bool>(preview_info_.get("cells_sampled", false))) {
        text += String(" (showing ") + String::num_int64(returned) + String(")");
    }
    const int64_t skipped = static_cast<int64_t>(preview_info_.get("skipped", 0));
    const int64_t unknown = static_cast<int64_t>(preview_info_.get("unknown", 0));
    const int64_t substituted = static_cast<int64_t>(preview_info_.get("substituted", 0));
    if (substituted > 0) {
        text += String(", ") + String::num_int64(substituted) + String(" stand-ins");
    }
    if (skipped + unknown > 0) {
        text += String(", ") + String::num_int64(skipped + unknown) + String(" cells have no counterpart");
    }
    return text;
}

void Wand::update_hint() {
    if (hint_ == nullptr) {
        return;
    }
    const double now = static_cast<double>(Time::get_singleton()->get_ticks_msec()) / 1000.0;
    if (now < flash_until_ && !flash_text_.is_empty()) {
        hint_->set_text(flash_text_);
        hint_->set_visible(true);
        return;
    }
    flash_text_ = String();
    if (preview_active_) {
        hint_->set_text(preview_summary() +
                        String::utf8("   \u00b7   RIGHT CLICK to move   \u00b7   LEFT CLICK to "
                                     "place   \u00b7   ESC to cancel"));
        hint_->set_visible(true);
        return;
    }
    hint_->set_visible(false);
}
