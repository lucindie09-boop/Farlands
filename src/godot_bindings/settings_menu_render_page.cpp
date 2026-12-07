// The Render page: atmosphere, then the quality switches. Ported from
// scripts/settings_menu.gd's `_build_render_sections` and its row callbacks.

#include "godot_bindings/settings_menu.hpp"
#include "godot_bindings/variant_util.hpp"

#include "godot_bindings/chunk_manager.hpp"
#include "godot_bindings/settings_menu_internal.hpp"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>

using namespace godot;

namespace {

Array render_row(const String& label, Control* control, const Callable& reset) {
    Array row;
    row.push_back(label);
    row.push_back(as_variant(control));
    row.push_back(reset);
    return row;
}

HSlider* track_of(Control* box) {
    if (box == nullptr) {
        return nullptr;
    }
    const Variant slider = box->get_meta("slider", Variant());
    return Object::cast_to<HSlider>(slider);
}

void put_slider(Control* box, double value) {
    HSlider* slider = track_of(box);
    if (slider != nullptr) {
        slider->set_value(value);
    }
}

VoxelEngine::ChunkManager* world_of(Node* node) {
    return Object::cast_to<VoxelEngine::ChunkManager>(node);
}

// The fog modes the settings file stores, in the order the button cycles them.
const char* fog_mode_name(int32_t mode) {
    static const char* const names[] = {"Off", "Edge", "Linear", "Exponential"};
    if (mode < 0 || mode > 3) {
        return names[3];
    }
    return names[mode];
}

constexpr int32_t kFogModeCount = 4;

// Viewport.msaa_3d enum values (0=disabled, 1=2x, 2=4x, 3=8x) double as the
// label list indices, so the cycled index is the property value.
const char* msaa_name(int32_t mode) {
    static const char* const names[] = {"Off", "2x", "4x", "8x"};
    if (mode < 0 || mode > 3) {
        return names[0];
    }
    return names[mode];
}

constexpr int32_t kMsaaCount = 4;

}  // namespace

// --- Render row callbacks ---------------------------------------------------

void SettingsMenu::on_fog_pressed() {
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    if (world == nullptr) {
        return;
    }
    const int32_t next = (world->get_fog_mode() + 1) % kFogModeCount;
    world->set_fog_mode(next);
    row_value(render_fog_, fog_mode_name(next));
    schedule_save();
}

void SettingsMenu::reset_fog() {
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    if (world != nullptr) {
        world->set_fog_mode(default_fog_mode_);
    }
    row_value(render_fog_, fog_mode_name(default_fog_mode_));
    schedule_save();
}

void SettingsMenu::on_msaa_pressed() {
    Viewport* viewport = get_viewport();
    if (viewport == nullptr) {
        return;
    }
    const int32_t next = (static_cast<int32_t>(viewport->get_msaa_3d()) + 1) % kMsaaCount;
    viewport->set_msaa_3d(static_cast<Viewport::MSAA>(next));
    row_value(render_msaa_, msaa_name(next));
    schedule_save();
}

void SettingsMenu::reset_msaa() {
    Viewport* viewport = get_viewport();
    if (viewport != nullptr) {
        viewport->set_msaa_3d(static_cast<Viewport::MSAA>(default_msaa_3d_));
    }
    row_value(render_msaa_, msaa_name(default_msaa_3d_));
    schedule_save();
}

void SettingsMenu::on_mipmaps_pressed() {
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    if (world == nullptr) {
        return;
    }
    const bool next = !world->get_mipmaps_enabled();
    world->set_mipmaps_enabled(next);
    row_value(render_mipmaps_, next ? "On" : "Off");
    // The bias row is meaningless without mipmaps, so it follows the switch.
    if (HSlider* bias = track_of(render_mipmap_bias_); bias != nullptr) {
        bias->set_editable(next);
    }
    schedule_save();
}

