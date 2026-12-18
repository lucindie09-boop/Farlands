#ifndef FARLANDS_VK_SCENE_HPP
#define FARLANDS_VK_SCENE_HPP

// -----------------------------------------------------------------------------
// The V1 driver: a window, a fly camera, and chunks uploaded through
// `vk1::VulkanRenderDevice`. Agent D's file, with main.cpp.
//
// Two shapes of run, chosen with `--stream`. Without it V1 draws a fixed
// neighbourhood whose chunks are generated, lit and meshed once, before the loop
// -- the run that answered whether the core's data can be drawn with no engine in
// the link. With it the world is the game's: `ChunkWorld`, `WorldUpdater` and
// `MeshManager` keep a ring of chunks around the camera, generate and mesh it on
// the worker pool and upload it as it arrives (vk_stream.cpp), and, with `--far`,
// continues it past the loaded world with the game's own far field (`src/lod`) drawn
// through a second pipeline. Both shapes now cull: the device tests each chunk
// surface's box (`set_mesh_bounds`, placed by the drawable's transform) against the
// planes of the frame's own view-projection and records no draw for the ones wholly
// outside it. The far field's tiles are never tested -- they are four calls covering
// the horizon, and a box test on them could only remove the horizon.
//
// The window is main's: the seam creates it with no graphics context of its own
// because a Vulkan surface needs none, and `run` borrows it and does not destroy it. The
// frozen declaration this replaces took no window, which left main unable to own
// the one platform object it should own.
// -----------------------------------------------------------------------------

#include <cstdint>
#include <string>
#include <vector>

namespace VoxelEngine {
class BlockEditor;
}

namespace vk1 {

class ActionMap;
class ChunkPipeline;
class Context;
class Window;
class TextureArray;
class VulkanRenderDevice;

namespace detail {

// Radians per degree, shared by the camera and the driver's default pitch. It lived
// in vk_scene.cpp's anonymous namespace until the camera moved to vk_camera.cpp and
// two files needed it.
inline constexpr float kDegreesToRadians = 3.14159265358979323846f / 180.0f;

// Where the camera starts and how much was built: the driver prints these, so a
// run leaves evidence rather than just a window.
struct SceneBounds {
    // Columns on a side, after clamping: the driver prints what it actually built.
    int32_t columns = 0;
    int32_t chunks = 0;
    int32_t chunks_with_geometry = 0;
    int32_t surfaces = 0;
    // Where the build spent its time, in the order the stages run. They account for
    // the whole `built` total except the block-registry bootstrap, which happens
    // once before the first chunk.
    double generate_ms = 0.0;
    double light_ms = 0.0;
    double mesh_ms = 0.0;
    double upload_ms = 0.0;
    // The highest solid block found while scanning the region, so the camera can
    // start above the terrain instead of inside a hill.
    float surface_y = 0.0f;
    float centre_x = 0.0f;
    float centre_z = 0.0f;
};

// Generates, lights and meshes a `columns` x `columns` region and uploads every
// chunk through `device`. Defined in scene_chunks.cpp. `columns` is clamped to a
// range the one-shot upload can still finish; zero means the default.
SceneBounds build_chunks(VulkanRenderDevice& device, int32_t columns);

// A fly camera, in world units and radians. Yaw turns about +Y with zero looking
// down -Z; pitch is positive looking up.
struct Camera {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float yaw = 0.0f;
    float pitch = 0.0f;
    // The projection's far plane, in blocks. 4000 is the game camera's own plane
    // (the scene's Camera3D never sets `far`, so it is Godot's default) and the
    // clouds need it: the shell reaches ~3,300 blocks out. The far field RAISES it
    // while it is on, through its presenter (`lod::Presenter::ensure_far_plane`),
    // because a plane short of the horizon clips away geometry the mode spent quads
    // on; the presenter puts this value back when the mode goes off.
    float far_plane = 4000.0f;
    // 0 is the eye itself; 1 is the camera four blocks behind the eye, on the look ray;
    // 2 is the game's front view, four blocks in front looking back. The drawn camera
    // turns around for view 2 but the aim ray does not: the edit path aims from the eye
    // before `apply_third_person` runs, and `camera_forward` ignores the flip.
    int third_person_view = 0;
    // True only while the drawn basis is the front view's (the game's `from_euler(-pitch,
    // pi)`). `camera_axes` turns the drawn basis around; `camera_forward` stays the aim.
    bool view_flipped = false;
    // A hit's lean, applied to the drawn basis and not to the aim: a camera-frame 3x3
    // rotation in columns, identity when no hit is up. `PlayerBody` writes it from
    // `engine/player_damage.hpp`'s `hurt_lean_view` each frame.
    float lean[9] = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    // The camera effect's own offset, in metres, written before the frame is drawn and
    // taken back after it. Zero unless `--effect camera_jitter` asked for it.
    float jitter_x = 0.0f;
    float jitter_y = 0.0f;
    // One line a run, the first time the effect writes an offset: a still frame cannot show a
    // shake, so the wiring is what a run can prove.
    bool jitter_announced = false;
    // The free camera's blocks-per-second, the game's `fly_speed_`: 10 by default, and
    // `/fly N` sets it to 10*N (`chat_commands.cpp`'s kBaseFlySpeed). No sprint term --
    // the game's fly mode has none either.
    float fly_speed = 10.0f;
};

// The camera effect, once a frame: the offset for this step, or zero when the run did not
// ask for it. The offset is in the camera's own right and up, so a shake is a shake and not
// a slide along the world's axes.
void apply_camera_jitter(Camera& camera, const std::vector<std::string>& effects, float strength,
                         float rate, double seconds);

// The same shake, with the list and the pair read from the chain that owns them: the Shaders
// page's switch and its two rows live there.
class PostChain;
void apply_camera_jitter(Camera& camera, const PostChain& post, double seconds);

// 0 -> 1 -> 2 -> 0 (first, behind, in front). One place decides what the toggle cycles,
// so the driver does not repeat it.
void cycle_third_person(Camera& camera);

// Applies the requested view after the eye has been written for this frame: first person
// leaves the position alone, third person puts it `kThirdPersonOffset` back (view 1) or
// forward (view 2) along the look ray, pulled in before a solid cell when an editor is
// given. View 2 also flips the drawn basis to look back. The ray the edit path aims with
// stays the eye ray -- only the drawn camera moves. Call once per frame, after the body
// writes the eye and before the view-projection is built.
void apply_third_person(Camera& camera, const VoxelEngine::BlockEditor* editor);

// The scripted flight's speed, in blocks per second: one number for the loop that moves
// the camera and the summary that reports how far it got (vk_scene_report.cpp).
inline constexpr float kFlyBlocksPerSecond = 32.0f;

// A `--fly` / `--fly-seconds` run's clock. It starts only when `ready` (the streamed
// world has settled, or the fixed region's two warm-up frames are done), so the camera
// does not spend the fill flying and the flight frames are the frames the run measures.
// The distance moved is `dt` times the speed, so summing `dt` and stopping at `seconds`
// covers exactly the requested distance whatever the frame rate.
struct FlightRun {
    bool on = false;
    double seconds = 0.0;
    bool started = false;
    bool finished = false;
    float start_x = 0.0f;
    uint32_t frames = 0;
    double elapsed = 0.0;

