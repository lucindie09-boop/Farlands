// Callbacks and state owned by settings_menu_maker.cpp.
void on_skin_color(const godot::Color& color);
void on_skin_dark_mode();
void on_skin_uv_overlay();
void on_skin_undo();
void on_skin_undo_state(bool has_undo);
void on_skin_tool();
void on_skin_save();
void on_skin_noise(double value);
void on_block_color(const godot::Color& color);
void on_block_dark_mode();
void on_block_uv_overlay();
void on_block_undo();
void on_block_undo_state(bool has_undo);
void on_block_tool();
void on_block_save();
void on_block_noise(double value);
// The gallery cards: one pair of handlers per card, bound with the name.
void on_gallery_load_skin(const godot::String& skin_name);
void on_gallery_delete_skin(const godot::String& skin_name);
void on_gallery_load_block(const godot::String& block_name);
void on_gallery_delete_block(const godot::String& block_name);
