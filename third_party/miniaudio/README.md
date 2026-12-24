# miniaudio

`miniaudio.h`, version 0.11.21, taken from <https://github.com/mackron/miniaudio> at tag
`0.11.21`. One header, no other files.

**Why it is here**: the game ships three `.mp3` files and nothing in the tree plays them. A client
needs a device and an mp3 decoder, and this is the smallest thing that gives both without a build
system of its own: one file, public domain (Unlicense or CC0, the header says which), and it opens
WASAPI on Windows, PulseAudio/ALSA on Linux and AAudio/OpenSL on Android, which is the set the
platform layer has to reach.

It is compiled exactly once, in `src/client/platform/vk_audio.cpp`, which defines `MINIAUDIO_IMPLEMENTATION`
before including it. Do not include it anywhere else.

Nothing under `third_party/` is project code: `cmake --build --preset debug --target sizecheck` and clang-tidy look at
`src/`, `tests/` and `tools/` only, and the file is not edited here. To update it, replace the file
with the next release's and change the version in this line.
