// The Block Maker screen's controller half: open/close, the stored rows, save, the pointer's
// routing and the name field's keyboard. The frame's layout and drawing are
// vk_block_maker_draw.cpp, LOAD's dialog is vk_block_maker_gallery.cpp, the shared helpers
// vk_block_maker_internal.hpp, the cube's ray cast vk_block_cube.cpp's pick_block_cube and
// the paint rules vk_skin_paint.cpp's.

#include "tools/vk/vk_block_maker.hpp"

#include "tools/vk/vk_block_maker_internal.hpp"
#include "tools/vk/vk_hud_internal.hpp"
#include "tools/vk/vk_maker_rows.hpp"
#include "tools/vk/vk_png_write.hpp"
#include "tools/vk/vk_skin_maker.hpp"
#include "tools/vk/vk_texture_sources.hpp"
#include "tools/vk/vk_window.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>

namespace vk1 {
namespace detail {

namespace {

namespace page_paint = VoxelEngine::skin_paint;

// BlockManager's own atlas: every face maps the same 16x16 picture.
constexpr int32_t kAtlas = 16;

// `SettingsMenu::sanitize_block_name`: trimmed, spaces to underscores, identifier
// characters and dashes only, "myblock" when nothing survives.
std::string sanitize_block_name(const std::string& raw) {
    std::string spaced;
    const auto first = raw.find_first_not_of(" \t");
    const auto last = raw.find_last_not_of(" \t");
    if (first != std::string::npos) spaced = raw.substr(first, last - first + 1);
    for (char& c : spaced) {
        if (c == ' ') c = '_';
    }
    std::string cleaned;
    for (const char c : spaced) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (ok) cleaned.push_back(c);
    }
    if (cleaned.size() > 32) cleaned.resize(32);
    return cleaned.empty() ? "myblock" : cleaned;
}

void write_noise_sidecar(const std::string& name, double noise) {
    const std::string path = "user/blocks/" + name + ".json";
    std::FILE* file = std::fopen(path.c_str(), "wb");
    if (file == nullptr) return;
    const double clamped = std::clamp(noise, 0.0, 100.0);
    std::fprintf(file, "{\"noise\":%.6g}", clamped);
    std::fclose(file);
}

// `user/blocks`'s png stems, the gallery's whole roster -- the game's list_saved_blocks.
// Defined in vk_block_maker_gallery.cpp for the refresh; declared here for open()'s count.

// A PNG on disk as a 16x16 atlas image: BlockManager::resized_to_atlas's NEAREST resize,
// or an empty image when the file will not decode.
farlands::skin::Image load_block_image(const std::string& path) {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> pixels;
    if (!decode_image_rgba8(path, width, height, pixels) || width <= 0 || height <= 0) {
        return {};
    }
    farlands::skin::Image image;
    image.width = static_cast<int32_t>(width);
    image.height = static_cast<int32_t>(height);
    image.pixels = std::move(pixels);
    if (image.width != kAtlas || image.height != kAtlas) {
        // NEAREST onto the atlas, the game's resize: these are pixels, and a filtered
        // resize would invent colours the painter never chose.
        farlands::skin::Image resized;
        resized.width = kAtlas;
        resized.height = kAtlas;
        resized.pixels.resize(static_cast<std::size_t>(kAtlas) * kAtlas * 4u);
        for (int32_t y = 0; y < kAtlas; ++y) {
            for (int32_t x = 0; x < kAtlas; ++x) {
                const int32_t sx = x * image.width / kAtlas;
                const int32_t sy = y * image.height / kAtlas;
                const std::size_t from =
                    (static_cast<std::size_t>(sy) * image.width + sx) * 4u;
                const std::size_t to =
                    (static_cast<std::size_t>(y) * kAtlas + x) * 4u;
                for (int c = 0; c < 4; ++c) resized.pixels[to + c] = image.pixels[from + c];
            }
        }
        return resized;
    }
    return image;
}

// BlockManager::_ready's own order: the last session's block, then the stone texture, then
// a white atlas so the painter always has texels.
farlands::skin::Image block_start_image() {
    farlands::skin::Image image = load_block_image("user/current_block.png");
    if (!image.empty()) return image;
    image = load_block_image("assets/textures/blocks/stone.png");
    if (!image.empty()) return image;
    image.width = kAtlas;
    image.height = kAtlas;
    image.pixels.assign(static_cast<std::size_t>(kAtlas) * kAtlas * 4u, 255);
    return image;
}

}  // namespace

BlockMakerScreen& block_maker() {
    static BlockMakerScreen screen;
    return screen;
}

bool BlockMakerScreen::dark() const { return skin_maker().dark(); }

void BlockMakerScreen::toggle_dark() {
    // The flag is the skin screen's, which is the game's one `skin_dark_mode_` both pages
    // share; the stored row is written from it either way.
    skin_maker().set_dark(!skin_maker().dark());
    maker_row_changed();
    std::printf("[v1] block maker: dark mode %s\n", skin_maker().dark() ? "on" : "off");
    std::fflush(stdout);
}

void BlockMakerScreen::open() {
    open_ = true;
    has_layout_ = false;
    left_down_ = right_down_ = orbiting_ = zooming_ = false;
    have_pointer_ = false;
    undo_down_ = false;
    // `noise_` is not reset: the stored `gui/block_noise` row sets it before the screen
    // opens, so a run opens on the value the file carried.
    yaw_ = -35.0f;
    pitch_ = 14.0f;
    dist_ = 37.0f;
    name_.focused = false;
    if (name_.text.empty()) {
        name_.text = "myblock";
        name_.max_length = 32;
    }

    const farlands::skin::Image image = block_start_image();
    painter_state_ = make_skin_painter(image, {255, 255, 255, 255});
    painter_state_.face = whole_skin_atlas(image);
    picker_.set_colour(static_cast<std::uint8_t>(255), static_cast<std::uint8_t>(255),
                       static_cast<std::uint8_t>(255));
    painter_state_.colour = {picker_.red(), picker_.green(), picker_.blue(), 255};
    preview_stale_ = true;
    refresh_gallery();
    std::printf("[v1] block maker: opened, texture %dx%d, %d saved blocks\n", image.width,
                image.height, gallery_count_);
    std::fflush(stdout);
}

void BlockMakerScreen::close() {
    open_ = false;
    has_layout_ = false;
    gallery_open_ = false;
    left_down_ = right_down_ = orbiting_ = zooming_ = false;
    painter_state_.painting = false;
    painter_state_.boxing = false;
    painter_state_.stroke_open = false;
    name_.focused = false;
    write_current_block();
}

void BlockMakerScreen::set_noise(float amount) {
    noise_ = amount > 0.0f ? amount : 0.0f;
    preview_stale_ = true;
}

void BlockMakerScreen::type_char(uint32_t codepoint) {
    if (open_ && name_.focused) name_.insert(codepoint);
}

void BlockMakerScreen::name_backspace() {
    if (open_ && name_.focused) name_.backspace();
}

void BlockMakerScreen::toggle_uv() { grid_ = !grid_; }

void BlockMakerScreen::cycle_tool() {
    cycle_skin_tool(painter_state_);
    preview_stale_ = true;
    std::printf("[v1] block maker: tool '%s'\n",
                page_paint::tool_name(painter_state_.tool));
    std::fflush(stdout);
}

void BlockMakerScreen::undo() {
    const bool restored = skin_undo(painter_state_);
    preview_stale_ = true;
    std::printf("[v1] block maker: undo %s, %d step(s) left\n",
                restored ? "restored" : "had nothing to restore",
                painter_state_.history.depth());
    std::fflush(stdout);
}

void BlockMakerScreen::update_noise_preview() {
    if (!preview_stale_) return;
    preview_image_ = noised_block_image(painter_state_.image, noise_);
    preview_stale_ = false;
}

void BlockMakerScreen::write_current_block() {
    // BlockManager's debounced save: the clean image the painter holds, mirrored so the next
    // run -- and the Godot build -- opens on what was last painted. The noise slider is a
    // display effect here, so the file never carries the grain; the stored row brings it
    // back, which is the same picture the game's noise_base snapshot produces.
    std::string error;
    if (!write_png_rgba("user/current_block.png", painter_state_.image.pixels.data(),
                        painter_state_.image.width, painter_state_.image.height, &error)) {
        std::printf("[v1] block maker: current_block save failed: %s\n", error.c_str());
        std::fflush(stdout);
    }
}

void BlockMakerScreen::save() {
    const std::string base = sanitize_block_name(name_.text);
    const std::string dir = "user/blocks";
    std::error_code code;
    std::filesystem::create_directories(dir, code);
    const std::string path = dir + "/" + base + ".png";
    std::string error;
    if (!write_png_rgba(path, painter_state_.image.pixels.data(), painter_state_.image.width,
                        painter_state_.image.height, &error)) {
        std::printf("[v1] block maker: save failed: %s\n", error.c_str());
        std::fflush(stdout);
        return;
    }
    // The sidecar keeps the noise the block was saved with, so LOAD and the gallery's cards
    // restore the slider that made it -- the game's own pair of files.
    write_noise_sidecar(base, static_cast<double>(noise_));
    name_.text = base;
    std::printf("[v1] block maker: saved %s (%dx%d, %d stroke(s) kept)\n", path.c_str(),
                painter_state_.image.width, painter_state_.image.height,
                painter_state_.history.depth());
    std::fflush(stdout);
    refresh_gallery();
}

void BlockMakerScreen::pointer(Window& window, float px, float py) {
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

    // Ctrl+Z is the game's own undo key on the preview (`block_preview.cpp`'s _input).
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
        std::printf("[v1] block maker: noise %.0f\n", noise_);
        std::fflush(stdout);
    }

