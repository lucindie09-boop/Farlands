#version 450

// The extensions and the pull fetch come first: #extension directives must
// precede every declaration, including the environment block's.
#include "vertex_fetch.glslinc"
#include "environment.glslinc"

// The water surface, in the world. Same four streams and same parameter block as
// the terrain (see chunk.vert and vertex_fetch.glslinc): a liquid face is an
// ordinary chunk vertex, and the only thing the fragment stage needs beyond it
// is the world position for the fog.
//
// The ripple the game's water shader has is in the FRAGMENT stage here, not on the
// vertices: that shader's `world_bend_sway` only moves a vertex when World Bend is on,
// and that effect is off in the game's defaults (see voxel_shader_water.gdshader).

layout(location = 0) out vec4 v_light;
layout(location = 1) out vec4 v_material;
layout(location = 2) out vec2 v_uv;
layout(location = 3) out vec3 v_world;

void main() {
    vec3 in_position;
    vec4 in_light;
    vec4 in_material;
    vec2 in_uv;
    vec3 origin;
    pull_vertex(in_position, in_light, in_material, in_uv, origin);
    v_light = in_light;
    v_material = in_material;
    v_uv = in_uv;
    v_world = in_position + origin;
    // The same bend as the ground, at the same sway: the game's `world_bend_sway` uniform is
    // declared and never set, so it is 0 (`voxel_shader_water.gdshader`), and the terrain's own
    // vertex passes 0 too. A water-only sway would open the shoreline the two meshes share.
    const vec3 world = in_position + origin;
    const vec3 bent = horizon_world(bend_world(world, 0.0, env.effects.z));
    gl_Position = env.view_projection * vec4(bent, 1.0);
}
