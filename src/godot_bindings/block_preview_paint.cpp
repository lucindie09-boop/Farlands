#include "godot_bindings/block_preview.hpp"

#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

// A ray/triangle hit's barycentric coordinates, or `hit=false`.
struct RayHit {
    bool hit = false;
    double t = 0.0;
    double u = 0.0;
    double v = 0.0;
};

RayHit ray_triangle(const Vector3& origin, const Vector3& dir, const Vector3& a, const Vector3& b,
                    const Vector3& c) {
    RayHit result;
    const Vector3 edge1 = b - a;
    const Vector3 edge2 = c - a;
    const Vector3 p = dir.cross(edge2);
    const double det = edge1.dot(p);
    if (std::abs(det) < 0.00001) {
        return result;
    }
    const double inv_det = 1.0 / det;
    const Vector3 s = origin - a;
    const double u = s.dot(p) * inv_det;
    if (u < 0.0 || u > 1.0) {
        return result;
    }
    const Vector3 q = s.cross(edge1);
    const double v = dir.dot(q) * inv_det;
    if (v < 0.0 || u + v > 1.0) {
        return result;
    }
    const double t = edge2.dot(q) * inv_det;
    if (t < 0.0) {
        return result;
    }
    result.hit = true;
    result.t = t;
    result.u = u;
    result.v = v;
    return result;
}

} // namespace

// The UV under the cursor, from a direct triangle raycast: a MeshInstance3D has no
// physics geometry, so the cube's own triangles are what is tested. The hit triangle's UV
// corners are recorded, which is what lets FILL paint exactly the clicked face.
Vector2 BlockPreview::local_uv_from_mouse() {
    last_hit_uvs_.clear();
    if (camera_ == nullptr || cube_ == nullptr || cube_->get_mesh().is_null()) {
        return Vector2(INFINITY, INFINITY);
    }
    const Vector2 mouse = get_local_mouse_position();
    const Vector3 origin = camera_->project_ray_origin(mouse);
    const Vector3 dir = camera_->project_ray_normal(mouse);

    const Transform3D inverse = cube_->get_global_transform().affine_inverse();
    const Vector3 local_origin = inverse.xform(origin);
    const Vector3 local_dir = inverse.basis.xform(dir);

    double best = INFINITY;
    Vector2 best_uv(INFINITY, INFINITY);
    const Ref<Mesh> mesh = cube_->get_mesh();
    const int32_t surfaces = mesh->get_surface_count();
    for (int32_t surface = 0; surface < surfaces; ++surface) {
        const Array arrays = mesh->surface_get_arrays(surface);
        if (arrays.is_empty()) {
            continue;
        }
        const PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
        const PackedVector2Array uvs = arrays[Mesh::ARRAY_TEX_UV];
        const PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];
        const int32_t triangles =
            indices.size() >= 3 ? static_cast<int32_t>(indices.size() / 3)
                                : static_cast<int32_t>(verts.size() / 3);
        for (int32_t t = 0; t < triangles; ++t) {
            const int32_t i0 =
                indices.size() >= 3 ? indices[static_cast<int64_t>(t) * 3] : t * 3;
            const int32_t i1 = indices.size() >= 3 ? indices[t * 3 + 1] : t * 3 + 1;
            const int32_t i2 = indices.size() >= 3 ? indices[t * 3 + 2] : t * 3 + 2;
            const RayHit hit =
                ray_triangle(local_origin, local_dir, verts[i0], verts[i1], verts[i2]);
            if (!hit.hit || hit.t >= best) {
                continue;
            }
            best = hit.t;
            const Vector2 uv0 = uvs[i0];
            const Vector2 uv1 = uvs[i1];
            const Vector2 uv2 = uvs[i2];
            best_uv = uv0 + (uv1 - uv0) * hit.u + (uv2 - uv0) * hit.v;
            last_hit_uvs_.resize(3);
            last_hit_uvs_.set(0, uv0);
            last_hit_uvs_.set(1, uv1);
            last_hit_uvs_.set(2, uv2);
        }
    }
    return best_uv;
}

