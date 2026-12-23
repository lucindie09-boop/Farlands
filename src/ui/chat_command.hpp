#ifndef FARLANDS_UI_CHAT_COMMAND_HPP
#define FARLANDS_UI_CHAT_COMMAND_HPP

// -----------------------------------------------------------------------------
// One submitted chat line, parsed into the command it names.
//
// The game's chat (`godot_bindings/chat_commands.cpp`) decides a command's words and its
// refusals in one long chain inside a node. V1 has no node, and its chat box should not
// grow a second copy of the argument rules, so the parse is a value here: a line in, a
// `Command` out, and an `error` string when the line is a command but its arguments are
// wrong. Every message is the game's own wording, because that is what a player learned
// and what a probe greps for.
//
// Nothing here performs a command. `/give` is still the inventory's, and the commands that
// touch the body, the mobs, the world or the clock are the driver's, through the hooks
// `vk_chat.hpp` declares. The parser only says what was asked, or why it cannot be.
// -----------------------------------------------------------------------------

#include <cstdint>
#include <string>

namespace farlands {
namespace ui {
namespace chat_command {

// The largest single `/give` V1 will place: one stack, the inventory's own limit.
// A count needs no cap of its own: the game accepts any positive one, and the inventory's own
// stacks are what fill up.
// The game's `/summon` cap (`chat_internal.hpp`, `kSummonMax`).
inline constexpr int32_t kSummonMax = 500;
// The game's time-of-day names, in its own order (`chat_internal.hpp`, `kTimeOfDay`).
inline constexpr int32_t kTimeFormCount = 6;
inline constexpr const char* kTimeForms[kTimeFormCount] = {"dawn",  "day",  "noon",
                                                          "dusk",  "night", "midnight"};
// The sentence `/time` answers with when the verb is missing or unknown.
inline constexpr const char* kTimeUsage =
    "Usage: /time set dawn/day/noon/dusk/night/midnight | /time speed [multiplier]";

enum class Kind : uint8_t {
    kNone = 0,   // not a command: the line is the player speaking
    kHelp,
    kGive,
    kTeleport,
    kUp,
    kCoords,
    kFly,
    kTime,
    kLocateBiome,
    kSummon,
    kClearMobs,
    kGenStats,
    kSpikes,
    kTexturePack,
    kPaste,
    kSquish,
    kTestIcons,
    kClearChat,
    kClearInventory,
    kVersion,
    kUnknown,
};

// Parse-result value struct: fields stay grouped by command for readability and
// the layout is never serialized, hashed or memcpy'd, so the padding costs nothing.
// NOLINTNEXTLINE(clang-analyzer-optin.performance.Padding)
struct Command {
    Kind kind = Kind::kNone;

    // /give
    std::string block;
    int32_t count = 1;

    // /tp, in degrees and blocks, exactly as typed
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    bool turn = false;  // yaw (and maybe pitch) was given
    double yaw = 0.0;
    double pitch = 0.0;

    // /up
    double rise = 1.0;

    // /squish: the world bend's amount, 0..1. No argument is the game's own 0.4, and 0 is the
    // bend switched off.
    double squish = 0.4;

    // /fly: `speed_given` separates "toggle" from "set the multiplier"
    bool speed_given = false;
    double speed = 1.0;

    // /time: `time_form` for "set", `time_speed` for "speed", and `time_read` when
    // "speed" carried no number (read the current one). `speed` is the multiplier.
    std::string time_form;
    bool time_speed = false;
    bool time_read = false;

    // /locatebiome
    std::string biome;

    // /texturepack: no argument lists the packs, `off`/`clear` clears, a name activates.
    bool list_pack = false;
    bool clear_pack = false;
    std::string pack;

    // /summon
    std::string mob;
    int32_t amount = 1;

    // /genstats reset
    bool reset = false;

    // /spikes: on unless the line said `off`.
    bool spikes_on = true;

    // /paste: the file, or the undo and list forms, and the four flags. `keep` fills gaps
    // only (the plan's replace_solid off); `dry` plans and reports without writing.
    std::string paste_file;
    bool paste_undo = false;
    bool paste_list = false;
    bool paste_fluids = false;
    bool paste_air = false;
    bool paste_keep = false;
    bool paste_dry = false;

    // A refusal's sentence, empty when the command is well formed. `kind` still says what
    // was asked, so a caller can report the usage its own way if it wants to.
    std::string error;

    [[nodiscard]] bool ok() const { return kind != Kind::kUnknown && error.empty(); }
};

// True for a name in `kTimeForms`, compared case-insensitively already by the parser.
[[nodiscard]] bool is_time_form(const std::string& name);

// Parses one line. A leading slash is optional, the command name is case-insensitive and
// the numbers are strict: a trailing character, an empty token or a non-finite value is a
// refusal, not a zero. A line that names no command is `Kind::kNone` with no error.
[[nodiscard]] Command parse(const std::string& line);

} // namespace chat_command
} // namespace ui
} // namespace farlands

#endif // FARLANDS_UI_CHAT_COMMAND_HPP
