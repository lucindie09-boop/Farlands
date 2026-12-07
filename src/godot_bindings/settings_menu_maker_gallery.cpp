// The skin maker's LOAD dialog: a grid of saved skins, each card a small 3D
// model spinning behind a button. The gallery is a dialog of the interface, not
// of the page -- it wears the house panel art and dims the page under it -- and
// it is built once with the page: opening it only refreshes the grid.
//
// The saved PNG is what a card shows, but the noise value the skin was saved
// with lives in a sidecar `<name>.json`, so the grid re-bakes the grain before
// drawing it. That is the one thing the card and the maker's preview have to
// agree on, and they do it through the same SkinPixels noise map.

#include "godot_bindings/settings_menu.hpp"
#include "godot_bindings/variant_util.hpp"

#include "godot_bindings/settings_menu_internal.hpp"
#include "godot_bindings/skin_pixels.hpp"
#include "godot_bindings/skin_preview.hpp"
#include "godot_bindings/ui_art.hpp"

#include <algorithm>
#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/light3d.hpp>
#include <godot_cpp/classes/base_material3d.hpp>
#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/grid_container.hpp>
#include <godot_cpp/classes/h_box_container.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/margin_container.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/panel_container.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scroll_container.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/style_box_flat.hpp>
#include <godot_cpp/classes/sub_viewport.hpp>
#include <godot_cpp/classes/sub_viewport_container.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/classes/timer.hpp>
#include <godot_cpp/classes/v_box_container.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/object.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector2i.hpp>

#include <cmath>

using namespace godot;

namespace {

constexpr double kSpinStep = 0.03;
constexpr double kSpinWait = 0.016;
constexpr int32_t kCardSize = 96;
constexpr int32_t kGridColumns = 5;
constexpr double kMaxGrain = 0.35;
constexpr const char* kSkinFolder = "user://skins";

// The sidecar keeps the noise a skin was saved with, next to the PNG that has it
// baked in. Reading it back is what restores the slider that made it.
String sidecar_path(const String& skin_name) {
    return String("user://skins/") + skin_name + ".json";
}

Ref<StyleBoxFlat> card_state(const Color& bg, const Color& border, int32_t width, int32_t radius) {
    Ref<StyleBoxFlat> style = memnew(StyleBoxFlat);
    style->set_bg_color(bg);
    style->set_border_width_all(width);
    style->set_border_color(border);
    style->set_corner_radius_all(radius);
    return style;
}

// The spinning holder a card's viewport turns: a Node3D the timer rotates, so a
// card is a turntable rather than a still.
void add_spin(Array& spins, Node3D* holder) {
    spins.append(as_variant(holder));
}

}  // namespace

String SettingsMenu::sanitize_skin_name(const String& raw) {
    String cleaned;
    const String spaced = raw.strip_edges().replace(" ", "_");
    for (int32_t i = 0; i < spaced.length(); ++i) {
        const String ch = spaced.substr(i, 1);
        if (ch.is_valid_identifier() || ch == "-") {
            cleaned += ch;
        }
    }
    return cleaned.is_empty() ? String("myskin") : cleaned;
}

void SettingsMenu::save_skin_sidecar(const String& skin_name, double noise) {
    Ref<FileAccess> file = FileAccess::open(sidecar_path(skin_name), FileAccess::WRITE);
    if (file.is_null()) {
        return;
    }
    Dictionary data;
    data["noise"] = std::clamp(noise, 0.0, 100.0);
    file->store_string(JSON::stringify(data));
    file->close();
}

double SettingsMenu::load_skin_sidecar(const String& skin_name) {
    const String path = sidecar_path(skin_name);
    if (!FileAccess::file_exists(path)) {
        return 0.0;
    }
    Ref<FileAccess> file = FileAccess::open(path, FileAccess::READ);
    if (file.is_null()) {
        return 0.0;
    }
    Ref<JSON> json = memnew(JSON);
    if (json->parse(file->get_as_text()) != OK) {
        return 0.0;
    }
    const Variant data = json->get_data();
    if (data.get_type() != Variant::DICTIONARY) {
        return 0.0;
    }
    const Dictionary dict = data;
    if (!dict.has("noise")) {
        return 0.0;
    }
    return std::clamp(double(dict["noise"]), 0.0, 100.0);
}

