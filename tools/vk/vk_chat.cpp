#include "tools/vk/vk_chat.hpp"

#include "core/item_registry.hpp"
#include "tools/vk/vk_chat_complete.hpp"
#include "tools/vk/vk_chat_internal.hpp"
#include "tools/vk/vk_chat_world.hpp"
#include "tools/vk/vk_blocks.hpp"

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

// One press of the game's completion cycle (`Chat::perform_tab_cycle`): the stored matches,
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

void ChatBox::say(std::string text, ChatMessage::Kind kind) {
    say(std::move(text), kind, ChatLink{});
}

void ChatBox::say(std::string text, ChatMessage::Kind kind, ChatLink link) {
    last_say_time_ = clock();
    messages_.push_back(ChatMessage{std::move(text), kind, std::move(link)});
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
    // `teleport_to` on the body, then the chat closes: the game's click ends in gameplay,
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
}

void ChatBox::close() {
    open_ = false;
    input_.clear();
    drop_completion();
    repeat_key_ = Key::kKeyCount;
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
    drop_completion();
    update_ghost();
}

void ChatBox::complete() {
    const farlands::chat::WordSpan span =
        farlands::chat::word_span(input_, static_cast<int32_t>(input_.size()));
    const std::string prefix(farlands::chat::prefix_before(input_, span));
    const std::string word(farlands::chat::word_at(input_, span));
    // The pool is the game's own (`chat_complete.cpp::tab_candidates`): the commands on an
    // empty line, and behind a command the names each one takes. A word with no list
    // behind it leaves the pool empty, so Up and Down go back to the history.
    const std::vector<std::string> pool = fill_tab_candidates(prefix, word, give_names_);
    matches_.clear();
    match_index_ = -1;
    ghost_.clear();
    if (pool.empty()) {
        return;
    }
    matches_ = farlands::chat::candidates(word, pool);
    if (matches_.empty()) {
        return;
    }
    cycle_completion(matches_, match_index_, input_, 1);
    update_ghost();
}

namespace {
// The game's own held-key delay between two completions (`kTabCycleDelay`).
constexpr double kCycleDelay = 0.1875;
} // namespace

void ChatBox::tick(double now) {
    if (!open_ || repeat_key_ == Key::kKeyCount) {
        return;
    }
    // Released, or nothing to cycle: the hold ends here. A cycle needs matches, which is the
    // game's own condition (`chat.cpp:173-185`).
    if (window_ == nullptr || !window_->key_down(repeat_key_) || matches_.empty()) {
        repeat_key_ = Key::kKeyCount;
        return;
    }
    while (now >= repeat_next_) {
        cycle_completion(matches_, match_index_, input_, 1);
        repeat_next_ += kCycleDelay;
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
    if (key == Key::kEscape) {
        close();
        return;
    }
    if (key == Key::kEnter || key == Key::kKeypadEnter) {
        submit_requested_ = true;
        return;
    }
    if (key == Key::kBackspace) {
        if (!input_.empty()) {
            input_.pop_back();
        }
        drop_completion();
        update_ghost();
        return;
    }
    if (key == Key::kTab) {
        complete();
        // The first match is on screen already; a held key walks the rest.
        repeat_key_ = Key::kTab;
        repeat_next_ = clock() + kCycleDelay;
        return;
    }
    // The game's rule (`chat.cpp:244-262`): with completions up, Up and Down are the cycle
    // keys; with none, they are the sent-line history.
    if (key == Key::kUp) {
        if (!matches_.empty()) {
            cycle_completion(matches_, match_index_, input_, 1);
            repeat_key_ = Key::kUp;
            repeat_next_ = clock() + kCycleDelay;
        } else {
            history_step(-1);
        }
    } else if (key == Key::kDown) {
        if (!matches_.empty()) {
            cycle_completion(matches_, match_index_, input_, -1);
            update_ghost();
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
