# Far-field LOD: removed

Status: **removed.** The seed-grid far mode — `src/lod/`, the `Far Mode` settings
rows, the `lod_grid` shader and material, the presenter seam, the V1 pipeline and
its probes — was deleted. What remains is the voxel-tier LOD (the meshing stride
and far regions in `src/mesh/`), which was always the default and is unaffected.

## Why it went

The mode answered "draw the geometry the world seed implies beyond the render
distance" by resampling worldgen per tile and merging the result into cluster
meshes. It worked — the sampler, the blend lattice and the column-box mesher all
landed and measured well — but the seam kept costing more than the picture was
worth: level-boundary conformity, skirt occlusion, biome blending, merge
budgets, the voxel/far fade band, edit awareness and a tile cache were all still
open, and at horizon distance the per-block detail they preserved was
subpixel. The honest call was that a horizon that merely *looks like* the world
is not worth a second terrain system to keep correct.

## Where the record lives

The design, the measurements and the run log are in git history (`git log --
docs/lod-modes.md`) and in [v1-runs.md](archive/v1-runs.md), which keeps the per-run
numbers as history. [engineering-record.md](engineering-record.md) notes the
removal.
