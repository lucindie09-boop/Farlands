#version 450

// The cloud plane. The game draws a closed shell with extruded walls (CloudLayer);
// this draws the same mask on one quad at the game's cloud height, with the game's
// span so the texels stay the same size on screen.
//
// The quad is built from the vertex index, so there is no buffer to fill: four
// corners of a kCloudSize square, placed at the tile origin the push constant carries.

layout(push_constant) uniform Push {
    mat4 view_projection;
    vec4 origin;    // xyz tile origin (y = cloud height), w = half size
    vec4 params;    // xyz cloud colour, w opacity
    vec4 motion;    // xy the wind's offset, in blocks
} pc;

layout(location = 0) out vec2 v_uv;

const float kCloudSpan = 3072.0;  // CloudLayerDetail::kCloudSpan

void main() {
    // Corners in the order that winds both ways: culling is off for this pass.
    vec2 corner = vec2((gl_VertexIndex & 1) == 0 ? -1.0 : 1.0,
                       (gl_VertexIndex & 2) == 0 ? -1.0 : 1.0);
    vec3 world = pc.origin.xyz + vec3(corner.x * pc.origin.w, 0.0, corner.y * pc.origin.w);
    // The mask is sampled in world space, so it does not slide when the quad snaps;
    // the wind offsets the sampling point, which is what makes the field drift.
    v_uv = (world.xz - pc.motion.xy) / kCloudSpan;
    gl_Position = pc.view_projection * vec4(world, 1.0);
}
