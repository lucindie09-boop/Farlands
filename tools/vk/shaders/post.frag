#version 450
// The composite: the chain's last picture, over the whole presented frame. With no effect
// on this is a straight copy of the scene target, which is the one pass that always runs.

#include "post.glslinc"

void main() {
    out_colour = vec4(texture(scene_texture, uv).rgb, 1.0);
}
