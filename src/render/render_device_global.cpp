// The install point for the process's render device.
//
// This exists because the three places that would naturally own the pointer --
// ChunkManager's header, the controller's header and LodGrid's owner -- are all
// at the 500-line cap, and threading a parameter through them to reach the mesh
// code is a bigger change than the wiring it unblocks. The pointer is set once,
// by the node that owns the world, and never cleared: the device's lifetime is
// the process's.
//
// It is engine-free on purpose (the type is the interface's), so the test binary
// and the fuzz harnesses can link it. Nothing reads it yet: the call sites move
// one group at a time, and each one asks for the device through here when it
// does.

#include "render/render_device.hpp"

namespace VoxelEngine {
namespace render {
namespace {

// A pointer, not an object: a static of a device or a godot type would run its
// constructor at DLL load, before the gdextension table exists.
RenderDevice* g_device = nullptr;

} // namespace

void install_device(RenderDevice* device) { g_device = device; }

RenderDevice* installed_device() { return g_device; }

} // namespace render
} // namespace VoxelEngine
