// The Block Maker's LOAD dialog: the dim, the panel, the five-column grid of saved blocks,
// each card a spinning cube over its name and its delete. Split from vk_block_maker.cpp
// when the screen passed the 500-line cap; the sidecar helpers live in
// vk_block_maker_internal.hpp and the image reader is vk_block_maker.cpp's own.

#include "src/client/makers/vk_block_maker.hpp"

#include "src/client/makers/vk_block_maker_internal.hpp"

#include "src/client/makers/vk_maker_rows.hpp"
#include "src/client/render/vk_texture_sources.hpp"
#include "src/client/platform/vk_window.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

// `userdata/blocks`'s png stems, the gallery's whole roster -- the game's list_saved_blocks.
void saved_block_names(std::vector<std::string>& out) {
    std::error_code code;
    const std::filesystem::path root{"userdata/blocks"};
    if (std::filesystem::is_directory(root, code)) {
        for (const std::filesystem::directory_entry& entry :
             std::filesystem::directory_iterator(root, code)) {
            if (!entry.is_regular_file(code)) continue;
            if (entry.path().extension() != ".png") continue;
            out.push_back(entry.path().stem().string());
        }
    }
    std::sort(out.begin(), out.end());
}

// A saved block's PNG as the card's image: decoded at its own size then NEAREST-resized
// onto the 16x16 atlas, the same read vk_block_maker.cpp's load_block_image makes -- kept
// local so this file does not reach into the other's anonymous namespace.
farlands::skin::Image gallery_block_image(const std::string& name) {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> pixels;
    const std::string path = "userdata/blocks/" + name + ".png";
    if (!decode_image_rgba8(path, width, height, pixels) || width <= 0 || height <= 0) {
        return {};
    }
    farlands::skin::Image image;
    image.width = static_cast<int32_t>(width);
    image.height = static_cast<int32_t>(height);
    image.pixels = std::move(pixels);
    if (image.width == 16 && image.height == 16) return image;
    farlands::skin::Image resized;
    resized.width = 16;
    resized.height = 16;
    resized.pixels.resize(static_cast<std::size_t>(16) * 16u * 4u);
    for (int32_t y = 0; y < 16; ++y) {
        for (int32_t x = 0; x < 16; ++x) {
            const int32_t sx = x * image.width / 16;
            const int32_t sy = y * image.height / 16;
            const std::size_t from =
                (static_cast<std::size_t>(sy) * image.width + sx) * 4u;
            const std::size_t to = (static_cast<std::size_t>(y) * 16 + x) * 4u;
            for (int c = 0; c < 4; ++c) resized.pixels[to + c] = image.pixels[from + c];
        }
    }
    return resized;
}

}  // namespace

void BlockMakerScreen::open_gallery() {
    refresh_gallery();
    gallery_open_ = true;
    gallery_scroll_ = 0.0f;
    std::printf("[v1] block maker: gallery open, %d blocks\n", gallery_count_);
    std::fflush(stdout);
}

void BlockMakerScreen::close_gallery() {
    gallery_open_ = false;
    gallery_scroll_ = 0.0f;
}

bool BlockMakerScreen::dismiss_top() {
    if (!gallery_open_) return false;
    close_gallery();
    return true;
}

void BlockMakerScreen::load_block(const char* block_name) {
    const farlands::skin::Image image = gallery_block_image(block_name);
    if (image.empty()) {
        std::printf("[v1] block maker: load: %s did not decode\n", block_name);
        std::fflush(stdout);
        return;
    }
    painter_state_ = make_skin_painter(image, {255, 255, 255, 255});
    painter_state_.face = whole_skin_atlas(image);
    picker_.set_colour(static_cast<std::uint8_t>(255), static_cast<std::uint8_t>(255),
                       static_cast<std::uint8_t>(255));
    painter_state_.colour = {picker_.red(), picker_.green(), picker_.blue(), 255};
    yaw_ = -35.0f;
    pitch_ = 14.0f;
    dist_ = 37.0f;
    name_.text = block_name;
    // The sidecar's noise comes back with the block, the game's load_named_block: the
    // slider takes the saved value and the preview wears it.
    const double sidecar = block_sidecar_noise(block_name);
    set_noise(static_cast<float>(sidecar));
    preview_stale_ = true;
    close_gallery();
    maker_row_changed();
    write_current_block();
    std::printf("[v1] block maker: loaded '%s' (%dx%d, noise %.0f)\n", block_name,
                image.width, image.height, sidecar);
    std::fflush(stdout);
}

void BlockMakerScreen::delete_block(const char* block_name) {
    std::error_code code;
    const std::string base = "userdata/blocks/" + std::string(block_name);
    std::filesystem::remove(base + ".png", code);
    std::filesystem::remove(base + ".json", code);
    std::printf("[v1] block maker: deleted '%s'\n", block_name);
    std::fflush(stdout);
    refresh_gallery();
}

void BlockMakerScreen::refresh_gallery() {
    gallery_count_ = 0;
    std::vector<std::string> names;
    saved_block_names(names);
    for (const std::string& name : names) {
        if (gallery_count_ >= kGalleryMax) break;
        GalleryBlock& card = gallery_[gallery_count_];
        card.image = gallery_block_image(name);
        if (card.image.empty()) continue;
        std::snprintf(card.name, sizeof card.name, "%s", name.c_str());
        card.noise = static_cast<float>(block_sidecar_noise(name));
        // The card wears the grain its sidecar kept, baked once here rather than every
        // frame, which is what the game's make_block_gallery_view does before the grid
        // is drawn.
        card.image = noised_block_image(card.image, card.noise);
        ++gallery_count_;
    }
}

void BlockMakerScreen::gallery_pointer(Window& window, float px, float py,
                                       const Layout& layout, bool pressed, bool released) {
    close_.rect = layout.close;
    farlands::ui::Input in{px, py, window.mouse_down(MouseButton::kLeft), pressed, released,
                           0.0f};
    const double wheel = window.take_wheel();
    in.wheel = static_cast<float>(wheel);
    if (close_.update(in)) {
        close_gallery();
        return;
    }
    // The wheel scrolls the grid; the cards' own presses are the edges below.
    if (in.wheel != 0.0f) {
        gallery_scroll_ = std::max(0.0f, gallery_scroll_ - in.wheel * 48.0f * scale_);
    }
    if (!pressed) return;
    for (int32_t i = 0; i < gallery_count_; ++i) {
        if (layout.card_del[i].contains(px, py)) {
            delete_block(gallery_[i].name);
            return;
        }
        if (layout.cards[i].contains(px, py) || layout.card_names[i].contains(px, py)) {
            load_block(gallery_[i].name);
            return;
        }
    }
}

}  // namespace detail
}  // namespace vk1
