#include "render_services.hpp"

namespace VoxelEngine {

RenderServices::RenderServices(const godot::RID& scenario, const godot::RID& viewport)
    : scenario_(scenario), viewport_(viewport), device_(scenario) {
    // The device measures only when a viewport is handed over, and the timing
    // flag is off until the debug screen asks: both are its own defaults, so
    // there is nothing to switch here. This constructor exists so the three
    // values are set in one place, in the order the device needs them.
    device_.set_viewport(viewport_);
}

RenderServices& RenderServices::ensure(const godot::RID& scenario, const godot::RID& viewport) {
    static RenderServices* instance = nullptr;
    if (instance == nullptr) {
        instance = new RenderServices(scenario, viewport);
    } else {
        // A second _enter_tree: the world or the viewport changed underneath us.
        instance->device_.set_scenario(scenario);
        instance->device_.set_viewport(viewport);
        instance->scenario_ = scenario;
        instance->viewport_ = viewport;
    }
    return *instance;
}

} // namespace VoxelEngine
