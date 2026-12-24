# Inventory and GUI notes

The inventory, crafting, chat and settings work, the two in-game editors, and the
first-person viewmodel - what each one owns and the decisions behind it.

## The C++ cores

- **C++ inventory core**: `Inventory` (9 hotbar + 27 main slots, 64 stack limit) with
  add/consume/can_add logic in `src/core/inventory.*`
- **C++ crafting core**: `RecipeBook`/`CraftingRecipe`/`craft_item` in `src/core/crafting.*` —
  shapeless (sorted-multiset) and shaped (bounding-box trim + mirror) matching over an N×N grid;
  atomic all-or-nothing crafting; recipes load from `data/recipes.json` at startup
- **Item registry & tool stats**: `ItemRegistry` (`src/core/item_registry.*`) owns non-placeable
  inventory objects in their own id space above blocks (`FIRST_ITEM_ID` = 1024), loaded from
  `data/items.json` (entry order = id, so APPEND new entries — inserting one re-points every id
  after it, which a saved inventory would notice). An item may carry
  `"tool": {"class": "pickaxe", "tier": 1, "speed": 3.0}`; `get_item_tool(id)` returns those
  stats. Items are NON-placeable by default (`PlayerController` returns early for an item id on
  the place path), the one exception being an item that declares a `"place"` object:
  `"place": {"block": "light_torch", "wall": {"n", "s", "e", "w"}}` names the block the item
  puts in the world, resolved by name at load like a pour, with `ItemPlace::resolve(nx, ny, nz)`
  turning the clicked face into the right variant (a horizontal face the standing block, a
  vertical face the variant that hugs that wall — `n` = -Z, `s` = +Z, `e` = +X, `w` = -X), and
  the placement then consumes the ITEM rather than the block. The `torch` item is the shipped
  case, so the torch you hold and the torch you place are one loop, and the torch recipe now
  yields the ITEM (the lantern recipe names it too) rather than the block;
  `probes/probe_torch_place.gd` drives it end to end and `tests/test_item_place.cpp` pins the
  face mapping. An item may also carry `"use": {"kind": "pour", "block": "water"}` — the
  in-world right-click action, the one hook they were missing before:
  `PlayerController::use_item()` runs the action when the held item declares one and otherwise
  falls through to block placement, and `pour` writes `block` into the cell the crosshair is
  against (the same cell and the same two guards a placement uses, so a pour and a placement can
  never disagree about where the crosshair is). `ItemUseAction::block` resolves by name at load,
  because blocks load before items, so a typo'd target is an `ERR_PRINT` at startup rather than
  a bucket that silently does nothing. The second use kind is `"fill"` (`{ "kind": "fill" }`, no
  block): it EMPTIES the fluid source the crosshair is on and swaps the held item for that
  fluid's filled bucket, resolved by name off `fluid_kind_name` (`water` → `water_bucket`) so
  the mapping stays in data and a fluid with no container is refused rather than spilt. Two
  cells are consulted — the cell the crosshair landed on and the free cell in front of the face
  it landed on — because a fluid is a short block and a flat look skips over its 0.88 surface
  onto whatever is behind it. A source the simulation does not own is refused (`surface_water`:
  no fluid state, so the hole would be permanent) and so is the falling column (full strength,
  but not a source). Room for the swap is checked BEFORE the cell is emptied, so a full
  inventory cannot lose the fluid. A pour is still not consumed. An item may also carry
  `"light": {"level": 14, "color": [x, y, z]}` (parsed into `ItemLight`, a plain float RGB
  triple — no godot type — so the registry still builds in fuzz mode). While a light item is in
  the SELECTED slot it owns the player's dynamic light: `PlayerController::update_held_light()`
  pushes the item's level and colour and forces it on, remembering the scene's own
  `player_light_enabled` as it takes over and restoring it (with `PlayerLight::DEFAULT_LEVEL` /
  `default_color()`) when the item is put away — holding the torch is what turns dynamic
  lighting on, and a toggle the user set themselves still survives a torch in between. Adding an
  item is one entry in `data/items.json` (plus a `assets/textures/items/<name>.png`) — APPEND it,
  because entry order is the id. `pebble`, `silver_coin` and `goblin_ear` are the newest and the
  plainest: a name, a texture, the resting pose their art needs and no behaviour, so they resolve,
  render and are refused by the
  placement path like every other item — they exist to be dropped, and what drops them is
  `data/loot_tables.json` (`docs/data-schemas.md`). `src/core/mining.hpp` turns them into a break-speed multiplier: the pure
  `tool_mining_speed()` (unit-tested in `tests/test_mining.cpp`) returns the tool's `speed` only
  when its class matches the block (`preferred_tool`, or `hammer` against any block that names a
  `crush_result` — see the hammer bullet below) and its `tier` meets the block's `min_tier`,
  otherwise 1.0 (bare-hand speed)
- **Block break/place integration**: Breaking collects into the inventory (gated by
  `can_add_block`); placing consumes from the selected hotbar slot

## Inventory screen, drag and persistence

- **HUD hotbar and GDScript GUI**: `Hotbar` (native, `src/godot_bindings/hotbar*.cpp`) / `inventory.cpp` `Control` overlays — E toggles the inventory,
  mouse wheel cycles the hotbar, click-to-hold / drag-drop stack movement, hover/selection
  highlights built by pixel-color-keyed texture recolor (no hand-drawn art)
- **The hotbar is native now** (`src/godot_bindings/hotbar.cpp`, `hotbar_draw.cpp`,
  `hotbar_internal.hpp`; `Main.tscn` carries `type="Hotbar"`). Its public surface is the
  script's: `hotbar_texture`, the probe-facing state fields, `_drop_selected`,
  `_slot_icon_rect`, `_panel_rect`, `_announce_selection`, and the `item_swapped` connection.
  The frame body went from **5.42 / 5.45 us** (min/median) to **1.38 / 1.39 us** in the same
  Main scene and the same `PlayerController`, a **3.9x** frame-body saving; the permanent
  `probe_hotbar_cost.gd` reads 1.26-1.41 us min across runs. The drawn panel is
  byte-identical: `probe_hotbar_shot.gd` hashes the fixed 364x44 panel at **3846896669**, the
  same value from the script and the native node with the icon renderer removed and the
  block-texture fallback pinned; the held-name band above it hashes at
  **2606350468**. `probe_hotbar_input.gd` drives real wheel events and real Q, echo-Q and
  Ctrl+Q through `_input`, covering the wrap, the drop amounts, the echo guard and the three
  UI guards. `probe_drop_icon.gd` and `probe_drop_swing.gd` call `_drop_selected` directly and
  still clone one whole icon, leave a thrown-empty slot un-shattered, and kick the full punch;
  a spend still shatters.
  The two effects are the native `UIShatter` and `UIIconThrow`
  (`src/godot_bindings/ui_shatter.cpp`, `src/godot_bindings/ui_icon_throw.cpp`) the GDScript helpers became, handed
  the same pixels, rects and CanvasItem; `BlockIconArt` and `ItemNames` are still called as the same
  static scripts. The review kept the script's
  ordering and early returns (name clock, both effects advancing every frame with no
  short-circuit, the first look never announcing or popping, the state-swap slot taking the
  quiet path), its 64-bit arithmetic with float32 storage in `Vector2`/`Rect2` and the pop
  array, the same ready-time signal timing, and the same rounding in the font sizes and the
  panel/slot geometry. Forty frames is the icon renderer's settling time, not padding: before
  it, the same script can draw different icon pixels from run to run.
- **A dropped stack comes apart too**: Q throws the selected slot's item into the world (Ctrl+Q the
  whole stack). The hotbar writes the slot back one smaller through the C++ inventory and the world
  half is the native `DroppedItems` node (`src/godot_bindings/dropped_items*.cpp`), so the stack emptying is seen by the same spent-stack hook as
  any other spend and comes apart on its own — one shard burst per unit as the stack drains, or one
  for a Ctrl+Q dump. Nothing about the drop needs its own effect code. The throw punches the
  viewmodel — the same full-strength swing a left click makes, not the weaker place stroke —
  because nothing was put down: the item left the hand. Two drops of one kind that come to lie next
  to each other are one pile from the frame they meet: the world half adds their counts (up to the
  inventory's 64), their sizes and their motions, and the drawn size pops once as it grows (at half
  strength once the pile is already at its largest, where a merge adds no size to show).
- **A spent stack comes apart**: when the last item of a stack is used, the icon is no longer
  just gone — its own pixels are thrown up and out of the slot and fall away, through the same
  native `UIShatter` the hearts use. It is in five places: the hotbar, the inventory (any
  slot emptied, including by a `/clearinv`), and the two crafting grids, where a craft comes
  apart into the cells it drained *and* the output preview once the ingredients no longer support
  it. The art comes from `src/godot_bindings/block_icon_art.cpp`, which samples an icon down to the 16 units
  it is actually drawn at, so a shard is the block the hearts break into rather than a piece of a
  300-unit render, and carries the colour the art had there (the iso render, or the block texture
  where a shape has no icon)
- **Debris lands instead of falling out of frame.** `burst()` takes an optional `UIShatter.Surface`:
  what the shards come to rest on. Left null they fall as they always did, which is what a caller
  wants when there is nothing underneath to land on. A Surface is one of two shapes:
  - **`Surface.box(rect)`** — a flat top and hard sides, nothing read off any art. What a slot or a
    grid wants, and all five of those are this:
    - an inventory slot's debris stays in **its own slot rect**, in both inventory grids
    - a **hotbar** slot's debris stays in **its own slot rect**, for the reason below
    - a crafting cell's debris lands on **the whole grid it is drawn in** — the 2×2 in
      `inventory.cpp`, the 3×3 in `crafting_table_menu.cpp` — via a `_craft_grid_bounds()` that
      merges the input cells
    - a crafting **output preview** is outside its grid, so its own cell is its floor
  - **`Surface.from_top_edge(tex, origin, texel)`** — the floor measured **off the art**, for a
    panel whose top edge is not a straight line. The hotbar's is not: it steps down two texels at
    every gap between slots, ten times across its 182 columns. A flat line along it floated up to
    three texels above the actual art at each of those gaps, so shards landed on air there.
    `rest_y()` samples the shard's own column at the shard's *middle*, so it cannot jitter either
    side of a column boundary, and a column with no ink at all is a gap the shards fall through
    (the hotbar has none; the 182-column profile is solid).

- **A floor has to be at or below where the shards spawn.** This is the whole reason the hotbar's
  spent stacks use their own slot box rather than the panel's texel-accurate top edge, and it cost
  a bug to find. Those shards spawn *inside* their slot — panel-relative y 3..19 — while the panel's
  top edge sits at y 0..3, entirely above them. Handed one, every shard fails its **first**
  collision check (`pos.y + size.y > rest`, trivially true for a shard below its own floor), so
  `pos.y = rest - size.y` yanks it up to above the bar: about 57 units at scale 3, straight through
  the hotbar's own art, which is what "teleports outside immediately and glitches" was. Nothing
  about the profile was wrong; it was the wrong floor for art that was already below it.
  The **hearts** are the opposite case and the reason the profile exists at all: they are drawn
  `GAP_ABOVE_HOTBAR` (2 texels) *above* the hotbar, so they fall onto its top edge and land on it
  texel by texel, dips included. `healthbar.cpp:_hotbar_floor()` reads that profile once and keeps
  it, for as long as the scale it was read at holds — a Surface carries the origin and texel size it
  was built with, so a UI-scale change has to rebuild it. The art never changes, and reading it is a
  pass over every texel of the panel, which is not worth repeating on every hit.

- **An edge is a floor, not a box.** `Surface.has_sides()` is false for a top edge and true for a
  box, and that one distinction is three fixes at once. A box **is** the art, so its left and right
  are real edges and a shard that reaches one has run out of panel. A top edge is only the panel's
  top: off either end of it there is no art and no panel either, just open screen. Clamping there
  put a wall in the air at the hotbar's left and right ends — shards stopped dead in mid-air
  against an edge nothing had drawn, which read as a bug rather than as debris. Left open, they
  roll off the end and fall. `Surface.column_at()` answers `-1` for a shard that is clear of the art
  altogether, which is what makes that true rather than merely unobstructed: answering for the
  column nearest the end instead would wall the shards into the panel's width no matter how the
  sides were handled. A shard overlapping the last column still lands on it; only one entirely past
  the art is unsupported.

- **A shard is pinned to the column it landed in.** It rests by asking `rest_in(column)` for the
  column it settled in, not by re-asking from its current position. Re-asking let a settled shard
  drift a texel sideways, cross into the next column, and snap up onto the lip of the dip it was
  sitting in — the pop the dip's own depth makes possible, and something the eye reads as a glitch
  rather than as anything settling. The column is forgotten the moment the shard leaves the floor
  (`vel.y != 0`), so where it comes down is wherever it is by then, not where it left from.
  Settling zeroes `vel.x` too: a shard resting on an edge with nothing to stop it walks along the
  edge for the whole time it is down there, which is what walks it out of its dip and into the
  next one. Boxes are unaffected by the pinning (they are flat, so the column is always `-1`) but
  do settle sideways now, which is the same "settled" reading as before.

- **Damage impulse scales with how much was taken.** `healthbar.cpp` passes
  `strength = roll_strength()` and `intensity = maxi(old_health - new_health, 1)`, both counts in
  half-hearts. The shatter is tuned so that what it throws **is** what one half-heart of damage
  throws; a second half-heart doubles it, a whole heart doubles it again. One `strength` is still
  shared across all the hearts in one hit, so a big hit throws every heart's red the same way
  rather than each heart at its own strength.
  The damage rides on `intensity`, **not** on `strength`, and the distinction is the whole point:
  `strength` multiplies only the throw, `intensity` multiplies the throw **and** the life. Folding
  the damage into `strength` scaled the arc while leaving the debris vanishing at the same rate as
  a nick, so a big hit threw further and hung around no longer than a scratch.

  **Debris draws UNDER the stack following the cursor.** `_shards.draw(self)` sits before the
  held-stack block in both `inventory.cpp` and `crafting_table_menu.cpp`. The stack is the thing
  being dragged, so debris painting over it hides the very item the player is moving — which is
  what picking an item up and dragging it out of a slot always looked like. The hotbar draws no
  cursor item, so it has no such order.

  `RESTITUTION = 0.35` is low on purpose: a shard keeping most of its speed bounces around the box
  for its whole life and never looks like it settled. `REST_SPEED = 14.0` is what makes "comes to
  rest" literally true — without it a landed shard is re-accelerated into the floor by gravity every
  frame and buzzes there for the rest of its life instead of settling.

