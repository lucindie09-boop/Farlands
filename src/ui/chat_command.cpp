// One chat line's command. See chat_command.hpp for the rule and the wording.

#include "ui/chat_command.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <limits>
#include <vector>

namespace farlands {
namespace ui {
namespace chat_command {

namespace {

// Whitespace-separated words, with the line's ends trimmed. Runs of spaces collapse, which
// is what the game's `split(" ", false)` does too.
std::vector<std::string> words_of(const std::string& line) {
    std::vector<std::string> words;
    std::string word;
    for (const char c : line) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            if (!word.empty()) {
                words.push_back(std::move(word));
                word.clear();
            }
            continue;
        }
        word.push_back(c);
    }
    if (!word.empty()) {
        words.push_back(std::move(word));
    }
    return words;
}

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return text;
}

// A finite decimal number that is the WHOLE token: "3", "-2.5" and "1e3" parse; "3x",
// "" and "nan" do not. The game uses a float cast that quietly turns a typo into 0.
bool number(const std::string& token, double& out) {
    if (token.empty()) {
        return false;
    }
    char* end = nullptr;
    const double value = std::strtod(token.c_str(), &end);
    if (end == token.c_str() || *end != '\0' || !std::isfinite(value)) {
        return false;
    }
    out = value;
    return true;
}

// A whole number in int32 range: "16" and "16.0" pass, "16.5" and "1e99" do not.
bool whole(const std::string& token, int32_t& out) {
    double value = 0.0;
    if (!number(token, value)) {
        return false;
    }
    if (value != std::floor(value)) {
        return false;
    }
    if (value < static_cast<double>(std::numeric_limits<int32_t>::min()) ||
        value > static_cast<double>(std::numeric_limits<int32_t>::max())) {
        return false;
    }
    out = static_cast<int32_t>(value);
    return true;
}

// The command's own name, without the slash and lower case: "/TP" is "/tp".
std::string head_of(const std::string& word) {
    return lower(word.size() > 0 && word[0] == '/' ? word.substr(1) : word);
}

} // namespace

