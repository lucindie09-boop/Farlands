#pragma once

#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/dictionary.hpp>

namespace VoxelEngine {

// The check the seam's "byte-identical" claim needs, runnable before anything
// moves: build one chunk surface the way mesh_manager_upload builds it today, and
// the same surface through GodotRenderDevice, then compare what the engine
// actually holds -- the surface format flags and every array.
//
// It exists as a bound class rather than a doctest because only the engine can
// answer what a surface turned out to be; the test binary has no server. Call it
// from a probe:
//
//     var probe = ClassDB.instantiate("RenderSeamProbe")
//     print(probe.compare_chunk_surface())
class RenderSeamProbe : public godot::Object {
    GDCLASS(RenderSeamProbe, godot::Object)

protected:
    static void _bind_methods();

public:
    // Returns {ok, format_engine, format_device, surfaces_equal, arrays_equal,
    // vertices, indices, device_handles_freed, detail}. `ok` is the whole answer.
    godot::Dictionary compare_chunk_surface();
};

} // namespace VoxelEngine