    FlightRun(bool fly, double fly_seconds, float camera_x)
        : on(fly), seconds(fly_seconds), start_x(camera_x) {}

    void step(Camera& camera, double dt, bool ready) {
        if (!on || finished || (!started && !ready)) return;
        if (!started) {
            started = true;
            start_x = camera.x;
        }
        camera.x += kFlyBlocksPerSecond * static_cast<float>(dt);
        elapsed += dt;
        ++frames;
        if (seconds > 0.0 && elapsed >= seconds) finished = true;
    }
};

// `--cam yaw,pitch[,x[,z[,y]]]`: the camera values the command line asked for, in degrees
// and blocks. Applied AFTER the mode has placed the camera, so the flag has the last
// word: written before them once, `--stream` overwrote it and two views 600 blocks apart
// came back as the same picture.
inline void apply_cam_override(const float cam[5], int fields, Camera& camera) {
    if (fields >= 1) camera.yaw = cam[0] * kDegreesToRadians;
    if (fields >= 2) camera.pitch = cam[1] * kDegreesToRadians;
    if (fields >= 3) camera.x = cam[2];
    if (fields >= 4) camera.z = cam[3];
    if (fields >= 5) camera.y = cam[4];
}

// The `--fly` run's own line, printed after the loop: how far the scripted flight
// travelled, and its two counting bases -- the frames it flew, which start once the world
// settled, and the frames the run actually measured.
void print_flight_summary(const Camera& camera, float start_x, uint32_t frames_flown,
                          uint32_t measured_frames, float blocks_per_second);

// The projection's vertical field of view, in degrees. One constant for both places
// that need it: the view matrix, and the sky pass, which rebuilds a pixel's ray from
// the same tangent.
//
// 81.7 is the game's own number: `Main.tscn` gives its `Camera3D` `fov = 81.7`, and with
// Godot's default `keep_aspect` (KEEP_HEIGHT) that is the VERTICAL angle -- the docs say
// the default 75 is a vertical field of view. V1 drew 70 here, so its picture was
// narrower than the game's by nearly twelve degrees and the third-person body read
// bigger and closer than the body the game draws four blocks out.
inline constexpr float kFieldOfViewDegrees = 81.7f;

// The camera's three axes, unit length. The view matrix builds itself from them and so
// does the sky: a sky whose basis differs from the view's by a sign shows a horizon the
// world does not have.
void camera_basis(const Camera& camera, float forward[3], float right[3], float up[3]);

// The look direction the camera's yaw and pitch give, as a unit vector. One source for
// two callers: the view matrix walks the same basis, and the selection ray must go where
// the view looks or the crosshair marks something other than the block it hits.
void camera_forward(const Camera& camera, float out[3]);

// Writes the column-major model-view-projection the render device takes.
void view_projection(float out[16], const Camera& camera, float aspect);

// WASD moves, Shift speeds up, Space/Ctrl rise and fall, the arrow keys look. The
// keys come from the seam (vk_window.hpp), never from a library's codes.
void update_camera(vk1::Window* window, const vk1::ActionMap& actions, Camera& camera, double dt,
                   bool ui_open = false);

// Only the arrow-key look, for a caller that moves the camera by other means (the
// player body writes the eye; this turns it).
void update_look(vk1::Window* window, Camera& camera, double dt);

// The mouse's look: one accumulated movement in pixels, applied once through the engine-free
// rule in `core/look.hpp` (`yaw += dx * s`, `pitch -= dy * s`, clamped at the game's own 90
// degrees). The arrow keys above keep their own 89 degree clamp and are a separate path.
void look_from_delta(Camera& camera, double dx, double dy, float sensitivity);

} // namespace detail

// Builds the context, the texture array, the pipeline and the device, uploads the
// region, then runs until the window closes. Returns a process exit code.
int run(Window* window, int argc, char** argv);

} // namespace vk1

#endif // FARLANDS_VK_SCENE_HPP
