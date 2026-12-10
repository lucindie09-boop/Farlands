#version 450

// The port of `assets/shaders/clouds.gdshader`.
//
// Kept: the game's 0.82 opacity, the cloud colour from the day and night colours, the
// per-face shade (top 1.0, bottom 0.5, walls 0.6 and 0.8) and the closed shell's rule --
// a face whose normal points away from the eye is the inside of the volume and is not
// drawn. The mask is the geometry now, so there is no sampler and no UV.
//
// The game's cloud material has `fog_disabled`, so no fog is applied here.

layout(push_constant) uniform Push {
    mat4 view_projection;
    vec4 origin;
    vec4 params;
    vec4 motion;    // x the wind offset, yzw the eye
} pc;

layout(location = 0) in vec3 v_world;
layout(location = 1) in vec3 v_normal;
layout(location = 2) in float v_shade;

layout(location = 0) out vec4 out_color;

void main() {
    // The volume is a closed shell: do not draw its inside faces. The game uses the
    // vertex normal for the same test, because the interpolated one is flipped on the
    // back faces.
    if (dot(normalize(v_normal), normalize(pc.motion.yzw - v_world)) < 0.0) {
        discard;
    }
    out_color = vec4(pc.params.rgb * v_shade, pc.params.a);
}