Array SettingsMenu::list_saved_skins() {
    Array names;
    Ref<DirAccess> dir = DirAccess::open(kSkinFolder);
    if (dir.is_null()) {
        return names;
    }
    dir->list_dir_begin();
    String file_name = dir->get_next();
    while (!file_name.is_empty()) {
        if (!dir->current_is_dir() && file_name.ends_with(".png")) {
            names.append(file_name.get_basename());
        }
        file_name = dir->get_next();
    }
    dir->list_dir_end();
    names.sort();
    return names;
}

void SettingsMenu::open_skin_gallery() {
    if (skin_gallery_ == nullptr) {
        return;
    }
    refresh_skin_gallery();
    skin_gallery_->show();
    if (skin_gallery_timer_ != nullptr) {
        skin_gallery_timer_->start();
    }
}

void SettingsMenu::close_skin_gallery() {
    if (skin_gallery_timer_ != nullptr) {
        skin_gallery_timer_->stop();
    }
    if (skin_gallery_ != nullptr) {
        skin_gallery_->hide();
    }
}

void SettingsMenu::refresh_skin_gallery() {
    if (skin_gallery_grid_ == nullptr) {
        return;
    }
    const Array children = skin_gallery_grid_->get_children();
    for (int32_t i = children.size() - 1; i >= 0; --i) {
        Node* child = Object::cast_to<Node>(children[i]);
        if (child != nullptr) {
            skin_gallery_grid_->remove_child(child);
            child->queue_free();
        }
    }
    skin_gallery_spins_.clear();
    const Array names = list_saved_skins();
    const double s = ui_scale();
    if (names.is_empty()) {
        Label* empty_hint = memnew(Label);
        empty_hint->set_text("No saved skins yet - use SAVE to create one.");
        empty_hint->add_theme_font_override("font", settings_menu_detail::munro_font());
        empty_hint->add_theme_font_size_override("font_size", int(kUnitFont * s));
        empty_hint->add_theme_color_override(
            "font_color", skin_dark_mode_ ? Color(0.75, 0.75, 0.75, 1) : Color(0.2, 0.2, 0.2));
        skin_gallery_grid_->add_child(empty_hint);
        return;
    }
    for (int32_t i = 0; i < names.size(); ++i) {
        skin_gallery_grid_->add_child(make_skin_card(s, String(names[i])));
    }
}

void SettingsMenu::spin_gallery_models() {
    if (skin_gallery_ != nullptr && skin_gallery_->is_visible_in_tree()) {
        for (int32_t i = 0; i < skin_gallery_spins_.size(); ++i) {
            Node3D* holder = Object::cast_to<Node3D>(skin_gallery_spins_[i]);
            if (holder != nullptr && holder->is_inside_tree()) {
                holder->rotate_y(kSpinStep);
            }
        }
    }
    if (block_gallery_ != nullptr && block_gallery_->is_visible_in_tree()) {
        for (int32_t i = 0; i < block_gallery_spins_.size(); ++i) {
            Node3D* holder = Object::cast_to<Node3D>(block_gallery_spins_[i]);
            if (holder != nullptr && holder->is_inside_tree()) {
                holder->rotate_y(kSpinStep);
            }
        }
    }
}

