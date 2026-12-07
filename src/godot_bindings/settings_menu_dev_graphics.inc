// Callbacks and state owned by settings_menu_graphics.cpp, settings_menu_render.cpp
// and settings_menu_controls.cpp.

// --- graphics: toggles and the dependency dimming every page shares ---------
void on_crosshair_toggle(const godot::String& field);
void on_outline_toggle(const godot::String& field);
void repaint_wired_needs();
void refresh_sky_rows();

// Sky rows: the colour, slider and switch callbacks. Each row's value arrives
// from its own signal, so the handler only has to know which field it belongs
// to -- the pointer it writes back to is a member.
void on_sky_color(const godot::Color& color, const godot::String& field);
void reset_sky_color(const godot::String& field);
void on_sky_slider(double value, const godot::String& field);
void reset_sky_slider(const godot::String& field);
void on_godrays_pressed();
void reset_godrays();

// --- render: the lighting, render and CONTROLS rows -------------------------
void on_lighting_color(const godot::Color& color, const godot::String& field);
void reset_lighting_color(const godot::String& field);
void on_lighting_slider(double value, const godot::String& field);
void reset_lighting_slider(const godot::String& field);
void on_far_spacing_changed(double value);
void on_smooth_lighting_pressed();
void reset_smooth_lighting();
void on_far_mode_pressed();
void reset_far_mode();
void refresh_lighting_rows();

void on_render_slider(double value, const godot::String& field);
void reset_render_slider(const godot::String& field);
void on_fog_pressed();
void reset_fog();
void on_msaa_pressed();
void reset_msaa();
void on_mipmaps_pressed();
void reset_mipmaps();
void on_textures_pressed();
void reset_textures();
void on_compression_pressed();
void reset_compression();
void refresh_render_rows();

void on_bind_pressed(const godot::String& action);
void on_reset_action(const godot::String& action);

// The rows the switch callback has to relabel: the crosshair and outline pages
// build their toggles through make_toggle(), so each field's button is kept
// here rather than bound into the signal (a bound object would be a second
// owner of a node the page also owns).
godot::Dictionary crosshair_toggle_buttons_;
godot::Dictionary outline_toggle_buttons_;

// Every make_needs() wiring, one entry of {"controls", "read"} per area that
// calls it: the switch of a dependent row repaints the rows that read it, so
// each area's dictionary and reader outlive the call that wired them. One slot
// held only the last area built, so that area's switches repainted another
// area's rows and its own rows stayed at full brightness.
godot::Array wired_needs_;

// The Sky page's rows, kept so `sync_sky_visuals` can pull them back in step
// after a share code changes the world out of band.
godot::ColorPickerButton* sky_day_zenith_ = nullptr;
godot::ColorPickerButton* sky_night_zenith_ = nullptr;
godot::ColorPickerButton* sky_day_horizon_ = nullptr;
godot::ColorPickerButton* sky_night_horizon_ = nullptr;
godot::ColorPickerButton* sky_day_cloud_ = nullptr;
godot::ColorPickerButton* sky_night_cloud_ = nullptr;
godot::Control* sky_cloud_layers_ = nullptr;
godot::Control* sky_cloud_spacing_ = nullptr;
godot::Control* sky_godrays_quality_ = nullptr;
godot::Button* sky_godrays_ = nullptr;

// The Lighting page's rows.
godot::ColorPickerButton* lit_day_ground_ = nullptr;
godot::ColorPickerButton* lit_night_ground_ = nullptr;
godot::ColorPickerButton* lit_ao_color_ = nullptr;
godot::ColorPickerButton* lit_darkness_ = nullptr;
godot::Control* lit_ao_strength_ = nullptr;
godot::Control* lit_contrast_ = nullptr;
godot::Control* lit_saturation_ = nullptr;
godot::Control* lit_lod_dist_ = nullptr;
godot::Control* lit_lod_detail_ = nullptr;
godot::Control* lit_far_lod_dist_ = nullptr;
godot::Control* lit_far_lod_detail_ = nullptr;
godot::Control* lit_far_spacing_ = nullptr;
godot::Control* lit_far_reach_ = nullptr;
godot::Button* lit_smooth_ = nullptr;
godot::Button* lit_far_mode_ = nullptr;

// The Render page's rows.
godot::Button* render_fog_ = nullptr;
godot::Button* render_msaa_ = nullptr;
godot::Button* render_mipmaps_ = nullptr;
godot::Button* render_textures_ = nullptr;
godot::Button* render_compression_ = nullptr;
godot::Control* render_mipmap_bias_ = nullptr;
