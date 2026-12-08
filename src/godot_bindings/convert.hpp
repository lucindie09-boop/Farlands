#pragma once

// The boundary: one named function per type, so a binding converts with a call
// instead of copying fields by hand.
//
// Rule this exists to enforce: a converted file stores and passes farlands:: types,
// and every godot:: type lives in the adapter that faces the engine. The conversion
// happens at the edge, once, in a place that can be searched for -- not scattered
// through a core file that was supposed to be engine-free.
//
// Engine-side only: nothing under src/core includes this.

#include "core/base_types.hpp"

#include <godot_cpp/variant/aabb.hpp>
#include <godot_cpp/variant/basis.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/plane.hpp>
#include <godot_cpp/variant/quaternion.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector3.hpp>
#include <godot_cpp/variant/vector3i.hpp>
#include <godot_cpp/variant/vector4.hpp>

namespace VoxelEngine {
namespace convert {

// ---------------------------------------------------------------------------
// The other way: engine -> core
// ---------------------------------------------------------------------------

inline farlands::Vec2 to_farlands(const godot::Vector2& v) { return farlands::Vec2{v.x, v.y}; }
inline farlands::Vec3 to_farlands(const godot::Vector3& v) {
    return farlands::Vec3{v.x, v.y, v.z};
}
inline farlands::Vec3i to_farlands(const godot::Vector3i& v) {
    return farlands::Vec3i{v.x, v.y, v.z};
}
inline farlands::Vec4 to_farlands(const godot::Vector4& v) {
    return farlands::Vec4{v.x, v.y, v.z, v.w};
}
inline farlands::Quat to_farlands(const godot::Quaternion& q) {
    return farlands::Quat{q.x, q.y, q.z, q.w};
}
// Columns as the engine stores them, which is the whole of a Basis. godot-cpp keeps
// the basis TRANSPOSED, in `rows`, so a column is read out through `get_column`
// rather than as a field.
inline farlands::Mat3 to_farlands(const godot::Basis& b) {
    return farlands::Mat3{to_farlands(b.get_column(0)), to_farlands(b.get_column(1)),
                          to_farlands(b.get_column(2))};
}
// A Transform3D is basis + origin; the core's Transform keeps the rotation and the
// scale apart, so the scale is taken out of the basis here rather than silently
// baked into the rotation.
inline farlands::Transform to_farlands(const godot::Transform3D& t) {
    const godot::Vector3 scale = t.basis.get_scale();
    const godot::Basis rotation = t.basis.orthonormalized();
    return farlands::Transform{to_farlands(t.origin),
                               to_farlands(rotation.get_rotation_quaternion()),
                               farlands::Vec3{scale.x, scale.y, scale.z}};
}
inline farlands::Aabb to_farlands(const godot::AABB& a) {
    return farlands::Aabb{to_farlands(a.position), to_farlands(a.size)};
}
inline farlands::Plane to_farlands(const godot::Plane& p) {
    return farlands::Plane{to_farlands(p.normal), p.d};
}
inline farlands::Color to_farlands(const godot::Color& c) {
    return farlands::Color{c.r, c.g, c.b, c.a};
}

// ---------------------------------------------------------------------------
// The way back: core -> engine
// ---------------------------------------------------------------------------

inline godot::Vector2 to_godot(const farlands::Vec2& v) { return godot::Vector2(v.x, v.y); }
inline godot::Vector3 to_godot(const farlands::Vec3& v) { return godot::Vector3(v.x, v.y, v.z); }
inline godot::Vector3i to_godot(const farlands::Vec3i& v) {
    return godot::Vector3i(v.x, v.y, v.z);
}
inline godot::Vector4 to_godot(const farlands::Vec4& v) {
    return godot::Vector4(v.x, v.y, v.z, v.w);
}
inline godot::Quaternion to_godot(const farlands::Quat& q) {
    return godot::Quaternion(q.x, q.y, q.z, q.w);
}
// The three-column constructor, so the core's columns land as the engine's columns.
inline godot::Basis to_godot(const farlands::Mat3& m) {
    return godot::Basis(to_godot(m.x), to_godot(m.y), to_godot(m.z));
}
// A Transform3D's basis is rotation * scale, and its xform is basis * v + origin --
// which is the core Transform's scale, then rotate, then translate in one product.
inline godot::Transform3D to_godot(const farlands::Transform& t) {
    const godot::Basis rotation(to_godot(t.rotation));
    return godot::Transform3D(rotation * godot::Basis::from_scale(to_godot(t.scale)),
                              to_godot(t.origin));
}
inline godot::AABB to_godot(const farlands::Aabb& a) {
    return godot::AABB(to_godot(a.position), to_godot(a.size));
}
inline godot::Plane to_godot(const farlands::Plane& p) {
    return godot::Plane(to_godot(p.normal), p.d);
}
inline godot::Color to_godot(const farlands::Color& c) { return godot::Color(c.r, c.g, c.b, c.a); }

} // namespace convert
} // namespace VoxelEngine