VBoxContainer* SettingsMenu::make_skin_card(double s, const String& skin_name) {
    const bool dark = skin_dark_mode_;
    const Color fg = dark ? Color(1, 1, 1, 1) : Color(0, 0, 0, 1);
    const Color border = dark ? Color(0.35, 0.35, 0.4) : Color(0.55, 0.55, 0.58);
    const Color card_bg = dark ? Color(0.14, 0.14, 0.17) : Color(0.99, 0.99, 0.99);
    const Color hover = dark ? Color(0.22, 0.24, 0.3) : Color(0.84, 0.88, 0.94);

    VBoxContainer* card = memnew(VBoxContainer);
    card->set_name("Card_" + skin_name);
    card->add_theme_constant_override("separation", int(4 * s));
    // Keep the card at its 96-wide minimum so the preview button (and with it the
    // 96x96 viewport) stays exactly square: the grid would otherwise stretch the
    // cell horizontally and smear the texture on every cube face.
    card->set_h_size_flags(Control::SIZE_SHRINK_CENTER);

    Button* preview_btn = memnew(Button);
    preview_btn->set_custom_minimum_size(Vector2(kCardSize * s, kCardSize * s));
    preview_btn->set_clip_text(true);
    preview_btn->set_tooltip_text("Load " + skin_name);
    preview_btn->add_theme_stylebox_override("normal", card_state(card_bg, border, int(2 * s), int(4 * s)));
    preview_btn->add_theme_stylebox_override("hover", card_state(hover, border, int(2 * s), int(4 * s)));
    preview_btn->add_theme_stylebox_override("pressed", card_state(hover, fg, int(2 * s), int(4 * s)));
    preview_btn->add_theme_stylebox_override("focus", card_state(hover, fg, int(2 * s), int(4 * s)));
    card->add_child(preview_btn);

    SubViewportContainer* model_box = make_gallery_model_view(s, skin_name);
    model_box->set_anchors_preset(Control::PRESET_FULL_RECT);
    model_box->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    preview_btn->add_child(model_box);

    HBoxContainer* foot = memnew(HBoxContainer);
    foot->add_theme_constant_override("separation", int(4 * s));
    Button* name_btn = memnew(Button);
    name_btn->set_text(skin_name);
    name_btn->set_clip_text(true);
    name_btn->set_flat(true);
    name_btn->set_tooltip_text("Load " + skin_name);
    name_btn->set_h_size_flags(Control::SIZE_EXPAND_FILL);
    name_btn->add_theme_font_override("font", settings_menu_detail::munro_font());
    name_btn->add_theme_font_size_override("font_size", int(kUnitFont * s));
    name_btn->add_theme_color_override("font_color", fg);
    name_btn->add_theme_color_override("font_hover_color", fg);
    name_btn->add_theme_color_override("font_pressed_color", fg);
    foot->add_child(name_btn);

    Button* del_btn = memnew(Button);
    del_btn->set_text("X");
    del_btn->set_flat(true);
    del_btn->set_custom_minimum_size(Vector2(kUnitUndoW * s, 0));
    del_btn->set_tooltip_text("Delete " + skin_name);
    del_btn->add_theme_font_override("font", settings_menu_detail::munro_font());
    del_btn->add_theme_font_size_override("font_size", int(kUnitFont * s));
    del_btn->add_theme_color_override("font_color", Color(1, 0.42, 0.42));
    del_btn->add_theme_color_override("font_hover_color", Color(1, 0.6, 0.6));
    foot->add_child(del_btn);
    card->add_child(foot);

    preview_btn->connect("pressed",
                         callable_mp(this, &SettingsMenu::on_gallery_load_skin).bind(skin_name));
    name_btn->connect("pressed",
                      callable_mp(this, &SettingsMenu::on_gallery_load_skin).bind(skin_name));
    del_btn->connect("pressed",
                     callable_mp(this, &SettingsMenu::on_gallery_delete_skin).bind(skin_name));
    return card;
}

