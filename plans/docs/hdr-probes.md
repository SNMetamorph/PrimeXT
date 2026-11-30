# HDR light probes

HDR probes illuminate **non-`env_static` studio models** using world-space SH9
radiance. They are independent of legacy ambient cubes and of the HDR lightmap
payload. Old maps keep their existing lighting path. `env_static` retains its
vertex/surface lighting; this feature does not change that format.

## Baking and deployment

Build the project yourself from the appropriate toolchain environment, then run
the map pipeline with the updated `pxrad`. The agent does not run project builds
(see `AGENTS.md`). For example, after CSG/BSP/VIS:

```text
pxrad -hdr -hdrprobe-minstep 32 -hdrprobe-maxstep 128 -hdrprobe-rays 256 map.bsp
```

`-hdr` now writes both `HLMP` and `HPRB`. Options:

| Option | Default | Meaning |
|---|---:|---|
| `-nohdrprobes` | off | Keep HDR lightmaps but omit HDR probes |
| `-hdrprobe-minstep` | 32 | Target finest probe spacing in engine units; minimum 4 |
| `-hdrprobe-maxstep` | 128 | Coarsest spacing; at least minstep, at most 4096 |
| `-hdrprobe-rays` | 256 | Spherical radiance samples per probe, 64–4096 |
| `-hdrprobe-budget` | 32768 | Maximum probes, up to 131072 |
| `-hdrprobe-error` | 0.15 | Relative pilot SH error for refinement, 0.01–1 |

The existing `-lightprobesamples` and `-lightprobeepsilon` still control **LDR**
ambient cubes only. The visibility bake uses five rays per angular bin,
independently of the radiance ray count. Probe budgeting happens while building
the grid, not after unbounded refinement. The compiler first establishes coarse
coverage at `maxstep`, then spends remaining capacity on geometry and lighting
refinement. Reservations count actual valid placements, including all required
2:1 balancing splits. An over-budget refinement is rolled back atomically;
coarser probes remain and a warning reports the unmet quality target. This is
not truncation of the probe array or removal of arbitrary regions.

If even the **coarsest coverage** exceeds the budget, compilation still fails,
but reports its required valid-probe count and suggests increasing
`-hdrprobe-maxstep` or `-hdrprobe-budget`. `minstep` is a refinement target, not a
promise that every surface can reach that spacing within a finite budget.

A full rebake removes stale `HPRB`, including when `-hdr` is omitted or probes
are disabled. `-onlylights` preserves existing baked data. GoldSrc compatibility
does not write `HPRB`. Unrelated PXED chunks are preserved.

Deploy the updated **client DLL, GLSL, and newly baked BSP** together. Unlike the
previous shader-only fixes, probes require a rebake to exist. Enable `gl_hdr`.

## Representation and units

Each style/category stores nine signed RGB FP32 coefficients of incoming
radiance. Basis order is:

```text
00, 1-1(y), 10(z), 11(x), 2-2(xy), 2-1(yz), 20(3z²-1), 21(xz), 22(x²-y²)
```

The real orthonormal basis is defined in `common/spherical_harmonics.h` and
mirrored in `game_dir/glsl/hdr_probes.h`. Directions point from the sample
towards the source. Irradiance evaluation applies cosine convolution once:
`pi`, `2*pi/3`, `pi/4` for bands 0, 1, 2. Only the reconstructed irradiance is
clamped nonnegative; coefficients remain signed and are not capped at 65504.
Diffuse rendering applies albedo/pi, including the non-BRDF studio path.

The baker samples float face lighting before LDR output quantization, multiplied
by surface reflectivity and divided by pi for outgoing radiance. Studio hits
carry their existing linear GI payload with an explicit radiance conversion
(two-sided tracing already supplies its historical 1/pi factor). Analytic HDR
sky uses `GetSkyColor`'s pi-scaled convention. `-scale` applies to HDR probes as
to HDR lightmaps.

### Direct light and styles

The current studio renderer does not have a complete separate static-worldlight
accumulation pass. Consequently, probes include static direct point/spot/emitter
lighting as well as reflected lighting and diffuse sky. Direct lights are
projected explicitly instead of relying on spherical rays accidentally hitting
point sources. Emissive self-light is removed from surface ray samples to avoid
counting emission again in the explicit emitter contribution. Area emitters use
the existing patch far-field intensity convention and energy bound; this is not
an exact near-field polygon-light integral.

Every lightstyle has a separate SH set. Direct sun is additionally categorized
with bit 256 in the style key. When realtime sun is active, only this direct
category is suppressed; reflected sunlight and diffuse sky remain. Actual
runtime dynamic lights continue through their existing passes. Static direct
light encoded in SH provides diffuse, not a replacement for directional
specular lights. SH9 itself is a low-frequency approximation.

## Adaptive layout and search

`pxrad` constructs a sparse octree over non-solid BSP volumes. Leaf bricks have
2x2x2 cell-centered probe locations. Refinement considers BSP surface bounds,
static model bounds and distance/overlap with geometry. A deterministic pilot
pass compares center SH with the mean of eight interior measurements, separately
for each style/category. It uses up to 64 common spherical directions, an
absolute noise floor of 0.01, and the configured relative error. Lighting requests
are prioritized by error, with deterministic cell-index tie breaking. Failed
batches are subdivided to accept the highest-priority requests that fit. This is a
heuristic error estimate, not a rigorous bound over every position.

Face/edge/corner neighbors are balanced to 2:1 after geometry and lighting
refinement. Invalid positions are searched only within their own subcell, then
rejected if no valid position is found. A valid sample is never relocated
through a wall. Very narrow regions can still lack coverage at a chosen minimum
spacing; use the visualization and decrease minstep where required.

