#version 450

// The crowd's vertex stage: the model's rest mesh posed by the body's per-part matrices.
//
// `in_part` picks the matrix that moves this vertex, so a body's whole pose is a handful of
// transforms a frame instead of one per corner. The face shade is computed here from the turned
// normal (`vk_mobs_shade.cpp`'s rule), because a limb's turn changes which way a face points. The
// light, the skin layer and the source word are one a body and come from the same instance record.
//
// The fragment stage is `skin.frag`, unchanged: the same texture arrays, the same item lighting,
// the same cutout. `in_source` 0 samples the body's skin; 2 is a flat part (`in_base` times the
// shade and the tint), which is what a face with no uv keeps.

layout(location = 0) in vec3 in_pos;
layout(location = 1) in vec2 in_uv;
layout(location = 2) in vec3 in_normal;
layout(location = 3) in float in_tint;
layout(location = 4) in float in_part;
layout(location = 5) in vec3 in_base;
layout(location = 6) in float in_source;

struct PartRows {
    vec4 r0;  // rotation row 0, translation x
    vec4 r1;
    vec4 r2;
};
struct Instance {
    PartRows parts[16];
    vec4 light;   // rgb the cell's block channels, a its sky channel
    vec4 body;    // x the skin atlas layer, y the hit flash 0..1, zw pad
};
layout(std430, set = 0, binding = 2) readonly buffer MobInstances {
    Instance instances[];
};

layout(push_constant) uniform Push {
    mat4 mvp;
} pc;

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec3 v_colour;
layout(location = 2) out float v_layer;
layout(location = 3) out float v_source;
layout(location = 4) out vec4 v_light;
layout(location = 5) out vec3 v_world;
layout(location = 6) out float v_flash;

// The face shade (`mob_shade::face_shade`): top 1.0, bottom 0.5, +-X 0.6, +-Z 0.8, as a
// continuous function of the unit normal.
float face_shade(vec3 unit) {
    return 0.60 * unit.x * unit.x + 0.80 * unit.z * unit.z +
           (0.75 + 0.25 * unit.y) * unit.y * unit.y;
}

void main() {
    PartRows m = instances[gl_InstanceIndex].parts[int(in_part)];
    vec3 world = vec3(dot(m.r0.xyz, in_pos) + m.r0.w,
                      dot(m.r1.xyz, in_pos) + m.r1.w,
                      dot(m.r2.xyz, in_pos) + m.r2.w);
    vec3 turned = vec3(dot(m.r0.xyz, in_normal),
                       dot(m.r1.xyz, in_normal),
                       dot(m.r2.xyz, in_normal));
    float length_sq = dot(turned, turned);
    float shade = 1.0;
    if (length_sq > 1.0e-12) {
        shade = face_shade(turned * inversesqrt(length_sq));
    }
    vec3 base = in_source < 0.5 ? vec3(1.0) : in_base;
    gl_Position = pc.mvp * vec4(world, 1.0);
    // OBJ's `v` runs bottom-up and a PNG's row 0 is its top: the texture pass' own flip.
    v_uv = vec2(in_uv.x, 1.0 - in_uv.y);
    v_colour = clamp(base * shade * in_tint, 0.0, 1.0);
    v_layer = instances[gl_InstanceIndex].body.x;
    v_source = in_source;
    v_light = instances[gl_InstanceIndex].light;
    v_world = world;
    v_flash = clamp(instances[gl_InstanceIndex].body.y, 0.0, 1.0);
}
