// The sound device: miniaudio, the three clips, and one play call per game event.
//
// This is the only file that compiles `miniaudio.h`, because the header defines the whole library
// once (MINIAUDIO_IMPLEMENTATION). It picks its own backend -- WASAPI here, PulseAudio or ALSA on
// Linux, AAudio or OpenSL on Android -- so the platform layer buys sound with the same file that
// already decodes mp3.

#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_FLAC
#define MA_NO_VORBIS
#define MA_NO_WAV
#include "third_party/miniaudio/miniaudio.h"

#include "tools/vk/vk_audio.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {

namespace {

constexpr int32_t clip_index(farlands::core::sound::Clip clip) {
    return static_cast<int32_t>(clip);
}

} // namespace

struct Audio::Impl {
    ma_engine engine{};
    bool engine_open = false;
    ma_sound sounds[farlands::core::sound::kClipCount]{};
    bool loaded[farlands::core::sound::kClipCount]{};
    int32_t sample_rate = 0;
};

Audio::Audio() : impl_(std::make_unique<Impl>()) {}

Audio::~Audio() { close(); }

bool Audio::open() {
    if (impl_->engine_open) {
        return true;
    }
    if (ma_engine_init(nullptr, &impl_->engine) != MA_SUCCESS) {
        std::printf("[v1] audio: no output device, sound stays off\n");
        return false;
    }
    impl_->engine_open = true;
    impl_->sample_rate = static_cast<int32_t>(impl_->engine.sampleRate);

    const farlands::core::sound::Clip clips[farlands::core::sound::kClipCount] = {
        farlands::core::sound::Clip::Bip, farlands::core::sound::Clip::Clop,
        farlands::core::sound::Clip::Pop};
    int32_t loaded = 0;
    for (const farlands::core::sound::Clip clip : clips) {
        const int32_t index = clip_index(clip);
        const char* path = farlands::core::sound::path_of(clip);
        // Decode up front: a clip that decodes on its first play puts the decode in a frame.
        if (ma_sound_init_from_file(&impl_->engine, path, MA_SOUND_FLAG_DECODE, nullptr, nullptr,
                                    &impl_->sounds[index])
            != MA_SUCCESS) {
            std::printf("[v1] audio: could not load %s\n", path);
            continue;
        }
        impl_->loaded[index] = true;
        ++loaded;
    }
    std::printf("[v1] audio: device %d Hz, %d of %d clips\n", impl_->sample_rate, loaded,
                farlands::core::sound::kClipCount);
    std::fflush(stdout);
    return true;
}

void Audio::close() {
    if (!impl_) return;
    for (int32_t i = 0; i < farlands::core::sound::kClipCount; ++i) {
        if (impl_->loaded[i]) {
            ma_sound_uninit(&impl_->sounds[i]);
            impl_->loaded[i] = false;
        }
    }
    if (impl_->engine_open) {
        ma_engine_uninit(&impl_->engine);
        impl_->engine_open = false;
    }
}

bool Audio::ready() const { return impl_ && impl_->engine_open; }

void Audio::play(farlands::core::sound::Event event) {
    if (!impl_->engine_open) {
        return;
    }
    const farlands::core::sound::Sound sound = farlands::core::sound::sound_for(event);
    const int32_t index = clip_index(sound.clip);
    if (!impl_->loaded[index]) {
        return;
    }
    ma_sound* clip = &impl_->sounds[index];
    // Restart from the top: a fast click of two blocks in one frame plays the sound twice.
    ma_sound_seek_to_pcm_frame(clip, 0);
    ma_sound_set_volume(clip, sound.volume);
    ma_sound_start(clip);
    // A line per play: the device is the part a run cannot see, so the log says the call landed.
    std::printf("[v1] audio: %s at %.2f of full\n", sound.path, static_cast<double>(sound.volume));
    std::fflush(stdout);
}

bool Audio::probe() {
    // The device is not needed to decode: the decoder's answer is what a headless run can check.
    ma_decoder decoder{};
    if (ma_decoder_init_file(farlands::core::sound::path_of(farlands::core::sound::Clip::Bip),
                             nullptr, &decoder)
        != MA_SUCCESS) {
        std::printf("[v1] audio: the decoder did not open the first clip\n");
        return false;
    }
    ma_decoder_uninit(&decoder);

    const farlands::core::sound::Clip clips[farlands::core::sound::kClipCount] = {
        farlands::core::sound::Clip::Bip, farlands::core::sound::Clip::Clop,
        farlands::core::sound::Clip::Pop};
    for (const farlands::core::sound::Clip clip : clips) {
        ma_decoder one{};
        const char* path = farlands::core::sound::path_of(clip);
        if (ma_decoder_init_file(path, nullptr, &one) != MA_SUCCESS) {
            std::printf("[v1] audio: %s did not decode\n", path);
            continue;
        }
        ma_uint64 frames = 0;
        ma_decoder_get_length_in_pcm_frames(&one, &frames);
        ma_uint32 rate = 0;
        ma_uint32 channels = 0;
        ma_decoder_get_data_format(&one, nullptr, &channels, &rate, nullptr, 0);
        const auto rate_f = static_cast<double>(rate);
        std::printf("[v1] audio: %s is %.2f s at %.0f Hz, %d channel(s)\n", path,
                    rate_f > 0.0 ? static_cast<double>(frames) / rate_f : 0.0, rate_f,
                    static_cast<int>(channels));
        ma_decoder_uninit(&one);
    }
    std::fflush(stdout);
    return true;
}

Audio& audio() {
    static Audio instance;
    return instance;
}

void start_audio(bool device, bool probe_only, bool play_all) {
    if (probe_only) {
        audio().probe();
    }
    if (device && audio().open() && play_all) {
        audio().play(farlands::core::sound::Event::Break);
        audio().play(farlands::core::sound::Event::Place);
        audio().play(farlands::core::sound::Event::Step);
    }
}

} // namespace detail
} // namespace vk1
