# Possibilities

Ideas for the UI, most of them small and precise, in the spirit of the texel-accurate
debris floors: things that cost little and are felt every second of play. None of them
are tasks — [roadmap.md](roadmap.md) is the list of things that will be done, and an
item moves there when it gets picked up.

Swept on 2026-10-03; status refreshed for the standalone V1 client. What is in the tree
now: audio ships behind `--audio` through the miniaudio device in
`src/client/platform/vk_audio.cpp`, driven by the Place/Break/Step mapping in
`src/core/sound_events.hpp` (three clips: bip, pop, clop); inventory slots and menu rows
show tooltips through `src/client/app/vk_hud_overlay.cpp`; the selected item's name pops
above the hotbar in `src/client/app/vk_hud.cpp`; damage raises the red hurt edge with the
low-health heartbeat (`src/client/app/vk_hud_hurt.cpp`, `src/ui/hurt_beat.hpp`) and leans
the camera (`src/client/player/vk_player_body_motion.cpp`); icons pop and stack counts
sit on a drop shadow; the crosshair's contrast comes from the aimed block or the frame
behind it (`src/client/ui/vk_overlay_marks.cpp`, `vk_crosshair_target.cpp`); ten crack
stages (`assets/textures/animated/l0_sprite_01..10.png`) and block-coloured break chips
(`src/client/app/vk_break_chips.cpp`) ship. The numbered entries below keep the
original wishlist and say where each one stands.

---

1. **Sound — shipped, with room to grow.** The V1 client plays the three shipped clips:
   `Place` makes `bip.mp3`, `Break` makes `pop.mp3`, and a footfall makes the quieter
   `clop.mp3`, positional against the camera (`src/core/sound_events.hpp`,
   `vk_audio.cpp`). Still worth adding: one break noise per material family (stone, wood,
   glass, foliage) and a scroll click pitched by hotbar slot, rather than one generic
   clip per event.

2. **Item name popup above the hotbar on scroll — done.** `Hud::announce_held` /
   `Hud::frame` (`src/client/app/vk_hud.cpp`) draws the selected block or item name
   centred above the bar, fading out after the hold window on the drop-shadow and white
   ink art.

3. **Tooltips on inventory items — done.** `HudScreens::tooltip_lines`
   (`src/client/app/vk_hud_overlay.cpp`) reads the hovered hotbar, pack or crafting slot
   through `Inventory::tooltip_for`, and `HudEffects::draw_tooltip` draws the box beside
   the pointer; menu rows that carry a tooltip use the same box.

4. **Hurt feedback: a directional red vignette plus a crosshair kick — partly shipped.**
   The red edge vignette with the low-health beat and the camera's hurt lean ship
   (`src/client/app/vk_hud_hurt.cpp`, `src/engine/player_damage.cpp`'s lean rule). Still
   open: biasing the edge toward the side the blow came from, and the crosshair jumping
   out a texel and snapping back.

5. **A heartbeat in the healthbar — partly shipped.** The low-health two-thump heartbeat
   ships as a pulse in the red hurt edge (`src/ui/hurt_beat.hpp`,
   `vk_hud_hurt.cpp`), and damaged hearts shatter into shards. The heart row itself does
   not yet breathe or drift toward red under four half-hearts.

6. **A "stamp" on the craft output cell — still open.** Taking a craft spends the inputs
   and the output preview cell into shards (`HudEffects::spend_craft_icon`), but a
   successful craft does not punch the result in with a one-shot scale pop and a ring in
   the produced item's colour.

7. **A ghost recipe hint in empty craft cells — still open.** `data/recipes.json` and
   `RecipeBook::match_grid` already hold every recipe the 2x2 grid or 3x3 table can make;
   drawing a faint icon of what the current grid would produce is a lookup rather than
   new content.

8. **Stack count legibility — partly shipped.** Counts draw from
   `Hud::draw_slot_contents` (`src/client/app/vk_hud_inventory.cpp`) with the dark drop
   shadow, and an icon pops when its stack changes; the dark plate behind the number and
   the one-frame count-scale punch are still open.

9. **Crosshair grows corner brackets when something is targetable — still open.** The
   crosshair is configurable and its contrast follows the aimed block or the last frame
   (`src/render/crosshair_shape.hpp`, `src/client/ui/vk_overlay_marks.cpp`), but it does
   not yet change shape to brackets when a block is in reach.

10. **The viewmodel swing tightens with block hardness, and the block spits its own
    colour at each crack stage — partly shipped.** Breaking a block now sheds sixteen
    chips in the block's own side-texture colour (`src/client/app/vk_break_chips.cpp`),
    but they arrive on the break rather than at each crack stage, and the punch stays at
    a constant cadence while mining instead of tightening with the remaining hardness.

---

If only three get done: **4, 6, 10**. Each is self-contained, touches only client/UI
code, and lives in a loop that already runs every frame.
