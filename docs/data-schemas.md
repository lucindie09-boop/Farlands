# Data file schemas

Everything tunable in Farlands lives in `data/*.json`, and each file has exactly
one reader. This page is the field reference: what each key means and which
translation unit reads it. Where a key's exact type matters, the reader is the
authority and is named in each section.

Two rules apply to all of them:

- **A file says what, a system page says why.** A block or shape that exists for a reason has it
  in [shapes.md](shapes.md) / [shapes-notes.md](shapes-notes.md), a fluid state in
  [fluids-notes.md](fluids-notes.md) — so nothing below is written twice, and what a reader opens to change
  a number is only the numbers. Two files still carry a `_comment` key (`recipes.json`,
  `minecraft_blocks.json`), because there the note is one line about one entry of a long table;
  every reader ignores the key wherever it appears, as a string or a list of strings.
- **Names are the interface.** Entries refer to each other by name — a block's
  `shape` is a key in `block_shapes.json`, an item's `place.block` is a block
  name — and the loaders resolve them after all files are in. A name that does not
  resolve is logged, and the usual failure is silent-looking: an unresolved
  `shape` leaves the block a full cube.

## data/block_definitions.json

**A JSON array, not an object.** The block id is the entry's *position*. Saves
written by the current build carry a name→id dictionary (`src/core/save_names.hpp`),
so they survive entries being reordered; saves in the older positional layouts
still decode by position, so **append new blocks, never insert one** — an insert
shifts every later id and corrupts those. 185 entries today, against
`MAX_BLOCK_TYPES` = 256 (`src/core/block_types.hpp`). Read by
`src/core/block_types_load.cpp` (`parse_block_entry` and its per-group helpers),
with the cross-block references resolved in `src/core/block_types_families.cpp`.

| Key | Type | Meaning |
|---|---|---|
| `name` | string | The block's name, and the id every other file uses to refer to it |
| `aliases` | list of strings | Other names that resolve to this block — in saves' dictionaries and anywhere a name is looked up. Applied after every entry registers, so an alias can never shadow a canonical name |
| `properties` | list of strings | Capability flags: `Solid`, `Transparent`, `Opaque`, `Liquid`, `RenderAllFaces`, `NoOcclusion`, `Emissive` (`src/core/block_properties.hpp`). `Liquid` is what makes `stops_bodies()` false, i.e. a body walks through it |
| `visible_faces` | 6 booleans | Per face, whether it is drawn. Face order is the mesh's own (`+x, -x, +y, -y, +z, -z`) |
| `textures` | 6 strings | Per face, a bare texture name resolved to `res://assets/textures/blocks/<name>.png`. Empty means that face draws nothing |
| `emissive_textures` | 6 strings | Per face, the glow map, same resolution |
| `light` | 3 numbers | The colour this block emits. All zero means it emits nothing |
| `light_opacity` | number | How much light the block swallows as light passes through it |
| `hardness` | number | Break time divisor; `0` (or absent) is instant |
| `contact_damage` | number | Half-hearts a body overlapping this block takes per tick it stays inside it (cactus). `0` (or absent) is harmless |
| `preferred_tool` | string | The tool class that mines this block quickly |
| `min_tier` | number | The tool tier below which mining is not rewarded (it never *blocks* the break) |
| `top_face_offset` | number | Lowering of the drawn top face, for a block whose surface sits below the cell top |
| `slipperiness` | number | Ice-like friction; 0.6 is the default |
| `shape` | string | A key in `block_shapes.json`. A name that does not resolve leaves the block a full cube and only logs |
| `model` | string | A key in `block_models.json`: baked geometry (textured boxes with per-face UVs, plus free quads) the mesher draws instead of the shape's boxes. The model's boxes still become the selection/collision set, so raycast and outline work unchanged. A name that does not resolve only logs |
| `toggle_block` | string | A block name a right-click on this one swaps it for (`BlockEditor::place_block` with `replace_occupied`). No shipped block uses it today — the campfire's lit state moved to its cook sim, which writes the swap itself. `0`/absent is none |
| `hidden` | bool | Not offered by `/give` or its autocomplete |
| `drops` | string | What mining yields — a block name, or an **item** name. A crush wins over it |
| `crush_result` | string | A hammer yields this block instead of the block itself (cobblestone → gravel) |
| `fluid` | string | This block *is* a fluid state (`water`, `water_runoff_3`, `lava_fallen`, ...). The rules in `src/fluids/` resolve these by name, never by id |
| `slab_family` / `stair_family` / `wall_family` | string | The material's shape family. Members are the ids a merge or a paste may produce; the base member is what a player holds |