SubViewportContainer* SettingsMenu::make_gallery_model_view(double s, const String& skin_name) {
    SubViewportContainer* box = memnew(SubViewportContainer);
    box->set_stretch(true);
    box->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    SubViewport* viewport = memnew(SubViewport);
    viewport->set_transparent_background(true);
    viewport->set_msaa_3d(Viewport::MSAA_2X);
    // The container's `stretch` owns the viewport's size from here on: it gives
    // the viewport its own rect every frame, so the render is never squished into
    // a card that is not square. This is only the size it holds until parented.
    viewport->set_size(Vector2i(int(kCardSize * s), int(kCardSize * s)));
    box->add_child(viewport);

    Ref<Environment> env = memnew(Environment);
    env->set_background(Environment::BG_COLOR);
    env->set_bg_color(Color(0.6, 0.6, 0.65));
    env->set("ambient_light_source", Environment::AMBIENT_SOURCE_COLOR);
    env->set_ambient_light_color(Color(1, 1, 1, 1));
    env->set_ambient_light_energy(0.45);
    Ref<World3D> world = memnew(World3D);
    world->set_environment(env);
    viewport->set_world_3d(world);

    DirectionalLight3D* sun = memnew(DirectionalLight3D);
    sun->set_param(Light3D::PARAM_ENERGY, 1.35);
    sun->set_rotation_degrees(Vector3(-45, -35, 0));
    viewport->add_child(sun);

    Node3D* holder = memnew(Node3D);
    holder->set_name("SpinPivot");
    viewport->add_child(holder);

    Ref<PackedScene> scene = ResourceLoader::get_singleton()->load("res://assets/models/player.glb");
    if (scene.is_valid()) {
        Node3D* model = Object::cast_to<Node3D>(scene->instantiate());
        if (model != nullptr) {
            model->set_scale(Vector3(0.9, 0.9, 0.9));
            holder->add_child(model);
            apply_skin_textures(model, "user://skins/" + skin_name + ".png");
        }
    }

    Camera3D* camera = memnew(Camera3D);
    camera->set_fov(70.0);
    const Vector3 target(0, 15, 0);
    constexpr double kDegToRad = 0.017453292519943295;
    const double pitch = 12.0 * kDegToRad;
    const double yaw = -40.0 * kDegToRad;
    // Visible height at the target is ~1.4 * dist; 33 shows the whole ~32-block
    // model plus some margin on a 96-tall card.
    const double dist = 33.0;
    viewport->add_child(camera);
    camera->look_at_from_position(
        target + Vector3(dist * std::cos(pitch) * std::sin(yaw), dist * std::sin(pitch),
                         dist * std::cos(pitch) * std::cos(yaw)),
        target, Vector3(0, 1, 0));
    camera->make_current();
    add_spin(skin_gallery_spins_, holder);
    return box;
}

void SettingsMenu::apply_skin_textures(Node* model, const String& png_path) {
    if (model == nullptr) {
        return;
    }
    Ref<Image> image = Image::load_from_file(png_path);
    if (image.is_null() || image->is_empty()) {
        return;
    }
    // The saved PNG has the grain baked in, and the grid re-bakes it from the
    // sidecar's value so a skin looks on its card as it did in the maker.
    const String skin_name = png_path.get_file().get_basename();
    const double noise_value = load_skin_sidecar(skin_name);
    if (noise_value > 0.0) {
        const Ref<Image> noise_map = make_gallery_noise_map();
        const double amount = noise_value / 100.0 * kMaxGrain;
        const Ref<Image> out = SkinPixels::apply_gray_noise(image, noise_map, amount);
        if (out.is_valid()) {
            image = out;
        }
    }
    const Ref<Texture2D> texture = ImageTexture::create_from_image(image);
    const Array meshes = model->find_children("", "MeshInstance3D", true, false);
    for (int32_t i = 0; i < meshes.size(); ++i) {
        MeshInstance3D* mesh_instance = Object::cast_to<MeshInstance3D>(meshes[i]);
        if (mesh_instance == nullptr || mesh_instance->get_mesh().is_null()) {
            continue;
        }
        const Ref<Mesh> mesh = mesh_instance->get_mesh();
        for (int32_t surface = 0; surface < mesh->get_surface_count(); ++surface) {
            Ref<StandardMaterial3D> material = memnew(StandardMaterial3D);
            material->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, texture);
            material->set_texture_filter(BaseMaterial3D::TEXTURE_FILTER_NEAREST);
            mesh_instance->set_surface_override_material(surface, material);
        }
    }
}

Ref<Image> SettingsMenu::make_gallery_noise_map() {
    // The same seed SkinManager bakes with, so a card's grain matches the maker's.
    return SkinPixels::make_noise_map(64, 20240829);
}

