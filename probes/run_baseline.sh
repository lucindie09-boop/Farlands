#!/usr/bin/env bash
# The before/after baseline for a migration, in one paste-able block.
#
#   probes/run_baseline.sh
#
# Prints the two numbers this tree can actually hold still -- the worldgen digest
# and the benchmark check -- and exits non-zero if either disagrees. Paste the
# BASELINE block into a commit message before a change and after it; the digest
# says the terrain did not move, the benchmark says nothing got faster at the cost
# of something else getting slower.
#
# What is NOT here, and why: the frame hash (probes/probe_world_shot.gd) and the
# render counters (probes/probe_world_counters.gd) both drift run to run. The
# counters were tried to the end -- cloud layer hidden, 240 and 900 frames, eight
# runs -- and still land in two states, 16 objects and 16 draw calls apart, which is
# one far-mode region's worth of tiles. They are not a baseline; see that probe's
# header for the numbers.
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT" || exit 1

GODOT="${GODOT:-}"
if [ -z "$GODOT" ]; then
    for candidate in \
        "/c/Users/lucin/Documents/Developement/Godot/Godot_v4.7.1-stable_win64_console.exe" \
        "$ROOT/../Godot/Godot_v4.7.1-stable_win64_console.exe"; do
        [ -x "$candidate" ] && GODOT="$candidate" && break
    done
fi
[ -z "$GODOT" ] && GODOT="$(command -v godot || true)"
if [ -z "$GODOT" ]; then
    echo "run_baseline: no Godot binary; set GODOT=/path/to/godot" >&2
    exit 2
fi

EXPECTED_DIGEST="${EXPECTED_DIGEST:-5008077255956043704}"  # overridable so the failure path can be tested
status=0

# The digest is engine-computed and headless is fine here: it reads terrain, it does
# not draw. (The counters probe is the opposite, and that is why it is gone.)
digest_out="$(timeout 300 "$GODOT" --headless --path "$ROOT" \
    --script res://probes/probe_worldgen_config_digest.gd 2>&1)"
digest="$(printf '%s\n' "$digest_out" | sed -n 's/.*worldgen_config_digest = \([0-9]*\).*/\1/p' | head -1)"
ground="$(printf '%s\n' "$digest_out" | sed -n 's/.*ground y range = \(.*\) over.*/\1/p' | head -1)"
surfaces="$(printf '%s\n' "$digest_out" | sed -n 's/.*surfaces = \(.*\)/\1/p' | head -1)"

if [ -z "$digest" ]; then
    echo "run_baseline: the digest probe printed nothing (is a game window open?)" >&2
    status=1
elif [ "$digest" != "$EXPECTED_DIGEST" ]; then
    echo "run_baseline: worldgen digest $digest != expected $EXPECTED_DIGEST" >&2
    status=1
fi

if [ ! -x bin/benchmark ]; then
    echo "run_baseline: bin/benchmark is missing; build it with scons" >&2
    bench_line="benchmark=MISSING"
    status=1
else
    bench_out="$(./bin/benchmark --check benchmark_baseline.txt 2>&1)"
    if printf '%s\n' "$bench_out" | grep -q "All metrics within baseline"; then
        bench_line="benchmark=within baseline"
    else
        bench_line="benchmark=OUT OF BASELINE"
        status=1
        printf '%s\n' "$bench_out" | grep -E "^(FAIL|  BAD)" >&2 || printf '%s\n' "$bench_out" | tail -5 >&2
    fi
fi

echo
echo "BASELINE"
echo "  worldgen_digest = $digest (expected $EXPECTED_DIGEST)"
[ -n "$ground" ] && echo "  ground_y_range  = $ground"
[ -n "$surfaces" ] && echo "  surfaces        =$surfaces"
echo "  $bench_line"
echo "  frame_hash      = not used (probes drift run to run; see probe_world_counters.gd)"
echo

if [ "$status" -ne 0 ]; then
    echo "run_baseline: FAILED" >&2
    exit 1
fi
echo "run_baseline: OK"
