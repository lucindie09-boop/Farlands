#include "godot_bindings/skin_preview.hpp"

#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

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
    if (std::abs(det) < 1e-9) {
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
    if (t <= 0.0) {
        return result;
    }
    result.hit = true;
    result.t = t;
    result.u = u;
    result.v = v;
    return result;
}

} // namespace

// A ray from the camera through the cursor, against every body mesh's own triangles: a
// MeshInstance3D has no physics geometry, and the voxel body is small enough that the
// walk costs nothing. Returns the interpolated UV of the closest hit, and leaves the hit
// mesh and its triangle's UV corners for the tools that need them.
Vector2 SkinPreview::raycast_uv() {
    last_hit_mesh_ = nullptr;
    last_hit_uvs_.clear();
    if (camera_ == nullptr || model_ == nullptr) {
        return Vector2(INFINITY, INFINITY);
    }
    const Vector2 mouse = get_local_mouse_position();
    const Vector3 origin = camera_->project_ray_origin(mouse);
    const Vector3 dir = camera_->project_ray_normal(mouse);

    double best = INFINITY;
    Vector2 best_uv(INFINITY, INFINITY);
    const Array children = model_->find_children("", "MeshInstance3D", true, false);
    for (int32_t c = 0; c < children.size(); ++c) {
        MeshInstance3D* const part = Object::cast_to<MeshInstance3D>(children[c]);
        if (part == nullptr || part->get_mesh().is_null()) {
            continue;
        }
        const Transform3D inverse = part->get_global_transform().affine_inverse();
        const Vector3 local_origin = inverse.xform(origin);
        const Vector3 local_dir = inverse.basis.xform(dir);
        const int32_t surfaces = part->get_mesh()->get_surface_count();
        for (int32_t s = 0; s < surfaces; ++s) {
            const Array arrays = part->get_mesh()->surface_get_arrays(s);
            if (arrays.is_empty()) {
                continue;
            }
            const PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
            PackedVector2Array uvs = arrays[Mesh::ARRAY_TEX_UV];
            if (uvs.size() != verts.size()) {
                // The body's glTF carries its UVs on the second channel.
                const PackedVector2Array uv2 = arrays[Mesh::ARRAY_TEX_UV2];
                if (uv2.size() == verts.size()) {
                    uvs = uv2;
                }
            }
            const PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];
            const int32_t triangles =
                indices.size() >= 3 ? static_cast<int32_t>(indices.size() / 3)
                                    : static_cast<int32_t>(verts.size() / 3);
            for (int32_t t = 0; t < triangles; ++t) {
                const int32_t i0 = indices.size() >= 3 ? indices[static_cast<int64_t>(t) * 3]
                                                       : t * 3;
                const int32_t i1 = indices.size() >= 3 ? indices[static_cast<int64_t>(t) * 3 + 1]
                                                       : t * 3 + 1;
                const int32_t i2 = indices.size() >= 3 ? indices[static_cast<int64_t>(t) * 3 + 2]
                                                       : t * 3 + 2;
                const RayHit hit =
                    ray_triangle(local_origin, local_dir, verts[i0], verts[i1], verts[i2]);
                if (!hit.hit || hit.t >= best) {
                    continue;
                }
                best = hit.t;
                last_hit_mesh_ = part;
                const Vector2 uv0 = uvs[i0];
                const Vector2 uv1 = uvs[i1];
                const Vector2 uv2 = uvs[i2];
                best_uv = uv0 * (1.0 - hit.u - hit.v) + uv1 * hit.u + uv2 * hit.v;
                last_hit_uvs_.resize(3);
                last_hit_uvs_.set(0, uv0);
                last_hit_uvs_.set(1, uv1);
                last_hit_uvs_.set(2, uv2);
            }
        }
    }
    return best_uv;
}

