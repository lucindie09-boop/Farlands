// The commands that move the player and the bodies around him: /help, /give, /tp, /coords,
// /up, /fly, /summon, /spikes and /clearmobs. Every message keeps the script's own words —
// they are what the probes grep for and what the player learned to expect.

#include "godot_bindings/chat.hpp"

#include "godot_bindings/block_textures.hpp"
#include "godot_bindings/chat_internal.hpp"
#include "godot_bindings/spike_logger.hpp"

#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/variant/typed_array.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;
namespace detail = chat_detail;

namespace {

String mob_list() {
    String out;
    for (const auto& mob : detail::kMobs) {
        if (!out.is_empty()) {
            out += String(", ");
        }
        out += String(mob.name);
    }
    return out;
}

String time_list() {
    String out;
    for (const auto& when : detail::kTimeOfDay) {
        if (!out.is_empty()) {
            out += String(", ");
        }
        out += String(when.name);
    }
    return out;
}

constexpr double kPi = 3.14159265358979323846;

}  // namespace

void Chat::run_command(const String& raw) {
    const PackedStringArray parts = raw.split(" ", false);
    if (parts.is_empty()) {
        return;
    }
    const String cmd = String(parts[0]).to_lower();
    if (cmd == "/help") {
        command_help();
    } else if (cmd == "/give") {
        command_give(parts);
    } else if (cmd == "/tp") {
        command_tp(parts);
    } else if (cmd == "/coords") {
        command_coords();
    } else if (cmd == "/up") {
        command_up(parts);
    } else if (cmd == "/fly") {
        command_fly(parts);
    } else if (cmd == "/time") {
        command_time(parts);
    } else if (cmd == "/locatebiome") {
        command_locate_biome(parts);
    } else if (cmd == "/summon") {
        command_summon(parts);
    } else if (cmd == "/clearmobs") {
        command_clearmobs();
    } else if (cmd == "/spikes") {
        command_spikes(parts);
    } else if (cmd == "/paste") {
        command_paste(parts);
    } else if (cmd == "/squish") {
        command_squish(parts);
    } else if (cmd == "/genstats") {
        command_genstats(parts);
    } else if (cmd == "/texturepack") {
        command_texturepack(parts);
    } else if (cmd == "/clearchat") {
        messages_.clear();
        add_message("Chat cleared.", detail::color_system(), detail::no_spot(), String());
    } else if (cmd == "/clearinv") {
        if (player_controller_ != nullptr) {
            player_controller_->call("clear_inventory");
        }
        add_message("Inventory cleared.", detail::color_success(), detail::no_spot(), String());
    } else if (cmd == "/version") {
        command_version();
    } else if (cmd == "/testicons") {
        command_testicons();
    } else {
        add_message(String("Unknown command: ") + String(parts[0]) + String(" (type /help)"),
                    detail::color_error(), detail::no_spot(), String());
    }
}

void Chat::command_help() {
    const char* lines[] = {
        "/give <block> [count] - add blocks to your inventory",
        "/tp <x> <y> <z> [yaw] [pitch] - teleport to a position, optionally facing an angle in degrees",
        "/up [distance] - rise [distance] blocks (1 by default) and leave one glass block under your feet",
        "/coords - your position and look as a /tp line; click it to copy",
        "/fly [speed] - toggle flying (optional speed multiplier)",
    };
    for (const char* line : lines) {
        add_message(String(line), detail::color_system(), detail::no_spot(), String());
    }
    add_message(String("/time set ") + time_forms() + String(" - jump to a time of day"),
                detail::color_system(), detail::no_spot(), String());
    add_message("/time speed [multiplier] - read or set how fast the day passes (1 = a 20 min day)",
                detail::color_system(), detail::no_spot(), String());
    add_message("/locatebiome <biome> - find the nearest biome (ocean/hills/plains); click the "
                "answer to teleport there",
                detail::color_system(), detail::no_spot(), String());
    add_message(String("/summon <mob> [amount] - spawn mobs around you (mob: ") + mob_list() +
                    String("; amount 1-") + String::num_int64(detail::kSummonMax) + String(")"),
                detail::color_system(), detail::no_spot(), String());
    add_message("/clearmobs - remove every mob in the world", detail::color_system(),
                detail::no_spot(), String());
    add_message("/spikes [on|off] - log frame spikes to user://spikes.log", detail::color_system(),
                detail::no_spot(), String());
    add_message("/paste <file> [fluids] [gaps] [air] [strict] - place a build file",
                detail::color_system(), detail::no_spot(), String());
    add_message("/paste undo - put the last paste back, /paste list - show the build files",
                detail::color_system(), detail::no_spot(), String());
    add_message("/clearchat - clear the chat", detail::color_system(), detail::no_spot(), String());
    add_message("/clearinv - clear your inventory", detail::color_system(), detail::no_spot(),
                String());
    add_message("/version - show the engine version", detail::color_system(), detail::no_spot(),
                String());
    add_message("/texturepack [name] - list packs, activate one, or clear with 'off'",
                detail::color_system(), detail::no_spot(), String());
    add_message("/testicons - test block icon rendering (saves to user://)", detail::color_system(),
                detail::no_spot(), String());
}

