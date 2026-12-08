#include "render_device_godot_surface.hpp"

#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>

#include <cstring>

using godot::Color;
using godot::Mesh;
using godot::PackedByteArray;
using godot::PackedColorArray;
using godot::PackedInt32Array;
using godot::PackedVector2Array;
using godot::PackedVector3Array;
using godot::RenderingServer;

namespace VoxelEngine {
namespace {

// One attribute, in whichever of its carriers the stream declares.
void add_attribute(const render::VertexStream& stream, godot::Array& arrays, int64_t& fmt) {
    const size_t count = static_cast<size_t>(stream.count);
    switch (stream.usage) {
        case render::AttributeUsage::kPosition: {
            PackedVector3Array positions;
            positions.resize(static_cast<int64_t>(stream.count));
            std::memcpy(positions.ptrw(), stream.data, count * sizeof(float) * 3);
            arrays[Mesh::ARRAY_VERTEX] = positions;
            fmt |= RenderingServer::ARRAY_FORMAT_VERTEX;
        } break;
        case render::AttributeUsage::kLight: {
            PackedByteArray bytes;
            bytes.resize(static_cast<int64_t>(stream.count) * 4);
            std::memcpy(bytes.ptrw(), stream.data, count * 4);
            arrays[Mesh::ARRAY_CUSTOM0] = bytes;
            fmt |= RenderingServer::ARRAY_FORMAT_CUSTOM0;
            fmt |= static_cast<int64_t>(RenderingServer::ARRAY_CUSTOM_RGBA8_UNORM)
                   << RenderingServer::ARRAY_FORMAT_CUSTOM0_SHIFT;
        } break;
        case render::AttributeUsage::kMaterial: {
            PackedByteArray bytes;
            bytes.resize(static_cast<int64_t>(stream.count) * 4);
            std::memcpy(bytes.ptrw(), stream.data, count * 4);
            arrays[Mesh::ARRAY_CUSTOM1] = bytes;
            fmt |= RenderingServer::ARRAY_FORMAT_CUSTOM1;
            fmt |= static_cast<int64_t>(RenderingServer::ARRAY_CUSTOM_RGBA8_UNORM)
                   << RenderingServer::ARRAY_FORMAT_CUSTOM1_SHIFT;
        } break;
        case render::AttributeUsage::kUv: {
            // Two carriers for one usage: the chunk mesher hands over two halves in
            // custom2, the far field two floats in the engine's own TEX_UV.
            if (stream.format == render::AttributeFormat::kFloat32x2) {
                PackedVector2Array uvs;
                uvs.resize(static_cast<int64_t>(stream.count));
                std::memcpy(uvs.ptrw(), stream.data, count * 8);
                arrays[Mesh::ARRAY_TEX_UV] = uvs;
                fmt |= RenderingServer::ARRAY_FORMAT_TEX_UV;
                break;
            }
            PackedByteArray bytes;
            bytes.resize(static_cast<int64_t>(stream.count) * 4);
            std::memcpy(bytes.ptrw(), stream.data, count * 4);
            arrays[Mesh::ARRAY_CUSTOM2] = bytes;
            fmt |= RenderingServer::ARRAY_FORMAT_CUSTOM2;
            fmt |= static_cast<int64_t>(RenderingServer::ARRAY_CUSTOM_RG_HALF)
                   << RenderingServer::ARRAY_FORMAT_CUSTOM2_SHIFT;
        } break;
        case render::AttributeUsage::kUv2: {
            PackedVector2Array layers;
            layers.resize(static_cast<int64_t>(stream.count));
            std::memcpy(layers.ptrw(), stream.data, count * 8);
            arrays[Mesh::ARRAY_TEX_UV2] = layers;
            fmt |= RenderingServer::ARRAY_FORMAT_TEX_UV2;
        } break;
        case render::AttributeUsage::kColor: {
            // The chunk surface carries its colour in the light stream; the far
            // field's is a real colour array. A float stream copies straight across,
            // an RGBA8 one is expanded, because the engine's colour array holds
            // Color rather than four bytes.
            PackedColorArray colors;
            colors.resize(static_cast<int64_t>(stream.count));
            if (stream.format == render::AttributeFormat::kFloat32x4) {
                std::memcpy(colors.ptrw(), stream.data, count * 16);
            } else {
                const uint8_t* source = static_cast<const uint8_t*>(stream.data);
                Color* target = colors.ptrw();
                for (size_t v = 0; v < count; ++v) {
                    const uint8_t* px = source + v * 4;
                    target[v] = Color(px[0] / 255.0f, px[1] / 255.0f, px[2] / 255.0f,
                                      px[3] / 255.0f);
                }
            }
            arrays[Mesh::ARRAY_COLOR] = colors;
            fmt |= RenderingServer::ARRAY_FORMAT_COLOR;
        } break;
    }
}

void add_indices(const render::SurfaceView& surface, godot::Array& arrays, int64_t& fmt) {
    if (surface.index_bytes == nullptr || surface.index_count == 0) return;
    PackedInt32Array indices;
    indices.resize(static_cast<int64_t>(surface.index_count));
    if (surface.index_format == render::IndexFormat::kUint32) {
        std::memcpy(indices.ptrw(), surface.index_bytes,
                    static_cast<size_t>(surface.index_count) * 4);
    } else {
        const uint16_t* source = static_cast<const uint16_t*>(surface.index_bytes);
        int32_t* target = indices.ptrw();
        for (uint32_t i = 0; i < surface.index_count; ++i) {
            target[i] = static_cast<int32_t>(source[i]);
        }
    }
    arrays[Mesh::ARRAY_INDEX] = indices;
    fmt |= RenderingServer::ARRAY_FORMAT_INDEX;
}

} // namespace

bool build_surface_arrays(const render::SurfaceView& surface, godot::Array& arrays,
                          int64_t& format) {
    // A surface with no position stream is not a surface (see the header).
    bool has_vertices = false;
    for (uint32_t i = 0; i < surface.stream_count; ++i) {
        const render::VertexStream& stream = surface.streams[i];
        if (stream.usage == render::AttributeUsage::kPosition && stream.data != nullptr &&
            stream.count > 0) {
            has_vertices = true;
            break;
        }
    }
    if (!has_vertices) return false;

    // Full width before any slot is written: godot-cpp's Array::operator[] on an
    // out-of-range index hands back a null and the write faults at 0x0.
    arrays.resize(Mesh::ARRAY_MAX);
    // The format the mesh manager already uploads with, so a chunk surface that goes
    // through here is byte-identical to one that does not. Compression is the
    // SURFACE's choice (see SurfaceView): the far field's colour is interpolated
    // across a tile and must stay float.
    format = surface.compress_attributes ? RenderingServer::ARRAY_FLAG_COMPRESS_ATTRIBUTES : 0;

    for (uint32_t i = 0; i < surface.stream_count; ++i) {
        const render::VertexStream& stream = surface.streams[i];
        if (stream.data == nullptr || stream.count == 0) continue;
        add_attribute(stream, arrays, format);
    }
    add_indices(surface, arrays, format);
    return true;
}

} // namespace VoxelEngine
