// The settings menu's screen state: which page is up, the blur it borrows from the
// screen-shader stack, and the tools it launches. The page builders live in
// settings_menu_pages.cpp; this file is the part that owns the menu being open.

#include "godot_bindings/settings_menu.hpp"
#include "godot_bindings/variant_util.hpp"

#include "godot_bindings/block_preview.hpp"
#include "godot_bindings/skin_preview.hpp"

#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

namespace {

bool alive(const Object* object) {
    return object != nullptr &&
           UtilityFunctions::is_instance_id_valid(static_cast<int64_t>(object->get_instance_id()));
}

}  // namespace

void SettingsMenu::invalidate_pages() {
    // Every open drops the pages and each one is built when it is first shown. The
    // rows read the world and the managers live, so a page kept across opens is a
    // page showing the values from before; but building all of them at once was 858
    // controls and ~90 ms on the key that opened the menu.
    const Array keys = pages_.keys();
    for (int32_t i = 0; i < keys.size(); ++i) {
        Control* const page = Object::cast_to<Control>(pages_[keys[i]]);
        if (alive(page)) {
            page->queue_free();
        }
    }
    pages_.clear();
    sky_visual_syncs_.clear();
    shader_page_titles_.clear();
    shader_syncs_.clear();
}

void SettingsMenu::build_page(const String& page_name) {
    // Builds the page `page_name` names unless it is already there. An unknown name
    // builds nothing: `show_page` then has no page to show, which is how a dead row
    // shows up rather than a missing one.
    if (pages_.has(page_name)) {
        return;
    }
    if (page_name.begins_with("shader_")) {
        build_shader_pages();
        return;
    }
    if (page_name == String("pause")) {
        add_page("pause", build_pause_page());
    } else if (page_name == String("settings")) {
        // One settings page for the general categories; controls is its own page.
        add_page("settings", build_settings_page());
    } else if (page_name == String("controls")) {
        add_page("controls", build_controls_page());
    } else if (page_name == String("shaders")) {
        build_shader_pages();
    } else if (page_name == String("tools")) {
        add_page("tools", build_tools_page());
    } else if (page_name == String("skin_maker")) {
        add_page("skin_maker", build_skin_maker_page());
    } else if (page_name == String("block_maker")) {
        add_page("block_maker", build_block_maker_page());
    }
}

void SettingsMenu::build_shader_pages() {
    // The Shaders page is a list of shaders; each of them gets a page of its own for
    // its uniforms. They are built together and share one `syncs` list with the list
    // page because the codec on that page's heading covers the whole stack.
    if (pages_.has("shaders")) {
        return;
    }
    add_page("shaders", build_shaders_page(shader_syncs_));
    const Array definitions = shader_definitions();
    for (int32_t i = 0; i < definitions.size(); ++i) {
        const Dictionary definition = definitions[i];
        add_page(String("shader_") + String(definition.get("id", String())),
                 build_shader_page(definition, shader_syncs_));
    }
}

void SettingsMenu::add_page(const String& page_name, Control* page) {
    if (page == nullptr) {
        return;
    }
    // A page enters the menu hidden: `show_page` is what shows one.
    pages_[page_name] = as_variant(page);
    page->hide();
    add_child(page);
}

void SettingsMenu::show_page(const String& page_name) {
    build_page(page_name);
    current_page_ = page_name;
    const Array keys = pages_.keys();
    for (int32_t i = 0; i < keys.size(); ++i) {
        Control* const page = Object::cast_to<Control>(pages_[keys[i]]);
        if (page != nullptr) {
            page->set_visible(String(keys[i]) == page_name);
        }
    }
    // The skin page was freshly rebuilt on open, so the preview node only exists
    // once it enters the tree. Re-apply any stored noise against the manager's
    // reversibility base now that it does; with an identical value it's a no-op.
    if (page_name == String("skin_maker") && alive(skin_preview_)) {
        Object::cast_to<SkinPreview>(skin_preview_)->set_noise(skin_noise_);
    }
    if (page_name == String("block_maker") && alive(block_preview_)) {
        BlockPreview* const preview = Object::cast_to<BlockPreview>(block_preview_);
        preview->set_color(block_color_);
        preview->set_tool(block_tool_);
        preview->set_noise(block_noise_);
    }
}

String SettingsMenu::back_page_for(const String& page) const {
    // Escape's page map: the page that steps back to, or "" to close the menu. The
    // editors are opened FROM Tools, so that is where they return.
    if (page == String("pause")) {
        return String();
    }
    if (page == String("skin_maker") || page == String("block_maker")) {
        return String("tools");
    }
    return String("pause");
}

bool SettingsMenu::preview_page() const {
    // Either the environment's switch or a launch argument (an argument is what a
    // run from the editor can pass without a shell).
    const PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
    return OS::get_singleton()->get_environment(kPreviewEnv) == String("1") ||
           args.has("--settings-cards") || args.has("--settings-rail");
}

