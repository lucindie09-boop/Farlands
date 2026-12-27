#ifndef FARLANDS_MESH_STREAMS_HPP
#define FARLANDS_MESH_STREAMS_HPP

// The CPU side of a chunk surface as the bytes the render device takes, rather
// than as the engine's packed arrays.
//
// `render_device.hpp` already writes the contract down -- four streams
// (position 12 B, light 4 B, material 4 B, uv 4 B), 24 bytes per vertex, and the
// indices beside them. This header is that contract with memory behind it, and
// it names no engine type so the test binary and the fuzz harness can build one.
// Every width below is read out of `render_device.hpp`'s constants instead of
// being written again, so the two cannot drift.
//
// Why it exists: the vertex-to-bytes conversion (Q8.8 fixed point to float, the
// normal packed into a byte, the UV pair as halves) is mesh arithmetic, not
// engine work, and it lived in `mesh_manager_worker.cpp` mixed in with the
// packed-array fill. The fill is the adapter half and stays there until the
// render handle swap (M2) replaces the packed arrays; this is the half that
// survives it.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "render/render_device.hpp"

namespace VoxelEngine {

// ---------------------------------------------------------------------------
// Half floats
// ---------------------------------------------------------------------------

// IEEE-754 binary16, round to nearest, ties to even -- the conversion the
// engine's PackedByteArray::encode_half performs (Math::make_half_float), so a
// stream built here and the packed array the adapter derives from it carry the
// same bits for every value a UV can take. Infinities and NaNs are carried
// through rather than clamped: a NaN UV is a mesher bug to see in the data, not
// to hide by writing a zero.
[[nodiscard]] inline uint16_t half_bits(float value) {
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    const uint16_t sign = static_cast<uint16_t>((bits >> 16) & 0x8000u);
    const uint32_t exponent = (bits >> 23) & 0xFFu;
    const uint32_t mantissa = bits & 0x7FFFFFu;

    if (exponent == 0xFFu) {
        // Infinity, or a NaN which keeps a non-zero mantissa so it stays one.
        return static_cast<uint16_t>(sign | 0x7C00u | (mantissa != 0u ? 0x200u : 0u));
    }
    const int32_t unbiased = static_cast<int32_t>(exponent) - 127;
    if (unbiased > 15) return static_cast<uint16_t>(sign | 0x7C00u);  // overflow -> infinity
    if (unbiased < -25) return sign;                                 // underflow -> signed zero

    if (unbiased < -14) {
        // Subnormal half: the value is the 24 significant bits scaled into the
        // half's 2^-24 step, so the shift is -(exponent + 1) and leaves at most
        // ten bits. Rounding up out of this range lands on the smallest normal,
        // which is what the 0x400 the round can produce means.
        const uint32_t full = mantissa | 0x800000u;
        const uint32_t shift = static_cast<uint32_t>(-unbiased - 1);  // 1..24
        const uint32_t dropped = full & ((1u << shift) - 1u);
        const uint32_t halfway = 1u << (shift - 1);
        uint32_t result = full >> shift;
        if (dropped > halfway || (dropped == halfway && (result & 1u) != 0u)) ++result;
        return static_cast<uint16_t>(sign | result);
    }

    // Normal: the low 13 mantissa bits go, rounded to nearest even. A carry out
    // of the mantissa rolls into the exponent, which is the correct answer and
    // can reach infinity at the top of the range.
    const uint32_t half_exponent = static_cast<uint32_t>(unbiased + 15);
    const uint32_t dropped = mantissa & 0x1FFFu;
    uint32_t result = (half_exponent << 10) | (mantissa >> 13);
    if (dropped > 0x1000u || (dropped == 0x1000u && (result & 1u) != 0u)) ++result;
    return static_cast<uint16_t>(sign | result);
}

// One half, little-endian, which is the byte order of the streams (and of every
// platform this tree builds on).
inline void write_half(float value, uint8_t* out) {
    const uint16_t bits = half_bits(value);
    out[0] = static_cast<uint8_t>(bits & 0xFFu);
    out[1] = static_cast<uint8_t>(bits >> 8);
}

// The engine's normal encoding: one of the six axis directions, as the material
// stream's third byte (0/1 = +Y/-Y, 2/3 = +X/-X, 4/5 = +Z/-Z).
[[nodiscard]] inline uint8_t encode_normal_direction(int8_t nx, int8_t ny, int8_t nz) {
    if (ny > 0) return 0;
    if (ny < 0) return 1;
    if (nx > 0) return 2;
    if (nx < 0) return 3;
    if (nz > 0) return 4;
    return 5;
}

// ---------------------------------------------------------------------------
// The four streams and the indices
// ---------------------------------------------------------------------------

// A chunk surface before it reaches the device. The vectors are the owners; the
// pointers handed out live as long as this object and no longer, which is the
// same lifetime rule `render::SurfaceView` states.
class ChunkSurfaceStreams {
public:
    void clear() {
        positions_.clear();
        light_.clear();
        material_.clear();
        uv_.clear();
        indices_.clear();
        vertex_count_ = 0;
        index_count_ = 0;
    }