// Paint the texel under the cursor, bridging the gap from the previous sample so a fast
// drag does not skip texels. Every face of the cube maps onto the same 0..1 UV space, so
// the interpolation needs no atlas-island checks (the skin preview does need them).
void BlockPreview::paint_at_cursor() {
    const Vector2 uv = local_uv_from_mouse();
    if (uv == Vector2(INFINITY, INFINITY)) {
        last_paint_uv_ = Vector2(INFINITY, INFINITY);
        return;
    }
    const Vector2 last = last_paint_uv_;
    if (last != Vector2(INFINITY, INFINITY) && last.distance_to(uv) > 0.0) {
        const double distance = last.distance_to(uv);
        const int32_t steps = std::max(1, static_cast<int32_t>(std::ceil(distance / (kTexel * 0.5))));
        for (int32_t i = 0; i <= steps; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(steps);
            const Vector2 sample = last.lerp(uv, t);
            paint_texel(sample.x, sample.y);
        }
    } else {
        paint_texel(uv.x, uv.y);
    }
    last_paint_uv_ = uv;
}

void BlockPreview::paint_texel(double u, double v) {
    Node* const manager = block_manager();
    if (manager == nullptr) {
        return;
    }
    const Ref<Image> image = block_image();
    if (image.is_null()) {
        return;
    }
    int32_t px = std::clamp(static_cast<int32_t>(u * kAtlas), 0, kAtlas - 1);
    int32_t py = std::clamp(static_cast<int32_t>(v * kAtlas), 0, kAtlas - 1);
    const Color old_color = image->get_pixel(px, py);
    const bool changed = manager->call("set_pixel", px, py, color_);
    if (!changed) {
        return;
    }
    record_stroke_texel(px, py, old_color, color_);
    apply_block_texture();
}

// FILL floods the clicked FACE, not a colour region: the hit triangle's UV corners span
// the whole face on a cubic block, so their bounding rectangle is the face.
void BlockPreview::flood_fill() {
    const Rect2 rect = hit_face_rect();
    if (rect.size.x <= 0 || rect.size.y <= 0) {
        return;
    }
    Node* const manager = block_manager();
    const Ref<Image> image = block_image();
    if (manager == nullptr || image.is_null()) {
        return;
    }
    stroke_.clear();
    // Texel centres with a half-open range, so a neighbour sharing the exact boundary
    // stays unpainted.
    for (int32_t py = 0; py < kAtlas; ++py) {
        for (int32_t px = 0; px < kAtlas; ++px) {
            const Vector2 centre((px + 0.5) / kAtlas, (py + 0.5) / kAtlas);
            const Vector2 end = rect.get_end();
            if (centre.x < rect.position.x || centre.x >= end.x ||
                centre.y < rect.position.y || centre.y >= end.y) {
                continue;
            }
            const Color old_color = image->get_pixel(px, py);
            if (manager->call("set_pixel", px, py, color_)) {
                record_stroke_texel(px, py, old_color, color_);
            }
        }
    }
    commit_stroke();
    apply_block_texture();
}

Rect2 BlockPreview::hit_face_rect() const {
    if (last_hit_uvs_.size() < 3) {
        return Rect2(0, 0, 0, 0);
    }
    // Rect2::end is derived from position+size, so corners cannot be accumulated through
    // it; min/max are tracked explicitly and the rectangle derived once.
    Vector2 mn(INFINITY, INFINITY);
    Vector2 mx(-INFINITY, -INFINITY);
    for (int32_t i = 0; i < last_hit_uvs_.size(); ++i) {
        const Vector2 p = last_hit_uvs_[i];
        mn.x = std::min(mn.x, p.x);
        mn.y = std::min(mn.y, p.y);
        mx.x = std::max(mx.x, p.x);
        mx.y = std::max(mx.y, p.y);
    }
    return Rect2(mn, mx - mn);
}

bool BlockPreview::uv_on_box_face(const Vector2& uv) const {
    const double tol = kTexel * 0.5;
    return uv.x >= box_face_min_.x - tol && uv.x <= box_face_max_.x + tol &&
           uv.y >= box_face_min_.y - tol && uv.y <= box_face_max_.y + tol;
}

void BlockPreview::fill_box_live(const Vector2& uv) {
    // Left the face: keep the last good rectangle rather than collapsing.
    if (!uv_on_box_face(uv)) {
        return;
    }
    box_last_uv_ = uv;
    const int32_t ax = std::clamp(static_cast<int32_t>(box_anchor_uv_.x * kAtlas), 0, kAtlas - 1);
    const int32_t ay = std::clamp(static_cast<int32_t>(box_anchor_uv_.y * kAtlas), 0, kAtlas - 1);
    const int32_t cx = std::clamp(static_cast<int32_t>(uv.x * kAtlas), 0, kAtlas - 1);
    const int32_t cy = std::clamp(static_cast<int32_t>(uv.y * kAtlas), 0, kAtlas - 1);
    const int32_t x0 = std::min(ax, cx);
    const int32_t x1 = std::max(ax, cx);
    const int32_t y0 = std::min(ay, cy);
    const int32_t y1 = std::max(ay, cy);

    Node* const manager = block_manager();
    if (manager == nullptr) {
        return;
    }
    // Exactly these cells: lo/hi are the texel spans' edges, which the manager's
    // centre-based fill maps back to the same inclusive range.
    manager->call("fill_uv_rect", Vector2(static_cast<double>(x0) / kAtlas,
                                         static_cast<double>(y0) / kAtlas),
                  Vector2(static_cast<double>(x1 + 1) / kAtlas,
                          static_cast<double>(y1 + 1) / kAtlas),
                  color_);
    for (int32_t yy = y0; yy <= y1; ++yy) {
        for (int32_t xx = x0; xx <= x1; ++xx) {
            box_touched_.insert(yy * kAtlas + xx);
        }
    }
    apply_block_texture();
}

