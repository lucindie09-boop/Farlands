#version 450

// The first-person hand's fragment stage: the held block's own atlas layer per face, or a
// skin tone for the arm, times the light the eye is in. The game's viewmodel shader also
// adds the held item's emission; that is folded into the light the caller pushes.

layout(set = 0, binding = 0) uniform sampler2DArray blocks;

layout(push_constant) uniform Push {
    mat4 mvp;
    vec4 light;
    vec4 flags;
} pc;

layout(location = 0) in vec2 v_uv;
layout(location = 1) in float v_face;
layout(location = 2) in vec3 v_normal;

layout(location = 0) out vec4 out_colour;

void main() {
    vec3 colour;
    if (pc.flags.w > 0.5) {
        // 0 is the top face, 1 the bottom, 2 a side: the layers the caller pushed.
        float layer = v_face < 0.5 ? pc.flags.x : (v_face < 1.5 ? pc.flags.z : pc.flags.y);
        colour = texture(blocks, vec3(v_uv, layer)).rgb;
    } else {
        colour = pow(vec3(0.85, 0.65, 0.5), vec3(2.2));  // a screen colour, decoded
    }
    out_colour = vec4(colour * pc.light.rgb, 1.0);
}
