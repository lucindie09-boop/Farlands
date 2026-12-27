#ifndef FARLANDS_VK_SCENE_SESSION_LOOP_HPP
#define FARLANDS_VK_SCENE_SESSION_LOOP_HPP

// -----------------------------------------------------------------------------
// The V1 run's game session: the device, the world, the camera and the frame
// loop, split out of `vk_scene.cpp`'s `run` at the line cap.
//
// `run` keeps what surrounds a session -- the options, the texture pack, the
// window's context and the GPU resources -- and hands the rest here: `setup`
// builds the device and the world and wires every per-frame pointer, `update`
// is a frame's sim half and `draw` its GPU half, and `run` is the loop that
// calls them in order. The members are the loop's old locals, public because
// the driver's tail -- the shots, the summaries, the exit code's drop count --
// still reads them after the loop ends.
// -----------------------------------------------------------------------------

#include "core/inventory.hpp"
#include "src/client/platform/vk_clock.hpp"
#include "src/client/player/vk_edit.hpp"
#include "src/client/app/vk_frame_passes.hpp"
#include "src/client/platform/vk_input_script.hpp"
#include "engine/item_drops.hpp"
#include "world/game_session.hpp"
#include "src/client/ui/vk_launcher.hpp"
#include "src/client/mobs/vk_mobs.hpp"
#include "src/client/player/vk_paste.hpp"
#include "src/client/player/vk_player.hpp"
#include "src/client/render/vk_scene.hpp"
#include "src/client/app/vk_scene_hand.hpp"
#include "src/client/app/vk_scene_session.hpp"
#include "src/client/render/vk_scene_stats.hpp"

#include <chrono>
#include <cstdint>
#include <memory>
#include <vector>

namespace vk1 {

class Context;
class Window;
class VulkanRenderDevice;

namespace detail {

class Environment;
class StreamedWorld;
struct Options;
struct SceneResources;

// The device, the streamed (or fixed) world, the camera and everything the frame
// loop carried as locals, as one object `vk_scene.cpp::run` borrows for the run.
// `setup` returns the exit code a failed stream start already decided (5); the
// loop itself always runs -- a run with no world still walks its teardown.
struct GameSession {
    GameSession(Window* window, Context* context, SceneResources* resources,
                const Options* options);
    ~GameSession();

    // The old block's construction, in its order: the launcher, the device, the
    // world and camera, the body and the drops, then the clock, the passes and
    // the scripts. Returns 0, or 5 when `--stream` could not start its world.
    int setup();
    // One frame before `Context::begin_frame`: input, the title, the camera, the
    // world's tick and the hand.
    void update();
    // One frame from `begin_frame` to `end_frame`, the stats and the pace. A
    // failed begin or end resizes and returns, exactly the old `continue`.
    void draw();
    // `while (have_world && !window->should_close()) { update(); draw(); }`.
    void run();

    // `setup`'s four parts, in the old block's order: the device, the world and
    // camera, the body and the drops, then the clock, the passes and the scripts.
    void setup_device();
    void setup_world();
    void setup_player();
    void setup_frame();

    // The objects the run borrows: main's window, the driver's context, the
    // resources the setup half built and the parsed command line.
    Window* window = nullptr;
    Context* context = nullptr;
    SceneResources* resources = nullptr;
    const Options* options = nullptr;

