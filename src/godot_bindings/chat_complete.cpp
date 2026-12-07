// The input box's other half: the inline ghost text, Tab (and held Up) cycling through the
// candidates, the parameter hints a half-typed command shows, and the history behind the
// arrow keys. Kept as the script had it — a completion is accepted, then cycled, and the
// word it was started from is remembered so the cycle cannot drift.

#include "godot_bindings/chat.hpp"

#include "godot_bindings/block_textures.hpp"
#include "godot_bindings/chat_internal.hpp"

#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

using namespace godot;
namespace detail = chat_detail;

void Chat::on_text_changed(const String& new_text) {
    // Accepting a completion writes the text back, which arrives here: that write must not
    // reset the list the cycle is walking.
    if (completing_) {
        update_ghost_text();
        return;
    }
    reset_completion();
    update_ghost_text();
    (void)new_text;
}

void Chat::on_text_submitted(const String& text) {
    const String trimmed = text.strip_edges();
    if (input_edit_ != nullptr) {
        input_edit_->clear();
    }
    if (trimmed.is_empty()) {
        close_chat();
        return;
    }
    history_.push_back(trimmed);
    if (history_.size() > static_cast<size_t>(detail::kHistorySize)) {
        history_.erase(history_.begin());
    }
    history_index_ = -1;
    if (trimmed.begins_with("/")) {
        run_command(trimmed);
    } else {
        add_message(trimmed, detail::color_player(), detail::no_spot(), String());
    }
    close_chat();
}

void Chat::history_back() {
    if (history_.empty()) {
        return;
    }
    history_index_ = std::min(history_index_ + 1, static_cast<int32_t>(history_.size()) - 1);
    const String text = history_[history_.size() - 1 - static_cast<size_t>(history_index_)];
    if (input_edit_ != nullptr) {
        input_edit_->set_text(text);
        input_edit_->set_caret_column(text.length());
    }
}

void Chat::history_forward() {
    if (history_index_ < 0) {
        return;
    }
    --history_index_;
    if (history_index_ < 0) {
        if (input_edit_ != nullptr) {
            input_edit_->set_text(String());
        }
        return;
    }
    const String text = history_[history_.size() - 1 - static_cast<size_t>(history_index_)];
    if (input_edit_ != nullptr) {
        input_edit_->set_text(text);
        input_edit_->set_caret_column(text.length());
    }
}

void Chat::reset_completion() {
    completion_matches_.clear();
    completion_index_ = -1;
    completion_word_start_ = -1;
    completion_original_word_ = String();
    tab_held_ = false;
    tab_hold_time_ = 0.0;
    up_held_ = false;
    up_hold_time_ = 0.0;
    ghost_text_ = String();
    if (ghost_label_ != nullptr) {
        ghost_label_->set_text(String());
        ghost_label_->hide();
    }
}