The entries are what they are for reasons this page does not repeat: a block that exists for a
shape is in [shapes.md](shapes.md) / [shapes-notes.md](shapes-notes.md), a fluid state in
[fluids-notes.md](fluids-notes.md), and the still form a paste writes in
[schematic-notes.md](schematic-notes.md). What is left here is the array itself — the table
above and the two ordering rules at the top of this page.

## data/block_shapes.json

An object keyed by **shape key**, which is `<shape>` for a shape with no
variants and `<shape>/<variant>` for one with (`slab/bottom`, `stair/n`,
`fence/all`, `crucible`). Read by `src/core/block_types_shapes.cpp`
(`parse_shape_dict`, `parse_parts_array`).

| Key | Type | Meaning |
|---|---|---|
| `selection_boxes` | list of boxes | Raycast target and, unless `collision_boxes` is given, the collision too |
| `collision_boxes` | list of boxes | Present only when the visible model is *not* what should stop a body (the `pole`, which is 1.5 high while it looks 1 high) |
| `parts` | list of part objects | The neighbour-aware half: each part contributes its boxes to the static lists only while its rule holds |
| `cross_height` | number | Draw the shape as two crossed planes this tall (0..1) instead of as its boxes, which stay the raycast/outline/collision target: the plant form. `short_grass` is `0.625`, and `parts` is unused with it |

A box is `[min_x, min_y, min_z, max_x, max_y, max_z]` in cell units (0..1, so
`0.0625` is one texel of sixteen). A part object:

| Key | Type | Meaning |
|---|---|---|
| `boxes` | list of boxes | The geometry this part draws |
| `collision_boxes` | list of boxes | Optional separate collision for this part |
| `rule` | string | When the part is present, from `shape_rule_from_name` (`src/core/shape_resolver.cpp`): `fence`, `pane`, `wall_arm`, `wall_bearing`, `wall_post`, `stair_step`, `stair_cut_left`, `stair_cut_right`, `stair_corner_left`, `stair_corner_right`, and `null`/absent for unconditional |
| `faces` | list of strings | Which neighbour cells the rule asks about: `n`, `s`, `e`, `w`, `up`, `down`. Optional — by default the claim is **derived from the boxes**, so a rule cannot be written against a face its boxes do not reach. Only the stair rules must declare it, because what they ask about is not where their boxes are |

An unknown `rule` name is logged and the part stays unconditional, which draws
too much rather than too little. A declared `faces` list that disagrees with the
boxes is overruled and warned about at load.

Two readings belong on this page, because they are about the file and nowhere else. A stair rule
names a side from the point of view of standing on the stair facing the way its step points, so
`stair/n`'s left is -X. And a box is axis-aligned: the wall torch is not leaned 22.5 degrees like
the reference's because that would need a `rotate` field the schema does not have.

The declared lists of the four entries whose parts resolve to a flat model ARE that model —
`stair/{n,s,e,w}` the slab plus the whole step, `wall/all` the post plus two short reaches along X,
`pane/all` the post plus two arms along X — which is what the icon and the hand model draw; every
other entry's declared list is its parts' own union, and the loader warns if the two drift. What
each shape IS — the rules, the geometry and the traps — is
[shapes.md](shapes.md) and [shapes-notes.md](shapes-notes.md), where every entry here already has
its home.

## data/block_models.json