    // Declared in the old block's construction order, so they die in its reverse:
    // the device last of the GPU objects, the inventory and the launcher after it.
    //
    // `sim` is the game session's simulation half -- the streamed world, the
    // inventory, the drops and the mobs as one engine-free object
    // (src/world/game_session.hpp). The three named members below are references
    // onto it, so every per-frame pointer the loop already wires keeps working
    // while the state itself lives in one place a headless run could own.
    VoxelEngine::GameSession sim;
    VoxelEngine::Inventory& inventory = sim.inventory;
    RunLauncher run_launcher;
    std::unique_ptr<VulkanRenderDevice> device;
    std::unique_ptr<StreamedWorld> streamed;
    SceneBounds bounds;
    // Its position is set once the world shape is known.
    Camera camera;
    // The hour and the fog, from the world's own radius (the fog ends inside the ring).
    std::unique_ptr<Environment> env;
    ItemDrops& drops = sim.drops;
    MobSim& mobs = sim.mobs;
    MobDraw mob_draw;
    std::unique_ptr<PlayerBody> body;
    PlayerBody::DriveOptions player_drive;
    AimResult aim;
    EditInput edit_input;
    bool texture_reload = false;
    PasteScript paste;
    std::unique_ptr<FlightRun> flight;
    RunClock clock;
    InputScript input_script;
    // The frame's passes in one bundle: the loop fills it, the cull A/B re-draws it.
    FramePasses frame_passes;
    FrameStats second;
    FrameStats total;
    FrameScripts scripts;
    HandState hand_state;

    // The loop's own state.
    int held_block = 0;
    bool have_world = true;
    int exit_code = 0;
    // Not const: the menu's render distance moves it; 32 is the game's default,
    // above the LOD distance (6), so the ladder has room to reduce.
    int32_t stream_rd = 0;
    bool culling = false;
    // F hands the camera to the fly rig and back; the body keeps walking from where it stood.
    bool free_fly = false;
    bool pond_done = false;
    // `--mob-crowd` fires once, on the first settled frame (vk_scene_session_loop.cpp).
    bool mob_crowd_done = false;
    int32_t fps_cap = 0;
    int32_t warmup_frames = 0;
    // `--measure-delay`'s countdown: settled frames the stats have not counted yet.
    int32_t settled_frames = 0;
    float cover_fade = 0.0f;
    farlands::ui::BootPhase boot_phase = farlands::ui::BootPhase::kConfig;
    float look_sensitivity = 0.0f;
    uint32_t presented_frames = 0;
    double frame_start_s = 0.0;
    double now = 0.0;
    double dt = 0.0;
    // The frame's own CPU clock: stamped at update()'s start, read in draw()
    // before the pace sleep, minus the GPU/present waits Context accounts
    // (`frame_gpu_wait_ms`), so `cpu_ms_` is the frame's CPU work and not the
    // limiter's or the device's. `iter_ms_`/`update_ms_` are the last completed
    // iteration's wall and its update half, kept for the entry watch's record.
    std::chrono::steady_clock::time_point cpu_start_{};
    double cpu_ms_ = -1.0;
    // The share of `cpu_ms_`'s wall that was the host blocked on the GPU or the
    // present (`Context::frame_gpu_wait_ms`): CPU work + this wait + the pace
    // sleep is the frame, so the F3 row can show a split that sums to it.
    double gpu_wait_ms_ = -1.0;
    double iter_ms_ = 0.0;
    double update_ms_ = 0.0;
    double frame_gpu_ms_ = 0.0;
    // The per-second CPU-work window printed beside the frame stats: cpu_ms_
    // summed over the frames the window counted.
    double cpu_window_ms_ = 0.0;
    uint32_t cpu_window_frames_ = 0;
    // The world-entry watch (vk_scene_entry.cpp): armed on a streamed run's
    // first iteration, it keeps the worst of the next kEntryWatchFrames
    // iterations and prints that frame's breakdown once.
    bool entry_watch_ = false;
    bool entry_printed_ = false;
    int32_t entry_frames_ = 0;
    double entry_worst_wall_ms_ = 0.0;
    double entry_worst_update_ms_ = 0.0;
    double entry_worst_cpu_ms_ = 0.0;
    double entry_worst_flush_upload_ms_ = 0.0;
    double entry_worst_flush_record_ms_ = 0.0;
    double entry_worst_gpu_ms_ = 0.0;
    uint32_t entry_worst_surfaces_ = 0;
    std::vector<GpuPassTime> entry_worst_passes_;
    // Samples the watch and prints its record when the window closes or the
    // run ends early. Called from run() after the iteration completes.
    void note_entry_frame();
    void print_entry_frame();
    // After the loop this still holds the last frame's view-projection.
    float view_projection[16] = {};
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_SCENE_SESSION_LOOP_HPP
