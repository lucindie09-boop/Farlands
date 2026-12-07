#include "godot_bindings/ui_block_curtain.hpp"

#include "godot_bindings/ui_block_curtain_internal.hpp"

#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

using namespace godot;
namespace curtain = VoxelEngine::curtain;

namespace {
constexpr double kTau = 6.283185307179586;
} // namespace

// Two things happen per tick: a block that has stopped drifting on something solid becomes
// part of the pile, and the pile as a whole is watched for having finished rising.
void UIBlockCurtain::process_cover(double delta) {
    for (RigidBody2D* body : bodies_) {
        if (body == nullptr || body->is_freeze_enabled()) {
            continue;
        }
        const Vector3 here(body->get_position().x, body->get_position().y,
                           body->get_rotation());
        const auto anchor = still_anchor_.find(body);
        if (anchor == still_anchor_.end()) {
            still_anchor_[body] = here;
            still_time_[body] = 0.0;
            continue;
        }
        const Vector3 drift = here - anchor->second;
        if (Vector2(drift.x, drift.y).length() > curtain::kStillRadius ||
            std::abs(drift.z) > curtain::kStillAngle) {
            anchor->second = here;
            still_time_[body] = 0.0;
            continue;
        }
        const double still = still_time_[body] + delta;
        still_time_[body] = still;
        if (still >= curtain::kStillTime && has_support(body) &&
            overlap_with(body) <= curtain::kCrushLimit) {
            body->set_linear_velocity(Vector2(0.0, 0.0));
            body->set_angular_velocity(0.0F);
            body->set_freeze_enabled(true);
        }
    }

    // The pile's surface is the tell. Its blocks keep squashing into each other while it
    // compacts, but that is not visible through black on black; what is visible is where
    // its top edge is. "Inside" means the block has reached the screen, so one still
    // hanging in the sky cannot hold the measurement open or close it early.
    int inside = 0;
    double surface = curtain::kInfinity;
    for (const RigidBody2D* body : bodies_) {
        if (body == nullptr) {
            continue;
        }
        const double body_y = body->get_position().y;
        if (body_y + side_ * 0.5 >= 0.0) {
            ++inside;
            surface = std::min(surface, body_y);
        }
    }
    const double filled =
        bodies_.empty() ? 0.0 : static_cast<double>(inside) / static_cast<double>(bodies_.size());
    if (filled < curtain::kCoverFill || surface == curtain::kInfinity) {
        top_settled_ = 0.0;
    } else if (std::abs(surface - top_y_) <= side_ * curtain::kTopStillSlack) {
        top_settled_ += delta;
    } else {
        top_y_ = surface;
        top_settled_ = 0.0;
    }
    const double waited =
        static_cast<double>(Time::get_singleton()->get_ticks_msec() - started_ms_) / 1000.0;
    if (waited >= curtain::kCoverFuse ||
        (filled >= curtain::kCoverFill && top_settled_ >= curtain::kTopStillTime)) {
        freeze_bodies();
        enter_hold();
    }
}

// The hold is also when the wall closes: every square swells where it landed, and keeps
// swelling until the whole viewport is covered. A rigid pile does not tile, so this is what
// seals the wall — and it must reach 100%, measured exactly, because one open hairline is a
// line of world the player sees vanish at the swap.
void UIBlockCurtain::process_hold(double delta) {
    if (phase_ != kPhaseHold) {
        return;
    }
    hold_ += delta;
    if (!sealed_) {
        draw_scale_ = std::min(curtain::kMaxScale, draw_scale_ + curtain::kSealRate * delta);
        seal_timer_ += delta;
        if (seal_timer_ >= curtain::kSealSample) {
            seal_timer_ = 0.0;
            // The cheap pass says when the wall is worth measuring properly; until then
            // there is no point paying for the scanlines.
            if (coverage(curtain::kSealCells, curtain::kSealRows) >= curtain::kCoverTarget ||
                draw_scale_ >= curtain::kMaxScale) {
                const Dictionary exact =
                    scanline_coverage(curtain::kSealLineStep, curtain::kSealLineSlack);
                sealed_ = static_cast<int32_t>(exact.get("gaps", 0)) == 0;
            }
        }
    }
    // The fuse is the promise that the player is never left behind a wall with holes in it:
    // if the swell cannot close the screen in time, the exact lattice takes over anyway.
    if (!sealed_ &&
        static_cast<double>(Time::get_singleton()->get_ticks_msec() - hold_ms_) / 1000.0 >=
            curtain::kHoldFuse) {
        sealed_ = true;
    }
    if (!sealed_) {
        return;
    }
    if (sealed_at_ < 0.0) {
        sealed_at_ = hold_;
    }
    // The lattice takes over the moment the wall is closed: from that frame on the screen is
    // covered by construction. It stays up for a beat before the drop, so the player sees a
    // wall standing still rather than a swell running straight into an exit.
    show_grid();
    if (hold_ >= curtain::kHoldTime && hold_ - sealed_at_ >= curtain::kSealedHold) {
        phase_ = kPhaseCovered;
        // Emitting runs the menu's continuation, which asks for the reveal and rewrites the
        // phase: nothing may be touched afterwards.
        emit_covered();
        return;
    }
}

