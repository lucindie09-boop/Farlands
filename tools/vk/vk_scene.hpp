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
// the worker pool and upload it as it arrives (vk_stream.cpp). Neither shape culls
// and neither has a far field yet.
//
// The window is main's: it is created with GLFW_NO_API because a Vulkan surface
// needs no graphics context, and `run` borrows it and does not destroy it. The
// frozen declaration this replaces took no window, which left main unable to own
// the one platform object it should own.
// -----------------------------------------------------------------------------

#include <cstdint>

struct GLFWwindow;

namespace vk1 {

class ChunkPipeline;
class Context;
class TextureArray;
class VulkanRenderDevice;

namespace detail {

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
};

// Writes the column-major model-view-projection the render device takes.
void view_projection(float out[16], const Camera& camera, float aspect);

// WASD moves, Shift speeds up, Space/Ctrl rise and fall, the arrow keys look.
void update_camera(GLFWwindow* window, Camera& camera, double dt);

} // namespace detail

// Builds the context, the texture array, the pipeline and the device, uploads the
// region, then runs until the window closes. Returns a process exit code.
int run(GLFWwindow* window, int argc, char** argv);

} // namespace vk1

#endif // FARLANDS_VK_SCENE_HPP
