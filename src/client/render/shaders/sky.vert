#version 450

// -----------------------------------------------------------------------------
// The sky is one full-screen triangle: the fragment stage does the work, because a
// sky's colour depends only on the direction a pixel looks in and there is no
// geometry to put there.
//
// The direction is built from three vectors the driver pushes -- the camera's
// forward, right and up, the latter two already scaled by the projection's tangent
// and the frame's aspect -- so this file needs no matrices and no inverse: an NDC
// point times those three IS the ray.
// -----------------------------------------------------------------------------

layout(push_constant) uniform Push {
    vec4 forward;     // xyz forward, w tan(fov_y / 2)
    vec4 view_right;  // xyz right * tan * aspect
    vec4 view_up;     // xyz up * tan
} pc;

layout(location = 0) out vec2 v_ndc;

void main() {
    // The classic oversized triangle: three vertices that cover the viewport with
    // no vertex buffer and no index buffer.
    vec2 p = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
    v_ndc = p * 2.0 - 1.0;
    gl_Position = vec4(v_ndc, 0.0, 1.0);
}
