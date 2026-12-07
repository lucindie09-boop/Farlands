#ifndef FARLANDS_GODOT_BINDINGS_INVENTORY_INTERNAL_HPP
#define FARLANDS_GODOT_BINDINGS_INVENTORY_INTERNAL_HPP

#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/vector2i.hpp>

#include <array>
#include <cstdint>

// The inventory screen's numbers, all measured from the art. Replaces the constants at the
// head of the inventory script.
namespace VoxelEngine::inventory {

inline constexpr const char* kInventoryTexturePath = "res://assets/textures/gui/inventory.png";
inline constexpr const char* kFontPath = "res://assets/fonts/munro.ttf";
inline constexpr const char* kPreviewScenePath = "res://assets/models/player_model.tscn";
inline constexpr const char* kVignetteShaderPath = "res://assets/shaders/inventory_vignette.gdshader";
inline constexpr const char* kShadowShaderPath = "res://assets/shaders/inventory_shadow.gdshader";
inline constexpr const char* kPlayerPath = "/root/Main/Player";
inline constexpr const char* kOverlayPath = "/root/Main/HUD/ShaderOverlay";
inline constexpr const char* kIconRendererPath = "/root/BlockIconRenderer";
inline constexpr const char* kScalePath = "/root/UIScale";

// Slot grid geometry, measured from the #7e7d7d slot-background colour. Only these 36 slots
// (hotbar + main inventory) have real data behind them; the flanking decorative slots do
// nothing.
inline constexpr int32_t kSlotSize = 48;
inline constexpr int32_t kHotbarSize = 9;
inline constexpr int32_t kInventorySize = 27;
inline constexpr int32_t kTotalSlots = kHotbarSize + kInventorySize;
inline constexpr double kGridLeft = 16.0;
inline constexpr double kSlotPitch = 21.0;
inline constexpr double kSlotSizePx = 18.0;
inline constexpr double kMainGridTop = 105.0;
inline constexpr double kHotbarTop = 173.0;
// An item is 16 units across in every slot, whatever the slot art's inner box measures.
inline constexpr double kIconSizeUnits = 16.0;

// The screen blur the inventory opens over the world: the same registry entry N toggles, at
// the screen's own strength and offset.
inline constexpr const char* kBlurId = "blur";
inline constexpr double kBlurStrength = 0.6;
inline constexpr double kBlurOffset = 1.4;
// The scrim between the HUD and the screen: 35% black over the hotbar, the bars and the world.
inline constexpr float kDimAlpha = 0.35F;
// The soft radial darkening of the outer band of the frame.
inline constexpr double kVignetteStart = 0.62;
inline constexpr double kVignetteAlpha = 0.30;
// The soft halo behind the panel, in units.
inline constexpr double kShadowBlurUnits = 10.0;
inline constexpr double kShadowOffsetUnits = 2.0;
inline constexpr double kShadowAlpha = 0.3375;

// The black field in inventory.png (texture units) holds a live view of the player.
inline constexpr double kPreviewTx = 40.0;
inline constexpr double kPreviewTy = 16.0;
inline constexpr double kPreviewTw = 33.0;
inline constexpr double kPreviewTh = 81.0;
inline constexpr double kPreviewCameraDist = 38.0;
// The preview is the vanilla screen's: an orthographic front view with the body turning
// toward the cursor, at the screen's own 40-unit reference and 20-degree swing.
inline constexpr double kPreviewMouseRef = 40.0;
inline constexpr double kPreviewBodyTurn = 20.0;
inline constexpr double kPreviewHeadPitch = 20.0;
inline constexpr double kPreviewFit = 1.06;
// Drawn at about 86% of that fit: 5% steps down from the first 95% fit.
inline constexpr double kPreviewScale = 0.857375;

// Crafting area geometry, from the #7e7d7e (input grid) and #7e7d7f (output) slot
// backgrounds in the atlas.
// A Vector2i is not a constant expression in godot-cpp, so the four input cells are built on
// first use rather than at load.
inline godot::Vector2i craft_grid_tx(int32_t cell) {
    static const godot::Vector2i cells[4] = {godot::Vector2i(121, 37), godot::Vector2i(142, 37),
                                             godot::Vector2i(121, 58), godot::Vector2i(142, 58)};
    return cells[cell < 0 ? 0 : (cell > 3 ? 3 : cell)];
}
inline constexpr int32_t kCraftOutX = 185;
inline constexpr int32_t kCraftOutY = 48;
inline constexpr int32_t kCraftOutSize = 17;
inline constexpr int32_t kCraftCells = 4;
inline constexpr int32_t kCraftOutput = 4;

// Fill-key colours: pixels near FILL_BASE become FILL_HIGHLIGHT; everything else (the frame
// and the bevel outside the 18x18 box) is copied untouched.
inline constexpr double kFillTolerance = 0.012;
inline constexpr int32_t kMaxStack = 64;
// The quiet throw a slot emptying gets: it happens repeatedly, so a burst that neither
// flies nor lingers is what keeps the screen tidy between drags (UIShatter.SPEND).
inline constexpr double kSpend = 0.3;

inline godot::Color craft_fill_base() {
    return godot::Color(0.494118, 0.490196, 0.494118);
}

inline godot::Color out_fill_base() {
    return godot::Color(0.494118, 0.490196, 0.498039);
}

inline godot::Color fill_base() {
    return godot::Color(0.494, 0.490, 0.490);
}

inline godot::Color fill_highlight() {
    return godot::Color(0.612, 0.608, 0.608);
}

// Minecraft's own tooltip palette: a common item's name is white, an attribute's value is
// #447fff, and the slot header and the other prose are grey.
inline constexpr const char* kTooltipName = "#ffffff";
inline constexpr const char* kTooltipStat = "#447fff";
inline constexpr const char* kTooltipNote = "#aaaaaa";

} // namespace VoxelEngine::inventory

#endif // FARLANDS_GODOT_BINDINGS_INVENTORY_INTERNAL_HPP
