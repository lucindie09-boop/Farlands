# stb

Two headers from <https://github.com/nothings/stb>, both public domain (or MIT, the header says
which):

| file | version | what it does here |
| --- | --- | --- |
| `stb_truetype.h` | 1.28 | rasterizes `assets/fonts/munro.ttf` into the HUD's glyph atlas (`src/client/ui/vk_ui_font.cpp`) |
| `stb_image.h` | 2.34 | decodes PNG, TGA and JPEG (`src/client/render/vk_texture_image.cpp`) |

**Why they are here**: both jobs were done by Windows until the platform step -- `AddFontResourceEx`
plus `GetGlyphOutline` for the font, and Windows Imaging Component for the images -- so a build on
any other platform had no text and a checker in place of every texture. These two are the smallest
thing that removes that: header-only, no build system, no link library, and no engine.

Each is compiled in exactly one translation unit, the `.cpp` named above, which defines the
implementation macro before including it. Do not include either anywhere else.

Nothing under `third_party/` is project code: `cmake --build --preset debug --target sizecheck` and clang-tidy look at `src/`,
`tests/` and `tools/` only, and these files are not edited here. To update, replace the file and the
version in this table.
