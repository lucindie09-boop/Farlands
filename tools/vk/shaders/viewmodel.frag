#version 450

// The first-person hand's fragment stage: the held block's own atlas layer per face, or a
// skin tone for the arm, times the light the eye is in. That light is the game's item model
// (`assets/shaders/item_lighting.gdshaderinc`, which both the item and the viewmodel shader
// include): the cell's own light, the smooth face shade, the darkness floor, then saturation
// and contrast. The game has no rim and no emission term -- the held block's glow is its own
// light level, which the caller already folds into `pc.light` -- so neither is drawn here.

layout(set = 0, binding = 0) uniform sampler2DArray blocks;

layout(push_constant) uniform Push {
    mat4 mvp;
    vec4 light;
    vec4 flags;
    vec4 finish;  // x saturation, y contrast, z darkness, w unused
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
        // The arm: the caller's own tone in the three slots the block's layers use, a screen
        // colour decoded the way the hand's skin was. The default is the tone this stage used
        // to carry, so a run that sets no skin draws what it drew before.
        colour = pow(max(pc.flags.xyz, vec3(0.0)), vec3(2.2));
    }
    // The item's face shade, from a normal that TURNS: the squared components are the weights
    // that keep the terrain's own table exact on the six axes (+/-X 0.6, top 1.0, bottom 0.5,
    // +/-Z 0.8) and slide continuously between them, so a swinging hand does not flicker as a
    // face crosses a threshold (`item_lighting.gdshaderinc`).
    vec3 normal = normalize(v_normal);
    float face_shade = 0.60 * normal.x * normal.x + 0.80 * normal.z * normal.z
                     + (0.75 + 0.25 * normal.y) * normal.y * normal.y;
    vec3 lit = colour * pc.light.rgb * face_shade;
    // The tinted floor where light cannot reach, then the same finishing the world takes.
    // Both are identity at their defaults (a black darkness and a grade of 1), so a run that
    // sets neither draws exactly what it drew before.
    float light_amount = clamp(max(max(pc.light.r, pc.light.g), pc.light.b), 0.0, 1.0);
    lit += colour * pc.finish.z * (1.0 - light_amount);
    lit = clamp(lit, 0.0, 1.0);
    float luma = dot(lit, vec3(0.299, 0.587, 0.114));
    lit = mix(vec3(luma), lit, pc.finish.x);
    lit = clamp((lit - 0.5) * pc.finish.y + 0.5, 0.0, 1.0);
    out_colour = vec4(lit, 1.0);
}
