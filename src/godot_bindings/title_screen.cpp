// The title screen's lifecycle and state: what it shows, what the footer says,
// and what each row reports. The layout, the rows and the drawing are in
// title_screen_layout.cpp, title_screen_rows.cpp and title_screen_draw.cpp.

#include "godot_bindings/title_screen.hpp"

#include "godot_bindings/title_screen_internal.hpp"
#include "godot_bindings/ui_sheen.hpp"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/style_box_empty.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/v_box_container.hpp>
#include <godot_cpp/core/binder_common.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

using namespace godot;

// --- the shared resources every title-screen file draws with -----------------
namespace title_ui {

namespace {

Ref<Resource> load_once(const char* path) {
    return ResourceLoader::get_singleton()->load(path);
}

}  // namespace

Ref<Font> munro_font() {
    static Ref<Font> font = load_once("res://assets/fonts/munro.ttf");
    return font;
}

Ref<Texture2D> button_texture() {
    static Ref<Texture2D> texture =
        load_once("res://assets/textures/gui/test_menu_button.png");
    return texture;
}

Ref<Texture2D> skin_texture() {
    static Ref<Texture2D> texture = load_once("res://assets/textures/skin.png");
    return texture;
}

Ref<Texture2D> log_card_texture() {
    static Ref<Texture2D> texture = load_once("res://assets/textures/gui/Patchcard.png");
    return texture;
}

Ref<Texture2D> profile_card_texture() {
    static Ref<Texture2D> texture = load_once("res://assets/textures/gui/Playercard.png");
    return texture;
}

Ref<Texture2D> friends_card_texture() {
    static Ref<Texture2D> texture = load_once("res://assets/textures/gui/Friendscard.png");
    return texture;
}

Ref<Shader> sheen_shader() {
    static Ref<Shader> shader = load_once("res://assets/shaders/ui_sheen.gdshader");
    return shader;
}

}  // namespace title_ui

namespace {

// The five rows, in order: the primary action, the two modes, then the
// housekeeping. Not reordered at runtime — only the first row's LABEL changes
// with the save state — so a returning player's muscle memory holds.
constexpr const char* kRowPrimary = "PLAY";
constexpr const char* kRowResume = "CONTINUE";

// The wordmark, and the borders' eight directions: a cross stops the edge but
// leaves the inside corner of every step bare, and the diagonals are 1/sqrt(2)
// of the straights so no corner is thicker than an edge.
constexpr const char* kWordmarkText = "FARLANDS";
constexpr double kDiagonal = 0.70710678;

// The profile card's three rows and the words they answer with.
struct ProfileRowText {
    const char* label;
    const char* note;
};
constexpr ProfileRowText kProfileRows[] = {
    {"Change Skin", "CHANGE SKIN IS NOT WIRED HERE YET"},
    {"Cape", "CAPES ARE NOT IN THIS BUILD YET"},
    {"Account Settings", "ACCOUNT SETTINGS ARE NOT WIRED HERE YET"},
};
constexpr int32_t kProfileRowCount = 3;



// The wordmark's border, one copy per direction.
void wordmark_directions(Vector2* out) {
    out[0] = Vector2(-1.0, 0.0);
    out[1] = Vector2(1.0, 0.0);
    out[2] = Vector2(0.0, -1.0);
    out[3] = Vector2(0.0, 1.0);
    out[4] = Vector2(-kDiagonal, -kDiagonal);
    out[5] = Vector2(kDiagonal, -kDiagonal);
    out[6] = Vector2(-kDiagonal, kDiagonal);
    out[7] = Vector2(kDiagonal, kDiagonal);
}

int32_t wordmark_direction_count() {
    return 8;
}

}  // namespace

TitleScreen::TitleScreen() {
    font_ = title_ui::munro_font();
    accent_ = title_ui::accent_color();
    rng_.instantiate();
    rng_->set_seed(0x5EED);
}