void Chat::command_give(const PackedStringArray& parts) {
    if (parts.size() < 2) {
        add_message("Usage: /give <block> [count]", detail::color_error(), detail::no_spot(),
                    String());
        return;
    }
    const String& block_name = parts[1];
    const int32_t block_id = BlockTextures::get_block_id_by_name(block_name);
    if (block_id <= 0 || BlockTextures::is_hidden(block_id)) {
        add_message(String("Unknown block: ") + block_name, detail::color_error(),
                    detail::no_spot(), String());
        return;
    }
    int64_t count = 1;
    if (parts.size() >= 3) {
        count = static_cast<int64_t>(String(parts[2]).to_float());
        if (count <= 0) {
            add_message("Count must be at least 1.", detail::color_error(), detail::no_spot(),
                        String());
            return;
        }
    }
    const bool given = player_controller_ != nullptr &&
                       static_cast<bool>(player_controller_->call("give_block", block_id,
                                                                  static_cast<int32_t>(count)));
    if (given) {
        add_message(String("Gave you ") + String::num_int64(count) + String(" x ") + block_name,
                    detail::color_success(), detail::no_spot(), String());
    } else {
        add_message("Inventory is full.", detail::color_error(), detail::no_spot(), String());
    }
}

void Chat::command_tp(const PackedStringArray& parts) {
    if (parts.size() < 4) {
        add_message("Usage: /tp <x> <y> <z> [yaw] [pitch]", detail::color_error(),
                    detail::no_spot(), String());
        return;
    }
    const double x = String(parts[1]).to_float();
    const double y = String(parts[2]).to_float();
    const double z = String(parts[3]).to_float();
    if (!(std::isfinite(x) && std::isfinite(y) && std::isfinite(z))) {
        add_message("Invalid coordinates.", detail::color_error(), detail::no_spot(), String());
        return;
    }
    // The angle is read BEFORE the move, so a typo in it leaves the player where he was
    // instead of half-teleporting him.
    const bool turn = parts.size() >= 5;
    double yaw = 0.0;
    double pitch = 0.0;
    if (turn) {
        yaw = String(parts[4]).to_float();
        pitch = parts.size() >= 6 ? String(parts[5]).to_float() : 0.0;
        if (!(std::isfinite(yaw) && std::isfinite(pitch))) {
            add_message("Invalid yaw or pitch (degrees).", detail::color_error(),
                        detail::no_spot(), String());
            return;
        }
        if (std::abs(pitch) > 90.0) {
            add_message("Pitch is degrees, -90 straight down to 90 straight up.",
                        detail::color_error(), detail::no_spot(), String());
            return;
        }
    }
    if (player_controller_ == nullptr) {
        return;
    }
    player_controller_->call("teleport_to", Vector3(x, y, z));
    String facing;
    if (turn) {
        // The yaw IS the node's rotation (the mouse turns it); the pitch is the controller's
        // own, clamped to the same +/-90 the mouse is.
        Node3D* body = Object::cast_to<Node3D>(player_controller_);
        if (body != nullptr) {
            Vector3 rotation = body->get_rotation();
            rotation.y = kPi * yaw / 180.0;
            body->set_rotation(rotation);
        }
        player_controller_->call("set_look_pitch", kPi * pitch / 180.0);
        facing = String(" facing yaw ") +
                 String::num_int64(static_cast<int64_t>(detail::wrap_degrees(yaw))) +
                 String(" pitch ") + String::num_int64(static_cast<int64_t>(pitch));
    }
    add_message(String("Teleported to (") + String::num_int64(static_cast<int64_t>(x)) +
                    String(", ") + String::num_int64(static_cast<int64_t>(y)) + String(", ") +
                    String::num_int64(static_cast<int64_t>(z)) + String(")") + facing,
                detail::color_success(), detail::no_spot(), String());
}

