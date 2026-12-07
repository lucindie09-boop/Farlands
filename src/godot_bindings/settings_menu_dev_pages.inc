// Callbacks owned by the settings_menu_pages*.cpp files:
// every GDScript lambda in those two files becomes one of these, bound with the
// values the lambda closed over.

    // The page keys the pause column and the tools page open.
    void show_page_pause();
    void show_page_settings();
    void show_page_shaders();
    void show_page_controls();
    void show_page_tools();
    void show_page_skin_maker();
    void show_page_block_maker();
    void on_spawn_goblin();
    void on_spawn_zombie();

    // A row of a section: [label, control, undo] and the span form, [label,
    // control, undo, "span"], which a grid gives a whole row to.
    static godot::Array menu_row(const godot::String& label, const godot::Variant& control,
                                 const godot::Variant& undo);
    static godot::Array span_row(const godot::Variant& control);
    // A footer action: what the scrolling page's bottom bar draws as a button.
    static godot::Array action_row(const godot::String& label, const godot::Callable& action);

    // --- The shaders page -----------------------------------------------------
    // The switch as the option of a row: apply writes it through to the overlay,
    // note tells the blur chain a press was the player's, and reset puts it back
    // to the state the registry starts it in.
    void apply_shader_enabled(const godot::String& id, bool on, godot::Button* button);
    void on_shader_toggle(const godot::String& id, godot::Button* button);
    void sync_shader_switch(const godot::String& id, godot::Button* button);
    void reset_shader_enabled(const godot::String& id, bool start, godot::Button* button);
    void on_shader_page_pressed(const godot::String& id);
    void refresh_shader_syncs(godot::Array syncs);

    // One uniform of one shader: a bool is a button, anything else a slider.
    void apply_shader_bool(const godot::String& id, const godot::String& key, bool value,
                           godot::Button* button);
    void on_shader_bool(const godot::String& id, const godot::String& key, godot::Button* button);
    void sync_shader_bool(const godot::String& id, const godot::String& key, godot::Button* button);
    void reset_shader_bool(const godot::String& id, const godot::String& key, bool fallback,
                           godot::Button* button);
    void on_shader_float(const godot::String& id, const godot::String& key, double value);
    void apply_shader_float(const godot::String& id, const godot::String& key, double value,
                            godot::Control* control);
    void sync_shader_float(const godot::String& id, const godot::String& key,
                           godot::Control* control);
    void reset_shader_float(const godot::String& id, const godot::String& key, double fallback,
                            godot::Control* control);

    // --- The general sections -------------------------------------------------
    void on_gui_scale_pressed(godot::Button* button);
    void reset_gui_scale(godot::Button* button);
    void on_render_distance_changed(double value);
    void reset_render_distance(godot::Control* box);
    void on_fps_cap_changed(double value);
    void reset_fps_cap(godot::Control* box);
    void on_fps_counter_interval_changed(double value);
    void reset_fps_counter_interval(godot::Control* box);
    void refresh_general_rows(godot::Button* scale_button, godot::Control* render_distance,
                              godot::Control* fps_cap);