void TitleScreen::_bind_methods() {
    ADD_SIGNAL(MethodInfo("start_pressed"));
    ADD_SIGNAL(MethodInfo("settings_pressed"));
    ADD_SIGNAL(MethodInfo("quit_pressed"));
    ADD_SIGNAL(MethodInfo("world_chosen"));

    ClassDB::bind_method(D_METHOD("open", "world_exists", "live_seed", "version_text", "accent",
                                  "motion", "worlds"),
                         &TitleScreen::open,
                         DEFVAL(true), DEFVAL(Array()));
    ClassDB::bind_method(D_METHOD("refocus"), &TitleScreen::refocus);
    ClassDB::bind_method(D_METHOD("has_world"), &TitleScreen::has_world);
    ClassDB::bind_method(D_METHOD("step", "delta"), &TitleScreen::step);
    ClassDB::bind_method(D_METHOD("_layout"), &TitleScreen::layout);
    ClassDB::bind_method(D_METHOD("get_column"), &TitleScreen::get_column);
    ClassDB::bind_method(D_METHOD("get_plate_tail"), &TitleScreen::get_plate_tail);
    ClassDB::bind_method(D_METHOD("get_button_fill"), &TitleScreen::get_button_fill);
    ClassDB::bind_method(D_METHOD("get_pressed_darken"), &TitleScreen::get_pressed_darken);
    ClassDB::bind_method(D_METHOD("_scrim_shade", "x"), &TitleScreen::scrim_shade);
    ClassDB::bind_method(D_METHOD("_cell_size"), &TitleScreen::cell_size);
    ClassDB::bind_method(D_METHOD("_cell_alpha", "col", "row"), &TitleScreen::cell_alpha);
    ClassDB::bind_method(D_METHOD("_on_start"), &TitleScreen::on_start);
    ClassDB::bind_method(D_METHOD("_on_singleplayer"), &TitleScreen::on_singleplayer);
    ClassDB::bind_method(D_METHOD("_on_back"), &TitleScreen::on_back);
    ClassDB::bind_method(D_METHOD("_on_settings"), &TitleScreen::on_settings);
    ClassDB::bind_method(D_METHOD("_on_quit"), &TitleScreen::on_quit);

    ClassDB::bind_method(D_METHOD("get_buttons"), &TitleScreen::get_buttons);
    ClassDB::bind_method(D_METHOD("get_footer"), &TitleScreen::get_footer);
    ClassDB::bind_method(D_METHOD("get_quit_index"), &TitleScreen::get_quit_index);
    ClassDB::bind_method(D_METHOD("get_margin"), &TitleScreen::get_margin);
    ClassDB::bind_method(D_METHOD("set_margin", "value"), &TitleScreen::set_margin);
    ClassDB::bind_method(D_METHOD("get_lifted"), &TitleScreen::get_lifted);
    ClassDB::bind_method(D_METHOD("get_healing"), &TitleScreen::get_healing);
    ClassDB::bind_method(D_METHOD("get_jitter"), &TitleScreen::get_jitter);
    ClassDB::bind_method(D_METHOD("get_motion"), &TitleScreen::get_motion);
    ClassDB::bind_method(D_METHOD("set_motion", "value"), &TitleScreen::set_motion);
    // The probe reads these by the script's own names.
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_buttons"), "", "get_buttons");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_footer"), "", "get_footer");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "_quit_index"), "", "get_quit_index");
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_margin"), "set_margin", "get_margin");
    ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "_lifted"), "", "get_lifted");
    ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "_healing"), "", "get_healing");
    ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "_jitter"), "", "get_jitter");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_motion"), "set_motion", "get_motion");
}

void TitleScreen::_ready() {
    set_mouse_filter(Control::MOUSE_FILTER_STOP);
    set_texture_filter(CanvasItem::TEXTURE_FILTER_NEAREST);
    // A fixed seed: which squares lift off is random to the eye but the same run
    // to run, so the probe can step the wind and get the same answer every time.
    rng_->set_seed(0x5EED);

    // The border goes in BEFORE the word it borders, because children draw in
    // order: these are behind the white text by position in the tree, not by a
    // depth setting. They carry no size of their own — layout() gives each one
    // the offset and the size the word was fitted to.
    Vector2 directions[8];
    wordmark_directions(directions);
    for (int32_t i = 0; i < wordmark_direction_count(); ++i) {
        Label* copy = memnew(Label);
        copy->set_text(kWordmarkText);
        copy->add_theme_font_override("font", font_);
        copy->add_theme_color_override("font_color", title_ui::wordmark_border_color());
        copy->add_theme_constant_override("outline_size", 0);
        wordmark_border_.append(copy);
        add_child(copy);
    }

    wordmark_ = memnew(Label);
    wordmark_->set_text(kWordmarkText);
    wordmark_->add_theme_font_override("font", font_);
    wordmark_->add_theme_color_override("font_color", title_ui::wordmark_color());
    // One face, no shadow: an outline of one texel would feather the letters
    // themselves, and a pixel font drawn soft is a pixel font drawn wrong.
    wordmark_->add_theme_constant_override("outline_size", 0);
    add_child(wordmark_);

    rows_ = memnew(VBoxContainer);
    rows_->add_theme_constant_override("separation", 12);
    add_child(rows_);

    build_page();
    build_profile_rows();
    build_friends();

    // The three cards' frames, grown once and re-placed by layout(): children of
    // the screen, so they lie over the fills, bevels and text that _draw puts
    // inside them.
    for (int32_t i = 0; i < 3; ++i) {
        UISheen* card = memnew(UISheen);
        add_child(card);
        card_sheen_.append(card);
    }

    footer_ = memnew(Label);
    footer_->add_theme_font_override("font", font_);
    footer_->add_theme_color_override("font_color", title_ui::footer_color());
    add_child(footer_);

    // The screen's size comes from the viewport and is kept on resize: there is
    // no parent Control under a CanvasLayer to derive it from.
    get_viewport()->connect("size_changed", callable_mp(this, &TitleScreen::fit));
    fit();
}

