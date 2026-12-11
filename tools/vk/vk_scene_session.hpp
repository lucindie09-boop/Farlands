#ifndef FARLANDS_VK_SCENE_SESSION_HPP
#define FARLANDS_VK_SCENE_SESSION_HPP

// -----------------------------------------------------------------------------
// The frame loop's small transfer jobs, split out of `vk_scene.cpp` at the line cap.
//
// Three things happen around the loop rather than in it: the chat's four hooks into
// the body, the F3 readout's numbers, and the two biome answers a probe asks for.
// None is the frame's order, so they live here and the driver keeps its one shape.
// -----------------------------------------------------------------------------

#include "core/inventory.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace vk1 {

// The window is vk1's, not detail's: one class in the driver's namespace.
class Window;

namespace detail {

// `struct`, because MSVC mangles a forward-declared class and struct differently.
struct Camera;
class Hud;
class ItemDrops;
class Mobs;
class PlayerBody;
struct Options;
struct StreamTotals;

// What the chat may move. Pointers, because the frame loop owns the objects for the
// whole run and the hooks are installed once.
struct ChatWorld {
    Camera* camera = nullptr;
    PlayerBody* body = nullptr;
    Mobs* mobs = nullptr;
    bool* free_fly = nullptr;
};

// Fills the chat's four hooks from the world above. `/tp` moves the body when there is
// one and the camera otherwise; `/summon` puts a body at the eye's feet; `/fly` flips the
// free camera. Each answers with the line the log prints.
void install_chat(Hud& hud, const ChatWorld& world);

// `--chat-line`: each line goes through the box's own input and submit, and its answers
// are printed, so a headless run proves a command through the real hooks.
void run_chat_script(Hud& hud, VoxelEngine::Inventory& inventory,
                     const std::vector<std::string>& lines);

// `--mob-kill`: the first body dies once, after it stands, so its kit's drop is printed.
void maybe_kill_first(Mobs& mobs, ItemDrops& drops, bool wanted);

// The hurt overlay's strength: the hurt window, or the low-health beat under three hearts.
void feed_hurt(Hud& hud, const PlayerBody* body);

// The debug screen's key edge and the FPS window, once a frame, before the HUD draws.
void frame_debug(Hud& hud, Window* window, double dt);

// This frame's numbers for the F3 panel: the camera, the ring, the frame's own clock and
// the device's draw count.
void feed_debug(Hud& hud, const Camera& camera, int32_t chunks, int32_t surfaces,
                int32_t render_distance, double frame_ms, double gpu_ms, int32_t draws);

// `--biome x,z` and `--nearest-biome <name>`: the answer, printed, and no window. Returns
// the process exit code.
int run_biome_probe(const Options& options);

// The chat's installed hooks, held by the driver for the run. Kept opaque here so the
// driver does not include the chat header for one pointer.
struct ChatSession;

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_SCENE_SESSION_HPP
