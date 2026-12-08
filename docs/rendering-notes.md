# Rendering notes

The renderer's decisions: the LOD and mesh pipeline, the sky and fog passes, the
procedurally generated liquid textures, and the shader-effect stack end to end.

## LOD, the mesh pipeline and the two water emitters

- **Three-tier LOD with region merging**: Per-chunk distance-based reduction (not chunk merging)
  — full detail, mid stride/detail reduction, and a far tier with its own detail level + render
  start (`far_lod_distance`/`far_lod_detail_level`); LOD-reduced chunks are cached and merged
  into 8×8-chunk region instances so the coarse rings cost only a handful of draw calls
- **Dynamic water shader**: Translucent water with edge fade, bounce light, sun glint, flowing
  texture animation, and separate blend-mix surface. The geometry under it is the per-corner
  liquid surface (see the fluid section below)
- **Water is drawn by two different emitters, and both have to agree about it.** At full detail
  the liquid surface pass draws every liquid cell (per-corner heights, see the fluid bullets);
  at LOD stride > 1 it does not run at all and the *generic* emitters draw each liquid cell as a
  plain box — into the same water buffer. So their liquid skip is tied to the stride
  (`stride_xz_ <= 1 && is_fluid_drawn(...)`) and their `is_water` test is the fluid-FAMILY
  predicate, not the two natural-water ids: untied and id-based, the pair left LOD chunks with
  no water geometry, and put every flowing state (`water_runoff_*`, `water_fallen`) in the
  opaque buffer where the terrain material drew it as grey blocks.
  `tests/test_liquid_mesh_geometry.cpp` pins all four combinations (greedy / per-AABB × stride 1
  / 2) with a runoff cell — deliberately not `water` or `surface_water`, because those two ids
  are what the old test would have passed
- **The mesh upload hash covers BOTH surfaces, and the renderer checks the result.** Opaque
  terrain and the liquid surface go to the GPU in one `mesh_add_surface_from_arrays` pair under
  a single "did the content change?" test, so a content hash over the opaque mesh alone skipped
  the whole upload whenever only the water changed — which is the common case, a liquid being
  transparent (same blocks, same light, different water). The symptom is water you can swim in,
  collide with and outline but cannot see, until some unrelated edit moves an opaque vertex.
  `src/mesh/mesh_content_hash.hpp` is the hash (both surfaces + a separator byte so the two
  cannot be swapped) and its test asserts a change confined to the water changes the result. On
  top of that the renderer asserts the invariant where it can see both sides — a chunk with
  liquid in its data (`ChunkData::liquid_count`, maintained next to `block_count` on every write
  path) and opaque geometry on the GPU must also have liquid geometry on the GPU — remeshes the
  chunk once per `mesh_version` if not, and reports `Liquid missing` / `Liquid repairs` /
  `Mesh uploads` / `Dedup skips` / `Water-only skips` / `Unrendered` in the performance report
  (`ChunkManager.get_performance_report()`; not printed on a timer). Those counters exist because a water drop is
  otherwise invisible from inside the game, and the two that must stay 0 are `Water-only skips`
  and `Unrendered`
- **A full cube hides a face only if it is also OPAQUE.** "Fills the cell" and "covers what is
  behind it" are two different questions, and two culling paths answered it with the first
  alone: the per-AABB test (`should_cull_aabb_face`, used directly by both partial-block
  emitters) and the vertical greedy "surrounded on all four sides, skip every face" shortcut.
  The blocks that expose the difference are the full cubes drawn with transparency — a column of
  falling water (`water_fallen`, the only liquid at full height; the runoff states are lowered
  so they never reach either path) and leaves: a shaft full of falling water lost the walls'
  faces toward it, and a slab lost its side against a waterfall. Both now ask for opaque as
  well, and `tests/test_mesh_culling.cpp` pins each (the shaft case measures face COVERAGE,
  because side faces merge along Y into one quad and a raw quad count would be testing the merge
  instead)
- **Plants are the one alpha-cutout geometry, and the terrain shader is where the cut
  happens.** A cross block (`short_grass`) is emitted as four quads — two diagonal planes,
  each drawn from both sides because the material is `cull_back` — into the same opaque buffer
  as every other block, so `voxel_shader.gdshader` discards a texel whose alpha is under 0.5.
  That single test also puts the holes back into `glass`'s frame texture, which the opaque
  pass used to draw as a solid pane; every other block texture is opaque where it is sampled.
  The geometry is `src/mesh/mesh_builder_cross.cpp` and the height comes from the shape's
  `cross_height` (10/16 for short grass), so the block file only names `"shape": "cross"`

## The far field (the seed-grid far mode)

- **The second LOD is not a coarser chunk, it is no chunk at all** (`src/lod/`, the
  design and the numbers in [lod-modes.md](lod-modes.md)). A tile is 256 blocks a
  side, sampled at 32/64/128/256 blocks by distance level (two tile rings per level,
  four levels), 64 cells down to 1 per tile, drawn as one instance in its own
  material. Tiles are world-aligned and are emitted **in world coordinates**, with
  the instance transform left identity; the cull box is the mesh's own bounds.
- **"Tiles built" is not "tiles seen" — the trap, and how it hid.** The geometry
  was world-space AND the instance was given the tile origin as its transform, so
  every tile but the first drew at double its offset and its cull box (rebuilt from
  the tile index) described neither place. Everything a state probe can count said
  the mode worked — tiles built, uploaded, quads — while **one mesh was visible** and
  the ring was culled or fogged out of view. A screenshot-free probe cannot catch
  that, and the fix is structural in two places: the transform is set explicitly to
  identity, and the cull box is derived from the mesh's bounds so geometry and box
  cannot drift. `probes/probe_lod_grid_shot.gd` now measures the frame instead:
  horizon coverage in four directions, off versus on.
- **Terrain drawn through terrain was a missing DEPTH WRITE, and the merge is what
  exposed it.** A mesh per tile had been ordered for free: the transparent pipeline
  sorts instances back to front. One merged mesh per spacing level (the draw-call
  fix, ~130 -> 4) has nothing to sort, so the material's own depth write is the only
  thing ordering its triangles -- and it had none, because the fragment stage wrote
  `ALPHA = 1.0` and writing ALPHA is what sends a spatial shader down the transparent
  pipeline, whose contract is no depth write. `depth_draw_opaque` ("write depth for
  opaque materials") therefore meant nothing, and triangles landed in index order:
  a far ridge painted over the near ridge in front of it. The shader now declares
  `depth_draw_always` and writes no ALPHA, which is also the cheaper pass (opaque,
  early-Z, no sorting, no per-instance sort). The world's terrain shader writes
  `ALPHA = 1.0` too and is fine only because each chunk is its own instance and is
  sorted. Pinned twice: `tests/test_lod_shader_depth.cpp` asserts the shader text,
  and `probes/probe_lod_depth.gd` renders two overlapping quads in ONE mesh and
  reports which of them wins the pixels (before the fix: the far one).
- **A shoreline cell keeps its terrain, so the water and the land meet.** The floor
  under a deep ocean is skipped -- an opaque water quad is drawn over it -- and
  "deep" used to be decided from the cell's deepest corner. A cell stepping from a
  deep floor up onto the land has one, so its terrain was skipped too: the beach
  vanished with the floor, the water sheet ended at the cell's edge while the land
  behind it rose above that sheet, and the step between two surfaces stopping at the
  same line at different heights was bridged by nothing. Rays just above the
  waterline crossed the tile and the frame showed the inside of the hill. That rule
  has been through two more reports since -- a coastline a cell short of its own
  water, then the half-cell alternation that read as light blue speckled through the
  sand. A cell now draws its sheet over the whole of itself and its ground only above
  the water, and `tests/test_lod_surface_shore.cpp` casts a ray straight down at
  every sample point of a shoreline tile: nothing is missed, nothing is covered
twice, and the coast is where the samples' own crossing is. The whole sequence, with
  what each report cost, is in [lod-modes.md](lod-modes.md).
- **The far field's textures are the world's own, anchored in world block
  coordinates.** One block of world is one texture repeat, exactly as a chunk face
  maps it, so a quad several blocks wide advances the coordinate by its own width and
  the sampler takes the mip level that IS that block's average colour. Writing the
  coordinate as `fract(world)` instead hands the sampler a zero derivative and
  stretches one texel across the whole quad — the reason the coordinate is in blocks.
- **A cell 32 blocks wide cannot show a block texture, so the face's own variation is
  added back as a RATIO.** The texture coordinate IS the world coordinate (the bullet
  above), so at these cell sizes the sampler legitimately lands on the mip that has
  averaged the whole 16x16 face away, and the field read as one flat colour per biome —
  "just yellow, blue or green". The average is the right colour and stays the base; the
  shader reads the face again at a fixed world scale (`detail_scale`, 8 blocks per
  repeat — it was 16, and "the tiling is a little too big" halved it) with the
  sampler's own mip selection AT that scale, divides it by that
  scale's own average (mip 4 is the 16x16 face) and multiplies the result in
  (`detail_strength`). The property that matters is the mean: a ratio against the
  face's own average redistributes the face's colour and cannot repaint it, so a
  yellow cell stays exactly as yellow.
- **The detail term did NOT fade itself out, and that claim is where "z fighting on
  every single face" came from.** The two samples only meet when a FINE sample reaches
  mip 4, and that needs a face texel — a sixteenth of a repeat, half a block here — to
  be one pixel: at 8 blocks a repeat that is a block an eighth of a pixel wide, some
  8 km out. Over the ~2 km band before it the ratio is a 2x2-texel pattern of the face
  divided by the face's average — tens of percent of amplitude — drawn at one or two
  pixels a repeat, and a repeat that narrow is not texture: the sampler answers with
  whichever mip level its own 2x2 pixel quad landed on, the divisor stays where it is,
  and the difference between the two is a speckle that crawls when the camera moves.
  The fingerprint is in the numbers, and both halves of it are in
  `probes/probe_lod_grid_zfight.gd`: with the term on, the far field's single-pixel
  spike rate is 6-8x the same frame with `detail_strength` 0, while the biome blend's
  contribution at its real weight is **0.0000** on every metric — the blend was the
  report's own guess and it is not the one.
- **...so the term is faded by its own footprint, the world's grain's rule in the far
  field's units.** One repeat of the term in pixels is `detail_scale` over the blocks a
  pixel covers, which is the world-coordinate UV's own derivative — exact, and free.
  The term is drawn as authored down to `DETAIL_REPEAT_FULL_PX` (8) and is gone below
  `DETAIL_REPEAT_MIN_PX` (2); the WIDER of the two axes is read, the same axis the
  sampler's own mip choice is made on, so ground seen edge-on fades with everything
  else the screen cannot carry rather than going on texturing the axis that survives.
  It is the rule and the reason `assets/shaders/block_noise.gdshaderinc` already uses for the
  world's grain ("the grain is faded out over that footprint, which keeps a distant
  hillside from boiling"); the two differ only in which unit they count. Nothing the
  eye can read a texture on changes: the term still carries the field out to the
  ~1.8 km where a repeat is two pixels, which is the whole reach the ladder builds
  before the reach knob is touched. Anisotropic and trilinear sampling were measured
  first and both make the spike rate **worse** (0.0114 against 0.0058 on the same
  frame), which is what a filter asked to resolve a pattern finer than the screen can
  carry does — it picks a different mip's noise rather than none of it.
  `tests/test_lod_shader_depth.cpp` pins the fade's shape and its two constants against
  the shader's own text, which is the only place either is declared.
- **The far field's AO is a hollow rather than a corner: how much LOWER a node sits
  than the four nodes a spacing away from it** (`lod::concavity_shade`). There are no
  blocks out here, so the near world's occlusion — the cells around a face — has no
  equivalent; what a height field does have is curvature, and a node in a dip is what a
  crease looks like from above. The depth is measured against the node's own spacing (a
  quarter of a cell of fall around it is full occlusion) so the term means the same
  thing on a 32-block lattice and on a 256-block one, and it is baked PER CORNER under
  the cell's face constant, so a hollow darkens across a cell instead of stepping at
  its edge. A uniform slope cancels — two neighbours up and two down — and a ridge gets
  nothing, which is what keeps a hillside from being darkened for being a hillside; a
  water quad keeps the top constant, because a level plane has no hollow in it.
  `tests/test_lod_surface_shading.cpp` pins every one of those cases.
