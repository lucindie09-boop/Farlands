#ifndef FARLANDS_UI_BOOT_PHASE_HPP
#define FARLANDS_UI_BOOT_PHASE_HPP

// -----------------------------------------------------------------------------
// The five phases the game reports while the world comes up behind the title.
//
// The engine's boot scene starts the world on a thread in five named phases
// (`src/godot_bindings/boot_scene.cpp`): it reads the config, reads the save, generates
// chunks, lights them and meshes the first ones. V1 does not need the thread -- the
// streamer already fills the world while the title draws over it -- but it does need the
// same five names, because the title has to say what it is waiting for rather than show
// a bare world.
//
// This header is the names and their order and nothing else: the driver decides when a
// phase is done (the parent feeds it from the streamer's own counters) and this file
// cannot disagree with it about which one comes next.
// -----------------------------------------------------------------------------

#include <cstdint>

namespace farlands {
namespace ui {

enum class BootPhase : uint8_t {
    kConfig = 0,   // the block table and the data files
    kSave,         // the world file and its seed
    kGenerate,     // chunks filled
    kLight,        // sky and block light settled
    kFirstMesh,    // the first surfaces handed to the device
    kReady,        // nothing left to wait for
    kCount,
};

// The five phases a run reports, not counting `kReady`.
inline constexpr int32_t kBootPhaseCount = 5;

// The line the title draws under its footer: upper case, short, and the same words the
// game's boot screen uses.
[[nodiscard]] inline const char* boot_phase_label(BootPhase phase) {
    switch (phase) {
        case BootPhase::kConfig: return "READING CONFIG";
        case BootPhase::kSave: return "READING SAVE";
        case BootPhase::kGenerate: return "GENERATING TERRAIN";
        case BootPhase::kLight: return "LIGHTING CHUNKS";
        case BootPhase::kFirstMesh: return "BUILDING MESHES";
        case BootPhase::kReady: return "READY";
        case BootPhase::kCount: break;
    }
    return "";
}

// The phase after this one; `kReady` is the end and stays there.
[[nodiscard]] inline BootPhase boot_phase_next(BootPhase phase) {
    const int32_t next = static_cast<int32_t>(phase) + 1;
    return next >= static_cast<int32_t>(BootPhase::kCount) ? BootPhase::kReady
                                                           : static_cast<BootPhase>(next);
}

[[nodiscard]] inline bool boot_phase_ready(BootPhase phase) {
    return phase == BootPhase::kReady;
}

// How far along the five named phases this one is, 1..5: the title's line says
// "3 of 5" for GENERATING TERRAIN, so the count a person reads is not the enum's
// zero-based index.
[[nodiscard]] inline int32_t boot_phase_index(BootPhase phase) {
    return boot_phase_ready(phase) ? kBootPhaseCount : static_cast<int32_t>(phase) + 1;
}

} // namespace ui
} // namespace farlands

#endif // FARLANDS_UI_BOOT_PHASE_HPP
