#ifndef FARLANDS_VK_SKIN_HPP
#define FARLANDS_VK_SKIN_HPP

// -----------------------------------------------------------------------------
// The skin a V1 body wears, read from disk.
//
// The rule is the game's and lives in `src/core/skin_manager.hpp`; this is the part that
// touches a file: it lists `userdata/skins/*.png`, adds the shipped `assets/textures/skin.png`
// as "skin", lets the preferred name win, and decodes the winner with the same PNG reader
// the block textures use. A skin that will not decode falls back to the shipped one and
// then to the built-in palette, so a bad file costs a line, not a frame.
//
// `--skin-demo` prints what a run would wear without opening a window, and
// `draw_skin_body` paints the game's player body -- head, body, two arms, two legs, each box
// sampling its own faces of the 64x64 atlas -- turned and lit as one figure. The game's half is
// `godot_bindings/skin_preview.hpp`: a real `player_model` instance under a camera, and the same
// 64x64 atlas.
//
// `draw_skin_face` is the older preview: the head's front face as 64 solid quads, which is what
// `Hud::set_skin_face` still hands over. `draw_skin_body` takes the run's image, so a caller that
// has one draws the whole body instead; the two stand side by side until the HUD carries the
// image.
// -----------------------------------------------------------------------------

#include "core/skin_pixels.hpp"
#include "core/skin_manager.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace vk1 {
namespace detail {

class UiRenderer;

struct BodySkin {
    farlands::skin::Image image;
    farlands::skin::Palette palette;
    farlands::skin::Choice choice;
    bool loaded = false;
};

// The skin this run wears: `preferred` when the install has it, else the shipped skin,
// else the built-in palette. Never fails; `error` says what went wrong on the way.
BodySkin load_body_skin(const std::string& preferred, std::string* error = nullptr);

// One line: the file, its size, and the four palette colours.
void print_skin_line(const BodySkin& skin);

// The head's front face, for the HUD preview.
std::array<std::array<std::uint8_t, 4>,
           static_cast<std::size_t>(farlands::skin::kFaceSize) *
               static_cast<std::size_t>(farlands::skin::kFaceSize)>
skin_face(const BodySkin& skin);

// `--skin-demo [name]`: print the choice and its palette. Returns the process code.
int run_skin_demo(const std::string& preferred);

// The 8x8 face at the top-left, `scale` HUD pixels a texel.
void draw_skin_face(UiRenderer& ui, std::array<std::array<std::uint8_t, 4>, 64> face, float scale);

// The game's player body, standing in a box `height` pixels tall whose top-left corner is at
// (x, y): the classic 8x8x8 head, 8x12x4 body and 4x12x4 arms and legs, every one of their six
// faces read from the skin's own atlas island and drawn as its own texels. `yaw` and `pitch` are
// degrees, the game's own preview camera being -35 and 14 (`skin_preview.hpp`'s `yaw_`, `pitch_`).
// A skin with no image draws nothing, which is what a run without `--skin-preview` asks for.
void draw_skin_body(UiRenderer& ui, const farlands::skin::Image& image, float x, float y,
                    float height, float yaw = -35.0f, float pitch = 14.0f,
                    bool uv_grid = false);

// The body's ray cast, the picker's `raycast_uv`: which atlas texel the pointer at (px, py)
// lands on when the figure is drawn exactly as `draw_skin_body` draws it -- same box `x, y,
// height`, same `yaw`/`pitch` degrees. `out_face` is the hit face's atlas rectangle, the
// bound the fill and box tools paint inside. False on empty space or an empty image, which
// is the game's orbit-instead-of-paint case.
bool pick_skin_body(float px, float py, const farlands::skin::Image& image, float x, float y,
                    float height, float yaw, float pitch, int32_t& out_tx, int32_t& out_ty,
                    farlands::skin::Rect& out_face);

// The inventory screen's player view: the same figure in the field's rectangle (x, y, w, h),
// orthographic and straight on like the game's SubViewport preview. `turn`, `head_yaw` and
// `head_pitch` are the game's own pre-radian values (`atan(offset / ref) * degrees`), so the
// caller hands over what `Inventory::turn_preview`/`apply_head_look` computed.
void draw_inventory_preview(UiRenderer& ui, const farlands::skin::Image& image, float x,
                            float y, float w, float h, float turn, float head_yaw,
                            float head_pitch);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_SKIN_HPP
