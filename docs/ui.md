# UI (GDScript)

The Godot-side UI: what each script owns, and the pieces of it that are more than a
screen (the shader-effect stack, the animated-liquid tools, the model previews).

## HUD, chat and menus

- `chat.cpp` — Chat system with autocomplete: ghost text suggestions with pulsing effect, tab
  cycling through completions, up/down arrow navigation, hold-to-cycle, parameter hints for
  commands, command execution (`/help`, `/give` with unlimited count, `/tp`, `/fly`,
  `/time set` and `/time speed`, `/clearchat`, `/clearinv`, `/version`), mouse wheel scrolling
  for chat history, caret blink,
  wrapped messages with proper input box anchoring
- `Hotbar` (native, `src/godot_bindings/hotbar*.cpp`) — Hotbar UI with mouse wheel cycling, click-to-hold block selection; when the
  last of a stack is spent, the icon it was drawn as comes apart into its own pixels through
  the native `UIShatter` (sampled down to the 16 units it is drawn at, so a shard is the same
  block a heart breaks into); a slot whose count goes UP plays the arrival pop instead (a 22%
  swell of its icon about its centre, settling over 0.18 s), which is the receiving half of the
  native `UIIconThrow` and lands a pickup in the bar. Changing the selection says what you took
  hold of: the item's name (`src/ui/item_names.hpp`) centred over the bar in 10-unit text - 20 px at the
  default scale of 2, where Munro's letters rasterise **14 px tall** (the size is chosen by the
  ink, not the font's line box: 14 px of font is 10 px of ink); drawn uniformly, never stretched
  - its top 30 units (60 px at that scale) above the bar's own top edge, held for 2.5 s and fading
  out over its last half second. The slot the game starts on says nothing, but both a selection
  change and something ARRIVING in the slot already selected (a pickup, a craft) raise the name,
  and the stack leaving that slot - dropped or spent - clears it in the same frame
- `UIShatter` (native, `src/godot_bindings/ui_shatter.cpp`) — The shatter's motion, shared: a
  caller hands over a piece of art's texel mask
  (built by `mask_from_texture`, or a `freed` difference of two masks for what one hit took
  away), where the art is drawn and in what colour, and the helper throws one shard per texel up
  and out, drops them by gravity and draws them from the caller's `_draw()`
- `src/godot_bindings/block_icon_art.cpp` — Block icons as pixels, for every surface that shatters one: the
  isometric
  render (or the block's own texture) sampled down to the 16 units an icon is actually drawn at,
  so a shard is a whole block of the icon rather than a piece of a 300-unit render, cached per
  block id and carrying each texel's own colour
- `healthbar.cpp` — Health bar UI: 10 hearts above the hotbar's left edge, each its own 9 units
  on an 8-unit pitch (neighbours share their outline column), full/half/empty sprites resolved
  from the half-heart count polled
  off `PlayerController.get_health()`. A hit that takes red off a heart drops it: every red
  texel
  the old state had and the new one doesn't leaves as a shard of its own through the native
  `UIShatter` (see [gui-notes.md](gui-notes.md))
- `airbar.cpp` — Air bubbles: 10 bubbles above the hotbar's right edge, drawn only while the
  breath is not full (the eye under a liquid), the same 9-unit sprite on an 8-unit pitch as the
  hearts, right-aligned in the hotbar's 81-unit row. Each bubble is one tenth of
  `get_max_air()`,
  polled from `PlayerController.get_air()`; a depleted slot is the same `bubble.png` under a
  dark
  modulate
- `debug_screen.cpp` — The F3 debug screen, in three sections. **P**, while it is up, replaces
  the whole readout with the engine's own performance report
  (`ChunkManager.get_performance_report`): GENERAL, PERFORMANCE and SPECS all step aside,
  because the report is the only thing being read while it is up, and P again or F3 puts them
  back. Nothing calls the engine while it is down. The report is ~105 fixed-width lines, more
  than a screen holds at the F3 size, so `_layout_report` takes the widest layout that fits and
  then the largest whole pixel size at it: two columns at every GUI scale, each in a fixed half
  of the screen (left margin, and the middle), so the page spans the screen rather than
  stopping in its middle and nothing slides sideways as the numbers change width. One column is
  only used when two do not fit at any size; preferring the fewest columns took one at font 7
  over two at font 12 and left the right half empty. The break is each column's even share of
  the lines (52/52 on the page), a section marker within two lines of it winning, so a
  break usually still lands between sections. Each `--- Section ---` marker is drawn as a
  heading in the same dimmer colour as GENERAL and PERFORMANCE, its dashes stripped, with its
  rows under it in white. The right column is the left one mirrored: its labels are
  right-aligned, and each row is turned round (`_mirror_report_line`) so the counter's name ends
  at the right wall with its numbers running out to the left of it. That search is cached: the
  pairing that fitted is reused and measured once per refresh (4-8 ms for the ~15 labels), because
  running the whole search every 2 s was a 57-63 ms hitch of the panel's own. A pairing that no
  longer fits is stepped down one font pixel at a time (a few ms a step) rather than searched
  for from the top. Its first line is the build time.
  The page's last section is **Mobs** (`_mob_block`), the rows F3 used to carry. `Mob draw` is the
  crowd's own body pass — the batch's pose call and its draw, timed in `body_batch.gd` and diffed
  here the same way; it is the one number that separates a crowd's per-mob cost into its body and
  the mobs' own AI, and it carries the bodies it drew (`2.130 ms (21.3 us a body)`). `Mob update`
  is the other half of a render frame: every drawn body's own `_process` — the position
  interpolation and `_turn` — summed over the render frames between two readings
  (`0.038 ms (0.4 us x 100 bodies)`); a parked body leaves it once the turn it parked in has
  settled, and it does not care where the camera points. `Mob lights` is the torch gather
  (native `MobLights`, `src/godot_bindings/mob_lights_gather.cpp`), also per render frame: the gather walks the ~25 torch-carriers a 10 Hz rescan
  found, tests each on its body against the camera's frustum, and the push
  (`set_entity_lights`, which rebuilds two padded arrays and writes eight uniforms across the
  terrain and water materials) is clocked separately. The fraction counts LIGHTS, not goblins —
  each carrier is a nine-block sphere round its feet, so a crowd under a sky-facing frame reads all
  of them in frustum. `Sleep policy` is the crowd's native sleep policy (`MobSleep`), one native
  call a physics frame for every body, read as `MobCrowd.sleep_usec` diffed over the frames since
  the last reading; with it on, `Mob phases`' `poll` and `hold` buckets are inside it and read
  zero. `World tick` is one physics tick of the main thread — every goblin, the player, the crowd
  and the engine's own dispatch — bracketed by two marker nodes at `process_physics_priority`
  -2000 and +2000 and averaged over the last half second; it says what share of the step it is,
  because a bare millisecond beside a 60 Hz tick is the number that misled. The engine's own
  `TIME_PHYSICS_PROCESS` over-reported by about 2.4x (1.68 ms against 689 us at 69 goblins) and is
  not used. `Asleep: N / M` is how many bodies the sleep policy has parked — no route, no plan, no
  enemy, standing, outside the awake line — against the bodies the batch draws: whichever comes
  first of forty blocks and `MobCrowd.SLEEP_BUDGET` (twenty-four bodies ranked by distance), a body
  needs five seconds idle before it may park, is woken for a two-second glimpse every twenty, and
  past seventy-two blocks is not woken until something happens. `Mob physics: N us (X us x M
  awake)` is the bodies' own `_physics_process` time (`MobCrowd.profile_usec`) over the awake
  bodies — the number a probe cannot take, because a probe's crowd stands on flat ground near
  nothing — and read against `World tick` it separates the crowd from the world under it.
  `Mob phases` is that same total broken into a body's frame: `tick` (itself `push` + `decide`),
  `steer`, `step` and `rest` (itself `poll` + `hold` + `drain` + `gap`), where
  `tick + steer + step + rest` equals `Mob physics` and `poll + hold + drain + gap` equals `rest`;
  `rest` is what every body pays every frame whether it thinks or not, and `gap` is the part the
  buckets did not claim, so the subtotals cannot disagree with their parent silently.
  **GENERAL**: FPS (frames counted over a whole second, not `Performance.TIME_FPS`), XYZ to three
  decimals, speed in blocks per
  second (measured from how far the body moved between two readings over the wall clock between
  them, at the 20 Hz readout rate; the sim's velocity cannot answer it, because flying moves the
  node straight to its new position and hands the sim a reset, so `get_velocity` reads 0 for the
  whole flight), the world's clock as `HH:MM` (from `day_time`, where 0 is midnight and 0.25
  is 06:00), the biome under the body, how many entities are ALIVE (`Entities: N`, counted from
  the tree over `ENTITY_GROUPS` — the `goblin` and `dropped_item` groups today, so another mob is
  one more entry and its bodies are counted the moment they exist; a dead body is freed and leaves the count on the next
  readout, which the old `Mobs: N` from the batch's `used_slots` did not do — that was a slot
  high-water mark and stayed at the spawn's peak) and the
  render distance in both the chunks it is set in (`ChunkManager.render_distance`, read live
  because the settings menu can change it) and the blocks it streams. The biome comes from
  `ChunkManager.get_biome_at`, which asks the same height-estimator generator generation uses,
  and
  is resampled only when the body crosses into another column — one sample is a whole column's
  climate and lattice work, not something to repeat at 20 Hz. **PERFORMANCE**: frame time, the
  CPU cost of that frame and the rest of it, this process's own CPU and GPU utilization (its
  share of the machine, so another application cannot move the rows), the
  engine's VRAM in use against the card's total and as a share of it (`512 / 8192 MB (6%)`; the
  used figure alone when the capacity is unknown), and the engine's static memory against the
  machine's RAM. The crowd's own rows are not here: `Mob draw`, `Mob update`, `Mob lights`,
  `Sleep policy`, `World tick`, `Asleep`, `Mob physics` and `Mob phases` are the report page's
  **Mobs** section (above), because F3 is the glance and those are the numbers read one at a
  time. Godot's `TIME_PROCESS` row was removed
  for lying: it read 8 ms under a 3.50 ms frame, so it is not a frame-bounded cost. `CPU time`
  is the controller's own per-frame C++ work — the perf report's `process_total`, read from its
  process clock (`ChunkManager.get_process_clock`, an exact cumulative count the screen diffs).
  `GPU time` prefers the engine's measured render time for the window viewport
  (`viewport_get_measured_render_time_gpu`, with the measurement switched on in `_ready`),
  because
  that is the card's own work and does not include v-sync's idle wait. When it reads 0 — a
  headless dummy driver, or a driver that reports no timestamps — the row falls back to the
  frame
  time less `CPU time` and says `(est)`, since that remainder also carries the script layer and
  any waiting. Both are averaged over the same one-second window as the rate and the frame time,
  because a rate from one second beside a cost from the last 50 ms is two pictures of one frame.
  SPECS's
  RAM row follows the same rule: the total from `OS.get_memory_info()` is the capacity, and the
  generation, rated speed and module sizes come from the firmware's own Memory Device records
  (SMBIOS type 17, `src/debug/smbios_memory.hpp`) — unreadable on Linux without root, where the
  row is the capacity alone. **SPECS**: CPU name + core count, GPU vendor +
  adapter, RAM as capacity plus the modules' own specification (`32 GB DDR4-3200 (2x16 GB)`,
  from the firmware's SMBIOS table), and the build's version (which is where the version lives
  now, not a header).
  GENERAL and PERFORMANCE stack on the left under their own headings; SPECS hangs on the right
  edge with right-aligned rows. Each section is its own container, so the gap between sections
  is the column's separation and a heading cannot drift away from its body. Cadence is
  deliberate: GENERAL and PERFORMANCE are recomposed once per simulation tick — 20×/s, which is
  as often as any of those values can change, driven by a `delta` accumulator of `1/20` s
  (no tick counter is exposed) that subtracts rather than resets so it keeps the tick rate's
  phase — while FPS and frame time are published once per whole-second window, and SPECS is read
  once. CPU and GPU utilization are the numbers Godot does not have, and both are this process's
  own share rather than the machine's: the native `SystemStats` object
  (`src/debug/system_stats_*`) puts `GetProcessTimes` against the performance counter on Windows
  and `/proc/self/stat` against the monotonic clock on Linux, normalising by the core count so
  the
  row is a share of the whole machine (four busy threads on eight cores reads 50%, eight reads
  100%), and sums only the PDH "GPU Engine" instances whose names carry this process's pid. The
  Linux GPU row reads `-` instead: its DRM busy file is the whole card's, and other applications
  would move it. The VRAM total is the other number Godot has no monitor for —
  `RENDER_VIDEO_MEM_USED`
  is what the engine allocated and there is nothing to read it against — so the same object asks
  DXGI for the adapter's dedicated memory on Windows (the largest non-software adapter, which is
  the card a game runs on when a laptop has two) and reads the DRM `mem_info_vram_total` file on
  Linux (amdgpu/radeon only), once per session. The object is instantiated through
  `ClassDB` so an older DLL leaves both rows at `-` instead of failing. VRAM also reads `-`
  where the renderer reports no video memory (headless). Session state only, gameplay only (the
  mouse must be captured, like the other debug keys), and it hides `FPSCounter` while it is up
  because the counter sits in the same corner; the node is hidden at the title with the rest of
  the HUD