void Chat::update_ghost_text() {
    if (!is_open_ || input_edit_ == nullptr) {
        return;
    }
    const String text = input_edit_->get_text();
    const int32_t caret = input_edit_->get_caret_column();
    const int32_t word_start =
        caret > 0 ? static_cast<int32_t>(text.rfind(" ", caret - 1)) + 1 : 0;
    const String word = text.substr(word_start, caret - word_start);
    const String prefix = text.substr(0, word_start);

    if (text.is_empty()) {
        ghost_text_ = String();
        ghost_label_->set_text(String());
        ghost_label_->hide();
        return;
    }

    // Position the ghost label right after the caret, measured with the same font the
    // LineEdit draws with.
    const int32_t font_size = static_cast<int32_t>(detail::kInputFontSize * chat_scale());
    const String text_before_caret = text.substr(0, caret);
    const double text_width =
        font_->get_string_size(text_before_caret, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x;
    ghost_label_->set_position(Vector2(
        (detail::kHMargin * chat_scale()) + detail::kTextContentMarginLeft + text_width,
        input_edit_->get_position().y + detail::kTextContentMarginTop));

    // A word that is empty under a command is an argument position: show what fits there.
    if (word.is_empty() && !prefix.is_empty()) {
        const PackedStringArray parts = prefix.split(" ", false);
        if (parts.size() > 0) {
            const String param_hint = get_command_param_hint(String(parts[0]).to_lower(), parts);
            if (!param_hint.is_empty()) {
                ghost_text_ = param_hint;
                ghost_label_->set_text(ghost_text_);
                ghost_label_->show();
                return;
            }
        }
    }

    if (!completion_matches_.is_empty()) {
        // The list is already being cycled: show the current match's remainder.
        const String current = static_cast<String>(completion_matches_[completion_index_]);
        if (current.length() > word.length()) {
            ghost_text_ = current.substr(word.length());
            ghost_label_->set_text(ghost_text_);
            ghost_label_->show();
        } else {
            ghost_text_ = String();
            ghost_label_->set_text(String());
            ghost_label_->hide();
        }
        return;
    }

    const Array matches = tab_candidates(prefix, word);
    if (matches.is_empty()) {
        ghost_text_ = String();
        ghost_label_->set_text(String());
        ghost_label_->hide();
        return;
    }
    completion_matches_ = matches;
    completion_index_ = 0;
    completion_word_start_ = word_start;
    completion_original_word_ = word;
    const String first = static_cast<String>(completion_matches_[0]);
    if (first.length() > word.length()) {
        ghost_text_ = first.substr(word.length());
        ghost_label_->set_text(ghost_text_);
        ghost_label_->show();
    } else {
        ghost_text_ = String();
        ghost_label_->set_text(String());
        ghost_label_->hide();
    }
}

Array Chat::tab_candidates(const String& prefix, const String& word) const {
    Array out;
    if (prefix.is_empty()) {
        for (const char* command : detail::kCommands) {
            const String candidate(command);
            if (candidate.begins_with(word)) {
                out.push_back(candidate);
            }
        }
        return out;
    }
    const PackedStringArray parts = prefix.split(" ", false);
    const String head = parts.size() >= 1 ? String(parts[0]).to_lower() : String();
    if (parts.size() == 1 && head == "/give") {
        const PackedStringArray blocks = BlockTextures::get_block_names();
        for (int i = 0; i < blocks.size(); ++i) {
            if (String(blocks[i]).begins_with(word)) {
                out.push_back(blocks[i]);
            }
        }
    } else if (parts.size() == 1 && head == "/locatebiome") {
        for (const char* biome : detail::kBiomeNames) {
            if (String(biome).begins_with(word)) {
                out.push_back(String(biome));
            }
        }
    } else if (parts.size() == 1 && head == "/summon") {
        for (const auto& mob : detail::kMobs) {
            if (String(mob.name).begins_with(word)) {
                out.push_back(String(mob.name));
            }
        }
    } else if (parts.size() == 1 && head == "/time") {
        for (const char* verb : detail::kTimeVerbs) {
            if (String(verb).begins_with(word)) {
                out.push_back(String(verb));
            }
        }
    } else if (parts.size() == 2 && head == "/time" &&
               String(parts[1]).to_lower() == "set") {
        for (const auto& when : detail::kTimeOfDay) {
            if (String(when.name).begins_with(word)) {
                out.push_back(String(when.name));
            }
        }
    } else if (parts.size() >= 1 && head == "/paste" && parts.size() > 1) {
        for (const char* keyword : detail::kPasteKeywords) {
            if (String(keyword).begins_with(word)) {
                out.push_back(String(keyword));
            }
        }
    }
    // Every other argument position has a hint rather than candidates.
    return out;
}

void Chat::perform_tab_cycle(bool forward) {
    if (input_edit_ == nullptr) {
        return;
    }
    const String text = input_edit_->get_text();
    const int32_t caret = input_edit_->get_caret_column();
    const int32_t word_start =
        caret > 0 ? static_cast<int32_t>(text.rfind(" ", caret - 1)) + 1 : 0;
    const String word = text.substr(word_start, caret - word_start);
    const String prefix = text.substr(0, word_start);

    // A hint position (no word to complete): start the cycle by inserting its first match.
    if (word.is_empty() && !prefix.is_empty()) {
        const Array param_matches = tab_candidates(prefix, word);
        if (!param_matches.is_empty()) {
            completion_matches_ = param_matches;
            completion_index_ = 0;
            completion_word_start_ = word_start;
            completion_original_word_ = word;
            const String first = static_cast<String>(completion_matches_[0]);
            completing_ = true;
            input_edit_->set_text(text + first);
            input_edit_->set_caret_column(word_start + first.length());
            completing_ = false;
            ghost_text_ = String();
            ghost_label_->set_text(String());
            ghost_label_->hide();
        }
        return;
    }

    Array matches = completion_matches_;
    if (matches.is_empty()) {
        matches = tab_candidates(prefix, word);
        if (matches.is_empty()) {
            return;
        }
        completion_matches_ = matches;
        completion_index_ = 0;
        completion_word_start_ = word_start;
        completion_original_word_ = word;
    }

    // Ghost text showing: accept it (complete the word) and keep the list for cycling.
    if (!ghost_text_.is_empty()) {
        completing_ = true;
        input_edit_->set_text(text + ghost_text_ + text.substr(caret));
        input_edit_->set_caret_column(caret + ghost_text_.length());
        completing_ = false;
        ghost_text_ = String();
        ghost_label_->set_text(String());
        ghost_label_->hide();
        return;
    }

    // No ghost text: step through the matches, replacing whatever sits at the word's start.
    const int32_t count = static_cast<int32_t>(matches.size());
    if (forward) {
        completion_index_ = (completion_index_ + 1) % count;
    } else {
        completion_index_ = (completion_index_ - 1 + count) % count;
    }
    const String completion = static_cast<String>(completion_matches_[completion_index_]);
    int32_t current_word_end = static_cast<int32_t>(text.find(" ", word_start));
    if (current_word_end == -1) {
        current_word_end = text.length();
    }
    const String text_after = text.substr(current_word_end);
    const String new_text = prefix + completion + text_after;
    completing_ = true;
    input_edit_->set_text(new_text);
    input_edit_->set_caret_column(completion_word_start_ + completion.length());
    completing_ = false;
    ghost_text_ = String();
    ghost_label_->set_text(String());
    ghost_label_->hide();
}

String Chat::get_command_param_hint(const String& cmd, const PackedStringArray& parts) const {
    const int32_t arg_count = parts.size();
    if (cmd == "/give") {
        return arg_count == 1 ? String("<block>") : (arg_count >= 2 ? String("[count]") : String());
    }
    if (cmd == "/tp") {
        switch (arg_count) {
            case 1:
                return String("<x>");
            case 2:
                return String("<y>");
            case 3:
                return String("<z>");
            case 4:
                return String("[yaw]");
            default:
                return String("[pitch]");
        }
    }
    if (cmd == "/fly") {
        return arg_count == 1 ? String("[speed]") : String();
    }
    if (cmd == "/time") {
        if (arg_count == 1) {
            return String("set <when> | speed [multiplier]");
        }
        const String verb = arg_count >= 2 ? static_cast<String>(parts[1]).to_lower() : String();
        if (arg_count == 2 && verb == "set") {
            return time_forms();
        }
        if (arg_count == 2 && verb == "speed") {
            return String("[multiplier]");
        }
        return String();
    }
    if (cmd == "/locatebiome") {
        return arg_count == 1 ? String("<biome>") : String();
    }
    if (cmd == "/summon") {
        return arg_count == 1 ? String("<mob>") : String("[amount]");
    }
    if (cmd == "/up") {
        return arg_count == 1 ? String("[distance]") : String();
    }
    if (cmd == "/paste") {
        if (arg_count == 1) {
            return String("<file> [fluids] [gaps] [air] [strict] | undo | list");
        }
        return arg_count >= 2 ? String("fluid|gap|air|strict") : String();
    }
    if (cmd == "/texturepack") {
        return arg_count == 1 ? String("<name>") : String();
    }
    if (cmd == "/genstats") {
        return arg_count == 1 ? String("[reset]") : String();
    }
    if (cmd == "/squish") {
        if (arg_count == 1) {
            return String("[on|off|slice <n>|span <n>]");
        }
        return arg_count == 2 ? String("<n>") : String();
    }
    if (cmd == "/spikes") {
        return arg_count == 1 ? String("[on|off]") : String();
    }
    return String();
}

String Chat::time_forms() const {
    String forms("<");
    bool first = true;
    for (const auto& when : detail::kTimeOfDay) {
        if (!first) {
            forms += String("|");
        }
        forms += String(when.name);
        first = false;
    }
    return forms + String("|HH:MM>");
}
