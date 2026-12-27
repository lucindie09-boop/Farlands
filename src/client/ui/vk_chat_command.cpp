// The chat's command half: `ChatBox::run_command` and the /help list, split from
// vk_chat.cpp at the line cap. The box's own state and input stay there; this file only
// answers a submitted line.

#include "src/client/ui/vk_chat.hpp"

#include "core/item_registry.hpp"
#include "core/block_table.hpp"
#include "src/client/ui/vk_chat_world.hpp"

#include "ui/chat_command.hpp"

#include <string>
#include <utility>

namespace vk1::detail {

namespace {

// The commands V1 can run, in the order /help lists them. The game's own list is longer;
// the entries it has and V1 does not answer would only ever say "no such command", so
// they are left out rather than listed and refused.
const char* const kCommands[] = {"/help",   "/give",   "/tp",     "/up",      "/coords",
                                "/fly",    "/time",   "/locatebiome", "/summon",
                                "/clearmobs", "/genstats", "/spikes", "/texturepack",
                                "/paste", "/squish", "/testicons", "/clearchat",
                                "/clearinv", "/version"};

} // namespace

void ChatBox::run_command(const std::string& line, VoxelEngine::Inventory& inventory) {
    namespace command = farlands::ui::chat_command;
    // A hook's answer, in the colour the line deserves: the game prints an unknown biome, an
    // unknown pack and a failed icon write in red, and V1 said all three in success green.
    const auto answer = [this](const std::string& text, ChatMessage::Kind ok) {
        say(text, chat_world::answer_is_failure(text) ? ChatMessage::Kind::kError : ok);
    };
    const command::Command asked = command::parse(line);
    if (asked.kind == command::Kind::kNone) {
        return;
    }
    if (!asked.error.empty()) {
        say(asked.error, ChatMessage::Kind::kError);
        return;
    }
    switch (asked.kind) {
        case command::Kind::kHelp: {
            std::string listed;
            for (const char* name : kCommands) {
                if (!listed.empty()) listed += " ";
                listed += name;
            }
            say(listed, ChatMessage::Kind::kSystem);
            say("/give and /clearinv act on the inventory; /tp, /up, /coords and /fly on "
                "the body; /summon and /clearmobs on the mobs; /time, /locatebiome, "
                "/texturepack, /paste, /genstats, /spikes, /squish and /testicons on the "
                "world.",
                ChatMessage::Kind::kSystem);
            return;
        }
        case command::Kind::kClearChat:
            clear_log();
            return;
        case command::Kind::kVersion:
            say("Farlands V1 -- Vulkan, no Godot", ChatMessage::Kind::kSystem);
            return;
        case command::Kind::kClearInventory:
            inventory.clear();
            say("Inventory cleared.", ChatMessage::Kind::kSuccess);
            return;
        case command::Kind::kGive: {
            VoxelEngine::load_block_table();
            const VoxelEngine::BlockRegistry& blocks = VoxelEngine::BlockRegistry::get_instance();
            VoxelEngine::BlockID block = blocks.get_block_id_by_name(asked.block.c_str());
            // An ITEM name (a tool, a bucket) is not a block: the game's name table is both, so a
            // block-only lookup refused every item name.
            if (block == VoxelEngine::BlockIDs::AIR) {
                block = VoxelEngine::ItemRegistry::get_instance().get_item_id_by_name(
                    asked.block.c_str());
            }
            if (block == VoxelEngine::BlockIDs::AIR) {
                say("No such block: " + asked.block, ChatMessage::Kind::kError);
                return;
            }
            // A hidden block is not a thing to hand out: the data flags them and the game refuses
            // them, so a name that resolves to one is an error and not a gift.
            if (blocks.is_hidden(block)) {
                say("That block is hidden: " + asked.block, ChatMessage::Kind::kError);
                return;
            }
            // The inventory's own rule decides where a stack goes; a full inventory says so.
            if (!inventory.add_block(block, asked.count)) {
                say("The inventory is full.", ChatMessage::Kind::kError);
                return;
            }
            say("Gave " + std::to_string(asked.count) + " " + asked.block,
                ChatMessage::Kind::kSuccess);
            return;
        }
        case command::Kind::kTeleport:
            answer(hooks_ != nullptr && hooks_->teleport
                    ? hooks_->teleport(asked.x, asked.y, asked.z, asked.turn, asked.yaw,
                                       asked.pitch)
                    : std::string("Teleport is not available in this run."),
                ChatMessage::Kind::kSuccess);
            return;
        case command::Kind::kCoords: {
            const ChatAnswer coords_answer = hooks_ != nullptr && hooks_->position
                                                 ? hooks_->position()
                                                 : ChatAnswer{"There is no body to read in this run.",
                                                              ChatLink{}};
            say(coords_answer.text, chat_world::answer_is_failure(coords_answer.text)
                                        ? ChatMessage::Kind::kError
                                        : ChatMessage::Kind::kSystem,
                coords_answer.link);
            return;
        }
        case command::Kind::kFly:
            answer(hooks_ != nullptr && hooks_->fly
                    ? hooks_->fly(asked.speed_given, asked.speed)
                    : std::string("Flight is not available in this run."),
                ChatMessage::Kind::kSuccess);
            return;
        case command::Kind::kSummon:
            answer(hooks_ != nullptr && hooks_->summon
                    ? hooks_->summon(asked.mob, asked.amount)
                    : std::string("Summoning is not available in this run."),
                ChatMessage::Kind::kSuccess);
            return;
        case command::Kind::kUp:
            answer(hooks_ != nullptr && hooks_->up
                    ? hooks_->up(asked.rise)
                    : std::string("There is no body to rise in this run."),
                ChatMessage::Kind::kSuccess);
            return;
        case command::Kind::kTime:
            answer(hooks_ != nullptr && hooks_->time
                    ? hooks_->time(asked.time_form, asked.time_speed, asked.time_read,
                                   asked.speed)
                    : std::string("The clock is not available in this run."),
                ChatMessage::Kind::kSuccess);
            return;
        case command::Kind::kLocateBiome: {
            const ChatAnswer found = hooks_ != nullptr && hooks_->locate_biome
                                         ? hooks_->locate_biome(asked.biome)
                                         : ChatAnswer{"The world is not available in this run.",
                                                      ChatLink{}};
            say(found.text, chat_world::answer_is_failure(found.text)
                                   ? ChatMessage::Kind::kError
                                   : ChatMessage::Kind::kSuccess,
                found.link);
            return;
        }
        case command::Kind::kClearMobs:
            answer(hooks_ != nullptr && hooks_->clear_mobs
                    ? hooks_->clear_mobs()
                    : std::string("The mobs are not available in this run."),
                ChatMessage::Kind::kSuccess);
            return;
        case command::Kind::kSquish:
            answer(hooks_ != nullptr && hooks_->squish
                    ? hooks_->squish(asked.squish)
                    : std::string("The world bend is not available in this run."),
                ChatMessage::Kind::kSuccess);
            return;
        case command::Kind::kTestIcons:
            answer(hooks_ != nullptr && hooks_->test_icons
                    ? hooks_->test_icons()
                    : std::string("The icon renderer is not available in this run."),
                ChatMessage::Kind::kSuccess);
            return;
        case command::Kind::kSpikes:
            answer(hooks_ != nullptr && hooks_->spikes
                    ? hooks_->spikes(asked.spikes_on)
                    : std::string("Spike logging is not available in this run."),
                ChatMessage::Kind::kSystem);
            return;
        case command::Kind::kGenStats: {
            if (hooks_ == nullptr || (asked.reset ? !hooks_->genstats_reset : !hooks_->genstats)) {
                say("Generation stats are not available in this run.",
                    ChatMessage::Kind::kError);
                return;
            }
            say(asked.reset ? hooks_->genstats_reset() : hooks_->genstats(),
                ChatMessage::Kind::kSystem);
            return;
        }
        case command::Kind::kTexturePack:
            answer(hooks_ != nullptr && hooks_->texture_pack
                    ? hooks_->texture_pack(asked.clear_pack,
                                           asked.list_pack ? std::string() : asked.pack)
                    : std::string("Texture packs are not available in this run."),
                ChatMessage::Kind::kSuccess);
            return;
        case command::Kind::kPaste: {
            if (hooks_ == nullptr || !hooks_->paste) {
                say("Pasting is not available in this run.", ChatMessage::Kind::kError);
                return;
            }
            PasteAsk ask;
            ask.file = asked.paste_file;
            ask.undo = asked.paste_undo;
            ask.list = asked.paste_list;
            ask.dry_run = asked.paste_dry;
            ask.fluids = asked.paste_fluids;
            ask.air = asked.paste_air;
            ask.keep = asked.paste_keep;
            say(hooks_->paste(ask), ChatMessage::Kind::kSuccess);
            return;
        }
        case command::Kind::kUnknown:
        case command::Kind::kNone:
            break;
    }
    say("Unknown command.", ChatMessage::Kind::kError);
}

} // namespace vk1::detail