void TitleScreen::fit() {
    set_size(get_viewport()->get_visible_rect().size);
    layout();
}

void TitleScreen::_process(double delta) {
    // The wind is the only motion: the plate's noise is still, so a still plate
    // is a static plate rather than a differently-broken one.
    if (motion_ && is_visible()) {
        advance(delta);
        queue_redraw();
    }
    if (note_timer_ > 0.0) {
        note_timer_ -= delta;
        if (note_timer_ <= 0.0) {
            note_ = String();
            refresh_footer();
        }
    }
    if (!quit_armed_) {
        return;
    }
    quit_timer_ -= delta;
    if (quit_timer_ <= 0.0) {
        disarm_quit();
    }
}

void TitleScreen::_unhandled_key_input(const Ref<InputEvent>& event) {
    if (page_ != kPageWorlds) {
        return;
    }
    if (event.is_valid() && event->is_action_pressed("ui_cancel")) {
        on_back();
        accept_event();
    }
}

void TitleScreen::open(bool world_exists, const Variant& live_seed, const String& version_text,
                       const Variant& accent, bool motion, const Array& worlds) {
    if (accent.get_type() == Variant::COLOR) {
        const Color requested = accent;
        accent_ = title_ui::accent_color().lerp(requested, 0.35);
    } else {
        accent_ = title_ui::accent_color();
    }
    // `motion` is the still-plate form: the plate keeps its noise and stops
    // losing squares.
    motion_ = motion;
    lifted_.clear();
    healing_.clear();
    emit_ = 0.0;
    world_exists_ = world_exists;
    worlds_ = worlds;
    page_ = kPageTitle;
    const String seed_text = live_seed.get_type() == Variant::NIL
                                 ? String("new world")
                                 : String("seed ") + String::num_int64(
                                                         static_cast<int64_t>(live_seed));
    footer_default_ = String("v") + version_text + "  ·  " + seed_text;
    note_ = String();
    note_timer_ = 0.0;
    load_log();
    disarm_quit();
    build_page();
    refresh_footer();
    // Re-taken every open: a window resized while the title was behind another
    // screen fires its signal at a Control that is not listening, and the layout
    // would still be the old viewport's.
    fit();
    set_visible(true);
    refocus();
}

void TitleScreen::refocus() {
    if (buttons_.is_empty()) {
        return;
    }
    title_ui::variant_cast<Button>(buttons_[0])->grab_focus();
}

void TitleScreen::set_page(int32_t page) {
    page_ = page;
    build_page();
    layout();
    refresh_footer();
    refocus();
}

void TitleScreen::refresh_footer() {
    if (footer_ == nullptr) {
        return;
    }
    if (!note_.is_empty()) {
        footer_->set_text(note_);
        return;
    }
    if (page_ == kPageWorlds && !worlds_.is_empty()) {
        const int32_t index =
            static_cast<int32_t>(std::clamp<int64_t>(focus_index_, 0, worlds_.size() - 1));
        footer_->set_text(world_detail(worlds_[index]));
        return;
    }
    footer_->set_text(footer_default_);
}

String TitleScreen::world_detail(const Dictionary& world) {
    const Variant seed_value = world.get("seed", Variant());
    const String seed_text = seed_value.get_type() == Variant::NIL
                                 ? String("new world")
                                 : String("seed ") + String::num_int64(
                                                         static_cast<int64_t>(seed_value));
    const int64_t when = world.get("when", 0);
    if (when <= 0) {
        return seed_text;
    }
    return seed_text + String("  ·  ") + format_age(when);
}