- **A far biome boundary is a ramp across a cell, not a line along its edge.**
  Worldgen mixes the near world's biomes before it picks a surface material, so a
  boundary there is already a gradient; a far cell is ONE flat quad wearing ONE texture
  array layer, so the same boundary arrived as a straight line as long as the cell is
  wide — sand against grass with a razor edge. Two things make the fix a blend rather
  than a wider step: the weight is a SHARE of a five-node neighbourhood (the node and
  the four a spacing away, the same ring the occlusion reads) so it decays over a
  node's reach instead of flipping, and it is computed from the NODE rather than the
  cell, so two cells sharing a corner carry the same value there and the field is
  continuous across the mesh. A cell names the pair it blends between — the layer most
  of its corners wear and the one their neighbourhoods do — which is why both cells at
  a boundary name the same pair from opposite sides. The weight rides in the vertex
  colour's alpha (dead: it was the water flag that `UV2.y` already carries) and the
  second layer in `UV2.y` above that flag, so the vertex format did not grow a byte;
  `tests/test_lod_shader_depth.cpp` checks the two halves of that packing against each
  other, and `tests/test_lod_surface_blend.cpp` the arithmetic.
- **A reach past 4000 blocks needs the camera's far plane moved, or it is geometry
  nobody sees.** Godot's `Camera3D` defaults to `far = 4000`, which the main scene
  never overrides, so the outer rings a raised reach builds would be frustum-clipped
  away while the counts stayed healthy — a slider whose top half does nothing. The
  mode raises the plane to its own horizon plus one tile while it is on (never
  lowers it: a shorter reach only costs a wider depth range) and restores the value it
  found when the mode goes off, because the plane belongs to the player's camera.
  `probes/probe_lod_grid_shot.gd` pins both halves: `far 4000 -> 4352` with the reach
  at 10 rings (horizon 4096), and `far 4000` again once the mode is off.
- **Why the far field's water is not a second mesh, and the near world's is.** A
  chunk is meshed twice — an opaque surface and a water one — because water there is
  a *transparent, animated* material: you swim in it and watch the sea floor through
  it, and Godot blends that in its own pipeline, which means its own surface and its
  own draw call per chunk. The far field does the single-mesh version instead: one
  mesh per spacing level, and a cell under water emits a *quad of that mesh* at the
  water level, tinted blue in the shader (`water_color`/`water_mix`) rather than
  blended. There is no separate water material to sort, and nothing to see through,
  so a distant ocean is one flat sheet: the blue IS the surface, not a colour applied
  over one. The floor below it is not built at all wherever the whole cell is under
  the water — one quad per water cell instead of two, which is why the shoreline rule
  above has to insist that beach cells keep their terrain.
- **The far mode has its own fog range, and it has to.** The world's fog is tuned to
  the loaded radius, so drawing the horizon through it erases the thing the mode
  exists to draw: begin at the loaded world's edge, end at the outer tile ring, with
  the colour from the same day/night curve. The sky, darkness floor, saturation and
  contrast are pushed to the far material from the same call that feeds the world's,
  so the two cannot disagree about the time of day.
- **A stride-then-bisect surface march is exact only where nothing is thinner than
  the stride** (`src/lod/lod_march.hpp`, `tests/test_lod_march.cpp`). Bisecting
  between a known-air sample and a known-solid one finds A transition, not the
  highest one, so a band with shelves (which this density field has) lands on the
  wrong side of one: measured on real terrain, 34 of 64 columns mismatched the
  rigorous search at a 2-block stride and 56 at 16, worst case 15 blocks, which is a
  mesh hole and not rounding. Walking back up from the first solid sample is exact
  for every non-empty column at every stride and costs at most `step` more samples.
  Even then a feature thinner than the stride is invisible to it, and that is pinned
  as a property rather than pretended away. The march is not used by the tile
  builder: the public density query re-derives the blended biome amplification per
  call (~0.53 ms of a 0.58 ms column), so its cost is dominated by the call count.

## Sky, fog and light

- **Vegetation generation**: Sparse oak trees on hills — a fraction of qualifying chunks get a
  single isolated tree (chance/spacing from `data/vegetation.json`), deferred cross-chunk writes
- **Day and night horizons & zeniths**: The day base grades from the live `day_horizon_color`
  (default `#2652a6`) to the live day zenith (`0.06, 0.20, 0.85`); the night base grades from
  the live night horizon (default black) to the live night zenith. Settings → Sky holds all
  four, updating the sky and the fog live. The sky, fog and
  water all use the same raw picker colours, and the fog passes that colour through the
  sky's ACES curve; sun scatter only feathers the transition, so full fog is the sky colour.
- **Night sky & starfield**: Dynamic procedural twinkling starfield during night sun elevations
- **Cloud layers**: Three Minecraft-style cloud volumes with a default 256-block spacing
  (y=408, 664 and 920): each is a 6,144-unit volume (two 3,072 tiles), four blocks thick, with a
  generated 256×256 blocky alpha mask (periodic value noise in `src/godot_bindings/cloud_layer_generation.cpp`, no
  texture asset) whose cells cover 12×12 blocks. Settings → Sky selects 0–3 layers (0 hides
  every volume and leaves the sky bare) and a 16–512-block spacing. The 28-cell base lattice
  and 0.58 threshold give about 30% cover in many separate patches rather than one continuous
  sheet. The upper layers use independent noise
  seeds, so they are separate cloud maps rather than denser cores of the base; their thresholds
  are set to 50% and 25% of the base layer's actual coverage, and their opacities are 0.41 and
  0.205 against the base's 0.82. Each mask is greedily meshed into top and bottom quads with side
  walls at every boundary. The material tint follows the same day/night blend as the sky: white
  in daylight, pure black at night. Faces use the world's face constants: top 1.0, bottom 0.5,
  north/south 0.8, east/west 0.6, so the face shading still multiplies that tint. Settings → Sky
  exposes the blend's day and night colours as live cloud tints; the base node snaps to the
  3,072-block tile grid and carries the wind offset, and the upper layers are its children, so
  every mask and extruded wall moves together instead of sliding with the player. The cloud
  materials use render priorities 2, 3 and 4, after the transparent liquids (priority 1, which
  write depth), so a liquid in front hides the cloud and one behind is seen through it. The
  layers are unshaded, depth-write-free and fog-disabled; the shader discards back faces from
  the outward normals, so the inside of each volume is not drawn.
  The layer is native since the port: `CloudLayer` lives in
  `src/godot_bindings/cloud_layer.cpp`, `cloud_layer_generation.cpp` and `cloud_layer_mesh.cpp`,
  and `Main.tscn` carries `type="CloudLayer"`. Generation still runs on one thread, but the
  thread now fills plain vectors and the main thread builds the `ImageTexture` and `ArrayMesh`
  when it lands. `probes/probe_cloud_boot.gd` times one layer's stages: with the script 579.0 ms
  (values 300.3 ms, greedy mesh 127.4 ms), native 171.6-176.0 ms (values 6.5-6.8, mesh
  26.4-27.2), and the base hashes are unchanged (`values=2413463503 mask=1239665756
  verts=3025404319 colors=2720201534 normals=2927097694 indices=175101349`). The end-to-end
  check is `probes/probe_cloud_ready.gd`: it runs all three seeds and hashes every layer's values,
  threshold, mask, greedy arrays and RGBA8 texture (all unchanged), then measures the real
  three-layer `_ready` -> attach at 1,246-1,252 ms with the script (recorded before its deletion) and 135.4-135.9 ms native
  (9.2x). The frame body (tile snap, wind, day/night tint) measured 1.74 / 1.77 us
  min/median against 1.24-1.25 / 1.24-1.26 us native in the same 2,000-call x 5-round scene
  (`probes/probe_cloud_cost.gd`). `probes/probe_cloud_shot.gd` closes the visual half: a fixed
  640x360 camera over the attached node hashes the frame at **3581239315** for both the script and
  the native node.

  The file was chosen once the four named candidates were accounted for: the goblin, viewmodel
  and dropped-items scripts are already native, and the retired player-model script had a recorded
  14.50/16.12 us cost for one body. Its rig contract is now explicit (`rig_parts()` names
  the six parts, and a frozen body's clip parts are reset to rest) and its probes are green. It
  was deferred over its price -- a 2,412-line port for about 15 us a frame, with
  `src/godot_bindings/goblin_model.cpp` extending it and scenes attaching it by path -- and then taken: the
  body is the native `PlayerModel` now, with no GDScript wrapper left at all. The paragraphs below
  are the earlier comparison that set the price. The cloud layer was the remaining per-frame script with a measured startup
  stall (1.25 s for all three layers); the 537-line hotbar then measured 5.42/5.45 us a frame
  (5.43/5.61 in the first screen pass) with no comparable startup work (since ported to 1.38-1.41 us),
  and the menus run on idle screens.

  The review compared the two side by side before optimizing: seed order is the base and then
  +7919 per layer; the base threshold stays 0.58 and each upper threshold is the sorted index from
  the base count and the 1/0.5/0.25 coverage, rounded through `round` to an int; every lattice
  interpolation, threshold compare and tint blend stays in 64-bit double while the stored mask
  values, `Vector3`, `Color` and greedy vertices stay 32-bit float; the frame body is one
  `_process(delta)` with the same delta, and the hand-off happens at the top of `_process` exactly
  where the script's `is_alive()` check was; early returns are kept (no Player leaves the tile
  where it is, no ChunkManager or a disabled cycle reports sun elevation 1, empty materials skip
  the tint, and a wrong-sized mask is rejected before indexing). The greedy cover and walls append
  vertices, colours, normals and indices in the script's order, which is why the attached-surface
  hashes match and not only the helper arrays.
- **Emissive texture support**: Second `Texture2DArray` for per-face glow maps
- **Soft curved AO**: Non-linear power-curve smoothing to eliminate diagonal triangulation seams
- **Fog system**: 4 fog modes (Disabled, Edge, Linear, Exponential) with fog color matching sky
  color throughout day/night cycle
