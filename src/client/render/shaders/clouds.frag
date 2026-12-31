#version 450

// The cloud shell's fragment stage.
//
// The opacity is 0.82, the cloud colour from the day and night colours, the
// per-face shade (top 1.0, bottom 0.5, walls 0.6 and 0.8) and the closed shell's rule --
// a face whose normal points away from the eye is the inside of the volume and is not
// drawn. The mask is the geometry, so there is no sampler and no UV.
//
// The cloud material is unfogged, so no fog is applied here.

layout(push_constant) uniform Push {
    mat4 view_projection;
    vec4 origin;
    vec4 params;
    vec4 motion;    // x the wind offset, yzw the eye
    vec4 sky;       // rgb horizon colour
} pc;

layout(location = 0) in vec3 v_world;
layout(location = 1) in vec3 v_normal;
layout(location = 2) in float v_shade;

layout(location = 0) out vec4 out_color;

void main() {
    // The volume is a closed shell: do not draw its inside faces. The vertex
    // normal is the test's normal, because the interpolated one is flipped on the
    // back faces.
    if (dot(normalize(v_normal), normalize(pc.motion.yzw - v_world)) < 0.0) {
        discard;
    }
    const vec3 eye = pc.motion.yzw;
    const float tile_half = pc.origin.w;

    // Distance fade: the deck dissolves into the sky over the last stretch of
    // the tile, and its colour slides toward the horizon colour as it goes.
    const float reach = length(v_world.xz - eye.xz);
    const float far_fade = smoothstep(tile_half * 0.65, tile_half * 0.98, reach);

    // Nearby transparency: within a body's depth of a cloud the deck thins, so
    // looking up through it does not white out.
    const float close = 1.0 - smoothstep(0.0, 64.0, length(v_world - eye));

    // Story-mode top fade: the slab's upper part fades as the camera sits below
    // the layer and returns as it climbs through the band, so from the ground
    // the deck reads as its underside and from above as a full slab. The fade
    // ramps smoothly over the top half of the slab (thickness is
    // kCloudThickness, 4.0), like their per-vertex gate interpolating.
    const float climb = clamp((pc.origin.y + 8.0 - eye.y) / 12.0, 0.0, 1.0);
    const float top = smoothstep(pc.origin.y + 2.0, pc.origin.y + 4.0, v_world.y);

    const float alpha = pc.params.a * (1.0 - far_fade) * (1.0 - 0.7 * close) *
                        (1.0 - top * climb * climb);
    // Skip fragments too faint to see: the depth prepass runs this same shader,
    // so the discard keeps invisible fragments from planting depth as well.
    if (alpha < 0.01) {
        discard;
    }
    const vec3 color = mix(pc.params.rgb * v_shade, pc.sky.rgb, far_fade * 0.85);
    out_color = vec4(color, alpha);
}
