#version 450

// The textured body's fragment stage. `source` 0 reads the skin atlas at the vertex's layer,
// 1 reads the world's block array (a held block or an item sprite), 2 is the plain colour a
// face falls back to. Alpha under the 0.5 cutout is discarded.
//
// The light is the model the body, item and viewmodel shaders share: the cell's own light
// (`v_light`, rgb block and a sky,
// already through the mesher's brightness curve), the sky half tinted by the hour, the
// player's glow and the moving entity lights on their quadratic falloffs, the tinted floor
// where no light reaches, then the world's saturation and contrast. A face shade is NOT here:
// the CPU folded it into `v_colour`, because this pass carries no normals.

#include "environment.glslinc"

layout(set = 0, binding = 0) uniform sampler2DArray skins;
layout(set = 0, binding = 1) uniform sampler2DArray blocks;

layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec3 v_colour;
layout(location = 2) in float v_layer;
layout(location = 3) in float v_source;
layout(location = 4) in vec4 v_light;
layout(location = 5) in vec3 v_world;
layout(location = 6) in float v_flash;

layout(location = 0) out vec4 out_colour;

void main() {
    vec4 texel;
    if (v_source < 0.5) {
        texel = texture(skins, vec3(v_uv, v_layer));
    } else if (v_source < 1.5) {
        texel = texture(blocks, vec3(v_uv, v_layer));
    } else if (v_source < 2.5) {
        texel = vec4(1.0);
    } else {
        texel = vec4(1.0);
    }
    if (texel.a < 0.5) discard;
    // A landed hit floods the body red: the brightest channel survives and the other
    // two die, the same rule `mob_shade::hit_tint` applies on the CPU paths, so a
    // body flashes as itself in red light instead of as a pasted silhouette.
    float peak = max(texel.r, max(texel.g, texel.b));
    texel.rgb = mix(texel.rgb, vec3(peak, 0.0, 0.0), clamp(v_flash, 0.0, 1.0));
    vec3 colour = texel.rgb * v_colour;

    // The sky half of the light, tinted by `sky_warmth`: warm near the horizon, and for the
    // world a cream even at noon -- the same value the terrain and the held item are fed.
    float sky_brightness = v_light.a * env.sun_direction.w;
    vec3 sky_temp = mix(vec3(1.0), env.sky_warmth.rgb, env.sun_direction.w);
    vec3 combined = max(v_light.rgb, sky_temp * sky_brightness * env.sky_light_color.rgb);

    // The glow that follows the player and the moving entity lights -- a body's own offhand
    // torch reaches it through `env.lights`, the same four the terrain takes.
    combined = max(combined, player_light_glow(v_world));
    combined = max(combined, entity_light(v_world));

    vec3 lit = colour * combined;

    // The tinted floor where light cannot reach, then the terrain's finishing: the same
    // texel in the same light reads the same lying on the ground, in a body's hand, or on
    // a mob's back. Both are identity at their defaults.
    float light_amount = clamp(max(max(combined.r, combined.g), combined.b), 0.0, 1.0);
    lit += colour * env.darkness.rgb * (1.0 - light_amount);
    lit = clamp(lit, 0.0, 1.0);
    float luma = dot(lit, vec3(0.299, 0.587, 0.114));
    lit = mix(vec3(luma), lit, env.grade.x);
    lit = clamp((lit - 0.5) * env.grade.y + 0.5, 0.0, 1.0);
    out_colour = vec4(lit, 1.0);
}
