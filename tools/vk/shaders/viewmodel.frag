#version 450

// The first-person hand's fragment stage: the held block's own atlas layer per face, the
// player's skin atlas for the arm's sleeve, or a flat skin tone when no skin is loaded, times
// the light the game's item model gives it.
//
// The model is `assets/shaders/item_lighting.gdshaderinc` verbatim, which both the item and
// the viewmodel shader include in the game: the cell's own light (`vm.item_light`, eased the
// way `push_world_lighting` eases it), the smooth face shade, the sky term tinted by the
// warmth, the player's own glow and the entity lights on the game's quadratic falloff, the
// darkness floor, then saturation and contrast. The game has no rim and no emission term --
// a held torch is lit by the player glow it claims -- so neither is drawn here.
//
// `flags.w` picks the draw: 0 the arm's tone, 1 an item sprite (alpha-scissored at the
// game's 0.5), 2 the arm's sleeve read from the skin atlas (binding 1), 3 a block's layers.
// The arm's material is `viewmodel_shader.gdshader` with the skin texture on it
// (`viewmodel_arm.cpp:apply_skin`), and it runs this same light model.
//
// The hand's vertices are view-space, so the world position the lights measure against is
// rebuilt here: the camera basis rides the frame UBO (set 0 binding 2) and the eye is
// `env.camera`. The jitter offset the view matrix carries is ignored -- centimetres against
// radii of six blocks.

#include "environment.glslinc"

layout(set = 0, binding = 0) uniform sampler2DArray blocks;
layout(set = 0, binding = 1) uniform sampler2D skin_atlas;
layout(set = 0, binding = 2) uniform ViewmodelFrame {
    vec4 item_light;   // rgb block light, a sky light -- kBlockBrightness-mapped, eased
    vec4 cam_right;    // the camera's basis in world space, xyz only
    vec4 cam_up;
    vec4 cam_back;     // the view's -Z axis
} vm;

layout(push_constant) uniform Push {
    mat4 mvp;
    vec4 flags;
} pc;

layout(location = 0) in vec2 v_uv;
layout(location = 1) in float v_face;
layout(location = 2) in vec3 v_normal;
layout(location = 3) in vec3 v_view_pos;

layout(location = 0) out vec4 out_colour;

void main() {
    vec3 colour;
    const float mode = pc.flags.w;
    if (mode > 1.5 && mode < 2.5) {
        // The arm's sleeve: its own island of the skin atlas, the uv already in the hand's
        // vertices (`ui/arm_sleeve_uv.hpp`). A texel the skin leaves unpainted (or the white
        // stand-in the binding holds before a skin loads) is the flat tone, the way the body's
        // faces fall back to the palette.
        vec4 texel = texture(skin_atlas, v_uv);
        vec3 tone = pow(max(pc.flags.xyz, vec3(0.0)), vec3(2.2));
        colour = texel.a < 0.5 ? tone : texel.rgb;
    } else if (mode > 0.5) {
        // 0 is the top face, 1 the bottom, 2 a side: the layers the caller pushed. For a
        // block the caller pushes the game's one held-block texture (the side's) into all
        // three, so every face reads it, as the game's item shader does.
        float layer = v_face < 0.5 ? pc.flags.x : (v_face < 1.5 ? pc.flags.z : pc.flags.y);
        vec4 texel = texture(blocks, vec3(v_uv, layer));
        // The item's sprite silhouette: the game's alpha_scissor, 0.5 for an item (mode 1)
        // and 0.0 for a block (mode 3), clipping rather than blending.
        if (mode < 1.5 && texel.a < 0.5) {
            discard;
        }
        colour = texel.rgb;
    } else {
        // The arm: the caller's own tone in the three slots the block's layers use, a screen
        // colour decoded the way the hand's skin was. The default is the tone this stage used
        // to carry, so a run that sets no skin draws what it drew before.
        colour = pow(max(pc.flags.xyz, vec3(0.0)), vec3(2.2));
    }

    // Where the fragment stands in the world, for the lights' falloff.
    vec3 world_pos = env.camera.xyz + vm.cam_right.xyz * v_view_pos.x +
                     vm.cam_up.xyz * v_view_pos.y + vm.cam_back.xyz * v_view_pos.z;

    // The item's face shade, from a normal that TURNS: the squared components are the weights
    // that keep the terrain's own table exact on the six axes (+/-X 0.6, top 1.0, bottom 0.5,
    // +/-Z 0.8) and slide continuously between them, so a swinging hand does not flicker as a
    // face crosses a threshold (`item_lighting.gdshaderinc`).
    vec3 normal = normalize(v_normal);
    float face_shade = 0.60 * normal.x * normal.x + 0.80 * normal.z * normal.z
                     + (0.75 + 0.25 * normal.y) * normal.y * normal.y;

    // The sky half of the light, tinted by `sky_warmth`: warm near the horizon, and for the
    // world a cream even at noon -- `mix(1, warmth, intensity) * intensity * colour`, the
    // same value the terrain material is fed.
    float sky_brightness = vm.item_light.a * env.sun_direction.w;
    vec3 sky_temp = mix(vec3(1.0), env.sky_warmth.rgb, env.sun_direction.w);
    vec3 combined = max(vm.item_light.rgb, sky_temp * sky_brightness * env.sky_light_color.rgb);

    // The glow that follows the player (`player_light_*`), on the same falloff the terrain
    // takes -- a torch in the hand claims it, so the hand lights itself the way the game does.
    combined = max(combined, player_light_glow(world_pos));

    // ...and the moving entity lights, so a hand beside a goblin's torch is lit by it --
    // `entity_light` maxes each light into the running best, the game's own combine.
    combined = max(combined, entity_light(world_pos));

    vec3 lit = colour * combined * face_shade;

    // The tinted floor where light cannot reach, then the same finishing the world takes --
    // the environment's own rows, so a hand and the ground it covers grade together. Both
    // are identity at their defaults (a black darkness and a grade of 1).
    float light_amount = clamp(max(max(combined.r, combined.g), combined.b), 0.0, 1.0);
    lit += colour * env.darkness.rgb * (1.0 - light_amount);
    lit = clamp(lit, 0.0, 1.0);
    float luma = dot(lit, vec3(0.299, 0.587, 0.114));
    lit = mix(vec3(luma), lit, env.grade.x);
    lit = clamp((lit - 0.5) * env.grade.y + 0.5, 0.0, 1.0);
    out_colour = vec4(lit, 1.0);
}
