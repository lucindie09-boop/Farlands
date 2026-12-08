#version 450

// -----------------------------------------------------------------------------
// V1's far-field fragment stage: the port of the `fragment()` in
// `assets/shaders/lod_grid.gdshader`. That file is the original, its comments are
// the reasoning, and this one keeps the behaviour it describes.
//
// Kept, unchanged in effect:
//   * the CLIP DISC, a discard against the loaded world's own radius. The tiles
//     are a square lattice that does not move; the world is a disc around the
//     player; the tiles that straddle the disc's edge are what closes the corners
//     it cannot reach. A disc test is why a straddling tile is built once and stays
//     right while the player walks across it.
//   * the LAYER IS THE WATER FLAG: `UV2.x` is the texture layer, and the liquid
//     plane is the only thing out here that wears the liquid's own layer, so one
//     comparison against the layer the grid pushed is exact. (The game's own
//     comment records why the low bit of UV2.y was abandoned for this: it is the
//     blend layer's parity, and it fired on terrain.)
//   * the biome BLEND between two layers across a cell (`UV2.y`, `COLOR.a`), and
//     the DETAIL TERM that puts a face's own variation back on top of its average
//     without moving the mean (the two samples, the fwidth footprint, the mip-4
//     average, the clamped ratio, the fade below eight pixels a repeat), because
//     that term is what stopped the far field reading as one flat colour a biome.
//   * the baked face constant from `COLOR.rgb`, the ACES tonemap, and the far
//     field's own fog band, which is the only fog range that can be right out here:
//     the world's is tuned to the loaded radius and would erase the horizon.
//
// ABSENT, because V1 has no environment yet, with the value each had in the game
// and why leaving it out changes nothing at the defaults:
//   sky_light_intensity 1.0, sky_light_color vec3(1.0), sky_light_warmth
//     vec3(1.0) -- the sky term is `mix(1, warmth, sky) * sky * color`, which is
//     exactly 1, so `lit = albedo * COLOR.rgb` is that term at these values.
//   darkness_color vec3(0.0) -- added as `albedo * darkness * (1 - sky)`, so it adds
//     nothing.
//   saturation 1.0, contrast 1.0 -- `mix(luma, lit, 1)` and `(lit - 0.5) * 1 + 0.5`
//     are both the identity.
// When V1 grows an environment these become the same pushes the presenter already
// carries, and `water_color`/`water_mix` below are the first two to move: they are
// the game's uniforms written as constants, with the game's default values.
//
// ONE DELIBERATE DIFFERENCE: the fog distance. The game's shader measures
// `length(VERTEX)` in view space; this stage does not have a camera position in the
// vertex stream (the far field's geometry is already in world coordinates), so it
// uses `1 / gl_FragCoord.w`, the view-axis depth. That is the same number along the
// view axis and shorter toward the frame's corners, where the Euclidean distance is
// up to 1/cos(half the diagonal field of view) larger. The band is kilometres long
// and its ends are where the horizon is, so the difference is a slightly later fade
// at the corners; a camera uniform would close it, and is what to add first if the
// corners ever read as a seam.
// -----------------------------------------------------------------------------

layout(location = 0) in vec4 v_color;
layout(location = 1) in vec2 v_uv;
layout(location = 2) in vec2 v_uv2;
layout(location = 3) in vec2 v_world_xz;

// The same texture array the chunk pipeline samples, set 0 binding 0 (see
// chunk.frag and vk_pipeline.cpp). V1's array is the synthetic checker, so a layer
// is a stand-in for the block's average colour rather than a real texture.
layout(set = 0, binding = 0) uniform sampler2DArray u_textures;

layout(push_constant) uniform Push {
    mat4 model_view_projection;  // offset 0,  column-major (vertex stage)
    vec2 clip_center;            // offset 64, world XZ of the loaded world's disc
    float clip_radius;           // offset 72, blocks; 0 disables the clip
    float water_layer;           // offset 76, the layer a liquid quad wears
    float fog_end;               // offset 80, blocks
    float fog_begin;             // offset 84, blocks
} pc;

layout(location = 0) out vec4 out_color;

// The game's uniform defaults, as constants. See the header: they are uniforms the
// moment V1 has an EnvironmentController to push them from.
const vec3 WATER_COLOR = vec3(0.20, 0.42, 0.78);
const float WATER_MIX = 0.55;
const vec3 FOG_COLOR = vec3(0.70, 0.80, 0.95);
// The bias the game samples the array with (its `mipmap_bias` uniform, 0.1).
const float MIPMAP_BIAS = 0.1;

