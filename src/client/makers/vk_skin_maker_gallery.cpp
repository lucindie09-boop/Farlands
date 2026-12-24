// The Skin Maker's LOAD dialog: the dim, the panel, the five-column grid of saved skins,
// each card a spinning body over its name and its delete. Split from vk_skin_maker.cpp
// when the screen passed the 500-line cap; the roster and sidecar helpers live in
// vk_skin_maker_internal.hpp.

#include "src/client/makers/vk_skin_maker.hpp"

#include "src/client/makers/vk_skin_maker_internal.hpp"

#include "src/client/makers/vk_maker_rows.hpp"
#include "src/client/makers/vk_skin.hpp"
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

// `userdata/skins`'s png stems plus the shipped skin, the gallery's whole roster -- the game's
// list_saved_skins plus its always-present "skin" card.
void saved_skin_names(std::vector<std::string>& out) {
    std::error_code code;
    const std::filesystem::path root{"userdata/skins"};
    if (std::filesystem::is_directory(root, code)) {
        for (const std::filesystem::directory_entry& entry :
             std::filesystem::directory_iterator(root, code)) {
            if (!entry.is_regular_file(code)) continue;
            if (entry.path().extension() != ".png") continue;
            out.push_back(entry.path().stem().string());
        }
    }
    out.push_back("skin");
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
}

}  // namespace

void SkinMakerScreen::open_gallery() {
    refresh_gallery();
    gallery_open_ = true;
    gallery_scroll_ = 0.0f;
    std::printf("[v1] skin maker: gallery open, %d skins\n", gallery_count_);
    std::fflush(stdout);
}

void SkinMakerScreen::close_gallery() {
    gallery_open_ = false;
    gallery_scroll_ = 0.0f;
}

bool SkinMakerScreen::dismiss_top() {
    if (!gallery_open_) return false;
    close_gallery();
    return true;
}

void SkinMakerScreen::load_skin(const char* skin_name) {
    const BodySkin skin = load_body_skin(skin_name);
    if (!skin.loaded || skin.image.empty()) {
        std::printf("[v1] skin maker: load: %s did not decode\n", skin_name);
        std::fflush(stdout);
        return;
    }
    painter_state_ = make_skin_painter(skin.image, {255, 255, 255, 255});
    painter_state_.face = whole_skin_atlas(skin.image);
    picker_.set_colour(static_cast<std::uint8_t>(255), static_cast<std::uint8_t>(255),
                         static_cast<std::uint8_t>(255));
    painter_state_.colour = {picker_.red(), picker_.green(), picker_.blue(), 255};
    yaw_ = -35.0f;
    pitch_ = 14.0f;
    dist_ = 34.0f;
    name_.text = skin_name;
    std::snprintf(current_name_, sizeof current_name_, "%s", skin_name);
    current_from_user_ = skin.choice.from_user;
    // The sidecar's noise comes back with the skin, the game's load_named_skin.
    const double sidecar = skin_sidecar_noise(skin_name);
    set_noise(static_cast<float>(sidecar));
    preview_stale_ = true;
    close_gallery();
    maker_row_changed();
    std::printf("[v1] skin maker: loaded '%s' (%dx%d, noise %.0f)\n", skin_name,
                skin.image.width, skin.image.height, sidecar);
    std::fflush(stdout);
}

void SkinMakerScreen::delete_skin(const char* skin_name) {
    std::error_code code;
    const std::string base = "userdata/skins/" + std::string(skin_name);
    std::filesystem::remove(base + ".png", code);
    std::filesystem::remove(base + ".json", code);
    std::printf("[v1] skin maker: deleted '%s'\n", skin_name);
    std::fflush(stdout);
    refresh_gallery();
}

void SkinMakerScreen::refresh_gallery() {
    gallery_count_ = 0;
    std::vector<std::string> names;
    saved_skin_names(names);
    for (const std::string& name : names) {
        if (gallery_count_ >= kGalleryMax) break;
        GallerySkin& card = gallery_[gallery_count_];
        const BodySkin skin = load_body_skin(name);
        if (!skin.loaded || skin.image.empty()) continue;
        std::snprintf(card.name, sizeof card.name, "%s", name.c_str());
        card.from_user = skin.choice.from_user;
        card.noise = static_cast<float>(skin_sidecar_noise(name));
        // The card wears the grain its sidecar kept, baked once here rather than every
        // frame, which is what the game's refresh does before the grid is drawn.
        card.image = noised_skin_image(skin.image, card.noise);
        ++gallery_count_;
    }
}

void SkinMakerScreen::gallery_pointer(Window& window, float px, float py,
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
            delete_skin(gallery_[i].name);
            return;
        }
        if (layout.cards[i].contains(px, py) || layout.card_names[i].contains(px, py)) {
            load_skin(gallery_[i].name);
            return;
        }
    }
}

}  // namespace detail
}  // namespace vk1
