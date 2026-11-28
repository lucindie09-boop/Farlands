# Third-party notices

Farlands itself is licensed under the GNU General Public License v3.0 — see `LICENSE`.
The material below is included in the repository or sits beside it, and is listed here
with its own terms. Nothing in this file changes the GPL's terms for Farlands' own code.

## Fonts — SIL Open Font License

`assets/fonts/munro.ttf` is **Munro** version 1.00 (2007) by Ed Merritt / Ten by Twenty
(<https://www.tenbytwenty.com>), used unmodified and embedded in the game. It is
licensed under the **SIL Open Font License, Version 1.1**
(<https://openfontlicense.org>, the canonical text of the licence this font ships with).

Under the OFL the font may be bundled and redistributed with software, including
commercially, provided it is not sold on its own and no reserved font name is used by a
modified version. The copy here is unmodified, so the reserved name stands as published;
if a modified version is ever added it must not be called "Munro".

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

Farlands is an independent voxel game. **No Minecraft code, model, texture, sound or
data file is in this repository**: `git ls-files` reaches no Mojang file, no `.java`
source and no Minecraft asset, .

The third-person punch follows Minecraft's visible in-game behaviour, observed by playing the game. The motion is implemented in this project's own code and names.

`data/minecraft_blocks.json` is a lookup table of pre-flattening block *names and numeric
ids*, used to read build files exported by other tools (see
`docs/schematic-notes.md`). Names and ids are factual identifiers.

Minecraft is a trademark of Mojang Studios. This project is not affiliated with,
endorsed by, or sponsored by Mojang or Microsoft.
