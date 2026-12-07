#ifndef FARLANDS_GODOT_BINDINGS_DEBUG_SCREEN_HPP
#define FARLANDS_GODOT_BINDINGS_DEBUG_SCREEN_HPP

#include "godot_bindings/debug_screen_internal.hpp"

#include <godot_cpp/classes/canvas_item.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/v_box_container.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/rid.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <cstdint>
#include <unordered_map>
#include <vector>

class DebugTickMarker;

// The F3 screen, native. Replaces the F3 script.
//
// GENERAL is how the game is running, PERFORMANCE is what this process is spending on the frame,
// and SPECS is what the machine is; P swaps all three for the engine's own performance report.
// Session state only, like the chunk borders: a debug readout is not a setting.
//
// Everything the screen reads from the world is read the way the script read it -- by node path,
// `get` and `call`, with the same property and method names -- because the nodes it reads are
// what they were: `ChunkManager` (`day_time`, `render_distance`, `get_biome_at`,
// `get_performance_report`, `get_process_clock`), the native `MobCrowd` and `MobLights`, each
// `body_batch`, and the `SystemStats` object this extension registers.
class DebugScreen : public godot::Control {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(DebugScreen, godot::Control)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    DebugScreen() = default;

    static void _bind_methods();

    void _ready() override;
    void _process(double delta) override;
    void _unhandled_input(const godot::Ref<godot::InputEvent>& event) override;

    // Toggle from code as well as from the key (a probe drives this).
    void set_open(bool on);
    [[nodiscard]] bool is_open() const { return open_; }
    [[nodiscard]] bool is_report_open() const { return report_open_; }
    // Show or hide the report, which is its own page of the screen.
    void set_report_open(bool on);

    // Probe surface: one frame of the screen (a native `_process` is not callable by name), and
    // the VRAM row's own formatter, which is pinned on its two figures alone.
    void step(double delta) { _process(delta); }
    void refresh() { refresh_readout(); }
    [[nodiscard]] godot::String vram_reading(double used_mb, double total_mb) const;

private:
    // The HUD's shared scale, read from the `UIScale` autoload.
    [[nodiscard]] double ui_scale();

    // Sections: the two columns, their labels, and the SPECS lines read once.
    void build_sections();
    godot::VBoxContainer* make_column();
    void add_section(godot::VBoxContainer* column, godot::Label* heading, godot::Label* body);
    [[nodiscard]] godot::Label* make_heading(const godot::String& text, bool right_aligned);
    [[nodiscard]] godot::Label* make_body(bool right_aligned);
    [[nodiscard]] godot::Label* make_label(bool right_aligned);
    [[nodiscard]] std::vector<godot::Label*> all_labels() const;
    void apply_scale();
    void warm_stats();
    [[nodiscard]] godot::Ref<godot::RefCounted> create_stats();
    void build_specs_lines();

    // GENERAL and PERFORMANCE, recomposed once per tick.
    void refresh_readout();
    [[nodiscard]] godot::String clock_line();
    [[nodiscard]] godot::String speed_line_for(const godot::Vector3& at);
    [[nodiscard]] godot::String usage_line(const godot::String& prefix, const char* method);
    [[nodiscard]] godot::String format_memory();
    [[nodiscard]] godot::String entities_line();
    [[nodiscard]] godot::String render_line();
    [[nodiscard]] godot::String format_vram();
    void update_biome(const godot::Vector3& at);

    // The one-second window: the frame rate, the frame time and the two time rows.
    void sample_frame_costs();
    void close_window();

    // The physics tick's bracket.
    void set_tick_clock(bool on);
    void sample_tick();

    // The engine's report page.
    [[nodiscard]] godot::String call_report();
    void refresh_report();
    [[nodiscard]] godot::String mob_block();
    void layout_report();
    void fill_report(int32_t font_size, int32_t columns);
    [[nodiscard]] std::vector<debug_screen::ReportRun> report_runs(
        const godot::PackedStringArray& lines, int32_t from, int32_t to);
    [[nodiscard]] static godot::String report_section_title(const godot::String& line);
    [[nodiscard]] static godot::String mirror_report_line(const godot::String& line);
    int32_t report_part(int32_t column, int32_t part, const godot::String& text, bool heading,
                        int32_t font_size, int32_t outline, bool restyled);
    void hide_report_parts(int32_t column, int32_t from = 0);
    [[nodiscard]] static std::vector<int32_t> report_column_starts(
        const godot::PackedStringArray& lines, int32_t columns);
    [[nodiscard]] static bool is_report_section(const godot::String& line);
    [[nodiscard]] bool report_fits(const godot::Vector2& usable, int32_t columns, double gap);

