#ifndef FARLANDS_GODOT_BINDINGS_HOTBAR_INTERNAL_HPP
#define FARLANDS_GODOT_BINDINGS_HOTBAR_INTERNAL_HPP

// The hotbar's shared numbers: the slot geometry measured from hotbar.png, the
// fill-recolour key, and the two clocks the bar owns. Header-only so both the
// state/input file and the draw file use the same values; nothing here touches
// an engine object.
namespace HotbarDetail {

constexpr int kSlotSize = 48;
constexpr int kHotbarSize = 9;
constexpr double kNameFontUnits = 10.0;
constexpr double kNameHold = 2.5;
constexpr double kNameFade = 0.5;
constexpr double kNameAboveUnits = 30.0;

// Slot fill geometry measured from hotbar.png: the #262505 fill is a 16x16 px
// region inset (3,3) in a 20-px-pitch cell.
constexpr int kSlotFillX = 3;
constexpr int kSlotFillY = 3;
constexpr int kSlotFillSize = 16;
constexpr int kSlotPitch = 20;

// An item is 16 units across in every slot, whatever the slot art's inner box
// measures. Whole-unit destinations at every scale are what keep an item on the
// same grid as the panel behind it, and the icon renderer's size divides 16.
constexpr double kIconSizeUnits = 16.0;

// The pop a slot's icon plays when something ARRIVES in it.
constexpr double kPopTime = 0.18;
constexpr double kPopGrow = 0.22;

}  // namespace HotbarDetail

#endif  // FARLANDS_GODOT_BINDINGS_HOTBAR_INTERNAL_HPP