BlockPreview::CellSet BlockPreview::box_cell_set(const Vector2& uv) const {
    const int32_t ax = std::clamp(static_cast<int32_t>(box_anchor_uv_.x * kAtlas), 0, kAtlas - 1);
    const int32_t ay = std::clamp(static_cast<int32_t>(box_anchor_uv_.y * kAtlas), 0, kAtlas - 1);
    const int32_t cx = std::clamp(static_cast<int32_t>(uv.x * kAtlas), 0, kAtlas - 1);
    const int32_t cy = std::clamp(static_cast<int32_t>(uv.y * kAtlas), 0, kAtlas - 1);
    CellSet cells;
    for (int32_t yy = std::min(ay, cy); yy <= std::max(ay, cy); ++yy) {
        for (int32_t xx = std::min(ax, cx); xx <= std::max(ax, cx); ++xx) {
            cells.insert(yy * kAtlas + xx);
        }
    }
    return cells;
}

// Release: the final rectangle is exactly anchor .. release-point texel. Cells pulled back
// out of it are restored from the pre-drag snapshot, then ONE undo step records the
// result.
void BlockPreview::finish_box() {
    if (box_base_.is_null()) {
        box_touched_.clear();
        box_last_uv_ = Vector2(INFINITY, INFINITY);
        return;
    }
    const Vector2 last = box_last_uv_ == Vector2(INFINITY, INFINITY) ? box_anchor_uv_ : box_last_uv_;
    const CellSet cells = box_cell_set(last);
    Node* const manager = block_manager();
    if (manager == nullptr) {
        box_touched_.clear();
        box_last_uv_ = Vector2(INFINITY, INFINITY);
        return;
    }
    for (const int32_t key : box_touched_) {
        if (cells.count(key) != 0) {
            continue;
        }
        const int32_t px = key % kAtlas;
        const int32_t py = key / kAtlas;
        manager->call("set_pixel", px, py, box_base_->get_pixel(px, py));
    }
    box_touched_ = cells;
    commit_box_stroke();
    box_last_uv_ = Vector2(INFINITY, INFINITY);
    apply_block_texture();
}

void BlockPreview::commit_box_stroke() {
    if (box_base_.is_null()) {
        box_touched_.clear();
        return;
    }
    stroke_.clear();
    for (const int32_t key : box_touched_) {
        const int32_t px = key % kAtlas;
        const int32_t py = key / kAtlas;
        stroke_.push_back({px, py, box_base_->get_pixel(px, py), color_});
    }
    box_touched_.clear();
    box_base_ = Ref<Image>();
    commit_stroke();
}

void BlockPreview::record_stroke_texel(int32_t px, int32_t py, const Color& old_color,
                                       const Color& new_color) {
    stroke_.push_back({px, py, old_color, new_color});
}

void BlockPreview::commit_stroke() {
    if (stroke_.empty()) {
        return;
    }
    undo_.push_back(stroke_);
    stroke_.clear();
    emit_signal("paint_history_changed", !undo_.empty());
}

void BlockPreview::undo() {
    // Finalise any in-progress stroke first, so the most recent paint is the one undone.
    commit_stroke();
    if (undo_.empty()) {
        return;
    }
    Node* const manager = block_manager();
    if (manager == nullptr) {
        return;
    }
    Stroke stroke = undo_.back();
    undo_.pop_back();
    // Revert in reverse paint order, so a texel painted twice in one stroke ends at its
    // pre-stroke colour rather than the stale "old" value of the earlier entry.
    for (std::size_t i = stroke.size(); i > 0; --i) {
        const TexelEdit& edit = stroke[i - 1];
        manager->call("set_pixel", edit.x, edit.y, edit.old_color);
    }
    emit_signal("paint_history_changed", !undo_.empty());
    apply_block_texture();
}
