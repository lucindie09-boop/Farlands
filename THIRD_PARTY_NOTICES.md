# Third-party notices

Farlands itself is licensed under the GNU General Public License v3.0 — see `LICENSE`.
The material below is included in the repository or sits beside it, and is listed here
with its own terms. Nothing in this file changes the GPL's terms for Farlands' own code.

## Fonts — SIL Open Font License

`assets/fonts/munro.ttf` is **Munro** version 1.00 (2007) by Ed Merritt / Ten by Twenty
(<https://www.tenbytwenty.com>), used unmodified and embedded in the game. It is
licensed under the **SIL Open Font License, Version 1.1**
(<https://openfontlicense.org>, the canonical text of the licence this font ships with).
The licence text is also in `assets/fonts/LICENSE-munro.txt`.

Under the OFL the font may be bundled and redistributed with software, including
commercially, provided it is not sold on its own and no reserved font name is used by a
modified version. The copy here is unmodified, so the reserved name stands as published;
if a modified version is ever added it must not be called "Munro".

## Third-party code

| Component | Files | Version | Author | Licence |
| --- | --- | --- | --- | --- |
| stb_truetype | `third_party/stb/stb_truetype.h` | 1.28 | Sean Barrett / RAD Game Tools | Public domain (Unlicense) or MIT, whichever you prefer |
| stb_image | `third_party/stb/stb_image.h` | 2.34 | Sean Barrett / RAD Game Tools | Public domain (Unlicense) or MIT, whichever you prefer |
| miniaudio | `third_party/miniaudio/miniaudio.h` | 0.11.21 | David Reid (mackron@gmail.com) | Public domain (Unlicense) or MIT-0, whichever you prefer |
| doctest | `tests/doctest.h` | — | Viktor Kirilov | MIT Software License |

- **stb** (<https://github.com/nothings/stb>) is two single-file headers. `stb_truetype.h`
  rasterizes `assets/fonts/munro.ttf` into the HUD glyph atlas in
  `src/client/ui/vk_ui_font.cpp`. `stb_image.h` decodes PNG, TGA and JPEG files in
  `src/client/render/vk_texture_image.cpp`. Each file carries its full dual-licence text
  at the end. See also `third_party/stb/README.md`.
- **miniaudio** (<https://github.com/mackron/miniaudio>) is one single-file header for
  audio playback and capture. It decodes the three shipped sound clips and opens the
  audio device in `src/client/platform/vk_audio.cpp`. The licence text is at the end of
  the header. See also `third_party/miniaudio/README.md`.
- **doctest** (<https://github.com/doctest/doctest>) is the single-header test framework
  used by `tests/`. Its header notes that parts are derived from Catch2 (Boost Software
  License 1.0) and lest; the header carries the copyright and licence notice.

## Assets authored for this project

Provenance as recorded in the files themselves:

| File | Origin |
| --- | --- |
| `assets/models/player.glb` | Modelled in Blockbench 5.1.6 (its glTF exporter names itself in the file); pivots re-baked by `tools/rebake_player_pivots.py` |
| `assets/models/source/runanimation.glb` | Exported from Blender (Khronos glTF I/O); a source file, loaded by nothing at runtime |
| `assets/sounds/bip.mp3`, `clop.mp3`, `pop.mp3` | Rendered in FL Studio (the files carry its LAME encoder tag) |

Block and liquid art is generated from this project's own `data/block_definitions.json`
tables (see `docs/rendering-notes.md`), not sampled from a texture pack.

## Minecraft

Farlands is an independent voxel game. No Minecraft code, model, texture, sound or data
file is in this repository. No Minecraft source code is copied, stored or distributed
by this project.

The third-person punch follows Minecraft's visible in-game behaviour — its timings, angles
and swing shape — observed by playing the game. The motion is implemented in this
project's own code and names (`HAND_SWING_*`, `_apply_hand_swing`, `SwingPivot`).
Numerical constants such as a 0.2 rad torso twist or a six-tick swing are functional
behaviour, not copied code.

`data/minecraft_blocks.json` is a lookup table of pre-flattening block *names and numeric
ids*, used to read build files exported by other tools (see
`docs/schematic-notes.md`). Names and ids are factual identifiers.

Minecraft is a trademark of Mojang Studios. This project is not affiliated with,
endorsed by, or sponsored by Mojang or Microsoft.