- `death_screen.cpp` — Death overlay: "You died!" + Respawn button, shown on the
  `PlayerController.died` signal and hidden on `respawned`
- `src/godot_bindings/menu_layer.cpp` — The title screen and the transition, as one autoload `CanvasLayer` above
  the HUD. It arms itself only when `SceneTree.current_scene` is the world (so a probe's
  hand-made fixture never gets a menu), hides the gameplay HUD, freezes the player through the
  existing `set_settings_open` gate, and drifts the body slowly so the backdrop is not a still
  frame. CONTINUE / PLAY is decided by whether `world.meta` existed *before* this launch, since
  the world behind the title is already running and writes it. It also owns the world list
  (`_worlds()`): one entry today, because the engine keeps a single save at a fixed path
- `src/godot_bindings/title_screen.cpp` — Wordmark, the five-row action list, the update log and the footer, in
  units: a scrim of squares, each its own flat tone — one plate darkening only the left column,
  0.58 at the edge easing to nothing just past the buttons, every square ±0.06 of its own noise
  — with squares lifting off it at random and blowing to the right while the holes fade back in
  — plus one accent (mixed with the world's own sky warmth) for the
  focused row's bar, and the wordmark's rule in steel: the column's full width, four 1-unit
  bevel
  bands from `#a6adb4` down to `#2b2f35` (the buttons' near-neutral grey, not a blue of its
  own), a
  1-unit black rim and a point 8 units in at each end —
  and one wide diagonal of violet light travelling
  along the three cards' bevels (`assets/shaders/ui_sheen.gdshader`, additive and faint,
  ring-only; always on since
  the Reduce Motion setting was removed). It crossed the rows and the wordmark in earlier builds and both were
  removed - the rows because a band over a 40-unit face reads as a texture against the row's own
  colour signal, the title because a word being travelled through is motion in the middle of the
  thing being read - so the cards' frames are the only surface it is on now. The rows are real
  `Button`s so mouse hover, keyboard focus and gamepad focus all come from the engine; hover
  moves
  the focus rather than sitting beside it, and focus is restored on every open. The column is
  CONTINUE/PLAY,
  SINGLEPLAYER, MULTIPLAYER, SETTINGS, QUIT, starting 22 units under the wordmark's underline;
  the right-hand column is the profile card (the player's own skin head, a name, one state and
  three flat rows that answer in the footer) with the update log under it, read from
  `data/changelog.json`; SINGLEPLAYER swaps the column for the world list as a second PAGE of
  the same screen (rows per save plus BACK, the footer becoming the focused world's seed and
  last save), and MULTIPLAYER says it is not in this build in the footer for three seconds
- `ui_block_curtain.cpp` — The screen-change cover: twelve columns of **rigid bodies** are let go
  above the top edge, fall under gravity, collide with each other and with a floor and two
  walls,
  pile up and hold, then drop away when the floor is removed. Every part is the engine's
  physics:
  released at rest, per-block mass and a slow tumble, friction 0.98, no restitution and almost
  no
  air drag, plus a landing rule (within 8 px of where it was for 0.06 s while supported, and not
  while being crushed into a neighbour) that freezes each block into the pile as it lands. The
  pile is "settled" when its top edge has stopped climbing and 90% of the sheet is on screen, so
  the hold follows geometry rather than a timer. It then stops being a pile: each square swells
  where it landed, and keeps swelling until a **scanline pass** proves every horizontal line
  across
  the viewport is covered with no gap — a sampled grid can step over a crack, which is how a
  wall
  that measured 99.9% still showed the world in one — at a size measured for the pile, 1.6–1.9
  of a
  cell. The pile is then replaced by a lattice that tiles the screen exactly — invisible,
  because
  both are pure black — and that lattice is what drops, one cell at a time from the bottom up,
  with
  drift and spin, so the wall comes apart into cubes instead of sliding down as a sheet. Both
  the
  settle and the swell carry wall-clock fuses, so no environment can leave the transition
  waiting
  for a click. It runs its own physics at 300 Hz while up (a 3,100 px/s landing is 52 px per
  tick
  at 60) and restores the project's rate afterwards, with a raised per-frame step ceiling so a
  slow
  frame does not run the fall in slow motion, and keeps the collider at 0.86 of the drawn
  square,
  drawn at 0.92 of a cell while falling — both invisible under pure black, and together what
  lets 96
  hard squares rest as a wall. `skip(from)` is the escape hatch: the lattice goes up at once and
  is
  **thrown outward from `from`** (the press point) in under a second. `play_cover(true)` is the
  fade form the removed Reduce Motion setting used: no bodies and no lattice at all
- `inventory.cpp` - Full inventory screen with drag-drop stack movement, shift-click
  quick-transfer, RMB drag-place, LMB drag-collect, scroll wheel quick-transfer, double-click
  gather; live 2×2 crafting grid + output preview (click/drag/shift/scroll interactions mirrored
  on the crafting cells; shift-click output crafts as many as possible). Icons are tracked per
  slot, and one that is spent -- a stack emptied, a cell drained by a craft, a preview the
  ingredients no longer support -- comes apart through the native `UIShatter` (see
  [gui-notes.md](gui-notes.md)).
  The whole grid is one control, so the hovered slot's **tooltip** is that control's own
  `tooltip_text` (`_update_tooltip`): the item's name, title-cased, then what it states about
  itself in Minecraft's own shape - a grey "When in main hand:" header and the attack damage
  it states in the attribute blue `#447FFF`, every number read from `items.json`
  (`_tooltip_for`) - and nothing while a stack rides the cursor. One line is centred; a
  multi-line tooltip is left-aligned, the way vanilla draws its whole block from one margin.
  The box itself is drawn by the `Tooltips` autoload (`tooltips.cpp`), which
  sits above every canvas layer - an engine tooltip is a popup and lands under the HUD's layer,
  see [gui-notes.md](gui-notes.md)
- `data/recipes.json` — Crafting recipes (shaped/shapeless), resolved by block name; loaded into
  `RecipeBook` at startup. A shaped `key` entry may list several acceptable ingredients,
  expanded at load into one concrete recipe per combination (per symbol, so all cells of a
  symbol are the same ingredient) — the matcher, the preview gate and the consumption path stay
  id-exact
