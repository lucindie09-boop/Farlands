#pragma once

// The three sounds the game ships and when each of them plays.
//
// `assets/sounds/` holds exactly three files -- `bip.mp3`, `clop.mp3` and `pop.mp3` -- and no code
// in the tree played any of them: the Godot build has no audio node, so there is no rule here to
// port, and this table is V1's own. It is written down in an engine-free directory anyway, for the
// same reason every other decision is: the sound a placement makes, and how loud, is a game rule
// and not a property of the client that plays it.
//
// The names are onomatopoeic and the mapping follows them: a block going in makes the `bip`, a
// block coming out makes the `pop`, and a footfall makes the softer `clop`.

#include <cstdint>

namespace farlands::core::sound {

enum class Clip : uint8_t { Bip, Clop, Pop };

// What the world asked for.
enum class Event : uint8_t {
    Place,   // a block went into a cell
    Break,   // a block came out of one
    Step,    // a footfall on solid ground
};

struct Sound {
    Clip clip = Clip::Bip;
    // The file, relative to the tree's root: the same path `res://` names in the game.
    const char* path = "assets/sounds/bip.mp3";
    // Multiplied into the device's own volume. A footfall is under the two edits on purpose: it
    // repeats far more often.
    float volume = 1.0f;
};

// The sound an event makes. Every event has one, so this cannot fail.
[[nodiscard]] constexpr Sound sound_for(Event event) {
    switch (event) {
        case Event::Place:
            return Sound{Clip::Bip, "assets/sounds/bip.mp3", 1.0f};
        case Event::Break:
            return Sound{Clip::Pop, "assets/sounds/pop.mp3", 1.0f};
        case Event::Step:
            return Sound{Clip::Clop, "assets/sounds/clop.mp3", 0.35f};
    }
    return Sound{};
}

// How a sound carries, in blocks: it is at full volume within `kHearNear`, and past
// `kHearFar` it is gone. A block edit happens within arm's reach and a footfall under the
// listener, so these are the numbers that make a distant placement quieter than a near one and
// leave the two close sounds alone. The falloff between them is the device's inverse model.
inline constexpr float kHearNear = 1.5f;
inline constexpr float kHearFar = 32.0f;

// The number of distinct clips: the file list's own length.
inline constexpr int32_t kClipCount = 3;

// The path of a clip, for a host that loads all three up front.
[[nodiscard]] constexpr const char* path_of(Clip clip) {
    switch (clip) {
        case Clip::Bip:
            return "assets/sounds/bip.mp3";
        case Clip::Clop:
            return "assets/sounds/clop.mp3";
        case Clip::Pop:
            return "assets/sounds/pop.mp3";
    }
    return "";
}

} // namespace farlands::core::sound