An object keyed by **model name**, for blocks whose geometry the shape
vocabulary cannot spell — the campfire is the first. Written by
`tools/bake_block_model.py` from Wavefront OBJs; read by
`src/core/block_models.cpp` (`BlockRegistry::load_models_from_json`, called
from `src/core/block_table.cpp` between the shapes and the definitions, so a
block's `model` key resolves the way `shape` does).

| Key | Type | Meaning |
|---|---|---|
| `texture` | string | Bare name resolved to `assets/models/<name>.png` — the model's own 64 px atlas, kept out of the 16 px block array |
| `boxes[]` | list | `{min, max, uv}`: an AABB in cell units plus `uv[6][4][2]` — the four corner texcoords of each of the six faces, in `FaceDirection` order and `compute_aabb_face_corners` corner order, so a face a sibling box splits keeps interpolated UVs rather than a re-scaled AABB mapping |
| `quads[]` | list | `{v, uv}`: a free four-corner quad (`v[4][3]` cell-local positions, `uv[4][2]`) for what is not a box — the lit campfire's flames. Emitted on both windings, since the terrain material culls back faces |

A model block's vertices carry `Vertex::normal_pad`, which the stream packer
turns into the material byte's high bit: the fragment shader then samples the
model texture array (binding 2) instead of the block one. At LOD stride the
model is not drawn — the block falls back to the full-cube path like every
other non-full shape.

## data/items.json

`{"items": [...]}`, 38 entries. Read by `src/core/item_registry.cpp`; the
`texture` name resolves under `res://assets/textures/items/`, because an item is not
part of the block texture array.

| Key | Type | Meaning |
|---|---|---|
| `name` | string | The item's name. Entry order is the item id; current-format saves name it, so reordering is survivable there and appending is still the rule for older ones |
| `aliases` | list of strings | Other names that resolve to this item, applied after every entry registers like the block aliases |
| `texture` | string | Bare name under `assets/textures/items/` |
| `display` | string | What a player reads instead of the entry's `name` — for an item whose STATE is a second id (the rods' thrown version), so both states read as one item. Read by `src/godot_bindings/item_names.cpp`, not the registry |
| `attack_damage` | number | What a swing with the item lands, in the same half-heart units mobs.json `damage` is written in (2 is one half-heart). Vanilla quotes the sum of the player's base and the item's own modifier as one number and so does this file, which is why a bare hand's 1 is the floor rather than an addend (`src/godot_bindings/goblin.cpp::PUNCH_DAMAGE`, `player_controller_internal.hpp::kBareHandDamage`). Voluntary: 0, a missing entry and a negative all read as "states none", so a stick claims no damage and a healing item cannot be written by accident. Read by `BlockTextures.get_item_stats` for the inventory's tooltip, and landed on the body a swing hits by `PlayerController::try_punch_dummy` -- so the number the tooltip states is the number a hit costs |
| `tool` | object | `class`, `tier`, `speed` — what the item is as a tool, and the tooltip's other half: `tier` and `speed` are what it states above hand speed. A class of its own (`sword`, `torch`) matches no block's `preferred_tool` and defaults to tier 0 at hand speed, so such an item mines exactly like a bare hand and the only question it answers yes to is "is this a tool" — the goblin's keep/drop rule (`src/godot_bindings/goblin.cpp`) |
| `pose` | string | A resting pose id the viewmodel knows (`item1`, `item2`, ...). Read by the native `ItemPoses`, the one reader the native `Viewmodel` (resting position) and the native `PlayerModel` (the third-person hand's turns and the `item2` seat) share; not by the registry |
| `light` | object | `level` and `color` ([r,g,b]). While the item is selected it *owns* the player's dynamic light |
| `use` | object | `kind` plus its argument: `pour` writes `block` into the aimed cell, `fill` empties the fluid source aimed at and swaps the item for that fluid's bucket, `dummy` puts a combat dummy on the aimed block (`dummy_egg`), `goblin` puts a goblin there instead (`goblin_egg`), `swap` replaces the held item with `item` keeping the count (the rods' cast/retract pair) |
| `place` | object | The one bridge from item space into block space: `block`, plus `wall` → `{n, s, e, w}` for the states that hug a face. Without it an item is never placeable |
| `sheet` | object | The texture PNG is a grid of square cells and the item draws one: `columns` × `rows` cells of `cell` texels each, `frame` the row-major cell index (default 0). Every reader that turns the item into pixels — the atlas layer, the viewmodel mesh, the dropped-item mesh — crops to that cell, so a spritesheet never shows its neighbours |

The three newest entries are `pebble`, `silver_coin` and `goblin_ear`: a name, a
`texture`, the `pose` their art needs and nothing else. They exist to be **dropped**
(`data/loot_tables.json`) rather than used, held for a reason or placed, which is why none of
them carries a `use`, a `tool` or a `place` — an ear in the inventory is just a thing in
the inventory.

## data/loot_tables.json

