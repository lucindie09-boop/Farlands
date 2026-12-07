#ifndef FARLANDS_GODOT_BINDINGS_CHAT_HPP
#define FARLANDS_GODOT_BINDINGS_CHAT_HPP

#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/line_edit.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

// The chat box, native. Replaces the chat script.
//
// It is three things in one node, and the script was one file for the same reason: the
// line buffer and its eight panels, the parser behind every slash command, and the
// input box over both. The port is split by those responsibilities — chat.cpp (bindings,
// lifecycle, input routing), chat_complete.cpp (the ghost text, Tab cycling and history),
// chat_draw.cpp (the log and its clickable lines), chat_commands.cpp (the commands that
// move the player), chat_commands_world.cpp (the ones that move the world),
// chat_commands_genstats.cpp (/genstats, which is a page of numbers by itself) and
// chat_biome.cpp (/locatebiome's walk on a worker thread).
//
// Everything the script reached through the scene tree is still reached that way —
// `get_node_or_null` plus `call()` — because the world's own API is the contract, and a
// node that is not there is a message in the log rather than a crash.
class Chat : public godot::Control {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS generates operator=
    GDCLASS(Chat, godot::Control)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    Chat();
    ~Chat() override;

    static void _bind_methods();

    void _ready() override;
    void _exit_tree() override;
    void _process(double delta) override;
    void _input(const godot::Ref<godot::InputEvent>& event) override;
    void _draw() override;
    void _gui_input(const godot::Ref<godot::InputEvent>& event) override;

    // The log, one entry per line: {text, color, spot, copy}. `spot` is where a click sends
    // the player (Vector3.INF for a plain line); `copy` is what a click puts on the
    // clipboard instead. Probes read this array, so it is the live one, not a copy.
    godot::Array get_messages() const { return messages_; }
    void set_messages(const godot::Array& messages) { messages_ = messages; }
    bool get_is_open() const { return is_open_; }
    void set_is_open(bool open) { is_open_ = open; }
    // The player the commands act on, and the one /locatebiome's probe compares against.
    godot::Node* get_player_controller() const { return player_controller_; }
    void set_player_controller(godot::Node* player) { player_controller_ = player; }
    int32_t get_search_radius() const { return search_radius_; }
    godot::Array get_click_spots() const { return click_spots_; }
    godot::Array get_copy_spots() const { return copy_spots_; }

    // One line of chat. `spot` makes it a link; `copy` makes it clickable-to-copy.
    void add_message(const godot::String& text, const godot::Color& color,
                     const godot::Vector3& spot, const godot::String& copy);

    // A whole command, as the input box submits it, leading slash included.
    void run_command(const godot::String& raw);
    // Put a line on the clipboard and say so: one place the click and a probe both call.
    void copy_line(const godot::String& text);

    void open_chat(const godot::String& initial_text);
    void close_chat();
    void scroll_chat(int32_t direction);

    void on_text_changed(const godot::String& new_text);
    void on_text_submitted(const godot::String& text);

private:
    void apply_input_layout();
    void update_ghost_text();
    void reset_completion();
    void perform_tab_cycle(bool forward);
    godot::Array tab_candidates(const godot::String& prefix, const godot::String& word) const;
    godot::String get_command_param_hint(const godot::String& cmd,
                                         const godot::PackedStringArray& parts) const;
    void history_back();
    void history_forward();

    double chat_scale() const;
    double chat_total_height() const;
    double chat_max_scroll() const;
    godot::String fmt_count(int64_t n) const;
    godot::String pct(int64_t part, int64_t whole) const;
    godot::String fmt_speed(double value) const;
    int32_t clock_minutes(const godot::String& text) const;
    godot::String time_forms() const;
    godot::String resolve_paste_path(const godot::String& file_name) const;
    godot::PackedStringArray list_schematic_files() const;
    void refresh_icon_ui();

    void poll_pending_paste();
    void start_biome_search(godot::Node* chunk_manager, const godot::String& biome_name,
                            int32_t cx, int32_t cz, int32_t radius);
    void poll_biome_search();
    void report_biome_search(const godot::Dictionary& result, const godot::String& biome_name,
                             int32_t radius);
    void replace_announcement(const godot::String& text, const godot::Color& color,
                              const godot::Vector3& spot);
    void stop_biome_search();

    godot::Node* chunk_manager() const;
    godot::Node* tool_loader() const;

    void command_help();
    void command_give(const godot::PackedStringArray& parts);
    void command_tp(const godot::PackedStringArray& parts);
    void command_coords();
    void command_up(const godot::PackedStringArray& parts);
    void command_fly(const godot::PackedStringArray& parts);
    void command_time(const godot::PackedStringArray& parts);
    void command_locate_biome(const godot::PackedStringArray& parts);
    void command_summon(const godot::PackedStringArray& parts);
    void command_clearmobs();
    void command_spikes(const godot::PackedStringArray& parts);
    void command_paste(const godot::PackedStringArray& parts);
    void command_squish(const godot::PackedStringArray& parts);
    void command_genstats(const godot::PackedStringArray& parts);
    void command_texturepack(const godot::PackedStringArray& parts);
    void command_version();
    void command_testicons();

    godot::Node* player_controller_ = nullptr;
    godot::LineEdit* input_edit_ = nullptr;
    godot::Label* ghost_label_ = nullptr;
    godot::Ref<godot::Font> font_;
    // The build-file lookup is still GDScript (schematic_files.gd), shared with the wand's
    // menu; this holds the Script and calls resolve()/list() on it.
    godot::Ref<godot::Script> schematic_files_;

    godot::Array messages_;
    // Where each clickable line was drawn last, in this Control's coordinates.
    godot::Array click_spots_;
    godot::Array copy_spots_;
    double scroll_offset_ = 0.0;

    std::vector<godot::String> history_;
    int32_t history_index_ = -1;

    godot::Array completion_matches_;
    int32_t completion_index_ = -1;
    bool completing_ = false;
    godot::String ghost_text_;
    double pulse_time_ = 0.0;
    int32_t completion_word_start_ = -1;
    godot::String completion_original_word_;
    bool tab_held_ = false;
    double tab_hold_time_ = 0.0;
    bool up_held_ = false;
    double up_hold_time_ = 0.0;

    bool is_open_ = false;

    // /locatebiome: one search at a time, off the frame. The walk only reads its own
    // generator, so a std::thread is enough and nothing here touches the scene tree from it.
    std::thread search_worker_;
    std::atomic<bool> search_running_{false};
    std::mutex search_mutex_;
    godot::Ref<godot::RefCounted> search_;
    godot::Dictionary search_result_;
    godot::String search_name_;
    int32_t search_radius_ = 0;
    uint64_t search_started_usec_ = 0;
    // The line the search announced itself with, which its answer replaces.
    godot::String search_line_;
};

#endif // FARLANDS_GODOT_BINDINGS_CHAT_HPP