- **A dropped item is NOT a shatter — it wants its own effect.** Noted here because the shatter is
  the obvious thing to reach for and it would be the wrong one. Shatter is for art that is being
  *destroyed*: what it takes is the difference between the old mask and the new one, so a stack that
  is spent, and a heart that is lost, come apart into their own pixels and the pixels are what
  remain. A dropped item is not destroyed, it is *in transit* — the player still has it, and it is
  coming back. So it should leave as **the whole item texture, intact and rigid**, not as texels.
  The shape wanted, roughly: it collides as one piece rather than as a thousand shards; it is
  **thrown out of its slot** and then falls off the bottom of the screen or tumbles away; and it
  **rotates** as it goes, because a rigid thing tumbling is the read, and a shatter cannot rotate
  because it is not one thing any more.
  It is built that way, in two halves: the native `DroppedItems` node
  (`src/godot_bindings/dropped_items*.cpp`) is the item itself (a rigid body in the world, solved
  against the voxels) and `ui_icon_throw.cpp` is the slot's own art
  leaving the HUD whole. The node was a GDScript file of the same name until it was ported; the same
  scene with 34-41 piles on the ground costs 66-141 us a frame natively against the script's
  362-422 us (both headless, `probes/probe_dropped_items_cost.gd`; the two arms are a
  frame on/off delta and a direct `_process` loop, so the script's figure omits dispatch),
  and the probes that drive the list
  (`probe_item_merge`, `probe_drop_swing`, `probe_drop_icon`) read the same `_items` records the
  native node simulates, and the windowed `probe_item_face_shade` (the port's only pixel check)
  passes with 0 failures. The open questions were settled with it, and one of them was settled the
  other way later: the nudge out of the slot began as the aim's sideways part read onto the screen
  (a drop while looking east leaves to the right), which is wrong on its own terms. The HUD is
  reacting to a *slot emptying*, and which way the player is facing is not part of that — so a
  straight-ahead drop threw straight up with no nudge at all, and every drop on the same heading
  left the same way. It picks a random side in -1..1 instead (`_throw_icon`), and the tumble is
  `CanvasItem.draw_set_transform` about the art's middle, not a second node per piece; and it simply
  falls out of frame — nothing is below it but empty screen, so there is no `Surface` to land on.
  **The throw is scaled to the icon** (`launch`'s `scale`, the GUI scale the caller passes): the
  motion's three length terms — gravity, the lift and the sideways push — are multiplied by it, so a
  UI at scale 2 throws twice as far and the icon still clears the bar it came off. The turn, the
  drag and the clock are already in the shape's own terms and deliberately do not scale, which is
  what keeps it the *same* arc at every scale rather than a different one.
  `UIShatter` did not grow it: one effect for destruction, another for
  departure. The one rule between them: a slot whose last unit left by being THROWN does not also
  shatter (`Hotbar`, `_thrown_out`), because the icon that went is already out there falling, and
  pixels coming apart on top of it would say the drop was destroyed.
- **A pickup is the throw's mirror, and it plays in both places the item was and is.** The body is
  handed to the inventory on the frame it is touched (so the flight can never lose it) and then
  leaves the physics list for a 0.16 s quadratic from where it lay to the player's chest, lifted
  0.45 above the straight line and shrinking to 0.15 of its drawn size (`src/godot_bindings/dropped_items_merge.cpp`,
  `begin_collect`/`advance_collect`, `kCollect*`). It is out of `_items` while it flies, so the
  native solve, the pair pass, the merge pass and the pickup walk never see a body that is no longer
  there — the same rule `_remove` obeys. The receiving slot's icon then plays the **arrival pop**:
  `Hotbar` already compares every slot's id and count each frame (`_needs_redraw`), and a count
  going UP sets that slot's pop, which swells the icon by 22% about its centre and settles over
  0.18 s. A pickup that lands in the main inventory (full hotbar, existing stack there) has no
  hotbar slot to pop, and that is correct: nothing in the bar changed.
- **The inventory's spent *slots* are much quieter than everything else**
  (`UIShatter.SPEND = 0.3`, passed as `burst()`'s `intensity`) — the *slots only*. A slot empties as
  a stack is dragged off it, one at a time and repeatedly, and at the full throw the shards of one
  are still falling when the next slot empties: a tidy grid fills with debris that reads as clutter
  rather than as feedback. `intensity` scales both halves of the burst — the throw, through the
  `strength` it already multiplies, and each shard's life — so a quiet burst neither flies nor
  lingers, and the screen settles between drags. Everything else is at 1.0, the effect as tuned: the
  hotbar, **both crafting grids**, and the hearts. A craft is an event like the hearts; it happens
  once, it is what the player was reaching for, and its cells coming apart is the confirmation it
  worked.
  **There are two inventory grids, and both take the quiet throw.** `inventory.cpp` draws its own,
  and `crafting_table_menu.cpp` draws a second one inside itself, each with its own `_spend_slot()`;
  a pickup while the crafting table is open is handled by the *menu's* copy, so quieting only
  `inventory.cpp` left that case at full strength. The constant therefore lives on `UIShatter`
  rather than in either file, and the quiet is passed at the `_spend_slot` call sites — not inside
  the shared `_burst_from()` — because both files' `_burst_from()` also serves their crafting
  boxes, which are the case that must stay loud
- **Health bar**: `healthbar.cpp` draws 10 hearts (`heart_full.png` / `heart_half.png` /
  `heart_empty.png`, 9×9) floating above the hotbar's left edge; each heart is its own 9 units
  on an 8-unit pitch, so a heart's right outline column is the next heart's left one and the two
  share a single border pixel (the row spans 81 units), placed through `UIScale`'s helpers and
  NEAREST like every other HUD surface; polls `PlayerController.get_health()` (half-hearts
  0–20) and redraws only on change
- **Air bar**: `airbar.cpp` draws ten bubbles (`bubble.png`, 9×9, generated by
  `tools/make_gui_textures.py`) above the hotbar's right edge, the mirror of the hearts — same
  9-unit sprite on an 8-unit pitch, right-aligned within the hotbar's 81-unit row, on the same
  baseline, placed through `UIScale`'s helpers and NEAREST. The row is drawn only while the
  breath is not full (`get_air()` below `get_max_air()`), each bubble one tenth of the maximum,
  and a depleted slot reuses the same art under a dark modulate; polls `get_air()`/`get_max_air()`
  and redraws only on change, like `healthbar.cpp`
- **Damage shatters the hearts.** A hit that takes red off a heart no longer just draws the
  heart a state emptier: every red texel the hit removed is read off the art (red in the
  heart's old state, not in its new one — 14 for a full → half drain, 20 for half → empty, 34
  for a heart lost whole). Each of them leaves as a shard of its own, drawn at its own texel
  size and place — so the frame at the instant of the hit is the frame it was. The motion lives
  in the native `UIShatter` (`src/godot_bindings/ui_shatter.cpp`), shared with any other surface
  whose art comes apart. A hit throws
  the freed red up and out: a lift every shard gets carries the sheet up, and the pulse from the
  heart's middle fans it outward — only a share of that pulse acts vertically (`PULSE_RISE`), or
  it would sling the top of the heart up and the bottom down and the lift would be lost in it.
  Gravity is hard (420 units/s² against a 52.5 units/s lift), so what goes up comes down inside
  the frame instead of floating, and a shard is gone 0.71–0.95 s after the hit. Angles and
  speeds are spread half to double per shard and the whole burst lands harder or softer from one
  hit to the next, which is what stops a heart coming apart from reading as a puff. The shards
  are never turned: a shard is one texel, two device pixels across at GUI scale 2, and a square
  that size covers the same four pixels at every angle it could be drawn at, so a spin could not
  show.
  `probes/probe_heart_shatter.gd` reads the frames back: the red is all still on the screen at
  the instant of the hit, the heart's own rect then holds its new state alone, the red that left
  it is below the row (at most one pixel per texel taken, fewer where the spray overlaps itself,
  and descending frame to frame), and the frame is the new state alone once the effect is over.
  Healing drops nothing at all.
- **2×2 inventory crafting menu** (the crafting table's 3×3 grid is a separate
  `crafting_table_menu.cpp` menu): The atlas' color-coded slots (`#7e7d7e` inputs / `#7e7d7f`
  output vs. `#7e7d7d` regular) are located by their fill colors and wired to the C++ RecipeBook
  via `match_recipe(grid_ids, grid_counts)` (availability-gated preview — no ghost results after
  ingredients run out) and `craft_recipe` (atomic verify + deduct). Grid state lives GUI-side
  and persists across open/close so items are never lost
- **Inventory drag operations**: RMB drag-place (spread 1 unit per slot), LMB drag-collect
  (sweep matching blocks), shift-click/drag quick-transfer (move between hotbar/main), scroll
  wheel quick-transfer (push/pull 1 unit between zones), double-click gather (sweep all matching
  blocks into cursor); all mirrored on the crafting grid cells, shift-click output crafts as
  many as possible
- **Inventory persistence**: `user://chunks/inventory.bin` (`INVE` magic, version 1), saved in
  `PlayerController::_exit_tree` (nodes still alive) with a cached `ChunkManager` pointer — the
  old destructor-time tree lookup always failed at teardown

## The GUI scale

- **One integer scale, applied in units.** The GUI was scaled by each script multiplying its own
  numbers by `UIScale.value`, which let four surfaces silently ignore the scale (the crosshair
  held a fixed 9 px arm, the compass a fixed 20 px font, the FPS label whatever the scene pinned,
  and the chat opted out on purpose), and let the death screen scale by two thirds of everything
  else. The native `UIScale` now owns the scale (`set_scale` rounds and clamps) and the two
  placement helpers (`centered_origin`, `edge_origin`), and every panel origin goes through them
  rather than `(viewport - panel_px) / 2.0` — that form lands the panel and its slots on a half
  pixel at an odd viewport width. Draw and hit-test agree because both call the helper.
- **An item is 16 units in every slot**, and the icon renderer dropped from 300 px to 192 so
  16/32/48/64 all divide it. The old sizes were fractions of the slot (`fill_size * 0.9`, `width
  * 0.8`) and the cursor-held stack was a flat 48 px, so an icon was resampled by a different
  ratio at every scale and the held stack never grew at all.
- **The hearts stopped being a fraction of the bar.** They were sized `0.4 / 91` of the hotbar's
  on-screen width — about 7.2 units for a 9-unit sprite — and drawn with
  `TEXTURE_FILTER_LINEAR` in an otherwise all-NEAREST HUD. A heart is now its own 9 units on an
  8-unit pitch, so neighbours share their outline column (the row spans 81 units, about 44% of
  the bar, rather than the ~43% the fraction gave) with NEAREST, so the sprite is never resampled.
- **Crosshair, compass and FPS are in units now, the crosshair excepted.** The compass and the
  FPS counter still multiply by `UIScale.value`. The crosshair does not: `draw_crosshair` is the
  one place it is sized and both the HUD node and the settings-menu preview call it, so the two
  cannot disagree, but its values are literal screen pixels. The reticle marks where the aim ray
  lands, so a GUI scale that grew the HUD around it also grew the crosshair over the block it was
  pointing at; the preview therefore shows the live size at every scale.
- **The crosshair is native now** (`src/godot_bindings/crosshair.cpp`, `crosshair_draw.cpp`,
  `crosshair_bindings.cpp`, `render/crosshair_shape.cpp`; `Main.tscn` carries
  `type="Crosshair"` and the GDScript node is gone). Its sixteen property names are the
  settings schema — `src/godot_bindings/settings_menu.cpp` harvests them into `_crosshair_defaults` and saves
  them under `gui/<name>` — so they did not move, and `draw_crosshair` is still the one renderer,
  now a static on the class that the preview card calls exactly as it called the script's. The
  frame body went from **2.98 / 3.16 us** to **0.85 / 0.86 us** (min/median, 3,000 calls,
  contrast material on) and **0.23 / 0.24 us** with that material off, a **3.7x** saving on the
  common path. The redraw gate is the script's own hash term for term, so a still reticle queues
  nothing: `probe_crosshair_gate.gd` sees 0 redraws over 30 still frames and exactly 1 for a
  change. The drawn reticle is byte-identical — `probe_crosshair_shot.gd` hashes seventeen
  settings states plus three viewport sizes at the script's own values, the last three the same
  hash at 320x180, 1280x720 and 1920x1080, which is the screen-pixel rule above tested rather
  than asserted.
- **The hotbar's two helpers are native now** (`src/godot_bindings/item_names.cpp`,
  `block_icon_art.cpp`, with the rules themselves in `ui/item_names.cpp` and
  `ui/block_icon_art.hpp`). The two GDScript helpers are deleted, and the Hotbar no longer
  loads a script by path: it used to `ResourceLoader::load` both and go
  through `Object::call` for every held item and every spent stack, while the inventory and the
  crafting table preloaded the same files for their tooltips and their shatter. The answers are
  identical — `probe_hud_helpers.gd` holds the names of eighteen ids, six title cases, eight
  icons' mask and colour hashes and three icon rects, all recorded from the scripts before they
  were deleted — and the hotbar's own panel and held-name hashes (3846896669 / 2606350468) are
  unchanged, so the label it draws is the label the tooltip reads. The icon cache went with the
  script: `pixels()` builds its 16x16 mask and colours per call (256 texel reads, once per
  spend), so a fresh process and a long session cannot hash differently.

## Chat and the settings menu

- **Chat system**: `chat.cpp` with advanced autocomplete — ghost text suggestions with pulsing
  effect (0.25-0.4 alpha), tab cycling through completions, up/down arrow navigation,
  hold-to-cycle (0.1875s intervals), parameter hints for commands (`/give <block> [count]`,
  `/tp <x> <y> <z>`, `/time set <dawn|day|noon|dusk|night|midnight|HH:MM>`,
  `/time speed [multiplier]`, `/summon <mob> [amount]`, `/tp <x> <y> <z> [yaw] [pitch]`), commands: `/help`, `/give` (unlimited count), `/tp` (an optional yaw and pitch in degrees after the position: the yaw is the node's own `rotation.y`, the pitch is `get_look_pitch`/`set_look_pitch`, clamped to the same ±90 the mouse is), `/coords` (your position AND look as one `/tp` line; clicking the message copies it, so a spot can be handed to someone else and pasted as a command), `/fly`,
  `/summon` (spawn a crowd around you — `goblin` and `zombie`; one block apart in rings outward
  from the
  player, each on its own column's ground, columns with a body already on them skipped, 500 at most;
  the mobs are `chat.cpp`'s `MOBS`, each naming a ToolLoader tool with a `spawn_many`, which is the
  same `goblin` tool for both — the command hands it the mob name),
  `/time set <dawn|day|noon|dusk|night|midnight|HH:MM>` (jump to a time of day — a named part, or a clock time like `07:30`, which is the HH:MM the F3 clock then shows; `day_time` 0 is
  midnight, 0.25 sunrise, 0.5 noon, 0.75 sunset, and `day`/`night` are the morning a world
  opens on and its mirror) and `/time speed [multiplier]` (a multiplier on the 1,200 s default
  day — twenty minutes — so 2 is a ten minute day; the F3 screen's clock shows the hour), `/clearchat`,
  `/clearinv`, `/version`, `/clearmobs` (every body in the crowd's own `goblin` group, which is the list
  a `/summon` adds to, freed at once), `/up [distance]` (rise that many blocks — one by default — and
  leave a single glass block under the new feet, left alone where that cell already holds a block,
  so a climb through open air is one command rather than a bridge), `/spikes [on|off]` (a frame-spike
  log: a frame over 1.6x the running median and 1 ms longer writes a line to `user://spikes.log`
  with the gap since the last spike, physics steps, the crowd's push solve and profile buckets,
  engine process times and memory/object deltas; `off` prints the spike count and the gap
  min/median/max), `/genstats` (what the generation sweep's per-frame check budget is
  spent on — including how many columns were found already built and how many the walk skipped —
  see ARCHITECTURE.md's frustum-loading section for the measured split, and `/genstats reset` to
  zero it), `/squish [on|off|slice <n>|span <n>]` (the test toggle that compresses the terrain into
  a kept region of chunk slices — one by default, `span` slices otherwise — and regenerates, for
  measuring generation without the vertical axis — see [terrain-notes.md](terrain-notes.md)),
  mouse wheel scrolling for chat history, caret blink, wrapped messages with proper
  input box anchoring, and `/locatebiome <biome>` answering with a line that is itself the
  link — clicked with the chat open, it teleports to that spot and closes the chat (the click
  target is the wrapped block the line was drawn in, so a message that wraps is still one link).
  The search runs on a thread with a generator of its own (`BiomeSearch`, made by
  `ChunkManager.make_biome_search()`): a probe is a whole column's climate and surface and a
  far answer is thousands of them — 0.05 s for plains from the spawn, 1.3 s for an ocean — so
  the command answers `Looking for the nearest …` at once, that line becomes the answer
  ("… is at (x, y, z). Click to teleport.") when the walk finishes, and the frame times do
  not move while it runs. Asking for the biome you are standing in answers another one: the
  search floods the patch underfoot (eight-ways, at its own 16-block step, bounded to 512
  columns) and skips it, so an ocean from the middle of the ocean is the next water rather
  than the water you are in. A biome that is not there is the expensive case — proving no
  plains inside 3,000 blocks would be 140,000 probes — so the walk stops at a budget (12,000
  probes or 4 s). The chat asks for `ChunkManager.get_biome_search_radius()` (864 blocks,
  ring 54: 11,881 of the 12,000 probes), the radius both budgets cover in full, rather than
  a horizon the walk would give up short of. A full-radius miss normally reaches the 4 s
  clock before the probe cap, so it reports `gave_up` with
  `Could not find <biome> nearby - the search gave up after <n> blocks` (in a measured miss
  from (-512, 0), after 864 blocks, 4.012 s command-to-answer, frame mean/p99 0.907/1.439
  ms before and 0.950/1.664 ms during, with 5.844/5.840 ms worst frames on both sides of
  the search — the spikes this machine shows without one); the plain `Could not find <biome>
  within 864 blocks` is the form when the walk finishes its radius without exhausting either
  budget, as with a smaller radius from a tool or a test. `cancel()` is polled
  once per probe, and the chat calls it before joining the thread, so quitting or changing
  worlds waits a fraction of a probe rather than the rest of the search
- **Sky section**: Settings → Sky holds Day Sky Color, Night Sky Color, Day
  Horizon, Night Horizon, Day Cloud Colour, Night Cloud Colour, Cloud Layers, Cloud Layer
  Spacing and God Rays. The two sky colours are the real zenith: the sky shader blends them with
  the day/night cycle, while the horizon pickers change the sky gradient and the engine fog
  immediately, and the cloud colours tint the active cloud volumes at the same day/night blend.
  Cloud Layers selects 0–3 volumes (0 leaves a bare sky) and Cloud Layer Spacing sets their
  16–512-block gaps.
  Everything saves to `settings.cfg` with the other lighting settings and rides in share code
  (old codes still import); God Rays moved here from Render.
  The old ground-light rows now sit under Advanced Rendering → Light as Day Ground Light and
  Night Ground Light. The day horizon defaults to `#2652a6`; the saved variants
  `#ff1212 #1b9131 #1b7b91 #28de0e #5beac5` are listed on its
  tooltip, and the night horizon defaults to black.
- **Settings menu**: `src/godot_bindings/settings_menu.cpp` with adjustable settings (render — including an MSAA 3D
  Off/2x/4x/8x cycle button that sets the root viewport's `msaa_3d` live — plus lighting,
  crosshair; Controls and Shaders are their own Escape-menu pages) opened with Escape key, all
  settings persist across sessions
- **Settings menu layout — one size table, no raw pixels**: the whole menu is a page per area
  plus the two editors. Escape opens the **pause menu**, which is bare — Resume, Settings,
  Shaders, Controls and Tools on their own over the dimmed world, no title band, no content box,
  no footer (the column is sized from that list, so a page is one more entry and nothing else) —
  and **Settings** is the single `_build_scrolling_page` with the categories **General, Block
  Outline, Crosshair, Sky, Advanced Rendering, Render** stacked on it (no content-box background —
  the world shows through). The page itself is bare too — the title and the Back/Done actions
  have no dark bar behind them (`_bar` is gone), they stand directly on the dimmed world;
  **Controls** (`_build_controls_page`), **Shaders** (`_build_shaders_page`, one switch row per
  `data/shaders.json` entry plus that shader's own uniforms under its own heading) and **Tools**
  (`_build_tools_page`, the two editors' launcher) are their own pages entered from the pause
  menu. Each area is a *section* of its page, marked by a third element `"category"` in the
  section array (`["Lighting", [], "category"]`), which `_build_scrolling_page` draws in
  `CATEGORY_COLOR` with NO gap above it — no sub-headings between categories, and per-row reset
  buttons where the row carries a reset callable — a square `undo_button.png` icon
  (`UNIT_UNDO_W` = `UNIT_BUTTON_H` = 20 units, so it stays 1:1 at every scale). A transparent
  content box draws no border, which is why the settings/controls/tools pages have no grey frame
  over the world. A category's heading is an HBox, not a bare Label: beside the title sit a
  per-section export icon (`export_button.png`), import icon (`import_button.png`) and reset-all
  icon (the same `undo_button.png`) — all square at `UNIT_HEADING_ICON_W` (half the row reset's
  `UNIT_UNDO_W`), sat tight against the title (the heading Label does not expand). Export and
  import run the category's own **codec** — the `{"export", "import", "refresh", "hint"}`
  dictionary its builder attaches as a Dictionary-marked section, which `_category` carries onto
  the heading — so every area exports and imports its own settings as one short
  `FG`/`FO`/`FC`/`FAR`/`FR` code and resyncs its rows from it; reset all replays every row's own
  reset callable. A section has no Preset rows of its own any more: the three icons beside its
  title are its only export/import/reset. The crosshair category zips its two row lists with
  `_interleave` so Cross reads as the left column and Dot as the right; the block outline
  category does the same so outline reads left and the fill "overlay" (face highlight) reads
  right. Labels in a paired column carry their column's name on BOTH sides so the two halves are
  distinguishable on the page: `Show Cross`/`Show Dot`, `Cross Rotation`/`Dot Rotation`,
  `Cross Colour`/`Dot Colour`, `Cross Opacity`/`Dot Opacity`, `Dot Size` (the dot's one row the
  cross has no echo of stays `Dot ...`), `Show Outline`/`Show Overlay`,
  `Outline Pulse Speed`/`Overlay Pulse Speed`, and so on — one prefix per column, no bare label.
  Adding a setting means one row array in the matching `_build_*_sections()`; adding an area
  means one more `_category(...)` call in `_build_settings_page`. Every size is one of the
  `UNIT_*` constants times `_ui_scale()` — a widget is `UNIT_BUTTON_H` (20) units tall with
  `UNIT_FONT` (8)-unit text and an option is `UNIT_OPTION_W` wide, so at GUI scale 2 a button is
  the 200x20 units (400x40 px, 16 px text) the reference calls Normal. Sizing anything in raw
  pixels is the bug this replaced: buttons were drawn at 2/3 of the unit grid while their labels
  stayed full size. The maker pages' side/bottom chrome follows the same table via
  `_maker_row_top`/`_maker_slot`. Sliders all wear the interface's own track and thumb
  (`slider_button.png` / `slider.png`, pre-scaled by `_slider_track_style()` and
  `_scaled_thumb_tex()`) with `center_grabber` **off**, so the thumb travels the track's width
  minus its own: its leftmost pixel sits on the track's leftmost pixel at the minimum and its
  rightmost on the track's rightmost at the maximum. Leaving `center_grabber` on centres the
  icon on the value instead and hangs half of it off each end of the track. The surface the
  pointer's state reaches is the HANDLE, not the track: `_style_slider_thumb()` gives the thumb
  a brightened `grabber_highlight` (and a dimmed `grabber_disabled` — without that override
  Godot draws its own 16x16 white square in place of our thumb on an uneditable slider, which is
  the mipmap-bias row with mipmaps off), while the track is one flat stylebox with no
  highlighted twin. `probes/probe_slider_travel.gd` measures both travel ends and all three
  handle states in the rendered frame. A colour row's swatch is painted over the button's own
  text, so its caption is an outlined child Label (`_add_color_caption`) — a bare
  `ColorPickerButton` row shows a colour with no name at all
- **The button art is 9-sliced, so a narrow row keeps its bevel.** `button.png` is 200 x 20 and
  its centre 192 columns are identical, which is what makes its rounded cap 4 texels: a widget
  whose width is not the art's 200 units used to squeeze the whole frame with it, so the 60- and
  180-unit widgets, `UNIT_OPTION_W + 20` and the wand's 130-unit tabs drew a 1.2-texel bevel
  beside a 20-unit edge that had kept its own. The native `UIArt`
  (`src/godot_bindings/ui_art.cpp`) slices the art the
  way `_slider_track_style` already did for the slider: resampled to the GUI scale with NEAREST
  (one texel one unit, so the pixel art keeps its hard edges), the four margins are the cap -
  Godot draws a `StyleBoxTexture` corner at the margin's own SCREEN size, not scale-multiplied,
  which is why the art has to be pre-scaled rather than the margins widened - and the content
  margins are 0, so the label keeps the whole box. At the art's own size the sliced draw is
  pixel-identical to the plain one; on a 60-unit row at scale 2 the caps are 8 px each instead of
  2.4 and the flat middle takes the rest. The square cards (the wand's tiles, the icon buttons)
  stay unsliced on purpose: square art on a square box has no stretch to slice. The `get_image()`
  copy in `scaled()` is load-bearing - the texture hands back the same `Image` on every call, so
  resizing it in place turned a scale-4 ask made after a scale-2 one into 8x.
- **Settings menu rows carry their own label**: a row widget's text is "Label: value", kept in
  `row_label`/`row_value` metadata by `_row_label`/`_row_value`, and a slider's value lives in a
  Label drawn over its track (`value_label`). Handlers must therefore call
  `_row_value(widget, value)` rather than assigning `.text` — a direct assignment silently drops
  the label off the row. A span row (`[label, control, null, "span"]`) is a non-option child
  spanning the box (a live preview, a status line). A status-line span is a **collapsed hint**:
  `_make_hint_label` makes the row start hidden and follow its text via `_set_hint_text`, and
  `_make_span_row` keeps the whole row hidden while the hint has no message — a hidden child
  takes no layout space — so an empty feedback line cannot stretch the page. Every category's
  sections ends with such an empty hint (`["", [["", hint, null, "span"]]]`), which is exactly
  why the gap above a section title used to be a full 20-unit row taller than every other gap.
  The title row itself is 24 units tall (its 10-unit icons with enough air for the centred title
  to sit 8 units below the row's top), so the whitespace above a category title measures 12
  units with the VBox's own 4-unit gap — an intentional section break, three times the plain row
  gap

## Skin Maker

- **Skin Maker**: Settings → Skin Maker page — a MUNRO-font restyled ColorPicker (custom `Theme`
  on the picker plus per-node overrides via `_tint_picker_internals`, applied to its internal
  `get_children(true)` controls — bare `get_children()` returns 0 for internals in 4.7), live
  hex readout, and `skin_preview.cpp`, a transparent-background sub-viewport that drag-orbits
  `player.glb` around its AABB center (the camera must NOT be a child of the rotating pivot, and
  4.7's `own_world_3d` leaves `world_3d` null so the viewport environment has to be built
  manually). The internal picker headers (Swatches / Recent Colors) default to `font_pressed`
  1.0 white — the reason hovered text looked white
- **Skin Maker paint tools**: DRAW/FILL/BOX paint tools with inclusive box semantics and
  off-face freeze. Grayscale noise slider owned by SkinManager (persists per skin + across
  restarts). Mirror paint edits into the noise base so slider changes keep your work. Fixed
  stale ImageTexture swaps so every model always renders the live skin.
- **Skin gallery**: 3D spinning previews with load and delete functionality. Fixed stale
  ImageTexture swaps so every model always renders the live skin.
- **The makers wear the interface's own furniture.** Their buttons are `button.png`
  (9-sliced through `UIArt.style_button`) and their name fields are the slider's **track**
  (`UIArt.style_line_edit(..., track = true)`, the same `slider_button.png` as
  `UIArt.slider_track`): a name is a value you fill in, not a thing you press, and the button
  bevel around a text cursor read as a button that happened to hold text. A **toggle** (the
  `DARK MODE` / `LIGHT MODE` button) also keeps the plain button art in its `pressed`
  state - it is on or off, not held down, and the dimmed pressed box made it a different
  colour from the buttons beside it; the button's own name says which mode it is. Their
  galleries are the `effect_background.png` panel (`UIArt.panel`), so the tools read as the
  same interface as the menus rather than Godot's default grey theme. The label keeps the
  page's own light/dark ink, because the art is a neutral grey that the text has to carry the
  contrast on. **NOISE is one row like any other now**: the word at its own width, then the
  house slider (`_make_slider`) with the value drawn ON the track. It used to be three boxes in
  a fixed 220-unit HBox - a 50-unit label, so the word floated a third of a row away from a
  track only 100 units wide, and the number in a label past the end - so the wider row and the
  on-track number fix both complaints at once. The value label is deliberately not tinted with
  the page: it sits on the track, which is the house grey in either mode, so it stays white.
- **The skin preview is a still.** `skin_preview.cpp` sets `skip_head_look` on its model, which
  (see the native `PlayerModel`) stops both the idle sway and the head tracking in one flag and
  writes the captured rest pose over the six body parts: the window exists to show a texture, so
  the body stands exactly as it was authored. Escape out of a page
  follows `_back_page_for`: the Skin and Block Makers return to **Tools** (they are opened from
  there, and it cost two presses to leave), every other page returns to the pause menu, and the
  pause menu itself closes. The Liquid Texture Lab closes the menu when it opens, so `_hide_lab`
  asks it for `open_tools_page` and the player lands back on Tools rather than in the world
  still paused.
- **The lab is a dense panel, not a maker screen.** It has thirty settings, and the makers'
  GUI scale cannot hold them: at 40-px rows the list is taller than the window at any size
  and has to be scrolled, which is where it went first. So its layout keeps its own **1:1
  grid** (`_s = 1.0` in `_build_ui`) but is split into **two columns** - STYLE/SHAPE/LOOP
  left, AUTOMATON/RAMP right - which puts all thirty rows on one screen beside the previews.
  Each row is a fixed 140-px label (flush left, in line with the section headers, so every
  slider starts at the same x) and then a slider; a 530-px slider in one wide column was a
  hairline strip, and a value in a column of its own was the gap between the two.
  The number is drawn **on the track** (`_slider_stack`, the makers' NOISE pattern), which is
  what removed that column. The three style presets are one button that cycles
  (`_cycle_style`) rather than three word-wide chips, and the ON/OFF settings are toggle
  `Button`s, not `CheckButton`s: a 16-px tick is a speck beside 13-px text. One trap,
  because it is invisible until the panel is 500 px too tall: a `TextureRect`'s MINIMUM is
  its texture's own size, so the sheet preview (16x512) asked for 512 px of height and
  pushed the footer off the bottom of the window - the previews set
  `expand_mode = EXPAND_IGNORE_SIZE` and take their size from the layout instead.
- **An item's name is one string, from one place.** `src/godot_bindings/item_names.cpp` turns a block id
  into what a player reads - the registry's `oak_planks` title-cased to "Oak Planks", or
  "block 42" for an id the registry does not know - and the inventory's tooltip and the hotbar's
  held-item label both call it, so the two can never disagree about a word. The lookup is a node
  path (`/root/Main/ChunkManager`), which is why the helper takes a **Node** rather than the
  SceneTree: a SceneTree has no `get_node_or_null`, and passing one silently named every item ""
  (a script error in the log, an empty tooltip on screen). Items are a registry of their own
  above the block ids, and `ChunkManager.get_block_name` only knows blocks: it answers "air" for
  a torch or a sword, which is what those used to be labelled. `BlockTextures` knows both but
  only *lists* names (`get_block_names`, blocks then items in id order), so the id -> name table
  is built once by asking each listed name for its own id; an "air" answer is no name at all.
- **Tooltips are the interface's own box, drawn by the game, because the engine's cannot be
  seen here.** A tooltip is a popup window, the whole HUD is a `CanvasLayer`, and an embedded
  popup is drawn UNDER the layer - a button inside one whose `tooltip_text` is set shows
  nothing at all, and the same button shows its tooltip once it is not inside a layer. So the
  engine's tooltip is not used anywhere; `src/godot_bindings/tooltips.cpp` is the
  `Tooltips` autoload, which owns a `CanvasLayer` at 200 - above every other, the Liquid
  Texture Lab is 100 - and draws the box itself. It reads the hovered control's own
  `tooltip_text` (walking up the parents if the control under the pointer has none), so every
  `tooltip_text` already in the project - the menu buttons, the makers, the lab, the inventory's
  per-slot names - works through it without knowing it exists. It runs `PROCESS_MODE_ALWAYS`
  because the pause menu and the inventory stop the tree, which is where tooltips are used, and
  it stays off while the mouse is captured. There is no delay: the box is on screen the frame
  the hovered name changes - hovering a slot with the pointer already still shows it at once,
  which is why it does not use the engine's `_wait`-style timer. Its offset from the pointer is
  `(14, 0)`: 14 px right, and the `0` is the gap under the box, so its BOTTOM edge sits on the
  pointer's line and the box itself rises above it, over the item it names. It is pulled back
  inside the window at its edges. The box is **90% solid** - 10% transparent - via `modulate.a`
  0.9 on the panel, text included, so the item and the row behind it still read faintly through
  it.
- **The tooltip's size comes from its own text.** `assets/textures/gui/tooltip.png` is a
  100 x 100 frame - a gold line outside a darker one - so its caps are **2 texels** and only the
  fill stretches (`UIArt.tooltip_panel`, sliced at the GUI scale like the buttons). The box is
  the text plus the tooltip's own 4 units of padding (8 px a side at the default scale of
  2, in `src/godot_bindings/ui_art.cpp`) and there
  is no minimum on either axis, so the box changes from one slot to the next: a short name is
  small, a long one is wide. An ITEM's tooltip is several lines — its name, a "When in main
  hand:" header and the attack damage it states, all of it read from `items.json` by
  `inventory.cpp::_tooltip_for` — and the box is the text's own multi-line size, so an iron
  pickaxe is three lines where a pebble is one. Since the
  lines differ in colour, the label is a **RichTextLabel** with BBCode on, in Minecraft's own
  palette ([its tooltip page](https://minecraft.wiki/w/Tooltip)): the name in a common item's
  `#FFFFFF`, an attribute's value in `#447FFF` and a header in `#AAAAAA`. One line
  is centred, as every tooltip in the game was; more than one is LEFT-aligned, which is how
  vanilla draws a tooltip's whole block, its name included, from a single margin. **What is
  held across names is the padding**, taken from the
  reference pair - a 66 x 16 text in an 82 x 32 box. The text is Munro at
  `kTooltipFontUnits` = 7 units = 14 px (in `src/godot_bindings/tooltips.cpp`), whose line is 16 px, so a one-line box is 32 px
  tall; "Gravel" is 37 px wide in that font, which is why its box is **53 x 32** and not 82 - a
  box of 82 would need a font whose six letters are 66 px wide, and Munro's are 37 at a height
  that fits 32. Measured, not guessed (`font.get_string_size` at every candidate size);
  everything scales from the unit with the rest of the HUD.
- **Skin dark-mode toggle**: Top-right "DARK MODE"/"LIGHT MODE" toggle (`_skin_dark_mode`,
  persisted in `settings.cfg` under `gui/skin_dark_mode`); `_apply_skin_palette()` flips page
  bg, fg/borders, hex/hint colors, swatch tiles, and rebuilds the picker theme; the toggle's
  `PRESET_TOP_RIGHT` offsets must stay positive or it renders off-screen. Preview needs no
  changes — its transparent bg shows the page behind

## Block Maker

- **Block Maker**: Settings → Block Maker page — the native `BlockManager` (created behind the
  title, not an autoload) +
  `block_preview.cpp`, mirrors the Skin Maker for one 16×16 cube texture. BlockManager owns a
  single persistent `ImageTexture` shared by every cube face (all 6 faces use the one 16×16
  atlas), debounced saves to `user://current_block.png` plus a restart-recovery snapshot
  `user://block_noise_base.png`, and a reversible grayscale-noise slider whose value/base
  survive page rebuilds because they live on the singleton. Noise/sidecars persist per block as
  `user://blocks/<name>.png` + `<name>.json`
- **Block Maker noise, world-wide**: the makers' sliders stay per-texture and repaint on the
  CPU; the Shaders page's **Noisy Blocks** is the same grain over every block at once (0..100,
  live, in the world's own fragment stage — see `docs/rendering-notes.md`)
- **Block Maker paint tools**: DRAW/FILL/BOX over primitive triangle raycasts (`MeshInstance3D`
  has no physics node), inclusive box semantics clamped to the clicked face, undo stack (Ctrl+Z)
  recording per-texel old/new colours, brush-stroke gap-bridging interpolation, and zoom clamped
  `ZOOM_MIN 12`/`ZOOM_MAX 40` with the cube at scale 12 (min zoom stays outside the corner
  radius ~10.4)
- **Block gallery**: 3D spinning cube previews with load/delete. The card cube is a
  byte-for-byte copy of the editor's `_build_cube_mesh` (every face upright — the old generic
  builder rotated 4 of 6 faces 90° and read as a diagonal texture stretch); card buttons are
  pinned square (`SIZE_SHRINK_CENTER`) so the fixed 96×96 viewport is never squished into a
  wider-than-tall rect, and the viewport resizes to match the button via a `resized` signal
- **Input-guard parity**: `_can_start_drag` in both `block_preview.cpp` and `skin_preview.cpp`
  uses a geometry fallback — `gui_get_hovered_control()` lags one event right after a button
  press, so if the pointer is inside the preview rect but the claimed control isn't under it the
  press belongs to the preview (otherwise the first paint/orbit click after pressing a button
  was swallowed)

## Breaking, drops and the hammer

- **Block break animation + hardness**: Blocks carry a `hardness` value in
  `data/block_definitions.json` (seconds to break by hand; `-1.0` = unbreakable, used for
  bedrock/water) and an optional `preferred_tool` class (+ `min_tier`) naming the tool mined
  fastest against them. Breaking is hold-to-break: `PlayerController::update_break_progress`
  accumulates `delta * tool_speed / hardness` each frame while LMB is held on the raycast
  target, where `tool_speed` is `mining_speed_multiplier(block, held)` from the selected hotbar
  slot (1.0 for a bare hand or a non-matching tool) (mouse captured, no UI open, inventory gate
  matching `break_block`), then performs the existing instant-break logic. `get_break_state()`
  exposes {active, x/y/z, stage 0-9} to `BlockBreakOverlay`
  (`src/godot_bindings/block_break_overlay.cpp`), a native node
  that draws ONE slightly-enlarged transparent cube per **selection box** of the mined block's
  resolved shape (`ChunkManager.get_selection_boxes_at`, the same boxes the outline uses, so a
  stair cracks on both of its boxes and a pole on its post rather than on the whole cell) and
  swaps the 10 stage textures (`assets/textures/animated/l0_sprite_01..10.png`); faces against solid
  neighbors are depth-occluded so cracks only show on visible faces. **Progress resets on release** (releasing
  LMB or losing the block resets `break_progress_`/`break_target_valid_`), so the crack vanishes
  and the viewmodel's looping punch stops when you stop mining.
- **Hammer crushing (`crush_result`)**: a block may name the block a HAMMER leaves behind
  instead of itself (`"crush_result"` in `data/block_definitions.json`; 0/AIR = not crushable).
  That one field is the hammer's **entire** contract, and both halves live in
  `src/core/mining.hpp`: `tool_mining_speed()` counts a `hammer`-class tool as matching any
  block that names a `crush_result` (so cobblestone can prefer the pickaxe and still be mined
  faster by a hammer; a block may also name `"hammer"` outright to get the speed without being
  crushable), and `resolve_block_drop(block, held)` swaps the drop for the crush target.
  Crushing is keyed on the block actually broken (a slab of a crushable block is still a slab)
  and is deliberately **not** tier-gated — tier only scales break speed. Current chain:
  cobblestone → gravel, gravel → sand.
- **Block drops (`drops`)**: a block may name the block it yields when broken, whatever the tool
  (`"drops"` in `data/block_definitions.json`; 0/AIR = drop this block itself). It is
  deliberately separate from `crush_result`: `drops` is what ANY break yields, `crush_result` is
  what only a hammer makes of it, and a crush wins over a drop. So **stone yields cobblestone**
  (which means stone blocks are no longer obtainable by mining — anything needing stone as an
  ingredient needs cobblestone instead) and **a hammer does not turn stone into gravel**, only
  cobblestone. Both fields are resolved name→id in ONE post-pass of
  `BlockRegistry::load_from_json`, because a target is normally declared later in the file than
  the block naming it. **Both `break_block()` and the hold-to-break inventory gate resolve their
  drop through `resolve_block_drop`, so the gate can never check room for something other than
  what the break then hands over** (that mirroring was hand-copied before and had already
  drifted). A block whose `textures` name has no file under `res://assets/textures/blocks/` silently
  falls back to stone.png — `_check_textures` in the hammer probe catches that for the blocks it
  names.

## GDScript moving into C++

- **Phase 1 GDScript→C++ migration (viewmodel math)**: `ViewmodelPose` (static binding over
  `src/core/viewmodel_math.*`) owns the hand's per-frame animation math — walk bob
  (`step_walk_bob`), mouse sway (`step_sway`), punch/place swing + equip pose
  (`compute_swing_pose`), and held item/block swing transform (`compute_swing_transform`), plus
  `smoothstep_01`. Each is a pure function of its inputs returning pose fields, and the math is
  locked by byte-for-byte tests in `tests/test_viewmodel_math.cpp`.
- **Phase 2 (the whole node)**: the 1,214-line GDScript hand is the native `Viewmodel` node now
  (`src/godot_bindings/viewmodel.hpp`, `viewmodel.cpp`, `viewmodel_arm.cpp`,
  `viewmodel_item.cpp`, `viewmodel_light.cpp` and `viewmodel_hud.cpp`, with
  `viewmodel_internal.hpp` for the shared constants). `Main.tscn` attaches the class
  (`type="Viewmodel"`), and nothing outside the file changed: the same `swung(strength)` signal,
  the same `punch()`/`place()`, the same exported tuning, and the `_`-named members probes read
  (`_swing`, `_swing_place`, `_swing_s`, `_swing_angle`, `_block_id`, `_display_id`,
  `_item_poses`, `_item_pose_by_id`, `_item_scale_node`, `_item`, `_adjustment_mode`,
  `_item_pose_for`, `_eye_position`, `_update_item_transform`, `_edit_item_pose`) are bound
  under their script names. The F12-HUD-tuned peak constants stay this node's, passed into
  `ViewmodelPose` as Vector3 pairs so they remain the single source of truth.
  Measured on `Main.tscn` (headless, 2,000 calls x 5 rounds): the per-frame step was
  **18.9 µs min / 19.1 µs median** as GDScript and reads **10.2-11.8 µs min across fifteen
  native runs** (medians 10.8-12.4 in nine of eleven recorded, 13.3 and 15.9 under machine load),
  **1.6-1.9x** on the min (`probes/probe_viewmodel_cost.gd`). Parity: `probe_items.gd` (poses, swaps, the shared F12
  editor), `probe_item_light_smooth.gd` (the held item's light arrives and leaves on the same
  curve), `probe_viewmodel_rig.gd` (the rig, the arm basis, the item seat, both signal weights,
  first person only), `probe_drop_swing.gd`, `probe_drop_icon.gd` and
  `probe_third_person_swing.gd`, all passing.
- **Phase 1 scope (other ports)**: `BlockTextures` (native binding, `block_textures.gd` deleted)
  owns block-texture atlas generation from `assets/textures/blocks/`; `SkinPixels` (static binding over
  `src/godot_bindings/skin_pixels.*`) owns the pixel/noise helpers (noise map, gray noise,
  UV→texel bounds) shared by the native `SkinManager` and the settings galleries. The stateful
  autoload logic that used to sit in GDScript — a persistent `ImageTexture`, debounced
  `user://current_skin.png` + noise-base saves, the `set_noise` state machine — is the native
  `SkinManager` node now; its heavy loops were already native via `SkinPixels`.

## The viewmodel and what is held

- **First-person viewmodel & held-item/block rendering**: `Viewmodel` (native, child of
  `Camera3D`, eye space +X right/+Y up/−Z forward) builds the hand + held item/block each
  frame. The arm is
  an explicit shoulder→grip limb aligned to `MC_ARM_BASIS`; the held item (F12 ITEM mode) and
  held block (F12 BLOCK mode) render on `_item_scale_node` with a per-mode rest pose. Held items
  render with a RESTING POSITION from `_item_poses` (F12 modes ITEM, ITEM2 and ITEM3), selected
  per item by the optional `"pose"` field in `data/items.json`; ITEM2 and ITEM3 are built from
  ITEM in `_ready()` with only their Z term lowered, by `ITEM2_Z_DELTA` (-90) and
  `ITEM3_Z_DELTA` (-40), never hand-copied, so re-tuning ITEM cannot leave either stale. The
  delta goes on the PEAK as well as the rest pose, because the peak is what the punch
  interpolates toward: a variant that shifted only the rest pose would finish its swing a delta
  out from where it began. The buckets, the torch, the iron ingot, the dummy egg, the pebble and
  the silver coin use ITEM2 because their artwork sits a quarter turn round on the sprite plane;
  the two rods sit 40 degrees round instead and name ITEM3, which is the position the F12 HUD's B
  key now cycles to; the wand, like the stick and the hammers, is a held tool drawn on the sprite
  plane and keeps the default ITEM pose, and so does the goblin ear, whose art is drawn upright
  (`probes/probe_items.gd` asserts each of those eight names resolves to ITEM2, both rods to
  ITEM3 and the ear to ITEM, so one added without its pose cannot ship silently out of line).
  A right-click that only swaps what is HELD — a rod's cast/retract, `items.json` `use` kind
  `swap` — is announced by its own `item_swapped` signal, WITH the slot it changed, and plays
  the FULL punch, unlike a
  placement or the bucket fill that borrows it, which play the weaker place stroke. The swap is
  the same item in its other STATE, so it is deliberately not drawn as a change of hands: the
  viewmodel replaces the mesh on the same frame (no equip), the hotbar neither pops the icon nor
  repeats the name, and both ids read one title through `items.json`'s `display` field.
- **Shared viewmodel/cube mesh builders**: `ViewmodelMeshes` (static binding over
  `src/core/viewmodel_meshes.*`) carries the geometry for the held-block cube, shaped-block
  (slab/stair/wall/pole selection boxes), and extruded-sprite item meshes that the native
  `Viewmodel` builds through it. The cube builder (texture-top = world-top on every face) is also used by
  `BlockBreakOverlay`, `block_preview.cpp`, and the settings_menu block gallery — all three
  byte-for-byte copies now call the one C++ builder. Shaped meshes wind every quad inward-facing
  with its normal named for the wall it sits on (the +X face used to mirror -X and left a hole
  in the right side of every dropped/held shape) and sample the per-face texture slice a placed
  slab or stair does — the partial-block UV walk in `mesh/mesh_builder_faces_aabb.cpp` — so a
  half-height step shows its own half of the texture instead of a squashed full copy; the sprite
  mesh (front/back + silhouette rims) is locked byte-for-byte against an independent Python port
  of the original GDScript in `tests/test_viewmodel_meshes.cpp`.
- **Punch/swing animation**: Minecraft-style punch on LMB (0.225s). The depth curve `s` goes
  0→1→0 over the punch, reshaped by a cubic smoothstep (`x*x*(3-2x)`) for a flatter crest; the
  arm traces a two-sided circular arc (`sin(angle)*0.15`, out one side → 0 at peak → other side
  back). Rest/peak poses are tunable via constants — arm (`PEAK_ROT`/`PEAK_POS`), held item (the
  `_item_poses` rest/peak pairs, raw F12 ITEM / ITEM2 values), held block
  (`PEAK_ROT_BLOCK`/`PEAK_POS_BLOCK`, raw F12 BLOCK values). The held item/block swings are
  driven on `_item_scale_node` inside `_update_item_transform`/`_update_block_transform` (which
  run every frame and own that node, so parent-pivot offsets can't hit the exact tuned values;
  the swing math itself is `ViewmodelPose.compute_swing_transform`). The punch **loops while
  breaking** (via `get_break_state()["active"]`) and is gated so clicks in a UI (mouse released)
  never swing. **Place animation** (`place()`) fires only on the C++ `block_placed` signal
  (emitted after a block verifiably lands + inventory is consumed), reusing the same swing at
  75% endpoint strength. The drop is the opposite case: Q **punches** (`Hotbar`,
  `_drop_selected`), so the hand swings full strength as the item leaves it.
- **Walk bobbing**: vanilla walk-bob style hand/item/block bob driven by accumulated walk
  distance (`_walk_dist*PI*0.6`) with an amplitude envelope (`_bob`) that ramps with horizontal
  speed and **decays to zero when airborne** (ground state from a new
  `PlayerController::is_on_floor()` binding). The vertical term `-abs(cos(...))` keeps the bob
  on the lower half of the circle (never above rest); position/rotation amplitude is scaled to
  10% strength, uniform cadence (no frequency fold). Tracked from the node's own
  `global_position`; the math lives in `ViewmodelPose.step_walk_bob`.
- **Player model**: `player.glb` is a voxel-style model with slim 3-px arms and a tightly-packed
  64×64 skin atlas laid out over pixel-face UV islands (`patch_slim.py` in temp is the source of
  truth if the glb ever needs re-patching — it must read the pristine file); the native `PlayerModel`
  applies the skin texture with nearest filtering (linear/mipmap blends texels across UV
  islands). Node pivots are re-baked onto the true joints (limb tops at y=24/12, head at the
  neck (0,24,1.5) on its center axis, torso center) by `tools/rebake_player_pivots.py` —
  Blockbench's glTF export anchored them at cube bottom-corners and glTF has no pivot field, so
  Godot was swinging every part around the wrong point (see the pivot note under Constraints).
  **The body runs the world's light, not the engine's**: the native `PlayerModel` gives it one
  `ShaderMaterial` of `assets/shaders/body_shader.gdshader` — `unshaded, cull_back` with
  `#define BODY_OPAQUE` over the include the dropped items and the held arm run, because a body is
  opaque boxes and a shader that writes `ALPHA` is a TRANSPARENT material: depth-sorted per goblin,
  never instanced, never casting a shadow (`docs/rendering-notes.md`, "The mob body") — over every surface, and pushes the light of the cell the body's *middle* is
  in (read from the model's own geometry, so a re-modelled body moves the sample with it) plus
  the world uniforms once a frame, easing the cell light over 0.15 s exactly as the other two
  consumers do. The engine's lighting is what this replaces: `Main.tscn` has no light node at
  all, so a body left on it renders near-black at noon and identically black at midnight. A body
  inside a **SubViewport** keeps the engine's lighting, because that is a preview — the skin
  maker and the settings gallery put the model in a world of their own with an orbiting camera
  and their own sun and fill, and there is no cell under it to read. The K-key pose clone is a
  plain instance in the main viewport, so it is lit like the player's own body
  (`probes/probe_body_light.gd` reads the rendered frame back).
  **...and it shares the world's sky light**: the native `PlayerModel` feeds the body through
  `apply_item_lighting`, so it gets the same `sky_light_warmth` as the terrain and dropped
  items — white at every hour, since the sunrise/sunset ground tint was removed.
  `ChunkManager.get_body_sky_warmth` remains as the menu accent's source, but it is the same
  tint rather than a body-only exception (`probes/probe_body_light.gd` reads both materials,
  at noon and at the horizon).
  **The body is a scene node, not code**: `Main.tscn` instances `assets/models/player_model.tscn`
  as `Player/PlayerModel` (scale 0.05625, +0.0844 z; the native `PlayerModel` is that scene's
  root and `player.glb` is its child), and `PlayerController::_ready` only *finds* it by
  name and reparents it under `ModelPivot`, a wrapper it creates with `memnew` for the body-yaw to
  turn. That wrapper is what kept losing it: it has no owner, and `PackedScene::pack` saves only
  nodes whose owner chain reaches the scene root, so a body reparented into it is not in the packed
  tree at all. Packing this scene after `_ready` writes it with no `PlayerModel` and prunes the
  body scene's ext_resource; packing it before `_ready` keeps it. The editor runs `_ready` on its own
  copy of the scene, so its next save emptied the file: 2 Oct, 24 Nov and 27 Nov are one bug, and
  the old uid was never it either — the loader resolves the glb it names. So the controller now
  builds the pivot and reparents only outside the editor
  (`is_editor_hint()`), leaving a save to write back the hierarchy it was given, and a scene that
  has somehow lost the node is stood back up from `player_model.tscn` by
  `godot_bindings/player_controller_body.cpp` — same transform, hidden, loaded by path — with a
  warning naming the node and its ext_resource to restore.
  `probes/probe_player_model.gd` exits non-zero when the body is missing or broken. The body scene
  has no `AnimationPlayer` node: native `PlayerModel` at its root builds the host it plays its
  clips on (`Clips`), so a scene node would be a second, unused one
- **A native static method the analyzer says is missing is the EDITOR's DLL, not the code.**
  `Static function "is_item_tool()" not found in base "GDScriptNativeClass"` is not a mistake in
  `src/godot_bindings/block_textures.cpp`: the method is bound there, the game builds and runs, and
  a headless `--script` run of the same tree is clean throughout. The editor loads
  `bin/libgdextension.windows.editor.x86_64.dll`, which is a DIFFERENT build target from the
  `template_debug` DLL a running game uses, and it binds that class list at load — so a method
  added since the file was built does not exist as far as the analyzer is concerned, and the
  error names the class rather than the file it was asked about. building the old editor target, then
  restart the editor, because a running one keeps the old module mapped. The two build times are
  printed in `nav_trace`'s own header; on 27 Nov the editor's was two days older than the
  template_debug one, and that was the whole bug
- **The body plays two poses and a rest: `Idle.anim` standing, `Run.anim` walking, blended onto a
  still pose with the idle added over the result.** The native `PlayerModel` builds its own
  `AnimationPlayer` (named `Clips`, the animations' host, never played) and an `AnimationTree`
  (named `ClipsTree`) that actually turns the parts. **...and one number is the whole walk**, which is vanilla's rule
  and the reason its slow walk is a walk rather than a shuffle: it measures the horizontal
  distance the body covered in a tick, eases it 40% of the way toward that figure each tick, and
  that ONE number is then both the phase's advance (one cycle per 0.6662 × 20 radians of it) and
  the multiplier on the swing (1.4 rad of leg, 1.0 rad of arm). One number, so cadence and step
  length can never disagree. That cap is a quarter block per tick, so a full swing is 5
  blocks/s, 80 degrees of leg against 57 of arm, one cycle every 2π / (0.6662 × 20) = 0.4716 s.
  **The clip's own base is none of those numbers, and that was the whole visible difference from
  vanilla**: `Run.anim` swings 16.8 degrees at one cycle a second, on exactly vanilla's phase
  structure (the legs opposed by a half turn, each arm against its own leg) but at a fifth of its
  amplitude and half its cadence. So `_prepare_run_clip` measures each part's peak off its own
  keys at load and scales it to the vanilla angle for that part (`ClipRetarget::scale_stride`
  with the per-part `gains`), keeping the clip's SHAPE and replacing only its base; a model or
  clip that changes does not need this file edited, because the base is measured rather than
  assumed.   **That number is the tree's blend weight**, `Blend2(rest, run)`: at 0 the legs are held
  on the rest pose, at 1 they are the whole walk, and at 0.5 they swing half as far (measured:
  40.1 degrees against 80.2). It is also the `AnimationNodeTimeScale` the run plays through
  (the walk amount × clip length / 0.4716), because the phase advances by the amount too.
  So there is ONE amplitude writer: the clip's keys stay at vanilla's full swing whatever the body
  is doing (1.400 rad of leg, 29 keys, measured), and nothing scales them twice.
  **The fade is that number moving** -- `amount += (target - amount) * 0.4` a tick (`SWING_EASE`),
  about 0.4 s to rest -- so a stop is the swing SHRINKING to nothing rather than a timed crossfade
  between two poses, which is why nothing snaps. Measured: the leg is under 2 degrees 360 ms after
  the body stops, and the largest frame-to-frame change in the arms' roll across the whole stop is
  0.02 degrees.   **The loop point is closed, not merely matched.** A hand-authored clip eases into
  and out of its own first and last keys (Blockbench bakes bezier easing into every
  key, and the ends have no neighbour to average against), so `Run.anim` crossed zero
  at 31 deg/s at its wrap and 103 half a cycle later -- at 17 degrees that was
  invisible, at vanilla's 80 it is a crawl at every end/start. `ClipRetarget::
  smooth_cycle` fits each limb track to ONE harmonic of its own motion and evaluates
  that at the clip's own key times: one cosine is exactly what
  a walk is, so both crossings then happen at the same
  maximum slope (503 deg/s each, measured) and t=0 and t=length are the same point of
  a periodic function. Amplitude and phase still come from the clip, and the fit runs
  BEFORE the vanilla re-scaling, so the peaks measured afterwards are the peaks that
  play. More harmonics keep more of the source's skew -- and the skew IS the easing:
  a 3-harmonic fit reproduced it so well that the seam stayed 4.6x slower than the
  middle, which is why one harmonic is the default rather than a limitation.
  **The body is a blend tree, and the arms' hang is layered rather than copied.**
  Minecraft's walk pose is the swing and then ADDS what has nothing to do with walking: on
  each arm a roll that never leaves the body's side (0 to 0.1 rad out and back over a 3.5 s
  cycle, so it hangs 0.05 rad out on average, mirrored between the two arms) and a 0.05 rad
  nod over 4.7 s. `Idle.anim` already carries
  both for the arms -- its two tracks are a roll about that axis, **0 to 3.4 degrees
  outward** (measured) -- so the walk gets them by having the idle **added over** it.
  It is added by `AnimationNodeAdd2` at a FIXED amount of 1, so the idle has exactly one node
  that plays from the moment the body exists and is never re-entered: a stop leaves its phase
  where it was (measured: across a stop its roll runs -2.93 to -0.06 degrees with a biggest step
  of 0.02, so it keeps breathing instead of restarting). The state is the other node -- the
  walk's weight in the blend -- so standing is weight 0 and the pose is the rest blend plus that
  roll: the hang is never applied twice. Walking, the arms' roll sweeps the idle's own 0 to 3.44
  degrees and DRIFTS at its own 4.2 s pace (measured: 3.44 degrees of span at a walk's amounts
  while the leg reaches 80, where a copied constant would read a flat line). Nothing is baked
  into either clip: both are played on the model's own rest pose. Two things follow from the tree
  that a track could not do -- the rest pose is a CLIP of its own rather than an absence (a blend
  holds nothing for a part neither side names, so the legs would keep their last stride pose
  instead of settling out of it), and the run's cadence is an `AnimationNodeTimeScale`, since an
  `AnimationTree` has no `speed_scale`. `skip_head_look` deactivates the tree and writes the captured rest pose over the six
  body parts, so a frozen clone neither walks, breathes, nor keeps a stride pose. Every figure above is Minecraft 1.8's own, restated as behaviour
  and measured against this body's clips.
  Both are re-homed onto this rig's part names at load by
  the native `ClipRetarget` (the clip files call the second arm and leg `arm_001`/`leg_001`; this
  body calls them `arm2`/`leg2`) and both are forced to loop, because `Idle.anim` was saved
  without one -- nothing had played it yet. Each clip is then given a **rest key for every part it
  does not move** (`_add_rest_tracks`): a clip animates only the limbs it has tracks for and the
  `AnimationPlayer` leaves everything else exactly where the previous clip left it, so stopping a
  walk froze the legs mid-stride -- `Idle.anim` names the two arms and nothing else. One key at the
  rest rotation makes each clip the whole pose, and a leg crossing from the run into the idle eases
  back over the blend instead of snapping there. The head is not a channel of either clip:
  `_track_head_look` owns its quaternion, which is why `clip_retarget` is told the code drives it.
  The `Idle_new`/`Walk` pair the old model pack came with was loaded by nothing and has been
  removed: `Idle.anim` and `Run.anim` are the body's only clips. Measured by
  `probes/probe_player_anim.gd`: the clip's base is vanilla's 80/57 degrees, a full swing plays a
  cycle every 0.47 s, half the pace is half the swing over the same keys, the full swing comes
  back exactly, a stopped body is held just short of still, the loop closes on its own value and
  crosses it at the speed it crosses the middle of the cycle, the tree has both states and the idle
  layer wired with no clip carrying a copied arm hang, and standing adds nothing while walking adds
  the idle (legs untouched either way, and the idle's own track turning 0 to 3.4 degrees).
- **A run cycle was separated out of `assets/models/source/runanimation.glb`** (a source asset:
  nothing loads it at runtime, and it lives in `source/` for that) into
  `assets/animations/Run.anim`: 1 s, looping, the four limbs' `rotation_3d` tracks (29 keys each, on
  the glb's own part names — `arm`, `arm_001`, `leg`, `leg_001`, the import remapping `arm.001` to
  `arm_001`). The glb is a Blender glTF export that split one cycle into one action per body part,
  so it carries six animations and no skin, and the head and torso slices hold a single key because
  neither part moves. Two things about that import make the obvious merge wrong, and both are worth
  knowing before the next one: every slice carries a track for EVERY limb, three of them one-key
  stubs, so concatenating the six leaves four tracks per path and the stub that comes last wins —
  the cycle imports flat; and `translation`/`scale` are constant on every channel, so the importer
  keeps no position or scale tracks at all (the glb's own accessors: `rotation` spread 0.30 on each
  limb, `translation`/`scale` spread 0.0). The merge keeps, per `(path, track type)`, the track with
  the most keys. The native `PlayerModel` plays it while the body walks, with `Idle.anim` standing.
- **Minecraft-style head look**: the body's `_track_head_look()` points the head at the
  player's LOOK, not the camera — it rebuilds the aim basis from the controller's world
  quaternion + pitch (pitch read back out of `get_aim_direction()` in the controller frame) and
  unwinds the head's parent transform so it composes with the model flip, body-yaw lag, and
  player yaw. Camera-tracking was fine in the back view but the 180°-flipped front-view camera
  spun the head a full turn (the bug). Pose clones and previews without a controller in their
  ancestor chain resolve the scene's live `Player` node; only scenes with no controller at all
  fall back to following the viewport camera
- **The third-person hand holds the selected block**: the body's `_init_held_item()`
  parents a `MeshInstance3D` to the rig's `arm` — the -X side, which is the right hand because
  this body faces +Z — so the walk's swing, the idle's hang and the body's yaw carry it with no
  code of its own, and the F5 cycle shows it in both third-person views and hides it with the
  body in first person (visibility is inherited; nothing here asks about the camera). The grip is
  MEASURED off the arm's own mesh box rather than written in model units: the box's bottom is the
  end of the limb and its +Z face is the side the body looks along, so the item is centred on that
  point and pushed out by half its own depth to rest against the palm; an item's size is 0.855712 of
  a block  (vanilla's 0.4, grown 1.3x, then 1.6x, down 15%, up 10%, then 10% again), an `item2` sprite's a
  separate 0.52 (the figure every sprite had before item1's tuning began), and a block's 0.3588 (0.4 × 1.3 × 0.6 × 1.15: a cube reads
  bigger than a card, and it is tuned on its own) against this rig's 0.675-block arm (`HELD_ITEM_ARM_LENGTHS` /
  `HELD_BLOCK_ARM_LENGTHS`), so a re-modelled or re-scaled arm moves the hand with it; a block
  also rides one sixth of its own height above the hand (`HELD_BLOCK_RISE`), which puts the
  grip on its lower third instead of its middle. Geometry is the shared `ViewmodelMeshes` binding the first-person hand
  and the dropped items already build from — a block as its own shape's selection boxes (a slab
  is held as a slab, a stair as its two boxes) and an item as the extruded sprite, one mesh cached
  per block id. It wears one `item_shader.gdshader` material with the body's own cell light (the
  `item_light` `_push_world_lighting` eased for the body), so a torch in the hand and the arm
  holding it cannot disagree with the ground they stand on. Only a body the player is driving
  holds one: the skin-maker and settings previews are SubViewports with no cell to read
  (`_body_material` is null there), and a goblin or the K-key pose clone has no controller above
  it. The poses are ours: a **sprite lies flat in the palm** — its biggest face is its picture,
  and a picture standing on edge reads as a card pasted on the air (the bucket in the hand was
  exactly that), so `HELD_SPRITE_TURN` turns it a quarter turn about the arm's cross axis, which
  puts the picture face DOWN with its top edge along the body's facing. A **block is turned 45
  degrees about Y** (`HELD_BLOCK_TURN`): square to the body its back face sat flat against the
  palm and read as a placed block glued to the hand, so the turn carries it by a corner instead.
  The grip is measured on the TURNED box, because a cube on the diagonal reaches further forward
  than its back face did — half the untouched depth would sink that corner into the forearm —
  and `HELD_BLOCK_BACK` then pulls it 0.05 of a block in from flush, toward the arm.
  Both are centred on the hand sideways, and
  each rides up from it: a block by a sixth of its own height, a sprite by a fixed 0.05 of a
  block (`HELD_SPRITE_RISE`), so neither rests on the wrist. **There are two presets.** Every
  sprite lies flat; one that names no pose, and an `item3` one, then take `HELD_ITEM_TURN` — half
  a turn about its own cross axis, a quarter about Y and 135 degrees about Z, all on top of the
  quarter that lays every card flat. In the node's YXZ order they are applied Z, X, Y: spun in
  its own plane, laid flat and flipped, then swung about the vertical. Three knobs that all just
  turn the artwork in the palm, and those two poses share the whole preset — the turn, the
  0.855712 size and the 0.48 seat. The `item2` sprites (the buckets, the torch, the ingot) keep
  the plain flat turn and a preset of their own: 0.52 of a block, and `HELD_ITEM2_FORWARD` /
  `HELD_ITEM2_RISE` for the seat — figures written out rather than inherited, because a preset
  that moves things nobody asked to move is how item2s lost 0.05 of a block of height the day it
  was added. Which pose an id names comes from `data/items.json` through
  the native `ItemPoses` — the ONE reader the two hands share, matched by NAME because item ids
  are positional.
- **The arm holding it sits 18 degrees forward** (`HELD_ARM_PITCH`: `pi/10`, vanilla 1.8's own
  item pose, restated as a behaviour of ours). The turn is applied at the SHOULDER rather than
  written onto the arm: `_init_held_arm` puts a `HeldArmPivot` Node3D between the rig and the
  right arm, at the arm's own position, zeroes the arm's local position onto it and leaves its
  rotation exactly where the model put it — so `_pose_held_arm` composes a turn OVER whatever
  pose the AnimationTree has the arm in, the held item (a child of the arm) follows by itself,
  and `_clip_rest["arm"]` is still the base the walk's keys are measured from. A write on the
  arm instead is replaced by the tree the next frame, and compounds with the tree inactive.
  It is set from `_hold`, beside the item's own visibility, so the arm and the thing in it can
  never disagree, and it SNAPS: vanilla switches the pose with no fade, and an ease here would
  be a deviation of ours. The pivot goes in before `_init_body_animation`, because `_clip_for_rig`
  builds track paths with `get_path_to()` at load — the right arm's track is
  `HeldArmPivot/arm` from then on, which is why the clip's tables are keyed by PART and the
  paths are resolved per part (`_part_path`/`_part_of_path`); a gain table read by path would
  otherwise leave the arm on the clip's authored 16.8 degrees instead of vanilla's 1.0 rad.
  Every body gets the pivot, on the arm THAT body holds things in (`_held_arm_name`: `arm` for
  the player, `arm2` for a goblin — its mesh faces −Z, so its right hand is the +x side), and
  a preview holds nothing, so its shoulder stays at 0; a goblin's torch is in the OTHER
  hand (`hold_offhand`, below), which is a holder of its own with the same grip maths and none
  of this pose. Vanilla's rule is two halves and one order — the walk swing HALVED, then 18 degrees off —
  so the scaling is `HELD_ARM_SWING` on the run clip's arm track (`_set_held_swing`, set beside
  the turn so the two cannot disagree): a turn cannot ride the pivot, but a scaling can ride the
  clip, which carries the walk and nothing else, and the idle's hang is added over it unhalved,
  which is vanilla's order too. It is event-driven rather than a per-frame write, so nothing
  compounds with the tree stopped, and the mixer's cache is cleared so the half lands in the
  frame the item does. Measured by
  `probes/probe_held_pose.gd`: the pivot takes the arm's seat in the chest's frame with the arm
  centred and its rotation untouched, the run clip still reaches it at vanilla's 1.000 rad empty-handed, the shoulder is
  -18 degrees while holding and 0 empty-handed, the item's own position turns exactly 18
  degrees FORWARD about the shoulder (this rig faces +Z with the arm hanging -Y, so the
  screenshot-free proof of the sign is that z rises), with the body animating again the
  pivot holds while the arm's rotation keeps moving under the tree's pose, and at a full
  swing the holding arm draws 29.8 degrees against 58.4 empty-handed while the legs stay at
  80.2 either way.
- **The punch and the place swing the main hand** (`SwingPivot`, `_apply_hand_swing`): the stroke the
  first-person hand has always had, on the third-person body — and the triggers are not re-read.
  That hand already owns every one of them (a left click and a landed hit through the controller's
  `punch()` call, a placed block, a crafting table, an item that swaps itself, the break loop that
  repeats while LMB is held), so the `Viewmodel` node says so ONCE — `swung(strength)`, emitted from
  `punch()` (1.0), `place()` (0.75) and the break loop's repeat — and the body connects to it
  (`_connect_swing`, on the controller's own `Camera3D/Viewmodel` path, the one the controller
  punches through). A body the player does not drive — a preview, the K-key pose clone, a goblin —
  has no controller above it and hears nothing, so its arm never swings on its own. The stroke is
  written on a `SwingPivot` Node3D between `HeldArmPivot` and the arm, at the same joint and at
  zero, so it COMPOSES with everything the arm already does — the tree's walk pose, the idle's
  hang, the 18-degree held turn, an inspection — instead of fighting any of it, because the arm's
  own local rotation belongs to the AnimationTree and is rewritten every frame. Being the arm's
  parent it carries the held block or item with no per-frame item code, and the arm's track path
  is `HeldArmPivot/SwingPivot/arm` from then on, which the clip's tables already resolve per part
  (`_part_path`). The clock is the reference's six ticks, 0.3 s (`HAND_SWING_SECONDS`) — the
  hand's own 0.225 s was copied here for several revisions, and a stroke that short shows only the
  low half of its arc because its top lasts 36 ms —, a place is the same arc at 0.75.
- **The third-person stroke is three terms on three different clocks; the version of it that had
  ONE clock read as a wave.** Three versions were wrong in three different ways. The first pitched
  the shoulder and nothing else — a hinge, and it read like one ("it kinda just rotates the arm
  up"). The second gave the sideways motion to a sine that reverses through the stroke, which is a
  thing the first-person arc does have — but in `compute_swing_pose`
  (`src/core/viewmodel_math.cpp`) that sine is a 0.15-unit PERPENDICULAR OFFSET laid over a
  rotation interpolated all the way to a peak pose, and it is the PEAK that makes the stroke:
  `PEAK_ROT`, 10 degrees of pitch, 30 of yaw and −5 of roll, so the hand finishes across the body.
  With no peak to commit to, the arm pointed dead ahead and waved around it. The third put the peak
  in but gave the whole stroke a single symmetric bell, and a punch whose rise and fall are mirror
  images is a slow wave: the hand is still climbing at the halfway point, which is where a blow is
  already on its way back. So the shape is the REFERENCE's own — `the reference model`'s attack pose,
  taken as behaviour rather than code, the same relationship `compute_swing_pose` has with the
  first-person one — and that shape is
  three terms. The RISE snaps: the progress is eased once with `1 - (1 - t)^4` and the sine of THAT
  is taken, so the arm is at `HAND_SWING_PITCH` (1.2 radians on top of the holding pose's 18 — the
  reference's own number, not a rescaling of it) about a sixth of the way into the stroke, and a
  second, slower sine on the progress is its `bb` (see the aim below). The ROLL
  (`HAND_SWING_ROLL`, 0.4 radians about the body's forward axis) carries the arm INWARD through the
  middle of the stroke — zero at both ends, at its widest halfway — so the elbow leads and the fist
  crosses the body's own middle: the reference's `roll = -0.4` (negative for the arm it attacks
  with) MIRRORED, because this body's blow comes in. `HAND_SWING_LATERAL` is that one switch, and
  it turns the arm's yaw and the chest's turn with the roll, because the three are one motion: a
  roll that comes in while the chest turns out is an arm fighting its own shoulder. It was flipped
  on a guess once before and read wrong — but that was with the clock mirrored, the aim missing
  and the angles rescaled, so the guess was never really tested. The YAW (`HAND_SWING_YAW`, 0.2 radians: the body's own share, which the attacking
  arm takes twice on top of the turn the chest already gives it)
  is the body's own twist: one whole turn of a sine on the SQUARE ROOT of the progress — out, back
  through where it started, and home — with the attacking arm taking twice the body's angle.
  **All four of those are the reference's numbers in the reference's units, and the file says so.**
  For several revisions they were not: they had been rescaled into degrees and then TUNED down to
  74/7/7/7 to quiet what looked like too much lateral motion, which was really a mirrored clock
  (`sqrt(1 - t)` where the reference has `sqrt(t)`, so the whole lobe was at the wrong end of the
  stroke) and a missing aim term. Tuning around a bug makes the bug harder to see: the tuned pose
  cannot be checked against the reference at all, because it is no longer the reference. What holds
  it now is `probes/probe_third_person_swing.gd`'s formula check, which restates
  `the reference attack rule` and compares the pivot's own rotation to it across the whole stroke at
  three aims — 0.056 degrees at worst, with the lateral terms mirrored on both sides of the
  comparison so the deviation is measured against what this body means to do. A number in this
  stroke changes only with a citation, and the mirror is the single number that is this project's
  rather than the reference's. Raising the arm's 1.2 and the aim's 0.75 to "get it higher" was tried
  and reverted, for a reason worth keeping: those two terms peak at DIFFERENT points of the stroke
  (the rise at a sixth of the way in, the aim at half), so a bigger aim term drags the maximum late
  and flattens the top into a rise-hold-come-back — two poses and a pause, which is what it looked
  like. Anything that makes this arm climb higher has to scale the whole rise, not add a second,
  later bell to it. That
  third clock is why the arm keeps moving after the hand has stopped climbing. Its clock counts up,
  0 to 1 (the elapsed fraction of the swing), so the twist is `sin(sqrt(t)·2π)` and is already a
  quarter turn in by a sixteenth of the stroke — the body is most turned round almost at once and
  home by the end. It was written on `sqrt(1 - t)` here for several revisions on the reading that
  the reference counted down, which put the whole lateral lobe at the MIRRORED end of the stroke.
  **And the blow is AIMED.** The rise is not `aa` alone: the reference's is `aa·1.2 + bb` with
  `the aim term` — the head's pitch, in radians, positive looking
  down, which is what its `the head's pitch` is. So a level look adds 0.525 rad of lift, a look 40
  degrees down adds nothing at all and a look 40 up adds 1.05: punch the floor and the arm stays
  low, punch the sky and it comes up overhead. Ours had the level-look value baked in as a
  constant, so every blow rose the same amount at every aim; `AIM_LEVEL` is that 0.7 rad and the
  term now reads `_aim_pitch()`, the same number `_track_head_look` puts the head at, so the head
  and the blow cannot disagree about where the body is aiming. It is read LIVE each frame rather
  than latched when the stroke starts, as the reference reads it, so a swing that turns mid-arc
  turns with it. Yaw outermost and
  roll innermost, the reference's own composition, and every sign through `_inspect_sign`, so a −Z
  mesh punches forward on the same turn the other way, opens away from its own body and carries its
  hand toward its own middle.
  **And the holding pose is composed UNDER the stroke, not replaced by it.** The reference adds
  its attack angle to its own held-arm rule — the same 18 degrees, `its held-arm rule` — so a
  full hand finishes 18 degrees higher than an empty one, and that asymmetry is the reference's
  and is kept here. (The inspection pose in the same file does the opposite — crossfades the
  shoulder's turn against its own — because it raises the arm to 80 degrees, where the two
  composed put the hand over the face. They are different poses with different answers; a stroke
  is the one the reference has, so it follows the reference.)
  **The chest turns too.** The reference's routine also twists the body box (`the body's turn`, 0.2
  radians, `CHEST_TWIST`) and positions both arms from that twist — `a point five units out from the spine`, a point
  five units out from the spine, turned by `b`. `_init_chest_pivot` puts the torso and BOTH
  shoulders on one node at the spine, which gives both halves from the one number: the box turns
  and the shoulders swing round with it, and the legs and the head stay out of it as they do in the
  reference.   Measured: at a level look the far end is (0.09, 0.25, 0.96) in the body's own frame —
  0.96 forward, 0.25 ABOVE the shoulder (14 degrees above horizontal) and 0.09 in toward the body's
  middle; the hand crosses 8.44 rig units IN past the shoulder's side line and comes 4.11 back OUT
  past it, which is the check that holds the lateral mirror (the reference itself is the other way
  round); the arm reaches 0.50 sideways at its widest and the two visits to the same point of the
  stroke sit 37.2 degrees apart, which is what the third clock and the chest together do to the
  path; the arm's ELEVATION at a fifth of the way in is −5.7 degrees looking 45 down, 13.5 level
  and 32.7 looking 45 up, so the strike swings 19 degrees either side of a level look's own arc,
  and further still at a steeper look; the rise has ONE apex, at 0.20 of the stroke, with 2 of 21
  samples within 3 degrees of it; the item climbs 16.6 rig units looking level, 13.7 looking 45 down and 19.2
  looking 45 up, which is the aim; a full hand reaches 17.6 degrees higher than
  an empty one; a place is 0.75 of it; and a second click RESTARTS from the
  top at the newest weight rather than stacking or speeding up, because there is one stroke and one
  weight and nothing to add. The first-person hand's clock ticks ABOVE its `visible` test, so the
  break loop's repeats keep arriving while that hand is hidden in third person, and a place
  made in third person no longer leaves a stale full stroke for the frame the camera comes back.
  Measured by `probes/probe_third_person_swing.gd`: the wire on the real player's own body, the far
  end, the crossing and the loop, the hand opening OUT past the shoulder's side line and crossing
  back IN past it, a full hand's far end sitting the holding pose's 18 degrees above an empty one's, a
  place at 0.75, a restart landing on the SAME far end, the item keeping its distance from the
  shoulder while it rises 16.7 rig units, the chest turning into the stroke and back to nothing at
  both its ends, the held turn still exactly −18 through all of it, and
  the legs still reaching 80 degrees of stride under the stroke. The probe
  measures the arm's DIRECTION rather than a pitch angle, because that
  is what a player sees move, and against the direction the arm RESTS in — not straight down: the
  held pose has already turned it 18 degrees forward.
- **The offhand holder** (`hold_offhand` / `_seat`): a goblin's torch (a quarter of them spawn
  with one, and a torch it picks up goes into that hand while it is free —
  [mob-plan.md](mob-plan.md) item 16) hangs from the arm the caller names — `arm`, its LEFT, because the
  mesh looks down its own -Z — as a second `MeshInstance3D` with its own item material. The
  grip maths is `_seat`, the same function the main hand uses, so the size, the turn, the seat
  and the `alpha_scissor` exist once; what the offhand does NOT get is `_pose_held_arm` (no
  18-degree shoulder turn, no halved walk swing) — an offhand item hangs at the side and rides
  the arm's own swing. `facing` mirrors the seat for a body whose mesh looks down -Z: the hand
  is the arm box's other end and the artwork is turned with it (`HELD_MIRROR_YAW`), or the
  torch is drawn behind the hand and its sprite upside down — `probes/probe_goblin.gd` holds
  the drawn position to the mesh's face side.
- **The main-hand holder and the inspect pose** (`hold_main` / `_init_main_hand`): the same
  holder a second time, for the one thing a goblin picks up — and held with the PLAYER's own
  rule, not the offhand's: `_seat` for the grip, then `_pose_held_arm`, so the shoulder tips
  `HELD_ARM_PITCH` forward on the arm the body holds things in (the goblin's `arm2`) and the
  walk's swing halves over the same arm (`_set_held_swing` reads `_held_arm_name`, and
  `_clip_for_rig` re-homes a limb that a pivot has moved out from under its own name). An arm
  hanging dead straight at the side is what did not read as held. The holder itself is
  `_main_hand_item` and its own `MeshInstance3D` on the arm the caller names — a goblin's `arm2`, its RIGHT, which is +x in
  the mesh's own space because that mesh looks down -Z — with `facing := -1.0` so the hand is the
    arm box's other end and the artwork turns with it, and `_seat` again, so the grip maths,
  the turn, the seat and the `alpha_scissor` are still written once — sideways, on the arm
  BOX's centre line, which is not always the arm node's: the goblin's arms hang from the inner
  face of their box, so centring on the joint hung a pickaxe half an arm's width off its arm
  (`_seat`'s own comment, and `probes/probe_held_pose.gd` / `probe_entity_light.gd` measure the
  item's box against the limb's). It is deliberately NOT
  `_held_item`: that holder is the player's hotbar hand and asks its host for
  `get_selected_hotbar_slot`, which no mob has. `get_main_hand_global_position` mirrors the
  offhand's, and the native `MobLights` gather reads both hands' pairs, so a torch in either — or one
  in each — lights the world. `_main_hand_filled` is what the pose follows, and it is true for
  either body's holder, so an emptied hand is the only thing that puts the arm back down.
- **The inspect pose** (`inspect_pose` / `set_inspect_pose(on, pitch)`): the one place a pose is
  written OVER a body's clips without stopping them. A goblin with a fresh item raises
  that arm until the item is in front of its face and holds it for three seconds, and the tree
  rewrites the arm's local rotation every frame, so a write on the arm alone is replaced by the
  next pose the clips produce. So `_process` steps the body first (`_animate_body`: the walk the
  goblin arrived in settles out of its stride and the body keeps breathing — a tree STOPPED for
  the pose is a goblin standing halfway through a step, which is what this did first, and a
  goblin takes its item at the end of a walk) and then writes `arm2.quaternion = _clip_rest["arm2"] * Quaternion(Vector3.RIGHT, deg_to_rad(pitch) *
  sign)` — with the shoulder PIVOT let go for the frame (`_pose_held_arm(false)`), because the
  18-degree held turn and this angle are two poses of the same arm and composed they would put
  the hand above the face; `set_inspect_pose(false)` gives the pivot back if the hand is still
  full, which is a kept tool back at its side — and still calls `_track_head_look()`, because
  the head is the half that is looking at it. The write LANDS because the tree is processed
  first: `TREE_PRIORITY` is -1 (a lower priority is processed earlier), so the clips have had
  their turn by the time this frame's pose is written, and both a walking body and a held arm
  are right in the same frame. The release is a MOVE: `_inspect_share` falls
  from 1 to 0 over `INSPECT_LOWER_SECONDS` (0.28 s) with the clips still playing under it, the arm's
  angle written as that share of the inspection's and the shoulder's held turn as the
  complement — so the item comes down from the face to the side in one continuous movement
  instead of the arm teleporting and the clips picking it up at 80 degrees. Taking an item UP
  is a movement too (`INSPECT_RAISE_SECONDS`, 0.2 s): the arm travels from the held pose to
  the face rather than being written at 80 degrees in one frame. A hand that is EMPTY by the
  time it comes down — the item was thrown back — also lets the shoulder's 18-degree held turn
  go to zero as it lowers, instead of rising to 18 and snapping off on the last frame. The sign
  belongs to the MESH: the player's rig faces +Z and comes forward on -18 degrees
  (`_inspect_sign` = -1), a goblin's faces -Z and comes forward on the same "forward" with the
  opposite turn (`goblin_model.cpp`'s `INSPECT_SIGN` = 1), and the pitch is the caller's number
  rather than a shared constant. `probes/probe_goblin.gd` holds the raised hand in FRONT of the
  mesh and above its resting place, inside the neck's own `HEAD_PITCH_LIMIT`, and
  `probes/probe_entity_light.gd` holds a real torch there.

## Cameras, targets and overlays

- **F5 camera cycle (Minecraft)**: first person → behind → in front (face view). Both
  third-person cameras sit on the player's look ray 4 blocks out and are pulled in before solid
  terrain by `camera_clear_distance()` (0.25-block solidity samples through
  `CollisionResolver::is_solid_at`, min 0.25). Camera rotation is the player's look rotation
  directly (front view mirrors: (−pitch, π)); aim-derived rotations locked up near vertical. The
  body lags the look through the `ModelPivot` wrapper (added in `_ready`): the torso eases
  toward the travel direction at 0.3/20 Hz tick — moving or midair — and holds standing still,
  clamped so the head leads by at most ±35° before dragging it (body-yaw semantics; dials are
  `kBodyTurnPerTick`/`kBodyMaxYaw`)
- **Eye-ray block targeting**: `ChunkManager::raycast_from_camera()` casts from the player's EYE
  along the look direction via `get_aim_origin()`/`get_aim_direction()`, with a Camera3D
  fallback only for scenes without a controller — so first/back/front views always aim at the
  same block and the outline sits under the crosshair. `Main.tscn` centers the PlayerModel
  (+0.0844 z origin; pose clone mirrors it) so the head's rotation axis lands on the player's
  x/z and the eye lies on the head axis like `vanilla model`
- **Punchable combat dummy (dummy egg)**: the native `PoseCloneDebug`
  (`src/godot_bindings/pose_clone_debug.cpp`) spawns a **rigid** copy of the player
  model (no Idle animation, no head tracking) as a physics body standing on the aimed block,
  with a bright depth-test-off cube at every mesh's origin (`pose_pivot_marker.gdshader`);
  because the glb pivots are baked, those origins are the real joints. The native `Dummy` runs vanilla
  1.8.8 living-entity movement — 20 tps gravity/drag, pre-move ground-drag read, landing
  velocity zeroing, and interpolated rendering between ticks. Left-click punches it
  (`PlayerController::try_punch_dummy`, 3.0-block survival reach against the vanilla 0.6×1.8×0.6
  box): base knockback 0.4 blocks/tick away from the attacker (+0.4 up, capped), an extra 0.5
  along the attacker's facing + 0.1 up when **sprinting** (the vanilla sprint-attack bonus), a
  10-tick hurt-resistance window so spam can't stack, held-LMB re-attacks every 0.5 s, and
  mining is suppressed while the dummy is under the crosshair closer than the aimed block. The
  swing also carries the **held item's damage**: `try_punch_dummy` reads `attack_damage` from the
  registry (the number the item's tooltip states) and passes it third, so a hammer hits for 5
  where a stick hits for the bare hand's 1 -- vanilla's rule, where the item's number already
  includes the player's base, and the receiving body still owns the hurt window and its armor.
  Console prints (`print_pivots`) list each part's origin for verifying the markers against the
  transform hierarchy. The `dummy_egg` item (use kind `dummy` in `data/items.json`) spawns the
  same dummy from the hotbar where the crosshair is aimed, through `spawn()` and ToolLoader
- **Goblin spawn egg**: `goblin_egg` (use kind `goblin`) is the dummy egg's shape for the other
  entity the game spawns. The item puts no voxel in the world: PlayerController emits
  `goblin_spawn`, the native `ToolLoader` connects it to the same `goblin` tool the Tools page's button
  and the G key open, and `spawn()` builds the body — so an egg cannot make a different goblin
  than the tool does. Both eggs also emit `block_placed`, which is the viewmodel's place swing:
  a spawn is a USE, and a spawn with no motion reads as the click having done nothing until the
  thing appears
- **Chunk border overlay (F3+B)**: the native `ChunkBorders`
  (`src/godot_bindings/chunk_borders.cpp`; deferred tool, `toggle_chunk_borders`
  on B with F3 held, so a stray B does nothing) draws the world's chunk grid around the player
  as unshaded, depth-test-OFF (X-ray) lines: verticals at
  every chunk corner spanning the player's slice ± 64 blocks, and the floor and ceiling planes
  of that slice as one square per chunk, the player's own chunk in a brighter colour. It is the
  tool for boundary bugs — a seam, a stale vertex or a face culled on the far side is a question
  about which chunk owns what, and a border hidden inside rock or under a liquid answers
  nothing, which is the whole reason for the X-ray. Rebuilt only when the player's CHUNK changes
  (the grid is world-anchored and the vertical span is measured from the slice, not from the
  feet, so walking inside one chunk cannot move a line), toggled in gameplay only (mouse
  captured) like the other debug keys, and not on the settings Controls page for the same reason
  the other debug keys are not. Pinned by `probes/probe_chunk_borders.gd`: the action is
  bound to B, every vertex sits on a 32-block multiple in x/z, both slice planes are drawn
  exactly at the chunk's floor and ceiling, the mesh is parented into the loaded scene with an
  unshaded vertex-colour no-depth-test material, and the toggle hides it and redraws the same
  grid
- **Hitbox overlay (F3+H)**: the native `HitboxOverlay` (`src/godot_bindings/hitbox_overlay.cpp`;
  deferred tool, `toggle_hitboxes` on H with F3
  held, so a stray H does nothing) draws every BODY's collision box as unshaded, depth-test-OFF
  wireframe in its own colour: the player's, and each mob's. The box is the SIM's, not the
  model's — the player's `PlayerSim::STANDING_SIZE` 0.6 x 1.8, 0.6 x 1.5 while `is_sneaking()`,
  mirrored as the fallback, and a mob's own through `goblin.cpp::body_size()` (1.4375 for a goblin,
  from `data/mobs.json` "height": its model's own height) — because that is the box every reach,
  step and shove question is asked of. The punch pick is one of them: `nearest_punch_target`
  reads `body_size()` and falls back to the player's 0.6 x 1.8 for a body that reports none, so
  a goblin is hit at its crown rather than 0.36 blocks above it. A body's
  node is the CENTRE of its footprint and its FEET, so its box stands from the node up and
  reaches half a body each way in x and z: centring it by `size * 0.5` on all three axes instead
  puts the near corner on the node and runs the body off to the south-east, which reads as "a box
  half a body off even though it is centred". Rebuilt every frame, unlike the chunk grid, because
  a body moves; limited to `RADIUS` 48 blocks from the player and `MAX_BODIES` 64, because five
  hundred boxed goblins are a wall of lines that costs a six-thousand-line rebuild a frame and
  answers nothing. Dropped piles are deliberately NOT boxed: they have boxes of their own in the
  physics (their own shape, their own turn), but the question this overlay answers is where a
  BODY is, and a pile's art already says where a pile is. Pinned by `probes/probe_hitboxes.gd`:
  the action is bound to H, the player's box is the sim's standing size standing ON the node (not
  offset sideways), a body in the goblin group is boxed and the box follows it until it leaves
  the group, a pile on the ground draws no box at all, and the toggle hides the overlay and
  redraws it
- **Texture pack system**: Custom texture packs with per-block texture overrides loaded from
  `user://packs/`, converter tool in `tools/pack_converter.py`. A pack is a directory holding
  `pack.json` (`name`, `schema`, `min_supported`/`max_supported`, `base_resolution`, optional
  `author`) and `assets/textures/<name>.png` overrides whose names match the built-in files in
  `assets/textures/blocks/`; a missing texture falls back to the built-in and a corrupt PNG
  degrades to it rather than dropping the layer. Commands: `/texturepack` lists packs,
  `/texturepack <name>` activates one (case-insensitive), `/texturepack off` returns to the
  built-ins. `python tools/make_demo_pack.py userdata/packs` generates a demo pack under
  `userdata/packs/demo`.
- **Block outline system**: Adjustable block outline with pulse effects, thickness control
  (0.0-0.99), fill box with separate color/opacity controls. **Fully native**: the
  `BlockOutline` Node3D class (src/godot_bindings/block_outline.*) replaces block_outline.gd —
  all 16 settings are exposed properties (read/written by the settings menu), raycast throttling,
  pulse animation, and material/geometry management all run in C++; mesh building lives in the
  tested `BlockOutlineBuilder`/`block_outline_mesh.cpp` core
- **Crosshair customization**: Adjustable crosshair with rotation, spacing, dot, and
  color-inversion modes
- **Shareable setting codes — one per codec-bearing category**: the categories with a codec
  (General, Block Outline, Crosshair, Advanced Rendering, Render) export and import their
  settings as one compact base32 string, written by the export icon beside their title and read
  back by the import icon (`FC-ABCDE-FGHIJ-KLMNO`, `FO-...`, `FG-...`, `FAR-...`, `FR-...`). The
  Sky section has no code of its own; its rows are carried in the Advanced Rendering `FAR` code,
  so its heading shows only the reset icon. The
  prefix names the area the code belongs to, so a code is only accepted by the section that made
  it — the import reports `Invalid code format` into that section's hint line and leaves the
  settings alone. Format: a version byte, then that area's values packed as tightly as their
  ranges allow (`_pack_float16` for fractions, whole bytes for small integers, a flags byte for
  the switches, 32-bit RGBA per colour), base32-encoded and dashed in five-character chunks.
  `_decode_section_code` checks the prefix, the version and the payload length before anything
  is applied. Import then runs the codec's `refresh` callable so the rows show the imported
  values immediately, and both directions report into the section's own hint label (auto-cleared
  after 3 seconds). `_export_crosshair_code`/`_import_block_outline_code` and friends are
  hand-written per area; the three manager-backed areas (General, Advanced Rendering, Render)
  share `_decode_section_code`. Adding a setting to an area means one more field in its packer
  and one more line in its refresh closure — a General code is 12 characters, Render 26,
  Advanced Rendering and Crosshair in the 50s.
- **Controls rebinding**: Settings → Controls page with per-action rebindable keys/buttons.
  Click a binding then press a key/button to rebind; Escape cancels. Bindings applied live to
  InputMap and persisted to settings.cfg. Per-row Reset restores the pristine project.godot
  binding.
- **Controls conflict detection**: Rejects rebinds that would map two actions to the same
  key/button with on-page hints. Physical-key aware comparison ensures captures and persistence
  agree.
- **Reset All controls**: Restores every action to its project.godot binding with single button
  click. On-page hints provide clear feedback for conflict resolution and reset operations.

## Block icons

- **Isometric block icon rendering**: `BlockIconRenderer` autoload singleton renders 3D
  isometric block icons for inventory UI using a SubViewport with orthographic camera at
  vanilla's dimetric angle (45° yaw, 30° pitch). Pre-renders all blocks asynchronously at
  startup and caches results. Supports custom block shapes (slabs, stairs, walls, poles,
  lowered) by building meshes from `data/block_shapes.json` selection boxes. Icons are 300×300
  resolution with AABB centering so all blocks appear at consistent distance. Integrated into
  hotbar, inventory slots, crafting cells, and drag operations with fallback to BlockTextures
  during initial load. `/testicons` command saves test renders to `user://`.

## The title screen and its transition

- **The title is an autoload layer, not a node in `Main.tscn`.** Seventeen probes instantiate
  `Main.tscn` by hand and then drive the player; a title screen living in that scene would freeze
  every one of them. `src/godot_bindings/menu_layer.cpp` arms itself only when `SceneTree.current_scene` is that
  scene, which is the one property a normal boot has and a hand-made fixture does not.
- **A title button is still a button.** The rows were designed at 240x28 units with 12-unit
  labels, against the 200x20 and 8-unit rows the death screen and the settings menu draw from
  the same `button.png` - so on the title they were 40% taller and half again in the text, and
  the focused row was near-white while the other two were dark blue-grey. Read together that is
  one bright slab among two placeholders, in an interface that does not match the game behind
  it. They are now the house row at the house fill: the same 200 x 20 units and 8-unit labels,
  the texture at its own grey with white labels, and the selected row lifted to 1.10 with the
  accent bar rather than becoming a different button. Darkening the three rows to sit them into
  the plate was tried between those two and looked like a dark-mode menu: the game's buttons are
  all this one light texture, and the title is the first screen, so it should show that
  interface rather than a variant of it. The row size is not a matter of taste here either -
  the texture, font and scale are already fixed by every other screen.
- **The row you are on turns its own colour.** Play goes green, Settings steel, Quit red, so the
  row says what it does before it is pressed; Quit is already two presses, and this is a second
  warning rather than the only one. Two details are not obvious from the code. The tint is a
  MULTIPLY of the texture's own fill (`#6d6d6d`), so a target hex is divided by that grey - the
  green's modulate is 1.36 in green, over 1 and fine, and that is the only way a grey texture
  reaches `#68944e`. And **Godot draws the focus stylebox OVER the state's box**, so a filled
  focus hides the pressed state entirely - the row would look identical held and hovered. Focus
  is therefore an empty box and the accent bar carries selection; `probe_menu.gd` checks that
  rather than trusting it, alongside multiplying each row's modulate back to its hex. At full
  strength the green and the red read as signals on a dark plate (a status light and an error),
  so both are pulled a third of the way toward the button's grey before use.
- **The light is wide streaks on a dark face, and it was two other things before it was that.**
  Each of those is worth knowing, because both look plausible in code. A soft band with a long
  tail (the first build) read as a moving gradient rather than a reflection: a ramp's profile
  never actually reaches zero, so the whole face went purple and drifted. A fine hatch (the
  second) is closer to what the effect is built from - single-pixel streaks at two angles - and on
  a 380 x 56 button it reads as FABRIC; a menu row made of purple cloth is not an enchanted item,
  and the report was exactly that. What is  recognised at menu size is the SWEEP: a few wide
  diagonals of light crossing the face with real dark between them, at a strength low enough that
  the row's own colour still shows. The shape was measured off the effect itself (a gif of it on
  black, 240 px square, 128 frames): the dominant bands there are 85 to 170 px apart, i.e. a
  third to two thirds of the frame, and what separates them is BLACK - it is mostly lit field with
  voids in it, not thin lines on nothing.  Ours is `assets/shaders/ui_sheen.gdshader`, driven by
  `src/godot_bindings/ui_sheen.cpp`: a 240-unit period along a -42 degree axis, 28% of it lit, the edges pushed
  in and out by a slow 2-D noise (the warp is what stops a band being a straight stripe) and the
  inside mottled by a finer one in 7-unit cells, from `#421780` through `#8C54DB`. The period is
  deliberately longer than the surface it is drawn on, so **only one band is ever on a surface**:
  a sheet crosses it and the rest is dark. That is the difference between a light passing over
  something and a pattern painted on it, and it is why the spacing is not a taste number - two
  bands is the hatching mistake at a bigger scale. It travels at 120 units/s, measured in interface
  units so the bands keep their proportions at any GUI scale. Three traps, each of which cost a
  pass:
  `VERTEX` in a canvas_item FRAGMENT arrives in the item's parent space, so a control's own
  position reads as distance from the origin (the cards lit face-on while the rows lit not at all,
  which looks like two unrelated bugs - the local pixel is `UV * size_px`); a face has to be masked
  with a rounded-rect distance field rather than an inset rectangle, or a square of light pokes
  over the bevel at all four corners; and the sheen controls lie ON TOP of the rows and of the
  profile and friends controls, so `mouse_filter` must be IGNORE or the default swallows every
  hover in the column.
- **The light is on the cards' frames and nowhere else, and both other placements were tried.**
  The rows went first. A 40-unit face takes the whole band, so every row was being crossed by a
  sheet of violet; that reads as a texture on a button rather than as light passing, and a row's
  own colour is a signal - green for play, red for quit - that the wash argued with. The wordmark
  went next, and it is the one worth recording, because the obvious build is wrong in a way that
  looks right in code. A Control laid over the word lights a rectangle, and a label's glyphs are
  sparse, so what it actually paints is the AIR between the letters. The material therefore has to
  go on the LABEL itself (`_wordmark.material`), and two measurements follow from that: on a Label,
  `UV` is the glyph's place in the FONT ATLAS - a sweep built from it restarts inside every letter,
  and the fragment's screen position (`SCREEN_UV / SCREEN_PIXEL_SIZE`) is the only continuous space
  a label has; and the blend has to be mix with the label's own colour preserved, because additive
  light on near-white text clips to white and the band vanishes there. That version worked and was
  still taken off: the title is the one element on this screen that has to read instantly as a
  word, and a band travelling through its letters is motion in the middle of it. What is left is
  the cards' 2-texel frames at 0.21, which is the part of a card that is an edge - and the reason
  the effect survives there rather than nowhere is that a frame is a border, so light along it
  cannot be mistaken for a change in what the panel says. `probe_menu.gd` pins the absence rather
  than the picture, since both removals would come back as "a subtle addition" in a diff: no row
  carries the light, the wordmark has no material, the cards' light is on their own rects and
  ring-only, the Controls are pointer-transparent, and the Reduce Motion setting that put the cards'
  light out has been removed.
- **The wordmark is the column's width, measured from the face it draws with, and it has no
  shadow.** At 40 units the title rendered 144.5 of the column's 200 - it stopped at 72% of the
  thing under it, the only element on the screen sized against nothing - so the size is now
  MEASURED from the font: `FARLANDS` is drawn at whatever size puts its right edge on the
  buttons' right edge (111 px at 1080p, 478 against 480; the 2 px is the font size being an
  integer, not slack). The list follows the rule down by the same 14 units, so a bigger title
  lengthens the block instead of landing on CONTINUE. The measurement reads the font off the
  LABEL rather than the house constant, which is the one line that makes a candidate face safe to
  try: measuring one face and drawing another fits the column to the wrong word.
  The shadow is gone after two attempts at one, and both attempts are worth knowing before the
  third. First: a `font_shadow_*` copy is feathered - `shadow_outline_size` defaults to one texel,
  so at 2-3 px of offset on an 11 px design pixel the copy came out soft while the letters were
  crisp, which read as soft-focus rather than raised. Second: one copy at a DIAGONAL offset is
  wrong for a pixel font however sharp it is, because a pixel letter is built out of steps and a
  diagonal copy leaves the corner of every step to the glyph's own antialiasing - a notch in the
  shadow wherever the letter turns - so it became two copies, one a design pixel straight down and
  one straight right, as real `Label`s the theme default cannot feather. That was correct and
  still removed: the word is the one element that is already a hard white on a dark plate, and a
  stepped shadow of it added mass the composition did not want. The title is now ONE face with no
  `font_shadow_color` of its own, and `probe_menu.gd` checks both halves of that - the resolved
  shadow colour is transparent, and nothing else on the screen holds the word.
- **The title's border is copies of the word, and the size that makes it is half of what the
  letters have to spare.** The obvious build - one black copy at a slightly larger font size,
  which is how it was asked for - is the one that cannot work, and the measurement says why: a
  bigger font grows the WORD's width about six times faster than its height (at +8 px on the
  fitted 110 px word, 15 px of black at the sides against 2.5 above and below) and leaves the word
  7.7% wider, i.e. past the right edge the white word is fitted to. The black version was also
  *not* a border at those sizes: it is the same word stretched, so the letters drift apart and the
  black smears off the right-hand end while the top of the word has none at all. Eight copies of
  the word at its own size, one per direction, offset by one border, give the same edge
  everywhere - and they are Labels, added BEFORE the white one so the tree order puts them behind
  it, which also means their alignment is Godot's own rather than a baseline the code computes.
  The thickness is the other measured number, and it is a budget rather than a taste: the letters
  keep ~10 px (5 units) of air between them, a border spends it from both sides, so anything over
  half the gap closes it. 3 units (6 px) fused the word into one black mass with a wedge in every
  gap - a screenshot of it is what prompted this - and 1.5 units leaves 2.5 of the 5 units of air
  open with every letter keeping its own edge. Diagonals are 1/sqrt(2) of the straight offsets so
  no corner is thicker than an edge, and every offset is rounded to a whole device pixel, because
  a border on a half pixel is a soft border. `probe_menu.gd` pins the geometry - eight directions,
  one border out, whole pixels, black, behind, the word's own size - and the budget.
- **The wordmark's rule is a piece of steel, and each part of that is a fix.** It was one flat
  accent-coloured bar under 42% of the word, which measured against nothing - the word's right
  edge is the buttons' right edge, and a stub under it left the title looking unfinished at the
  end the eye reads last. It is the column's full width now, four 1-unit bands (`#a6adb4` lit top,
  `#7b828a` face, `#575d64`, `#2b2f35` underside) with a 1-unit black rim (2 px at 1080p, the same
  texel the buttons and cards bevel with), and both ends taper to a point 8 units in: a beam that
  stops in a flat wall leaves two square corners on the one horizontal the eye follows across the
  screen. The tones are the LEFT COLUMN's family rather than a steel of their own: the buttons are
  neutral grey (`#6d6d6d` fill, `#9b9b9b` lit, `#424242` shaded) and the log's bevel is `#686e76`,
  so the rule carries the same near-neutral with 14 points of blue over red (the log's own bias) -
  the first version was a saturated steel 40 points blue, which read as a blue object parked beside
  grey ones. 8 units is not a taste number - at 3 the point is 37 degrees and what it showed was four
  coarse 2-px steps. Four things had to be right to draw it, and every one was a bug first. The
  beam is on the DEVICE grid (`roundf(_margin * s)`, `roundf(_mark_rule_y * s)`): at fractional
  coordinates the two diagonals rasterise differently, so the lower one covered a column the
  upper one missed and one end of the point read longer than the other - the shape was symmetric,
  the grid it landed on was not. The taper is one straight edge across all four bands, and its
  insets are deliberately NOT rounded per row: rounding them is a staircase, which is what the
  end looked like when the taper was drawn a row at a time. And the rim is the beam OFFSET
  perpendicular, one polygon - which is the only reason a rim this thin reads at all. Three
  earlier rims, and what each taught: `Geometry2D.offset_polygon` of the beam came out a
  five-pixel nose wider than the steel behind it ("the point is too thick"); a slanted cap per
  row was continuous only when the band was wide enough ACROSS the edge, so at 1 px it rasterised
  as a dotted line ("the outline is messed up on the point"); and a band drawn a pixel in from
  each row's edge is one dot per row for the same reason - the taper is 14 degrees, so a pixel of
  width ACROSS it is four or five pixels long in every row, and a pixel of inset is one. Once the
  rim is the offset of a STRAIGHT taper, its edge is parallel to the steel's and the black is the
  same width the whole way in, with the tip pulled out by exactly the rim's width.
  `probe_menu.gd` pins the two things that are easy to break later: the rule clears the first row
  (the gap check above it measures from the rule's TOP, so a thicker rule would hide inside that
  number) and its four tones still run light to dark, so it is a bevel and not a groove.
- **The column starts under the wordmark, and the gap is a bug once you can see it.** At a first
  row of 168 units the band between the wordmark's underline and CONTINUE was 62 units - wide
  enough to read as a missing row, which is what a screenshot showed it as. It is 22 units now
  (44 px at 1080p), so the underline works as the list's own rule and the wordmark and the five
  rows read as one block. `probe_menu.gd` bounds the gap rather than pinning the constant - by ONE
  ROW now, because that is the only thing that says where "wide enough to be a missing row" is.
- **The rule hangs 14 units under the word's BASELINE, which is why the two gaps are not equal.**
  It used to be a multiple of the font size (1.30), which is a number about the face rather than
  about the word: a menu question - should the rule be nearer the title than the buttons? - found
  the answer was yes, and the multiple could not express it. The rule is now 14 units under the
  baseline and the list 22 under the rule (28 px of air between the letters and the beam, 34 under
  the beam to CONTINUE at 1080p): the rule is part of the
  title, and the rows are the next thing on the screen. `WORDMARK_AIR` grew by the 8 units the rule
  rose, so the five rows did NOT move when the rule did - move the title's furniture, not the
  column. Two smaller gaps were tried first and both read wrong: 3 units (6 px) touching, the
  letters standing on the beam like a shelf, and 6 units still a shelf. The baseline is measured
  off the face the label draws with, like its width, so a candidate font gets its own rule line.
- **SINGLEPLAYER is a page, not a screen.** The world list swaps the column and the footer on the
  same `Control`: same scrim, same wind, same row factory, same focus machinery, one `_page`.
  A second scene would have to copy all of that, and the copy is what drifts out of step. The
  list itself is handed in by `menu_layer._worlds()`, which is the side that knows where a save
  lives and the only thing that has to change when the engine can hold more than one world.
  Two states are worth having in code: BACK rebuilds the title column and restores the launch's
  own footer, and Escape is the same gesture, handled by the screen because the list is the
  screen's own state and there is nothing else for Escape to mean while the player is frozen.
- **MULTIPLAYER says so instead of doing nothing.** There is no netcode, and a row that swallows
  a press reads as a bug. It puts `MULTIPLAYER IS NOT IN THIS BUILD YET` in the footer for three
  seconds - the footer is already this screen's status line - and clears itself on a timer, so
  the message cannot outlive the moment it answered.
- **The friends tabs are a segmented control, not three labels in the open.** The first version was
  three flat `Button`s sharing a row with an accent underline under the active one, and it read as
  loose text rather than as a control - the report was that they "look like they are out in the
  open". The strip now has one 1-texel box round the three segments (the same `#424242` the search
  field above uses, so the panel's two controls look like a family), a hairline between each pair
  of segments, and the accent along the bottom edge of the active one. Their labels are CENTRED,
  which is the other half of the fix: a left-aligned label inside an even third of a box reads as
  a paragraph that got cut up, and centring is what says "one of three". The probe pins the two
  properties that make it a strip rather than three buttons - every label centred, and each tab's
  right edge on the next one's left edge.
- **A row shows where you are with its text, not with a box.** The first version of the flat rows
  gave hover and focus a 5% white fill, which inside a dark panel draws a lighter rectangle around
  whatever the pointer is near - the panel painting a second panel. Rest is now the recessed grey,
  the current row is white with one 2-unit accent bar on its left edge, and pressed turns the label
  the accent colour for as long as the finger is down. Nothing changes shape on hover.
- **The profile card is artwork, drawn at the same scale as the rows' buttons.** The card used to
  be drawn: cell-noise fill, `button.png`'s bevel, a skin head, a crown, a dot and a chevron. It is
  now one 240 x 100 image (`assets/textures/gui/Playercard.png`) at **one art pixel per UI unit** - the
  scale the 200 x 40 row texture already gets - so at 1080p it is 480 x 200 px and its frame grows
  with the interface instead of being resampled. The art carries everything that cannot change:
  the frame, the rule, the green state dot and the three row icons. The screen draws only what art
  cannot know - the face in the image's 26 x 26 HEAD box, the name at x 44 / baseline 20, `Online`
  beside the dot, and the three flat row labels over the icons (the labels are the `Button`s' own
  text, so hover and focus still come from the engine). `assets/textures/gui/PlayerCardGuide.png` is the
  authoring copy - a red box on the head and a red bar on each label's left edge and cap band - and
  the constants in `src/godot_bindings/title_screen_internal.hpp` are those numbers, and the card
  is drawn from them.
- **The three cards are their artwork's size.** All three are right-aligned to the margin at
  their own 240-unit width, so they share both edges and the rail reads as one stack; none of
  them is snapped to the scrim's cells, because they are images rather than cell fills and
  rounding their edges would resample their 1-texel frames.
- **The friends card is the shell, and its list is empty because there are no friends.** The
  reference is a social panel with a live count, tabs, a search field and a friend per row; what
  this build can honestly have is the chrome - header, search, tabs, Add Friend - over an empty
  list that says `NO FRIENDS YET / MULTIPLAYER IS NOT IN THIS BUILD`. It is the supplied
  `assets/textures/gui/Friendscard.png` (240 x 180) at **one art pixel per UI unit**, the profile card's
  scale, so at 1080p it is 480 x 360 px: the art carries the frame, the people glyph, the search
  box with its magnifier, the three tab boxes, the Add Friend pill with its plus and the green
  state dot. The screen draws only the words - `FRIENDS` at x 28 / baseline 20, `Not connected`
  right-aligned on that same baseline and ending on the guide's x 219 (three units before the
  dot), the empty list centred in the art's list area - and places the real controls on the
  art's own boxes: the `LineEdit` in the search box (its text at x 24, the field's 14-unit
  inset after the box's x 10), the three tabs centred on their 72-unit segments, and `Add Friend`
  starting six units after the art's plus. The tabs, the field and the pill are the same flat
  controls as the profile rows; the field's focus accent is drawn on the art's 1-unit frame
  because the field's rect is one unit taller than that frame - the extra unit is what lands its
  baseline on y 36. `assets/textures/gui/Friendscardguide.png` is the authoring copy, its red bars
  marking the header label and the search text, and `friendscardconnectedtextfuide.png` marks
  the state text's right edge; the constants in `src/godot_bindings/title_screen.cpp` are those numbers. The state in
  the header is `Not connected` rather than a number, because there is no service to count. The
  tabs and the search field are wired rather than decorative: a tab is
  state on the card, and the field filters the list, so the empty state changes to "nothing
  matched" - the code is the same code a full list would use. What is deliberately NOT written is
  a friend-row renderer: rows arrive with multiplayer, and a renderer for data that cannot exist
  yet is a guess at what it will look like.
- **The profile card is a placeholder with nothing to lie about.** There is no account system and
  no network, so the name is a constant and the state says `Online` because that is what the
  reference has - the card is a piece of furniture for the layout, and the one thing it does
  honestly is draw the head from the player's own `assets/textures/skin.png` (the 8×8 front face at (8,
  8), nearest-filtered), so it cannot disagree with the body. Its three rows are real `Button`s
  with flat styleboxes rather than `button.png`, because a grey button inside a dark panel is a
  second, louder interface; they are deliberately NOT in `_buttons`, which is the action column
  and whose index positions the accent bar. Each row answers in the footer - the same channel
  Multiplayer uses - until there is something behind it.
- **The right-hand rail is a stack of three cards, and it does not fill the column.** The profile
  card sits on the wordmark's line, the friends card one cell under it, the patch card one cell
  under that; all three have a fixed height from their art (100, 180 and 100 units), so the rail
  ends where the patch card ends. The old friends panel stretched to make the log's bottom edge
  balance the profile card's top; with fixed artworks there is nothing to stretch, and a card
  with a hand's width of empty list under its last line is worse than a column that stops early.
  On a window too short to fit the patch card under the friends card it is dropped rather than
  clipped.
- **The patch card is the third piece of artwork, and its words sit on the guide's marks.** The
  supplied `assets/textures/gui/Patchcard.png` (240 x 100) at **one art pixel per UI unit**, right-aligned
  to the margin like the two above it: the art carries the frame, the megaphone glyph and the rule
  under the header. `WHAT'S NEW` starts on x 28 / baseline 18, the version ends on x 227 on the
  same baseline, and the changelog's entries are drawn in the body under the rule - a 2-unit
  square bullet at x 12 and its text at x 18, the first baseline at 30 and 9 units per line. The
  card is a fixed height, so the last entry that would run into its frame stops. Its bottom
  bound is the window's own margin rather than the footer's line - the footer sits at the far
  left, not under the rail - so a window where the old bound dropped it keeps the card, with the
  same one-cell spacing under the friends card that the friends card has under the profile.
- **The patch card is opaque, because the sky is the brightest thing here.** The right-hand
  emptiness was the composition's dead space until something went in it, and plain text cannot go
  there: grey labels on that sky measure about 1.1:1. The art's fill is opaque, so the near-white
  entries keep their contrast wherever the card sits. The entries live in `data/changelog.json`,
  and the probe also checks that the file's `version` matches `application/config/version`, so a
  build cannot advertise another one's changelog.
- **The freeze reuses `set_settings_open`.** That flag is already the gate every system respects
  (movement, look, mouse capture, the block outline, the crosshair, the compass, the interaction
  door), so the title cannot be the one overlay a later system forgets. The cost is a semantic
  one: `is_settings_open()` is true while the title is up, so a reader of either side should know
  that. The alternative — a second flag — buys a cleaner name and a new way to fail.
- **`world.meta` always exists by the time the title is up.** The world behind the menu is
  already running and writes the file on boot, so asking the filesystem then reports CONTINUE on
  a first run. The menu layer reads the file's existence in `_ready`, which is the moment before
  the scene is instantiated; `PLAY` comes from that value, not from a later check.
- **A Control under a `CanvasLayer` has no parent rect.** The full-rect anchor preset leaves its
  size at zero (measured: 64×64, the headless viewport's default), so both the title and the
  curtain take their size from `get_viewport().get_visible_rect()`, follow `size_changed`, and
  re-fit on every open — a window resized while the title was hidden fires that signal at a
  Control nobody is listening to.
- **`preload` compiles before the autoloads exist.** A script that names the `UIScale` singleton
  cannot be preloaded by a `--script` probe: the compile fails, the const becomes null, and the
  cached failure then poisons the autoload's own copy of the same class. `probes/probe_menu.gd`
  loads the curtain at run time for that reason, and the failure looked like two unrelated bugs
  until the two were connected.
- **A pile of driven squares shivers until the solver can see it land.** The curtain is real
  physics, so its failure modes are physics failures. Three of them looked like the same bug and
  were not. A thin floor at 60 Hz was stepped through (a block arriving at 3,100 px/s travels 52
  px between contact checks); a box exactly the screen's width put the pile under compression,
  and a compressed pile reports a few hundred px/s downward while its position does not change;
  and `RigidBody2D`'s own sleep is island-wide, so one block still grinding keeps every block it
  touches awake. The three fixes are one shape: a 300 Hz rate and CCD so the landing is seen, the
  collider at 0.86 of the drawn square so the packing has room, and a per-block landing rule that
  freezes a block into the pile once it has stopped drifting — frozen is static, so the next
  landing lands on a wall rather than on a negotiating crowd. Deepest collider overlap went from
  63 px to 5–7 px of a 138 px block, and the pile holds with a worst-case motion of 0.00 px.
- **Weight is the absence of help.** The first version looked light for a reason that had nothing
  to do with mass: the blocks were released with an initial downward speed, the linear damping
  braked them on the way down, and they spun at up to 4.5 rad/s. Fast rotation is the strongest
  cue for "small", and air drag is a feather's property. They are now let go at rest, damping is
  nearly gone (0.08 linear) so the whole of the acceleration is gravity, the tumble is 0.3–1.4
  rad/s, and friction is 0.98, so a block stops where it lands instead of sliding. The landing
  speed is unchanged in feel because it comes from gravity alone.
- **A square scrim is solid because it is one fill, not because its neighbours are far away.**
  The title's backdrop was horizontal bands plus a dozen tall plate rectangles, and the one-pixel
  overlap each band had to stop seams showed as a lattice of rectangles. Two follow-up mistakes
  are worth keeping: drawing a darker square under each cell to make the grid visible put a
  one-pixel line around every square, which read as a grid drawn on the screen rather than as
  tiles; and quantising the tone into a handful of steps made the grid obvious at the cost of the
  gradient itself - the darkening became five uneven terraces. What it is now: one cell size
  for both axes, one flat fill per cell sampled at its centre, no second layer and no rounding.
  The scrim itself is a single plate: 0.58 at the left edge, easing to nothing just past the
  buttons, and no darkening anywhere else on the screen. Holding it flat to the column's edge
  and dropping it over a short tail was the last version and it read as a blob of four colours -
  one tone across 90% of the plate and two or three cells of tail - so the ramp across the
  plate's own width is what gives it the 23 tones the probe counts at 1080p. `probe_menu.gd`
  asks the tone function for those numbers directly rather than re-deriving the arithmetic,
  which is the only way "does it end where it should" can be a test instead of an opinion.
  On top of that ramp the plate carries NOISE, and the noise is per square: each cell gets its
  own offset of ±0.06 alpha, keyed on (col, row) so it survives a resize, and scaled by how much
  plate is at that point so the lit end of the falloff is not noisy and the dark end is not
  patchy. That is the difference between texture and a field: a screen of flat squares reads as
  squares, so what varies the plate has to vary per square - a smooth value-noise wash laid under
  the grid (two octaves, drifting upward, tried first) looked like a printed gradient with a
  hidden second grid in it, and was replaced. `probe_menu.gd` asks for a 6 x 6 block of the
  plate's own tones: a ramp has six (one per column), noise has thirty-three.
  The animation is the plate coming apart: every 0.09 s one square is picked at random from the
  plate, leaves its hole behind and is carried to the right at 7 cells/s with a little vertical
  drift, fading out over the last 45% of its 1.1 s life. The hole fades back in over half a
  second, so the plate is a surface with wind on it rather than one being eaten away, and a square
  in the air stays a square - same size, same flat tone, just moved. Picks are spread over the
  whole plate rather than along its right edge, so the wind arrives from everywhere; a square
  already in the air, or still healing, is skipped, so the plate never tears open. The still-plate
  form stops the wind and keeps the noise - the plate becomes a still texture - and the probe
  checks both halves: squares in the air, a lifted square moving right, holes healing behind
  them, and nothing lifting at all with that form on. The Reduce Motion setting that used to
  select it is gone, so the probe drives the flag itself.
  The scrim was drawn as one baked texture for a while, so that the whole plate was a single
  draw call. That path is gone, and the reason is worth keeping: **a tiled texture draw does
  not stretch a texture, it repeats it at its native size**, so a 72 x 40 texel tile across
  1920 px became fifty 72 px bands of the plate - vertical stripes with the world showing
  between them. A moving, per-square effect wants per-square drawing anyway; the grid is a few
  thousand `draw_rect` calls, which is what this screen did before the bake.
  Three darkenings were tried and removed along the way, and each looked reasonable on paper:
  a vertical gradient (it darkened the world at the top for nothing), a frame vignette on all
  four edges (with only one plate, the edges it darkened were the ones with no interface on
  them), and a soft oval behind the rows to lift them off the plate's falloff (once the plate
  is full strength to the column's right edge, there is nothing left for the oval to do). One
  darkening where the interface is beats three overlapping ones.
- **A pile does not tile, so the wall stops being a pile.** Rotated squares leave hairline cracks
  at their seams, and no amount of settling closes the last of them. Each square therefore swells
  where it landed until the wall is covered, and then the pile is swapped for a lattice that tiles
  the screen by construction. Both halves are invisible under pure black, and the size is measured
  rather than assumed because the pile is different every run (it has needed 1.6 to 1.9 of a cell
  to close).
- **A sampled coverage grid is a check that passes a hole.** The swell used to stop when a stamp grid
  reported every cell covered, and a cell is twelve pixels wide: a crack narrower than that could
  run between two sample points and survive to the swap, where it closed in one frame - a line of
  world flickering shut. The answer is the question the eye asks, per horizontal line across the
  screen: the union of the x-intervals the squares cover, against the width. Each square's
  intersection with a scanline is one interval (both of its local-axis constraints are linear in x),
  so it is two native sorts and a merge per line, which runs in a few milliseconds at 1080p. The
  measure is a count of uncovered *lines*, not a ratio, because a ratio of 0.9999 is still a crack.
  Its one trap: the merged length is what IS covered, so the gap is `width - reach` - the first
  version accumulated `width - reach` as the covered total and reported 0.0 coverage on a wall with
  no gaps at all, which the probe caught immediately because it printed the number.
- **A transition that can stall will stall on the one player who is not clicking.** Reported as
  "if the only click was Continue, the growing part never happens and the blocks only drop when I
  click": the curtain was sitting in its cover phase, so the swell (which lives in the hold) never
  ran, and a press was the only thing that could move it on. The cause is environmental - a first
  entry has the world streaming in, so frames are long, and at the transition's 300 Hz the default
  eight physics steps per frame turn the fall into slow motion, during which the pile never reports
  itself settled. Three changes, in order of importance: the cover and the hold are driven by
  **physics ticks** rather than the render loop, so neither can be starved by a frame; each phase
  has a **wall-clock fuse** (4 s to settle, 2 s to close) that moves it forward regardless; and the
  engine's `max_physics_steps_per_frame` is raised with the rate, so slow frames no longer slow the
  fall down. `probes/probe_menu.gd` sabotages a wall that cannot close and asserts it still covers
  with no input.
- **The skip throws the wall; it does not cut to black.** The early exit is a click's own position
  becoming a blast: the lattice goes up first (invisible, same pure black) and every cell gets an
  impulse away from the press, with its own spin and drag. The lattice is what is thrown rather than
  the pile, because a skip can land while the sheet is still in the air above the screen - throwing
  those would be a blast of off-screen blocks and an instant, invisible end. The first version did
  exactly that and the probe measured 0 of 96 blocks moving, all of them already outside the
  viewport.
- **The drop has to be per cell, or it is a rectangle.** A lattice of black squares that leaves as
  one sheet has nothing in it for the eye to read as cubes — it is a sliding black bar. Each cell
  departs on its own beat instead, bottom rows first, with a little drift and spin, so the wall is
  eaten away from underneath and the world shows through the gaps. The same reason applies to the
  fall: a tidy grid released at once falls as one object, exactly, so the sheet is spaced wider
  than a block, bonded half a row, and jittered per column before it reads as blocks at all.
- **"Settled" has to be measured where the eye measures it.** The internal pile keeps squashing
  for a while after it looks landed, and a velocity test calls that "still moving" forever. What
  is visible is the top edge, so that is the criterion: the edge stops climbing for 0.3 s while
  90% of the sheet is on screen. Below the surface, black on black, nothing can be seen to move.
- **A probe can measure a dead harness.** `_ready` runs on the first idle frame, so a probe that
  adds the curtain, sizes it and starts it in the same frame gets a node whose own `_ready` then
  calls `set_process(false)` — the bodies still fall under physics, so it looks alive while the
  phase machine never advances. One `await process_frame` before sizing is the fix, and the
  give-away was a settle that never happened with every body at exactly zero velocity.
- **Reduce Motion looked dead because it was read once, at the wrong time.** `src/godot_bindings/settings_menu.cpp`
  owned the switch and wrote it to `settings.cfg`; `src/godot_bindings/menu_layer.cpp` read that file when the title
  opened or the transition started, so a press in the open menu could not change either - the row
  was honest only after a relaunch. Removing the switch was the answer rather than making it live,
  which takes the still-plate paths in `src/godot_bindings/title_screen.cpp` and `ui_block_curtain.cpp` out of reach;
  they remain each module's own API and the probe drives them directly.