- **God rays**: Toggleable screen-space crepuscular rays with dynamic sample count and twilight
  optimization. The radial march is capped in screen space and only the sky around the light
  seeds it, so a light away from the crosshair no longer makes every ray longer and brighter (the
  bug that could tint the whole frame); off-frame taps are rejected rather than clamped to the
  border, so a light just outside the screen cannot repeat a bright edge texel down every ray.
  Looking straight at the sun or moon keeps its rays: the old screen-centre fade is gone, and the
  accumulation runs continuously up to the light itself — masking the disc out of the result
  punched a dark hole there that read as a dark disc through whatever the light sat behind. The
  pass is scaled to nothing at the horizon and back to full by 0.85 in `sun_dir.y`, because the
  sunset sky is itself above the ray threshold and the whole frame was being fed back through the
  pass. The ramp is long on purpose: a short one finished its steepest rise around 15 degrees and
  read as the rays switching on there rather than as the sky brightening
  The march jitters each pixel's tap positions by a fraction of a step (`SCREEN_UV` hashed, computed
  in `fragment()` and passed to the march — `FRAGCOORD` is a spatial builtin and `SCREEN_UV` is not
  visible inside the helper). The offsets turn what a coarse march would show as bands into fine
  noise the eye integrates, which is what makes **16 taps at 1080p** (was 32) keep the same shape:
  at 1920x1061 the pass measured **0.28 ms/frame at 32 taps and 0.13 ms at 16**, against 0.78 ms
  with the overlay hidden, and the 16-tap pass still adds 0.053 mean frame luminance (0.13 in the
  box around the sun) — `probes/probe_godrays.gd` prints both and fails if the rays add nothing.
  Two cheaper shapes were tried and reverted. A half-resolution `SubViewport` pass had to sample
  the root viewport's texture (a SubViewport's `hint_screen_texture` is its own empty backbuffer),
  and that texture already contains the previous frame's rays, so the effect fed back into itself
  and bloomed. A 3D compositor effect (RD compute, march at half resolution into its own texture,
  add into the scene colour before the HUD) was built and removed too: attaching a `Compositor` to
  `WorldEnvironment` changed the whole frame by 0.18 mean luminance on this build even with the
  effect's exposure at zero, so its cost could not be measured and its look could not be trusted
  as a drop-in. Full resolution with jittered taps is the version that holds up.
- **Low-sun extinction**: the sky shader scales the sun's disc and glow through the band just
  above the horizon (0.35 at the horizon, full by 0.85 in `sun_elevation`), because it otherwise
  kept its full noon brightness while the warm horizon built up behind it. The ramp is deliberately
  long so the sun brightens with the sky instead of stepping up around 15 degrees. This is the sun
  itself, not the god-ray pass; the rays only inherit the dimmer source
- **Sky turbidity**: Rayleigh/Mie haze effects gated by sky light for proper night darkness
- **Entity lights (a goblin's torches)**: a second, small set of moving lights on the
  same model as the player's glow, because Farlands has no per-entity lighting. The three
  shaders that carry the player light (`voxel_shader.gdshader`, `voxel_shader_water.gdshader`,
  `item_lighting.gdshaderinc`) each declare `MAX_ENTITY_LIGHTS = 4`, four positions, four
  colours, a count and a 7-block radius; `render/entity_lights.hpp` holds the cap and the
  radius for the C++ side, so the number is written in four places and they must agree. The
  radius is HALF the torch's level (14 levels, 7 blocks) — and the player's glow takes half of
  its own level the same way, so one torch lights one pool whichever hand carries it. That
  parity is what the two got wrong at first: the player's radius was a hard-coded 8 while a
  goblin's light got 14, and the same item read as two different lights. The
  level is packed into the colour (tint × level/15), so the fragment loop is one distance and
  the same squared falloff, `max`ed into the combined light exactly as the player's is:
  overlapping lights never add up, and a torch beside the player's glow changes nothing there.
  `MobLights` (native, `src/godot_bindings/mob_lights_gather.cpp`; under `Main`, before the
  bodies by `process_priority`) gathers the
  nearest torch-bearers that can be SEEN each frame and pushes their DRAWN item positions and
  ids once per change. It reads BOTH hands — `get_main_hand_item`/`get_main_hand_global_position`
  beside the offhand's pair, main first — because a goblin's main hand is where looting puts
  things, and a torch being inspected is in that hand for three seconds and has to light the
  ground it is stared at over: that is the same bug the offhand had, one hand over. One body
  contributing two lights is legal, and `MAX_ENTITY_LIGHTS` is still 4. "Can be seen" is the
  light's own 7-block sphere against the camera's six frustum planes, not a distance from the
  camera: the first version culled at the radius measured FROM THE CAMERA, which in third
  person — four or five blocks behind the player — put a goblin five blocks ahead ten blocks
  from the camera and switched its light off while its disc was lighting the middle of the
  screen. A light's disc is visible from any distance, so distance is not the question.
  `ChunkManager::set_entity_lights` resolves each id through
  `ItemRegistry::get_item_light`, clamps the list to the array and pushes the set to the
  terrain, the water and — through the cached copy in
  `EnvironmentController::apply_item_shader_lighting` — every item and body material. The
  water material is named on purpose: it was once left out of the player-light push and
  liquids rendered black beside lit ground. **The glow is not occluded**: a torch behind a
  wall lights the near face of it. That is written down rather than solved, because a raycast
  per light costs more than the light is worth and the player's own glow has had the same
  limit since it became a shader — and the light grid is not an option either, since a light
  that moves every block a body walks is exactly the cost `world/player_light.hpp` records as
  deleted. `probes/probe_entity_light.gd` reads the frame back to hold the ground brighter
  under the torch. **What it costs**, measured rather than assumed, because the loop runs per
  pixel of terrain AND water and the ground fills the screen: at 1920x1080 with the camera
  angled at the ground, four lights at the first 8-block radius moved a 240-frame median
  from 3.80 to 3.90 ms (three
  samples each, sorted 3.66/3.80/3.88 against 3.74/3.90/4.04) -- every "on" sample above every
  "off" one and the gap still the same size as the spread, so the honest reading is "about a
  tenth of a millisecond a frame at 1080p", well under the 4 ms plateau the benchmark job
  watches. The cap is the knob if it ever shows; nothing else about the loop is tunable.

## The mob body: one opaque material, six shared meshes, one batch per mob

- **A mob is six boxes and used to be eleven draw calls.** `src/godot_bindings/goblin_model.cpp` cuts
  the mob's `.obj` into six parts (`_part_surfaces()`) and `_part_mesh` used to write one surface per
  SOURCE surface, so the head alone was six of them — a body was eleven. Every body also built
  its own six `ArrayMesh`es and its own `ShaderMaterial`, so no two goblins shared a mesh RID or
  a material RID and nothing could be instanced: 100 goblins was a floor of 1,100 draws for the
  bodies alone.
- **Why none of it was opaque.** The body wore `item_shader.gdshader`, and
  `item_lighting.gdshaderinc` writes `ALPHA` unconditionally, because an item is a cut-out
  sprite. Godot sends any shader that reads or writes `ALPHA` to the TRANSPARENT pipeline, and it
  never auto-instances a transparent material: the boxes were depth-sorted one at a time and
  could not cast a shadow. `assets/shaders/body_shader.gdshader` is `unshaded, cull_back` with
  `#define BODY_OPAQUE` over the same include, and the include wraps its `ALPHA` write (and the
  scissor discard: `alpha_scissor = 0.0` cuts nothing, so the body keeps no discard either) in
  `#ifndef BODY_OPAQUE`. It is a compile-time define and not a uniform branch on purpose — a
  uniform that happens to be 1.0 still leaves `ALPHA` in the source, and the material stays in
  the transparent pass. `_held_material` keeps `item_shader.gdshader`, so the torch in a goblin's
  hand, the dropped piles and the viewmodel are untouched.
- **The rig, the material and a part's surfaces are shared.** The six `ArrayMesh`es are built
  once from `Goblin.obj` and cached against the source mesh (which the cache keeps alive), and
  every body's six `MeshInstance3D` pose carriers point at those same RIDs — they are the body's
  own nodes, because the AnimationTree turns them, but the meshes are not. One goblin body
  material (albedo `Goblin.png`, `alpha_scissor = 0.0`) is cached the same way, and `item_light`
  — the one thing that IS per body — rides the instance uniform
  `set_instance_shader_parameter`, which is what makes a shared material safe and is what the
  instancer keys on. `_part_mesh` merges a part's source surfaces into ONE surface (concatenated
  vertex/normal/tangent/uv, one index list offset by the running vertex count), so a goblin is
  six surfaces rather than eleven: a multi-surface mesh draws once per surface however it is
  batched. The world's light push runs once a frame for the shared material instead of once per
  goblin (`_feed_body_material` is guarded by a static frame stamp), while `get_light_at` and the
  instance uniform stay per body — a goblin in a dark cell is still dark.
- **Forward+ automatic instancing batches, but it caps.** With one mesh and one opaque material
  per part the engine does instance the bodies, and the first measurement said so: 1 goblin 4-6
  draws, 10 goblins ~11, 32 ~13, 100 ~28-35. Packing the grid tightly changed nothing, so the cap
  is not a spatial split, and there is no project setting behind it. A count that grows with the
  crowd is a floor, not a fix, so it was measured and then replaced.
- **The body is drawn by one `MultiMesh` per part** (the native `BodyBatch`,
  `src/godot_bindings/body_batch.cpp`, a `/root/BodyBatch` node — one node per model class and source mesh, so a second mob's crowd gets one of its own
  (named `BodyBatch2` when the goblin's branch was made first; the order is whoever spawned
  first), and every batch is found by the `body_batch` group rather than by name). Six
  `MultiMeshInstance3D`s — one per part,
  one material, `cast_shadow = OFF` — hold one
  instance per body of that mob, written after the AnimationTree (`TREE_PRIORITY = -1`) and the body's own
  `_process` (priority 0) so what is written is what the frame is about to draw; the batch node
  sits at identity because an instance transform is a WORLD transform. `instance_count` is a
  high-water mark and `visible_instance_count` is how many slots are live, so a crowd appearing
  never reallocates the buffer. A `MultiMesh` has no instance uniforms, so the body's eased light
  goes in per-instance custom data and `body_batch.gdshader` reads it — through a varying, not
  directly: `INSTANCE_CUSTOM` is a VERTEX built-in, and reading it in the fragment is an unknown
  identifier. The parts themselves are then hidden (`visible = false`) and only the batch draws.
