#version 450

// The port of `assets/shaders/clouds.gdshader`, for the one quad this build draws.
//
// Kept: the mask's alpha, the game's 0.82 opacity, the cloud colour from the day and
// night colours, and the nearest sampler that keeps the edges as cells.
// Not kept: the extruded four-block volume and its side walls, which need the greedy
// mesh `CloudLayerDetail::build_cloud_mesh` builds and a mesh upload this pass does
// not have. The upper cloud layers are not drawn either.
//
// The game's cloud material has `fog_disabled`, so no fog is applied here.

layout(location = 0) in vec2 v_uv;

layout(push_constant) uniform Push {
    mat4 view_projection;
    vec4 origin;
    vec4 params;
    vec4 motion;
} pc;

layout(binding = 0) uniform sampler2D u_mask;

layout(location = 0) out vec4 out_color;

void main() {
    const float mask = texture(u_mask, v_uv).a;
    if (mask <= 0.0) {
        discard;
    }
    out_color = vec4(pc.params.rgb, mask * pc.params.w);
}