Ref<Image> SettingsMenu::make_block_noise_map() {
    return SkinPixels::make_noise_map(16, 20240829);
}

Control* SettingsMenu::build_skin_gallery(double s) {
    const bool dark = skin_dark_mode_;
    const Color fg = dark ? Color(1, 1, 1, 1) : Color(0, 0, 0, 1);

    Control* overlay = memnew(Control);
    overlay->set_name("SkinGallery");
    overlay->set_anchors_preset(Control::PRESET_FULL_RECT);
    overlay->hide();
    overlay->set_mouse_filter(Control::MOUSE_FILTER_STOP);

    ColorRect* dim = memnew(ColorRect);
    dim->set_color(Color(0, 0, 0, 0.55));
    dim->set_anchors_preset(Control::PRESET_FULL_RECT);
    dim->set_mouse_filter(Control::MOUSE_FILTER_STOP);
    overlay->add_child(dim);

    // The gallery is a dialog of the interface, not of the page: the house panel
    // art, the same one the tool screens and the lab sit on.
    PanelContainer* panel = memnew(PanelContainer);
    panel->add_theme_stylebox_override("panel", UIArt::panel(s, Color(1, 1, 1, 1), 12.0));
    panel->set_anchors_preset(Control::PRESET_CENTER);
    panel->set_offset(SIDE_LEFT, -330.0 * s);
    panel->set_offset(SIDE_RIGHT, 330.0 * s);
    panel->set_offset(SIDE_TOP, -252.0 * s);
    panel->set_offset(SIDE_BOTTOM, 252.0 * s);
    panel->set_h_grow_direction(Control::GROW_DIRECTION_BOTH);
    panel->set_v_grow_direction(Control::GROW_DIRECTION_BOTH);
    overlay->add_child(panel);

    MarginContainer* margin = memnew(MarginContainer);
    margin->add_theme_constant_override("margin_left", int(8 * s));
    margin->add_theme_constant_override("margin_right", int(8 * s));
    margin->add_theme_constant_override("margin_top", int(6 * s));
    margin->add_theme_constant_override("margin_bottom", int(4 * s));
    panel->add_child(margin);

    VBoxContainer* box = memnew(VBoxContainer);
    box->add_theme_constant_override("separation", int(8 * s));
    margin->add_child(box);

    HBoxContainer* header = memnew(HBoxContainer);
    header->add_theme_constant_override("separation", int(8 * s));
    Label* title = memnew(Label);
    title->set_text("LOAD SKIN");
    title->set_h_size_flags(Control::SIZE_EXPAND_FILL);
    title->add_theme_font_override("font", settings_menu_detail::munro_font());
    title->add_theme_font_size_override("font_size", int(kUnitFont * s));
    title->add_theme_color_override("font_color", fg);
    header->add_child(title);
    Button* close_btn = make_widget_button("CLOSE", kUnitResetW);
    close_btn->connect("pressed", callable_mp(this, &SettingsMenu::close_skin_gallery));
    header->add_child(close_btn);
    box->add_child(header);

    ScrollContainer* scroll = memnew(ScrollContainer);
    scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
    scroll->set_v_size_flags(Control::SIZE_EXPAND_FILL);
    box->add_child(scroll);

    GridContainer* grid = memnew(GridContainer);
    grid->set_columns(kGridColumns);
    grid->set_h_size_flags(Control::SIZE_EXPAND_FILL);
    grid->add_theme_constant_override("h_separation", int(12 * s));
    grid->add_theme_constant_override("v_separation", int(12 * s));
    scroll->add_child(grid);

    Timer* timer = memnew(Timer);
    timer->set_name("GallerySpin");
    timer->set_wait_time(kSpinWait);
    timer->set_one_shot(false);
    timer->set_autostart(false);
    timer->connect("timeout", callable_mp(this, &SettingsMenu::spin_gallery_models));
    overlay->add_child(timer);

    skin_gallery_ = overlay;
    skin_gallery_grid_ = grid;
    skin_gallery_timer_ = timer;
    return overlay;
}