void Chat::command_coords() {
    if (player_controller_ == nullptr) {
        return;
    }
    Node3D* body = Object::cast_to<Node3D>(player_controller_);
    const Vector3 at = body != nullptr ? body->get_global_position() : Vector3();
    const double look_yaw =
        detail::wrap_degrees(body != nullptr ? body->get_rotation().y * 180.0 / kPi : 0.0);
    const double look_pitch =
        static_cast<double>(player_controller_->call("get_look_pitch")) * 180.0 / kPi;
    // The line is the whole command, angle included, so clicking it and pasting gives back
    // exactly where you stood and which way you looked.
    const String line = String("/tp ") + String::num(at.x, 2) + String(" ") +
                        String::num(at.y, 2) + String(" ") + String::num(at.z, 2) + String(" ") +
                        String::num(look_yaw, 2) + String(" ") + String::num(look_pitch, 2);
    add_message(String("You are at ") + line + String(" - click to copy"),
                detail::color_system(), detail::no_spot(), line);
}

void Chat::command_up(const PackedStringArray& parts) {
    // A step up that leaves something to stand on: how far to rise (one block by default)
    // and one glass block under the new feet, so a climb through open air is one command
    // rather than a bridge. A cell that already holds a block is left alone.
    double rise = 1.0;
    if (parts.size() >= 2) {
        rise = String(parts[1]).to_float();
        if (!std::isfinite(rise) || rise <= 0.0) {
            add_message("Distance must be a positive number of blocks.", detail::color_error(),
                        detail::no_spot(), String());
            return;
        }
    }
    Node* manager = chunk_manager();
    if (manager == nullptr) {
        add_message("World not available.", detail::color_error(), detail::no_spot(), String());
        return;
    }
    Node3D* body = Object::cast_to<Node3D>(player_controller_);
    if (body == nullptr) {
        return;
    }
    const int32_t glass = BlockTextures::get_block_id_by_name("glass");
    const Vector3 from = body->get_global_position();
    const Vector3 to = from + Vector3(0.0, rise, 0.0);
    player_controller_->call("teleport_to", to);
    // The cell whose TOP face is the floor the new position stands on: the feet rest on a
    // block's surface, so the block underneath them is one whole block down from them.
    const int32_t cell_x = static_cast<int32_t>(std::floor(to.x));
    const int32_t cell_y = static_cast<int32_t>(std::floor(to.y)) - 1;
    const int32_t cell_z = static_cast<int32_t>(std::floor(to.z));
    if (glass <= 0 ||
        static_cast<int32_t>(manager->call("get_block", cell_x, cell_y, cell_z)) != 0) {
        add_message(String("Rose ") + String::num(rise, 1) +
                        String(" blocks (that cell is taken, so nothing was placed)"),
                    detail::color_system(), detail::no_spot(), String());
        return;
    }
    manager->call("set_block", cell_x, cell_y, cell_z, glass);
    add_message(String("Rose ") + String::num(rise, 1) + String(" blocks, glass at (") +
                    String::num_int64(cell_x) + String(", ") + String::num_int64(cell_y) +
                    String(", ") + String::num_int64(cell_z) + String(")"),
                detail::color_success(), detail::no_spot(), String());
}

void Chat::command_fly(const PackedStringArray& parts) {
    constexpr double kBaseFlySpeed = 10.0;
    if (player_controller_ == nullptr) {
        return;
    }
    if (parts.size() >= 2) {
        const double multiplier = String(parts[1]).to_float();
        if (!std::isfinite(multiplier) || multiplier <= 0.0) {
            add_message("Speed must be a positive number.", detail::color_error(),
                        detail::no_spot(), String());
            return;
        }
        const double old_speed = static_cast<double>(player_controller_->call("get_fly_speed"));
        player_controller_->call("set_fly_speed", kBaseFlySpeed * multiplier);
        if (!static_cast<bool>(player_controller_->call("get_fly_mode"))) {
            player_controller_->call("set_fly_mode", true);
            add_message(String("Flight enabled (speed: ") + String::num(multiplier, 1) +
                            String("x)"),
                        detail::color_success(), detail::no_spot(), String());
        } else {
            add_message(String("Fly speed set to ") + String::num(multiplier, 1) +
                            String("x (was ") + String::num(old_speed / kBaseFlySpeed, 1) +
                            String("x)"),
                        detail::color_success(), detail::no_spot(), String());
        }
        return;
    }
    const bool flying = static_cast<bool>(player_controller_->call("get_fly_mode"));
    player_controller_->call("set_fly_mode", !flying);
    add_message(flying ? String("Flight disabled") : String("Flight enabled"),
                detail::color_success(), detail::no_spot(), String());
}