void SettingsMenu::reset_mipmaps() {
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    if (world != nullptr) {
        world->set_mipmaps_enabled(default_mipmaps_enabled_);
    }
    row_value(render_mipmaps_, default_mipmaps_enabled_ ? "On" : "Off");
    if (HSlider* bias = track_of(render_mipmap_bias_); bias != nullptr) {
        bias->set_editable(default_mipmaps_enabled_);
    }
    schedule_save();
}

void SettingsMenu::on_textures_pressed() {
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    if (world == nullptr) {
        return;
    }
    const bool next = !world->get_textures_enabled();
    world->set_textures_enabled(next);
    row_value(render_textures_, next ? "On" : "Off");
    schedule_save();
}

void SettingsMenu::reset_textures() {
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    if (world != nullptr) {
        world->set_textures_enabled(default_textures_enabled_);
    }
    row_value(render_textures_, default_textures_enabled_ ? "On" : "Off");
    schedule_save();
}

void SettingsMenu::on_compression_pressed() {
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    if (world == nullptr) {
        return;
    }
    const bool next = !world->get_compression_enabled();
    world->set_compression_enabled(next);
    row_value(render_compression_, next ? "On" : "Off");
    schedule_save();
}

void SettingsMenu::reset_compression() {
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    if (world != nullptr) {
        world->set_compression_enabled(default_compression_enabled_);
    }
    row_value(render_compression_, default_compression_enabled_ ? "On" : "Off");
    schedule_save();
}

void SettingsMenu::on_render_slider(double value, const String& field) {
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    if (world != nullptr && field == "mipmap_bias") {
        world->set_mipmap_bias(value);
    }
    schedule_save();
}

void SettingsMenu::reset_render_slider(const String& field) {
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    if (field == "mipmap_bias") {
        put_slider(render_mipmap_bias_, default_mipmap_bias_);
        if (world != nullptr) {
            world->set_mipmap_bias(default_mipmap_bias_);
        }
    }
    schedule_save();
}

void SettingsMenu::refresh_render_rows() {
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    Viewport* viewport = get_viewport();
    if (world == nullptr) {
        return;
    }
    row_value(render_fog_, fog_mode_name(world->get_fog_mode()));
    if (viewport != nullptr) {
        row_value(render_msaa_, msaa_name(static_cast<int32_t>(viewport->get_msaa_3d())));
    }
    row_value(render_mipmaps_, world->get_mipmaps_enabled() ? "On" : "Off");
    if (HSlider* bias = track_of(render_mipmap_bias_); bias != nullptr) {
        bias->set_editable(world->get_mipmaps_enabled());
        bias->set_value(world->get_mipmap_bias());
    }
    row_value(render_textures_, world->get_textures_enabled() ? "On" : "Off");
    row_value(render_compression_, world->get_compression_enabled() ? "On" : "Off");
    // God Rays now sits on the Sky page but still travels in the Render code, so
    // an FR import must pull that row back in step too.
    sync_sky_visuals();
}

// --- The Render page --------------------------------------------------------