    // An empty surface is one with no vertices or no triangles: a mesher that
    // emitted vertices and then dropped its index list has a bug, and the engine
    // path treats that pair as empty too.
    [[nodiscard]] bool empty() const { return vertex_count_ == 0 || index_count_ == 0; }
    [[nodiscard]] uint32_t vertex_count() const { return vertex_count_; }
    [[nodiscard]] uint32_t index_count() const { return index_count_; }

    void reserve(uint32_t vertices, uint32_t indices) {
        positions_.reserve(static_cast<size_t>(vertices) * render::kChunkStreamStrides[0]);
        light_.reserve(static_cast<size_t>(vertices) * render::kChunkStreamStrides[1]);
        material_.reserve(static_cast<size_t>(vertices) * render::kChunkStreamStrides[2]);
        uv_.reserve(static_cast<size_t>(vertices) * render::kChunkStreamStrides[3]);
        indices_.reserve(indices);
    }

    // Appends one vertex of the mesher's own layout (mesh_types.hpp's Vertex):
    // Q8.8 fixed-point position, six-way normal, texture and emissive index, AO,
    // the four light channels and the UV pair. A template so this header does not
    // have to include the mesh header, which still names the engine behind its
    // fuzz guard; the field names are the mesher's, so the call is `append(v)`.
    template <typename VertexLike>
    void append_vertex(const VertexLike& v) {
        const size_t position_base =
            static_cast<size_t>(vertex_count_) * render::kChunkStreamStrides[0];
        const size_t light_base =
            static_cast<size_t>(vertex_count_) * render::kChunkStreamStrides[1];
        const size_t material_base =
            static_cast<size_t>(vertex_count_) * render::kChunkStreamStrides[2];
        const size_t uv_base =
            static_cast<size_t>(vertex_count_) * render::kChunkStreamStrides[3];

        positions_.resize(position_base + render::kChunkStreamStrides[0]);
        light_.resize(light_base + render::kChunkStreamStrides[1]);
        material_.resize(material_base + render::kChunkStreamStrides[2]);
        uv_.resize(uv_base + render::kChunkStreamStrides[3]);

        // Three floats, written through memcpy: a uint8_t vector is not required
        // to be aligned for a float, and this runs per vertex of every build.
        const float position[3] = {static_cast<float>(v.x) / 256.0f,
                                   static_cast<float>(v.y) / 256.0f,
                                   static_cast<float>(v.z) / 256.0f};
        std::memcpy(positions_.data() + position_base, position, sizeof(position));

        light_[light_base + 0] = v.light_r;
        light_[light_base + 1] = v.light_g;
        light_[light_base + 2] = v.light_b;
        light_[light_base + 3] = v.sky_light;

        material_[material_base + 0] = static_cast<uint8_t>(v.texture_index);
        material_[material_base + 1] = v.ao;
        // The normal byte's high bit is the model-atlas flag: the six direction
        // codes fill only the low three bits, and a baked-model vertex (the
        // campfire's) sets Vertex::normal_pad so the fragment shader samples the
        // 64 px model array instead of the 16 px block one.
        material_[material_base + 2] = static_cast<uint8_t>(
            encode_normal_direction(v.nx, v.ny, v.nz) | (v.normal_pad != 0 ? 0x80 : 0));
        material_[material_base + 3] = v.emissive_index;

        uint8_t uv[4];
        write_half(v.u, uv);
        write_half(v.v, uv + 2);
        std::memcpy(uv_.data() + uv_base, uv, sizeof(uv));

        ++vertex_count_;
    }

    void append_index(uint32_t index) {
        indices_.push_back(index);
        ++index_count_;
    }

    void append_indices(const uint32_t* indices, size_t count) {
        if (indices == nullptr || count == 0) return;
        indices_.insert(indices_.end(), indices, indices + count);
        index_count_ += static_cast<uint32_t>(count);
    }