// Eight world blocks a repeat of the detail term: the same 16x16 face the near
// world wears, one repeat per eight blocks. Halving it was a report from the field
// ("the tiling is a little too big") and the fade below is what pays for it.
const float DETAIL_SCALE = 8.0;
// 0 = the flat average, 1 = the face's own contrast.
const float DETAIL_STRENGTH = 0.75;
// A face is one 16x16 tile, so mip 4 is a single texel of it -- the mip that IS the
// face's average. An array without a mip chain clamps this to the base level, and
// the ratio below then evaluates to 1, which is the term switching itself off
// rather than a wrong colour.
const float DETAIL_AVERAGE_MIP = 4.0;
// Where the detail term stops, in pixels per repeat of it: drawn as authored at and
// above the full width, off at and below the minimum. Under two pixels a repeat
// there is no texel left to average and the answer is the sampler's own mip choice,
// which is the speckle the game's comment describes.
const float DETAIL_REPEAT_MIN_PX = 2.0;
const float DETAIL_REPEAT_FULL_PX = 8.0;

vec3 aces_tonemap(vec3 x) {
    float a = 2.51;
    float b = 0.03;
    float c = 2.43;
    float d = 0.59;
    float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

// One layer's colour: the sampler's own average for this footprint, with the face's
// own variation put back on top of it, as far out as a repeat of it is wide enough
// on screen to be read.
vec3 far_albedo(float layer, vec2 uv, vec2 detail_uv) {
    vec3 albedo = texture(u_textures, vec3(uv, layer), MIPMAP_BIAS).rgb;
    // The test is on constants, so every fragment of the draw takes the same side of
    // it and the samples inside are taken with a well-defined derivative; the fade
    // below is per-pixel and is a multiplier, which is why it is not part of this
    // test.
    if (DETAIL_STRENGTH > 0.0 && DETAIL_SCALE > 0.0) {
        // How many pixels one repeat of the term covers here: its world scale against
        // the world a pixel covers, which is the world-coordinate UV's own derivative.
        // BOTH axes are read and the wider taken -- the axis the sampler's own mip
        // choice is made on -- so ground seen edge-on fades with everything else the
        // screen cannot carry rather than being textured along the surviving axis.
        vec2 footprint = fwidth(uv);
        float repeat_px = DETAIL_SCALE / max(max(footprint.x, footprint.y), 1.0e-4);
        float fade = clamp((repeat_px - DETAIL_REPEAT_MIN_PX)
            / max(DETAIL_REPEAT_FULL_PX - DETAIL_REPEAT_MIN_PX, 1.0), 0.0, 1.0);
        vec3 fine = texture(u_textures, vec3(detail_uv, layer), MIPMAP_BIAS).rgb;
        vec3 average = textureLod(u_textures, vec3(detail_uv, layer), DETAIL_AVERAGE_MIP).rgb;
        vec3 ratio = clamp(fine / max(average, vec3(0.02)), vec3(0.0), vec3(3.0));
        albedo *= mix(vec3(1.0), ratio, DETAIL_STRENGTH * fade);
    }
    return albedo;
}

void main() {
    // The corner of the loaded world this fragment is inside is the world's to draw,
    // and drawing it here too would be two surfaces over one piece of ground.
    if (pc.clip_radius > 0.5 && distance(v_world_xz, pc.clip_center) < pc.clip_radius) {
        discard;
    }

    float layer = v_uv2.x;
    // The layer IS the water flag; see the header. The liquid plane wears the same
    // layer for both of its layers and a dry cell wears its biome's surface, so one
    // exact comparison is all this needs -- and the value has to come from the grid
    // because it is an index into an array built from the loaded pack.
    float is_water = step(abs(layer - pc.water_layer), 0.5);
    float layer2 = floor(v_uv2.y * 0.5);
    float blend = v_color.a;

    vec2 detail_uv = v_uv / DETAIL_SCALE;
    vec3 albedo = far_albedo(layer, v_uv, detail_uv);
    // A biome boundary: a ramp across the cell rather than a line along its edge.
    // The second sample is skipped where there is nothing to blend with, and the
    // pair is the cell's, so both of its triangles take the same side of the test.
    if (blend > 0.002 && layer2 != layer) {
        albedo = mix(albedo, far_albedo(layer2, v_uv, detail_uv), blend);
    }

    // Mixed into the albedo, NOT blended: writing an alpha is what put this material
    // in a transparent pipeline in the engine and took the depth write with it, and a
    // merged level is one instance with no per-instance sort left to order its
    // triangles -- one ridge showed through the ridge in front of it. The far field is
    // opaque; out_color.a stays 1.0 below.
    albedo = mix(albedo, WATER_COLOR, is_water * WATER_MIX);

    // The sky term, the darkness term and the colour grade are the identity at V1's
    // absent uniforms (see the header), so what is left of the game's chain is the
    // face constant and the clamp.
    vec3 lit = clamp(albedo * v_color.rgb, vec3(0.0), vec3(1.0));

    // The game's `length(VERTEX)` is the Euclidean view-space distance; without a
    // camera position in the stream this is the view-axis depth, the same number on
    // the axis and shorter at the corners (see the header).
    float view_depth = 1.0 / max(gl_FragCoord.w, 1.0e-6);
    float fade = clamp((view_depth - pc.fog_begin) / max(pc.fog_end - pc.fog_begin, 1.0),
                       0.0, 1.0);
    out_color = vec4(mix(lit, aces_tonemap(FOG_COLOR), fade), 1.0);
}