The serialized search hierarchy is preorder with an `escape` index for each
subtree, contiguous probe ranges in leaf blocks, and bounds enclosing **probe
supports**, not only brick cells. Lookup is stackless and visits only supports
that can contain the query. No runtime kd-tree/octree construction occurs.
An exact geometric nearest-eight query is also available, including outside
coverage. It uses subtree distance bounds; its output does not imply visibility
and is deliberately not used as an unconditional lighting fallback.

### Interpolation and adaptive boundaries

Instead of a discontinuous nearest-eight set or unmatched coarse/fine trilinear
cells, this version uses overlapping compact support kernels:

```text
q = squared_distance / radius²
w = max(1-q, 0)² * visibility * (minstep/radius)³
```

Radius is 1.75 times local probe spacing. Weights are normalized across all
contributing probes. The inverse-volume term preferentially weights finer
measurements where coarse/fine supports overlap; it is a reconstruction heuristic,
not an unbiased sampling-density correction.
A probe fades to zero before leaving the contributing set, including across
LOD boundaries. Constant fields reproduce exactly; this kernel is **not** an
affine-exact trilinear interpolant. Directional visibility bin changes can still
introduce transitions and must be evaluated in real maps.

Missing styles contribute zero energy but do not remove a probe from geometric
normalization. CPU model instances cache contributor IDs and weights for an
unchanged sampling point. Lightstyle evaluation still runs with current weights,
and map reload invalidates caches. Spatial interpolation is not temporally
dragged across walls or teleports.

## Visibility and limitations

Each probe stores a 16x16 octahedral map of first-hit distances. Five stratified
rays cover each bin and the minimum measured distance is retained. Open sky is
unoccluded up to the trace range. Runtime uses the nearest angular bin and fades
the weight **before** its measured occluder, without tracing geometry.

This rejects many cross-wall contributors, but **does not guarantee zero leaks**:

- finite rays can miss thin/edge-on occluders;
- conservative bin minima may darken doorways and corners;
- nearest-bin visibility is not angularly continuous;
- SH9 smooths directional illumination;
- a single CPU sample per model cannot represent different illumination on its
  head and feet or across a large model;
- moving doors and destructible geometry do not update baked visibility/GI.

When no visible HDR support exists, the model uses its previous LDR/engine
lighting path. That fallback has its own limitations and is not evidence of
successful HDR sampling. Full spatial sampling on GPU is deferred.

## Studio integration and future GPU use

The sample point is the model world-AABB center rather than its often floor-level
entity origin. Nine RGB coefficients and an enable flag are passed separately
from `u_AmbientCube`. Fragment evaluation uses the skinned world-space normal,
including normal maps. Studio decals consume the same coefficient set. Fullbright
and static-model paths retain their prior behavior. Specular IBL remains separate.

`HPRB` contains no pointers, engine structure layouts, texture handles or
device-specific atlas dimensions. Preorder escape traversal, support weighting,
style keys and octahedral addressing can be implemented with integer/float
textures on GLSL 1.30. GPU resource upload, spatial lookup and CPU/GPU spatial
parity are not implemented yet; current GPU code only evaluates supplied SH.

## HPRB v1 binary layout

All fields are explicit little-endian uint32/IEEE binary32, not native structs.
The PXED directory supplies type `HPRB`, version 1 and flags 0.

Header (80 bytes):

| Offset | Data |
|---:|---|
| 0 | Header size (80) |
| 4 | Visibility dimension (16) |
| 8, 20 | Coverage mins/maxs, float3 each |
| 32, 36 | BSP face/leaf counts |
| 40, 44 | Min/max probe spacing |
| 48, 52, 56, 60 | Node/probe/style/visibility-float counts |
| 64, 68, 72 | Node/probe/style strides (36/28/112) |
| 76 | Reserved, zero |

Tables follow consecutively:

- Node: support mins/maxs (24 bytes), escape index, first probe, probe count.
- Probe: position (12), radius, first style, style count, first visibility float.
- Style: style/category key (4), nine RGB FP32 coefficients (108).
- Visibility: row-major FP32 distances, 256 per probe.

Loader validation checks ranges/counts, finite values, style ordering, probe
supports, enclosing bounds, forward subtree escapes and maximum depth. `HLMP`
and `HPRB` are validated independently; an invalid probe chunk falls back without
discarding valid lightmaps. Per-probe base storage is 28+1024 bytes plus
112 bytes per style/category, excluding search nodes.

## Verification

- `tests/hdr_probe_test.cpp`: standalone CPU/ASan SH, format corruption,
  lightstyle interpolation, thin-plane visibility, adaptive grid balancing,
  accelerated/brute-force lookup and coarse/fine continuity tests, valid-placement
  budgeting, priority selection, and transactional rollback of balancing costs.
- `tests/hdr_framebuffer_test.cpp`: production GLSL SH/CPU comparison, rendered
  studio/decal HDR units and LDR fallback, plus linked shader variants.
- `tests/hdr_probe_integration.py --tools <devkit> --output <empty-dir>`:
  user-built compilers bake an asset-free partitioned-room fixture; checks HDR
  range, budget-limited refinement, styles, worker determinism, independent opt-out, LDR preservation and
  stale chunk removal. Files and logs are retained.

Standalone tests do not prove the `pxrad`/renderer C++ integration compiles or
that a map has no leaks. After a project build, run the bake fixture and test a
moving model near thin walls, doors, stairs, LOD boundaries and static models.
`r_show_lightprobes 1` retains LDR visualization; `2` displays HDR probe lighting
through the scene tonemapper; `3` colors density (red=fine, blue=coarse). HDR display
is limited to probes within 1024 units of the camera.