- **Measured with the batch** (`probes/probe_goblin_drawcalls.gd`: the visible pass's draw
  calls, the crowd's own contribution read as the difference hiding the batch makes): **6 at 1, 6
  at 10, 6 at 32, 6 at 100** — and 6 objects, however many bodies (0 goblins reads 0 or 1, which
  is the ±1 of a frame that is still streaming terrain). The body is O(1). The goblin's shadow
  pass is 0 either way (the sun's shadow map is off), so the six are the visible pass alone.
- **The trap, if a part is ever hidden like this again.** Children inherit a hidden parent, and a
  goblin's held item hangs off `arm2` (the main hand) and `arm` (the offhand torch). The batch
  hides the body's own part nodes, so each hand's holder is parented to a mirror `Node3D` under
  the model whose global transform — position AND basis — is copied from the arm's at the top of
  the body's own `_process`, after the AnimationTree (priority -1) has turned the arm and before
  the frame is drawn. The grip maths and the `HeldArmPivot` turn are unchanged, and the torch is
  still drawn in the hand that carries it. Hiding a hand without that mirror draws nothing where
  the torch is.
- **The slot state is the BATCH's, not the rig's.** The goblin's tables and the zombie's are ONE
  rig — the key is the joint paths plus the rest rotations, and every mob's boxes rest with
  identity rotations — which is what lets the second mob reuse the first's baked clips. One
  slot's clocks, eased light, neck and hand ids are NOT the rig's, and they used to sit in the
  tables: slot 0 of the zombie's crowd and slot 0 of the goblin's crowd were one state, so each
  frame reset the other's model id, eased light and clocks, and a hundred zombies followed by a
  hundred goblins left both crowds frozen — either animated only while it was the only crowd. The
  state lives in the batch's own `PoseStore` now, one per slot. `Bodies.pose_resets()` counts
  the states started from scratch, and `Bodies.pose_quat`/`pose_written` read a slot's written
  pose back: `probes/probe_crowd_pair.gd` spawns the two crowds, holds that the second adds
  exactly one per slot once and then nothing, reads an arm of each crowd away from its rest AND
  turning over thirty frames (the pose itself, not only the invariant behind it), and takes a freed
  slot again to hold that it clears once and starts once.
- **The first goblin paid a one-time cost, and it has been moved behind the title.** A first
  spawn parsed the goblin script (76 ms) and `goblin_model.cpp` (72 ms), built the rig (11.5 ms) and
  fitted the walk's clips (19.7 ms), and the `NavTrace` recorder built its header on the frame
  after it (33 ms; it is `FileAccess.get_sha256` and an `_exit_tree` build now). None of that
  depends on the body and all of it is cached (`_rig_cache`, the clip cache, the material cache),
  so `src/godot_bindings/boot_scene.cpp` builds a goblin's MODEL on no body one frame after the world is
  added — the title has had its own frame by then — and frees it the next frame. Measured on the
  real `Boot.tscn` with vsync off, five runs each way against the same boot with the prewarm
  skipped: the prewarm is **187–208 ms (median 194)**, and the frame it lands on is **386 ms
  against 190 ms** without it — +196 ms on one frame; the first 60 frames after the world appears
  total 1800 ms against 1570. What did NOT move: the world's own first frame (787 against 767
  ms), the title's frames before the world (worst 701–706 against 652–716 ms) and boot-to-world
  (1.61 s against 1.56 s) are all inside the run-to-run spread. So the hitch went from the moment
  a goblin turns up to a frame behind the title, at the same cost (194 ms ≈ 76 + 72 parse +
  11 rig + 20 clips). It does not compile the body's pipeline: a hidden model draws nothing, so
  the batch shader's first compile is still paid by the first real goblin.
- **What is still per body** — and deliberately out of this change — is a held item: a goblin
  carrying a torch pays its own item draws (one card, one material, one light). 25 goblins all
  carrying one is ~25 draws of items beside the 6 of the bodies; that is the next step, not this
  one.

## Procedurally animated liquid textures

- **Procedural animated liquid textures + the Liquid Texture Lab (pause menu → Tools)**: animated
  water/lava/acid sprites are *generated*, not drawn — a three-field cellular automaton over an
  N×N grid of floats (`surface` = the visible height that becomes the pixel colour, `flow` =
  momentum it pushes into, `surge` = a decaying energy source re-ignited by a per-cell dice
  roll), stepped per frame and mapped through a colour ramp. That is how the classic block game
  produced its still-water and still-lava sprites before textures were image files; the field
  names, kernels, presets and colours here are ours. `src/render/liquid_texture.hpp` is pure (no
  Godot types) so the lab, the animator and the tests run identical code; `LiquidTextureGen` is
  the GDScript face and the native `LiquidTextureLab` (the pause menu's Tools page) is the tool: style presets, every
  automaton/ramp knob as a slider, live animated preview + a 3×3 tiled seam check + frame
  thumbnails, save/load as a vertical strip PNG plus a settings JSON in `user://liquids/`, a
  **Live** mode that pushes frames straight into the running world's texture-array layer
  (`ChunkManager::push_texture_frame` → `Texture2DArray::update_layer`), and a **Bind to world**
  button that saves the strip as `<liquid>.json` + `.png` — the file the runtime animator loads
  for that liquid
- **The world animates its own liquids: `liquid_animator.cpp` (autoload, `LiquidAnimator`), no
  panel involved.** Live only exists while the Lab is open, so this node is the other half: for
  each of water, lava and acid it resolves a source in order — `user://liquids/<liquid>.json`
  (what Bind writes, i.e. a strip you tuned) and then the built-in preset — regenerates the
  strip in C++ (the generator is deterministic from its settings, which is why nothing here
  reads the saved PNG), slices it, and pushes frame N into that liquid's array layer on
  `frame_time` ticks with the panel's own playback rule (a looping strip wraps to index 1, not
  0). Three things follow from that. It turns texture compression **off** for the session while
  it animates and puts the setting back when it is disabled, because a compressed layer cannot
  take a raw RGBA frame and nothing on the CPU can build a matching chain. While the Lab's Live
  owns a liquid's layer the animator is paused for that liquid (`pause`/`resume`) — one layer,
  one writer, or the two blink against each other. And a missing layer means no animation plus a
  note saying so, which is exactly what lava and acid used to report: the array is built from
  `res://assets/textures/blocks/<name>.png`, so a liquid with no PNG has no layer to write even though
  its blocks exist
- **A liquid's still texture is baked from its own preset** (`tools/bake_liquid_textures.gd`:
  `godot --headless --path . --script res://tools/bake_liquid_textures.gd`, then `--import` to
  re-import the PNGs it writes). That PNG is what the array builds from, what shows before the
  first pushed frame, and what `restore_texture_layer` puts back when animation stops, so it has
  to look like the liquid it belongs to: the tool takes frame 1/4 of the preset's own strip —
  past the warm-up, before the loop's arriving tail — and writes it to
  `assets/textures/blocks/<style>.png`. Default targets are lava and acid; the hand-authored
  `water.png` is only touched if it is named on the command line
