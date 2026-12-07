// Callbacks and state owned by settings_menu_frame.cpp.
    void on_pane_fade_resized(godot::Control* fade, double u);

// Callbacks and state owned by settings_menu_frame_jumps.cpp.
    void on_section_jump_shadow_resized(godot::ColorRect* shadow);
    void on_jump_refresh(godot::Control* column);
    void on_jump_scrolled(double value, godot::Control* column);
    void on_search_changed(const godot::String& text, godot::Panel* box,
                           godot::VBoxContainer* body, godot::Control* jump_col);
    void on_section_shadows_changed(godot::Panel* box);
    void on_section_shadows_scrolled(double value, godot::Panel* box);