Command parse(const std::string& line) {
    Command command;
    const std::vector<std::string> words = words_of(line);
    if (words.empty() || !(words[0].size() > 0 && words[0][0] == '/')) {
        return command;  // kNone: the player speaking, not a command
    }
    const std::string head = head_of(words[0]);

    if (head == "help") {
        command.kind = Kind::kHelp;
        return command;
    }
    if (head == "clearchat") {
        command.kind = Kind::kClearChat;
        return command;
    }
    if (head == "clearinv") {
        command.kind = Kind::kClearInventory;
        return command;
    }
    if (head == "version") {
        command.kind = Kind::kVersion;
        return command;
    }
    if (head == "coords") {
        command.kind = Kind::kCoords;
        return command;
    }
    if (head == "give") {
        command.kind = Kind::kGive;
        if (words.size() < 2) {
            command.error = "Usage: /give <block> [count]";
            return command;
        }
        command.block = words[1];
        if (words.size() >= 3) {
            int32_t count = 0;
            // Any positive count: the game caps it nowhere, and the inventory's own stacks
            // decide where fifty blocks go.
            if (!whole(words[2], count) || count < 1) {
                command.error = "Count must be a positive number.";
                return command;
            }
            command.count = count;
        }
        return command;
    }
    if (head == "tp") {
        command.kind = Kind::kTeleport;
        if (words.size() < 4) {
            command.error = "Usage: /tp <x> <y> <z> [yaw] [pitch]";
            return command;
        }
        if (!number(words[1], command.x) || !number(words[2], command.y) ||
            !number(words[3], command.z)) {
            command.error = "Invalid coordinates.";
            return command;
        }
        if (words.size() >= 5) {
            command.turn = true;
            if (!number(words[4], command.yaw)) {
                command.error = "Invalid yaw or pitch (degrees).";
                return command;
            }
            if (words.size() >= 6) {
                if (!number(words[5], command.pitch)) {
                    command.error = "Invalid yaw or pitch (degrees).";
                    return command;
                }
                if (std::abs(command.pitch) > 90.0) {
                    command.error = "Pitch is degrees, -90 straight down to 90 straight up.";
                    return command;
                }
            }
        }
        return command;
    }
    if (head == "fly") {
        command.kind = Kind::kFly;
        if (words.size() >= 2) {
            command.speed_given = true;
            if (!number(words[1], command.speed) || command.speed <= 0.0) {
                command.error = "Speed must be a positive number.";
                return command;
            }
        }
        return command;
    }
    if (head == "summon") {
        command.kind = Kind::kSummon;
        if (words.size() < 2) {
            command.error = "Usage: /summon <mob> [amount]";
            return command;
        }
        command.mob = lower(words[1]);
        if (words.size() >= 3) {
            int32_t amount = 0;
            if (!whole(words[2], amount) || amount < 1) {
                command.error = "Amount must be at least 1.";
                return command;
            }
            command.amount = std::min(amount, kSummonMax);
        }
        return command;
    }

    if (head == "up") {
        command.kind = Kind::kUp;
        if (words.size() >= 2) {
            if (!number(words[1], command.rise) || command.rise <= 0.0) {
                command.error = "Distance must be a positive number of blocks.";
                return command;
            }
        }
        return command;
    }
    if (head == "time") {
        command.kind = Kind::kTime;
        if (words.size() < 2) {
            command.error = kTimeUsage;
            return command;
        }
        const std::string verb = lower(words[1]);
        if (verb == "set") {
            if (words.size() < 3) {
                command.error = kTimeUsage;
                return command;
            }
            command.time_form = lower(words[2]);
            if (!is_time_form(command.time_form)) {
                command.error = "Unknown time: " + words[2] +
                                " (dawn, day, noon, dusk, night, midnight)";
            }
            return command;
        }
        if (verb == "speed") {
            command.time_speed = true;
            if (words.size() < 3) {
                command.time_read = true;
                return command;
            }
            if (!number(words[2], command.speed) || command.speed <= 0.0) {
                command.error = "Speed must be a positive number.";
                return command;
            }
            return command;
        }
        command.error = kTimeUsage;
        return command;
    }
    if (head == "locatebiome") {
        command.kind = Kind::kLocateBiome;
        if (words.size() < 2) {
            command.error = "Usage: /locatebiome <biome>";
            return command;
        }
        command.biome = lower(words[1]);
        return command;
    }
    if (head == "clearmobs") {
        command.kind = Kind::kClearMobs;
        return command;
    }
    if (head == "spikes") {
        command.kind = Kind::kSpikes;
        if (words.size() >= 2) {
            const std::string form = lower(words[1]);
            if (words.size() > 2 || (form != "on" && form != "off")) {
                command.error = "Usage: /spikes [on|off]";
                return command;
            }
            command.spikes_on = form == "on";
        }
        return command;
    }
    if (head == "squish") {
        command.kind = Kind::kSquish;
        if (words.size() >= 2) {
            // One number, 0..1: the bend's own slider range. A word that is not a number is a
            // refusal rather than a zero, because a typo must not switch the world flat.
            char* end = nullptr;
            const double amount = std::strtod(words[1].c_str(), &end);
            if (words.size() > 2 || end == nullptr || *end != '\0' || amount < 0.0 ||
                amount > 1.0) {
                command.error = "Usage: /squish [0..1]";
                return command;
            }
            command.squish = amount;
        }
        return command;
    }
    if (head == "testicons") {
        command.kind = Kind::kTestIcons;
        if (words.size() > 1) {
            command.error = "Usage: /testicons";
            return command;
        }
        return command;
    }
    if (head == "genstats") {
        command.kind = Kind::kGenStats;
        if (words.size() >= 2) {
            if (words.size() > 2 || lower(words[1]) != "reset") {
                command.error = "Usage: /genstats [reset]";
                return command;
            }
            command.reset = true;
        }
        return command;
    }
    if (head == "texturepack") {
        command.kind = Kind::kTexturePack;
        if (words.size() < 2) {
            command.list_pack = true;
            return command;
        }
        const std::string name = lower(words[1]);
        if (name == "off" || name == "clear") {
            command.clear_pack = true;
            return command;
        }
        // A pack's folder name keeps its case; only the two keywords are compared low.
        command.pack = words[1];
        return command;
    }

    if (head == "paste") {
        command.kind = Kind::kPaste;
        if (words.size() < 2) {
            command.error =
                "Usage: /paste <file> [fluids] [air] [keep] [dry] | /paste undo | /paste list";
            return command;
        }
        const std::string first = lower(words[1]);
        if (first == "undo" || first == "list") {
            if (words.size() > 2) {
                command.error = first == "undo" ? "Usage: /paste undo" : "Usage: /paste list";
                return command;
            }
            command.paste_undo = first == "undo";
            command.paste_list = first == "list";
            return command;
        }
        // A path keeps its case: the files are named on disk, not by the chat.
        command.paste_file = words[1];
        for (size_t i = 2; i < words.size(); ++i) {
            const std::string flag = lower(words[i]);
            if (flag == "fluids") {
                command.paste_fluids = true;
            } else if (flag == "air") {
                command.paste_air = true;
            } else if (flag == "keep") {
                command.paste_keep = true;
            } else if (flag == "dry") {
                command.paste_dry = true;
            } else {
                command.error = "Unknown /paste flag: " + words[i] +
                                " (fluids, air, keep, dry)";
                return command;
            }
        }
        return command;
    }

    command.kind = Kind::kUnknown;
    command.error = "Unknown command: " + words[0] + " (type /help)";
    return command;
}

bool is_time_form(const std::string& name) {
    for (const char* form : kTimeForms) {
        if (name == form) {
            return true;
        }
    }
    return false;
}

} // namespace chat_command
} // namespace ui
} // namespace farlands