void SkinPreview::paint_at_cursor() {
    if (model_ == nullptr || !model_->has_method("paint_texel")) {
        return;
    }
    const Vector2 uv = raycast_uv();
    if (uv == Vector2(INFINITY, INFINITY)) {
        last_paint_uv_ = Vector2(INFINITY, INFINITY);
        prev_hit_mesh_ = nullptr;
        return;
    }
    // Only bridge gaps between samples on the SAME atlas island: the skin packs every
    // body part into its own island, so a drag crossing a part boundary jumps across
    // atlas space, and interpolating would paint a streak over whatever islands the line
    // passes through. A different mesh or a jump past the break distance means a seam, so
    // it paints one pixel and continues from there.
    const Vector2 last = last_paint_uv_;
    if (last != Vector2(INFINITY, INFINITY) && last_hit_mesh_ == prev_hit_mesh_ &&
        last.distance_to(uv) < kUVBreakDistance) {
        const double distance = last.distance_to(uv);
        const int32_t steps =
            std::max(1, static_cast<int32_t>(std::ceil(distance / (kTexel * 0.5))));
        for (int32_t i = 0; i <= steps; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(steps);
            model_->call("paint_texel", last.lerp(uv, t), paint_color_);
        }
    } else {
        model_->call("paint_texel", uv, paint_color_);
    }
    last_paint_uv_ = uv;
    prev_hit_mesh_ = last_hit_mesh_;
}

// FILL floods the clicked FACE. The hit triangle's UV corners span the whole face on the
// atlas, so their bounding rectangle is the face; texel centres with a half-open range
// keep a neighbour that shares the exact boundary unpainted.
void SkinPreview::fill_face() {
    if (model_ == nullptr) {
        return;
    }
    const Rect2 rect = hit_face_rect();
    const Vector2 end = rect.get_end();
    stroke_.clear();
    for (int32_t py = 0; py < kAtlas; ++py) {
        for (int32_t px = 0; px < kAtlas; ++px) {
            const Vector2 centre((px + 0.5) * kTexel, (py + 0.5) * kTexel);
            if (centre.x < rect.position.x || centre.x >= end.x || centre.y < rect.position.y ||
                centre.y >= end.y) {
                continue;
            }
            model_->call("paint_texel", centre, paint_color_);
        }
    }
    commit_stroke();
}

Rect2 SkinPreview::hit_face_rect() const {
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

bool SkinPreview::uv_on_box_face(const Vector2& uv) const {
    const double tol = kTexel * 0.5;
    return uv.x >= box_face_min_.x - tol && uv.x <= box_face_max_.x + tol &&
           uv.y >= box_face_min_.y - tol && uv.y <= box_face_max_.y + tol;
}

// The box is defined in WHOLE texels: every texel between (and including) the pressed
// texel and the cursor's texel is filled, so the pixel the drag started on is always part
// of the box.
void SkinPreview::fill_box_live(const Vector2& uv) {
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
    if (model_ == nullptr) {
        return;
    }
    model_->call("fill_uv_rect", Vector2(static_cast<double>(x0) / kAtlas,
                                        static_cast<double>(y0) / kAtlas),
                 Vector2(static_cast<double>(x1 + 1) / kAtlas,
                         static_cast<double>(y1 + 1) / kAtlas),
                 paint_color_);
    for (int32_t yy = y0; yy <= y1; ++yy) {
        for (int32_t xx = x0; xx <= x1; ++xx) {
            box_touched_.insert(yy * kAtlas + xx);
        }
    }
}

SkinPreview::CellSet SkinPreview::box_cell_set(const Vector2& uv) const {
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

// Release: the final rectangle is exactly anchor .. release-point texel. Cells the live
// drag painted but the rectangle excludes (the cursor was pulled back) are restored from
// the pre-drag snapshot, so one undo step describes what is on screen.
void SkinPreview::finish_box() {
    if (box_base_.is_null() || model_ == nullptr) {
        box_touched_.clear();
        boxing_ = false;
        box_last_uv_ = Vector2(INFINITY, INFINITY);
        return;
    }
    const Vector2 last = box_last_uv_ == Vector2(INFINITY, INFINITY) ? box_anchor_uv_ : box_last_uv_;
    const CellSet cells = box_cell_set(last);
    for (const int32_t key : box_touched_) {
        if (cells.count(key) != 0) {
            continue;
        }
        const int32_t px = key % kAtlas;
        const int32_t py = key / kAtlas;
        model_->call("undo_texel", px, py, box_base_->get_pixel(px, py));
    }
    box_touched_ = cells;
    commit_box_stroke();
    boxing_ = false;
    box_last_uv_ = Vector2(INFINITY, INFINITY);
}

void SkinPreview::commit_box_stroke() {
    if (box_base_.is_null()) {
        box_touched_.clear();
        return;
    }
    stroke_.clear();
    for (const int32_t key : box_touched_) {
        const int32_t px = key % kAtlas;
        const int32_t py = key / kAtlas;
        stroke_.push_back({px, py, box_base_->get_pixel(px, py), paint_color_});
    }
    box_touched_.clear();
    box_base_ = Ref<Image>();
    commit_stroke();
}
