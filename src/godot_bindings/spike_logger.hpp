#ifndef FARLANDS_GODOT_BINDINGS_SPIKE_LOGGER_HPP
#define FARLANDS_GODOT_BINDINGS_SPIKE_LOGGER_HPP

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/variant/string.hpp>

#include <cstdint>
#include <vector>

// The frame-spike logger, native. Replaces the spike logger script.
//
// Toggled by `/spikes`; off by default and costs nothing while off (the node is freed). A frame is
// a spike when it takes more than 1.6x the running median AND at least 1 ms more; each one writes
// a line to `user://spikes.log` with what could explain it, and `/spikes off` writes a summary.
class SpikeLogger : public godot::Node {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(SpikeLogger, godot::Node)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    SpikeLogger() = default;

    static void _bind_methods();

    void _ready() override;
    void _exit_tree() override;
    void _process(double delta) override;

    // The summary `/spikes off` shows and appends to the log.
    [[nodiscard]] godot::String summary();

private:
    void write_line(const godot::String& line);

    std::vector<float> times_;
    double median_ = 0.0;
    int64_t frame_ = 0;
    int64_t last_usec_ = 0;
    double last_spike_sec_ = -1.0;
    double start_sec_ = 0.0;
    int64_t last_phys_ = 0;
    int64_t last_solves_ = 0;
    int64_t last_solve_usec_ = 0;
    double last_mem_ = 0.0;
    double last_objs_ = 0.0;
    std::vector<double> gaps_;
    int32_t spikes_ = 0;
    godot::Ref<godot::FileAccess> file_;
    godot::Node* crowd_ = nullptr;
    bool crowd_was_profiling_ = false;
};

#endif // FARLANDS_GODOT_BINDINGS_SPIKE_LOGGER_HPP
