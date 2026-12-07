// /genstats: what the generation sweep actually spends its per-frame check budget on. The
// numbers come from the engine's own counters as a Dictionary; this file only says them.
// A page of numbers is its own file so a future counter is added where it prints.

#include "godot_bindings/chat.hpp"

#include "godot_bindings/chat_internal.hpp"

#include <godot_cpp/variant/packed_int32_array.hpp>

using namespace godot;
namespace detail = chat_detail;

namespace {

int64_t as_int(const Dictionary& values, const char* key) {
    return static_cast<int64_t>(values.get(key, 0));
}

double as_double(const Dictionary& values, const char* key) {
    return static_cast<double>(values.get(key, 0.0));
}

}  // namespace

void Chat::command_genstats(const PackedStringArray& parts) {
    Node* manager = chunk_manager();
    if (manager == nullptr) {
        add_message("ChunkManager not found.", detail::color_error(), detail::no_spot(),
                    String());
        return;
    }
    if (parts.size() >= 2 && String(parts[1]).to_lower() == "reset") {
        manager->call("reset_generation_stats");
        add_message("Generation counters reset.", detail::color_system(), detail::no_spot(),
                    String());
        return;
    }
    const Dictionary g = manager->call("get_generation_stats");
    const int64_t checks = as_int(g, "checks");
    const int64_t gens = as_int(g, "generations");
    const int64_t frames = as_int(g, "frames");

    add_message(String("gen: ") + fmt_count(frames) + String(" frames, RD ") +
                    String::num_int64(as_int(g, "render_distance")) +
                    String(", sweep list ") + fmt_count(as_int(g, "candidate_offsets")) +
                    String(" chunks over ") + fmt_count(as_int(g, "candidate_columns")) +
                    String(" columns, ") + fmt_count(as_int(g, "cursor_resets")) +
                    String(" cursor resets, ") + fmt_count(as_int(g, "sweeps_completed")) +
                    String(" complete sweeps"),
                detail::color_system(), detail::no_spot(), String());
    add_message(String("  sweep: ") + fmt_count(checks) + String(" checks in ") +
                    fmt_count(as_int(g, "total_ms")) + String(" ms (avg ") +
                    String::num(as_double(g, "avg_ms"), 3) + String(", max ") +
                    String::num(as_double(g, "max_ms"), 3) + String(") -> ") + fmt_count(gens) +
                    String(" generated (") + pct(gens, checks) + String("), ") +
                    fmt_count(as_int(g, "band_pass")) + String(" reached the filter"),
                detail::color_system(), detail::no_spot(), String());

    const int64_t rejected = as_int(g, "reject_loaded") + as_int(g, "reject_above") +
                             as_int(g, "reject_below") + as_int(g, "reject_oob");
    add_message(String("  rejected ") + fmt_count(rejected) + String(" of ") + fmt_count(checks) +
                    String(" (") + pct(rejected, checks) + String("): loaded ") +
                    fmt_count(as_int(g, "reject_loaded")) + String(" (") +
                    pct(as_int(g, "reject_loaded"), checks) + String("), above content ") +
                    fmt_count(as_int(g, "reject_above")) + String(" (") +
                    pct(as_int(g, "reject_above"), checks) + String("), below band ") +
                    fmt_count(as_int(g, "reject_below")) + String(" (") +
                    pct(as_int(g, "reject_below"), checks) + String("), out of bounds ") +
                    fmt_count(as_int(g, "reject_oob")),
                detail::color_system(), detail::no_spot(), String());

    // Candidates the walk passed over WITHOUT spending a check, because the lock-free filter
    // said the chunk is already being generated.
    if (as_int(g, "reject_inflight") > 0) {
        add_message(String("  in flight: ") + fmt_count(as_int(g, "reject_inflight")) +
                        String(" candidates skipped without the lock, so those checks went to "
                               "candidates that were not already on their way"),
                    detail::color_system(), detail::no_spot(), String());
    }
    // Columns whose band was already complete cost nothing: if `skipped` climbs while
    // `checks` stays flat, the walk is no longer re-confirming built terrain.
    add_message(String("  columns: ") + fmt_count(as_int(g, "columns_built")) +
                    String(" found fully built when their band was read, ") +
                    fmt_count(as_int(g, "columns_skipped")) + String(" skipped by the walk"),
                detail::color_system(), detail::no_spot(), String());
    if (as_int(g, "generate_refused") > 0) {
        add_message(String("  ") + fmt_count(as_int(g, "generate_refused")) +
                        String(" passed every filter and were still refused (in flight, or the "
                               "worker queue is full)"),
                    detail::color_system(), detail::no_spot(), String());
    }
    // The chunk-selection priority: a chunk that installed with terrain queued its 4
    // horizontal neighbours, drained before the ring walk through the same filters.
    add_message(String("  chain: ") + fmt_count(as_int(g, "chain_offered")) + String(" offered (") +
                    fmt_count(as_int(g, "chain_seeds")) + String(" seeds), ") +
                    fmt_count(as_int(g, "chain_generations")) + String(" generated, ") +
                    fmt_count(as_int(g, "chain_skipped")) + String(" skipped, ") +
                    fmt_count(as_int(g, "chain_refused")) + String(" refused (vertical: ") +
                    fmt_count(as_int(g, "chain_vertical_offered")) + String(" offered, ") +
                    fmt_count(as_int(g, "chain_vertical_generated")) + String(" generated)"),
                detail::color_system(), detail::no_spot(), String());
    // Two separate costs: building the list is bookkeeping, while reading a column's band is
    // a chunk height range over its lattice — which is why it is spent on a per-frame budget.
    add_message(String("  list rebuilds: ") + fmt_count(as_int(g, "rebuilds")) + String(" in ") +
                    fmt_count(as_int(g, "total_rebuild_ms")) + String(" ms (max ") +
                    String::num(as_double(g, "max_rebuild_ms"), 2) + String("); bands read: ") +
                    fmt_count(as_int(g, "band_reads")) + String(" in ") +
                    fmt_count(as_int(g, "total_band_ms")) + String(" ms (max ") +
                    String::num(as_double(g, "max_band_ms"), 2) + String("/frame)"),
                detail::color_system(), detail::no_spot(), String());
    if (as_double(g, "max_band_ms") > 5.0) {
        add_message(String("  worst band frame read ") + fmt_count(as_int(g, "max_band_columns")) +
                        String(" columns; its slowest single column was ") +
                        String::num(as_double(g, "max_band_column_ms"), 2) +
                        String(" ms (slowest cold bound read ") +
                        String::num(as_double(g, "max_cold_bounds_ms"), 2) + String(" ms)"),
                    detail::color_system(), detail::no_spot(), String());
        add_message(String("  that column spent ") +
                        String::num(as_double(g, "max_band_bounds_ms"), 2) +
                        String(" ms on its bounds read and ") +
                        String::num(as_double(g, "max_band_resident_ms"), 2) +
                        String(" ms on its resident check (slowest single column lock ") +
                        String::num(as_double(g, "max_contains_ms"), 2) + String(" ms)"),
                    detail::color_system(), detail::no_spot(), String());
    }
    const int64_t published = as_int(g, "prefetch_published");
    if (published > 0 || as_int(g, "prefetch_requested") > 0) {
        add_message(String("  column bounds: ") + fmt_count(as_int(g, "prefetch_taken")) +
                        String(" taken from a worker, ") + fmt_count(as_int(g, "cold_bounds")) +
                        String(" derived here; ") + fmt_count(as_int(g, "prefetch_requested")) +
                        String(" requested, ") + fmt_count(published) + String(" answers published, ") +
                        fmt_count(as_int(g, "prefetch_stale")) + String(" stale, ") +
                        fmt_count(as_int(g, "prefetch_dropped")) + String(" dropped, ") +
                        fmt_count(as_int(g, "prefetch_outstanding")) + String(" still out"),
                    detail::color_system(), detail::no_spot(), String());
    }
    const PackedInt32Array band_hist =
        static_cast<PackedInt32Array>(g.get("band_size_hist", PackedInt32Array()));
    if (band_hist.size() >= 8) {
        add_message(String("  band shape (non-fill columns): 0=") + fmt_count(band_hist[0]) +
                        String(", 1=") + fmt_count(band_hist[1]) + String(", 2-3=") +
                        fmt_count(band_hist[2]) + String(", 4-7=") + fmt_count(band_hist[3]) +
                        String(", 8-15=") + fmt_count(band_hist[4]) + String(", 16-23=") +
                        fmt_count(band_hist[5]) + String(", 24-31=") + fmt_count(band_hist[6]) +
                        String(", 32=") + fmt_count(band_hist[7]) + String("; tallest ") +
                        fmt_count(as_int(g, "band_max_slices")) + String(" slices"),
                    detail::color_system(), detail::no_spot(), String());
    }
    if (as_int(g, "fill_columns_read") > 0) {
        add_message(String("  fill columns (inside radius 8): ") +
                        fmt_count(as_int(g, "fill_columns_read")) + String(" read, ") +
                        fmt_count(as_int(g, "fill_band_slices")) + String(" band slices in total"),
                    detail::color_system(), detail::no_spot(), String());
    }
    const int64_t installs = as_int(g, "installs_total");
    if (installs > 0) {
        const int64_t above = as_int(g, "installs_above_top");
        const int64_t below = as_int(g, "installs_below_land");
        const int64_t in_range = as_int(g, "installs_in_range");
        const int64_t unknown = as_int(g, "installs_bounds_unknown");
        add_message(String("  installs: ") + fmt_count(installs) + String(" total, ") +
                        fmt_count(as_int(g, "installs_empty")) + String(" empty (") +
                        pct(as_int(g, "installs_empty"), installs) + String(")"),
                    detail::color_system(), detail::no_spot(), String());
        add_message(String("    above column top: ") + fmt_count(above) + String(", ") +
                        pct(as_int(g, "installs_above_top_empty"), above) + String(" of them empty; "
                        "below land: ") + fmt_count(below) + String(", ") +
                        pct(as_int(g, "installs_below_land_empty"), below) +
                        String(" empty; inside [land, top]: ") + fmt_count(in_range) +
                        String(", ") + pct(as_int(g, "installs_in_range_empty"), in_range) +
                        String(" empty; bounds unknown: ") + fmt_count(unknown),
                    detail::color_system(), detail::no_spot(), String());
        const int64_t pad_only_empty = as_int(g, "installs_above_top_empty") +
                                       as_int(g, "installs_below_land_empty");
        add_message(String("    generations the ") + String(String::utf8("±")) +
                        String("32 pad paid for and got nothing: ") + fmt_count(pad_only_empty) +
                        String(" (") + pct(pad_only_empty, installs) + String(" of installs)"),
                    detail::color_system(), detail::no_spot(), String());
    }
    if (as_int(g, "urgent_requested") > 0) {
        add_message(String("  pending requests (pastes): ") +
                        fmt_count(as_int(g, "urgent_requested")) + String(" asked for, ") +
                        fmt_count(as_int(g, "urgent_generated")) + String(" generated"),
                    detail::color_system(), detail::no_spot(), String());
    }
    const int64_t window_frames = as_int(g, "window_frames");
    if (window_frames > 0) {
        const int64_t window_checks = as_int(g, "window_checks");
        add_message(String("  last ") + fmt_count(window_frames) + String(" frames: ") +
                        fmt_count(window_checks) + String(" checks (") +
                        String::num(static_cast<double>(window_checks) /
                                        static_cast<double>(window_frames),
                                    1) +
                        String("/frame), ") + fmt_count(as_int(g, "window_generations")) +
                        String(" generated (") +
                        pct(as_int(g, "window_generations"), window_checks) + String(")"),
                    detail::color_system(), detail::no_spot(), String());
    }
    add_message("  /genstats reset to zero them", detail::color_system(), detail::no_spot(),
                String());
}