`{"tables": {...}}`, keyed by **table name**: a body names the table it drops, and that name is
its own `mob_type` (`data/mobs.json`'s key — `src/godot_bindings/goblin_body.cpp::drop_loot` asks
for it), so the zombie's table is the key `zombie` and nothing in the body names either. Parsed and rolled by
`src/core/loot_table.cpp`, which has no Godot in it so the test binary can pin the dice;
the file read and the name → id resolution are the `LootTables` binding (`load` once at
startup, `roll` per body). Every `item` is a name in `data/items.json`; a name that is not
an item is warned about and that drop skipped, rather than silently leaving nothing.

| Key | Type | Meaning |
|---|---|---|
| `tables.<name>.pools` | list | The table. Each pool is rolled on its own, so two independent drops are two pools |
| `pools[].rolls` | number or `[min, max]` | How many times this pool is rolled; absent means once |
| `pools[].entries` | list | What a roll may pick. One entry is picked per roll |
| `entries[].item` | string | The item to drop, by `items.json` name |
| `entries[].weight` | number | This entry's share of its own pool's picks, default 1. It is a share and not a percentage: one entry in a pool makes it irrelevant |
| `entries[].chance` | number, 0 to 1 | Rolled AFTER the pick, so the entry drops only this often (default 1) |
| `entries[].count` | number or `[min, max]` | How many, default 1. `[0, n]` is a real outcome — the pick happens and gives nothing |

The three steps are separate because they answer three questions — which item
(`weight`), whether at all (`chance`), how many (`count`) — and one percentage cannot say
all three. The pools are separate because `weight` is a share of a pool: weighing a coin
against a pebble would make one of them crowd out the other instead of both dropping.

There are two tables. `goblin`: `silver_coin` `[0, 2]`, `pebble` `[1, 4]`, and `goblin_ear`
count 1 at `chance` 0.33. `zombie`: `stick` `[1, 2]`, `pebble` `[0, 2]`, and `silver_coin`
count 1 at `chance` 0.5 — its own entries, so a stick is never a goblin's and an ear never a
zombie's. Pinned by `tests/test_loot_table.cpp`, which parses the shipped file and holds every
name in both tables against `data/items.json`.

## data/mobs.json

`{"mobs": {...}}`, keyed by **mob name**: a body names its own entry, and that is the one name
it reads everything by — the body's `mob_type` property (a goblin unless the spawner sets it)
is asked for the entry, for its `behavior` profile and for its loot table. Each entry names the behaviour
profile the body runs (`behavior`, resolved against `data/behaviors.json`) beside the numbers it
runs with, so a mob is one entry in one file; the pair is loaded as a transaction by
`MobBehaviors::load`. The attributes are parsed by `src/core/mob_attributes.cpp`, which has no
Godot in it so the test binary reads an entry out of a string, and that reader refuses a key that
is neither an attribute nor `behavior` — a misspelt `behavior` is an error, not a body that
silently runs the built-in profile. `behavior` itself is parsed by
`src/core/mob_behavior_bindings.cpp` and resolved against `data/behaviors.json`. Startup reads the
whole pair through `MobBehaviors::load`; `Mobs` is the attributes-only door, kept for
`probe_mob_attributes.gd`, which loads one file on its own to test the parse and the fallbacks
(`load` for a file, `attributes` per body). The native `Goblin::apply_attributes` fills the
body's own fields from it at spawn, and the body's constants of the same names are the
fallback — a body whose entry is missing keeps the goblin's numbers rather than none. `goblin`
and `zombie` are the two entries the game ships; the second is a full entry (ten hearts, 2
blocks tall, a slower walk) with its own `behavior` and table, and no body code of its own —
its model is the small split-and-skin subclass `src/godot_bindings/zombie_model.cpp`.

