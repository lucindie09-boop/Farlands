#version 450
// God rays, world-space edition: the three-good-godrays march. For every pixel
// the scene depth unprojects to a world point; the segment from the camera to
// that point is marched in world space, and each sample asks the heightfield
// whether the sun reaches it. Rays toward the sun cross long sunlit corridors
// and pick up glow; rays into terrain shadows stay dark, so the shafts appear
// where the view grazes a shadow's edge.
//
// p[0..3] is the frame's view-projection (16 floats, column-major);
// p[4] is (camera x, y, z, sun visibility); p[5] is the sun direction xyz;
// p[6] is (heightfield origin x, origin z, coverage blocks, 0);
// p[7] is (max march metres, tap count, density, exposure).
//
// The heightfield and horizon textures are bindings 4 and 5 in post.glslinc:
// the first is the highest opaque block per 4x4 cell (-1000 where no chunk
// data covers it), the second the sun-shadow height per 8x8 cell -- the
// highest y a column can sit at and still be shadowed, so a sample is lit
// when its y clears both.

#include "post.glslinc"

const float kNoGround = -1000.0;
const float kDecayRate = 0.004;   // per metre, ~170 m e-folding
const float kAttenPower = 1.0;

float lit_at(vec3 q, vec2 origin, float coverage) {
    const vec2 huv = (q.xz - origin) / coverage;
    if (huv.x < 0.0 || huv.x > 1.0 || huv.y < 0.0 || huv.y > 1.0) {
        return 1.0;  // outside the heightfield: no data, fail lit
    }
    const float ground = texture(heightfield_texture, huv).r;
    const float shadow = texture(horizon_texture, huv).r;
    return (q.y > ground && q.y > shadow) ? 1.0 : 0.0;
}

void main() {
    const vec3 base_colour = texture(scene_texture, uv).rgb;
    const float visibility = params.p[4].w;
    if (visibility <= 0.02) {
        out_colour = vec4(base_colour, 1.0);
        return;
    }

    const mat4 inv_vp = inverse(mat4(params.p[0], params.p[1], params.p[2], params.p[3]));
    const vec3 campos = params.p[4].xyz;
    const vec3 sundir = params.p[5].xyz;
    const vec2 origin = params.p[6].xy;
    const float coverage = max(params.p[6].z, 1.0);
    const float max_march = max(params.p[7].x, 1.0);
    const int taps = clamp(int(params.p[7].y + 0.5), 4, 160);
    const float density = params.p[7].z;
    const float exposure = params.p[7].w;

    const float depth = texture(scene_depth, uv).r;
    vec4 world = inv_vp * vec4(uv.x * 2.0 - 1.0, uv.y * 2.0 - 1.0, depth, 1.0);
    if (abs(world.w) < 1.0e-6) {
        out_colour = vec4(base_colour, 1.0);
        return;
    }
    world /= world.w;
    const vec3 to_point = world.xyz - campos;
    const float ray_length = length(to_point);
    if (ray_length < 0.5) {
        out_colour = vec4(base_colour, 1.0);
        return;
    }
    const vec3 dir = to_point / ray_length;
    const float march = min(ray_length, max_march);
    const float step_len = march / float(taps);

    float accum = 0.0;
    float norm = 0.0;
    int lit_run = 0;
    for (int i = 0; i < taps; ++i) {
        const float t = step_len * (float(i) + 0.5);
        const vec3 q = campos + dir * t;
        const float lit = lit_at(q, origin, coverage);
        lit_run = lit > 0.5 ? lit_run + 1 : 0;
        const float w = exp(-t * kDecayRate);
        accum += lit * w;
        norm += w;
        // Once the corridor is this lit the remaining taps cannot change the
        // picture: the all-sky pixels exit after a handful of samples.
        if (i > 16 && lit_run >= 12 && norm > 1.0e-4 && accum > 0.97 * norm) {
            break;
        }
    }
    // Lit path length, not fraction: longer sightlines through open air glow
    // more, which is what puts the shafts toward the sun.
    const float glow = (accum / max(norm, 1.0e-4)) * march * density * exposure * visibility;
    out_colour = vec4(base_colour + vec3(1.0, 0.93, 0.78) * min(glow, 2.5), 1.0);
}
