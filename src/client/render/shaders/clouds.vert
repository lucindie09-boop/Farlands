#version 450

// The cloud shell. The volume is drawn as closed geometry -- a greedy top and bottom
// plus a wall on every cloud edge -- built by
// `render/clouds`, so this vertex shader only places it: the tile origin and the layer
// height come from the push constant, and the wind moves the whole volume.

layout(push_constant) uniform Push {
    mat4 view_projection;
    vec4 origin;    // xyz tile origin (y = layer height), w = half size
    vec4 params;    // xyz cloud colour, w opacity
    vec4 motion;    // x the wind offset in blocks, yzw the eye
    vec4 sky;       // rgb horizon colour
} pc;

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in float in_shade;
layout(location = 3) in float in_wall;

// The depth pass and the colour pass must land on the same depth.
invariant gl_Position;

layout(location = 0) out vec3 v_world;
layout(location = 1) out vec3 v_normal;
layout(location = 2) out float v_shade;

void main() {
    vec3 world = in_position + pc.origin.xyz;
    world.x += pc.motion.x;
    v_world = world;
    v_normal = in_normal;
    v_shade = in_shade;
    gl_Position = pc.view_projection * vec4(world, 1.0);
}
