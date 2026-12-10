#version 450

// -----------------------------------------------------------------------------
// V1's overlay vertex shader: the block outline, its fill and the crosshair.
//
// One shader serves all three because they are flat-coloured geometry in the same
// vertex format (position, rgba colour). The difference is the matrix: the world
// marks take the camera's view-projection, while the crosshair is already in clip
// space and gets the identity. The alpha is the menu's opacity row; the pipeline
// blends it over what is behind.
// -----------------------------------------------------------------------------

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec4 in_colour;

layout(push_constant) uniform Push {
    mat4 model_view_projection;
} pc;

layout(location = 0) out vec4 v_colour;

void main() {
    v_colour = in_colour;
    gl_Position = pc.model_view_projection * vec4(in_position, 1.0);
}