| Key | Type | Unit | Meaning |
|---|---|---|---|
| `behavior` | string or object | — | The profile this body runs, from `data/behaviors.json`: a name, or `{"profile": name, <dotted overrides>}` for this mob's own changes to it. A mob without one runs the profile named after it (so `{"deer": {...}}` beside a `deer` profile needs no key at all), then the built-in goblin — and a body the pair gives no profile at all is warned about by name at load, since a silent fallback is exactly what this field is for |
| `health` | number | half-hearts | 12 is six hearts; must be above zero |
| `damage` | number | half-hearts | what one of its blows costs |
| `speed` | number | Minecraft's movement value | per-tick acceleration; `× 9.52` is blocks/s, so 0.30 is 2.86 |
| `follow_range` | number | blocks | past this a chase forgets its target |
| `alert_box` | number | blocks, on every axis | how far the shout that wakes a pack carries |
| `height` | number | blocks | the body's own collision box, feet to the top of its head; 1.8 is a player's, and a goblin's 1.4375 is exactly its model's own height (23 pixels of a 16-pixel block), so the F3+H wireframe stands on the art. The footprint stays 0.6 and the eye keeps its place below the top of the head |
| `anger_window` | `[min, max]` | ticks (20 a second) | how long the anger lasts |
| `step_height` | number | blocks | the ledge it walks up without jumping; 0.6 is a slab, 1.0 a full block |
| `safe_fall_distance` | number | blocks | how far it may drop before a landing hurts |
| `fall_damage_multiplier` | number | a share of one half-heart per block | scales what a landing past that distance costs |
| `armor` | number | defense points, as a chestplate's | the armor stage of the receiving chain, applied to every source; the chain's own 20-point cap applies |
| `knockback_resistance` | number, 0 to 1 | a share | how much of a hit's HORIZONTAL push it shrugs off (1.0 is none of it); the vertical hop is never reduced |
| `offhand_item` | string | an item name from `data/items.json` | the item the body may spawn holding; absent or empty is empty-handed |
| `offhand_chance` | number, 0 to 1 | a share | the chance of that roll; refused without an `offhand_item` to roll for |
| `kicks` | boolean | true or false | whether a landed blow can land as a kick: half the hits jump the body toward its target and extend a leg instead of playing the arm stroke |

Every field is optional (the struct's default applies), and a file that cannot be a body is
refused with the field named: no health, a negative blow, a zero speed, an `anger_window` that
runs backwards, a negative step height, fall distance, fall multiplier or armor, a
`knockback_resistance` outside 0 to 1, a `height` of zero (a body with no box), or an
`offhand_chance` with no item to roll for. Three entries ship: `goblin` — 12, 2, 1.4375, 0.30,
35, 32, `[400, 799]`, 0.6, 3.0, 1.0, 0, 0, a quarter-chance torch and kicks — `zombie` —
20, 3, 2.0, 0.23, 35, 35, the same window, 0.6, 3.0, 1.0, 0, 0 and nothing in hand — and
`skeleton` — 20, 2, 1.90625, 0.23, 35, 35, the same window and step, nothing in hand and no
kicks. All three are pinned by
`tests/test_mob_attributes.cpp`, and `probes/probe_mob_attributes.gd` shows a body spawned in
the world running with those numbers, and with a reloaded file's.

The numbers are the reference mobs' own, which is what `src/godot_bindings/goblin.cpp` carried as
constants: a spider's hunting pace, a zombie's 35-block follow range, a pigman's 32-block
shout on every axis, and twenty to forty seconds of anger.

Where each of the last five lands is why they are worth knowing separately. Step height, both
fall numbers and knockback resistance are the movement sim's own knobs (`PlayerSim`), so
`apply_attributes` (through `apply_body_numbers`) hands them to the `MobBody` it was made with
and the number exists once for
the player and the mob alike; their defaults in `MobAttributes` are the reference's numbers for
a plain mob, so an entry that states none of them behaves exactly as it did before they
existed. `armor` is not a sim number: it is a stage of the receiving chain (`apply_armor` in
`src/engine/player_damage.hpp`), run by `MobBody::mitigate`, and `_take_hurt` in the script is
the single door every source of half-hearts goes through — a punch, a landing, a drowned breath,
a cactus — so one armor rule covers all of them rather than the punch having its own.

Two names differ from the reference's attribute list on purpose: its `max_health` and
`movement_speed` are this file's `health` and `speed` (the script's constants and the HUD's
half-hearts were named first), and the rest keep the reference's own names so a reader comparing
the two finds `step_height` where they expect it.

## data/biomes.json

Read by `src/worldgen/biome_config.cpp`.

| Key | Type | Meaning |
|---|---|---|
| `underwater_surface` | string | The block used for a surface that ended up under water |
| `climate.temp_cold_max` / `temp_hot_min` / `hum_dry_max` / `hum_humid_min` | number | Thresholds of the legacy 3×3 temperature×humidity grid, kept for the debug biome lookup — generation selects land biomes from hilliness instead |
| `biomes.<name>` | object | One entry per biome; `<name>` is the enum's name (`plains`, `hills`, `mountains`, `desert`, `snowy_plains`, `taiga`, `arid_peaks`, `snowy_peaks`, `ocean`) |