- `src/godot_bindings/settings_menu.cpp` — Adjustable settings with persistence (render, lighting, crosshair,
  controls) opened with Escape key; includes a **Skin Maker** page (color wheel, hex readout,
  orbitable preview) with a dark-mode toggle and a **Block Maker** page (16×16 cube painter)
  with paint tools, noise slider, and gallery. Escape opens a bare pause menu (Resume / Settings
  / Shaders / Controls / Tools over the dimmed world, no chrome) and **Settings** is one
  `_build_scrolling_page` stacking the categories General, Block Outline,
  Crosshair, Sky, Render and Advanced Rendering with a transparent content box (with
  `FARLANDS_SETTINGS_RAIL=1` or `-- --settings-cards` those same areas build as
  one card each instead — a named, bordered card with a line saying what it holds
  and one column of rows whose label and control stand apart, so a slider's value
  is no longer drawn under its own thumb: the preview in
  [settings-menu.md](settings-menu.md)) (Controls and the Tools launcher have
  their own pages from the pause-menu buttons; Shaders lists the screen-shader stack with one
  switch row per shader and a `settings_button.png` icon on each row that opens that shader's
  own page, where its uniforms live — all of it read out of `data/shaders.json`, down to which
  pages exist): a title bar, a search field over the pane (a filter that hides the rows whose
  own names do not hold its text), and, to the right of the scrollbar, a column of section
  buttons on the Settings page, standing on the sections' own soft black plate, that scroll the
  pane straight to the area they name and light the one the pane is currently in, a centred
  content box whose top and bottom edge fade the rows into the world rather than cutting them
  at the box's rectangle, rows that a switch above them makes irrelevant drawn at
  `DEPENDENT_ALPHA` (0.55) until that switch is on, an action bar, and a vertical scrollbar. A
  resettable row's reset is the square `undo_button.png` icon (20 units, 1:1 with the row
  height); a transparent content box draws no border, which is why the settings/controls/tools
  pages show no grey frame over the world. Each category heading is an HBox: beside the title
  sit a reset-all icon (the same `undo_button.png`) and, when the category has a codec, square
  export/import icons (`export_button.png`/`import_button.png`), all at `UNIT_HEADING_ICON_W`
  (half the row reset) and tight against the non-expanding title. Export, import and reset all
  are wired: a category with a codec (its own `FG`/`FO`/`FC`/`FAR`/`FR` code plus a refresh
  callable that resyncs its rows) shows the export/import icons, and reset all replays the
  section's own row resets. The Sky section has no code of its own — its lighting rows travel in
  the Advanced Rendering `FAR` code — so its heading shows only the reset icon. God Rays moved
  onto the Sky page but still travels in the Render `FR` code. Every settings area (GUI,
  lighting, video, controls, crosshair, block outline, the
  two editors) is a section of that page, each introduced by a `"category"`-marked section
  heading — the reference interface's Video Settings layout, with the areas stacked instead of
  split across screens; the crosshair category interleaves its Cross and Dot rows so each reads
  as one full column. Section builders return row arrays (`_build_lighting_sections()`), so a
  setting is one row and an area is one more section. Every size is a `UNIT_*` constant times
  `_ui_scale()` (one unit is one GUI-scale pixel, so a 200x20-unit button is 400x40 px with 16
  px text at GUI scale 2), which is what the maker pages' chrome and the gallery cards were
  brought onto; nothing in the menu is sized in raw pixels any more

### One GUI scale, in units
Every HUD surface is authored in **units** and multiplied by one integer scale. One unit is one
logical pixel, so at GUI scale k a widget `n` units across is `n * k` screen pixels: the whole
HUD grows together and nothing lands between two pixels. `scripts/ui_scale.gd` (the `UIScale`
autoload) owns the scale and the two origin helpers.

- `set_scale()` is the only writer. It rounds and clamps — the menu offers 1x..4x — because a
  fractional scale resamples every texture and every font.
- `centered_origin(viewport_px, panel_units)` and `edge_origin(viewport_px, panel_units,
  inset_units)` are how a panel is placed. Layout must not use `(viewport - panel_px) / 2.0`: at
  an odd viewport width that puts the panel, and every slot inside it, on a half pixel. The
  helpers snap to whole units instead, so the drawing and the hit-testing (`_slot_at_position`,
  `_craft_slot_at_position`) agree to the pixel.

| Surface | Where its units come from |
|---|---|
| Hotbar, inventory, crafting table | the slot art itself (`SLOT_PITCH`, `SLOT_FILL_SIZE`, `SLOT_SIZE_PX`) |
| Health bar | the heart art (`HEART_TEXELS`, `HEART_PITCH_TEXELS`) — a heart is its own 9 units, never a fraction of the bar |
| Crosshair, compass, FPS counter, F3 debug screen | `FONT_UNITS` / `OUTLINE_UNITS` / `TOP_UNITS` / `SECTION_GAP_UNITS` in each script |
| Settings menu, the maker pages, the death screen | the `UNIT_*` table (a 24-unit title and an 8-unit button on the death screen) |
| Chat | **opted out** — a log read while playing, deliberately 1:1 at every scale |

An item is 16 units across in every slot, whatever the slot art's inner box measures: 16 in the
hotbar's 16-unit fill, 16 centered in an 18-unit inventory slot. The icon renderer draws at
192 px so that 16, 32, 48 and 64 each divide it exactly, which is what stops an item icon from
being resampled by a different fraction at each scale.

## The shader-effect overlay

