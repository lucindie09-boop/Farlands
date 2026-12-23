#include "render_seam_probe.hpp"

#include "render_device_godot.hpp"

#include "render/render_device.hpp"

#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>
#include <godot_cpp/variant/vector3.hpp>

using godot::Array;
using godot::BitField;
using godot::Dictionary;
using godot::Mesh;
using godot::PackedByteArray;
using godot::PackedInt32Array;
using godot::PackedVector3Array;
using godot::RID;
using godot::RenderingServer;
using godot::String;
using godot::UtilityFunctions;
using godot::Variant;

namespace VoxelEngine {
namespace {

constexpr int kVertexCount = 3;
constexpr int kIndexCount = 3;

// The format the upload builds, copied from mesh_manager_upload.cpp so the two
// paths are asked the same question.
int64_t engine_format() {
    int64_t fmt = RenderingServer::ARRAY_FORMAT_VERTEX;
    fmt |= RenderingServer::ARRAY_FORMAT_INDEX;
    fmt |= RenderingServer::ARRAY_FORMAT_CUSTOM0;
    fmt |= static_cast<int64_t>(RenderingServer::ARRAY_CUSTOM_RGBA8_UNORM)
           << RenderingServer::ARRAY_FORMAT_CUSTOM0_SHIFT;
    fmt |= RenderingServer::ARRAY_FORMAT_CUSTOM1;
    fmt |= static_cast<int64_t>(RenderingServer::ARRAY_CUSTOM_RGBA8_UNORM)
           << RenderingServer::ARRAY_FORMAT_CUSTOM1_SHIFT;
    fmt |= RenderingServer::ARRAY_FORMAT_CUSTOM2;
    fmt |= static_cast<int64_t>(RenderingServer::ARRAY_CUSTOM_RG_HALF)
           << RenderingServer::ARRAY_FORMAT_CUSTOM2_SHIFT;
    fmt |= RenderingServer::ARRAY_FLAG_COMPRESS_ATTRIBUTES;
    return fmt;
}

// A triangle with all four chunk streams filled, so the comparison covers the
// streams and not just the positions. Returns false if a buffer came out empty,
// because a memcpy or a read from an empty vector is a fault at 0x0, not a result.
bool fill_chunk_mesh(PackedVector3Array& positions, PackedByteArray& light,
                     PackedByteArray& material, PackedByteArray& uv, PackedInt32Array& indices) {
    positions.resize(kVertexCount);
    indices.resize(kIndexCount);
    light.resize(static_cast<int64_t>(kVertexCount) * 4);
    material.resize(static_cast<int64_t>(kVertexCount) * 4);
    uv.resize(static_cast<int64_t>(kVertexCount) * 4);
    for (int i = 0; i < kVertexCount; ++i) {
        positions.set(i, godot::Vector3(float(i), 0.0f, 0.0f));
        for (int b = 0; b < 4; ++b) {
            light.set(i * 4 + b, static_cast<uint8_t>(i * 4 + b));
            material.set(i * 4 + b, static_cast<uint8_t>(255 - i));
            uv.set(i * 4 + b, static_cast<uint8_t>(i + b));
        }
        indices.set(i, i);
    }
    return positions.size() == kVertexCount && indices.size() == kIndexCount &&
           light.size() == static_cast<int64_t>(kVertexCount) * 4 &&
           material.size() == static_cast<int64_t>(kVertexCount) * 4 &&
           uv.size() == static_cast<int64_t>(kVertexCount) * 4 && positions.ptr() != nullptr &&
           light.ptr() != nullptr &&
           material.ptr() != nullptr && uv.ptr() != nullptr && indices.ptr() != nullptr;
}

Dictionary fail(Dictionary out, const String& why) {
    out["ok"] = false;
    out["detail"] = why;
    UtilityFunctions::print("seam FAILED: ", why);
    return out;
}

// Both sides are read back the same way, so a difference in how a path stored the
// surface shows up here. Indexing is only reached once the surface count and the
// array width have been checked: an empty Array indexed is a fault, and two empty
// Arrays are equal, which would let this pass having compared nothing.
bool arrays_match(const Array& a, const Array& b, String& detail) {
    if (a.size() != b.size()) {
        detail = String("array width ") + String::num_int64(a.size()) + " vs " +
                 String::num_int64(b.size());
        return false;
    }
    for (int i = 0; i < a.size(); ++i) {
        const Variant& left = a[i];
        const Variant& right = b[i];
        if (left.get_type() != right.get_type()) {
            detail = String("field ") + String::num_int64(i) + " type " +
                     String::num_int64(int(left.get_type())) + " vs " +
                     String::num_int64(int(right.get_type()));
            return false;
        }
        // Packed arrays compare by content; an empty slot on both sides is equal.
        if (left.get_type() != Variant::NIL && !(left == right)) {
            detail = String("field ") + String::num_int64(i) + " differs";
            return false;
        }
    }
    return true;
}

} // namespace

void RenderSeamProbe::_bind_methods() {
    godot::ClassDB::bind_method(godot::D_METHOD("compare_chunk_surface"),
                                &RenderSeamProbe::compare_chunk_surface);
}

Dictionary RenderSeamProbe::compare_chunk_surface() {
    Dictionary out;
    UtilityFunctions::print("seam stage 1: enter");
    RenderingServer* rs = RenderingServer::get_singleton();
    if (rs == nullptr) return fail(out, String("no RenderingServer (headless?)"));

    PackedVector3Array positions;
    PackedByteArray light;
    PackedByteArray material;
    PackedByteArray uv;
    PackedInt32Array indices;
    if (!fill_chunk_mesh(positions, light, material, uv, indices)) {
        return fail(out, String("the probe's own chunk mesh came out empty"));
    }
    UtilityFunctions::print("seam stage 2: filled ", positions.size(), " vertices");

    // Path A: exactly what the upload does today.
    const RID engine_mesh = rs->mesh_create();
    if (!engine_mesh.is_valid()) return fail(out, String("mesh_create returned no RID"));
    // The array must be full width before a slot is written: godot-cpp's
    // Array::operator[] on an out-of-range index hands back a null and the write
    // faults at 0x0, which is exactly what this probe did before it was sized.
    Array arrays;
    arrays.resize(Mesh::ARRAY_MAX);
    arrays[Mesh::ARRAY_VERTEX] = positions;
    arrays[Mesh::ARRAY_INDEX] = indices;
    arrays[Mesh::ARRAY_CUSTOM0] = light;
    arrays[Mesh::ARRAY_CUSTOM1] = material;
    arrays[Mesh::ARRAY_CUSTOM2] = uv;
    rs->mesh_add_surface_from_arrays(engine_mesh, RenderingServer::PRIMITIVE_TRIANGLES, arrays,
                                     Array(), Dictionary(),
                                     BitField<RenderingServer::ArrayFormat>(engine_format()));
    const int engine_surfaces = rs->mesh_get_surface_count(engine_mesh);
    UtilityFunctions::print("seam stage 3: engine surfaces ", engine_surfaces);
    if (engine_surfaces != 1) {
        rs->free_rid(engine_mesh);
        return fail(out, String("the engine path produced ") + String::num_int64(engine_surfaces) +
                             " surfaces, not 1 (dummy renderer?)");
    }

    // Path B: the same bytes and layout through the seam.
    GodotRenderDevice device;  // no scenario: nothing is instanced in this probe
    const render::MeshHandle seam_mesh = device.create_mesh();
    if (!seam_mesh.is_valid()) {
        rs->free_rid(engine_mesh);
        return fail(out, String("create_mesh returned an empty handle"));
    }
    render::VertexStream streams[render::kChunkStreamCount];
    const render::SurfaceView view = render::make_chunk_surface(
        streams, positions.ptr(), light.ptr(), material.ptr(), uv.ptr(),
        static_cast<uint32_t>(positions.size()), indices.ptr(),
        static_cast<uint32_t>(indices.size()), render::IndexFormat::kUint32);
    if (view.streams != streams || view.stream_count != render::kChunkStreamCount) {
        device.destroy_mesh(seam_mesh);
        rs->free_rid(engine_mesh);
        return fail(out, String("the surface view does not point at the probe's streams"));
    }
    const uint32_t device_surface = device.add_surface(seam_mesh, view);
    const RID seam_rid = device.mesh_rid(seam_mesh);
    const int device_surfaces = seam_rid.is_valid() ? rs->mesh_get_surface_count(seam_rid) : -1;
    UtilityFunctions::print("seam stage 4: device surface ", int64_t(device_surface),
                            " engine count ", device_surfaces);
    if (device_surface == UINT32_MAX || device_surfaces != 1) {
        device.destroy_mesh(seam_mesh);
        rs->free_rid(engine_mesh);
        return fail(out, String("the device path produced no surface (add_surface=") +
                             String::num_int64(device_surface) + ", count=" +
                             String::num_int64(device_surfaces) + ")");
    }

    // Read both back and compare. Every index below is guarded by the checks above
    // plus the width check inside arrays_match.
    String detail;
    const Array a = rs->mesh_surface_get_arrays(engine_mesh, 0);
    const Array b = rs->mesh_surface_get_arrays(seam_rid, 0);
    // Read the packed array itself: Array(packed) does not preserve the element
    // count the way the slot does, which is how a zero read back as zero on both
    // sides and would have made the comparison vacuous.
    auto vertex_count = [](const Array& arrays) -> int {
        if (arrays.size() <= Mesh::ARRAY_VERTEX) return 0;
        const Variant& slot = arrays[Mesh::ARRAY_VERTEX];
        if (slot.get_type() != Variant::PACKED_VECTOR3_ARRAY) return 0;
        return int(PackedVector3Array(slot).size());
    };
    const int vertex_a = vertex_count(a);
    const int vertex_b = vertex_count(b);
    const bool arrays_equal = a.size() == Mesh::ARRAY_MAX && b.size() == Mesh::ARRAY_MAX &&
                              arrays_match(a, b, detail);
    const bool vertices_ok = vertex_a == kVertexCount && vertex_b == kVertexCount;
    UtilityFunctions::print("seam stage 5: arrays ", a.size(), "/", b.size(), " vertices ",
                            vertex_a, "/", vertex_b, " equal ", arrays_equal, " ", detail);

    device.destroy_mesh(seam_mesh);
    rs->free_rid(engine_mesh);
    const bool handles_freed = device.no_live_handles();

    const bool ok = arrays_equal && vertices_ok && handles_freed;
    out["ok"] = ok;
    out["format_engine"] = -1;  // not queryable in this build
    out["format_device"] = -1;
    out["surfaces_equal"] = engine_surfaces == device_surfaces;
    out["arrays_equal"] = arrays_equal;
    out["vertices_engine"] = vertex_a;
    out["vertices_device"] = vertex_b;
    out["device_surface"] = int64_t(device_surface);
    out["device_handles_freed"] = handles_freed;
    out["detail"] = ok ? String("identical") : (detail.is_empty() ? String("vertices or leaks differ") : detail);
    return out;
}

} // namespace VoxelEngine
