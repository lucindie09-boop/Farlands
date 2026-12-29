#ifndef FARLANDS_VK_CHAT_HPP
#define FARLANDS_VK_CHAT_HPP

#include "core/inventory.hpp"
#include "src/client/base/vk_window.hpp"
#include "ui/chat_command.hpp"
#include "ui/chat_line.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace vk1::detail {

class Hud;

// What a click on a log line can do: a per-message `spot`/`copy` pair. A spot teleports
// the body there and closes the chat; a copy string goes to the clipboard and stays open.
// A message with neither is plain text.
struct ChatLink {
    bool has_spot = false;
    float spot_x = 0.0f;
    float spot_y = 0.0f;
    float spot_z = 0.0f;
    std::string copy;
};

// One line of the log: what it says and which of the chat's four voices said it, in the
// same four colours the node's `chat_detail::color_*` helpers give.
struct ChatMessage {
    enum class Kind : uint8_t { kSystem, kPlayer, kError, kSuccess };
    std::string text;
    Kind kind = Kind::kSystem;
    ChatLink link;
};

// What a command answers when its line carries a link as well as words: `/coords` copies
// its `/tp` line, `/locatebiome` teleports to the spot it found.
struct ChatAnswer {
    std::string text;
    ChatLink link;
};

// What `/paste` asked for, as the box hands it over. The driver builds the plan's options
// from the four flags; the box only knows their names.
struct PasteAsk {
    std::string file;
    bool undo = false;
    bool list = false;
    bool dry_run = false;
    bool fluids = false;
    bool air = false;
    bool keep = false;
};

// What a command may ask the driver to do. Eleven commands touch the body,
// the mobs, the world or the clock, which no chat box owns, so the driver fills these and
// the box only prints the answer (`vk_chat_world.hpp` formats the lines). Each returns the
// line to log; a null function answers "not available in this run", which is what a
// headless run should say rather than pretending.
struct ChatHooks {
    // Degrees and blocks, as `/tp` takes them; `turn` is false when no facing was given.
    std::function<std::string(double x, double y, double z, bool turn, double yaw,
                              double pitch)> teleport;
    // The `/coords` line: "You are at /tp ... - click to copy", its copy the bare `/tp`.
    std::function<ChatAnswer()> position;
    // `speed_given` separates the toggle from the multiplier.
    std::function<std::string(bool speed_given, double speed)> fly;
    std::function<std::string(const std::string& mob, int32_t amount)> summon;
    // The world's commands, one hook each: the chat knows their words, not the world.
    std::function<std::string()> genstats;
    std::function<std::string()> genstats_reset;
    // A found biome answers with its spot, so the line is a teleport link.
    std::function<ChatAnswer(const std::string& biome)> locate_biome;
    // `clear` is `/texturepack off`; an empty `pack` with clear false means "list them".
    std::function<std::string(bool clear, const std::string& pack)> texture_pack;
    std::function<std::string()> clear_mobs;
    // `/spikes [on|off]`: the spike logger's own switch, and the summary it answers with on off.
    std::function<std::string(bool on)> spikes;
    // `/time set <form>` when `speed` is false; `/time speed` when it is, and
    // `read_only` when the line carried no multiplier.
    std::function<std::string(const std::string& form, bool speed, bool read_only,
                              double multiplier)> time;
    std::function<std::string(double rise)> up;
    // `/paste`: the file with its flags, or the undo and list forms. Null in a run with no world.
    std::function<std::string(const PasteAsk& ask)> paste;
    // `/squish [0..1]`: the world bend's amount, and the line that says what it is now.
    std::function<std::string(double amount)> squish;
    // `/testicons`: every block's icon written to `user://icons/`, and the count.
    std::function<std::string()> test_icons;
};

// The chat box: the log, the input line, its history and the slash commands V1 can act
// on. The line logic -- the word under the caret, the completion pool, history as a
// cursor into the past -- is `ui/chat_line.hpp`, the same header the native Chat node
// asks, so Tab, Up and Down behave as they do in the game. The arguments are
// `ui/chat_command.hpp`'s parse, so the wording of a refusal is not written twice.
//
// The commands are V1's own subset: a Godot command reaches a node through `call()`, and
// V1 has no scene tree. What it can do is what touches state V1 owns -- the log, the
// inventory, the build -- and `/help` lists exactly those.
class ChatBox {
public:
    ChatBox();

    [[nodiscard]] bool is_open() const { return open_; }
    [[nodiscard]] const std::vector<ChatMessage>& messages() const { return messages_; }
    [[nodiscard]] const std::string& input() const { return input_; }
    // The inline ghost text: what a Tab would add at the caret. Empty when there is nothing
    // to show; cleared by Tab, Enter, Escape, close and every edit to the line (the edit
    // recomputes it straight away).
    [[nodiscard]] const std::string& ghost() const { return ghost_; }
    // The input selection's start, or npos when nothing is selected. The caret is always the
    // line's end, so a selection is the tail [selection_begin(), input().size()); the HUD
    // draws it as a highlight and Ctrl+C copies exactly that span.
    [[nodiscard]] std::size_t selection_begin() const { return sel_begin_; }
    // The parameter hint: `set <when> | speed [multiplier]` after `/time `, `<block>` after
    // `/give `, and so on. Empty when the position has no hint.
    [[nodiscard]] std::string param_hint() const;
    // When the last line was said, on the window's clock: the HUD keeps a closed log on
    // screen for a few seconds after it, the way the node's chat fades one out.
    [[nodiscard]] double last_say_time() const { return last_say_time_; }