void Chat::command_summon(const PackedStringArray& parts) {
    if (parts.size() < 2) {
        add_message("Usage: /summon <mob> [amount]", detail::color_error(), detail::no_spot(),
                    String());
        return;
    }
    const String mob = String(parts[1]).to_lower();
    const char* tool_name = nullptr;
    for (const auto& entry : detail::kMobs) {
        if (mob == String(entry.name)) {
            tool_name = entry.tool;
            break;
        }
    }
    if (tool_name == nullptr) {
        add_message(String("Unknown mob: ") + String(parts[1]) + String(" (try: ") + mob_list() +
                        String(")"),
                    detail::color_error(), detail::no_spot(), String());
        return;
    }
    int64_t amount = 1;
    if (parts.size() >= 3) {
        amount = static_cast<int64_t>(String(parts[2]).to_float());
        if (amount <= 0) {
            add_message("Amount must be at least 1.", detail::color_error(), detail::no_spot(),
                        String());
            return;
        }
    }
    amount = std::min<int64_t>(amount, detail::kSummonMax);
    Node* loader = tool_loader();
    if (loader == nullptr) {
        add_message("Nothing to summon with: the tool loader is not up.", detail::color_error(),
                    detail::no_spot(), String());
        return;
    }
    Node* tool = Object::cast_to<Node>(loader->call("open_tool", String(tool_name)));
    if (tool == nullptr || !tool->has_method("spawn_many")) {
        add_message(String("This build cannot summon a ") + mob + String("."),
                    detail::color_error(), detail::no_spot(), String());
        return;
    }
    const int64_t made = static_cast<int64_t>(
        tool->call("spawn_many", static_cast<int32_t>(amount), mob));
    if (made <= 0) {
        add_message(String("No room around you for a ") + mob + String("."),
                    detail::color_error(), detail::no_spot(), String());
    } else if (made < amount) {
        add_message(String("Summoned ") + String::num_int64(made) + String(" ") + mob +
                        String(" (") + String::num_int64(amount - made) +
                        String(" had nowhere to stand)"),
                    detail::color_success(), detail::no_spot(), String());
    } else {
        add_message(String("Summoned ") + String::num_int64(made) + String(" ") + mob,
                    detail::color_success(), detail::no_spot(), String());
    }
}

void Chat::command_clearmobs() {
    // The crowd's own group: the spawn tool puts every body it builds in it, so this is the
    // list a summon adds to and no mob's node path has to be known here. Each body leaves
    // its batch slot on `_exit_tree`, which is where the crowd drops it.
    const TypedArray<Node> mobs = get_tree()->get_nodes_in_group("goblin");
    if (mobs.is_empty()) {
        add_message("No mobs to clear.", detail::color_system(), detail::no_spot(), String());
        return;
    }
    for (int i = 0; i < mobs.size(); ++i) {
        Node* mob = Object::cast_to<Node>(mobs[i]);
        if (mob != nullptr) {
            mob->queue_free();
        }
    }
    add_message(String("Cleared ") + String::num_int64(mobs.size()) + String(" mob") +
                    (mobs.size() == 1 ? String() : String("s")),
                detail::color_success(), detail::no_spot(), String());
}

void Chat::command_spikes(const PackedStringArray& parts) {
    Node* existing = get_tree()->get_root()->get_node_or_null("SpikeLogger");
    bool want_on = existing == nullptr;
    if (parts.size() >= 2) {
        want_on = String(parts[1]) == "on";
    }
    if (want_on && existing == nullptr) {
        SpikeLogger* logger = memnew(SpikeLogger);
        logger->set_name("SpikeLogger");
        get_tree()->get_root()->add_child(logger);
        add_message("Spike logging on. Run /spikes off to stop and see the summary.",
                    detail::color_success(), detail::no_spot(), String());
    } else if (!want_on && existing != nullptr) {
        add_message(static_cast<String>(existing->call("summary")), detail::color_success(),
                    detail::no_spot(), String());
        existing->queue_free();
    } else {
        add_message(String("Spike logging is already ") + (want_on ? String("on") : String("off")) +
                        String("."),
                    detail::color_system(), detail::no_spot(), String());
    }
}
