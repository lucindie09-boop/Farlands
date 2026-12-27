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

namespace VoxelEngine {
class BlockEditor;
}

namespace VoxelEngine {
class ItemDrops;
struct MobBody;
class MobSim;
class MobTarget;
class MobSpawner;
struct ItemDrop;
} // namespace VoxelEngine

namespace vk1 {

// The window is vk1's, not detail's: one class in the driver's namespace.
class Window;
class Context;
class TextureArray;
struct GpuPassTime;

namespace detail {
using VoxelEngine::ItemDrops;
using VoxelEngine::MobBody;
using VoxelEngine::MobSim;
using VoxelEngine::MobTarget;
using VoxelEngine::MobSpawner;
using VoxelEngine::ItemDrop;


// `struct`, because MSVC mangles a forward-declared class and struct differently.
struct Camera;
class Hud;
class PlayerBody;
class Environment;
class StreamedWorld;
struct Options;
struct PasteScript;
struct EditInput;

// What the chat may move. Pointers, because the frame loop owns the objects for the
// whole run and the hooks are installed once.
struct ChatWorld {
    Camera* camera = nullptr;
    PlayerBody* body = nullptr;
    MobSim* mobs = nullptr;
    bool* free_fly = nullptr;
    // The paste path's writer, and the aim `/paste` anchors on. Null in a run with no world.
    VoxelEngine::BlockEditor* editor = nullptr;
    // The streamed world and the clock, for `/genstats`, `/locatebiome` and `/time`.
    StreamedWorld* world = nullptr;
    Environment* env = nullptr;
    // Set by `/texturepack`: the frame loop reloads the array before the next frame, and
    // clears it. The load has to be the driver's, because it owns the device and the pass.
    bool* texture_reload = nullptr;
};

// The frame loop's scripted steps, in two calls. The world's -- the paste, the fill demo, the
// deferred chat script and the bucket's item swap -- run after the tick; the frame's -- a
// texture array re-upload -- runs before the frame begins. None is the frame's order, so they
// live here and the driver keeps its one shape.
struct FrameScripts {
    PasteScript* paste = nullptr;
    bool fill_demo_done = false;
    bool chat_pending = false;
    bool* texture_reload = nullptr;
    const Options* options = nullptr;
    VoxelEngine::BlockEditor* editor = nullptr;
    Camera* camera = nullptr;
    StreamedWorld* world = nullptr;
    PlayerBody* body = nullptr;
    Hud* hud = nullptr;
    VoxelEngine::Inventory* inventory = nullptr;
    EditInput* edit = nullptr;
    TextureArray* textures = nullptr;
    Context* context = nullptr;
    // `--resize-after`: the window the step asks for a new size, and whether it has.
    Window* window = nullptr;
    bool resized = false;
};

// Fills the pointers above. `paste` and `texture_reload` are the loop's own, because the loop
// decides when the first is built and when the second is cleared.
FrameScripts make_frame_scripts(const Options& options, PasteScript& paste, bool* texture_reload,
                                VoxelEngine::BlockEditor* editor, Camera& camera,
                                StreamedWorld* world, PlayerBody* body, Hud& hud,
                                VoxelEngine::Inventory& inventory, EditInput& edit,
                                TextureArray& textures, Context& context, Window& window);
void step_world_scripts(FrameScripts& scripts, uint32_t frame);
void step_frame_scripts(FrameScripts& scripts);

// The pre-loop setup the driver hands off: the menu page a shot asks for and the settings
// rows a script sets, both through the menu's own path.
void apply_setup_edits(Hud& hud, const Options& options);

// The body's skin, once a run has its GPU resources: the file's four colours reach the
// third-person boxes, and `--skin-preview` hands the head's face to the HUD. Split here so
// the frame's own file stays under the line cap.
struct SceneResources;
void start_body_skin(SceneResources& resources, const Options& options);

// The loop's two one-line judgments: die and respawn, and hand the view to the far camera and
// back. The keys are the HUD's; what a press means is these.
void maybe_respawn(PlayerBody& body, Hud& hud);
void toggle_camera_view(Camera& camera);

// The frame's capture request, from the body, the free camera, the title and
// `--no-mouse-capture`, which vetoes it outright.
void step_capture(Window& window, const Hud& hud, const PlayerBody* body, bool free_fly,
                  bool title_up, bool no_capture);

// Fills the chat's hooks from the world above. `/tp` moves the body when there is one
// and the camera otherwise; `/summon` puts a body at the eye's feet; `/fly` flips the
// free camera; `/paste` plans at the aimed cell and writes through the editor; `/up`
// rises and puts glass under the feet; `/time`, `/locatebiome`, `/genstats`,
// `/clearmobs` and `/texturepack` ask the clock, the generator, the totals, the mobs and
// the texture source. Each answers with the line the log prints.
void install_chat(Hud& hud, const ChatWorld& world);

// `--chat-line`: each line goes through the box's own input and submit, and its answers
// are printed, so a headless run proves a command through the real hooks.
void run_chat_script(Hud& hud, VoxelEngine::Inventory& inventory,
                     const std::vector<std::string>& lines);

// `--mob-kill`: the first body dies once, after it stands, so its kit's drop is printed.
void maybe_kill_first(MobSim& mobs, ItemDrops& drops, bool wanted);

// The hurt overlay's strength: the hurt window, or the low-health beat under three hearts.
void feed_hurt(Hud& hud, const PlayerBody* body);

// The debug screen's key edge and the FPS window, once a frame, before the HUD draws.
void frame_debug(Hud& hud, Window* window, double dt);

// This frame's numbers for the F3 panel: the camera, the ring, the frame's own clock, the live
// entity count (bodies plus dropped piles) and the device's adapter and memory budget.
// Called every frame, but it publishes a whole snapshot 20 times a second (the game's F3
// cadence, with one-second frame averages) and only while the panel is open, so every row
// changes in the same frame. `streamed` may be null (a run without a world), `context` may be
// null in a probe, and the rows they cannot answer print a dash.
void feed_debug(Hud& hud, const Camera& camera, const Context* context, int32_t render_distance,
                double frame_ms, double gpu_ms, double cpu_ms, double gpu_wait_ms,
                int32_t entities, StreamedWorld* streamed, double day_time);

// The F3 mob page, the P page and the spike logger's frame sample: the crowd's numbers, the
// engine's report and the frame time, handed over once a frame. `streamed` is null in a run
// without a world, and the report's world rows then print a dash.
void feed_pages(Hud& hud, const MobSim& mobs, const Camera& camera, double frame_ms, double gpu_ms,
                int32_t draws, StreamedWorld* streamed, double seconds, Environment& env,
                int32_t held_block = 0,
                const std::vector<GpuPassTime>& gpu_passes = {});

// `--biome x,z` and `--nearest-biome <name>`: the answer, printed, and no window. Returns
// the process exit code.
int run_biome_probe(const Options& options);

// The chat's installed hooks, held by the driver for the run. Kept opaque here so the
// driver does not include the chat header for one pointer.
struct ChatSession;

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_SCENE_SESSION_HPP