    void open();
    void close();
    void say(const std::string& text, ChatMessage::Kind kind);
    // `say` with the line's link attached, for the two commands whose answers carry one.
    void say(const std::string& text, ChatMessage::Kind kind, const ChatLink& link);
    void clear_log();

    // `chat_draw.cpp::_gui_input` / `copy_line`: the HUD hit-tests its recorded rects and
    // hands the link here. A copy goes to the window's clipboard and logs "Copied: ..."; a
    // spot teleports through the hooks and closes the chat, with no line said.
    void click_copy(const std::string& text);
    void click_spot(float x, float y, float z);

    // The window's character callback lands here: one codepoint, as the window reports it.
    void on_char(uint32_t codepoint);
    // The keys the box takes while it is open. `pressed` is true on the press edge.
    void on_key(Key key, bool pressed);
    // A held Tab or Up cycles by itself, one match per 0.1875 seconds (`kTabCycleDelay`,
    // `chat_internal.hpp:23`). The HUD calls this every frame with its clock.
    void tick(double now);
    // True once, on the frame Enter was pressed, so the HUD can hand the line over with
    // the inventory in reach (only the owner of the inventory can run /give).
    [[nodiscard]] bool take_submit();

    // Run what is in the input line, or say it. A command runs; anything else is the
    // player speaking. The box closes either way, as the node's own chat does.
    void submit(VoxelEngine::Inventory& inventory);

    // The hooks a driver fills, or null while none is installed. The pointer is kept, not
    // copied: the frame loop owns one for the whole run.
    void set_hooks(const ChatHooks* hooks) { hooks_ = hooks; }

    // The character callback is one per window, so the box registers itself: V1 opens
    // exactly one window, and the HUD calls this the first time it sees it. It also
    // takes the window as the box's clock, which is what `last_say_time` is measured on.
    void attach(Window* window);

private:
    void run_command(const std::string& line, VoxelEngine::Inventory& inventory);
    // `chat_complete.cpp::perform_tab_cycle`: Tab, Up and Down all step this one cycle --
    // the stored match list, the ghost accept, the hint-position insert.
    void tab_cycle(bool forward);
    // One Backspace: a character, or with Control held the word to the left of it --
    // the LineEdit's own ctrl+backspace.
    void delete_backward();
    // The selection's three moves: `selection_active` asks, `collapse_selection` drops it
    // without touching the line, and `erase_selection` removes the span and drops it. The
    // last answers whether there was one, so an edit path can tell "deleted the selection"
    // from "deleted a character".
    [[nodiscard]] bool selection_active() const;
    void collapse_selection();
    bool erase_selection();
    // The clipboard commands (`on_key`'s Ctrl branch): A selects the line, C copies the
    // selection, X cuts it, V pastes the clipboard's text over it.
    void copy_selection();
    void paste_clipboard();
    // `chat_complete.cpp::update_ghost_text`: recompute `ghost_` after any change to the line.
    void update_ghost();
    // Clears the candidates, the cycle position and the ghost (any edit to the line).
    void drop_completion();
    void history_step(int32_t direction);
    // Seconds on the window's clock, or zero before the window is attached.
    [[nodiscard]] double clock() const;

    Window* window_ = nullptr;
    const ChatHooks* hooks_ = nullptr;
    bool open_ = false;
    bool attached_ = false;
    bool submit_requested_ = false;
    double last_say_time_ = 0.0;
    std::string input_;
    std::vector<ChatMessage> messages_;
    farlands::chat::History history_;
    // The candidates a Tab cycle is walking, and where it is in them.
    std::vector<std::string> matches_;
    int32_t match_index_ = -1;
    // The cycle key being held, and when it cycles next. kKeyCount is no key held.
    Key repeat_key_ = Key::kKeyCount;
    double repeat_next_ = 0.0;
    // Backspace's own repeat: the press edge deletes once, and a hold deletes on the
    // LineEdit's cadence from here. Negative is not repeating.
    double backspace_next_ = -1.0;
    // The inline ghost text the HUD draws after the caret.
    std::string ghost_;
    // The selection's start offset into `input_`; npos when nothing is selected. Always a
    // tail selection: the caret has no left-of-end position in this box.
    std::size_t sel_begin_ = std::string::npos;
    // The /give pool: visible block names, then item names.
    std::vector<std::string> give_names_;
};

// `vk_chat_complete.cpp`: the candidate pool for a line (`chat_complete.cpp::tab_candidates`).
// Command names on an empty line, and the five argument tables behind them. `blocks`
// is the /give pool in order (visible block names, then item names); the prefix
// test is case-sensitive. Shared so a headless run can ask without a window.
[[nodiscard]] std::vector<std::string> fill_tab_candidates(const std::string& prefix,
                                                           const std::string& word,
                                                           const std::vector<std::string>& blocks);
// The parameter hint for a command line's parts (`chat_complete.cpp::get_command_param_hint`).
[[nodiscard]] std::string fill_param_hint(const std::vector<std::string>& parts);
} // namespace vk1::detail

#endif // FARLANDS_VK_CHAT_HPP