// A cheap read on whether the wall is close to closed: each square is stamped into the
// cells of a coarse grid inside its own bounding box, so the work is proportional to the
// blocks' area rather than to cells x blocks. It is fast enough to run several times a
// second — but a sample grid can step over a crack, so it never decides the swap.
double UIBlockCurtain::coverage(int32_t columns, int32_t rows) {
    if (columns <= 0 || rows <= 0) {
        return 0.0;
    }
    const double half = side_ * draw_scale_ * 0.5;
    const double cell_w = get_size().x / static_cast<double>(columns);
    const double cell_h = get_size().y / static_cast<double>(rows);
    std::vector<uint8_t> grid(static_cast<size_t>(columns) * static_cast<size_t>(rows), 0);
    for (const RigidBody2D* body : bodies_) {
        if (body == nullptr) {
            continue;
        }
        const double c = std::cos(body->get_rotation());
        const double s = std::sin(body->get_rotation());
        const Vector2 at = body->get_position();
        const double reach = half * (std::abs(c) + std::abs(s));
        const int x0 = std::max(static_cast<int>(std::floor((at.x - reach) / cell_w)), 0);
        const int x1 = std::min(static_cast<int>(std::ceil((at.x + reach) / cell_w)), columns);
        const int y0 = std::max(static_cast<int>(std::floor((at.y - reach) / cell_h)), 0);
        const int y1 = std::min(static_cast<int>(std::ceil((at.y + reach) / cell_h)), rows);
        for (int gy = y0; gy < y1; ++gy) {
            const double py = (static_cast<double>(gy) + 0.5) * cell_h - at.y;
            for (int gx = x0; gx < x1; ++gx) {
                const size_t index = static_cast<size_t>(gy) * static_cast<size_t>(columns) +
                                     static_cast<size_t>(gx);
                if (grid[index] == 1) {
                    continue;
                }
                const double px = (static_cast<double>(gx) + 0.5) * cell_w - at.x;
                if (std::abs(px * c + py * s) <= half && std::abs(py * c - px * s) <= half) {
                    grid[index] = 1;
                }
            }
        }
    }
    int painted = 0;
    for (const uint8_t value : grid) {
        painted += value;
    }
    return static_cast<double>(painted) /
           (static_cast<double>(columns) * static_cast<double>(rows));
}

