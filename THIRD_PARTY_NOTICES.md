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
source and no Minecraft asset, and the two dev-only reference trees are ignored by git
(see below).

The third-person punch was matched to Minecraft's *behaviour* — its timings, angles and
clock shapes — after reading a community-decompiled copy of the client. What this
project carries is the resulting motion, reimplemented in GDScript with its own names
(`HAND_SWING_*`, `_apply_hand_swing`, `SwingPivot`); the decompiled source itself is not
copied, stored or distributed here. Numerical constants such as a 0.2 rad torso twist or
a six-tick swing are functional facts, not protected expression.

`data/minecraft_blocks.json` is a lookup table of pre-flattening block *names and numeric
ids*, used to read build files exported by other tools (see
`docs/schematic-notes.md`). Names and ids are factual identifiers.

Minecraft is a trademark of Mojang Studios. This project is not affiliated with,
endorsed by, or sponsored by Mojang or Microsoft.

## Development-only references (not distributed)

Two reference trees were used while developing and are **ignored by git**
(`.gitignore`): `.freebuff/refs/` (third-party Java projects kept as reading material)
and `MCPipeline/` (decompiled Minecraft sources). Neither is tracked, built, packaged or
shipped, and neither may be committed.