- **`ShaderOverlay`** (`src/godot_bindings/shader_overlay*.cpp`) — The shader-effect stack, in the kinds `data/shaders.json` declares — and
  it declares both the kinds there are and what the menu calls each one, so a third kind is an
  entry in that list and a shader rather than a page of menu code. A **screen** entry gets a
  full-screen `ColorRect` and a `ShaderMaterial` of its own, in registry order, hidden while its
  effect is off. Each pass also carries a `BackBufferCopy` immediately before it, and that is
  what makes a stack of passes a stack rather than a race: Godot copies the screen once per
  frame, at the first node that reads it, so a second pass is handed the frame as it stood
  *before* the first pass drew and - writing its picture back over the screen - deletes that
  pass along with every HUD item drawn between the two. With a copy of its own each pass reads
  the frame as drawn up to where it sits (the world alone for a world pass, the world plus the
  passes and the HUD art under a screen pass), the copy is ordered with its pass by the same
  `z_index`, and it is hidden when the effect is off. A pass that declares the `previous_frame`
  uniform gets a pair of `SubViewport`s (`_build_history`, advanced by `_advance_histories`),
  each holding nothing but the main viewport's own texture, and they trade places every frame —
  one captures while the other, stopped, is handed over as the frame before this one. One is not
  enough, and a single capture cannot be it: a capture taken this frame holds this frame. The
  pair is the one thing no shader can read for itself, it follows the window's size with the
  frame, and turning the effect off stops it and hands the pass a blank. A pass is a full-rect
  child of this node, so the node's own rect is set from the viewport rather than left to its
  anchors: zero-sized passes draw nothing at all, silently, which is what cost this effect its
  first afternoon. A **world** entry is the same layer and the same shader drawn somewhere else:
  at a negative `z_index` (`WORLD_PASS_Z_INDEX`), which is over the 3D world and under every
  other CanvasItem in the HUD, so it reads the frame with no HUD in it and what it writes is put
  back under one — a difference no shader can express, because a shader is handed one frame and
  has no idea where in the stack it was drawn. A **vertex** entry gets no rect and no pass: it
  names the `materials` the world is drawn with (the registry's `materials`) and the
  `enable_key` uniform its switch is pushed to, and those materials are *loaded*, not
  duplicated, so a uniform set here is set on the very resources the renderer draws with. A
  **texture** entry is the same wiring around another subject: the same `materials`, the same
  `enable_key`, the same loaded resources, but what it changes is what those materials
  *sample* — so the block textures themselves are changed for every block at once, live, while
  the geometry stays exactly where the mesh put it. Moving no vertex, it has nothing to hand
  the culling code the vertex kind talks to, and that is the whole of the difference between
  the two kinds on this side. `assets/shaders/block_noise.gdshaderinc` is the kind's first
  member,
  **Noisy Blocks**: the makers' own 0..100 grain, the same ceiling (`MAX_GRAIN`), added to the
  texel each fragment of both world materials reads, monochromatic and faded out where a texel
  shrinks below a screen pixel. `assets/shaders/grain.gdshader` is **Film Grain**, a screen pass
  with
  no history and nothing measured: a hash of each `grain_size`-pixel cell of the frame, nailed
  to the screen by default and re-rolled 24 times a second with **Animated** on. Neither
  reaches the held item's mesh or the inventory's block icons, which read a block's texture
  directly rather than through the world's materials. A **camera** entry
  (`_build_camera_effect`, driven by `_process_camera_effect`) is the newest
  kind and gets none of those things: it moves the current `Camera3D` itself through
  `h_offset`/`v_offset` — a held, re-rolled micro-offset for the jitter and never a decaying
  impact shake — and takes only its own writes back off, so the player's own steering of the
  camera is never overwritten. Owns the live state (switch + one value per uniform) and pushes
  the `frame_size` the passes count their patterns in, re-pushed on `size_changed`;
  `src/godot_bindings/settings_menu.cpp` is the one that persists it. Sits in the HUD *below* `SettingsMenu` so the
  world and gameplay HUD wear the effect while the menus over them stay readable.
  `assets/shaders/crt.gdshader` is the registry's fourth entry and one of its two *screen*
  passes: a
  corner-filleted tube bend with a feathered black case, and the picture built the way a tube
  builds one — the frame averaged down onto a coarse raster of `picture_scale`-screen-pixel dots
  (`picture_scale` is a magnification rather than a line count, so a dot is always a whole
  number of pixels whatever the window size, which is what keeps the raster from beating against
  the frame's own pixel grid), a re-normalised Gaussian beam spot gathered over each dot, dark
  scanline gaps paid back into the lines, convergence, an RGB grille one triad per picture cell,
  a halo gathered out of the picture's own cells, then vignette, tone and mains hum. Its
  defaults are chosen by looking, not by arithmetic, over a frozen game frame
  (`probes/probe_crt_look.gd`); `data/shaders.json` is the registry that names each effect,
  its `params` and the uniform each param drives. `assets/shaders/phosphor.gdshader` is the
  registry's
  fifth entry and the other *screen* pass, and the first effect to need the frame before the one
  it draws into — which no shader can get for itself, since the engine's screen copy is of the
  frame *being drawn*. `ShaderOverlay` keeps a viewport whose whole content is the main
  viewport's own texture, the screen one render ago, and sets it on any pass whose shader
  declares `previous_frame`: the name is the contract, one viewport per pass, stopped with its
  effect, and the frame it holds is the *screen* the last frame ended with rather than the world
  alone. The effect is then a single line — the frame is the brighter of what is on the screen
  and what the phosphor still holds — which is why it stacks safely: brightness is added and
  never accumulated, so nothing runs away and a still scene is unchanged. The held picture is
  aged before it is compared: decayed by `phosphor_retention`, gathered over a disc of its own
  pixels by `phosphor_spread` (so it diffuses a little further every frame and old ghosts are
  the soft ones), held longer where it was brighter by `phosphor_bright_hold` (the
  square-root-of-retention behaviour of a real tube), and gated by `phosphor_floor` so a pixel
  too dark to have lit the phosphor keeps nothing and a night does not smear into fog. A pass
  with a history is handed a blank for its first frame, so its trail starts from the frame it
  was switched on in. `assets/shaders/invert.gdshader` and `assets/shaders/sepia.gdshader` are
  the registry's
  sixth and seventh entries and the `filter` kind's first two members — a screen pass under
  another heading, and a pair deliberately as plain as a pass can be: one read of the frame, one
  write, no history, no offsets and nothing measured in pixels, so neither declares
  `frame_size`. Invert takes every channel to its opposite through a mix, which is what makes a
  partial invert a wash rather than a half-negative and usable as a grade; Sepia is the classic
  per-channel sepia transform (three dot products, written explicitly rather than as a mat3
  multiply) mixed by amount, then pushed off its own grey along its own hue (`TONE_CHROMA`) —
  the raw matrix's three rows sit close together and grade a bright frame to washed tan, and the
  chroma lift is what turns the ramp into the cream-to-coffee brown of a photograph while a
  small amount stays a warm grade under the other effects. Both are kinded only for the menu: to
  the overlay a filter *is* a screen effect, so they stack with the CRT and the phosphor exactly
  as any other screen pass does. The registry's eighth entry, **Camera Jitter**, is the first of
  the `camera` kind and the first effect that is not a picture at all — it moves the camera,
  which no shader can do, since a shader is handed a frame after the eye has seen it and moving
  the picture after the fact is not moving the eye. So `ShaderOverlay` builds it with no
  rect, no shader and no materials (the camera builder), and runs it in its frame body
  (the camera driver, the motion read out of the jitter function): a held pair of
  −1..1 rolls re-rolled at `camera_jitter_rate` hz and scaled by `camera_jitter_strength` metres
  — a rattle, eased in over a couple of frames rather than per-frame noise. It writes additively
  onto the current `Camera3D`'s `h_offset`/`v_offset`, which displace the eye without touching
  where it looks, and takes only its own share back off before the next write
  (the restore), so mouse look, head-bob and the frustum are untouched and a switched-off
  — or zero-strength — effect leaves the camera exactly as it found it. The driver is built for
  more camera effects than the one it has: the next one is a motion function and a registry
  entry. `assets/shaders/anime.gdshader` is that registry's one *world* effect so far — the
  Shaders
  page's third category — and it draws at the world's own depth: its colours are flattened by
  taking the average of the flattest of four quadrant windows around each pixel (Kuwahara, 1976,
  so texture inside a surface is averaged away while the edge *between* two surfaces comes out
  sharper), its shading is the frame's own light rounded to `anime_bands` flats and blended in
  by `anime_shading`, and its shapes are inked by a Sobel over *those* bands, because texture
  that stays inside a band draws no line. The rounding is bounded (`SHADE_GAIN`, a third either
  way) for the reason the pass shipped its first version wrong: an unbounded one divides by a
  flat that can be zero, which crushed every shadow in the frame to a blotch. The line is the
  picture's own edges rather than the world's geometry, since a canvas pass has no depth buffer
  to compare — Godot's canvas built-ins expose none. `assets/shaders/world_bend.gdshaderinc` is
  the
  registry's second entry and `assets/shaders/world_horizon.gdshaderinc` is its third, and both
  are
  *vertex* effects — the Shaders page's second category — the ground moving because the world's
  own *vertices* move rather than because anything was drawn over them. World Bend's ground
  curves up and away from the camera. `assets/shaders/voxel_shader.gdshader` and
  `assets/shaders/voxel_shader_water.gdshader` both `#include` it and call it from `vertex()`
  with
  their vertex's world position and the camera's, then put the result back into the mesh's own
  space for the engine to project — so the terrain and the liquids bend by one shared, pure
  function of world position, which is what keeps a shoreline welded. The horizontal distance
  from the eye is mixed with that distance wrapped onto a cylinder of `world_bend_radius`
  (`atan(distance/radius) * radius`), a convex mix so that `world_bend` scales the bend while
  the map stays monotone, and the lift
  `world_bend * world_bend_rise * radius * (1 - 1/sqrt(1 + ratio²))` levels off at
  `rise * radius` instead of running away to infinity. Both horizontal axes are scaled by the
  same factor, so the bend is around the camera's vertical axis; the water alone declares
  `world_bend_sway`, a ripple off the include's own clock that the ground does not carry. It is
  deliberately neither a projection (the geometry moves before the camera's matrices, so walking
  and looking keep working on a world whose vertices have moved) nor collision (reach and the
  block you are mining do not move; past a few dozen blocks the ground is drawn somewhere other
  than where it is, which is under a block at the distances a player builds at).
  `assets/shaders/world_horizon.gdshaderinc` is the other and the opposite: a sphere of
  `world_horizon_radius` touches the ground at the player's feet, the flat world is its tangent
  plane, and a point a horizontal distance d out is drawn
  `radius * (1 - 1/sqrt(1 + (d/radius)²))` below it — the same expression as the bend's lift
  with the opposite sign, one knob (the planet's radius, default 1,500 blocks, because on a
  sphere a separate "amount" would be a second slider doing what the first one does) and, unlike
  the bend, nothing but y: it leaves every distance measured on the ground, every vertical edge
  and the whole plan of the world exactly where they were, which is also why wrapping the world
  onto the sphere for real is three orders of magnitude of pull it does not spend. The two are
  independent — each is measured from where a vertex really is — so either can be on alone and
  both together compose in the world materials' order. `src/core/world_cull.hpp` +
  `src/mesh/mesh_manager.cpp` are the half that cannot be a shader: a vertex shader runs
  after the engine has decided what to draw, so every chunk is culled against a box describing
  where it *was* and the bend pulls ground into view that the frustum has already thrown away.
  The header is the include's arithmetic again on the CPU — the pull and the lift at the box's
  far corner, where a point's distance from the camera's vertical axis is largest and both of
  the bend's terms are largest, inward in x and z because the mix can only shrink a distance and
  upward only for the lift because the lift is never negative — and the .cpp grows every
  resident chunk's cull box and every far region's by it, per whole block of camera movement
  with two blocks of slack already in the box, writing an instance's box only when its margin
  has really moved and handing the mesh's own boxes back when the effects go off, so a player
  who never turns either of them on pays nothing for them. The Horizon Curve's bound is the same
  idea with one term — the drop at the box's far corner, applied to the bottom of the box and
  nothing else — and the two effects' boxes are applied one after the other rather than merged,
  which is exact because each moves a point by an amount that is a function of where the point
  really is. `ShaderOverlay` is what tells the engine as well as the material — one method
  per effect, named after the effect's id, with the knobs each one needs listed in the overlay
  rather than in the registry — and it finds the engine by walking outwards for the first node
  that can take *every* vertex effect the registry declares rather than by a path, because the
  path it used was the HUD's own child and the only symptom was that the culling silently never
  got better. Pinned by `tests/test_world_bend.cpp` and `tests/test_world_horizon.cpp` (the
  grown box contains the bent, and the sunk, image of every corner of every box, over a spread
  of cameras, radii, amounts and placements, and one box holds both effects at once — see
  `tests/world_effect_warp.hpp` for the single transcription of both includes that neither test
  can drift from) and by `probes/probe_bend_cull.gd`, which measures the renderer rather than
  the geometry: 1,452,116 primitives in 87 draw calls with the engine not told, the same camera
  drawing 3,263,096 in 320 once it is, and exactly what it started with when the bend is
  switched off. Pinned by `probes/probe_bend_geo.gd`, which stands one marker at a time on
  the ground at 40/80/140/220 blocks and compares its measured pixel centroid against the
  include's arithmetic re-run in GDScript: within 0.54 px of the camera's own unprojection with
  the bend off, within 0.90 px of the prediction with it on, and both real materials landing on
  the marker to 0.00 px

## Liquid texture tools

- `LiquidTextureLab` (native, `src/godot_bindings/liquid_texture_lab.cpp`) — Liquid Texture Lab (the pause menu's Tools → Liquid Texture Lab;
  Escape
  closes it): procedural animated-texture
  authoring for water/lava/acid — style presets, every automaton and ramp knob as a slider, live
  animated preview plus a 3×3 tiled seam check and frame thumbnails, save/load as a vertical
  strip PNG + settings JSON in `user://liquids/`, a **Live** mode that pushes frames into the
  running world's texture-array layer for the chosen liquid (turning texture compression off for
  the duration, since a compressed layer cannot take an RGBA frame), and **Bind to world**,
  which saves the current strip as `<liquid>.json`/`.png` — the file the animator below loads
  for that liquid — and a **World anim** switch onto that animator. The panel wears the
  interface's own art: `effect_background.png` behind every box (`UIArt.panel`), and the house
  button, slider track and text-field styleboxes on every control, applied in one tree walk
  (`_style_house_controls`) after the panel is built, so a control added later is dressed too
  (the name field takes the track variant, `UIArt.style_line_edit(..., track = true)`). The
  layout is **two columns of compact rows on the lab's own 1:1 grid** (`_s = 1.0` in
  `_build_ui`): at the makers' GUI scale its thirty settings need more height than the window
  has and the list has to be scrolled, and a single column at 1:1 is a strip of hairlines.
  Left column STYLE/SHAPE/LOOP, right AUTOMATON/RAMP. A row is a fixed 140-px label, flush
  left and in line with the section headers, then a slider whose value is drawn **on the
  track** (`_slider_stack`) - no value column, no 530-px bar. The three presets are one button
  that cycles, and the previews take the wider share of the panel and fill it in both
  directions (their boxes share the row, not just the row's minimum). The whole thing sits in
  the same framed box the menus use.
- `liquid_animator.cpp` — LiquidAnimator (autoload, always on): animates water, lava and acid in
  the running world with no panel open. Per liquid it takes `user://liquids/<liquid>.json` if
  the Lab bound one and the built-in preset otherwise, regenerates the strip in C++
  (deterministic, so the saved settings are the whole source), slices it, and pushes a frame
  into that liquid's array layer every `frame_time` ticks, wrapping a looping strip to index 1.
  It turns texture compression off while it animates and restores the setting when disabled, and
  it is paused for whichever liquid the Lab's Live currently owns (`pause`/`resume`) — one
  writer per layer. `get_status()` reports source, frames, current frame, the frame last pushed,
  and why a liquid is idle; `probes/probe_lava_acid.gd` drives all of it against the real
  world

## Previews, models and the tools around them

- `skin_preview.cpp` — Transparent-background sub-viewport that orbits the native body scene
  behind the skin maker; the camera orbits the model's AABB center rather than being a child of
  the rotating node
- `block_manager.gd` — Autoload holding the single persistent 16×16 block texture (one
  `ImageTexture` shared by every cube face), with debounced saves to `user://current_block.png`,
  a restart-recovery noise base (`user://block_noise_base.png`), and a reversible
  grayscale-noise slider living on the singleton so it survives page rebuilds
- `block_preview.cpp` — Transparent-background sub-viewport behind the block maker that
  drag-orbits a cube; DRAW/FILL/BOX painting over primitive triangle raycasts, undo (Ctrl+Z),
  noise slider integration, and clamped zoom
- `assets/models/player_model.tscn` — The native `PlayerModel` scene, with `player.glb` as its child; the native class builds the six part meshes and shader material, applies the skin texture with nearest filtering (no mipmaps, avoiding smeared UV islands), plays the body's **two poses
  and a rest**: `assets/animations/Idle.anim` standing and `assets/animations/Run.anim` walking,
  blended onto a still `rest` clip with the idle added over the result, all of it driven by one
  number taken from the sim's horizontal speed -- Minecraft's walk amount, which is the
  blend's weight (so a slow body takes shorter steps), the run's time scale (so its cadence
  follows too) and the fade (eased 0.4 a tick, so a stop is the swing shrinking rather than a
  crossfade). The clip's keys stay at vanilla's full swing, so nothing scales them twice. The
  clip's own 16.8-degree base is measured at load and re-scaled
  to vanilla's 80 degrees of leg and 57 of arm, and its pace to vanilla's 0.4716 s cycle, so the
  motion is the clip's shape on Minecraft's numbers. The loop is closed with a one-cosine fit
  (`clip_retarget.gd::smooth_cycle`), so the swing crosses the seam at the speed it crosses the
  middle of the cycle instead of easing its own ends. The clips play through an `AnimationTree`
  (`Blend2(rest, run)` as the base with `AnimationNodeAdd2` adding the idle over it at a fixed
  amount), so the walk inherits the idle's outward arm hang and its slow drift at the idle's own
  4.2 s pace instead of a copied constant, and the idle has one node that is never re-entered,
  so
  stopping never rewinds it. Standing the walk's weight is 0, so the hang is never applied
  twice. Both are re-homed onto this rig's part names at load
  by `clip_retarget.gd` and forced to loop. Each clip is also given a **rest key for every part
  it
  does not move** (`_add_rest_tracks`): a clip animates only the limbs it names and the
  `AnimationPlayer` leaves every other property where the previous clip left it, so `Idle.anim`
  (two arm tracks and nothing else) would otherwise freeze the legs at their last stride pose
  when a
  walk stopped. And it drives the
  Minecraft-style head look (`_track_head_look`): it rebuilds the aim basis from the
  controller's world yaw + pitch (`get_aim_direction()`) so the `head` mesh follows the player's
  look in every view, with a camera-follow fallback for scenes without a `PlayerController`
  (skin preview). The head is not a pose channel — its quaternion is the code's alone
- `clip_retarget.gd` — Re-homes one clip onto another rig by name: maps the source rig's track
  paths onto this body's nodes, carries a rotation track across (a joint rotation is
  joint-relative) and rewrites a position track as the destination node's own rest position plus
  the source's movement away from its first key, scaled — so the bob travels and the pivot does
  not. Its `frame` argument is the turnaround between the two rigs' axes: the clips come from a
  model looking down -Z and this body looks down +Z, so each rotation is conjugated and each bob
  rotated by that half turn, or the body walks backwards (see [gui-notes.md](gui-notes.md)). A
  track whose limb this body has no node for is dropped and reported, and a limb the body's own
  code drives every frame (the head) keeps its position track and loses its rotation one. **It
  is
  what the player's body uses**: the native `PlayerModel` re-homes `Idle.anim` and `Run.anim` through
  it
  on the way in ([gui-notes.md](gui-notes.md))