Each biome object:

| Key | Type | Meaning |
|---|---|---|
| `surface` / `subsurface` | string | The blocks laid on the top two layers |
| `near_water_surface` / `near_water_subsurface` | string | Swapped in where the surface is close to water level |
| `weirdness_size_amplification` | number | Scales the whole 3D-shape envelope — strength *and* surface band, and so `density_margin()` |
| `preferred_continentalness` / `preferred_temperature` / `preferred_humidity` | number | Reference data for profile-based biome selection. Sampled and carried today, not yet consulted by selection |
| `tree_density` | number | How likely a qualifying column gets vegetation |
| `tree_variants` | object | Variant name → weight (`{"oak": 1.0, "spruce": 0.0}`) |

Terrain height relief and the 3D-shaping weirdness mask are both driven by
the land shape's own fields: the mountain-region mask picks Mountains first,
the hot-and-dry climate mask picks Desert above 0.5, then hilliness picks
Hills above 0.5 and Plains below, so the
old `height_amplification` / `weirdness_amplification` /
`min_weirdness_amplification` keys no longer exist. Inside the desert mask
the terrain calms: the mid/small relief lattices drop to a third, the
dry-valley dip fades out, and the 3D shape envelope's strength drops to a
tenth (`kDesertReliefCalm` / `kDesertShapeCalm` in
`chunk_generator_sampling.hpp`). `weirdness_size` is
blended across biome borders over `climate_blend_radius_nodes` (see
`terrain_config.json`); radius 0 makes every column use its own biome's
value exactly.

## data/vegetation.json

Read by `src/worldgen/vegetation_config.cpp`.

| Key | Type | Meaning |
|---|---|---|
| `tree_trunk_height` | number | Trunk length in blocks |
| `hills.chunk_chance_pct` | number | Percent of qualifying chunks that get a tree at all |
| `hills.spacing_radius` | number | Minimum spacing between trees, in chunks |

## data/terrain_config.json

