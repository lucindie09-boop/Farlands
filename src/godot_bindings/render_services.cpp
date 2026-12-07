#include "render_services.hpp"

namespace VoxelEngine {

RenderServices::RenderServices(godot::RID scenario, godot::RID viewport)
    : scenario_(scenario), viewport_(viewport), device_(scenario) {
    // The device measures only when a viewport is handed over, and the timing
    // flag is off until the debug screen asks: both are its own defaults, so
    // there is nothing to switch here. This constructor exists so the three
    // values are set in one place, in the order the device needs them.
    device_.set_viewport(viewport_);
}

} // namespace VoxelEngine
