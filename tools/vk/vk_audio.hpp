#pragma once

// The sound device and the three clips, for the client that plays them.
//
// The rule of which sound an event makes is `core/sound_events.hpp`'s; this file is the host that
// turns it into audio, the same split as everywhere else in the tree. The device library is
// miniaudio (`third_party/miniaudio/`), compiled in exactly one place -- the `.cpp` beside this
// file -- so the header stays cheap to include and nothing else in the tree sees it.
//
// A run opens the device only when it asks (`--audio`): a measurement run should not touch the
// sound card, and a slow device is a stall in the frame it happens in.

#include "core/sound_events.hpp"

#include <memory>

namespace vk1 {
namespace detail {

class Audio {
public:
    Audio();
    ~Audio();
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;

    // Starts the device and loads the three clips. False, with the reason printed, when there is
    // no output device: a game with no sound still runs, so this is not fatal.
    bool open();
    void close();
    [[nodiscard]] bool ready() const;

    // Plays the sound the event makes (`core/sound_events.hpp`). Silent when the device is closed.
    void play(farlands::core::sound::Event event);

    // Loads every clip and prints what came out of it -- the file, its length in seconds and its
    // sample rate. This is the headless proof that the three .mp3 files really decode.
    bool probe();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// One per process: the block editor's own path reaches it without a new parameter through four
// layers of call. `audio()` is a function-local static, so the device is created on first use and
// closed when the process ends.
Audio& audio();

// What the two command-line flags ask for: `device` opens the sound device, `probe_only` decodes
// the three files without one. One call, because the scene has no line to spare.
void start_audio(bool device, bool probe_only, bool play_all);

} // namespace detail
} // namespace vk1