    // The picker sees every frame's pointer; a change repaints the brush colour.
    if (picker_.pointer(px, py, left, edge)) {
        painter_state_.colour = {picker_.red(), picker_.green(), picker_.blue(), 255};
        preview_stale_ = true;
    }

    // The cube: a press paints the texel its ray hits or starts the orbit on empty space,
    // the held left button drags whichever began, and the held right button zooms. The
    // game's pick is a triangle raycast whose UV answer is the same affine read
    // pick_block_cube makes of the cube's own faces.
    const bool in_preview = layout.preview.contains(px, py);
    BlockCubeView cube_view;
    cube_view.cx = layout.preview.x + layout.preview.w * 0.5f;
    cube_view.cy = layout.preview.y + layout.preview.h * 0.5f;
    cube_view.yaw = yaw_;
    cube_view.pitch = pitch_;
    cube_view.dist = dist_;
    cube_view.viewport_h = 400.0f;
    cube_view.fit = std::min(layout.preview.w, layout.preview.h) / 400.0f;
    const BlockCubeCamera camera = block_cube_camera(cube_view);
    const auto pick_texel = [&camera](float sx, float sy, int32_t& tx, int32_t& ty) {
        float u = 0.0f;
        float v = 0.0f;
        if (!pick_block_cube(camera, sx, sy, u, v)) return false;
        tx = std::clamp(static_cast<int32_t>(u * kAtlas), 0, kAtlas - 1);
        ty = std::clamp(static_cast<int32_t>(v * kAtlas), 0, kAtlas - 1);
        return true;
    };
    if (edge && in_preview) {
        int32_t tx = 0;
        int32_t ty = 0;
        if (pick_texel(px, py, tx, ty)) {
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
        if (pick_texel(px, py, tx, ty)) {
            last_tx_ = tx;
            last_ty_ = ty;
            if (skin_drag(painter_state_, tx, ty) > 0) preview_stale_ = true;
        }
    }
    if (release && painter_state_.painting) {
        if (skin_release(painter_state_, last_tx_, last_ty_) > 0) {
            preview_stale_ = true;
            write_current_block();
        }
    }
    if (release) orbiting_ = false;
    if (right_edge && in_preview) zooming_ = true;
    if (right_release) zooming_ = false;
    if (orbiting_ && left) {
        yaw_ -= dx * 0.35f;
        pitch_ = std::clamp(pitch_ - dy * 0.35f, -85.0f, 85.0f);
    }
    if (zooming_ && right) {
        dist_ = std::clamp(dist_ - dy * 0.25f, 12.0f, 40.0f);
    }
    left_down_ = left;
    right_down_ = right;
}

int run_block_maker_demo() {
    // A headless round trip: one stroke, one save, and the file read back through the same
    // image reader a gallery card uses. No window and no GPU, which is the check a machine
    // without a display can run.
    const farlands::skin::Image image = block_start_image();
    if (image.empty()) {
        std::printf("[v1] block maker demo: no block to paint\n");
        std::fflush(stdout);
        return 1;
    }
    SkinPainter painter = make_skin_painter(image, {255, 255, 255, 255});
    painter.face = whole_skin_atlas(image);
    const int32_t pressed = skin_press(painter, 4, 4);
    skin_drag(painter, 7, 4);
    skin_release(painter, 7, 4);
    std::printf("[v1] block maker demo: painted %d texel(s), %d stroke(s), tool '%s'\n",
                pressed, painter.history.depth(),
                page_paint::tool_name(painter.tool));
    const char* path = "user/blocks/v1_maker_demo.png";
    std::string error;
    if (!write_png_rgba(path, painter.image.pixels.data(), painter.image.width,
                        painter.image.height, &error)) {
        std::printf("[v1] block maker demo: save failed: %s\n", error.c_str());
        std::fflush(stdout);
        return 1;
    }
    const farlands::skin::Image back = load_block_image(path);
    const std::array<std::uint8_t, 4> before = painter.image.at(4, 4);
    const std::array<std::uint8_t, 4> after = back.at(4, 4);
    std::printf("[v1] block maker demo: wrote %s, read back %dx%d, texel 4,4 %u,%u,%u,%u "
                "against %u,%u,%u,%u\n",
                path, back.width, back.height, before[0], before[1], before[2], before[3],
                after[0], after[1], after[2], after[3]);
    std::fflush(stdout);
    return !back.empty() && before == after ? 0 : 1;
}

}  // namespace detail
}  // namespace vk1