    // Appends another surface's geometry, moved by (ox, oy, oz) blocks.
    //
    // This is the far region's merge: a merged region surface is its children's
    // vertices at their chunk offsets and their indices re-based onto the end of
    // the surface so far. The packed arrays did the same thing vertex by vertex
    // in `append_packed_mesh_data`; the arithmetic is identical, the offset is a
    // float add in the same order, so the merged bytes are the same bytes.
    void append_stream(const ChunkSurfaceStreams& src, int32_t ox, int32_t oy, int32_t oz) {
        if (src.empty()) return;
        const uint32_t base = vertex_count_;
        const uint32_t added = src.vertex_count_;
        const size_t base_position = static_cast<size_t>(base) * render::kChunkStreamStrides[0];
        positions_.resize(base_position + static_cast<size_t>(added) * render::kChunkStreamStrides[0]);
        light_.resize(static_cast<size_t>(base + added) * render::kChunkStreamStrides[1]);
        material_.resize(static_cast<size_t>(base + added) * render::kChunkStreamStrides[2]);
        uv_.resize(static_cast<size_t>(base + added) * render::kChunkStreamStrides[3]);

        const float offset[3] = {static_cast<float>(ox), static_cast<float>(oy),
                                 static_cast<float>(oz)};
        for (uint32_t i = 0; i < added; ++i) {
            float xyz[3];
            std::memcpy(xyz, src.positions_.data() + static_cast<size_t>(i) * render::kChunkStreamStrides[0],
                        sizeof(xyz));
            xyz[0] += offset[0];
            xyz[1] += offset[1];
            xyz[2] += offset[2];
            std::memcpy(positions_.data() + base_position +
                            static_cast<size_t>(i) * render::kChunkStreamStrides[0],
                        xyz, sizeof(xyz));
            std::memcpy(light_.data() + static_cast<size_t>(base + i) * render::kChunkStreamStrides[1],
                        src.light_.data() + static_cast<size_t>(i) * render::kChunkStreamStrides[1],
                        render::kChunkStreamStrides[1]);
            std::memcpy(material_.data() + static_cast<size_t>(base + i) * render::kChunkStreamStrides[2],
                        src.material_.data() + static_cast<size_t>(i) * render::kChunkStreamStrides[2],
                        render::kChunkStreamStrides[2]);
            std::memcpy(uv_.data() + static_cast<size_t>(base + i) * render::kChunkStreamStrides[3],
                        src.uv_.data() + static_cast<size_t>(i) * render::kChunkStreamStrides[3],
                        render::kChunkStreamStrides[3]);
        }
        vertex_count_ += added;

        indices_.reserve(indices_.size() + src.indices_.size());
        for (uint32_t index : src.indices_) {
            indices_.push_back(index + base);
        }
        index_count_ += src.index_count_;
    }

    [[nodiscard]] const uint8_t* position_bytes() const { return positions_.data(); }
    [[nodiscard]] const uint8_t* light_bytes() const { return light_.data(); }
    [[nodiscard]] const uint8_t* material_bytes() const { return material_.data(); }
    [[nodiscard]] const uint8_t* uv_bytes() const { return uv_.data(); }
    [[nodiscard]] const uint32_t* index_data() const { return indices_.data(); }

    [[nodiscard]] size_t byte_size() const {
        return positions_.size() + light_.size() + material_.size() + uv_.size() +
               indices_.size() * sizeof(uint32_t);
    }

    // The device's view of all five buffers at once. `streams` is the caller's
    // array and must outlive the returned view; an empty surface returns an empty
    // view rather than one pointing at nothing.
    [[nodiscard]] render::SurfaceView surface(
        render::VertexStream (&streams)[render::kChunkStreamCount]) const {
        if (empty()) return render::SurfaceView{};
        return render::make_chunk_surface(streams, positions_.data(), light_.data(),
                                          material_.data(), uv_.data(), vertex_count_,
                                          indices_.data(), index_count_,
                                          render::IndexFormat::kUint32);
    }

private:
    std::vector<uint8_t> positions_;
    std::vector<uint8_t> light_;
    std::vector<uint8_t> material_;
    std::vector<uint8_t> uv_;
    std::vector<uint32_t> indices_;
    uint32_t vertex_count_ = 0;
    uint32_t index_count_ = 0;
};

// The device's own statement of the per-vertex size, checked where the streams
// are built rather than trusted: a fifth stream or a re-sized one is a change to
// the layout, and it should break here as well as in render_device's test.
static_assert(render::kChunkVertexBytes ==
                  render::kChunkStreamStrides[0] + render::kChunkStreamStrides[1] +
                      render::kChunkStreamStrides[2] + render::kChunkStreamStrides[3],
              "the four chunk streams no longer add up to kChunkVertexBytes");

// A whole built mesh, streamed. Empty in, empty out -- the same rule the packed
// fill applied, so a caller cannot get a surface with vertices and no indices.
template <typename VertexLike>
[[nodiscard]] ChunkSurfaceStreams pack_chunk_streams(const std::vector<VertexLike>& vertices,
                                                     const std::vector<uint32_t>& indices) {
    ChunkSurfaceStreams out;
    if (vertices.empty() || indices.empty()) return out;
    out.reserve(static_cast<uint32_t>(vertices.size()), static_cast<uint32_t>(indices.size()));
    for (const VertexLike& v : vertices) out.append_vertex(v);
    out.append_indices(indices.data(), indices.size());
    return out;
}

} // namespace VoxelEngine

#endif // FARLANDS_MESH_STREAMS_HPP