// Exact coverage, by scanline. A sample grid answers "was this point covered?" and can step
// over a crack between two of its points; this asks the question the eye asks — of every
// horizontal line across the screen, how much of it is not covered by any square — and finds
// every gap wider than the line spacing. Each square's intersection with a scanline is one
// interval in x, so the union is a merge of at most one interval per block.
Dictionary UIBlockCurtain::scanline_coverage(double step, double slack) {
    Dictionary result;
    const double half = side_ * draw_scale_ * 0.5;
    const double width = get_size().x;
    const int lines = static_cast<int>(std::ceil(get_size().y / step));
    std::vector<double> starts;
    std::vector<double> ends;
    double walked = 0.0;
    int gaps = 0;
    for (int line = 0; line < lines; ++line) {
        const double y = (static_cast<double>(line) + 0.5) * step;
        starts.clear();
        ends.clear();
        for (const RigidBody2D* body : bodies_) {
            if (body == nullptr) {
                continue;
            }
            const Vector2 at = body->get_position();
            const double dy = y - at.y;
            const double c = std::cos(body->get_rotation());
            const double s = std::sin(body->get_rotation());
            // The square is |(p - centre).u| <= half and |(p - centre).v| <= half for its
            // own axes u, v. Both are linear in x on a fixed line, so each is one interval
            // and the feasible x is their intersection.
            double lo = -curtain::kInfinity;
            double hi = curtain::kInfinity;
            if (std::abs(c) > 1e-6) {
                const double a = (-half - dy * s) / c;
                const double b = (half - dy * s) / c;
                lo = std::max(lo, std::min(a, b));
                hi = std::min(hi, std::max(a, b));
            } else if (std::abs(dy * s) > half) {
                continue;
            }
            if (std::abs(s) > 1e-6) {
                const double a = (dy * c - half) / s;
                const double b = (dy * c + half) / s;
                lo = std::max(lo, std::min(a, b));
                hi = std::min(hi, std::max(a, b));
            } else if (std::abs(dy * c) > half) {
                continue;
            }
            if (lo >= hi) {
                continue;
            }
            starts.push_back(std::max(lo + at.x, 0.0));
            ends.push_back(std::min(hi + at.x, width));
        }
        if (starts.empty()) {
            ++gaps;
            continue;
        }
        std::sort(starts.begin(), starts.end());
        std::sort(ends.begin(), ends.end());
        // Sweep the sorted boundaries: an opening adds coverage, a closing takes it away.
        int depth = 0;
        double reach = 0.0;
        double open = 0.0;
        size_t si = 0;
        size_t ei = 0;
        while (si < starts.size() || ei < ends.size()) {
            if (ei >= ends.size() || (si < starts.size() && starts[si] <= ends[ei])) {
                const double x = starts[si];
                ++si;
                if (depth == 0) {
                    open = x;
                }
                ++depth;
            } else {
                const double x = ends[ei];
                ++ei;
                --depth;
                if (depth == 0) {
                    // `reach` is what the squares cover on this line; the rest of the width
                    // is the gap the eye would see.
                    reach += std::max(x - open, 0.0);
                }
            }
        }
        walked += reach;
        if (width - reach > slack) {
            ++gaps;
        }
    }
    result["ratio"] = lines > 0 ? walked / (width * static_cast<double>(lines)) : 0.0;
    result["gaps"] = gaps;
    result["lines"] = lines;
    return result;
}

// The pile has done its job: it was the fall. From here the wall has to be exact, so it is
// replaced by a lattice that tiles the viewport, and the bodies are frozen. The swap cannot
// be seen — both are the same pure black — but the drop after it is a clean grid of cubes
// rather than an arbitrary heap.
void UIBlockCurtain::show_grid() {
    if (grid_up_) {
        return;
    }
    grid_up_ = true;
    // The bodies stay for now — frozen, so they cost nothing — because the swap has to
    // happen on the same frame as the measurement that earned it.
    freeze_bodies();
    cells_.clear();
    const double cell = get_size().x / static_cast<double>(kGridCols);
    const int rows = static_cast<int>(std::ceil(get_size().y / cell));
    cells_.reserve(static_cast<size_t>(kGridCols) * static_cast<size_t>(rows));
    for (int row = 0; row < rows; ++row) {
        // The bottom row goes first, so the wall is eaten away from underneath rather than
        // dissolving everywhere at once.
        const double depth = static_cast<double>(rows - 1 - row);
        for (int col = 0; col < kGridCols; ++col) {
            Cell square;
            square.x = static_cast<double>(col) * cell;
            square.y = static_cast<double>(row) * cell;
            square.size = cell;
            square.delay = depth * curtain::kRevealRowStagger +
                           UtilityFunctions::randf() * curtain::kRevealSpread;
            square.drift =
                UtilityFunctions::randf_range(-curtain::kRevealDrift, curtain::kRevealDrift);
            square.spin =
                UtilityFunctions::randf_range(-curtain::kRevealSpin, curtain::kRevealSpin);
            cells_.push_back(square);
        }
    }
}

