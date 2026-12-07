#ifndef FARLANDS_GODOT_BINDINGS_WAND_HPP
#define FARLANDS_GODOT_BINDINGS_WAND_HPP

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/multi_mesh_instance3d.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/panel_container.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/style_box_texture.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/classes/v_box_container.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector3i.hpp>

// The wand: a held tool whose clicks are answered HERE rather than in the world.
// Native port of scripts/wand.gd.
//
// `PlayerController` emits `wand_menu` / `wand_use` / `wand_confirm` when the held
// item declares the `wand` use action (data/items.json), and stops placing, mining
// and punching while one is held — so exactly one layer answers each click, and the
// wand can never chew a hole in whatever is behind the ghost.
//
//   middle click   open the menu: pick a function, then the build file it uses
//   right click    anchor the ghost where you are looking (again to move it)
//   left click     place it for real
//   Escape         drop the ghost
//
// The ghost is a MultiMesh of translucent cubes plus the volume's outline, and both
// come from ONE call (`ChunkManager.preview_schematic`) that plans the paste without
// writing: a 900k-cell build is one decode and one buffer, not a per-cell call from
// script, and the sample is strided so the shape still reads as a ghost of the whole
// thing. The numbers the HUD shows are the plan's, not the sample's.
//
// Nothing here owns paste POLICY: the options handed to the preview and to the paste
// are the same Dictionary from one place (`options`), because a preview that does not
// match what the click does is worse than no preview.
//
// The two helpers the menu draws with stay GDScript and are called through their
// Script resources (`scripts/ui_art.gd` for the 9-slice button art,
// `scripts/schematic_files.gd` for where build files live), exactly as the script
// preloaded them: they are shared with the settings menu and the chat commands, and a
// second copy of either is what would drift.
class Wand : public godot::Node {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(Wand, godot::Node)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    Wand() = default;

    static void _bind_methods();

    void _ready() override;
    void _process(double delta) override;
    void _unhandled_input(const godot::Ref<godot::InputEvent>& event) override;
    // The frame body, bound for probes: a native `_process` is not callable by name.
    void step(double delta) { _process(delta); }

    // The item's clicks, bound so the player's signals can name them.
    void on_menu_pressed();
    void on_use_pressed();
    void on_confirm_pressed();

    // --- the menu --------------------------------------------------------------
    [[nodiscard]] bool is_menu_open() const { return menu_open_; }
    void open_menu();
    void close_menu();
    [[nodiscard]] godot::String get_function() const { return function_id_; }
    bool set_function(const godot::String& id);
    [[nodiscard]] godot::String get_file() const { return file_name_; }
    // Reads a build file so the wand can preview and place it. False (and the current
    // choice left alone) when the file cannot be read.
    bool choose_file(const godot::String& file_name);

    // --- the ghost -------------------------------------------------------------
    [[nodiscard]] bool has_preview() const { return preview_active_; }
    [[nodiscard]] godot::Dictionary preview_info() const { return preview_info_; }
    [[nodiscard]] godot::Vector3i preview_origin() const { return preview_origin_; }
    // Works the tool at the crosshair: the ghost goes where the crosshair points, on
    // the face it points at, exactly like placing a block.
    godot::Dictionary anchor_preview_from_aim();
    // Plans the paste at `origin` without writing and shows the ghost.
    godot::Dictionary anchor_preview_at(const godot::Vector3i& origin);
    void cancel_preview();
    // Places what the ghost is showing, with the preview's own options.
    godot::Dictionary confirm_paste();
    [[nodiscard]] godot::String preview_summary() const;

    // --- the paste's options ---------------------------------------------------
    // One place, used by the preview AND the paste. The wand's own extras (how many
    // ghost cells) are dropped before a paste, since the writer has no use for them.
    [[nodiscard]] godot::Dictionary options() const;
    [[nodiscard]] godot::Dictionary paste_options() const { return godot::Dictionary(); }
    [[nodiscard]] int32_t preview_cells() const;

private:
    // --- the menu, built once and rebuilt per page -----------------------------
    void build_menu();
    void refresh_menu();
    void build_tabs();
    void build_build_line();
    void build_tool_page();
    void build_schematic_page();
    // Decides the panel's size, the scale its content is drawn at and the width the
    // cards have to work with, all from the window. Once, when the menu is built.
    void fit_menu();
    [[nodiscard]] int32_t tile_columns(double tile, double gap) const;
    godot::Button* make_button(const godot::String& text, double width_units);
    godot::Button* make_button_px(const godot::String& text, const godot::Vector2& size_px);
    godot::Button* make_tile(const godot::String& text, double side_px, const godot::String& hint);
    godot::Button* make_icon_button(const godot::Ref<godot::Texture2D>& tex, double side_units);
    // Any texture as a button background: stretched to whatever box it is given,
    // tinted for the state. Shared by the cards and the icon button so the two cannot
    // disagree about what a button looks like.
    godot::Ref<godot::StyleBoxTexture> square_style(const godot::Ref<godot::Texture2D>& tex,
                                                    const godot::Color& tint) const;
    void on_tab_pressed(const godot::String& id);
    void on_tool_card_pressed(const godot::String& id, bool needs_file);
    void on_schematic_card_pressed(const godot::String& file_name);

    // --- the ghost -------------------------------------------------------------
    void build_ghost();
    void build_hint();
    void draw_ghost(const godot::Dictionary& info, const godot::Vector3i& origin);
    void update_hint();
    // Forget what the test files were doing and say so for three seconds.
    void hint_flash(const godot::String& text);
    void report_to_chat(const godot::String& text);
    // Read through the `UIScale` autoload, so not const: it looks the node up.
    double ui_scale();

    // --- what the wand is set to do --------------------------------------------
    godot::Node* player_ = nullptr;
    godot::Node* chunk_manager_ = nullptr;
    godot::String function_id_ = "paste";
    godot::String file_name_;
    godot::String file_path_;
    godot::PackedByteArray file_bytes_;
    godot::Dictionary file_info_;

    // --- the menu ---------------------------------------------------------------
    godot::Control* menu_ = nullptr;
    godot::VBoxContainer* menu_body_ = nullptr;
    godot::VBoxContainer* menu_column_ = nullptr;
    godot::PanelContainer* panel_ = nullptr;
    godot::String menu_page_ = "tools";
    bool menu_open_ = false;
    // Pixels per interface unit INSIDE the menu, and the width its content has to
    // work with: the menu is the one surface larger than the interface, and only as
    // large as the window can hold.
    double menu_m_ = 0.0;
    double menu_content_px_ = 0.0;

    // --- the ghost -------------------------------------------------------------
    godot::Node3D* ghost_root_ = nullptr;
    godot::MultiMeshInstance3D* ghost_ = nullptr;
    godot::MeshInstance3D* outline_ = nullptr;
    godot::Label* hint_ = nullptr;
    bool preview_active_ = false;
    godot::Vector3i preview_origin_;
    godot::Dictionary preview_info_;

    // --- the HUD line ----------------------------------------------------------
    godot::String flash_text_;
    double flash_until_ = 0.0;

    // --- the art and the two helpers that stay GDScript ------------------------
    godot::Ref<godot::Font> font_;
    godot::Ref<godot::Texture2D> button_tex_;
    godot::Ref<godot::Texture2D> close_tex_;
    godot::Ref<godot::Texture2D> card_tex_;
    godot::Ref<godot::Script> ui_art_;
    godot::Ref<godot::Script> schematic_files_;
};

#endif  // FARLANDS_GODOT_BINDINGS_WAND_HPP
