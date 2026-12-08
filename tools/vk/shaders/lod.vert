#version 450

// -----------------------------------------------------------------------------
// V1's far-field vertex stage: the port of the `vertex()` in
// `assets/shaders/lod_grid.gdshader`, which is the original and the authority for
// every decision below.
//
// The four streams are the far field's own layout (`render::kLodStream*` in
// render/render_device.hpp), not the chunk one: 44 bytes a vertex, deindexed
// triangle soup -- six vertices a quad and no index buffer, so the device draws it
// with `vkCmdDraw` rather than `vkCmdDrawIndexed`.
//
//   location 0  float32x3  position  WORLD coordinates already. The merge appends
//                                    every tile's geometry in world space and the
//                                    instance transform is identity, which is why
//                                    the game's shader can read VERTEX.xz there and
//                                    this one carries the same thing through.
//   location 1  float32x4  colour    rgb = the baked face constant
//                                    (lod_surface.hpp's face_shade and
//                                    concavity_shade), a = the biome blend weight
//   location 2  float32x2  uv        world-BLOCK texture coordinates: one texture
//                                    repeat per block, the same mapping a chunk
//                                    face uses, so the sampler takes the mip the
//                                    quad's own width earns
//   location 3  float32x2  uv2       x = the texture-array layer, y = water + 2 *
//                                    layer2 (packed by lod_grid_upload.cpp)
//
// The push block is shared with the fragment stage and with the render device;
// `vk_lod_pipeline.cpp` declares the same 88 bytes as its range. Change one and
// the other two stop agreeing about where a parameter lands.
// -----------------------------------------------------------------------------

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec4 in_color;
layout(location = 2) in vec2 in_uv;
layout(location = 3) in vec2 in_uv2;

layout(push_constant) uniform Push {
    mat4 model_view_projection;  // offset 0,  column-major
    vec2 clip_center;            // offset 64, world XZ of the loaded world's disc
    float clip_radius;           // offset 72, blocks; 0 disables the clip
    float water_layer;           // offset 76, the layer a liquid quad wears
    float fog_end;               // offset 80, blocks
    float fog_begin;             // offset 84, blocks
} pc;

layout(location = 0) out vec4 v_color;
layout(location = 1) out vec2 v_uv;
layout(location = 2) out vec2 v_uv2;
// The game's `varying vec2 world_xz`: the clip disc is a test on WORLD position,
// and the fragment stage's own position is view space, so the world coordinate has
// to be carried from here.
layout(location = 3) out vec2 v_world_xz;

void main() {
    v_color = in_color;
    v_uv = in_uv;
    v_uv2 = in_uv2;
    v_world_xz = in_position.xz;
    gl_Position = pc.model_view_projection * vec4(in_position, 1.0);
}