    // The crowd's rows: its frame, its bodies, its torch gather, its sleep policy.
    void ensure_profiling(bool on);
    [[nodiscard]] godot::String goblin_line();
    [[nodiscard]] godot::String goblin_split_line();
    [[nodiscard]] godot::String asleep_line();
    [[nodiscard]] godot::Node* resolve_mob_crowd();
    [[nodiscard]] std::vector<godot::Node*> resolve_batches();
    [[nodiscard]] int32_t batch_bodies();
    [[nodiscard]] godot::String crowd_reading();
    [[nodiscard]] godot::String process_reading();
    [[nodiscard]] godot::String sleep_reading();
    [[nodiscard]] godot::String lights_reading();
    [[nodiscard]] godot::Node* resolve_mob_lights();

    godot::VBoxContainer* left_column_ = nullptr;
    godot::VBoxContainer* right_column_ = nullptr;
    godot::Label* general_heading_ = nullptr;
    godot::Label* general_body_ = nullptr;
    godot::Label* performance_heading_ = nullptr;
    godot::Label* performance_body_ = nullptr;
    godot::Label* specs_heading_ = nullptr;
    godot::Label* specs_body_ = nullptr;
    // The report's own page: one column per edge, each a stack of reused labels.
    std::vector<godot::VBoxContainer*> report_columns_;
    std::vector<std::vector<godot::Label*>> report_parts_;
    godot::String report_text_;
    bool report_open_ = false;
    double report_timer_ = 0.0;
    double report_build_ms_ = -1.0;
    double report_build_max_ms_ = 0.0;
    // The font/column pairing the last layout search settled on: the search is a dozen fills and
    // measurements of the whole page and the panel runs it every 2 s.
    int32_t report_font_size_ = 0;
    int32_t report_fit_columns_ = 0;
    godot::Vector2 report_fit_size_ = godot::Vector2();
    int32_t report_applied_font_ = 0;

    // The native CPU/GPU sampler, or null on a build without the binding.
    godot::Ref<godot::RefCounted> stats_;

    godot::String cpu_line_;
    godot::String gpu_line_;
    godot::String ram_line_;
    godot::String version_line_;

    godot::String fps_line_;
    godot::String frame_line_;
    godot::String memory_line_ = godot::String("Mem: -");
    godot::String vram_line_ = godot::String("VRAM: -");
    godot::String cpu_time_line_ = godot::String("CPU time: -");
    godot::String gpu_time_line_ = godot::String("GPU time: -");
    int64_t cpu_total_us_ = 0;
    int64_t cpu_count_ = 0;
    bool cpu_clock_seeded_ = false;
    double cpu_ms_total_ = 0.0;
    int32_t cpu_samples_ = 0;
    godot::RID viewport_rid_;
    double gpu_measured_ms_total_ = 0.0;
    int32_t gpu_measured_samples_ = 0;

    godot::Vector3 speed_from_;
    int64_t speed_from_usec_ = 0;
    bool speed_measured_ = false;
    godot::String biome_line_ = godot::String("Biome: -");
    int32_t biome_x_ = 2147483647;
    int32_t biome_z_ = 2147483647;

    godot::String crowd_line_ = godot::String("  Mob draw:     -");
    godot::Node* mob_crowd_ = nullptr;
    std::unordered_map<int64_t, godot::Dictionary> crowd_prev_;
    bool crowd_seeded_ = false;
    godot::String process_line_ = godot::String("  Mob update:   -");
    int64_t process_total_us_ = 0;
    int64_t process_count_ = 0;
    bool process_seeded_ = false;
    godot::String lights_line_ = godot::String("  Mob lights:   -");
    godot::String sleep_line_ = godot::String("  Sleep policy: -");
    int64_t sleep_total_us_ = 0;
    int64_t sleep_frames_ = 0;
    bool sleep_seeded_ = false;
    int64_t lights_total_us_ = 0;
    int64_t lights_push_us_ = 0;
    int64_t lights_frames_ = 0;
    bool lights_seeded_ = false;
    godot::Node* mob_lights_ = nullptr;
    godot::String physics_line_ = godot::String("Physics time: -");
    DebugTickMarker* tick_clock_ = nullptr;
    DebugTickMarker* tick_end_ = nullptr;
    double tick_window_ = 0.0;
    double tick_ms_ = -1.0;

    godot::Node3D* player_ = nullptr;
    godot::Node* chunk_manager_ = nullptr;
    // The HUD's shared scale, cached: the screen reads it every frame and the autoload does not
    // move.
    godot::Node* ui_scale_node_ = nullptr;
    godot::CanvasItem* fps_counter_ = nullptr;
    bool fps_counter_was_visible_ = true;

    bool open_ = false;
    int32_t frames_ = 0;
    double window_ = 0.0;
    double frame_ms_total_ = 0.0;
    int32_t fps_ = 0;
    double readout_timer_ = 0.0;
    double last_scale_ = -1.0;
};

#endif // FARLANDS_GODOT_BINDINGS_DEBUG_SCREEN_HPP
