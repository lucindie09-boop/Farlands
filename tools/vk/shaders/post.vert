#version 450
// The full-screen triangle every post pass is drawn as: three vertices, no buffer, and a
// uv that is the clip position mapped to 0..1. Vulkan's clip space has y down and an
// image's row 0 is its top, so (0,0) is the top-left of the frame on both sides of a copy.

layout(location = 0) out vec2 uv_out;

void main() {
    const vec2 p = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
    uv_out = p;
}
