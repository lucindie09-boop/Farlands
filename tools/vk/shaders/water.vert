#version 450

#include "environment.glslinc"

// The water surface, in the world. Same four streams and same push constant as the
// terrain (see chunk.vert): a liquid face is an ordinary chunk vertex, and the only
// thing the fragment stage needs beyond it is the world position for the fog.
//
// The ripple the game's water shader has is in the FRAGMENT stage here, not on the
// vertices: that shader's `world_bend_sway` only moves a vertex when World Bend is on,
// and that effect is off in the game's defaults (see voxel_shader_water.gdshader).

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec4 in_light;
layout(location = 2) in vec4 in_material;
layout(location = 3) in vec2 in_uv;

// Same push constant as the terrain's (see chunk.vert): the drawable's translation
// alone, the view-projection being the environment's at set 1.
layout(push_constant) uniform Push {
    vec4 chunk_origin;
} pc;

layout(location = 0) out vec4 v_light;
layout(location = 1) out vec4 v_material;
layout(location = 2) out vec2 v_uv;
layout(location = 3) out vec3 v_world;

void main() {
    v_light = in_light;
    v_material = in_material;
    v_uv = in_uv;
    v_world = in_position + pc.chunk_origin.xyz;
    // The same bend as the ground, at the same sway: the game's `world_bend_sway` uniform is
    // declared and never set, so it is 0 (`voxel_shader_water.gdshader`), and the terrain's own
    // vertex passes 0 too. A water-only sway would open the shoreline the two meshes share.
    const vec3 world = in_position + pc.chunk_origin.xyz;
    const vec3 bent = horizon_world(bend_world(world, 0.0, env.effects.z));
    gl_Position = env.view_projection * vec4(bent, 1.0);
}