Array SettingsMenu::build_render_sections() {
    const double u = ui_scale();
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    Viewport* viewport = get_viewport();
    // Status hint for import/export feedback, as the last row of the list.
    Label* hint = make_hint_label(u);

    Button* fog_mode_btn = make_button(String(""), 180.0);
    if (world != nullptr) {
        row_value(fog_mode_btn, fog_mode_name(world->get_fog_mode()));
    }
    fog_mode_btn->connect("pressed", callable_mp(this, &SettingsMenu::on_fog_pressed));
    const Callable fog_mode_reset = callable_mp(this, &SettingsMenu::reset_fog);

    Button* msaa_btn = make_button(String(""), 180.0);
    if (viewport != nullptr) {
        row_value(msaa_btn, msaa_name(static_cast<int32_t>(viewport->get_msaa_3d())));
    }
    msaa_btn->connect("pressed", callable_mp(this, &SettingsMenu::on_msaa_pressed));
    const Callable msaa_reset = callable_mp(this, &SettingsMenu::reset_msaa);

    Control* mipmap_bias =
        make_slider(world != nullptr ? world->get_mipmap_bias() : 0.1, -4.0, 4.0, 0.01,
                    callable_mp(this, &SettingsMenu::on_render_slider).bind(String("mipmap_bias")));
    if (HSlider* bias = track_of(mipmap_bias); bias != nullptr && world != nullptr) {
        bias->set_editable(world->get_mipmaps_enabled());
    }
    const Callable mipmap_bias_reset =
        callable_mp(this, &SettingsMenu::reset_render_slider).bind(String("mipmap_bias"));

    Button* mipmaps_btn = memnew(Button);
    const bool mipmaps_enabled = world != nullptr ? world->get_mipmaps_enabled() : true;
    row_value(mipmaps_btn, mipmaps_enabled ? "On" : "Off");
    style_button(mipmaps_btn, 180.0);
    mipmaps_btn->connect("pressed", callable_mp(this, &SettingsMenu::on_mipmaps_pressed));
    const Callable mipmaps_reset = callable_mp(this, &SettingsMenu::reset_mipmaps);

    Button* textures_btn = memnew(Button);
    const bool textures_enabled = world != nullptr ? world->get_textures_enabled() : true;
    row_value(textures_btn, textures_enabled ? "On" : "Off");
    style_button(textures_btn, 180.0);
    textures_btn->connect("pressed", callable_mp(this, &SettingsMenu::on_textures_pressed));
    const Callable textures_reset = callable_mp(this, &SettingsMenu::reset_textures);

    Button* compression_btn = memnew(Button);
    const bool compression_enabled = world != nullptr ? world->get_compression_enabled() : false;
    row_value(compression_btn, compression_enabled ? "On" : "Off");
    style_button(compression_btn, 180.0);
    compression_btn->connect("pressed", callable_mp(this, &SettingsMenu::on_compression_pressed));
    const Callable compression_reset = callable_mp(this, &SettingsMenu::reset_compression);

    render_fog_ = fog_mode_btn;
    render_msaa_ = msaa_btn;
    render_mipmap_bias_ = mipmap_bias;
    render_mipmaps_ = mipmaps_btn;
    render_textures_ = textures_btn;
    render_compression_ = compression_btn;

    Dictionary codec;
    codec["export"] = callable_mp(this, &SettingsMenu::export_render_code);
    codec["import"] = callable_mp(this, &SettingsMenu::import_render_code);
    codec["refresh"] = callable_mp(this, &SettingsMenu::refresh_render_rows);
    codec["hint"] = as_variant(hint);

    Array atmosphere;
    atmosphere.push_back(render_row("Fog Mode", fog_mode_btn, fog_mode_reset));

    Array quality;
    quality.push_back(render_row("MSAA 3D", msaa_btn, msaa_reset));
    quality.push_back(render_row("Mipmaps", mipmaps_btn, mipmaps_reset));
    quality.push_back(render_row("Mipmap Bias", mipmap_bias, mipmap_bias_reset));
    quality.push_back(render_row("Textures", textures_btn, textures_reset));
    quality.push_back(render_row("Compression", compression_btn, compression_reset));

    Array atmosphere_section;
    atmosphere_section.push_back(String("Atmosphere"));
    atmosphere_section.push_back(atmosphere);

    Array quality_section;
    quality_section.push_back(String("Quality"));
    quality_section.push_back(quality);

    Array codec_section;
    codec_section.push_back(String(""));
    codec_section.push_back(Array());
    codec_section.push_back(codec);

    Array span;
    span.push_back(String(""));
    span.push_back(as_variant(hint));
    span.push_back(Variant());
    span.push_back(String("span"));
    Array span_rows;
    span_rows.push_back(span);
    Array hint_section;
    hint_section.push_back(String(""));
    hint_section.push_back(span_rows);

    Array sections;
    sections.push_back(atmosphere_section);
    sections.push_back(quality_section);
    sections.push_back(codec_section);
    sections.push_back(hint_section);
    return sections;
}
