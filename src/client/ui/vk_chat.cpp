#include "src/client/ui/vk_chat.hpp"

#include "core/item_registry.hpp"
#include "src/client/ui/vk_chat_complete.hpp"
#include "src/client/ui/vk_chat_internal.hpp"
#include "src/client/ui/vk_chat_world.hpp"
#include "core/block_table.hpp"

#include "ui/chat_command.hpp"

#include <cstdio>
#include <utility>

namespace vk1::detail {

namespace {

// The window's text callback, with the box it feeds as the window's own callback data.
// V1 opens one window and one HUD, so there is one of these, and no global to hold it.
void chat_text(void* user, uint32_t codepoint) {
    if (user != nullptr) {
        static_cast<ChatBox*>(user)->on_char(codepoint);
    }
}

// One press of the completion cycle (`Chat::perform_tab_cycle`): the stored matches,
// one per press, the word under the caret replaced by the chosen one. Up, Down and Tab all
// step through this list, and it is the list and not a fresh search that they walk, or the
// word a cycle just wrote would match only itself.
void cycle_completion(std::vector<std::string>& matches, int32_t& index, std::string& input,
                      int32_t direction) {
    if (matches.empty() || direction == 0) {
        return;
    }
    const int32_t count = static_cast<int32_t>(matches.size());
    int32_t next = index < 0 ? 0 : (index + direction) % count;
    if (next < 0) next += count;
    index = next;
    const farlands::chat::WordSpan span =
        farlands::chat::word_span(input, static_cast<int32_t>(input.size()));
    input.resize(static_cast<std::size_t>(span.start));
    input += matches[static_cast<std::size_t>(index)];
}

} // namespace

ChatBox::ChatBox() {
    give_names_ = chat_complete_detail::give_pool();
    say("V1 chat. /help lists the commands; anything else is said in the log.",
        ChatMessage::Kind::kSystem);
}

void ChatBox::attach(Window* window) {
    if (attached_ || window == nullptr) {
        return;
    }
    attached_ = true;
    window_ = window;
    window->set_text_callback(chat_text, this);
    // The first line was said before the window existed, so its hold starts here rather
    // than at zero seconds.
    if (last_say_time_ == 0.0) {
        last_say_time_ = window->now();
    }
}

double ChatBox::clock() const { return window_ != nullptr ? window_->now() : 0.0; }

void ChatBox::say(const std::string& text, ChatMessage::Kind kind) {
    say(text, kind, ChatLink{});
}

void ChatBox::say(const std::string& text, ChatMessage::Kind kind, const ChatLink& link) {
    last_say_time_ = clock();
    messages_.push_back(ChatMessage{text, kind, link});
    // The log is the node's bound rather than an unbounded list: a run that talks to
    // itself for an hour should not grow a vector for an hour.
    while (messages_.size() > 100) {
        messages_.erase(messages_.begin());
    }
}

void ChatBox::clear_log() { messages_.clear(); }

void ChatBox::click_copy(const std::string& text) {
    if (window_ != nullptr) {
        window_->set_clipboard(text.c_str());
    }
    say("Copied: " + text, ChatMessage::Kind::kSuccess);
}

void ChatBox::click_spot(float x, float y, float z) {
    // `teleport_to` on the body, then the chat closes: a click ends in gameplay,
    // so the hook's "Teleported to ..." line is not said.
    if (hooks_ != nullptr && hooks_->teleport) {
        (void)hooks_->teleport(static_cast<double>(x), static_cast<double>(y),
                               static_cast<double>(z), false, 0.0, 0.0);
    }
    close();
}

void ChatBox::open() {
    open_ = true;
    drop_completion();
    collapse_selection();
}

void ChatBox::close() {
    open_ = false;
    input_.clear();
    drop_completion();
    collapse_selection();
    repeat_key_ = Key::kKeyCount;
    backspace_next_ = -1.0;
    history_.reset_cursor();
}

void ChatBox::on_char(uint32_t codepoint) {
    if (!open_) {
        return;
    }
    // The font atlas is ASCII 32..126, so anything else has no glyph to draw. Dropping it
    // at the door beats storing a character the log cannot show.
    if (codepoint < 32 || codepoint > 126) {
        return;
    }
    // A selection goes first: typing over it is the replace, the same as every
    // line edit on the desktop.
    erase_selection();
    input_.push_back(static_cast<char>(codepoint));
    drop_completion();
    update_ghost();
}

void ChatBox::history_step(int32_t direction) {
    std::string line;
    if (direction < 0) {
        if (!history_.back(line)) {
            return;
        }
    } else if (!history_.forward(line)) {
        return;
    }
    input_ = line;
    collapse_selection();
    drop_completion();
    update_ghost();
}

void ChatBox::tab_cycle(bool forward) {
    // Any cycle rewrites the word under the caret, so a selection cannot survive it.
    collapse_selection();
    // `Chat::perform_tab_cycle` (`chat_complete.cpp:235-310`), word for word: the caret
    // is the line's end here, so the word under it is the last one.
    const farlands::chat::WordSpan span =
        farlands::chat::word_span(input_, static_cast<int32_t>(input_.size()));
    const std::string prefix(farlands::chat::prefix_before(input_, span));
    const std::string word(farlands::chat::word_at(input_, span));
    // A hint position (an empty word behind a command): the cycle OPENS by inserting
    // the position's first candidate, and the list it made is kept for the presses
    // after it. This was the missing half that made Tab look dead: the first press
    // wrote the match, and the next rebuilt the pool against the finished word, which
    // matched only itself.
    if (word.empty() && !prefix.empty()) {
        std::vector<std::string> matches = farlands::chat::candidates(
            word, fill_tab_candidates(prefix, word, give_names_));
        if (matches.empty()) {
            return;
        }
        matches_ = std::move(matches);
        match_index_ = 0;
        input_ += matches_[0];
        ghost_.clear();
        return;
    }
    if (matches_.empty()) {
        matches_ = farlands::chat::candidates(word,
                                              fill_tab_candidates(prefix, word, give_names_));
        if (matches_.empty()) {
            return;
        }
        match_index_ = 0;
    }
    // Ghost text showing: the press accepts it and keeps the list for the next one --
    // without this step the first Tab's ghost and the second Tab's step never met.
    if (!ghost_.empty()) {
        input_ += ghost_;
        ghost_.clear();
        return;
    }
    // No ghost: step the stored list, replacing the word at its start.
    cycle_completion(matches_, match_index_, input_, forward ? 1 : -1);
    update_ghost();
}

bool ChatBox::selection_active() const {
    return sel_begin_ != std::string::npos && sel_begin_ < input_.size();
}

void ChatBox::collapse_selection() { sel_begin_ = std::string::npos; }

bool ChatBox::erase_selection() {
    if (!selection_active()) {
        return false;
    }
    input_.resize(sel_begin_);
    collapse_selection();
    return true;
}

void ChatBox::copy_selection() {
    if (!selection_active() || window_ == nullptr) {
        return;
    }
    // The selection runs to the line's end, so the tail IS the selection.
    window_->set_clipboard(input_.c_str() + sel_begin_);
}

void ChatBox::paste_clipboard() {
    if (window_ == nullptr) {
        return;
    }
    const std::string clip = window_->get_clipboard();
    // The font atlas is ASCII 32..126, the same door on_char keeps: clipboard text
    // outside it would store characters the log cannot draw. The cap keeps a
    // clipboard-sized paste from turning one frame's text_width into the frame.
    std::string clean;
    clean.reserve(clip.size());
    for (const char ch : clip) {
        if (ch < 32 || ch > 126) {
            continue;
        }
        if (input_.size() + clean.size() >= 1024) {
            break;
        }
        clean.push_back(ch);
    }
    if (clean.empty()) {
        return;
    }
    erase_selection();
    input_ += clean;
    drop_completion();
    update_ghost();
}

void ChatBox::delete_backward() {
    // A selection goes as one piece before a single character is touched.
    if (erase_selection()) {
        return;
    }
    const bool word = window_ != nullptr && window_->key_down(Key::kLeftControl);
    if (!word) {
        if (!input_.empty()) {
            input_.pop_back();
        }
        return;
    }
    // Ctrl+Backspace is the text line's word delete: the trailing room and the
    // word before it go together, so "/give oak  |" loses "oak  " not just the
    // spaces. A word is the run up to the previous word, and "/" starts a
    // word: the word after it goes, the "/" stays, so "/help" becomes "/".
    std::size_t end = input_.size();
    while (end > 0 && input_[end - 1] == ' ') {
        --end;
    }
    std::size_t start = end;
    while (start > 0 && input_[start - 1] != ' ') {
        --start;
    }
    // A leading "/" belongs to the start of the command, not to the word after it.
    if (start == 0 && end > 1 && input_[0] == '/') {
        start = 1;
    }
    input_.resize(start);
}

namespace {
// The held-key delay between two completions (`kTabCycleDelay`).
constexpr double kCycleDelay = 0.1875;
// Backspace's held-key cadence, the LineEdit's own: a half-second before the first
// repeat, then the OS's quick rate behind it.
constexpr double kBackspaceDelay = 0.5;
constexpr double kBackspaceInterval = 1.0 / 30.0;
} // namespace

void ChatBox::tick(double now) {
    if (!open_ || window_ == nullptr) {
        return;
    }
    if (repeat_key_ != Key::kKeyCount) {
        // Released, or nothing to cycle: the hold ends here. A cycle needs matches
        // (`chat.cpp:173-185`).
        if (!window_->key_down(repeat_key_) || matches_.empty()) {
            repeat_key_ = Key::kKeyCount;
        } else {
            while (now >= repeat_next_) {
                tab_cycle(true);
                repeat_next_ += kCycleDelay;
            }
        }
    }
    // A held Backspace repeats the way the LineEdit's does: the press edge deleted once
    // already, and from the delay on each interval deletes again -- Control still deciding
    // character-or-word at the moment of the repeat, not of the press.
    if (backspace_next_ >= 0.0) {
        if (!window_->key_down(Key::kBackspace)) {
            backspace_next_ = -1.0;
        } else {
            while (now >= backspace_next_) {
                delete_backward();
                drop_completion();
                update_ghost();
                backspace_next_ += kBackspaceInterval;
            }
            // A stall must not replay a second of deletes at once.
            if (backspace_next_ < now - 1.0) {
                backspace_next_ = now + kBackspaceInterval;
            }
        }
    }
}

void ChatBox::on_key(Key key, bool pressed) {
    if (!pressed) {
        return;
    }
    // Any other key ends a held cycle: only Tab and Up repeat.
    if (key != Key::kTab && key != Key::kUp) {
        repeat_key_ = Key::kKeyCount;
    }
    // The clipboard four, Control held (`chat_line.hpp`'s editing set). The letter
    // keys reach here as key presses, not text: GLFW's char callback reports
    // Ctrl+letter as a control codepoint the ASCII door drops anyway.
    if (window_ != nullptr && window_->key_down(Key::kLeftControl)) {
        if (key == Key::kA) {
            if (!input_.empty()) {
                sel_begin_ = 0;
            }
            return;
        }
        if (key == Key::kC) {
            copy_selection();
            return;
        }
        if (key == Key::kX) {
            copy_selection();
            if (erase_selection()) {
                drop_completion();
                update_ghost();
            }
            return;
        }
        if (key == Key::kV) {
            paste_clipboard();
            return;
        }
    }
    if (key == Key::kEscape) {
        close();
        return;
    }
    if (key == Key::kEnter || key == Key::kKeypadEnter) {
        submit_requested_ = true;
        return;
    }
    if (key == Key::kBackspace) {
        delete_backward();
        drop_completion();
        update_ghost();
        // The hold's repeat arms here; `tick` walks it while the key stays down.
        backspace_next_ = clock() + kBackspaceDelay;
        return;
    }
    if (key == Key::kTab) {
        tab_cycle(true);
        // The first match is on screen already; a held key walks the rest.
        repeat_key_ = Key::kTab;
        repeat_next_ = clock() + kCycleDelay;
        return;
    }
    // The rule (`chat.cpp:244-262`): with completions up, Up and Down are the cycle
    // keys; with none, they are the sent-line history.
    if (key == Key::kUp) {
        if (!matches_.empty()) {
            tab_cycle(true);
            repeat_key_ = Key::kUp;
            repeat_next_ = clock() + kCycleDelay;
        } else {
            history_step(-1);
        }
    } else if (key == Key::kDown) {
        if (!matches_.empty()) {
            tab_cycle(false);
        } else {
            history_step(1);
        }
    }
}

void ChatBox::drop_completion() {
    matches_.clear();
    match_index_ = -1;
    ghost_.clear();
}

std::string ChatBox::param_hint() const {
    const farlands::chat::WordSpan span =
        farlands::chat::word_span(input_, static_cast<int32_t>(input_.size()));
    if (span.length != 0 || span.start == 0) {
        return std::string();
    }
    const std::string prefix(farlands::chat::prefix_before(input_, span));
    std::vector<std::string> parts = farlands::chat::split_words(prefix);
    if (parts.empty()) {
        return std::string();
    }
    parts.front() = farlands::chat::to_lower(parts.front());
    return fill_param_hint(parts);
}

void ChatBox::update_ghost() {
    ghost_.clear();
    if (!open_ || input_.empty()) {
        return;
    }
    const farlands::chat::WordSpan span =
        farlands::chat::word_span(input_, static_cast<int32_t>(input_.size()));
    const std::string prefix(farlands::chat::prefix_before(input_, span));
    const std::string word(farlands::chat::word_at(input_, span));
    // A list already being cycled shows the current match's remainder, so Tab, Up and Down
    // move the ghost through the list.
    if (!matches_.empty() && match_index_ >= 0 &&
        static_cast<std::size_t>(match_index_) < matches_.size()) {
        const std::string& current = matches_[static_cast<std::size_t>(match_index_)];
        ghost_ = current.size() > word.size() ? current.substr(word.size()) : std::string();
        return;
    }
    // Otherwise a fresh search: a parameter hint at a command's argument position, or the
    // first match's remainder. A Tab accepts that match without starting the list.
    if (word.empty() && !prefix.empty()) {
        std::vector<std::string> parts = farlands::chat::split_words(prefix);
        if (!parts.empty()) {
            parts.front() = farlands::chat::to_lower(parts.front());
            ghost_ = fill_param_hint(parts);
        }
        return;
    }
    const std::vector<std::string> matches =
        farlands::chat::candidates(word, fill_tab_candidates(prefix, word, give_names_));
    if (!matches.empty() && matches.front().size() > word.size()) {
        ghost_ = matches.front().substr(word.size());
    }
}

bool ChatBox::take_submit() {
    const bool asked = submit_requested_;
    submit_requested_ = false;
    return asked;
}

void ChatBox::submit(VoxelEngine::Inventory& inventory) {
    const std::string text = farlands::chat::trim(input_);
    if (text.empty()) {
        close();
        return;
    }
    history_.add(text);
    if (farlands::chat::is_command(text)) {
        run_command(text, inventory);
    } else {
        say(text, ChatMessage::Kind::kPlayer);
    }
    close();
}

} // namespace vk1::detail
