// The Skin Maker screen's controller half: open/close, the stored rows, save, the pointer's
// routing and the name field's keyboard. The frame's layout and drawing are
// vk_skin_maker_draw.cpp, LOAD's dialog is vk_skin_maker_gallery.cpp, the shared helpers
// vk_skin_maker_internal.hpp, the body's ray cast vk_skin.cpp's pick_skin_body and the
// paint rules vk_skin_paint.cpp's.

#include "tools/vk/vk_skin_maker.hpp"

#include "tools/vk/vk_skin_maker_internal.hpp"

#include "tools/vk/vk_hud_internal.hpp"
#include "tools/vk/vk_maker_rows.hpp"
#include "tools/vk/vk_png_write.hpp"
#include "tools/vk/vk_skin.hpp"
#include "tools/vk/vk_window.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

namespace vk1 {
namespace detail {

namespace {

namespace page_paint = VoxelEngine::skin_paint;

// `SettingsMenu::sanitize_skin_name`: trimmed, spaces to underscores, identifier
// characters and dashes only, "myskin" when nothing survives.
std::string sanitize_skin_name(const std::string& raw) {
    std::string spaced;
    const auto first = raw.find_first_not_of(" \t");
    const auto last = raw.find_last_not_of(" \t");
    if (first != std::string::npos) spaced = raw.substr(first, last - first + 1);
    for (char& c : spaced) {
        if (c == ' ') c = '_';
    }
    std::string cleaned;
    for (const char c : spaced) {
        // Godot's is_valid_identifier is letters, digits and underscore; the dash is the
        // one extra the page allows. Anything else -- a dot above all -- is dropped, so a
        // name can never smuggle a path into the PNG stem.
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (ok) cleaned.push_back(c);
    }
    if (cleaned.size() > 32) cleaned.resize(32);
    return cleaned.empty() ? "myskin" : cleaned;
}

void write_noise_sidecar(const std::string& name, double noise) {
    const std::string path = "user/skins/" + name + ".json";
    std::FILE* file = std::fopen(path.c_str(), "wb");
    if (file == nullptr) return;
    const double clamped = std::clamp(noise, 0.0, 100.0);
    std::fprintf(file, "{\"noise\":%.6g}", clamped);
    std::fclose(file);
}

}  // namespace

SkinMakerScreen& skin_maker() {
    static SkinMakerScreen screen;
    return screen;
}

void SkinMakerScreen::open() {
    open_ = true;
    has_layout_ = false;
    left_down_ = right_down_ = orbiting_ = zooming_ = false;
    have_pointer_ = false;
    undo_down_ = false;
    grid_ = true;
    // `dark_` and `noise_` are not reset: stored rows (`gui/skin_dark_mode`,
    // `gui/skin_noise`) set them before the screen opens, so a run opens on the values the
    // file carried.
    yaw_ = -35.0f;
    pitch_ = 14.0f;
    dist_ = 34.0f;
    name_.focused = false;

    std::string error;
    const BodySkin skin = load_body_skin("skin", &error);
    farlands::skin::Image image = skin.image;
    if (image.empty()) {
        // No skin file: the page still paints, on the built-in palette's tan, so Save
        // produces the 64x64 atlas the reader expects rather than nothing.
        image.width = farlands::skin::kLayoutSize;
        image.height = farlands::skin::kLayoutSize;
        image.pixels.resize(static_cast<std::size_t>(image.width * image.height) * 4u, 0);
        for (int32_t y = 0; y < image.height; ++y) {
            for (int32_t x = 0; x < image.width; ++x) {
                const std::size_t at = (static_cast<std::size_t>(y) * image.width + x) * 4u;
                image.pixels[at] = 188;
                image.pixels[at + 1] = 152;
                image.pixels[at + 2] = 120;
                image.pixels[at + 3] = 255;
            }
        }
    }
    if (!error.empty()) {
        std::printf("[v1] skin maker: %s, painting the built-in atlas\n", error.c_str());
    }
    painter_state_ = make_skin_painter(image, {255, 255, 255, 255});
    painter_state_.face = whole_skin_atlas(image);
    picker_.set_colour(static_cast<std::uint8_t>(255), static_cast<std::uint8_t>(255),
                         static_cast<std::uint8_t>(255));
    painter_state_.colour = {picker_.red(), picker_.green(), picker_.blue(), 255};
    name_.text = skin.choice.name.substr(0, 32);
    name_.max_length = 32;
    std::snprintf(current_name_, sizeof current_name_, "%s", skin.choice.name.c_str());
    current_from_user_ = skin.choice.from_user;
    preview_stale_ = true;
    refresh_gallery();
    std::printf("[v1] skin maker: opened, body %dx%d, %d saved skins\n", image.width,
                image.height, gallery_count_);
    std::fflush(stdout);
}

void SkinMakerScreen::close() {
    open_ = false;
    has_layout_ = false;
    gallery_open_ = false;
    left_down_ = right_down_ = orbiting_ = zooming_ = false;
    painter_state_.painting = false;
    painter_state_.boxing = false;
    painter_state_.stroke_open = false;
    name_.focused = false;
}

void SkinMakerScreen::set_noise(float amount) {
    noise_ = amount > 0.0f ? amount : 0.0f;
    preview_stale_ = true;
}

void SkinMakerScreen::type_char(uint32_t codepoint) {
    if (open_ && name_.focused) name_.insert(codepoint);
}

void SkinMakerScreen::name_backspace() {
    if (open_ && name_.focused) name_.backspace();
}

void SkinMakerScreen::toggle_dark() {
    dark_ = !dark_;
    // The file keeps this row, so the toggle is a change worth writing.
    maker_row_changed();
    std::printf("[v1] skin maker: dark mode %s\n", dark_ ? "on" : "off");
    std::fflush(stdout);
}

void SkinMakerScreen::toggle_uv() { grid_ = !grid_; }

void SkinMakerScreen::cycle_tool() {
    cycle_skin_tool(painter_state_);
    preview_stale_ = true;
    std::printf("[v1] skin maker: tool '%s'\n", page_paint::tool_name(painter_state_.tool));
    std::fflush(stdout);
}

void SkinMakerScreen::undo() {
    const bool restored = skin_undo(painter_state_);
    preview_stale_ = true;
    std::printf("[v1] skin maker: undo %s, %d step(s) left\n",
                restored ? "restored" : "had nothing to restore",
                painter_state_.history.depth());
    std::fflush(stdout);
}

void SkinMakerScreen::update_noise_preview() {
    if (!preview_stale_) return;
    preview_image_ = noised_skin_image(painter_state_.image, noise_);
    preview_stale_ = false;
}

void SkinMakerScreen::save() {
    const std::string clean = sanitize_skin_name(name_.text);
    const std::string base = current_from_user_ ? clean : clean + "_edit";
    const std::string path = "user/skins/" + base + ".png";
    std::string error;
    if (!write_png_rgba(path, painter_state_.image.pixels.data(), painter_state_.image.width,
                        painter_state_.image.height, &error)) {
        std::printf("[v1] skin maker demo: save failed: %s\n", error.c_str());

        std::fflush(stdout);
        return;
    }
    // The sidecar keeps the noise the skin was saved with, so LOAD and the gallery's cards
    // restore the slider that made it -- the game's own pair of files.
    write_noise_sidecar(base, static_cast<double>(noise_));
    name_.text = base;
    std::snprintf(current_name_, sizeof current_name_, "%s", base.c_str());
    current_from_user_ = true;
    std::printf("[v1] skin maker: saved %s (%dx%d, %d stroke(s) kept)\n", path.c_str(),
                painter_state_.image.width, painter_state_.image.height,
                painter_state_.history.depth());
    std::fflush(stdout);
    refresh_gallery();
}

void SkinMakerScreen::pointer(Window& window, float px, float py) {
    if (!open_ || !has_layout_) return;
    const Layout layout = layout_of(extent_, scale_);
    const bool left = window.mouse_down(MouseButton::kLeft);
    const bool right = window.mouse_down(MouseButton::kRight);
    const bool edge = left && !left_down_;
    const bool release = !left && left_down_;
    const bool right_edge = right && !right_down_;
    const bool right_release = !right && right_down_;
    const float dx = have_pointer_ ? px - last_px_ : 0.0f;
    const float dy = have_pointer_ ? py - last_py_ : 0.0f;
    last_px_ = px;
    last_py_ = py;
    have_pointer_ = true;

    if (gallery_open_) {
        gallery_pointer(window, px, py, layout, edge, release);
        left_down_ = left;
        right_down_ = right;
        orbiting_ = zooming_ = false;
        return;
    }

    // Ctrl+Z is the game's own undo key on the preview (`skin_preview.cpp`'s _input).
    const bool ctrl = window.key_down(Key::kLeftControl);
    const bool undo_key = window.key_down(Key::kZ) && ctrl;
    if (undo_key && !undo_down_) undo();
    undo_down_ = undo_key;

    farlands::ui::Input in{px, py, left, edge, release, 0.0f};

    // The name field takes the press that lands on it and gives focus up to any other.
    if (edge) {
        name_.focused = layout.name.contains(px, py);
    }
    // The page's buttons, top row then bottom pair, each its own widget state.
    for (int32_t i = 0; i < 4; ++i) {
        top_[i].rect = layout.top[i];
        if (!top_[i].update(in)) continue;
        switch (i) {
            case 0: toggle_dark(); break;
            case 1: toggle_uv(); break;
            case 2: cycle_tool(); break;
            case 3: undo(); break;
        }
    }
    save_.rect = layout.save;
    if (save_.update(in)) save();
    load_.rect = layout.load;
    if (load_.update(in)) open_gallery();
    noise_slider_.rect = layout.noise;
    noise_slider_.min = 0.0;
    noise_slider_.max = 100.0;
    noise_slider_.step = 1.0;
    noise_slider_.value = noise_;
    if (noise_slider_.update(in)) {
        noise_ = static_cast<float>(noise_slider_.value);
        preview_stale_ = true;
        maker_row_changed();
        std::printf("[v1] skin maker: noise %.0f\n", noise_);
        std::fflush(stdout);
    }

    // The picker sees every frame's pointer; a change repaints the brush colour.
    if (picker_.pointer(px, py, left, edge)) {
        painter_state_.colour = {picker_.red(), picker_.green(), picker_.blue(), 255};
        preview_stale_ = true;
    }

    // The body: a press paints the face its ray hits or starts the orbit on empty space,
    // the held left button drags whichever began, and the held right button zooms.
    const bool in_preview = layout.preview.contains(px, py);
    if (edge && in_preview) {
        int32_t tx = 0;
        int32_t ty = 0;
        farlands::skin::Rect face;
        if (pick_skin_body(px, py, painter_state_.image, layout.body_x, layout.body_y,
                           layout.body_h * (34.0f / dist_), yaw_, pitch_, tx, ty, face)) {
            painter_state_.hit_face = face;
            last_tx_ = tx;
            last_ty_ = ty;
            skin_press(painter_state_, tx, ty);
            preview_stale_ = true;
        } else {
            orbiting_ = true;
        }
    }
    if (left && painter_state_.painting) {
        int32_t tx = 0;
        int32_t ty = 0;
        farlands::skin::Rect face;
        if (pick_skin_body(px, py, painter_state_.image, layout.body_x, layout.body_y,
                           layout.body_h * (34.0f / dist_), yaw_, pitch_, tx, ty, face)) {
            last_tx_ = tx;
            last_ty_ = ty;
            if (skin_drag(painter_state_, tx, ty) > 0) preview_stale_ = true;
        }
    }
    if (release && painter_state_.painting) {
        if (skin_release(painter_state_, last_tx_, last_ty_) > 0) preview_stale_ = true;
    }
    if (release) orbiting_ = false;
    if (right_edge && in_preview) zooming_ = true;
    if (right_release) zooming_ = false;
    if (orbiting_ && left) {
        yaw_ -= dx * 0.35f;
        pitch_ = std::clamp(pitch_ - dy * 0.35f, -85.0f, 85.0f);
    }
    if (zooming_ && right) {
        dist_ = std::clamp(dist_ - dy * 0.25f, 8.0f, 70.0f);
    }
    left_down_ = left;
    right_down_ = right;
}

int run_skin_maker_demo() {
    // A headless round trip: one stroke, one save, and the file read back through the reader a
    // run wears. No window and no GPU, which is the check a machine without a display can run.
    const BodySkin skin = load_body_skin("skin");
    if (skin.image.empty()) {
        std::printf("[v1] skin maker demo: no skin to paint\n");
        std::fflush(stdout);
        return 1;
    }
    SkinPainter painter = make_skin_painter(skin.image, {255, 255, 255, 255});
    painter.face = whole_skin_atlas(skin.image);
    const int32_t pressed = skin_press(painter, 9, 9);
    skin_drag(painter, 12, 9);
    skin_release(painter, 12, 9);
    std::printf("[v1] skin maker demo: painted %d texel(s), %d stroke(s), tool '%s'\n",

                pressed, painter.history.depth(),
                page_paint::tool_name(painter.tool));
    const char* path = "user/skins/v1_maker_demo.png";
    std::string error;
    if (!write_png_rgba(path, painter.image.pixels.data(), painter.image.width,
                        painter.image.height, &error)) {
        std::printf("[v1] skin maker demo: save failed: %s\n", error.c_str());

        std::fflush(stdout);
        return 1;
    }
    const BodySkin back = load_body_skin("v1_maker_demo");
    const std::array<std::uint8_t, 4> before = painter.image.at(9, 9);
    const std::array<std::uint8_t, 4> after = back.image.at(9, 9);
    std::printf("[v1] skin maker demo: wrote %s, read back %dx%d, texel 9,9 %u,%u,%u,%u "
                "against %u,%u,%u,%u\n",

                path, back.image.width, back.image.height, before[0], before[1], before[2],
                before[3], after[0], after[1], after[2], after[3]);
    std::fflush(stdout);
    return back.loaded && before == after ? 0 : 1;
}

}  // namespace detail
}  // namespace vk1