// Coarse on purpose: a player reads "2 h ago", never "1 h 58 m".
String TitleScreen::format_age(int64_t modified_unix) {
    const int64_t now = static_cast<int64_t>(Time::get_singleton()->get_unix_time_from_system());
    const int64_t ago = std::max<int64_t>(0, now - modified_unix);
    if (ago < 90) {
        return String("just saved");
    }
    if (ago < 3600) {
        return String::num_int64(static_cast<int64_t>(ago / 60.0)) + " m ago";
    }
    if (ago < 86400) {
        return String::num_int64(static_cast<int64_t>(ago / 3600.0)) + " h ago";
    }
    return String::num_int64(static_cast<int64_t>(ago / 86400.0)) + " d ago";
}

// The update log, read once per open. Missing or broken falls back to an empty
// log: a title screen that cannot draw its changelog still has to draw its buttons.
void TitleScreen::load_log() {
    log_version_ = String();
    log_entries_.clear();
    Ref<FileAccess> file = FileAccess::open(kLogPath, FileAccess::READ);
    if (file.is_null()) {
        UtilityFunctions::push_error(String("Failed to load ") + kLogPath);
        return;
    }
    const String text = file->get_as_text();
    file->close();
    Ref<JSON> json;
    json.instantiate();
    if (json->parse(text) != OK) {
        UtilityFunctions::push_error(String("Failed to parse ") + kLogPath + ": " +
                                     json->get_error_message());
        return;
    }
    const Variant data = json->get_data();
    if (data.get_type() != Variant::DICTIONARY) {
        return;
    }
    const Dictionary dictionary = data;
    log_version_ = dictionary.get("version", "");
    const Array entries = dictionary.get("entries", Array());
    for (int32_t i = 0; i < entries.size(); ++i) {
        log_entries_.append(String(entries[i]));
    }
}

// A message in the footer, for three seconds. Every row on this screen that
// cannot act yet answers here, so there is one place to look for why nothing
// happened.
void TitleScreen::flash(const String& text) {
    note_ = text;
    note_timer_ = title_ui::kNoteSeconds;
    refresh_footer();
}

void TitleScreen::on_profile_row(int32_t index) {
    if (index < 0 || index >= kProfileRowCount) {
        return;
    }
    note_ = kProfileRows[index].note;
    note_timer_ = title_ui::kNoteSeconds;
    refresh_footer();
}

void TitleScreen::on_friends_add() {
    flash("FRIENDS NEED MULTIPLAYER, WHICH IS NOT IN THIS BUILD");
}

void TitleScreen::on_friends_search_changed(const String& text) {
    (void)text;
    queue_redraw();
}

void TitleScreen::redraw() {
    queue_redraw();
}

void TitleScreen::on_start() {
    disarm_quit();
    emit_signal("start_pressed");
}

// The world list is a page of this screen, not a second screen: same scrim,
// same rows, same focus.
void TitleScreen::on_singleplayer() {
    disarm_quit();
    set_page(kPageWorlds);
}

// Multiplayer is not in this build. The row answers in the footer rather than
// doing nothing at all, which reads as a bug.
void TitleScreen::on_multiplayer() {
    disarm_quit();
    note_ = "MULTIPLAYER IS NOT IN THIS BUILD YET";
    note_timer_ = title_ui::kNoteSeconds;
    refresh_footer();
}

void TitleScreen::on_back() {
    disarm_quit();
    set_page(kPageTitle);
}

void TitleScreen::on_world(int32_t index) {
    disarm_quit();
    if (index < 0 || index >= worlds_.size()) {
        return;
    }
    emit_signal("world_chosen");
}

void TitleScreen::on_settings() {
    disarm_quit();
    emit_signal("settings_pressed");
}

// Quit is two presses, not one: a mis-click on the bottom row of the only screen
// standing between the player and the game should not end the session. No modal —
// the row itself changes, and it changes back if the second press never comes.
void TitleScreen::on_quit() {
    if (quit_index_ < 0) {
        return;
    }
    if (quit_armed_) {
        emit_signal("quit_pressed");
        return;
    }
    quit_armed_ = true;
    quit_timer_ = title_ui::kQuitArmSeconds;
    set_row_text(quit_index_, "QUIT?  PRESS AGAIN");
}

void TitleScreen::disarm_quit() {
    quit_armed_ = false;
    quit_timer_ = 0.0;
    if (quit_index_ >= 0) {
        set_row_text(quit_index_, "QUIT");
    }
}
