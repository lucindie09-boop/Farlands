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
// miniaudio is vendored and predates -Werror builds; its ALSA backend ignores a couple of
// read() results on purpose. The diagnostic is scoped to the include so nothing after it
// inherits the suppression.
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-result"
#endif
#include "third_party/miniaudio/miniaudio.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include "src/client/platform/vk_audio.hpp"

#include <cmath>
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

void Audio::play(farlands::core::sound::Event event) { play_at(event, listener_eye_); }

void Audio::set_listener(const farlands::Vec3& eye, const farlands::Vec3& forward) {
    listener_eye_ = eye;
    listener_forward_ = forward;
    if (!impl_->engine_open) {
        return;
    }
    // The first listener is the only one: a game has one pair of ears. miniaudio's own default
    // world up (0, 1, 0) is the one this world uses, so it is left alone.
    ma_engine_listener_set_position(&impl_->engine, 0, eye.x, eye.y, eye.z);
    ma_engine_listener_set_direction(&impl_->engine, 0, forward.x, forward.y, forward.z);
}

void Audio::play_at(farlands::core::sound::Event event, const farlands::Vec3& at) {
    ++asked_;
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
    // The sound is in the world, not in the mix: at `at`, heard from the listener, and fallen
    // off between the two distances the rule gives. `positioning_absolute` means the numbers are
    // world blocks rather than something relative to the camera.
    ma_sound_set_spatialization_enabled(clip, MA_TRUE);
    ma_sound_set_positioning(clip, ma_positioning_absolute);
    ma_sound_set_position(clip, at.x, at.y, at.z);
    ma_sound_set_attenuation_model(clip, ma_attenuation_model_inverse);
    ma_sound_set_rolloff(clip, 1.0f);
    ma_sound_set_min_distance(clip, farlands::core::sound::kHearNear);
    ma_sound_set_max_distance(clip, farlands::core::sound::kHearFar);
    if (ma_sound_start(clip) != MA_SUCCESS) {
        return;
    }
    ++played_;
    // A line per play: the device is the part a run cannot see, so the log says the call landed,
    // with where it came from and how far that is from the ears.
    const float dx = at.x - listener_eye_.x;
    const float dy = at.y - listener_eye_.y;
    const float dz = at.z - listener_eye_.z;
    std::printf("[v1] audio: %s at %.2f of full, %.2f blocks from the ears\n", sound.path,
                static_cast<double>(sound.volume),
                static_cast<double>(std::sqrt(dx * dx + dy * dy + dz * dz)));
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
