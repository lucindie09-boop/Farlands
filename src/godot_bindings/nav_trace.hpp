#ifndef FARLANDS_GODOT_BINDINGS_NAV_TRACE_HPP
#define FARLANDS_GODOT_BINDINGS_NAV_TRACE_HPP

#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <cstdint>
#include <vector>

// The session's pathfinding trace: every plan a goblin asked for, what came back, and once a
// second where the player and every goblin were while it happened. Written out when the game
// closes.
//
// Ported from scripts/nav_trace.gd, which was deleted once the port was proven. A route is
// invisible: a goblin three blocks under its target, one that walks the long way round, and one
// whose plan came back truncated look identical in the world and are three different causes -- only
// the plan says which. So the asks and the answers are recorded with their own numbers (found,
// truncated, the cell the route ENDS on, expansions, milliseconds and the search's own error), and
// the world is sampled so the numbers can be read against two positions.
//
// Nothing here changes what the game does. A line is string formatting, sampling is a 1 Hz roll on
// the frame clock, both lists are capped, and the file is written once, at the end. It is one node
// for the whole session, a child of the root named `NavTrace`, installed by the first goblin to
// wake.
class NavTrace : public godot::Node {
    GDCLASS(NavTrace, godot::Node)

public:
    // Where the session's trace lands. A fixed name, overwritten every session: the last run is the
    // one that is there, and the last run is the one a report is about.
    static constexpr const char* kTracePath = "user://nav_trace.txt";
    // A headless session is a probe, and a probe writes its own file: the probes run in this same
    // user directory, so a run of them after a test overwrote the very trace the test was being
    // read from.
    static constexpr const char* kTracePathHeadless = "user://nav_trace_probe.txt";
    // Lines kept per list. A line is one event or one sample, and an hour of play is 3600 samples.
    static constexpr int32_t kMaxLines = 4000;
    static constexpr double kSampleSeconds = 1.0;
    // Goblins written into ONE sample line: the nearest to the player.
    static constexpr int32_t kSampleGoblins = 16;
    static constexpr int32_t kConsoleTail = 40;
    static constexpr int32_t kConsoleSamples = 6;
    // How far above and below the feet the player's column map looks.
    static constexpr int32_t kPlayerScanUp = 6;
    static constexpr int32_t kPlayerScanDown = 8;
    static constexpr int32_t kMaxPlayerLines = 800;
    // How far the player has to move, in blocks, before another step line is worth writing.
    static constexpr double kPlayerStep = 0.2;
    // How often a STILL player's 3x3 is re-read, in seconds: the map is only needed to notice a
    // block changing under a still player, and a quarter of a second late is all that needs.
    static constexpr double kStillSampleSeconds = 0.25;
    // Cells of a route spelled out in full before the rest is a count.
    static constexpr int32_t kPathCellsShown = 6;

    NavTrace() = default;
    ~NavTrace() override = default;

    static void _bind_methods();

    // Claims the session's recorder. Answers false when one already exists, so the caller installs
    // nothing. Several goblins spawn on one frame and only the first may install one.
    static bool claim();
    // Test builds only: a probe that builds a recorder to check its lines must not write over the
    // real session's trace.
    static void set_muted(bool muted);
    [[nodiscard]] static bool is_muted();
    // The same flag as an instance property, so a probe holding a recorder can mute it without
    // naming the class.
    void set_muted_property(bool muted) { set_muted(muted); }
    [[nodiscard]] bool get_muted() const { return is_muted(); }

    void _ready() override;
    void _process(double delta) override;
    void _exit_tree() override;

    // One event, stamped with the seconds since the trace started.
    void add_line(const godot::String& text);
    // A route given up on, by the reason the walker gave. The event line already says when; this
    // says how often, which is the number a session is judged by.
    void note_drop(const godot::String& reason);
    // A plan going out, tagged with the job id so the ask and the answer can be read together even
    // with other plans in flight.
    void plan_asked(int32_t job, const godot::String& role, const godot::Vector3& from,
                    const godot::Vector3& to, int32_t expansions, double max_ms);
    // The plan coming back: found, truncated (a budget ran out) or failed (nowhere to go).
    void plan_answered(int32_t job, const godot::String& role, const godot::Dictionary& result);
    // The player's movement, step by step, with the blocks around his feet. `delta` is optional
    // because the trace probe drives this by hand, one call at a time.
    void track_player(double delta = 0.0);
    // The 3x3 of column tops around a FEET position, as one readable grid.
    [[nodiscard]] godot::String column_map(const godot::Vector3& at);

    [[nodiscard]] godot::Array get_events() const;
    [[nodiscard]] godot::Array get_samples() const;
    [[nodiscard]] godot::Array get_player_lines() const;
    [[nodiscard]] godot::Dictionary get_drops() const;
    [[nodiscard]] int32_t get_plans() const { return plans_; }
    [[nodiscard]] int32_t get_found() const { return found_; }
    [[nodiscard]] int32_t get_truncated() const { return truncated_; }
    [[nodiscard]] int32_t get_failed() const { return failed_; }

private:
    void sample();
    void write_trace();
    [[nodiscard]] godot::Array build_provenance() const;
    [[nodiscard]] godot::String path_text(const godot::PackedVector3Array& nodes) const;
    void append_line(std::vector<godot::String>& lines, const godot::String& text);
    [[nodiscard]] double now() const;
    [[nodiscard]] godot::Node3D* player();
    [[nodiscard]] godot::Node* world();

    std::vector<godot::String> events_;
    std::vector<godot::String> samples_;
    std::vector<godot::String> player_lines_;
    godot::Vector3 last_player_at_;
    // Whether a step line has been written yet: the first one says `step=first`.
    bool has_last_at_ = false;
    godot::String last_player_map_;
    // Seconds until a still player's map may be re-read (see kStillSampleSeconds).
    double still_timer_ = 0.0;
    // The player's node, cached by instance ID: the lookup walks the scene's children by name and
    // this runs every frame of every session with a goblin in it. A scene rebuild frees the node
    // while this binding lives on, and `cached_node.hpp` is what makes that a miss rather than a
    // use-after-free.
    uint64_t player_id_ = 0;
    // The world, found once: `/root/Main/ChunkManager`, the node every goblin reads as well.
    uint64_t world_id_ = 0;
    // Why routes were dropped, counted by the goblin's own reason word.
    godot::Dictionary drops_;
    int32_t plans_ = 0;
    int32_t found_ = 0;
    int32_t truncated_ = 0;
    int32_t failed_ = 0;
    int64_t start_ms_ = 0;
    double next_sample_ = 0.0;
};

#endif // FARLANDS_GODOT_BINDINGS_NAV_TRACE_HPP
