#include "tools/vk/vk_chat.hpp"

#include "tools/vk/vk_blocks.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace vk1::detail {

namespace {

// The window's text callback, with the box it feeds as the window's own callback data.
// V1 opens one window and one HUD, so there is one of these, and no global to hold it.
void chat_text(void* user, uint32_t codepoint) {
    if (user != nullptr) {
        static_cast<ChatBox*>(user)->on_char(codepoint);
    }
}

// The commands V1 can run, in the order /help lists them. The game's own list is longer;
// the entries it has and V1 does not answer would only ever say "no such command", so
// they are left out rather than listed and refused.
const char* const kCommands[] = {"/help", "/clearchat", "/clearinv", "/version", "/give"};

constexpr int32_t kMaxGive = 64;

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
        return static_cast<char>((c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c);
    });
    return text;
}

} // namespace

ChatBox::ChatBox() {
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
    last_say_time_ = clock();
    messages_.push_back(ChatMessage{std::move(text), kind});
    // The log is the node's bound rather than an unbounded list: a run that talks to
    // itself for an hour should not grow a vector for an hour.
    while (messages_.size() > 100) {
        messages_.erase(messages_.begin());
    }
}

void ChatBox::clear_log() { messages_.clear(); }

void ChatBox::open() {
    open_ = true;
    matches_.clear();
    match_index_ = -1;
}

void ChatBox::close() {
    open_ = false;
    input_.clear();
    matches_.clear();
    match_index_ = -1;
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
    matches_.clear();
    match_index_ = -1;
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
    matches_.clear();
    match_index_ = -1;
}

void ChatBox::complete() {
    const farlands::chat::WordSpan span =
        farlands::chat::word_span(input_, static_cast<int32_t>(input_.size()));
    const std::string prefix(farlands::chat::prefix_before(input_, span));
    const std::string word(farlands::chat::word_at(input_, span));
    // The command list completes on an empty line or after the slash; the arguments of
    // every command are names V1 holds no list of.
    std::vector<std::string> pool;
    if (prefix.empty() || prefix == "/") {
        for (const char* command : kCommands) {
            pool.emplace_back(command);
        }
    }
    if (!pool.empty()) {
        matches_ = farlands::chat::candidates(word, pool);
    }
    if (matches_.empty()) {
        return;
    }
    match_index_ = (match_index_ + 1) % static_cast<int32_t>(matches_.size());
    input_.resize(static_cast<std::size_t>(span.start));
    input_ += matches_[static_cast<std::size_t>(match_index_)];
}

void ChatBox::on_key(Key key, bool pressed) {
    if (!pressed) {
        return;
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
        matches_.clear();
        match_index_ = -1;
        return;
    }
    if (key == Key::kTab) {
        complete();
        return;
    }
    if (key == Key::kUp) {
        history_step(-1);
    } else if (key == Key::kDown) {
        history_step(1);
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
        run_command(farlands::chat::split_words(text), inventory);
    } else {
        say(text, ChatMessage::Kind::kPlayer);
    }
    close();
}

void ChatBox::run_command(const std::vector<std::string>& words,
                          VoxelEngine::Inventory& inventory) {
    if (words.empty()) {
        return;
    }
    const std::string head = lower(words.front());
    if (head == "/help") {
        std::string listed;
        for (const char* command : kCommands) {
            if (!listed.empty()) listed += " ";
            listed += command;
        }
        say(listed, ChatMessage::Kind::kSystem);
        say("/give <block> <count> and /clearinv act on the hotbar and the pack.",
            ChatMessage::Kind::kSystem);
        return;
    }
    if (head == "/clearchat") {
        clear_log();
        return;
    }
    if (head == "/version") {
        say("Farlands V1 -- Vulkan, no Godot", ChatMessage::Kind::kSystem);
        return;
    }
    if (head == "/clearinv") {
        inventory.clear();
        say("Inventory cleared.", ChatMessage::Kind::kSuccess);
        return;
    }
    if (head == "/give") {
        if (words.size() < 2) {
            say("/give <block> <count>", ChatMessage::Kind::kError);
            return;
        }
        load_block_table();
        const VoxelEngine::BlockID block =
            VoxelEngine::BlockRegistry::get_instance().get_block_id_by_name(words[1].c_str());
        if (block == VoxelEngine::BlockIDs::AIR) {
            say("No such block: " + words[1], ChatMessage::Kind::kError);
            return;
        }
        const int32_t count = words.size() > 2 ? std::atoi(words[2].c_str()) : 1;
        if (count <= 0 || count > kMaxGive) {
            say("Count must be 1 to 64.", ChatMessage::Kind::kError);
            return;
        }
        // The inventory's own rule decides where a stack goes; a full inventory says so.
        if (!inventory.add_block(block, count)) {
            say("The inventory is full.", ChatMessage::Kind::kError);
            return;
        }
        say("Gave " + std::to_string(count) + " " + words[1], ChatMessage::Kind::kSuccess);
        return;
    }
    say("No such command: " + head, ChatMessage::Kind::kError);
}

} // namespace vk1::detail
