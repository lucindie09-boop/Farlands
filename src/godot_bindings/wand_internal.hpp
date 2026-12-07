#ifndef FARLANDS_GODOT_BINDINGS_WAND_INTERNAL_HPP
#define FARLANDS_GODOT_BINDINGS_WAND_INTERNAL_HPP

#include <godot_cpp/variant/color.hpp>

// The wand's numbers and its two lists, shared by the frame body and the menu
// builder (wand.cpp and wand_menu.cpp) so neither keeps a second copy of a size
// the other draws against.
//
// Everything here is either a plain number or a small factory for a Color: a
// godot type with state at namespace scope would run before the engine's
// interface exists, and a Color built where it is used cannot.
namespace WandDetail {

// The interface grid, the same units the settings menu draws in: a widget is
// UNIT_BUTTON_H units tall and its text UNIT_FONT, read at the menu's own scale.
constexpr double kUnitFont = 8.0;
constexpr double kUnitButtonH = 20.0;
constexpr double kUnitGap = 4.0;

// The menu is the skin maker's load menu at MENU_SCALE, clamped to a share of the
// window per axis, so the panel keeps the load menu's SHAPE and is as large as the
// window can hold. The content inside is drawn at its own scale instead (1.0 is
// exactly the load menu's sizes): at 4x a card would come out 430 px across.
constexpr double kMenuScale = 4.0;
constexpr double kMenuMaxFraction = 0.92;
constexpr double kMenuContentScale = 1.0;
constexpr double kMenuUnitsWide = 660.0;
constexpr double kMenuUnitsTall = 504.0;
// A card is the load menu's 96-unit preview tile drawn 25% smaller.
constexpr double kMenuTileUnits = 72.0;
constexpr double kMenuTileGap = 12.0;
constexpr double kMenuGap = 8.0;
constexpr double kMenuTabW = 130.0;
// The panel's padding per side: the stylebox's 14 plus the margin's 8.
constexpr double kMenuPanelPadH = 22.0;

// The tabs' button art is 9-sliced at UIArt's cap; the card art is stretched with
// no 9-slice because the menu root's NEAREST filter keeps every source pixel a
// block, so the bevel scales with the card instead of smearing.
constexpr int kButtonCap = 4;

// How many cells the ghost draws. Past this the sample is strided engine-side: a
// preview is for reading the shape and the size.
constexpr int kPreviewCells = 20000;

// The menu's two states for anything tinted: the chosen one wears the same green a
// selected gallery card does, so "which of these is current" is one language.
inline godot::Color panel_bg() { return godot::Color(0.1F, 0.1F, 0.12F, 0.5F); }
inline godot::Color panel_border() { return godot::Color(0.28F, 0.28F, 0.3F); }
inline godot::Color backdrop() { return godot::Color(0.0F, 0.0F, 0.0F, 0.45F); }
inline godot::Color tab_current() { return godot::Color(0.7F, 1.0F, 0.8F); }
inline godot::Color tab_idle() { return godot::Color(0.72F, 0.72F, 0.72F); }
inline godot::Color chosen_tint() { return godot::Color(0.7F, 1.0F, 0.8F); }
inline godot::Color build_line() { return godot::Color(0.75F, 1.0F, 0.95F); }
inline godot::Color missing_line() { return godot::Color(1.0F, 0.8F, 0.8F); }
inline godot::Color chat_green() { return godot::Color(0.6F, 1.0F, 0.6F); }
// The two states of a button that wears a texture, multiplied into it, so one
// image covers all three.
inline godot::Color button_hover_tint() { return godot::Color(1.2F, 1.2F, 1.2F); }
inline godot::Color button_press_tint() { return godot::Color(0.8F, 0.8F, 0.8F); }
inline godot::Color tab_press_tint() { return godot::Color(0.75F, 0.75F, 0.75F); }

inline godot::Color ghost_color() { return godot::Color(0.55F, 0.86F, 1.0F, 0.26F); }
inline godot::Color outline_color() { return godot::Color(0.75F, 1.0F, 0.95F, 0.55F); }
inline godot::Color hint_color() { return godot::Color(1.0F, 1.0F, 1.0F); }
inline godot::Color text_shadow() { return godot::Color(0.0F, 0.0F, 0.0F, 0.7F); }

// The wand's functions. One today; the menu is a list so the next one is an entry
// here plus the branch that implements it, not a new interface.
struct WandFunction {
    const char* id;
    const char* name;
    const char* hint;
    bool needs_file;
};

inline constexpr WandFunction kFunctions[] = {
    {"paste", "PASTE BUILD", "Pick a build file, then right click in the world to aim it.", true},
};

// Two pages: the tools, and the builds those tools place.
struct WandTab {
    const char* id;
    const char* name;
};

inline constexpr WandTab kTabs[] = {
    {"tools", "BUILDING TOOLS"},
    {"schematics", "SCHEMATICS"},
};

// The aim ray's reach, in blocks: the preview is placed against what the reach can see,
// and the ghost and the paste request must agree on it, so it lives here.
inline constexpr double kAimDistance = 8.0;

}  // namespace WandDetail

#endif  // FARLANDS_GODOT_BINDINGS_WAND_INTERNAL_HPP