- `player.glb` — Voxel-style player model with a tightly-packed 64×64 skin-texture atlas; node
  pivots re-baked onto the true Blockbench joints (limb tops, head neck) by
  `tools/rebake_player_pivots.py` because Blockbench's glTF export flattens cube-pivot metadata
- `PoseCloneDebug` (native, `src/godot_bindings/pose_clone_debug.cpp`) — Debug tool (the `dummy_egg` item): spawns a rigid, punchable physics
  dummy — a frozen
  copy of the player model (no Idle animation, no head tracking) running `dummy.gd`'s vanilla
  1.8.8 gravity/drag/knockback at 20 tps — standing on the aimed block, with a bright
  depth-test-off cube at every mesh's origin (see `assets/shaders/pose_pivot_marker.gdshader`);
  prints
  each part's pivot for marker-vs-transform verification
- `goblin_spawn.gd` — Debug tool (the Tools page's **Spawn Goblin** and **Spawn Zombie**
  buttons, **G** in the world for a goblin, and `/summon <mob> [n]`): puts the mob's own mesh
  on the block the eye ray is aimed at, standing in the cell `place_position` names — the cell a
  block would
  go into, so its feet land on the aimed face — and centred in that cell like any entity,
  because a body on a
  cell corner stands half inside a wall and cannot be knocked anywhere. The tool's `MOBS` table
  is the whole of the difference between the two mobs: each entry names its mesh (the goblin's
  `assets/models/Goblin.obj`, the zombie's `zombie.obj`), the model script that splits it, its
  centring offset and its own group; the body is told the mob's `data/mobs.json` key, which
  picks its numbers, its profile and its loot table. A name has to be in BOTH tables: a model
  with no data entry would still build, on the goblin's fallback numbers and an empty table, so
  the tool refuses it when the registry is loaded (a host that loaded no mobs at all is not
  evidence against the name, and falls through to the body's own constants).
  The objs are Blockbench's own exports in
  blocks already (the goblin 1.44 tall, the zombie 2.0, feet on y = 0), so nothing is scaled;
  only the body's own x/z centre is shifted onto the cell, and it is turned to face the player.
  A mob is an **entity**, not scenery: the body is a `Node3D` moved by the
  PLAYER's
  own movement simulation — `ChunkManager.make_mob_body()` hands `src/godot_bindings/goblin.cpp` a
  `PlayerSim`
  (`MobBody`, `src/godot_bindings/mob_body.*`), so it takes the same 20 Hz ticks, gravity,
  ground/air
  acceleration, per-block slipperiness, 0.6 step-up, jump arc, swimming and render interpolation
  the player
  walks with, and the script supplies only a wish direction and the jump control. It stands in
  the
  `pose_clone` group the player's left click punches — a hit knocks it back with the same base
  0.4 and
  sprint bonus, through the sim's own hurt window. `src/godot_bindings/goblin.cpp` is what carries it: that
  body plus
  **its own health** (six hearts for a goblin, ten for a zombie; a half-heart per fist hit, so
  the goblin's twelfth lands last), held as the body's
  own
  state and **not drawn**: nothing floats over its head, so a goblin behind a hill is a goblin
  behind
  a hill rather than red dots over the terrain. Damage and knockback share one gate: a hit the
  hurt
  window resists takes nothing. At zero health the body is freed. **A quarter of goblins carry
  a torch in the offhand** — rolled once at spawn (`Goblin::roll_offhand`,
  `kOffhandChance` in `src/godot_bindings/goblin.cpp`) and kept on the body, never re-rolled. There is no
  offhand slot and no equipment UI: it cannot be swapped, put down or used, and it changes
  nothing about the goblin's blows or its numbers. It can be GAINED, though: a torchless goblin
  that loots a dropped torch puts it in that hand rather than its main one
  ([mob-plan.md](mob-plan.md) item 16), so the roll is where a body starts rather than what it is
  stuck with. It is drawn in the LEFT hand (`arm` is the
  -x side, and the mesh looks down its own -Z, so its right is +x — which makes `arm` the
  left), seated with the main hand's own grip maths mirrored for a body facing the other way,
  and it hangs at the side on that arm's walk swing rather than taking the main hand's raised
  pose ([gui-notes.md](gui-notes.md)). It also **lights** the ground, water, items and bodies
  around it: a second small set of shader lights gathered by the native `MobLights`
  ([rendering-notes.md](rendering-notes.md)). **Every death drops it** — a fist, a fall and a
  cactus alike — beside the loot table's own roll, because what the body was holding is not a
  chance (`src/godot_bindings/goblin.cpp::die`). Every number in this section
  — the hearts, the half-heart, the pace, the follow range, the alert box and the anger
  window — is the goblin's entry in `data/mobs.json` rather than a constant in the script: the
  constants are only what a build with no file falls back to, which is why tuning a mob is a
  diff instead of a code change. **Its body is one now**: the resolver stops a body at terrain
  and at nothing else, so a goblin used to walk through the player and through its own pack —
  five of them reading as one silhouette — and `CHASE_STOP` was a number standing in for a body
  that did not exist. Two bodies whose boxes intersect are pushed apart along the line between
  their centres, by at most 0.05 a tick: the reference's own `Entity::push` arithmetic
  (normalised by the square root of the larger centre gap, the factor capped at one), once a
  tick, applied to both, and the player's body is pushed by whatever leans on it the same way.
  The push is velocity, so the world still stops each of them at the ground and at walls — it is
  not a stun, it opens no hurt window and it cancels no route, which is why a crowd spreads and
  presses in instead of stacking or jittering.
  It also **wanders** when it has nothing to do, and the way the game's own mobs do it: it
  stands
  still most of the time, with a stroll on a **1-in-120-a-tick roll** rather than a timer —
  about
  every 6 s on average, but geometric, so half the waits are over 4 s and a fifth over 12. It
  then
  picks a random column a few blocks away and walks there along a route from the engine's ground
  planner (on a worker thread), wishing along it at its own speed: **Minecraft's 0.30, a
  spider's** — the value is per-tick acceleration, so it is 2.86 blocks/s (0.66 of the
  player's 4.317-block walk) — scaled by what it is doing (`speed_state`: 0.6× wandering, 1.0×
  chasing, 1.1× heading for loot, 1.3× fleeing). Those are every state there is: a pace nothing
  sets is not a pace, so the table holds no spare one. The sim steps up 0.6 by itself, so a full
  block is
  a jump it presses when the collision half a pace ahead says so — but **only at a step it can
  climb — and only one the ROUTE asks for**: the next cell at least half a block above its
  feet, because the space one block up is clear over a wall as often as over a step. Without
  that the geometry alone said "climbable" at every wall and a goblin jumped twenty-one times
  in a three-cell route (`nav_trace` 2026-11-25 23:43: `jumps` 6 → 15 → 21, `route=3/6`). A
  wall in the way is a route that no longer exists, so it asks for a new plan instead of
  hopping at it, and it does the same when the ground has moved under it (a fall down a hole,
  a block placed across the path). A **hop in the route** — the planner's jump across a one-
  cell gap, which shows up as the next cell sitting two columns over — is jumped: off the lip,
  within about two ticks of travel of it, which is the window the arc has (0.9 blocks airborne
  at the wandering pace against the 0.7 a gap needs; pressed half a block out it drops in). A
  waypoint also counts as reached only while **standing on it**, because mid-arc the far cell
  is under half a block away with the gap still underneath, and counting it there
  A hop that **climbs** is not planned at all — the rise spends the clearance the jump needs.
  A hop that **drops more than a step** is not jumped either: the planner's hop may descend up
  to
  `max_drop`, but two columns three blocks down is a pit to walk into, and jumping it was a
  goblin bouncing at the lip instead of dropping in after the player (`jumps` 12 → 15,
  `ground=false` at y=250.25 — `nav_trace` 2026-11-26 00:10).
  nodes, not its smoothed
  waypoints, which are long straight legs and were walked as straight lines (that is how it
  stepped off ledges and waded through what the plan had gone around) — and it stops and
  stands again on arrival. A waypoint is reached **from its own level**, too: a step is not
  arrived at from underneath, and while the body stands at the foot of a climb the cell it has
  to step onto is horizontally under its feet the whole time — so a horizontal-only arrival
  test skipped every climb in the route, aimed the walk at the level above, and pushed at it
  from below, which is a goblin at the bottom of a staircase re-planning that staircase once a
  second. The route itself is measured from the **floor the body stands on**: a step is one
  block up from the ground under its feet, never from a ceiling over its head, so a route no
  longer contains moves the body cannot make (a three-block rise in one step read as "walk
  into that wall and hop"). And the ground moving under it is only **the ground under it**:
  while airborne the level test is skipped, because a body in the air is not at its route's
  level and a plan made mid-fall anchors its start where

  **A blocked diagonal is pressed, and
  the free side of it is the LARGER share of the wish**: the planner allows a corner when only
  one of the two cells beside it stops the body — the other is slant space, a hole included,
  never a squeeze of two. The chord through that corner cannot be walked as a straight line
  (the body's own box cuts the solid cell by half a body), and going flat along the wall is
  worse, because then nothing presses the body across when the wall ends. So the wish keeps
  both components — the wall's face holds one while the free one carries the body along —
  **and the free one must be the larger**, because `collision_resolver.cpp` resolves "Y first,
  then whichever horizontal axis has the LARGER motion magnitude": a press whose blocked axis
  is the larger is tested first, clipped, and only then does the free axis move, so the tick
  ends with the body past the wall and its press spent. That is the 00:47 run, where the chord
  at the lip is `x`-heavy (the body sits at the wall's face, the far cell's centre is 0.8 away
  in `x` and 0.3 in `z`): `x` stayed at -1.300005 while `z` ran to -1.545, `y` fell to 247.85
  — below the far floor, whose own SIDE face then blocked every later press — and it slid down
  into the water. With `CORNER_PRESS` (0.6 of the wall against 1.0 of the free side) the same
  tick clears `z` and then takes `x` by 0.09, which is over the far floor before the tick
  ends. That is the player's line, one tick wide: across `(-2, 249, -1) -> (-1, 249, -2)`,
  wall at `(-1, -1)` two high and a four-deep hole at `(-2, -2)`, his `x` holds at `-1.30`
  while `z` runs from -0.93 to -1.58 and then both move together (`nav_trace` 2026-11-26
  00:10). **And the free half may leave the floor**: at a corner it is short by design and
  ends over the FAR FLOOR, so the resolver's "would it still be standing" probe refuses the
  one correct line; it is taken when the other half is a wall AND the diagonal's destination
  is standable (`_has_floor`) — a corner cut and nothing else, so a slide along a face into
  the gap beside it is still refused (`nav_trace` 2026-11-25 23:30: `ground=false`,
  `vy=-0.45`, `lip=30`). Both halves in the way is a squeeze no 0.6-wide body fits through,
  and only a diagonal cuts — an orthogonal wish that is blocked has no second component to
  hold. **A corner that also RISES is a jump**: one block up is the sim's step of up to 0.6
  plus the jump's 1.25, so the climb branch takes it the cheap way when the chord is walkable
  from one block up (it presses the jump and the chord), and when it is not — the wall beside
  the step is taller than the step itself — the corner cut presses the jump as well, because
  at the feet's own level the step's own side face keeps the pressed axis clipped and only a
  body above it can cross. Level corners never jump: there is nothing to climb, and that would
  be the hop this walker does not do. Two blocks up is a wall, not a step, and is counted as
  one (`probes/probe_goblin_corner.gd`). That leap keeps the corner's own **press** and is
  timed to the arc's **carry**: the air adds almost nothing to a body that is already walking
  (`AIR_ACCEL 0.02` against a walk's own `0.1`), so a hop carries about 0.9 blocks — the
  number `_hop_from_lip` is built on — and taking off 0.4 blocks from the face
  (`CORNER_JUMP_LEAD`, the carry less half a cell) puts the middle of that arc on the middle
  of the step. Both halves of that were learned the hard way. Leaping *at* the face
  overshoots, a column past the cell and over whatever is beside it (`nav_trace` 2026-11-26
  01:0x: `x=0.70` for the cell at `x=1`, down at `z=-4.59`), and a window that widened with
  speed (`HOP_LEAD_TICKS * reach`, a whole block at walking pace) made the goblin leap from a
  block back, come down short of the step and leap again — two hops for one rise (`nav_trace`
  2026-11-27 12:10). Aiming the wish at the pressed axis alone and dropping the free one — the
  fix before this — then left the leap dead in the air on a rising corner that is also a
  diagonal: `nav_trace` 2026-11-27 12:36, taken off at `(-1.5, 249, -0.1)` for the cell `(-1,
  249, -2)`, its `x` pinned by the three-high wall at `(-1, -1)` while its `z` momentum
  carried it into the four-deep hole at `(-2, -2)` and down to `245`. Every leap and its
  landing is now a pair of events in the trace (`LEAP face=... wish=...` then `LEAP landed
  on=... target=... ON IT|MISSED`), because the flight is under a second and no sample lands
  inside one. **A lip with a block beyond it is a hop.** `_hop_ahead` counts a cell two
  columns away, which is the planner's own jump; when the body has drifted into the far cell's
  row the same gap is one column and one row away and that count misses it, so a body about to
  walk off a lip (`_stands_after` false and no step down the route wants) whose route cell is
  a real block (`_has_floor_under`) hops from the lip instead of pressing. Pressing there
  walked it off the lip into the hole beside the far block (`nav_trace` 2026-11-27 12:10:
  `next=(1, 249, -4)` while its `x` froze at 0.80 in the air, the far block's face clipping
  it, and seven blocks to the water). Only a LEVEL cell qualifies: a rise is the corner cut
  above, which presses and aims, and a drop is walked — `_steps_down` names it: the cell's
  standing height more than half a block under the feet, the mirror of `_steps_up`. Measured
  against `ROUTE_LEVEL_SLACK` it could never be true of a route the level test allows, so a
  one-block step down was a LIP, and a body with no speed there backed off for a run-up to
  leap a drop the plan had asked it to walk down. A hop needs **speed at the lip**, and a
  body that arrives there with none used to stand in a deadlock — the refusal zeroed the wish
  and then waited for the speed only the wish could give it: `nav_trace` 2026-11-27 12:52 has
  one goblin at `(-1.06, 247.0, 4.13)` on every sample from 63.04s to 76.05s, `next=(-2, 247,
  2)`, `blocked` to 87, its route dropped and re-planned back to the same answer, until the
  player walked up to it and it shrugged and swung. Such a body now **backs off for a run-up**
  when there is ground behind it (`RUNUP_TICKS`, about a block and a half at the wandering
  pace) and gives the route up when there is not, which is a refusal instead of a freeze. A
  run-up is spent against a **cap** (`HOP_RUNUP_LIMIT`, three) and the count is per hop: a hop
  a run-up cannot fix — a wall behind the lip, ground the sim will not build speed on — would
  otherwise be backed off from, refused and planned again for as long as the plan keeps
  answering with it, which is the same freeze in another coat. Past the cap the route goes.
  The count resets when the route advances past the cell, or when the next cell is a
  different hop; a hop taken and then come down short does not, and neither does a
  re-planned route that begins with the same cell — which is what keeps a hopeless hop from
  being paced.
  **Route cells are BLOCK cells** — the block a body stands on, one under its feet; the trace
  prints them raw and `nav_trace._cell_text` adds the `+1` that makes `PLAN`'s `path=` read as
  feet cells — so a
  level move is a cell one below the feet and a step up is a cell at the feet's own level. An
  off-by-one in that comparison read every real one-block rise as level: the walk pressed the
  step's face at feet level, never pressed the jump, and walked along the ledge (`nav_trace`
  2026-11-26 01:02: `next=(1, 249, -4)` under a body at feet 249 whose step's top is 250,
  `jumps=0` on every
  line, and a five-block fall at 4.58s).

  line, and a five-block fall at 4.58s).
  The same conversion error, the other way round, was the "he cannot decide
  where to go" one. The level test compared the BLOCK's `y` with the feet, so a legal three-
  block drop — the planner's own `max_drop` — sat one past the slack: 195 of the 330 `the
  ground moved (level slip)` drops in `nav_trace` 2026-11-27 13:03 were routes the body could
  walk. Each was dropped and asked again from the same cell, the plan came back the same, and
  a goblin given the two answers alternately shuffled inside one cell: `@Node3D@452` at
  `(-2.24, 249.0, -2.0)` from 37 s to 52 s, its `next` flipping between `(-3, 245, -3)` and
  `(-2, 244, -2)` every second, `wish` `(-1.00, 0.00)` and `(0.84, 0.54)` turn and turn about,
  `blocked=0`. The test is `_route_level_ok` now — the height a body STANDING on the cell
  would have, `cell.y + 1.0`, against `ROUTE_LEVEL_SLACK` — so a legal drop is walked and only
  a fourth block down is "the ground moved". And an idle goblin whose plan comes back off its
  level DROPS the goal there instead of asking the same unanswerable question again: the body
  stands until the stroll roll picks another one, which is the walk refusing rather than
  shuffling. A chase keeps its re-plan, because its goal is the player and a slip means it
  fell out of the plan.
  The hop is decided on the WALL, not on the floor (`_corner_cut`): at a lip the free half is
  also a
  drop, so the slide is refused there — correctly — and the hop is what crosses the corner. A
  squeeze has
  no free half and is never hopped.
  **The route may not start behind the body**: at a lip the plan is asked from the cell that
  carries the body (`_standing_cell`), and that cell comes back as the route's first node —
  walking to it is walking BACKWARDS, away from the corner just pressed. It is dropped from the
  head of the route; the plan's next cell is one legal move from the cell the body stands on, so
  nothing is lost. **And a blocked frame is a frame that made no progress**: pressing a corner
  A route that ends with the body on its own column is dropped as nowhere to go — but
  by**EMPTY**,
  not by short: the head-skip can cut a two-node answer down to one cell, and that cell is a
  real
  destination. Thrown away as "a route that goes nowhere", it left a body mid-air over a hole
  with
  no wish at all, and it dropped three blocks into the pit instead of stepping onto the far
  floor
  (`nav_trace` 2026-11-26 00:30, 8.77 s: `route=0/0`).
  shrinks the gap every tick while the free component slides the body along the face, so
  counting
  those frames dropped the route halfway through a crossing — eleven times in one session, `x`
  pinned at `-1.300` a tenth of a block short of the `+x` coming free (`nav_trace` 2026-11-26
  00:23). A squeeze makes no progress, so it still counts and still re-plans.
  own floor probe says the body would still be on the ground — or on the floor of a step down it
  may
  take (`FALL_PROBE`, the planner's own `max_drop`) — because the first version slid along a
  wall's
  face into the gap beside it and the body fell three blocks into water and spent the rest of
  the
  session under the player (`nav_trace` 2026-11-25 23:30: `ground=false`, `vy=-0.45`, `lip=30`).
  A
  lip it can walk up to and no further is a wall, and a wall is a re-plan — never a fall. **And
  a
  refusal is not re-asked on the next frame**: a plan this body has just dropped comes back
  identical from the same place, so a chase waits its own re-plan clock before asking again,
  which
  is the pacing the periodic re-plan already uses. Without it the trace above is six asks in a
  quarter of a second — the goblin hesitating, and going back and forth, in front of a player it
  was
  two blocks from. **The ask starts on the cell it stands on, not the column its centre is in**:
  at
  the edge of a lip the centre is over the hole and the box is carried by the cells it overlaps,
  and
  a plan asked from that hole column anchors its start on the pit floor — a route that begins
  three
  blocks underground, which the walk drops as "the ground moved" or, worse, walks off the ledge
  (`nav_trace` 2026-11-25 23:49: `path=(-2, 245, -2)>…` from a body at 249, then `ground=false`,
  `vy=-0.52`). And **a level or rising move never walks off a lip**: a half pace with no floor
  under
  it counts as blocked unless the ROUTE is stepping down, so the only ledge it walks off is the
  one
  the plan asked for. **A punch is taken
  personally**: the puncher becomes its enemy, the way a mob keeps a revenge target, and it
  switches
  to the **chasing** pace (1.0×) and walks at them through the same planner, re-planning every
  4–10
  ticks — but only when the answer could have changed (no route, or the player has moved a
  block),
  because asking on a timer flips between two near-equal answers — a three-block drop against a
  few
  blocks of walking round — and reads as a mob changing its mind — with the head on their eyes.
  In reach — about 1.4 blocks between centres, the two bodies'
  own widths plus a hand, measured in **three dimensions** (a flat distance meant a player on
  top of a
  cliff twenty-five blocks up was still in reach, and took hits through the rock) and only with
  a
  **clear line**: the engine's own block ray from its eyes to the player's, which is the ray the
  player's picking and punching already use, so a body behind a wall is not in reach and does
  not
  swing at stone — it stops and swings **once a second for a heart** through the player's own
  receiving chain (so the hurt window, the lean and the push away from it all happen on their
  side),
  falling back to the health the blow costs on a build that has no such entry, so an old
  extension
  still takes the damage.
  At **two hearts — 4 of its 12 half-hearts or less** it stops fighting and runs instead, at the
  **fleeing** pace (1.3×), sprinting away from the player with a little scatter until they are
  **16
  blocks** off, and then it lets go and goes back to wandering. Each sprint of that run is aimed
  at the **ground of the column it is running to**, not at a height over it: the planner anchors
  a
  goal on the level it is handed and its one-column ring wants exactly that level, so an aim at
  a
  fixed height that lands in rising ground is a cell inside the hill — no navigable surface, no
  route, and a goblin that stands still while it is beaten (a real trace, twice now:
  twenty-three
  empty asks in six seconds in a hollow, then thirteen more aimed into a slope,
  `wish=(0.00, 0.00)`
  for the whole of its last four seconds). The goblin resolves the column's own standable cell
  first — eight blocks out, scanning from eight above its feet to eight below — and aims there,
  so
  the run-away is up the hill or down it and never into it. And a run-away with **nothing to
  walk
  still runs**: with no route, the body takes the same direct steer the last pace before a blow
  uses, mirrored away from the player, so a plan that comes back empty is a body that presses
  against what is in its way rather than a body that stops. A goblin that is not fleeing does
  not
  do this — the chase waits out its patience instead. A fight has two more limits,
  both of
  them the game's own: **anger runs out** after 400–799 ticks (20–40 s, reset by every new hit),
  and
  **the chase has a length** — past **35 blocks** (a zombie's, and so a pigman's, follow range)
  it
  forgets the target entirely rather than following one punch across the world. Hitting one
  goblin
  also **wakes its pack**: every other goblin within **32 blocks** of it on every axis turns on
  the
  same attacker, the pigman rule, so a group is a group and not a row of separate duels — the
  goblin
  that was struck is only the one that happened to be nearest. A chase also **plans further than
  a
  stroll**: the stroll's budget (4,000 expansions, 8 ms) cut a long search off and returned a
  route
  to the nearest frontier it had reached, which is how a goblin walked to the ground directly
  under a
  platform and stood there with its target thirty blocks overhead — a chase now asks for 20,000
  expansions and 24 ms, and a **truncated** answer buys the next ask twice that (up to 192 ms),
  because a search cut off before it reached the target's level gives the same cut-off answer
  every
  time it is asked under the same clock — which is a goblin walking a seven-cell frontier under
  a
  player five blocks above it, at 8 ms a time, with the way round still unsearched. An answer
  that
  comes back whole puts the clock back. An answer with **nothing** in it counts with the cut-off
  ones for the same reason — the same question under the same clock gets the same nothing — so a
  chase that keeps failing searches harder each ask instead of asking the same 24 ms question
  once every half second for its whole patience window (`nav_trace` 2026-11-27 12:36: `PLAN 27 …
  found=false … "no route to the goal column"`, and the goblin stood still for it). The chase
  also
  **keeps closing** inside its reach: the
  reach is where the blow
  lands,
  and the body only plants itself at **0.9 blocks** (two bodies' half-widths), so it presses in
  instead of swinging from the edge of its own arm. A chase also aims at the ground its target
  **stands on**: a player at the lip of a three-block
  shelf has their centre in the column past it, whose floor is the plain below — and a goal
  anchored there is a cell the goblin can reach and stand on, so it walked under the target
  while
  the staircase ten blocks round was never asked for. Such a goal is now anchored on the
  neighbouring column that holds the target's own level, so the walk up the stairs is the route.
  A
  chase also has a **patience**: three seconds (`CHASE_WAIT_TICKS`) with no route to walk ends
  it —
  a plan in flight is not a route, so re-asking cannot keep the clock reset. That spell is the
  one
  state that looks like a frozen goblin, so its first tick and its end are events in the trace
  (`chase has nowhere to walk: job=… sees=… gap=…`), with `sees=` saying whether it could even
  see the player it had no route to. A plan that answers with **the cell the body is already
  standing in** is the search saying it cannot enter the goal at all — a target on a slab, in a
  doorway, on the lip of a step — and with that target in sight and within four blocks the last
  pace is walked straight at it instead (`CHASE_CLOSE_GAP`), because the sim's own step-up takes
  what a route will not. That press only answers a target within a step of the body's own feet:
  it never jumps, so a player two blocks up is a wall it would press at for the whole chase, and
  the rise falls through to the patience instead (`nav_trace` 2026-11-28 14:54: `wait=0/60` on
  every sample for thirteen seconds under a player at feet 296, from bodies at 294). Without the
  close branch at all the goblin stood two blocks from a player it could see and
  re-asked the same nothing every second (`nav_trace` 2026-11-27 12:43: `PLAN 28 … nodes=1
  path=(-2, 247, 3)` for a body standing in that very cell). It ends the chase because a
  best-effort
  route to a frontier is not an arrival: a target on a pillar or in a sealed pit leaves the
  frontier
  under it, and the goblin stood there for the whole anger window. A real detour keeps a
  route under its feet the whole way, so a long way round is never cut short by it. **In water
  it wades**, which it did not before: the planner refused to enter liquid at all, so a goblin
  took a thirteen-block ring round a two-block puddle rather than cross it. A wet column is a
  legal step now — priced above a dry one, and refused only where the liquid is lava or acid,
  which is the one thing a body must not enter — and the swim follows that route cell by cell. A
  wadeable column's surface is the water's own top, the level a swimmer rides at, so a crossing
  is a step each way instead of a climb out of the pond. It holds the jump control, which in
  water is the stroke (the body's water physics lifts it on that control, and lifts it again
  when
  it collides while swimming, which is what carries it over a lip), and with no route it paddles
  at the nearest dry column it can find — asked through the same predicates the physics uses, so
  the swim and the world cannot disagree about what water or a wall is, and a shore at its own
  level, a rim one block up at the water line and a beach one block down all answer. A lake
  wider than twelve blocks is a lake, and it floats in it. **A chase follows you in**: a target
  standing IN water is the one chase a route cannot answer — the goal's ring anchors on dry
  ground — so that one is steered straight at instead, and the goblin wades and swims after it
  and swings there rather than standing on the bank (the look is the same ray the reach is
  measured through, and water does not stop it). **A wet body still walks its plan**: the route
  is what gets it out of the pond and up the staircase after a player standing above it, so it
  is kept while the body is in water and followed cell by cell by the swim — a dry cell above
  the body is a lip to climb rather than a cell to skip past. **And the plan is claimed in water
  too**: the finished plan is polled before the swim branch, not after it. It used to be after,
  so
  a body in water never collected one — `_job` stayed set, the re-plan that waits on `_job == 0`
  never asked, and the body sat on the route it had fallen in with, four blocks below its next
  cell, its wish flipping every second (`nav_trace` 2026-11-25 23:30: `job=5`, `route=5/6`).
  What it can climb is a lip at the
  water's own top, the level it rides at: a step a whole block above the water line is not one a
  swimmer can take, because the lift only exists while it is still in the liquid, so the planner
  refuses that move and the swim refuses that shore — a goblin that cannot get to you gives up
  instead of pressing at the wall. **And a fall is
  health**: more than three blocks costs it `floor(distance − 3)` half-hearts through the same
  hurt window a punch opens, so shoving one off a ledge is a tactic rather than a favour, and
  one
  killed by the ground drops what it carried like one killed by a fist. **Standing,
  it looks about**: a 1-in-120-a-tick roll (a glance every 6 s) picks a
  point within 6 blocks of it, mostly **below** its eyes (a near, low point is the 20-odd-degree
  downward glance), and **the head turns to it** — yaw then pitch about the model's own axes,
  clamped to 75° either side of the body and 40° up or down, and **turned at 10° a tick** — the
  neck steps on the 20 Hz ticks, so a full 75° turn takes about a third of a second, and the
  drawn
  pose **interpolates between those steps** every frame, the same two-stage shape the body's
  position already has, which is what stops the turn crawling frame by frame — about the
  **neck** — the head box's own bottom, because its ears, chin and nose ride the turn but
  must not average into the joint. **The head leads and the body follows**, on the player's own
  rule: the
  yaw its body wants is dragged round to keep the look inside **35°** of it (`kBodyMaxYaw`, the
  same
  limit the player's body yaw uses) and the ordinary facing ease turns it there, so an idle
  goblin
  turns right round rather than pinning its neck at the 75° limit and staring through its own
  arm. The glance is held
  **20–40 ticks, 1–2 s** — the idle look goal's own hold — and then the head eases back to
  **straight ahead**, which is the pose it mostly wears;
  **walking**, it looks **22.5° down** — two blocks ahead and that far below the horizontal —
  which
  is the tilt its walk was tuned to, and the aim **drifts side to side** by up to 8° over a
  2.2 s swing, because a head holding one line dead still for a whole walk reads as a camera on
  rails. **A player in reach is looked at**, as its own goal rather than
  as a kind of glance: a **¼% chance a tick** to start, with the player
  within **4 blocks**, then the head follows **their eyes** for **20–40 ticks** (1–2 s) and they
  are
  let go when the hold runs out or they walk out of range. The goal's own numbers are 2% a tick,
  8 blocks and 40–79 ticks, and they were what this started as — but a mob watching you more
  than
  half the time reads as staring when there is one goblin about rather than a crowd, so all
  three
  are deliberately below the source. It outranks the idle glance and the
  walk's forward look — being watched is the point of it — and it goes through the same neck, so
  the
  head turns at 10° a tick and the body comes round after anything the neck cannot reach. Sight
  is
  not checked, only distance, which is what the game's own goal tests. The watch and the idle
  glance **compete for the head**, as the two goals do there: neither can start while the other
  holds it, so a watch ends, a glance takes the head for a few seconds, and
  only then can another watch begin — which is what keeps a mob from staring without a gap. Its
  facing
  when it DOES walk is the model's own yaw eased toward the way it is walking -- eased once per
  FRAME, not once per tick, so a small object does not turn in 20 Hz
  steps -- never the body's, whose box is what the punch is tested against. It is drawn between
  physics frames as well as between sim ticks (`Engine.get_physics_interpolation_fraction()`),
  so
  it moves at the frame rate instead of holding still for the frames a physics tick does not
  reach. `PlayerController::nearest_punch_target` takes the nearest body along the aim ray,
  so several can share the group and the one under the crosshair is the one hit. It is lit by
  the WORLD, and it moves like the player's body, because it IS
  the player's body: `src/godot_bindings/goblin_model.cpp` extends the native `PlayerModel`, so a goblin wears the
  same
  animation — the walk blended out of a rest pose by the walk amount, the idle added over it,
  the walk
  amount read from the goblin's own `get_velocity` — and the same lit per-cell material, at its
  own
  speed rather than the player's. What the goblin brings is its picture and its rig: the obj is
  ONE
  mesh of eleven surfaces (Blockbench's own boxes), so the body splits them back into the six
  parts
  they were authored as (`leg`, `leg2`, `torso`, `arm`, `arm2`, `head` — the ears, chin and nose
  ride
  the head) and hangs each from its own joint: a leg at the top of its box (the hip), an arm at
  the
  top on the torso's side (the shoulder), the torso and head at their own bottom centre. The
  parts are
  named what the player's clips expect, so the goblin walks on those clips with no remap. It
  carries
  its own texture (`Goblin.png`) because the `.mtl` named by the obj is not in the tree, and
  the
  shader samples it `filter_nearest`
- `NavRoutes` (native, `src/godot_bindings/nav_routes.cpp`) — One drain of the planner's finished routes, shared by everything that asks
  for
  one: `ChunkManager.poll_paths()` empties its queue as it hands results back, so two pollers in
  one frame would take each other's routes. The table is keyed by job id, filled once per
  physics
  frame, and each caller takes only its own (the strolling goblins and the dummy egg's path
  overlay)
- `dummy.gd` — Combat physics for the K-key pose clone: 20 tps vanilla 1.8.8 gravity/drag,
  knockback (`apply_knockback`: base 0.4 + sprint bonus, 10-tick hurt-resistance gate),
  interpolated rendering between ticks
- `tools/bake_liquid_textures.gd` — Headless baker for a liquid's still block texture: runs the
  generator's own preset for `lava`/`acid` (or any style named on the command line) and writes
  frame 1/4 of the strip to `assets/textures/blocks/<style>.png`, the PNG the texture array
  builds its
  layer from. `godot --headless --path . --script res://tools/bake_liquid_textures.gd`, then
  `--import`
- `tools/rebake_player_pivots.py` — Idempotent re-baker for `player.glb`: moves each node origin
  onto its pivot while shifting that mesh's vertices by the delta so world placement is
  byte-identical (glTF has no pivot field — a node's origin is its rotation anchor)
- `Viewmodel` — the first-person hand + held item/block, native (`src/godot_bindings/viewmodel*.cpp`,
  child of `Camera3D`): node tree, `_input`, F12 HUD, and peak-pose constants. Per-frame animation
  math lives in `ViewmodelPose` and held-mesh geometry in `ViewmodelMeshes` (both native C++)
- `BlockBreakOverlay` — the native crack overlay (`src/godot_bindings/block_break_overlay.cpp`)
  draws the 10-stage overlay
  (`assets/textures/animated/l0_sprite_01..10.png`) on the mined block, one cube per selection
  box
  of its resolved shape, driven by `get_break_state()`, with the boxes re-resolved when the
  block or its neighbour-dependent box set changes
- `block_textures.gd` — ~~Block texture atlas generation from `assets/textures/blocks/`~~ ported
  to the
  native `BlockTextures` GDExtension binding (registered in
  `src/godot_bindings/register_types.cpp`); the GDScript file has been deleted
