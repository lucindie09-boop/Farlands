#version 450

// -----------------------------------------------------------------------------
// V1's overlay vertex shader: the block outline and the crosshair.
//
// One shader serves both because both are flat-coloured geometry in the same
// vertex format (position, colour). The difference is the matrix: the outline's
// push constant is the camera's view-projection times the block's translation,
// while the crosshair is already in clip space and gets the identity. A second
// shader for the reticle would be the same nine lines with a different mat4.
// -----------------------------------------------------------------------------

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec3 in_colour;

layout(push_constant) uniform Push {
    mat4 model_view_projection;
} pc;

layout(location = 0) out vec3 v_colour;

void main() {
    v_colour = in_colour;
    gl_Position = pc.model_view_projection * vec4(in_position, 1.0);
}
