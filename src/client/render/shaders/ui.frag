#version 450

// The three kinds of UI quad, in one shader: a solid fill, a piece of the block atlas
// (an item's icon) and a glyph of the font atlas. `mode` is the batch builder's own
// tag (vk_ui.hpp's UiMode), so the branch is uniform across a quad and costs one
// comparison a fragment.

layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec4 v_colour;
layout(location = 2) flat in uvec2 v_extra;
layout(location = 3) in vec2 v_px;

// Set 0 is the world's texture array -- the same set the terrain binds, so an icon is
// the block's own art and not a second picture of it.
layout(set = 0, binding = 0) uniform sampler2DArray u_blocks;
// Set 1 is the interface: the atlas the game's hotbar and slots are drawn from, and
// the font's coverage.
layout(set = 1, binding = 0) uniform sampler2D u_gui;
layout(set = 1, binding = 1) uniform sampler2D u_font;
layout(set = 1, binding = 2) uniform sampler2D u_panel;
layout(set = 1, binding = 3) uniform sampler2D u_wheel;

layout(location = 0) out vec4 out_color;

// The block array decodes on sample and this pass stores bytes, so an icon encodes back.
vec3 to_srgb(vec3 c) {
    return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c));
}

void main() {
    const uint mode = v_extra.y;
    vec4 colour = v_colour;
    if (mode == 1u) {
        const vec4 texel = texture(u_blocks, vec3(v_uv, float(v_extra.x)));
        if (texel.a < 0.1) {
            discard;
        }
        colour *= vec4(to_srgb(texel.rgb), texel.a);
    } else if (mode == 5u) {
        // One face of a 3D icon, lit in linear light: gain in red (halved), sheen in green.
        // The game's icon material is opaque -- its StandardMaterial3D never enables
        // transparency -- so the texture's own alpha neither cuts out nor attenuates:
        // a glass pane's icon is the lit cube, streaks and all.
        const vec4 texel = texture(u_blocks, vec3(v_uv, float(v_extra.x)));
        const vec3 lit = texel.rgb * (v_colour.r * 2.0) + vec3(v_colour.g / 8.0);
        colour = vec4(to_srgb(clamp(lit, 0.0, 1.0)), v_colour.a);
    } else if (mode == 2u) {
        colour *= texture(u_gui, v_uv);
    } else if (mode == 7u) {
        // The tint alone, clipped to the image's coverage: a hover is the button art's own shape,
        // so its rounded corners stay rounded instead of taking a rectangle over them.
        colour.a *= texture(u_gui, v_uv).a;
    } else if (mode == 8u) {
        // A row's own tint on the button art (`TitleScreen::add_row`'s modulate): the game's
        // factors run past 1, so rgb is the factor on a /56 byte scale (up to ~4.5) and the
        // result clamps where the canvas clamps.
        const vec4 texel = texture(u_gui, v_uv);
        colour = vec4(min(texel.rgb * v_colour.rgb * (255.0 / 56.0), vec3(1.0)),
                      texel.a * v_colour.a);
    } else if (mode == 4u) {
        colour *= texture(u_panel, v_uv);
    } else if (mode == 3u) {
        // Coverage, not colour: the font atlas is one channel.
        colour.a *= texture(u_font, v_uv).r;
    } else if (mode == 9u) {
        // The colour wheel's disc: the texture is the v=1 hue/saturation field, the
        // quad's layer byte is v (as circle_shader's uniform), rgb the tint (1,1,1).
        const vec4 texel = texture(u_wheel, v_uv);
        colour = vec4(texel.rgb * (float(v_extra.x) / 255.0), texel.a * colour.a);
    } else if (mode == 6u) {
        // The transparency checker, which the game draws as a shader pattern rather than as a
        // cell per quad: `v_extra.x` is the cell in pixels, and the pattern comes from the pixel
        // position so a quad cut into slices keeps one continuous checker.
        const float cell = max(1.0, float(v_extra.x));
        const vec2 cellpos = floor(v_px / cell);
        const float odd = mod(cellpos.x + cellpos.y, 2.0);
        colour.rgb = mix(vec3(100.0 / 255.0), vec3(150.0 / 255.0), odd);
    }
    if (colour.a <= 0.0) {
        discard;
    }
    out_color = colour;
}