void UIBlockCurtain::process_reveal(double delta) {
    bool falling = false;
    for (Cell& cell : cells_) {
        if (cell.delay > 0.0) {
            cell.delay -= delta;
            falling = true;
            continue;
        }
        if (blast_) {
            // Thrown, not dropped: the impulse is away from the press and the drag is what
            // takes the speed out of it, so nothing hangs at the edge of the screen.
            cell.offset += cell.vel * delta;
            cell.vel *= std::max(0.0, 1.0 - curtain::kBlastDamp * delta);
            cell.angle += cell.spin * delta;
            if (cell_on_screen(cell)) {
                falling = true;
            }
            continue;
        }
        cell.vy += curtain::kRevealAccel * delta;
        cell.offset += Vector2(cell.drift, cell.vy) * delta;
        cell.angle += cell.spin * delta;
        if (cell.y + cell.offset.y < get_size().y) {
            falling = true;
        }
    }
    if (!falling || elapsed_ >= curtain::kRevealGuard) {
        finish_reveal();
    }
}

bool UIBlockCurtain::cell_on_screen(const Cell& cell) const {
    const double half = cell.size * 0.5;
    const Vector2 centre = Vector2(cell.x, cell.y) + cell.offset + Vector2(half, half);
    const double reach = half * 1.5;
    return centre.x + reach > -curtain::kBlastMargin &&
           centre.x - reach < get_size().x + curtain::kBlastMargin &&
           centre.y + reach > -curtain::kBlastMargin &&
           centre.y - reach < get_size().y + curtain::kBlastMargin;
}

void UIBlockCurtain::begin_reveal() {
    reveal_requested_ = false;
    // Reduce Motion has no blocks: its reveal is the fade, and throwing squares over it
    // would be the very thing that form is asking not to see.
    if (!reduce_motion_) {
        if (blast_) {
            begin_blast();
        } else if (!grid_up_) {
            show_grid();
        } else {
            // The lattice was already up for the hold: start it from rest, intact.
            for (Cell& cell : cells_) {
                cell.vy = 0.0;
                cell.offset = Vector2(0.0, 0.0);
                cell.angle = 0.0;
            }
        }
    }
    phase_ = kPhaseReveal;
    elapsed_ = 0.0;
    set_process(true);
    set_physics_process(false);
}

// The wall comes apart around the press. It is the lattice that is thrown, not the pile: a
// skip can land while the sheet is still in the air above the screen, and those blocks are
// not what the player is looking at — the lattice is, because it covers the screen by
// construction. Both are pure black, so raising it first costs no visible cut.
void UIBlockCurtain::begin_blast() {
    Vector2 origin = blast_from_;
    if (!curtain::is_point(origin)) {
        origin = get_size() * 0.5;
    }
    show_grid();
    for (Cell& cell : cells_) {
        const Vector2 centre =
            Vector2(cell.x, cell.y) + Vector2(cell.size, cell.size) * 0.5;
        Vector2 away = centre - origin;
        if (away.length() < 1.0) {
            away = Vector2(1.0, 0.0).rotated(UtilityFunctions::randf() * kTau);
        }
        cell.delay = 0.0;
        cell.vy = 0.0;
        cell.vel = away.normalized() * curtain::kBlastSpeed *
                   UtilityFunctions::randf_range(1.0 - curtain::kBlastVary,
                                                 1.0 + curtain::kBlastVary);
        cell.spin = UtilityFunctions::randf_range(-curtain::kBlastSpin, curtain::kBlastSpin);
    }
}

// The lattice, one dictionary per square: where it sits, how big it is, and how far the
// blast has thrown it. A probe needs the geometry, and a native node does not hand out a
// Vector<Cell>.
Array UIBlockCurtain::cell_states() const {
    Array out;
    for (const Cell& cell : cells_) {
        Dictionary state;
        state["x"] = cell.x;
        state["y"] = cell.y;
        state["size"] = cell.size;
        state["offset"] = cell.offset;
        state["angle"] = cell.angle;
        out.push_back(state);
    }
    return out;
}

// ...and the pile, one dictionary per block: its centre and its turn, which together give
// the separating-axis overlap the collision check is built on.
Array UIBlockCurtain::body_states() const {
    Array out;
    for (const RigidBody2D* body : bodies_) {
        if (body == nullptr) {
            continue;
        }
        Dictionary state;
        state["position"] = body->get_position();
        state["rotation"] = body->get_rotation();
        // The collider's own side, not the cell's: a block is drawn at the cell size and
        // collides at `kPhysScale` of it, and the overlap check needs the shape.
        state["collider"] = side_ * curtain::kPhysScale;
        out.push_back(state);
    }
    return out;
}
