// Callbacks owned by settings_menu_widgets.cpp and settings_menu_rows.cpp.
    // A slider's value changed: the label on the track is rewritten, then the row's
    // own setter is handed the value. Bound with (box, step, suffix, setter).
    void on_slider_value(double value, godot::Control* box, double step,
                         const godot::String& suffix, const godot::Callable& setter);
    // A spin row's setter: the same slider, but the value goes to the crosshair or
    // the block outline field it was built for.
    void on_spin_value(double value, const godot::String& field, bool outline);
    // A colour swatch changed: same split as the spin rows.
    void on_color_value(godot::Color color, const godot::String& field, bool outline);
    // A category heading's two code icons.
    void on_export_section(const godot::Dictionary& codec);
    void on_import_section(const godot::Dictionary& codec);
    // A category heading's reset: every row reset under it, in one press.
    void on_reset_section_rows(godot::Array resets);
    // A span row follows its hint's visibility: an empty hint takes no height.
    void on_span_visibility_changed(godot::Control* holder, godot::Control* control);
    // A hint clears itself a few seconds after it was set.
    void on_hint_expired(godot::Label* hint);
