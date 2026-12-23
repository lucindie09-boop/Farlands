#pragma once

// The one place a render device is constructed.
//
// A backend needs three things that only the live world has: the scenario its
// instances belong to, the viewport whose timing it reports, and a thread to be
// created on. Collecting them here means the mesh manager does not have to
// know any of that -- it holds a `render::RenderDevice*` and a
// `render::RenderStats*`, which is the whole of its interface to rendering.
//
// Constructed by the node that owns the world (ChunkManager::_enter_tree), once,
// and handed out; it is not a singleton and does not install itself.

#include "render/render_device.hpp"
#include "render_device_godot.hpp"

#include <godot_cpp/variant/rid.hpp>

namespace VoxelEngine {

class RenderServices {
public:
    RenderServices(const godot::RID& scenario, const godot::RID& viewport);

    RenderServices(const RenderServices&) = delete;
    RenderServices& operator=(const RenderServices&) = delete;

    // The process's one instance: built on first use and UPDATED on every later
    // call. ChunkManager::_enter_tree can run again under a different world or
    // viewport, and a device that kept the first pair would put every drawable it
    // made afterwards into a scenario the engine no longer draws. Never destroyed
    // (see the .cpp): its destructor would run after the gdextension table is gone.
    static RenderServices& ensure(const godot::RID& scenario, const godot::RID& viewport);

    [[nodiscard]] render::RenderDevice* device() { return &device_; }
    [[nodiscard]] render::RenderStats* stats() { return &device_; }
    [[nodiscard]] godot::RID scenario() const { return scenario_; }
    [[nodiscard]] godot::RID viewport() const { return viewport_; }

private:
    godot::RID scenario_;
    godot::RID viewport_;
    // Declared last so the members above are already valid when it is built.
    GodotRenderDevice device_;
};

} // namespace VoxelEngine
