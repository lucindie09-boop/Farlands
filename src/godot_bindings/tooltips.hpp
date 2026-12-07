#ifndef FARLANDS_GODOT_BINDINGS_TOOLTIPS_HPP
#define FARLANDS_GODOT_BINDINGS_TOOLTIPS_HPP

#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/panel_container.hpp>
#include <godot_cpp/classes/rich_text_label.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/variant/string.hpp>

// The interface's tooltips, native. Replaces the tooltip script.
//
// The engine's own tooltip cannot be used here: a tooltip is a popup window, the HUD
// is a CanvasLayer, and the popup is drawn UNDER the layer, so an engine tooltip on
// any control in the game is invisible. This node owns a layer above every other and
// draws the house box itself.
//
// It reads the hovered control's own `tooltip_text` (walking up the parents when the
// control under the pointer has none), so a screen only has to set text. There is no
// delay: the box is there on the frame the name appears and follows the pointer.
class Tooltips : public godot::Node {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(Tooltips, godot::Node)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    // The box is 90% solid, so what is under it still reads faintly through it.
    static constexpr double kAlpha = 0.9;
    // 14 px to the right, and its BOTTOM edge level with the pointer.
    static constexpr double kOffsetX = 14.0;
    static constexpr double kOffsetY = 0.0;
    // `get_content_width()` measures the glyphs; the text carries a 1 px shadow
    // either side of them.
    static constexpr double kTextSlack = 2.0;
    // Above the Liquid Texture Lab's own 100.
    static constexpr int32_t kLayer = 200;

    Tooltips();
    ~Tooltips() override = default;

    static void _bind_methods();

    void _ready() override;
    void _process(double delta) override;

    // The frame body, bound for probes: a native `_process` is not callable by name.
    void step(double delta) { _process(delta); }

    // One line is centred over the item; more than one hugs the box's left edge, the
    // way Minecraft draws a tooltip's whole block from one left margin.
    static godot::String laid_out(const godot::String& text);
    // The text of the control under the pointer, or of the nearest ancestor that has
    // any (a slot's icon inside a screen, say).
    godot::String hovered_text() const;
    void style();
    void follow();

    godot::String get_text() const { return text_; }
    godot::PanelContainer* get_panel() const { return panel_; }
    godot::RichTextLabel* get_label() const { return label_; }

private:
    double ui_scale_now() const;

    godot::Ref<godot::Script> ui_art_script_;
    godot::Ref<godot::Font> font_;
    godot::PanelContainer* panel_ = nullptr;
    godot::RichTextLabel* label_ = nullptr;
    godot::String text_;
    double built_scale_ = 0.0;
};

#endif // FARLANDS_GODOT_BINDINGS_TOOLTIPS_HPP
