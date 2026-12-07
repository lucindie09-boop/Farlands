#ifndef FARLANDS_GODOT_BINDINGS_TITLE_SCREEN_INTERNAL_HPP
#define FARLANDS_GODOT_BINDINGS_TITLE_SCREEN_INTERNAL_HPP

#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/core/object.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/variant.hpp>

// The title screen's constants, split across two families for one reason: the
// numbers may live at namespace scope as `constexpr` doubles, and the godot-cpp
// values may not (a namespace-scope `Color`/`Texture2D` constructs before the
// extension interface exists), so every one of those is a function-local static
// behind an accessor. This header is shared by the screen's page, layout and
// drawing files so the numbers exist once.
namespace title_ui {

// --- resources ---------------------------------------------------------------
godot::Ref<godot::Font> munro_font();
// The row's texture: the candidate asset (200 x 40), drawn 1:1 rather than
// squashed into the house row's shape.
godot::Ref<godot::Texture2D> button_texture();
// The player's own skin, for the profile card's portrait.
godot::Ref<godot::Texture2D> skin_texture();
godot::Ref<godot::Texture2D> log_card_texture();
godot::Ref<godot::Texture2D> profile_card_texture();
godot::Ref<godot::Texture2D> friends_card_texture();
godot::Ref<godot::Shader> sheen_shader();

// --- units -------------------------------------------------------------------
constexpr double kMargin = 40.0;
constexpr double kColumn = 200.0;
constexpr double kRowH = 40.0;
constexpr double kRowGap = 5.0;
constexpr double kFirstRow = 120.0;
constexpr double kWordmarkRef = 40.0;
constexpr double kWordmarkRuleAir = 14.0;
constexpr double kWordmarkAir = 22.0;
constexpr double kWordmarkBorder = 1.5;
constexpr double kWordmarkGap = 5.0;
constexpr double kLabelUnits = 8.0;
constexpr double kFooterUnits = 7.0;
constexpr double kFocusBarW = 3.0;
constexpr double kFocusBarInset = 8.0;
constexpr double kPlateAlpha = 0.58;
constexpr double kPlateTail = 36.0;
constexpr double kNoiseAlpha = 0.06;
constexpr double kLiftEvery = 0.09;
constexpr double kLiftLife = 1.1;
constexpr double kLiftFade = 0.45;
constexpr double kLiftCellsPerSec = 7.0;
constexpr double kLiftDrift = 1.2;
constexpr double kHealTime = 0.5;
constexpr double kRuleBand = 1.0;
constexpr double kRuleTip = 8.0;
constexpr double kRuleEdge = 1.0;
constexpr double kQuitArmSeconds = 2.5;
constexpr double kNoteSeconds = 3.0;
constexpr double kPressedDarken = 0.78;

// --- the profile card --------------------------------------------------------
constexpr double kProfileCardW = 240.0;
constexpr double kProfileCardH = 100.0;
constexpr double kProfileRowH = 15.0;
constexpr double kProfileRowInset = 24.0;
// The art's icons are 8-unit squares on y 51..58, 67..74 and 82..89, so the rows
// march at 15.5 units; each button is a 15-unit band centred on its icon.
constexpr double kProfileRowTops[3] = {47.0, 62.5, 78.0};
constexpr int32_t kProfileNameUnits = 9;
constexpr int32_t kProfileSmallUnits = 7;

// --- the friends card --------------------------------------------------------
constexpr double kFriendsCardW = 240.0;
constexpr double kFriendsCardH = 180.0;
constexpr double kFriendsStatusRight = 219.0;
constexpr double kFriendsTabStep = 74.0;
constexpr double kFriendsAddLabelX = 26.0;
constexpr double kFriendsListTop = 60.0;
constexpr double kFriendsListBottom = 157.0;
constexpr int32_t kFriendsLabelUnits = 9;
constexpr int32_t kFriendsSmallUnits = 7;

// --- the update log ----------------------------------------------------------
constexpr double kLogCardW = 240.0;
constexpr double kLogCardH = 100.0;
constexpr double kLogVersionRight = 227.0;
constexpr double kLogBulletX = 12.0;
constexpr double kLogTextX = 18.0;
constexpr double kLogFirstBaseline = 30.0;
constexpr double kLogLineH = 9.0;
constexpr int32_t kLogHeadingUnits = 9;
constexpr int32_t kLogBodyUnits = 7;
constexpr double kSheenCardStrength = 0.21;
// Fraction of a period: where the cards sit in the light's cycle, phase-shifted
// so three frames never light in step.
constexpr double kSheenPhase[3] = {0.31, 0.57, 0.83};

// The friends card's tabs and what the two non-default ones say while empty.
constexpr const char* kFriendsTabs[3] = {"Friends", "Requests", "Blocked"};
constexpr const char* kFriendsEmptyTab[2] = {"NO FRIEND REQUESTS", "NOBODY IS BLOCKED"};
// There is no service, so the state says what is true and the list says why it
// is empty.
constexpr const char* kFriendsEmpty = "NO FRIENDS YET";
constexpr const char* kFriendsReason = "MULTIPLAYER IS NOT IN THIS BUILD";
constexpr const char* kFriendsNoMatch = "NO FRIENDS MATCH THAT";
constexpr const char* kFriendsStatus = "Not connected";
constexpr const char* kLogTitle = "WHAT'S NEW";

// An element of an Array is an Object* in disguise, and `Object::cast_to` only
// takes a pointer: this is the one step between them, in one place.
template <typename T>
inline T* variant_cast(const godot::Variant& value) {
    godot::Object* const object = value;
    return godot::Object::cast_to<T>(object);
}

// --- colours -----------------------------------------------------------------
inline godot::Color wordmark_border_color() { return {0, 0, 0, 1}; }
inline godot::Color wordmark_color() { return {0.96F, 0.97F, 0.99F}; }
inline godot::Color footer_color() { return {0.72F, 0.75F, 0.80F}; }
inline godot::Color accent_color() { return {1.0F, 0.76F, 0.42F}; }
inline godot::Color rule_hi() { return {0.650980F, 0.678431F, 0.705882F}; }
inline godot::Color rule_face() { return {0.482353F, 0.509804F, 0.541176F}; }
inline godot::Color rule_low() { return {0.341176F, 0.364706F, 0.392157F}; }
inline godot::Color rule_shade() { return {0.168627F, 0.184314F, 0.207843F}; }
inline godot::Color rule_edge_color() { return {0.043137F, 0.047059F, 0.054902F}; }
inline godot::Color tint_play() { return {0.407843F, 0.580392F, 0.305882F}; }
inline godot::Color tint_settings() { return {0.356863F, 0.450980F, 0.568627F}; }
inline godot::Color tint_quit() { return {0.576471F, 0.301961F, 0.278431F}; }
inline godot::Color tint_single() { return {0.329412F, 0.564706F, 0.478431F}; }
inline godot::Color tint_multi() { return {0.435294F, 0.415686F, 0.549020F}; }
inline godot::Color scrim_tint() { return {0.015F, 0.018F, 0.024F}; }
inline godot::Color log_text() { return {0.91F, 0.93F, 0.96F}; }
inline godot::Color log_dim() { return {0.80F, 0.83F, 0.87F}; }
inline godot::Color profile_text() { return {0.94F, 0.95F, 0.97F}; }
inline godot::Color profile_dim() { return {0.74F, 0.77F, 0.82F}; }
// The one number a row tint depends on: the texture's own fill (35, 39, 45).
inline godot::Color button_fill() {
    return {35.0F / 255.0F, 39.0F / 255.0F, 45.0F / 255.0F};
}

}  // namespace title_ui

#endif  // FARLANDS_GODOT_BINDINGS_TITLE_SCREEN_INTERNAL_HPP