- **Two traps this tool sits on.** (1) `TextureArrayGenerator::find_texture_layer()` is the
  *writer's* lookup and answers -1 for "no such layer"; `get_texture_index()` answers 0, which
  is indistinguishable from the fallback layer — using it to write would repaint stone. (2) A
  GPU-compressed array (the settings menu's compression toggle) cannot take a raw RGBA frame, so
  Live rebuilds uncompressed and restores the user's setting when it stops. Related: Godot 4.7's
  `TextureLayered::get_layer_data()` returns null even for an array built in the same process,
  so `ChunkManager::get_texture_layer_image()` is best effort and `fit_texture_frame()` (which
  *is* verifiable, and tested) is the half of the path that can be held to account
- **Looping animated textures: the last frame is the first frame's image, and the seam has to be
  *spread*, not moved.** The automaton is not periodic, so a strip's end never sits next to its
  start — playing 0..N-1 then 0 pops by a whole decorrelation (measured: a 36/255 step in the
  water preset, against 5-6 for a normal frame). With `loop` on (default) the generator morphs
  the last `loop_window` frames (default 8, about the kernels' decorrelation time) into the run
  that led into frame 0, so the final frame lands on frame 0 exactly and the step into it is a
  normal frame change. A window of 1 is the bare duplicate: it satisfies "last frame == first
  frame" while simply moving the pop one frame earlier — the suite asserts the morphed seam is
  *smaller than every step inside the strip*, which a bare duplicate fails. Playback rule that
  goes with it: a looping strip advances from the last frame to **index 1**, because index 0
  already played as the last frame (`Strip::looped` says so, `LiquidTextureLab::advance()`
  does it)
- **The automaton's divisor is a stability knob, not a taste knob.** The neighbourhood sum must
  be divided by more than the number of cells the kernel sums (row → 3.3, box → 9.9) or the
  surface amplifies itself every step until a frame is a single flat ramp stop and the animation
  stops animating; the same applies to `field_scale` against the ramp.
  `tests/test_liquid_texture.cpp` pins both (every preset must flatten when its excite source is
  off, and every preset's field must land inside its ramp with contrast), and both caught real
  bugs while this was written — the acid preset shipped divergent, and then over-bright

## Texture and vertex compression

- **GPU texture compression**: Optional S3TC/BC1-BC3 compression for texture arrays to reduce
  VRAM usage
- **Vertex compression**: 24 bytes per vertex (-40% VRAM) with fixed-point positions
- **Lighting customization**: Adjustable AO color/strength, darkness color, contrast, and
  saturation

## Shader effects and the pass stack

- **Shader effects (pause menu → Shaders)**: an effect is an entry in `data/shaders.json`, not
  code, and both the kinds of effect that exist and what the menu calls them come from the
  registry's own `kinds` list. A **screen** effect is the default: it names a `shader` and is
  drawn as a full-screen picture over the frame. A **vertex** effect is the world's own geometry
  moved by its vertex shader — it names the `materials` the world is drawn with and the
  `enable_key` uniform its switch is pushed to, because a material has no visibility to hide —
  and it gets no pass and no rect of its own. A **texture** effect is that same wiring around a
  different subject: the same `materials`, the same `enable_key`, no pass and no rect either,
  but what it changes is what those materials *sample* — the block textures themselves — rather
  than where their vertices are, so unlike the vertex kind it moves nothing out of the boxes
  the chunks were culled against and has nothing to hand the culling code. A `world` effect is a
  pass over the world's own picture: it names a `shader` and gets a layer of its own exactly like
  a screen effect's,
  but that layer is drawn at the *world's* depth in the stack (a negative `z_index`), which puts
  it over the 3D world and under every other CanvasItem in the HUD. So it reads the frame with
  no HUD in it and what it writes is put back under the HUD, where a screen effect grades the
  finished screenful - and that is the whole of the difference between the two kinds on the
  overlay's side, because it is not a difference a shader can express: a shader is handed one
  frame and cannot know where in the stack it was drawn. Declaring the kind was what made Hand
  Drawn an entry rather than a page of menu code, and the menu needed no change that day. The
  registry names each one (`id`, `name`, `enabled`) and its `params` — `key` (the uniform it
  drives, so the shader's uniforms, the JSON and the saved config keys all carry the same name),
  `label`, `type` (`float` or `bool`), `default` and, for a float, `min`/`max`/`step` plus an
  optional `suffix`. The native `ShaderOverlay` (`src/godot_bindings/shader_overlay*.cpp`, at `HUD/ShaderOverlay` in Main.tscn) brings each entry up
  according to its kind. A screen entry gets a full-screen `ColorRect` and a `ShaderMaterial` of
  its own, in registry order, so a later entry samples a frame that already holds the earlier
  ones. A world entry gets the registry's own material *resources*, loaded rather than
  duplicated, because `load()` goes through the resource cache and hands back the very instances
  the renderer is drawing with — a copy would take the same uniform and draw exactly as before,
  which is a switch that appears to do nothing. Each param's default is then pushed to whichever
  of its target's materials declares it (the water's ripple is declared by the water material
  alone, which is why the overlay warns when a param is on *none* of them rather than on any),
  every material that declares `frame_size` is handed the frame its patterns are counted in
  (re-pushed on `size_changed`), and its switch is pushed as `enable_key` = 1 or 0 rather than
  hiding anything. The node owns the live state; `src/godot_bindings/settings_menu.cpp` owns the file, saving
  `<id>_enabled` and `<id>_<key>` under a `[shaders]` section of `user://settings.cfg` and
  giving the page's category a `FS-` share code holding the whole stack. The Shaders page is
  built from the registry and never hard-codes a knob, and it is a list of effects *grouped by
  kind*: one category per kind, in the order the registry's `kinds` list gives, under the name
  that list gives it (`Screen Shaders`, then `Vertex Shaders`, then `Texture Shaders`, then
  `World Shaders`, then `Colour Filters`, then `Camera Effects`), and a kind
  with nothing in it is not shown at all — so the next kind is a shader and a registry entry,
  and adding one changes no menu code. Effects that are different kinds of thing should not read
  as one list: one of them is a picture laid over the frame, the next is the world's own
  geometry moved, and the third is a picture of the world drawn under the HUD, and a player
  looking for the switch that curves the ground should not have to find it under a CRT's
  heading. Inside a category it is one row per effect, that row carrying the switch plus the
  square `settings_button.png` icon that opens the effect's own page, whose rows are that
  effect's uniforms and nothing else. The uniforms are not on the list page because one effect
  with a dozen knobs would bury the next effect below the fold, and the effect's page carries no
  switch because that is the same switch one page apart: turning an effect on is the list's job,
  where the row itself says whether it is on, and the page is the fine adjustment under it. A
  screen or world effect's rows are its own shader's uniforms and a vertex effect's are its
  materials', and the page does not know the difference. A page whose effect is off breathes its
  *title* instead — darker and back, slowly, at `TITLE_PULSE_HZ` — so a page of sliders that is
  changing nothing on screen says so without becoming a second switch; the menu's own `_process`
  does it (started and stopped with the menu), and the shot probe samples the title through a
  whole beat to pin both halves of it, because a still frame cannot show a pulse. Each row keeps
  the usual per-row undo reset, and one `syncs` list is shared by the list page and every
  per-shader page — which is exactly why it is a list — so the section's `syncs` callables pull
  every row on every one of them back in step after an imported code sets the state out of band.
  The export/import icons and their status line belong to the whole *stack* rather than to one
  category of it, because the code carries every shader: the icons ride on the first category
  that has any rows (and each heading's own reset-all still acts on its own rows), and the
  status line stays at the bottom of the page below all of them. `ShaderOverlay` sits in the HUD
  *below* `SettingsMenu` on purpose: the world and the gameplay HUD under it wear a screen
  effect, while every menu that opens over them stays readable (the crosshair and compass above
  it stay crisp — the reticle is not part of the picture). A world effect is drawn below *all*
  of it instead, so it wears the world and nothing else: the hotbar and the health bar are as
  crisp as the menu is, which is the difference between grading the ground and grading the
  screenful. A pass reads that frame through a copy of it, and Godot makes **one** copy per
  frame - at the first node that reads the screen, wherever that node is - which makes a stack
  of these passes exactly the thing the engine does not hand you: the second pass is given the
  frame as it stood *before* the first one drew, so it grades an older picture and writes it
  back over the screen, deleting the pass before it and every HUD item drawn in between. That is
  not a subtle failure; it is a missing hotbar. Hand Drawn's own copy made it visible the day a
  second pass existed to be deleted, because a world pass is the first node in the layer that
  reads the screen and therefore the pass the engine takes its one copy at. Each pass - screen
  or world - therefore carries its own `BackBufferCopy` immediately before it, at its own depth,
  so every pass reads the frame as drawn up to where it sits, any number of them stack, and the
  copy is hidden with the pass when the effect is off, which keeps an off effect free and keeps
  it from standing between the passes that are on.

### Hand Drawn

- **Hand Drawn** (`assets/shaders/anime.gdshader`) is
  the registry's first entry and the `world` kind's first member, and it stylises the world's
  own picture in three steps. The colours are *flattened*, not blurred: every pixel takes the
  average colour of whichever of four quadrant windows around it is flattest (Kuwahara, 1976),
  so a texture inside a surface is averaged away while the edge between two surfaces comes out
  *sharper* than it went in, because the quadrant that straddles an edge is the one the test
  throws away. The shading is *banded* into a few flats - the frame's own light rounded to
  `anime_bands` steps, softened over a third of a band so a step reads as light rather than as a
  contour, and blended in by `anime_shading` so how hard it lands is taste rather than a
  constant. That rounding is a division, and the first version of this pass divided by it: a
  pixel whose flat rounds to zero goes black and its neighbour a hair brighter jumps by two
  hundred percent, which is not banding but a contrast control wound up, and it turned every
  shadow in the frame into a blotch. The gain is therefore bounded to a third either way
  (`SHADE_GAIN`), which is what keeps a band a band. The shapes are *inked in* by a Sobel over
  the banded brightness rather than the raw one - the step map is the second reason the shading
  is stepped, since texture that stays inside a band draws no line, so the line lands where the
  shading had to jump and the flattening is what makes that the shape of a thing rather than the
  grain of it - with the ink multiplied in rather than painted over, so it darkens what is under
  it and keeps the colour of the shadow it is drawn along. The outlines are the *picture's*
  edges and not the world's geometry, which is the honest limit of a canvas pass: Godot's canvas
  built-ins expose no depth buffer, so a wall and a sky of the same brightness are one flat
  region here and two faces of one block meeting at an angle are one unless the lighting
  separates them. `frame_size` is pushed into this pass because `SCREEN_PIXEL_SIZE` is visible
  in `fragment()` and nowhere else, so a line one pixel wide has to be told what a pixel is.

### CRT Screen

- **CRT Screen** is the registry's fourth entry (`assets/shaders/crt.gdshader`), and one of the
  registry's two *screen* effects — the three before it are Hand Drawn, World Bend and the
  Horizon Curve, below, of which only the first draws anything at all, and it draws under the
  HUD rather than over the screenful — and it draws the picture on a tube rather than laying a
  tint over a sharp frame. The frame is not the picture: the set has its own coarse raster,
  square dots `picture_scale` screen pixels on a side (1 is the frame itself, 2 is 480 lines
  down a 960-pixel frame, 4 is 240, 8 is 120 — the count across follows the frame's shape, and
  the whole grid is derived from the *warped* position, so the raster bends with the glass
  instead of sliding under it). The raster is a *magnification* and deliberately not a count of
  lines: a count of lines re-derives a dot size that is almost never a whole number of screen
  pixels, and the averaging taps then land at a different place inside every dot, so what you
  see is the pattern of that difference — a blotchy lattice whose period is the dot size, which
  reads as a screen overlay rather than a raster. It was that, not taste, that made 180 lines
  look right at 720 and wrong at 960. Whole-pixel dots are clean at every value and every window
  size. Building the picture is then an *average*, not a sample: each dot is the mean of the
  frame under it — `picture_scale`² taps one screen pixel apart, which is an exact box (bilinear
  taps a pixel apart tile flat) and which at a three-pixel dot is exactly the nine taps a third
  of a dot apart this pass started with — plus four cheaper taps on each of the eight dots
  around it — because detail the picture cannot carry, sampled anyway, comes out as a stipple of
  what the frame happened to be doing at the tap positions rather than as a coarse picture. Each
  cell is then drawn by the beam as a soft Gaussian spot gathered over its 3×3 neighbourhood and
  **re-normalised**, so spreading the picture over its neighbours never dims it — which is why a
  one-frame-pixel checkerboard (the sharpest thing a frame can hold, and something no set can
  draw) comes back as the grey it was made of, while 4-frame-px blocks keep their plateaus and
  only their boundaries soften. The spot has a *floor* (`beam_softness` ≥ 0.15, clamped in the
  shader): a Gaussian narrow enough that every weight underflows still sums to zero, and a
  gather divided by zero is a black screen. The beam is off between the picture's lines, so the
  dark bands *are* the lines: a bar of light across the middle of each line with a soft edge,
  and the light the gaps take is paid back into the lines, so `scanline_depth` changes the shape
  of the picture instead of only dimming it. The guns' convergence is free — shifting the spot's
  weights sideways is what moving the picture under the beam does, so red and blue are the same
  gather with their weights shifted rather than a second set of samples. The phosphor grille is
  one triad per picture *cell*, `mask_pitch` picture pixels wide, with the three guns inside it:
  a triad a cell wide puts a pixel's whole colour inside that pixel, where a triad three cells
  wide puts one gun in each of three pixels, which is what turns a picture into confetti. Its
  light comes back through a gain, so switching the mask on colours the picture without dimming
  it. The halo is gathered out of those same nine cells rather than out of frame pixels — a
  handful of taps on a circle draws the circle into the picture wherever it crosses a gradient —
  and only what is over the phosphor threshold spills, so dark rock does not smear. A
  corner-weighted bend files the four corners round while all four edges still reach the bezel:
  how far a sample fell outside the frame is what draws the black case, feathered, so the fillet
  is the same shape as the warp that made it. Vignette + brightness/contrast/saturation + a
  rolling mains hum finish the glass and the picture. The defaults sit where real frames look
  right rather than where the arithmetic is tidiest: the pass is looked at over a frozen game
  frame by `probes/probe_crt_look.gd`, which renders the world once, freezes it, and draws
  every candidate pass over that same frame so a change can only be the shader. Pinned by
  `probes/probe_crt_unit.gd`, which measures the fillet, the band count/period/depth, the
  guns' pitch-apart stagger, the vignette falloff and the normalised gather on a flat field,
  then measures the *stretch* on a one-pixel checkerboard (detail collapses, average preserved)
  and on 4-frame-px blocks (plateaus kept), and prints a zoom of the frame at one character per
  pixel so the spots and the dark rows between them can be looked at rather than only counted —
  plus `probes/probe_shaders_shot.gd`, which opens the page in the real game, checks the
  registry against the layers and against the vertex effects' materials, the layering against
  the menu, that dragging a row reaches the uniform, that the frame really changes, and that the
  settings file and the `FS-` code round trip.

The stack is a native node since the port: `ShaderOverlay` (`src/godot_bindings/shader_overlay.cpp`,
`shader_overlay_layers.cpp` and `shader_overlay_process.cpp`), keeping the script's public API and
the `HUD/ShaderOverlay` node -- `Main.tscn` carries `type="ShaderOverlay"`. Measured with
`probes/probe_shader_overlay_cost.gd`, same scene and call count (2,000 calls x 5 rounds, headless,
the real registry's 11 effects / 7 pass layers): the script's step was **8.53 us min / 8.65 us
median** with the stack off and **11.71 / 11.75 us** with CRT, Phosphor and Camera Jitter on; the
native node reads **1.41-1.53 / 1.42-1.56 us** off and **3.13-3.38 / 3.16-3.38 us** on across seven
runs, **5.6-6.0x** and **3.5-3.7x** on the min. `probes/probe_shader_overlay.gd` holds the registry, the six
pass rects and their copies, the history pairs and their priming/swap, the material switches and
the camera write/restore; `probes/probe_shader_overlay_pixels.gd` reads a fixed 320x180 card back
through the `invert` pass and hashes the same bytes as the script did (off 3829449955, on
1643565604). The vertex effects' engine hand-off is `probes/probe_bend_cull.gd`'s: after the
port it reports 0 failures, about 2.967M primitives with the culling compensation on (2,966,906
and 2,966,912 in two runs) against 1,231,318 off, and D back to 1,231,318 when switched off again, so the native
walk still finds the engine and hands it every knob.

The choice of this file is recorded too: of the four named candidates the goblin, the viewmodel
and the dropped-items scripts are already native (`src/godot_bindings/goblin.cpp`,
`src/godot_bindings/viewmodel.cpp`, `src/godot_bindings/dropped_items.cpp`), and
the retired player-model script (2,412 lines, recorded 14.50/16.12 us) was not a one-file port
because `src/godot_bindings/goblin_model.cpp` extends it, overrides 16 methods, reads 16 base fields, and
scenes and probes attach the script by path. Its rig contract was repaired on this tree:
`rig_parts()` names the six parts, a frozen body's six clip parts are reset to the rest pose in
the same branch that deactivates its tree (the scripted hand and swing pivots stay where they were
written), and `probe_player_model`, `probe_player_anim`, `probe_held_pose`,
`probe_third_person_swing` and `probe_pose_semantics` are green. It was subsequently taken
anyway: the body is the native `PlayerModel` now, split across
`src/godot_bindings/player_model*.cpp`, with `goblin_model.cpp` extending it directly and
`assets/models/player_model.tscn` supplying the native root plus glb child. The other per-frame scripts measured 5.42/5.45 us
(hotbar, 5.43/5.61 in the first pass; since ported to 1.26-1.41 us) and 2.32/2.33 us (cloud layer,
since ported to 1.24-1.26 us). The largest self-contained per-frame script was the shader overlay
(745 lines, 8.53/11.71 us), so it was taken.

The side-by-side review, field by field: registry and layer order are the JSON's own order (an
`Array` and an insertion-ordered vector, never a hash); every scalar is a 64-bit float as GDScript's
`float` is (`double` here, read with `double()`, not rounded through `float()`; a `Vector2` stores 32-bit components in both), the
frame body is one `_process(delta)` per frame with the same delta; the vertex push is still
deferred to the end of the idle frame from the same places (`_ready`, `set_value`, and
`set_enabled` only when the effect has no rect - a material or camera effect, never a pass); and every early return is kept - an unknown id in `set_enabled`/`set_value`, an
empty or undeclared key in `push`, a shader or material that fails to load, a history that is
off or priming, a null camera (its write stays on the layer until a camera exists), and a zero
motion or strength (the restore still runs).

### Phosphor Trail

- **Phosphor Trail** (`assets/shaders/phosphor.gdshader`)
  is the registry's fifth entry and, with the two colour filters below, one of the *screen-ish*
  passes drawn over the screenful and it is the first effect to need something the engine does
  not hand a shader at all: the frame before the one it draws into. A reading pass is given a
  copy of the screen taken where it sits, so the only frame it can look at is its own, and
  `ShaderOverlay` makes up the difference by keeping a viewport whose whole content is the
  main viewport's own texture — the screen as it stood one render ago — and handing it to any
  pass whose shader declares `previous_frame`; that name is the whole contract, and a pass
  declaring it is a function of two pictures instead of one. What the second picture holds is
  the *screen* the last frame ended with, this node's own passes and the HUD over them included,
  which is why a phosphor trail trails what was visible rather than what the world was doing.
  The effect is one line — the frame is the *brighter* of what is on the screen and what the
  phosphor still holds — and that line is the whole of why it stacks: brightness can only be
  added and never accumulated, so nothing runs away, and a scene standing still comes out
  bit-for-bit itself. The held picture is aged before it is compared. It is decayed by
  `phosphor_retention`, so a ghost one frame old is a little dimmer, two frames old dimmer
  again, and a fast turn reads as a length rather than as a double exposure. It is gathered over
  a disc of its own pixels (`phosphor_spread`), so the ghost of a moving object is light rather
  than a copy of it — and because it is gathered again every frame, the old ghosts are the soft
  ones, which is the trail diffusing with age the way light in glass does. It is held longer
  where it was brighter (`phosphor_bright_hold`): a real tube keeps a bright spot for longer
  than a dim one, which is the retention taken to a power that falls with the pixel's own
  brightness rather than a flat per-frame multiply. And it is gated by `phosphor_floor`, so a
  pixel that was too dark to light the phosphor keeps nothing of itself and a cave or a night
  does not smear into a fog of its own noise. The knobs are named for what they do: Retention is
  how long the after-image lives, Burn Threshold what a pixel had to be to leave one, Glow
  Spread how far the ghost diffuses in one frame, and Bright Holds Longer whether the aging has
  that preference at all. The history is a *pair* of viewports that trade places every frame —
  one captures the frame being drawn while the other stands still holding the frame before —
  because a capture taken this frame holds this frame, and what the pass needs is the one before
  it; the capture is taken after the pass rather than before it for the same reason a trail is a
  trail, since what has to be aged is the after-image the pass itself drew a moment ago, and a
  history without the pass's own picture in it decays to nothing in two frames instead of
  building up. Switching it on starts the trail from the frame it was switched on in rather than
  from whatever was on screen the last time it was on, because a pass with a history is handed a
  blank for its first frame and nothing else; switching it off stops and blanks that history, so
  an after-image that is off is a hidden rect and nothing else. A pass is a full-rect child of
  this node, so the node's own rect is set from the viewport rather than left to its anchors — a
  zero-sized overlay is a whole stack of zero-sized passes, drawing nothing, with no error to
  say so. **Invert Colours** (`assets/shaders/invert.gdshader`) and **Sepia**
  (`assets/shaders/sepia.gdshader`) are the registry's sixth and seventh entries and the first two of
  the `filter` kind, a heading of their own. A filter is a screen pass under
  another name — the overlay builds it exactly as it builds a screen effect, so it stacks like
  any other pass — and the kind exists only because of where a player goes looking: a pass whose
  whole job is grading the picture's colours is not the kind of thing to hunt for under a CRT's
  heading. The two are written as plainly as a pass can be, one read of the frame and one write
  with no history and nothing measured in pixels, which is the other half of why they need no
  code: there is no `frame_size` to push and no `previous_frame` to build. The invert mixes the
  frame with its own negative by `invert_amount`, so a partial invert is a wash rather than a
  half-negative, and the sepia mixes the frame with the classic per-channel sepia transform by
  `sepia_amount` — three dot products written out rather than a mat3, then lifted off its own
  grey (`TONE_CHROMA`) because the raw matrix's rows sit close together and grade a bright frame
  to washed tan rather than brown. **Camera Jitter** (`camera` kind, no shader) is the
  registry's eighth entry and the first effect that is not a picture at all: it moves the
  *camera*, which no shader can do — a shader is handed a frame after the eye has seen it, and
  moving the picture after the fact is not moving the eye, which would not move what the frustum
  chose but only smear it. So there is no shader, no rect and no materials: the overlay runs it
  itself in `_process` (`_process_camera_effect`, the motion read out of its own function),
  writing the movement where the engine reads it — the current `Camera3D`'s own
  `h_offset`/`v_offset`, which displace the eye in view space without touching where it looks,
  so nothing that steers the camera (mouse look, head-bob, the frustum) needs to know this is
  here. The movement is a *rattle* and deliberately not a shake: a fresh pair of −1..1 offsets
  rolled every `camera_jitter_rate` of a second and *held* until the next roll (a re-roll every
  frame is noise, not a jitter), scaled by `camera_jitter_strength` metres and eased in over two
  or three frames so it does not tick like a metronome. The write is additive and only what the
  effect itself wrote is taken back off before the next write (`_camera_restore`), so a value
  the player's own controls wrote between frames survives, and an effect switched off — or
  enabled with its strength at zero — leaves the camera exactly as it found it; the driver is
  built for more camera effects than the one it has, so the next one is a motion function and a
  registry entry.

### World Bend

- **World Bend** (`assets/shaders/world_bend.gdshaderinc`) is the registry's second
  entry and one of its two vertex effects, and it does not draw anything: it moves the vertices
  the world is made of, so the ground curves up and away from the player and the whole far field
  closes into a disc around them. The include is shared by the two materials the world is made
  of — `assets/shaders/voxel_shader.gdshader` for all chunk terrain and
  `assets/shaders/voxel_shader_water.gdshader` for water, lava and acid — and it is a *pure function of
  a vertex's world position*, which is the whole reason the two can be bent at all: the vertices
  a mesh edge shares with its neighbour's edge are moved by the same function to the same place,
  so bent ground and bent water still meet and a shoreline cannot open up. The bend is measured
  from the *camera's* own position rather than the world's origin. The horizontal distance from
  the eye is mixed with that same distance wrapped onto a cylinder of `world_bend_radius`
  (`atan(distance/radius) * radius`), so a vertex a hundred blocks out is drawn at ninety-odd
  and an endless world folds into a disc of radius (π/2)·radius in front of the player, with the
  horizon a circle rather than a line. The mix is a convex one, which is what makes `world_bend`
  an amount: it scales the bend between none of it and all of it while keeping the map monotone,
  so two vertices at different distances can never trade places — a map that turns around gives
  the same piece of ground away twice, which is a crease and not a bend. The same pull is
  applied to both horizontal axes at once, by scaling the pair, rather than to x and z one at a
  time, so the bend closes the ground in towards the camera's *vertical axis* and looks the same
  whichever way the player is facing; a marker sixty blocks to one side is pulled 2.6 blocks
  inward on x and 4.3 on z, measured. The lift is
  `world_bend * world_bend_rise * radius * (1 - 1/sqrt(1 + ratio²))`: distance squared over the
  radius at first — the shape of a sheet pinned at the player's feet and lifted at its far edge
  — levelling off at `rise * radius` rather than running away. A lift that never levels off is
  what the tangent of the wrapped distance gives, and a vertex sent to infinity is not a fold
  but a broken frame; at the default 256-block radius the cap is 256 blocks of sky, which is
  more than any camera can see over. The radius is the ballast of the whole effect: the amount
  of the bend, the distance it is measured against and the height it tops out at are all one
  number, so no setting can be tuned into something unrenderable. Two things it deliberately is
  not. It is **not a projection** — the geometry moves before the camera's own matrices run, so
  walking and looking up and down go on working on a world whose vertices have moved. But the
  engine's culling does **not** simply go on working, and that is the one part of this that is
  not a shader: a vertex shader runs *after* the engine has decided what to draw, so every chunk
  is culled against a box that describes where it *was*, and the bend pulls ground into view
  that the frustum has already thrown away — looking down at a bent world, the ring of ground
  the effect exists to show is the ring that is missing. `src/core/world_cull.hpp` is the
  include's arithmetic a second time, on the CPU, answering the one question culling has to ask
  — how far can the bend move a point of a box this big, this far away — and
  `src/mesh/mesh_manager.cpp` grows every resident chunk's cull box (and every far
  region's) by that much: inward by the pull in x and z, because the mix can only ever shrink a
  distance, and upward only for the lift, because the lift is never negative. The bound is the
  box's *far corner*, evaluated once: a point's distance from the camera's vertical axis is
  largest at the corner where |dx| and |dz| are each largest, which is the same corner, and both
  of the bend's terms increase with that distance. It is a bound and not a fit, deliberately — a
  box grown by too much costs a few extra draws, and a box grown by too little is a hole in the
  world. The boxes are a function of where the *camera* is, so they are refreshed per whole
  block of camera movement with two blocks of slack already in them, which is exact rather than
  merely usually right, costs a standing player nothing but a length comparison, and writes an
  instance's box only when its margin has really moved; switching the bend off hands the mesh's
  own boxes back, so a player who never turns the effect on pays nothing for it. That last part
  was not true when it was written: what the refresh remembered about an instance was the box's
  own *position* change, which is negative whenever the box is grown — the bend pushes the
  corner out to one side — so the test for "has this box really moved?" was never once satisfied
  while an effect was on and every resident chunk was rewritten on every block of camera
  movement. The Horizon Curve's own bound needed the same bookkeeping, and the test written for
  it asked the margin to be a growth: it is a magnitude now (sideways, and taller), both
  components are zero exactly when the box is the mesh's own, and the skip fires.
  `ShaderOverlay` is what tells the engine as well as the material — the same switch and the
  same knobs, one set per effect, named after the effect's id (`set_world_bend`,
  `set_world_horizon`) and listed in the overlay rather than in the registry, because the
  registry is what the menu offers and the water's ripple is a knob the menu offers and the
  culling has no use for — and it finds the engine by walking outwards for the first node that
  can take *every* vertex effect the registry declares rather than by a path, because the path
  it used to use pointed at the HUD's own child, which is not where the engine is, and the only
  symptom was that the culling silently never got better. Pinned by
  `probes/probe_bend_cull.gd`, which measures what the *renderer* did rather than where the
  geometry went: with the bend on and the engine not told the frame's primitives are unchanged
  to the last one — the bug stated exactly — and with the overlay's hand-off intact the same
  camera draws 3,263,096 primitives in 320 draw calls against 1,452,116 in 87, a quarter again
  of geometry and 8.3% of the frame's pixels, with the bend switched off returning the renderer
  to exactly what it started with. `probes/probe_bend_handoff.gd` answers the wiring on its
  own, in seconds and without a world to stream, and `tests/test_world_bend.cpp` proves the
  property underneath all of it: the grown box contains the bent image of every corner of every
  box, over a spread of cameras, radii, amounts and box placements (30k+ assertions), so the
  compensation is a containment rather than a guess. And it is **not collision**: collision,
  block reach and the block you are mining stay exactly where they are, so ground past a few
  dozen blocks is drawn somewhere other than where it is, and the difference is under a block at
  the distances a player actually builds and mines at. That is why this can be a look rather
  than a lie, and it is also why the *near* field is the part that has to be exact: the ground
  lifts 2.1 blocks at 40 blocks out, 8.2 at 80, 22 at 140 and 43 at 220, which is the whole of
  the effect. The water alone declares `world_bend_sway` and passes it to the include — a wave
  rolling up the sheet off the include's own clock, its phase shifted by height so it reads as
  the surface moving rather than as the whole lake sliding — while the terrain passes a literal
  0, because a world whose *ground* ripples is a different effect with a different name. The
  held item, the block-break overlay, particles and the third-person body are separate meshes
  and are deliberately not bent: they are all within a few blocks of the eye, where this
  function is the identity to within a hundredth of a block. Pinned by
  `probes/probe_bend_geo.gd`, which is the probe for a thing that cannot be seen in the
  frame's own pixels: it stands one marker at a time on the ground at 40, 80, 140 and 220 blocks
  — sized in proportion to its distance so its size on screen never changes — draws the two
  *real* materials on it and a marker that calls the include exactly as they do, and compares
  the measured centroid of the pixels it covers against the include's own arithmetic re-run in
  GDScript. With the bend off the marker lands within 0.54 px of the camera's own unprojection,
  which is the reading being sound before anything is claimed; with it on, within 0.90 px of the
  prediction at every distance; and `assets/materials/voxel_material.tres` and
  `assets/materials/voxel_material_water.tres` both land on the marker's own pixels to 0.00 px, with
  identical pixel counts — the terrain and the water bend by the same amount at the same place,
  which is what a welded shoreline is. It also measures the switch (0.00 px back), the amount
  (nothing at 0, 128 px of move at 1), the radius (91 px at 128 against 51 at 512) and the
  water's ripple (0.00 px of drift at 0, 11 px of wander at the top of its slider).
  `probe_shaders_shot.gd` adds the live world's own version: the bend moves 27% of pixels, 0.032
  across the far field and 0.002 along the ground underfoot — the band a player is standing on
  is the one band that does not move — and the two effects stack, so the tube scans a bent world
  rather than bending a picture of a set.

### Horizon Curve

- **Horizon Curve**
  (`assets/shaders/world_horizon.gdshaderinc`) is the registry's third entry and the other vertex
  effect, and it is the opposite idea to the bend: nothing closes in and nothing climbs, and the
  ground a long way off is drawn a long way *down*, so a plain curves away from the player
  instead of running flat to the edge of the loaded world and the horizon becomes the place
  where the ground has fallen too far to be seen over. The geometry is the Earth's own: a sphere
  of `world_horizon_radius` touches the ground at the player's feet and the flat world is the
  plane tangent to it there, so a point a horizontal distance d out is drawn
  `radius * (1 - cos(atan(d/radius)))` below that plane — distance squared over twice the radius
  at first, and never past the radius however far away the point is — which written with
  `inversesqrt` is the same expression the bend's *lift* uses with the opposite sign, so the two
  effects are one piece of geometry a quarter turn apart. Only y moves, and that is the whole of
  why it is safe to draw: wrapping the world onto the sphere for real would also pull it in by
  `d³/(6·radius²)`, five blocks at a thousand blocks out against two hundred-odd of drop, and
  leaving that third-order term out keeps every vertical edge vertical, every distance measured
  on the ground the distance it was, and — because the drop is a continuous function of a
  vertex's world position, and the terrain and the water are both drawn through it — every
  shared edge welded, which is what keeps a shoreline from opening up as the far field sinks. It
  is included beside the bend by the same two materials and applied after it, and each effect is
  measured from where a vertex really *is* rather than from where the other one put it, so the
  two are independent and either looks the same whether or not the other is switched on. It has
  one knob and not two, deliberately: the drop goes as the square of the distance over twice the
  radius, so an "amount" of a half would be very nearly the same picture as a doubled radius,
  and a slider that does what another slider does is a slider that makes the menu worse — the
  registry offers the planet's radius in blocks, 1,000 to 32,000, defaulting to 1,500, which
  draws the far edge of the view (1,024 blocks out) 261 blocks lower than flat, the ground 512
  blocks out 80 blocks lower and the ground 128 blocks out five. The band a player builds and
  mines in is the part that does not move (0.34 blocks at 32 blocks out, under a block out to
  40), so this is a look rather than a lie for exactly the reasons the bend is. It is culled by
  the same code as the bend and in the same place: `src/core/world_cull.hpp` holds a bound for
  each effect — `world_horizon_sag` is the drop at the box's far corner, where the distance from
  the camera's vertical axis and the drop with it are largest, and the curve's bound is the
  simpler of the two because it only ever moves a box's *bottom* — and `world_cull_aabb` applies
  the bend's box and then the curve's rather than merging them, which is exact and not merely
  tidy: each effect moves a point by an amount that is a function of where the point really is,
  so the box the bend's margin produced, lowered by the sag at the *original* box's far corner,
  contains everything the pair of them can do to it. Its own sensitivity to the camera is less
  than the bend's, too: the drop's largest derivative with respect to a point's distance is
  0.385 blocks per block whatever the radius, against the bend's 1.8, so a refresh per block of
  camera movement is if anything more exactly right here. Pinned by
  `tests/test_world_horizon.cpp`: the grown box contains the sunk image of a 5×5×5 grid through
  every box, over a spread of cameras, radii (the slider's floor, its ceiling, two in between
  and the curve switched off) and placements; the growth is downward and nothing else, the plan
  and the top of the box being the mesh's own to the last bit; the one box holds both effects at
  once; and the growth a box is remembered by moves whenever the box does — the property whose
  absence was the culling bug above. Measured on the GPU by `probes/probe_horizon_geo.gd`,
  the horizon's own version of the bend's marker probe: one marker at a time at 40, 160, 400 and
  800 blocks, plus a horizontal plate spanning 150 to 700 blocks whose predicted centroid is
  area-weighted cell by cell because a tilted surface's projection is not affine, and with the
  curve off the marker's pixels land on the camera's own unprojection of its centre before
  anything is claimed. `probes/probe_bend_compile.gd` now checks both includes on all four
  shaders that consume them (the terrain, the water and a marker per effect) and both registry
  entries param by param, since an effect whose switch or knob is renamed in one place and not
  the other is an effect that draws nothing when it is turned on. And unlike the bend, which has
  to be judged by where the world's vertices go, this one is visible in the frame itself:
  `probe_shaders_shot.gd` and the eye both see a plain curve away.

### Film Grain

- **Film Grain** (`assets/shaders/grain.gdshader`) is the registry's tenth entry, its third *screen*
  pass, and the last thing put on the picture: the tube, the trail and the two colour filters
  are all under it, so what it grains is the picture as the rest of the stack left it. It is
  deliberately the plainest pass in the file — one read of the frame and one write, with no
  history and nothing measured against the frame — so the whole of the effect is where its
  pattern comes from. The
  pattern is a hash of the *cell* a fragment falls in, a cell being `grain_size` screen pixels
  square by default one, so a cell is a pixel — measured on the frame's own pixel grid through
  `frame_size` rather than as a fraction of it, for the reason the CRT's raster is: a pattern
  defined as a fraction of the frame is a different grain at every window size. `grain_strength`
  is how far a cell is pushed from its own colour, and the delta goes to all three channels at
  once, because static is grey — a grain that moved the channels apart would colour the picture.
  The grain is *static* by default, which is exactly what it sounds like: the hash is a function
  of the cell's index, so the pattern is nailed to the screen and the world moves under it. With
  **Animated** on, the frame's own *step* is hashed in beside the cell — `floor(TIME * 24)` and
  not the clock, so the grain is held for a few frames and re-rolled at a fixed rate instead of
  once per frame, which would make the effect a different thing at 30 fps than at 144 and would
  show the frame rate rather than grain; 24 a second is what film grain is re-rolled at, and it
  is the same reason Camera Jitter holds its own steps. Alpha is forced opaque like the sepia's,
  because a transparent frame in the stack must not punch a hole through the grain instead of
  being grained.

### Noisy Blocks

- **Noisy Blocks** (`assets/shaders/block_noise.gdshaderinc`) is the registry's ninth entry and the
  `texture` kind's first member, and its subject is neither the frame nor a vertex but the
  *atlas*: the makers' own grain, 0 to 100, over every block in the world at once and live as
  the slider is dragged. Nothing is repainted to do it. The makers' sliders are a CPU repaint of
  one texture each (`SkinPixels.apply_gray_noise` over a fixed per-texel random field, with a
  clean base kept so the slider can undo itself), and a live version of that over the *atlas*
  would be a texture upload per slider tick, because the atlas is shared by every block there
  is. So the same grain is added where the world samples it: both of the world's materials
  `#include` this file and add its delta to the texel the fragment stage has just read, before
  any light touches it, which is what makes the grain part of the block rather than a wash over
  it. It is monochromatic like the makers' — one delta on all three channels — and its scale is
  the makers' own 0..100 with the makers' own `MAX_GRAIN` as the ceiling, 0.35 of full brightness
  (`BlockManager`), so Noise 100 in the world is the texture the block maker's
  preview showed. The grain is a hash of the *texel*, per atlas layer: a 16×16 face is a field
  of 256 of them, and up close one texel is many screen pixels wide, so the grain is a patch of
  colour per texel, which is exactly what the makers' noise map is. Further out it is the other
  way round — one texel covering less than a screen pixel — and a field sampled finer than its
  own cells is an aliasing pattern that crawls with the camera, so the grain is faded out over
  that footprint with `fwidth` — full where a texel is a pixel or wider, gone by the time a
  texel has shrunk to half of one. Where it fades the atlas is being mip-filtered to a flat
  average anyway, and grain over an average is not this grain. The water
  passes its *flowed* coordinate, so a flowing surface carries its grain along with its texture,
  and both materials share the one field, so a shoreline is one grain and not two. It drives its
  materials exactly as the vertex effects do — `build_material_effect` in
  `src/godot_bindings/shader_overlay_layers.cpp` builds both kinds, `materials` + `enable_key` and no layer — and that is the whole of what the
  `texture` kind is: the same wiring around a subject that is neither a frame nor a vertex. What
  it does not reach is the held item's own mesh and the inventory's block icons, which read a
  block's texture directly rather than through the world's materials: this is the world's grain,
  not the picture's.

  ### Screen Blur

  - **Screen Blur** (`assets/shaders/blur.gdshader`, `assets/shaders/blur_downsample.gdshader`) is
    the registry's eleventh entry and its fourth *screen* pass, and the only effect in the file
    built to be pressed on and off mid-play: `N` toggles it (the native `ShaderOverlay`'s
    `_unhandled_input`, in `src/godot_bindings/shader_overlay.cpp`, which also installs the chain), which
    calls the registry's own `set_enabled`, so the Shaders
    page's row and the saved `blur_enabled` follow the key rather than a private blur state
    existing beside them. Opening the inventory turns the same entry on at Strength 0.6 and Offset
    1.4 and puts back the state it found when the screen closes. It starts only while the screen
    is actually open - a plain HUD show from the title menu must not blur the world - and any hide
    ends it, including one that does not go through the toggle (the title menu, the chat tools),
    because the screen it was opened for is gone. While it is up, the native `BlurChain`
    (`set_under_hud`) drops the six blur passes and their copies to the world pass's own
    depth, so the copies capture the world without the HUD art and the inventory, hotbar
    and every other panel stay crisp over it; closing puts them back on their layer. A
    35% black scrim (`InventoryDim`, a HUD sibling inserted immediately before the
    inventory) goes up with the screen, so the hotbar, the bars and the blurred world
    darken under it while the panel keeps its own colour. Over that scrim, 
    `InventoryVignette` (`assets/shaders/inventory_vignette.gdshader`) starts the fade
    at 62% of the half-extent and reaches a low 30% black at the edge - a radial alpha
    falloff on a plain `ColorRect`, so it needs no screen texture or `BackBufferCopy`.
    Behind the panel itself, `InventoryShadow` (`inventory_shadow.gdshader`) is a
    full-screen pass that takes the panel's pixel rect and draws a 34% black halo
    falling off over 10 units (biased 2 units down), so the art's hard black border
    separates from the smooth background; it is drawn above the scrim and vignette
    and beneath the panel. The black field in the art holds a live `PreviewViewport`:
    an isolated `World3D` with two directional lights, a frozen `PlayerModel` and an
    orthographic, straight-on camera in front of it, drawn at the field's rect under
    the slots (a child `TextureRect` would draw over a dragged stack). The framing is
    the vanilla screen's read of the character - no perspective, the whole body fitted
    by the field's width and drawn at about 86% of that fit, vertically centred in the
    field so the margins above the head and under the feet match. The body
    turns toward the cursor with the screen's own
    atan-by-40-units, 20-degree swing; the head turns twice as far and pitches with the
    vertical offset, re-applied every frame after the native body's rest write (which
    would otherwise erase it). It renders only while the screen is open and its size
    follows the GUI scale. It is a
    **dual-Kawase** blur: three 5-tap downsample passes (centre 4,
    four diagonals 1 each, over 8) at pyramid offsets x1, x2 and x4, then three 8-tap upsample
    passes (four cardinals at twice the offset, 1 each; four diagonals at the offset, 2 each; over
    12) at x4, x2 and x1. That pair is the modern engine staple because a standard single-pass
    Kawase ring leaves a slight cross-hatch on a voxel edge at low tap counts, while the pyramid's
    kernels come out gaussian-smooth for the same handful of taps. `blur_radius` is the reference
    offset (default 1.8 px) and the taps sit at half a screen pixel times it, level by level.

    The registry's entry is the chain's last upsample; the five passes in front of it are added by
    the native `BlurChain` (`src/godot_bindings/blur_chain.cpp`), a child node the overlay installs
    once its own `_ready` has built the stack. The registry is still one row and one switch, which is the whole point:
    one switch whose effect needs six rects is still one effect, and the menu, the saved state and
    the N key never learn there are six. The chain is full-frame rather than half-resolution: a
    CanvasItem screen texture is the only copy of the frame a pass can read, and it cannot be
    sampled into a half-resolution target, so the half-resolution pyramid's reach is carried in
    the offsets rather than in the render targets. Each pass owns the same rect + copy pair the
    native screen passes use, inserted immediately before the registry's pass in draw order, so
    every pass sees the frame as drawn up to where it sits.

    The chain is a pure blur: every pass writes its kernel in full rather than mixing a little of
    it into a sharper frame. Mixing at every pass would leave each earlier, narrower level visible
    under the wider ones - faint echoes of the x1, x2 and x4 outlines around a high-contrast voxel
    edge - because the frame each pass blends into still holds the sharp picture the last one did
    not remove. `blur_amount` is therefore the reach: 0 leaves the frame untouched (every tap
    lands on its own texel), 0.2 is half the reference offset, and 1 is two and a half times it. The default keeps the world readable, which is the whole of the effect at the
    setting it ships with. Alpha is forced opaque like the other screen passes.
    Pinned by `probes/probe_blur.gd`, which builds the scene's scripted overlay over a hard edge
    and checks the chain's order, copies, kernels, strength and rendered pixels;
    `probes/probe_shader_overlay.gd` still pins the registry's own pass and every other effect.

## Where a mesh rebuild's time goes, and the lock it waits on

The rebuild is the main thread's half of meshing: check the chunk's versions, take the
neighbour pointers, then either queue a build or decide nothing changed. It averages
0.0094 ms, so it is not where a frame goes -- but the flight trace has frames of 60 to
100 ms, and `[slow-rebuild]` (any rebuild over 0.5 ms, printing its coordinates, its
neighbours, its path and every stage over 0.05 ms) says what they are.

Measured over 3,000 flying frames at rd 32 on 15 workers, 155 rebuilds crossed 0.5 ms.
In every one of them the rebuild's total was `lookup` to a hundredth of a millisecond,
and `lookup` is seven chunk-map reads -- the centre and its six face neighbours. Split by
the shard-wait telemetry that `lock_shared_timed` already keeps (`shard_wait` in
`core/shard_lock.hpp`, attributed per writer kind):

- **96% of the lookup time was measured shard wait**: 624 ms of 650 ms across the 155
  rebuilds, from 146 separate waiting acquisitions. The map finds themselves are free.
- **98 of the 155 named `keys-exclusive`** as the writer, and every multi-millisecond one
  did: the worst is 25.2 ms in a single wait, on a chunk whose path then came back
  `clean`, i.e. a rebuild that waited 25 ms and built nothing. `insert` accounts for 6,
  `erase` for none. So the writer is an exclusive neighbourhood band -- the sky-light
  pass a newly installed chunk runs, or the fluid drain -- not the streaming install.
- **A reader cannot get in front of it.** Windows SRW admits no new reader once a writer
  is queued, so one light pass blocks every mesh lookup on those shards until it releases.

Two changes were tried. The one kept: `ChunkMap::lock_neighborhood` takes the centre and
its six neighbours as one band and probes them with the `_fast` accessors, one acquisition
where there used to be two (the centre, then `get_neighbors`' own band over the other six).
Shards are per column, so that is five shards and the two `y` probes share the centre's.
It is the structure AGENTS.md asks for and it removes a redundant acquisition, but it
**measured no improvement**: interleaved A/B against the previous binary, 1,200 flying
frames a run, three pairs -- 7.26 ms mean before and 7.13 after, 39 and 41 of 3,600 frames
over 33.3 ms. Those runs' own spread (5.0 to 8.7 ms) is wider than the difference, so the
honest reading is "no change", which is also what the accounting predicts: the wait is one
acquisition of the writer's, not the count of them.

The one reverted: taking the band with `try_lock_shared` and re-queueing the chunk for the
next frame instead of waiting. It fires (29 to 49 rebuilds a run), it removes the waits, and
it measured **worse** -- 6.0 ms mean against 5.3, and 25 of 3,600 frames over 33.3 ms
against 20 -- because a deferred rebuild costs another queue pass and another frame's
budget. The main thread does not get the frame back that way.

### The hold is short; the wait is queueing

The obvious next guess was that the band is held for a long time, so the hold was measured
too: `shard_hold` in `core/shard_lock.hpp` times each exclusive section from the moment its
last shard is taken to the moment the lock dies, split by the work that took it, and
`ExclusiveShardLock` now carries the kind so the mark outlives the acquiring function. V1
prints the drained tally next to its run summary and the game's perf report prints it next
to the shard contention block.

3,000 flying frames, per roughly one-second interval:

```
[v1] [lock-holds] keys-exclusive: 150 holds, 8.232 ms total, 0.780 ms max;
```

So a `keys-exclusive` band is held **0.78 ms at the very worst**, 8 ms of every second in
total -- under 1% of wall time -- while a mesh rebuild in the same run waited **23 ms** to
take one. The section is not the problem, and shortening it would buy nothing.

The wait is queueing, and the shape is a convoy: fifteen workers hold shared bands over
their 27-key region for a whole build (`MeshBuildTask::execute`), a light pass queues
behind one, and Windows SRW then refuses every new reader -- including the main thread's
rebuild -- until the queued writer gets in. The reader's 23 ms is the writer's own wait
for the workers, seen from the other side. That points the fix at the *worker's* shared
hold (take it, copy what the build needs, release it) rather than at the light pass or at
the reader.

One gap in the tallies: `insert` and `erase` take their shard through `lock_excl_timed`,
which times the wait and not the hold, so their hold figures read 0. That is the path
being untimed, not the section being short.

### Where the wait lands, and whether the frame feels it

The game runs the same code and the same pool, so its own flight was logged the same way:
the 20 s probe against the release extension, stderr kept. Over 1,690 frames and 640 blocks
it printed **no** `[slow-rebuild]` line at all, where V1's 4,200-frame flight printed 201
(166 of them `keys-exclusive`, the worst 28.1 ms). Same rebuild, same queue, same 15
workers, and the main thread only blocks in one of them.

The likeliest reading is the one that says the wait is real in both but only costs a frame
in one: the game's frame is dominated by its own render work and its queue gets drained in
the quiet part of it, while V1's frame visits the queue while the workers are still holding
their bands. That is a hypothesis with no measurement behind it yet -- what would test it is
a timestamp per rebuild against the frame's start, in both engines.

None of this can be settled on this desktop today, and that is measured rather than felt:
`7a3a0b7c`, which predates all of the work above, fails the settle probe with a 208.97 ms
worst frame (it never settles), where the same probe and the same machine gave 3.1 ms mean
and 4-5 ms worst frames when the baseline was taken. An old build cannot be slow because of
new locking code, so the desktop is the variable: every frame-time figure measured across
this window, including the A/B pair that showed no change, is noise-bound and wants
re-taking with the machine quiet before anything is concluded from the tail.
