#pragma once

// The campfire menu's geometry, in the panel's own texels, measured from
// `assets/textures/gui/campfire_menu.png` (218x235): three stations between the
// title area and the pack -- the input, the fuel and the output -- the flame
// and arrow overlays between them, and the same 36 inventory slots every item
// screen carries, on the same 21-unit pitch the other panels use.
//
// The numbers the user's art spec gave are the ICON origins (63,21 / 63,80 /
// 133,50, each 16x16); the brown boxes the icons sit in are a pixel or two
// larger and are what a click is tested against. The inventory rows are the
// fill boxes' own tops, as `inventory_layout` measures them.
//
// `src/ui` is held engine-free, so a screen that draws the stations and a
// screen that hit-tests them share this one copy of the numbers.

#include <cstdint>

namespace farlands::ui::campfire_layout {

inline constexpr int32_t kPanelWidth = 218;
inline constexpr int32_t kPanelHeight = 235;

// The three stations. `station_at` answers 0 input, 1 fuel, 2 output, -1 none;
// the output is take-only (a result, not a place to put things), which the
// caller enforces rather than this file.
inline constexpr int32_t kInputX = 62;
inline constexpr int32_t kInputY = 20;
inline constexpr int32_t kStationW = 19;
inline constexpr int32_t kStationH = 19;

inline constexpr int32_t kFuelX = 62;
inline constexpr int32_t kFuelY = 79;

inline constexpr int32_t kOutX = 127;
inline constexpr int32_t kOutY = 44;
inline constexpr int32_t kOutW = 30;
inline constexpr int32_t kOutH = 30;

// The overlays, in texels of their own sprites: the flame is 16x19 drawn
// bottom-up from (63,49), the arrow 23x15 left-right from (92,51). The menu's
// art already shows both empty, so a draw adds only the filled part.
inline constexpr int32_t kFlameX = 63;
inline constexpr int32_t kFlameTop = 49;
inline constexpr int32_t kFlameW = 16;
inline constexpr int32_t kFlameH = 19;
inline constexpr int32_t kArrowX = 92;
inline constexpr int32_t kArrowY = 51;
inline constexpr int32_t kArrowW = 23;
inline constexpr int32_t kArrowH = 15;

// The 36 inventory slots: the pack's three rows of nine and the hotbar's, on
// the same grid constants the other panels measured (18-unit fills, 21 pitch).
inline constexpr int32_t kGridLeft = 16;
inline constexpr int32_t kSlotPitch = 21;
inline constexpr int32_t kSlotSizePx = 18;
inline constexpr int32_t kMainGridTop = 132;
inline constexpr int32_t kHotbarTop = 200;
inline constexpr int32_t kHotbarSize = 9;
inline constexpr int32_t kInventorySize = 27;
inline constexpr int32_t kTotalSlots = kHotbarSize + kInventorySize;

// The 16x16 icon origins inside each station's box (the art spec's numbers).
inline constexpr int32_t kInputIconX = 63;
inline constexpr int32_t kInputIconY = 21;
inline constexpr int32_t kFuelIconX = 63;
inline constexpr int32_t kFuelIconY = 80;
inline constexpr int32_t kOutIconX = 133;
inline constexpr int32_t kOutIconY = 50;
inline constexpr int32_t kIconSize = 16;

[[nodiscard]] constexpr int32_t station_x(int32_t station) {
    return station == 0 ? kInputX : station == 1 ? kFuelX : kOutX;
}
[[nodiscard]] constexpr int32_t station_y(int32_t station) {
    return station == 0 ? kInputY : station == 1 ? kFuelY : kOutY;
}
[[nodiscard]] constexpr int32_t station_w(int32_t station) {
    return station == 2 ? kOutW : kStationW;
}
[[nodiscard]] constexpr int32_t station_h(int32_t station) {
    return station == 2 ? kOutH : kStationH;
}
// The station's inner box: the icon box plus the one-texel inner shadow the
// art bevels on its top and left (`(28,19,14)` inside the `(51,35,26)` fill).
// That shadow is part of the slot -- it is what a hover lights and what a
// press hits -- so it is one texel up and left of `station_*`, one wider and
// taller. Measured off `campfire_menu.png`.
[[nodiscard]] constexpr int32_t station_slot_x(int32_t station) {
    return station_x(station) - 1;
}
[[nodiscard]] constexpr int32_t station_slot_y(int32_t station) {
    return station_y(station) - 1;
}
[[nodiscard]] constexpr int32_t station_slot_w(int32_t station) {
    return station_w(station) + 1;
}
[[nodiscard]] constexpr int32_t station_slot_h(int32_t station) {
    return station_h(station) + 1;
}
[[nodiscard]] constexpr int32_t icon_x(int32_t station) {
    return station == 0 ? kInputIconX : station == 1 ? kFuelIconX : kOutIconX;
}
[[nodiscard]] constexpr int32_t icon_y(int32_t station) {
    return station == 0 ? kInputIconY : station == 1 ? kFuelIconY : kOutIconY;
}

// The station under a panel-unit point, or -1. The inner box is the hit area:
// input and fuel share one size; the output's box is its own.
[[nodiscard]] constexpr int32_t station_at(double x, double y) {
    for (int32_t station = 0; station < 3; ++station) {
        if (x >= station_slot_x(station) && x < station_slot_x(station) + station_slot_w(station) &&
            y >= station_slot_y(station) && y < station_slot_y(station) + station_slot_h(station)) {
            return station;
        }
    }
    return -1;
}

[[nodiscard]] constexpr int32_t slot_x(int32_t index) {
    return kGridLeft + (index % kHotbarSize) * kSlotPitch;
}
[[nodiscard]] constexpr int32_t slot_y(int32_t index) {
    return index < kHotbarSize
               ? kHotbarTop
               : kMainGridTop + ((index - kHotbarSize) / kHotbarSize) * kSlotPitch;
}
// The slot under a panel-unit point, or -1. The cells are hit-tested by their
// own 18-unit boxes, the same rectangles the other screens' slot rects are.
[[nodiscard]] constexpr int32_t slot_at(double x, double y) {
    for (int32_t i = 0; i < kTotalSlots; ++i) {
        if (x >= slot_x(i) && x < slot_x(i) + kSlotSizePx && y >= slot_y(i) &&
            y < slot_y(i) + kSlotSizePx) {
            return i;
        }
    }
    return -1;
}

} // namespace farlands::ui::campfire_layout
