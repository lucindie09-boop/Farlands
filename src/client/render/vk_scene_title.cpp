// The title's reveal, its boot line and a thrown stack. See vk_scene_title.hpp.

#include "src/client/render/vk_scene_title.hpp"

#include "engine/item_drops.hpp"
#include "src/client/ui/vk_launcher.hpp"
#include "src/client/render/vk_scene.hpp"
#include "src/client/render/vk_stream.hpp"

#include <algorithm>
#include <cstdio>

namespace vk1 {
namespace detail {

namespace {

// How long the title's page of black takes to fade off the world once PLAY is pressed.
constexpr float kTitleRevealSeconds = 0.30f;

} // namespace

float advance_title_cover(Launcher& launcher, bool title_before, bool title_up,
                          float cover_fade, double dt) {
    // PLAY: the title drops and one page of black fades off the world, which is the menu
    // layer's reveal. A title that comes back takes the page away at once.
    if (title_before && !title_up) {
        cover_fade = kTitleRevealSeconds;
    }
    if (title_up) {
        launcher.set_cover(0.0f);
        return 0.0f;
    }
    if (cover_fade <= 0.0f) {
        return 0.0f;
    }
    cover_fade = std::max(0.0f, cover_fade - static_cast<float>(dt));
    launcher.set_cover(std::min(1.0f, cover_fade / kTitleRevealSeconds));
    return cover_fade;
}

void report_boot_phase(Launcher& launcher, const VoxelEngine::StreamTotals& totals,
                       farlands::ui::BootPhase& phase) {
    // The game's five boot names, from the streamer's own counters rather than a second
    // phase machine that could disagree with it.
    farlands::ui::BootPhase next = farlands::ui::BootPhase::kGenerate;
    if (totals.resident_chunks > 0) next = farlands::ui::BootPhase::kLight;
    if (totals.surfaces > 0) next = farlands::ui::BootPhase::kFirstMesh;
    if (totals.settled) next = farlands::ui::BootPhase::kReady;
    if (next == phase) {
        return;
    }
    phase = next;
    launcher.set_boot_phase(phase);
    launcher.set_world_ready(farlands::ui::boot_phase_ready(phase));
    std::printf("[v1] boot: %s %d/%d\n", farlands::ui::boot_phase_label(phase),
                farlands::ui::boot_phase_index(phase), farlands::ui::kBootPhaseCount);
    std::fflush(stdout);
}

void request_third_person(Camera& camera, bool on) {
    if (!on) {
        return;
    }
    camera.third_person_view = 1;
    std::printf("[v1] camera: third person, up to 4 blocks back\n");
    std::fflush(stdout);
}

void spawn_drop(ItemDrops& drops, int32_t block_id, int32_t count, const Camera& camera) {
    float forward[3] = {0.0f, 0.0f, -1.0f};
    camera_forward(camera, forward);
    // The game's throw (`DroppedItems::spawn`): along the whole aim, pitch included, so a throw can
    // go up or down, at the game's speed with its roll and its upward kick.
    drops.spawn_thrown(block_id, count, farlands::Vec3{camera.x, camera.y, camera.z},
                       farlands::Vec3{forward[0], forward[1], forward[2]});
}

} // namespace detail
} // namespace vk1