A **flat object of 28 numbers** — no nesting. Read by
`src/core/terrain_params.cpp` into `TerrainParams`. The layer names and what the
stack does with them are diagrammed in
[ARCHITECTURE.md](../ARCHITECTURE.md#terrain-generation); the values are at the
top of the file and every one of them is a dial for the macro surface.

| Group | Keys |
|---|---|
| Base height | `height_base_y` |
| Macro domain warp | `macro_warp_amp_x1`, `macro_warp_amp_z1`, `macro_warp_amp_x2`, `macro_warp_amp_z2` |
| Shape (3D) domain warp | `shape_warp_amp_x`, `shape_warp_amp_z` |
| Mid relief field | `mid_lattice_spacing`, `mid_frequency`, `mid_amplitude` |
| Small relief field | `small_lattice_spacing`, `small_frequency`, `small_amplitude` |
| Shape strength | `shape_strength_min`, `shape_strength_max` |
| Weirdness mask | `weirdness_scale`, `weirdness_low`, `weirdness_high` |
| Climate fields | `climate_temp_base_scale`, `climate_humidity_base_scale` |
| Climate domain warp | `climate_warp_amp_x1`, `climate_warp_amp_z1`, `climate_warp_amp_x2`, `climate_warp_amp_z2` |
| Biome blending | `climate_blend_radius_nodes` |
| Surface materials | `snow_line_above_sea`, `snow_line_var`, `beach_top_max` |

## data/recipes.json

Read by `src/core/crafting.cpp` into `RecipeBook`. `grid_size` is the largest
grid the shaped patterns are written for.

| Key | Type | Meaning |
|---|---|---|
| `type` | `"shaped"` or `"shapeless"` | Shaped patterns may be trimmed, mirrored and offset before matching; shapeless is a multiset |
| `pattern` | list of strings | Shaped only: rows, one character per cell, `" "` for empty |
| `key` | object | Shaped only: character → ingredient name. **An entry may be a list**, meaning any of those fills the cell; the loader expands one concrete recipe per combination, so all cells of a symbol are still the same wood |
| `ingredients` | list of strings | Shapeless only: the required items, order-insensitive |
| `result` | object | `block` and `count` |

There are 43 recipes. A key entry that expands to a list multiplies the recipe
count at load, which is intentional: matching stays exact rather than
approximate.

## data/campfire.json

Read by `src/core/campfire.cpp` into `CampfireBook` — the cook rules behind the
campfire screen. Names resolve against blocks first, then items, the same
shared namespace `recipes.json` uses; an entry that resolves to neither is
skipped with a warning.

| Key | Type | Meaning |
|---|---|---|
| `fuels` | object | name → seconds one piece burns. The flame overlay's height is the current piece's `burn_left / burn_total` |
| `recipes` | list | `{ "input", "output", "seconds" }`: one cookable item, its result, and the time one item takes (the arrow's fill) |

Cook rules: a fire lights only while the input cooks, the output has room and
a fuel piece is available — one piece per light. The arrow resets when the
input is removed or the output fills, but a lit fire keeps burning until its
fuel does. `seconds` must be positive.

## data/shaders.json

Read by the Shaders settings page (`src/ui/shaders_page.hpp`) and the V1 client
(`src/client/platform/vk_apply_shaders.cpp`). The file declares both the kinds
that exist and what the menu calls each one, so a new kind is a registry entry
rather than a page of menu code.

| Key | Type | Meaning |
|---|---|---|
| `kinds` | list of objects | `kind` (the id used by entries) and `name` (the menu heading). Six today: `screen`, `vertex`, `texture`, `world`, `filter`, `camera` |
| `shaders` | list of objects | One per effect; registry order is the order the passes are drawn in |

Each effect:

| Key | Type | Meaning |
|---|---|---|
| `id` | string | Used for the settings keys (`<id>_enabled`, `<id>_<param key>`) |
| `name` | string | What the menu calls it |
| `enabled` | bool | Default state |
| `kind` | string | One of `kinds` |
| `shader` | string | Path to the shader source under `src/client/render/shaders/`, for the kinds that draw (`screen`, `world`, `filter`) |
| `materials` / `enable_key` | list / string | Vertex and texture effects: the world materials the effect drives, and the uniform its switch is pushed to (a vertex effect also hands its knobs to the culling code; a texture effect has nothing to hand over) |
| `params` | list of objects | `key` (the shader uniform's name), `label`, `type` (`float`/`bool`), `default`, and for a float `min`, `max`, `step`, optional `suffix` |

A param whose `key` is declared by none of its target's materials is warned
about at load, because it is a slider attached to nothing.

The two kinds that drive materials differ in subject, not in wiring: a **vertex**
effect moves the world's own vertices, while a **texture** effect changes what
those materials *sample* — the block textures themselves, grained or recoloured
for every block at once. Neither gets a layer, because neither is a picture of
the world: it is the world.

## data/changelog.json

Read by `src/godot_bindings/title_screen.cpp` for the update-log card at the bottom of the title
screen's right-hand rail. Read-only, once per open; a missing or broken file leaves the card off and
logs an error rather than taking the screen down with it.

| Key | Type | Meaning |
|---|---|---|
| `version` | string | The build these entries belong to. A probe checks it equals `application/config/version`, so the card cannot advertise another release's changelog |
| `entries` | list of strings | One line each, newest first. The card **clips** rather than wraps, so an entry has to fit its width (~46 characters at 6 units); `probe_menu.gd` measures every line against the card |

## data/minecraft_blocks.json

The translation table for imported build files. Read by
`src/schematic/mc_palette.cpp` — through `src/schematic/minimal_json.hpp`, not
`godot::JSON`, because the same code runs in `bin/schematic_report` and in the
tests, neither of which has an engine runtime.

| Key | Type | Meaning |
|---|---|---|
| `variant_sets` | object | Named legacy data-value layouts, shared by every material so a shape is written once. `{family}` is substituted with the row's material |
| `species` | object | Which of our four woods stands in for another game's species. A row with `"substitute": true` is a stand-in, recorded on the mapping rather than inferred |
| `names` | object | State name (or a pattern with one `*`) → our block. An exact key wins over a pattern, and of two patterns the first that fits wins, so specific rows must come before general ones |
| `blocks` | list of objects | The numbered table: `id` plus what it becomes |

A row in `blocks`:

| Key | Type | Meaning |
|---|---|---|
| `id` | number | The legacy numeric id |
| `note` | string | Why this row is what it is. Kept, and printed by the report |
| `block` | string / object | The block to place, or `{block, substitute}` when it is only a stand-in |
| `skip` | bool | A deliberate no — a state we would rather leave a gap than guess at |
| `substitute` | bool | The mapping is approximate |
| `variants` | object or string | Data value → block, or the name of a `variant_sets` entry |
| `family` | string | The material substituted into a variant set's `{family}` |
| `fluid` / `still` | bool / string | The row is a liquid, and the block a paste places for it by default (the same substance with no fluid state, so a pasted lake stays put) |

## data/behaviors.json

**What a mob CAN DO**: a library of profiles, as orthogonal axes rather than one `behavior_type`.
Which profile a body runs — and that mob's own changes to it — is `data/mobs.json`'s `behavior`,
beside the body's health and speed, so nothing here names a mob. Attributes (health, damage, speed,
the anger window) are also `data/mobs.json`'s. The pair is read together by `MobBehaviors::load` as
a transaction ([mob-behavior.md](mob-behavior.md#all-or-nothing)). Read by `src/core/mob_behavior*`: the parse is
`mob_behavior_parse.cpp`, the field names are the one dispatcher in `mob_behavior_fields.cpp`, the
ranges are `mob_behavior_validate.cpp`, and the pair's commit is `mob_behavior_load.cpp`.

| Key | Type | Meaning |
|---|---|---|
| `profiles` | object | Name → profile. The only required member of a profile is `disposition`; every other field keeps the goblin's own number |
| `_comment` | string | Ignored wherever it appears, as in every data file here |

A `mobs` map left in this file is **refused** with a message pointing at `data/mobs.json`, not
ignored: the names belong in the body's own entry, and a silent no-op would be a file whose author
believes it assigns behaviour.

A profile:

| Key | Type | Meaning |
|---|---|---|
| `disposition` | string | `passive`, `neutral`, `conditional_hostile`, `hostile` — the only required field |
| `movement` | string | `ground`, `flying`, `swimming`, `stationary` |
| `group` | string | `solo`, `pack`, `herd`, `swarm` |
| `territory` | string | `none`, `home_radius`, `guard_post` |
| `activity` | string or list | `ambient`, `pursuer`, `looter` — a **mask**, so a body may be several |
| `suppressed_by` / `hostility_suppressed_by` | list | `fed`, `tamed` — what ends a conditional hostility. Two spellings of one field, both refused on a non-conditional body |
| `retaliate` | bool | A neutral body answers a hit (a passive one never does). Accepted nested as `reactions.retaliate` too -- two spellings of one field, like `suppressed_by` |
| `hunts` | bool | Takes the player on sight, inside `aggro_range` with a clear line, instead of waiting to be hit. Refused on a passive or neutral body; off for the goblin, on for the zombie |
| `call_for_help` | bool | A hit shouts for the pack; inert on a `solo` body |
| `tame` | bool | May be tamed — a feeding rule, not a fight one |
| `reactions.flee` | bool or object | The run-away: `enabled`, `health` (half-hearts) **or** `health_fraction` (of the body's own bar, never both), `distance` (blocks before the fight ends), `radius` (how far one sprint aims) |
| `reach`, `reach_slack`, `stop_distance`, `close_gap`, `press_rise` | number | The fight's own shape: where a blow lands, the slack kept on the way out, where it stops walking, the last pace's range and the step it may take |
| `aggro_range` | number | Blocks: a hit past this is not a fight it takes |
| `leash` | number | Blocks it may be lured from its target; `0` is the body's `follow_range` |
| `call_radius` | number | Blocks a shout carries; `0` is the body's `alert_box` |
| `home_radius`, `guard_radius` | number | Required when `territory` names one |

A mob's own changes to its profile sit inside that mob's `behavior` object, beside the `profile`
name, as the same dotted paths — `reach`, `reactions.flee.health`, `feeding.suppressed_by` — read by
the same dispatcher as the profile's own members, so a field means one thing in both places. There
is no separate `overrides` key: the old `{"profile": x, "overrides": {...}}` shape is refused. A
mob that states a change of its own gets a resolved copy named after itself; `profile("wolf_pack")`
still answers the shared profile.

## Where the numbers are

Nothing here is validated against the code by hand — `cmake --build --preset debug --target docscheck`
(`tools/check_docs.py`) recounts the block registry, the biome-independent
counts and the test totals, and fails when this page or any other disagrees with
the tree.
