// The Liquid Texture Lab's footer and its two popups: the OptionButton dropdown and
// the ramp colour picker. See vk_liquid_screen.hpp; the settings and preview columns
// are vk_liquid_screen_draw.cpp, the shared painters vk_liquid_screen_draw_internal.hpp.

#include "src/client/makers/vk_liquid_screen.hpp"

#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/makers/vk_liquid_screen_draw_internal.hpp"
#include "src/client/makers/vk_liquid_screen_internal.hpp"
#include "src/client/ui/vk_ui_font.hpp"
#include "src/client/ui/vk_widgets.hpp"

#include <algorithm>
#include <cstdint>
#include <string>

namespace vk1 {
namespace detail {

namespace {

namespace lab = VoxelEngine::liquid_lab;
namespace panel = farlands::ui::liquid_lab_panel;
namespace dr = lab_draw;

}  // namespace

void LiquidLabScreen::draw_footer(UiRenderer& ui) {
    // The footer is the game's last row inside the panel: its buttons from the left,
    // each as wide as its label plus the button chrome, 6 px apart.
    for (const FootWidget& w : foot_) {
        const bool hovered = w.rect.contains(hover_px_, hover_py_);
        switch (w.kind) {
            case kPlay:
                dr::draw_lab_button(ui, w.rect, playing_ ? "Pause" : "Play", 13.0f, hovered,
                                    false, dr::kRowLabel);
                break;
            case kStep:
                dr::draw_lab_button(ui, w.rect, "Step", 13.0f, hovered, false, dr::kRowLabel);
                break;
            case kRegenerate:
                dr::draw_lab_button(ui, w.rect, "Regenerate", 13.0f, hovered, false,
                                    dr::kRowLabel);
                break;
            case kResetStyle:
                dr::draw_lab_button(ui, w.rect, "Reset style", 13.0f, hovered, false,
                                    dr::kRowLabel);
                break;
            case kNameLabel:
                draw_line(ui, w.rect.x, dr::text_y(ui, w.rect.y, w.rect.h, 12.0f), "Name",
                          dr::kRowLabel, dr::px_scale(12.0f));
                break;
            case kNameEdit:
                draw_text_field(ui, w.rect, 13.0f / 8.0f, name_field_, WidgetColours{});
                break;
            case kSave:
                dr::draw_lab_button(ui, w.rect, "Save", 13.0f, hovered, false, dr::kRowLabel);
                break;
            case kDelete:
                dr::draw_lab_button(ui, w.rect, "Delete", 13.0f, hovered, false,
                                    dr::kRowLabel);
                break;
            case kLoadPick: {
                const char* item = load_names_.empty()
                                       ? "(no strips saved)"
                                       : load_names_[std::clamp(
                                             load_index_, 0,
                                             static_cast<int32_t>(load_names_.size() - 1))]
                                             .c_str();
                dr::draw_option_button(ui, w.rect, item, hovered, open_pick_ == 1);
                break;
            }
            case kLoad:
                dr::draw_lab_button(ui, w.rect, "Load", 13.0f, hovered, false, dr::kRowLabel);
                break;
            case kLiveLabel:
                draw_line(ui, w.rect.x, dr::text_y(ui, w.rect.y, w.rect.h, 12.0f),
                          "Live onto", dr::kRowLabel, dr::px_scale(12.0f));
                break;
            case kTargetPick: {
                const char* item = lab::kTargets[std::clamp(target_index_, 0, 2)];
                dr::draw_option_button(ui, w.rect, item, hovered, open_pick_ == 2);
                break;
            }
            case kLiveToggle:
                // A toggle held down IS on, the same convention the settings rows use.
                dr::draw_lab_button(ui, w.rect, "Live", 13.0f, hovered, live_on_,
                                    dr::kRowLabel);
                break;
            case kBind:
                dr::draw_lab_button(ui, w.rect, "Bind to world", 13.0f, hovered, false,
                                    dr::kRowLabel);
                break;
            case kWorldToggle:
                dr::draw_lab_button(ui, w.rect, "World anim", 13.0f, hovered, world_anim_,
                                    dr::kRowLabel);
                break;
            case kClose:
                dr::draw_lab_button(ui, w.rect, "Close", 13.0f, hovered, false,
                                    dr::kRowLabel);
                break;
            default:
                break;
        }
    }
}

void LiquidLabScreen::draw_dropdown(UiRenderer& ui) {
    // The open OptionButton's list: a dark slab under the button, one row per item, the
    // pointer's row lit and the current one marked -- the game's PopupMenu over its
    // anchor.
    if (open_pick_ == kPickNone) return;
    const farlands::ui::Rect& anchor = pick_anchor(open_pick_);
    const int32_t count = pick_item_count(open_pick_);
    if (count <= 0) return;
    std::vector<farlands::ui::Rect> rects;
    pick_item_rects(rects);
    const float list_h = static_cast<float>(count) * panel::kDropItemH + 4.0f;
    dropdown_rect_ = farlands::ui::Rect{anchor.x, anchor.y + anchor.h + 2.0f, anchor.w,
                                       list_h};
    drop_item_rects_ = rects;
    // The slab: the popup's dark fill behind the rows.
    ui.add_rect(dropdown_rect_.x - 1.0f, dropdown_rect_.y - 1.0f, dropdown_rect_.w + 2.0f,
                dropdown_rect_.h + 2.0f, dr::kDropPanel);
    for (int32_t i = 0; i < count && i < static_cast<int32_t>(rects.size()); ++i) {
        const farlands::ui::Rect& item = rects[i];
        const bool lit = item.contains(hover_px_, hover_py_);
        const bool current =
            (open_pick_ == 0 && i == static_cast<int32_t>(settings_.kernel)) ||
            (open_pick_ == 1 && i == load_index_) ||
            (open_pick_ == 2 && i == target_index_);
        // The current item keeps the plain plate; the hovered row brightens.
        draw_button_plate(ui, item, lit && !current, false,
                          UiColour{255, 255, 255, 200});
        const char* label = pick_item_label(open_pick_, i);
        draw_line(ui, item.x + 8.0f, dr::text_y(ui, item.y, item.h, 12.0f),
                  label != nullptr ? label : "", dr::kRowLabel, dr::px_scale(12.0f));
    }
}

void LiquidLabScreen::draw_picker_popup(UiRenderer& ui) {
    // The ramp colour picker: a dim over the panel, then the shared VHS-circle control
    // centred in the window with OK/Cancel under it -- the makers' picker, popped over
    // the lab.
    if (!picker_open()) return;
    ui.add_rect(lay_.panel.x, lay_.panel.y, lay_.panel.w, lay_.panel.h,
                UiColour{0, 0, 0, 120});
    picker_.draw(ui, picker_rect_.x, picker_rect_.y, true);
    dr::draw_lab_button(ui, picker_ok_rect_, "OK", 13.0f,
                        picker_ok_rect_.contains(hover_px_, hover_py_), false,
                        dr::kRowLabel);
    dr::draw_lab_button(ui, picker_cancel_rect_, "Cancel", 13.0f,
                        picker_cancel_rect_.contains(hover_px_, hover_py_), false,
                        dr::kRowLabel);
}

}  // namespace detail
}  // namespace vk1
