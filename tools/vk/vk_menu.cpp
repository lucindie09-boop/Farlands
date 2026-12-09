#include "tools/vk/vk_menu.hpp"

#include "tools/vk/vk_hud_internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <string>

namespace vk1 {
namespace detail {

namespace {

using farlands::ui::Row;
using farlands::ui::RowKind;
using farlands::ui::Section;

// The rows V1 can honour, under the game's own page names. Each one drives one knob of
// the driver, and the comment says which:
//   render_distance  -> options.columns (the stream's render distance, in chunks)
//   frustum_culling  -> options.cull (`--nocull` is its off switch today)
//   noisy_blocks     -> options.noise (the Shaders menu's grain, 0..100)
//   far_field        -> options.far (`--far`: the LOD ring beyond the loaded world)
//
// Each initialiser runs out to the field it needs: `Row`'s remaining members carry their
// own defaults, which is how a toggle states only that it starts on. Written in field
// order (key, label, kind, min, max, step, options, default_choice, default_number,
// default_flag) because the schema's order is the aggregate's order.
constexpr Row kGeneralRows[] = {
    // 2..64 chunks with a one-chunk step is the game's own General > Render Distance.
    {"render_distance", "Render Distance", RowKind::kSlider, 2.0, 64.0, 1.0, 0, 0, 6.0},
    // On by default: a run that culls is the shipped behaviour and `--nocull` is the A/B.
    {"frustum_culling", "Frustum Culling", RowKind::kToggle, 0.0, 1.0, 0.0, 0, 0, 0.0, true},
};

constexpr Row kShaderRows[] = {
    // The block makers' own 0..100 scale; 25 is V1's default because the port is worth
    // looking at with the grain on.
    {"noisy_blocks", "Noisy Blocks", RowKind::kSlider, 0.0, 100.0, 1.0, 0, 0, 25.0},
    {"far_field", "Far Field", RowKind::kToggle},
};

constexpr Section kSections[] = {
    {"General", "general", kGeneralRows, sizeof(kGeneralRows) / sizeof(kGeneralRows[0])},
    {"Shaders", "shaders", kShaderRows, sizeof(kShaderRows) / sizeof(kShaderRows[0])},
};

constexpr int32_t kSectionCount = static_cast<int32_t>(sizeof(kSections) / sizeof(kSections[0]));

// The panel is the inventory's: the same 218 x 207 atlas, three quarters of the window's
// height, centred. Two screens that belong to the same game should not be two sizes.
constexpr float kPanelUnitsW = hud_detail::kPanelUnitsW;
constexpr float kPanelUnitsH = hud_detail::kPanelUnitsH;

// The list's own numbers, in atlas units: a heading, then per section a title and a line
// a row.
constexpr float kHeadingY = 8.0f;
constexpr float kFirstSectionY = 34.0f;
constexpr float kSectionTitleAdvance = 20.0f;
constexpr float kRowAdvance = 17.0f;
constexpr float kSectionGap = 12.0f;
constexpr float kRowInset = 6.0f;
constexpr float kTextInset = 12.0f;

// The footer's grey: readable on the panel without shouting.
constexpr UiColour kHintColour{190, 190, 190, 255};
// The slab the panel is drawn on: near-black with a little transparency, so the world
// behind it is still felt but a white line reads at every size.
const UiColour kPanelColour{28, 28, 32, 232};

// "12", "0.25", "#A0B0C0" -- the control's value as the page would print it.
std::string number_text(const Row& row, double value) {
    char buffer[32] = {};
    if (row.step >= 1.0 || row.step == 0.0) {
        std::snprintf(buffer, sizeof(buffer), "%.0f", value);
    } else {
        std::snprintf(buffer, sizeof(buffer), "%.2f", value);
    }
    return std::string(buffer);
}

// The row's value as the one number the parent's knobs take: a toggle reads 0 or 1, a
// slider its number, a choice its index. One body for both readers -- the public `value`
// and the change list a menu hands its parent -- because a row that read one way to the
// screen and another to the knob would apply something nobody saw.
double number_of(const Row& row, const farlands::ui::Value& value) {
    switch (row.kind) {
        case RowKind::kToggle: return value.flag ? 1.0 : 0.0;
        case RowKind::kSlider: return value.number;
        case RowKind::kChoice: return static_cast<double>(value.choice);
        case RowKind::kColour:
            // The red channel stands for the colour here; a caller that wants all four
            // reads the schema row itself.
            return static_cast<double>(value.colour.r);
        case RowKind::kAction: break;
    }
    return std::numeric_limits<double>::quiet_NaN();
}

} // namespace

Menu::Menu() {
    // Every row starts at the schema's own default, so the list opens on the values the
    // game ships rather than on zeros.
    for (int32_t s = 0; s < kSectionCount; ++s) {
        for (size_t i = 0; i < kSections[s].row_count; ++i) {
            values_.push_back(farlands::ui::default_value(kSections[s].rows[i]));
        }
    }
}

void Menu::set_number(const char* key, double value) {
    for (int32_t i = 0; i < row_count(); ++i) {
        const Row* row = row_at(i);
        if (row == nullptr || row->key != key) {
            continue;
        }
        // The row's own arithmetic, so a value the caller passes is snapped and bounded
        // exactly as the page would have clamped it.
        farlands::ui::Value set;
        set.number = value;
        set.flag = value != 0.0;
        values_[static_cast<size_t>(i)] = farlands::ui::clamp_to_row(*row, set);
        pending_.push_back(Change{std::string(row->key), number_of(*row, values_[static_cast<size_t>(i)])});
        return;
    }
}

void Menu::open() {
    open_ = true;
    if (selected_ < 0 || selected_ >= row_count()) {
        selected_ = 0;
    }
}

void Menu::close() { open_ = false; }

int32_t Menu::row_count() const { return static_cast<int32_t>(values_.size()); }

const Row* Menu::row_at(int32_t index) const {
    if (index < 0) {
        return nullptr;
    }
    int32_t remaining = index;
    for (int32_t s = 0; s < kSectionCount; ++s) {
        const Section& section = kSections[s];
        const auto count = static_cast<int32_t>(section.row_count);
        if (remaining < count) {
            return &section.rows[remaining];
        }
        remaining -= count;
    }
    return nullptr;
}

void Menu::move_selection(int32_t direction) {
    if (direction == 0 || values_.empty()) {
        return;
    }
    const int32_t last = row_count() - 1;
    selected_ = std::clamp(selected_ + (direction > 0 ? 1 : -1), 0, last);
}

void Menu::adjust(int32_t direction) {
    const Row* row = row_at(selected_);
    if (row == nullptr || direction == 0) {
        return;
    }
    farlands::ui::Value& current = values_[static_cast<size_t>(selected_)];
    switch (row->kind) {
        case RowKind::kToggle:
            current = farlands::ui::clamp_to_row(*row,
                                                 farlands::ui::Value::of_flag(direction > 0));
            break;
        case RowKind::kSlider: {
            // A row with no step still moves by one, which is what a slider looks like
            // when its quantum is unset.
            const double step = row->step > 0.0 ? row->step : 1.0;
            const double next = current.number + step * static_cast<double>(direction);
            current = farlands::ui::clamp_to_row(*row, farlands::ui::Value::of_number(next));
            break;
        }
        case RowKind::kChoice:
            current = farlands::ui::clamp_to_row(
                *row, farlands::ui::Value::of_choice(current.choice + direction));
            break;
        case RowKind::kColour:
        case RowKind::kAction:
            // No colour picker and no button yet; a row of either kind that appears in the
            // list has to bring its own editor.
            return;
    }
    // Recorded even when the clamp left the value where it was (a slider already at its
    // end): re-applying is idempotent, and a knob applied twice costs less than one that
    // goes unapplied because the row happened to be there already.
    pending_.push_back(Change{std::string(row->key), number_of(*row, current)});
}

void Menu::take_changes(std::vector<Change>& out) {
    out.insert(out.end(), pending_.begin(), pending_.end());
    pending_.clear();
}

double Menu::value(int32_t row) const {
    const Row* schema_row = row_at(row);
    if (schema_row == nullptr) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    return number_of(*schema_row, values_[static_cast<size_t>(row)]);
}

double Menu::value_of(const char* key) const {
    if (key == nullptr) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    for (int32_t i = 0; i < row_count(); ++i) {
        const Row* row = row_at(i);
        if (row != nullptr && row->key == key) {
            return value(i);
        }
    }
    return std::numeric_limits<double>::quiet_NaN();
}

const char* Menu::row_key(int32_t row) const {
    const Row* schema_row = row_at(row);
    return schema_row != nullptr ? schema_row->key.data() : "";
}

const char* Menu::selected_label() const {
    const Row* row = row_at(selected_);
    return row != nullptr ? row->label.data() : "";
}

std::string Menu::display(int32_t index) const {
    const Row* row = row_at(index);
    if (row == nullptr) {
        return std::string();
    }
    const farlands::ui::Value& value = values_[static_cast<size_t>(index)];
    switch (row->kind) {
        case RowKind::kToggle: return value.flag ? "On" : "Off";
        case RowKind::kSlider: return number_text(*row, value.number);
        case RowKind::kChoice: {
            std::string text = std::to_string(value.choice + 1);
            text += " / ";
            text += std::to_string(row->options);
            return text;
        }
        case RowKind::kColour: {
            char buffer[16] = {};
            std::snprintf(buffer, sizeof(buffer), "#%02X%02X%02X",
                          static_cast<int>(value.colour.r * 255.0f + 0.5f),
                          static_cast<int>(value.colour.g * 255.0f + 0.5f),
                          static_cast<int>(value.colour.b * 255.0f + 0.5f));
            return std::string(buffer);
        }
        case RowKind::kAction: break;
    }
    return std::string();
}

void Menu::begin(VkExtent2D extent) {
    // The inventory's own placement, so the two screens sit in the same box.
    scale_ = static_cast<float>(extent.height) * 0.75f / kPanelUnitsH;
    if (scale_ <= 0.0f) {
        scale_ = 1.0f;
    }
    panel_x_ = (static_cast<float>(extent.width) - kPanelUnitsW * scale_) * 0.5f;
    panel_y_ = (static_cast<float>(extent.height) - kPanelUnitsH * scale_) * 0.5f;
    if (!values_.empty() && selected_ > row_count() - 1) {
        selected_ = row_count() - 1;
    }
}

void Menu::draw(UiRenderer& ui, VkExtent2D extent, float hud_scale) const {
    if (!open_) {
        return;
    }
    // `begin` lays the panel out; a frame that skipped it falls back to the HUD's scale so
    // the menu is still on screen rather than at zero size.
    const float s = scale_ > 0.0f ? scale_ : hud_scale;
    const float panel_x = scale_ > 0.0f ? panel_x_
                                        : (static_cast<float>(extent.width) -
                                           kPanelUnitsW * s) * 0.5f;
    const float panel_y = scale_ > 0.0f ? panel_y_
                                        : (static_cast<float>(extent.height) -
                                           kPanelUnitsH * s) * 0.5f;

    // A dim behind the panel: the world is still there, but the menu is what is being read.
    ui.add_rect(0.0f, 0.0f, static_cast<float>(extent.width),
                static_cast<float>(extent.height), hud_detail::kDimColour);
    // A dark slab, not the inventory's own atlas: this screen's text is white, and the
    // panel art is a light grey that a white line cannot be read on. The frame is one
    // pixel of the same white the hotbar's selection uses.
    ui.add_rect(panel_x, panel_y, kPanelUnitsW * s, kPanelUnitsH * s, kPanelColour);
    const float edge = s * 0.5f;
    ui.add_rect(panel_x, panel_y, kPanelUnitsW * s, edge, hud_detail::kFrameColour);
    ui.add_rect(panel_x, panel_y + kPanelUnitsH * s - edge, kPanelUnitsW * s, edge,
                hud_detail::kFrameColour);
    ui.add_rect(panel_x, panel_y, edge, kPanelUnitsH * s, hud_detail::kFrameColour);
    ui.add_rect(panel_x + kPanelUnitsW * s - edge, panel_y, edge, kPanelUnitsH * s,
                hud_detail::kFrameColour);

    // Every line is drawn twice, the shadow first, for the same reason the chat does it.
    const float text_scale = s * 0.55f;
    const float value_scale = s * 0.55f;

    auto line = [&ui, text_scale](float x, float y, const std::string& text, UiColour colour) {
        ui.add_text(x + text_scale, y + text_scale, text, hud_detail::kShadowColour, text_scale);
        ui.add_text(x, y, text, colour, text_scale);
    };

    const std::string heading = "Settings";
    line(panel_x + kTextInset * s, panel_y + kHeadingY * s, heading, hud_detail::kNameColour);

    float y = panel_y + kFirstSectionY * s;
    int32_t index = 0;
    for (int32_t section_index = 0; section_index < kSectionCount; ++section_index) {
        const Section& section = kSections[section_index];
        // The page's own title, in the colour the chat calls system: it reads as a heading
        // over the rows without a rule to draw.
        line(panel_x + kTextInset * s, y, std::string(section.title), hud_detail::kChatSystemColour);
        y += kSectionTitleAdvance * s;

        for (size_t i = 0; i < section.row_count; ++i, ++index) {
            const Row& row = section.rows[i];
            const float row_top = y - (kRowAdvance - 14.0f) * 0.5f * s;

            if (index == selected_) {
                // A tint and a frame: the left/right controls have to show which row they
                // would move before the player presses them.
                const float inset = kRowInset * s;
                const float frame = std::max(1.0f, s);
                ui.add_rect(panel_x + inset, row_top, kPanelUnitsW * s - 2.0f * inset,
                            kRowAdvance * s, hud_detail::kHoverColour);
                ui.add_rect(panel_x + inset, row_top, kPanelUnitsW * s - 2.0f * inset, frame,
                            hud_detail::kFrameColour);
                ui.add_rect(panel_x + inset, row_top + kRowAdvance * s - frame,
                            kPanelUnitsW * s - 2.0f * inset, frame, hud_detail::kFrameColour);
            }

            line(panel_x + kTextInset * s, y, std::string(row.label), hud_detail::kNameColour);

            const std::string text = display(index);
            const float width =
                static_cast<float>(text_width(ui.font(), text.c_str())) * value_scale;
            const float value_x =
                panel_x + kPanelUnitsW * s - kTextInset * s - width;
            ui.add_text(value_x + value_scale, y + value_scale, text, hud_detail::kShadowColour,
                        value_scale);
            ui.add_text(value_x, y, text, hud_detail::kNameColour, value_scale);

            y += kRowAdvance * s;
        }
        y += kSectionGap * s;
    }

    // What the keys do, so the menu explains itself without a second screen.
    const std::string hint = "Up/Down select   Left/Right change   Escape closes";
    line(panel_x + kTextInset * s, panel_y + kPanelUnitsH * s - 18.0f * s, hint, kHintColour);
}

} // namespace detail
} // namespace vk1