void SettingsMenu::open() {
    is_open_ = true;
    set_mouse_filter(Control::MOUSE_FILTER_STOP);
    blur_begin();
    invalidate_pages();
    show_page("pause");
    show();
    // The pages were just rebuilt, so their titles start white: put the pulse's
    // colour on them now rather than a frame later.
    title_pulse_ = 0.0;
    pulse_shader_titles();
    set_process(true);
    if (Node* const player = player_controller()) {
        player->call("set_settings_open", true);
    }
}

void SettingsMenu::close() {
    is_open_ = false;
    set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    blur_end();
    set_process(false);
    hide();
    if (Node* const player = player_controller()) {
        player->call("set_settings_open", false);
    }
    save_settings();
}

void SettingsMenu::open_tools_page() {
    // Opened from outside the menu: a tool that took the screen over (the Liquid
    // Texture Lab) closes this menu to open, so Escape out of it comes back here.
    open();
    show_page("tools");
}

void SettingsMenu::blur_begin() {
    // The world behind the menu, blurred by the same registry pass the inventory
    // uses and at the inventory's own strength and offset. Values first, then the
    // switch, so the first frame the menu is up is already its own blur rather than
    // a frame of the world's; the chain drops under the HUD before the switch, so
    // the menu, its scrim and its vignette are never painted by it.
    Node* const overlay = shader_overlay_node();
    if (overlay == nullptr || blur_active_) {
        return;
    }
    blur_active_ = true;
    blur_before_enabled_ = static_cast<bool>(overlay->call("is_enabled", kPanelBlurId));
    blur_before_amount_ =
        static_cast<double>(overlay->call("get_value", kPanelBlurId, "blur_amount"));
    blur_before_radius_ =
        static_cast<double>(overlay->call("get_value", kPanelBlurId, "blur_radius"));
    // The chain records the player's own numbers before the panel's replace them, so
    // a settings save taken while the menu is up writes those and not the panel's.
    Node* const chain = overlay->get_node_or_null("BlurChain");
    if (chain != nullptr) {
        chain->call("begin_panel_blur", kPanelBlurStrength, kPanelBlurOffset);
    }
    overlay->call("set_value", kPanelBlurId, "blur_amount", kPanelBlurStrength);
    overlay->call("set_value", kPanelBlurId, "blur_radius", kPanelBlurOffset);
    if (chain != nullptr) {
        chain->call("set_under_hud", true);
    }
    overlay->call("set_enabled", kPanelBlurId, true);
}

void SettingsMenu::blur_end() {
    if (!blur_active_) {
        return;
    }
    blur_active_ = false;
    Node* const overlay = shader_overlay_node();
    if (overlay == nullptr) {
        return;
    }
    // The loan ends at the player's own state, which is the one taken before the
    // panel ran unless they replaced it: a Screen Blur switch they pressed on the
    // Shaders page is theirs, and closing the menu must not undo it.
    Node* const chain = overlay->get_node_or_null("BlurChain");
    Dictionary state;
    if (chain != nullptr) {
        state = chain->call("player_blur_state");
    }
    if (state.is_empty()) {
        overlay->call("set_value", kPanelBlurId, "blur_amount", blur_before_amount_);
        overlay->call("set_value", kPanelBlurId, "blur_radius", blur_before_radius_);
        overlay->call("set_enabled", kPanelBlurId, blur_before_enabled_);
    } else {
        overlay->call("set_value", kPanelBlurId, "blur_amount",
                      static_cast<double>(state.get("blur_amount", blur_before_amount_)));
        overlay->call("set_value", kPanelBlurId, "blur_radius",
                      static_cast<double>(state.get("blur_radius", blur_before_radius_)));
        overlay->call("set_enabled", kPanelBlurId,
                      static_cast<bool>(state.get("enabled", blur_before_enabled_)));
    }
    if (chain != nullptr) {
        chain->call("end_panel_blur");
        chain->call("set_under_hud", false);
    }
}

void SettingsMenu::spawn_mob(const String& mob) {
    // A mob appears on whatever block the crosshair was on, so it is placed by the
    // tool rather than by this page's own state: the menu closes first (the world is
    // what the button is about), then the loader's tool is asked to spawn the mob.
    Node* const loader = get_node_or_null("/root/ToolLoader");
    if (loader == nullptr) {
        return;
    }
    close();
    const Ref<InputEvent> no_event;
    Node* const tool = Object::cast_to<Node>(loader->call("open_tool", "goblin", no_event));
    if (tool != nullptr) {
        tool->call("spawn", mob);
    }
}

void SettingsMenu::open_liquid_lab() {
    // The lab is not a page of this menu: it is its own overlay, which ToolLoader
    // makes on first use. So the menu closes first and the loader is asked by name.
    Node* const loader = get_node_or_null("/root/ToolLoader");
    if (loader == nullptr) {
        return;
    }
    close();
    const Ref<InputEvent> no_event;
    loader->call("open_tool", "liquid_lab", no_event);
}
