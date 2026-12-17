# HDR vertex lighting

Static studio models using `LIGHTSTATIC_VERTEX` can consume an independent
`HVLT` chunk in PXED. `VLIT`, `HLMP` and `HPRB` retain their formats. Non-static
models continue to use SH probes; `LIGHTSTATIC_SURFACE` is unchanged.

## Baking

After a user-run project build, rebake with the updated `pxrad -hdr`. HDR vertex
data is captured after vertex blur and coincident-vertex smoothing, after the
applicable light-balance scaling, and before legacy delambert, gamma, tonemapping
and RGB8 output. Existing LDR output is still produced. HDR scale/minlight match
the HDR lightmap convention.

Each vertex stores four RGB irradiance values and four world-space mean light
directions as FP32 (96 bytes). There is no FP16 ceiling, RGB8 packing, per-model
exposure or additional quantization. These directions are the dominant/mean
directions of styles, not individual records for every source or full angular
distributions. This is directional vertex lighting, not SH vertex lighting.

Missing cache IDs remain empty entries rather than shifting subsequent models.
Style slots retain VLIT ordering. The existing four-style limit remains; HVLT
cannot recover styles lost upstream. Full rebakes remove stale HVLT, including
LDR rebakes. `-onlylights` preserves it. `-nohdrprobes` does not disable HVLT.
GoldSrc compatibility does not emit HVLT.

### Missing HDR vertex output

`-hdr` is sufficient for eligible vertex-lit models; no extra enable switch is
required. The output line `HDR vertex lighting: ... models` is printed when
HVLT is serialized. If no model caches were selected, the compiler now reports
that explicitly and shows up to eight model-lighting entities with their model
path, load status, vertex count, effective vertex-light flag, spawnflags and
`zhlt_modellightmap`. A compiler built without vertex-light support and GoldSrc
compatibility mode are reported separately.

Model/texture load warnings normally use developer verbosity and can otherwise
be invisible. For diagnosis run `pxrad -hdr -dev 3 map.bsp` and inspect the full
log for missing MDL/T.mdl files, invalid model headers and filesystem/game paths.
Also verify that the invoked executable is the rebuilt pxrad and the compiled
BSP actually contains the intended `env_static` entities.

## Binding and GPU data

Runtime validates the format and binds each record only if cache ID, model CRC,
lighting-vertex count, styles and all 32 submodel offset pairs match VLIT. Vertex
order is the existing expanded strip/fan traversal, not the MDL unique-position
array. Actual-model CRC/count checks remain in the studio cache builder. A
traversal-count mismatch disables HDR on the created cache. Metadata mismatches
are reported once per cache. Invalid/missing data uses the LDR path, independently
of other HDR chunks.

HDR data is loaded even with `gl_hdr 0`, allowing mode changes without reloading
the map. Geometry keeps its original packed-LDR VBO/VAO and adds an independent
FP32 lighting stream and HDR VAO. Shader cache selection checks the HDR feature
bit and the actual mesh stream when modes change. Generic material precompilation
does not select HDR or inspect a model instance. Shadow/dynamic passes retain the legacy VAO.

The eight HDR attributes use slots 5, 6, 9–14, aliasing only inputs inactive in
HDR `VERTEX_LIGHTING` variants. Position/TBN/UV0 and bone slots 7/8 are untouched.
The highest index is 14, within OpenGL 3.0's minimum of 16. No SSBO, texture buffer
or vertex texture fetch is required. Legacy packed GPU vertex formats remain
unchanged. Auxiliary VBO/VAO resources follow the mesh lifetime and memory stats.

## Shading and decals

The vertex shader removes the baked flat-normal cosine once, with the same 0.025
minimum cosine as the HDR brush lightmap path. The baked cosine's magnitude is
used so two-sided surfaces lit opposite their vertex normal are not amplified.
Fragments apply their actual
world-space normal, including normal maps. Each style is shaded separately before
summation, preserving per-style Fresnel/metalness weights instead of using one
averaged direction for all styles. Uniform zero-weight styles are skipped.

Weights use `tr.lightstyle / 128`. HDR does not apply LDR gamma, `LIGHT_SCALE` or
clipping to one. Diffuse uses albedo/pi for BRDF and non-BRDF HDR vertex lighting.
Scene specular IBL is added separately. Irradiance plus one mean direction is
still an approximation, especially for grazing angles and multiple sources.

The HDR vertex branch is explicit and precedes the old BRDF ambient/IBL fallback
that could bypass vertex lighting. Static models do not add HPRB on top.
Fullbright modes retain their behavior. HDR irradiance and directions are
interpolated as floats when decal clipping creates vertices, without an RGB8
round-trip. Decals retain a separate legacy VAO for LDR mode.

As with other baked lighting, the result assumes the baked static pose and
placement. Moving or replacing the model does not rebake illumination.

## HVLT v1 layout

Explicit little-endian uint32/IEEE binary32. PXED type `HVLT`, version 1, flags 0.

Header, 24 bytes:

| Offset | Value |
|---:|---|
| 0 | Format 1: FP32 irradiance and FP32 world direction |
| 4 | Model/cache count |
| 8 | Model entry size: 272 |
| 12 | Model table offset: 24 |
| 16 | Vertex payload offset |
| 20 | Total lighting-vertex count |

Model entry, 272 bytes:

| Offset | Value |
|---:|---|
| 0 | Model CRC |
| 4 | Lighting-vertex count |
| 8 | First lighting vertex, contiguous across cache entries |
| 12 | Four style bytes, 255 terminates the list |
| 16 | 32 pairs of MDL submodel offset and lighting-vertex offset |

Each payload vertex contains four style records: RGB irradiance followed by XYZ
world direction (six floats / 24 bytes each). CPU/GPU stream memory groups the
four RGB vectors and then the four directions. Disk serialization is explicit
and does not assume native structure packing.

## Verification and deployment

- `tests/hdr_vertexlight_test.cpp`: standalone ASan format round-trip,
  million-valued/tiny samples, signed directions, empty cache IDs, CRC/styles/
  submodel rejection, malformed data, attribute-slot safety and decal clipping.
- `tests/hdr_framebuffer_test.cpp`: production scene/decal shaders with FP32 HDR
  vertex attributes, switched styles, per-style Fresnel, normal maps and bone
  weights. Existing LDR, probe, bloom and exposure checks remain enabled.
- `python tests/hdr_vertexlight_integration.py --tools <devkit> --model <small.mdl>`:
  after a user build, creates an isolated fixture containing two instances of a
  supplied model, one rotated. Checks HVLT/VLIT bindings, worker counts and
  unchanged VLIT after an LDR rebake. Requires embedded textures; original assets
  are only read/copied, never modified.

Standalone tests do not replace a project build or in-game verification. Deploy
the rebuilt client DLL, updated GLSL and newly baked BSP together. Old BSPs keep
using VLIT. Compare static vertex-lit models and decals with `gl_hdr` and
`r_lighting_brdf` on/off, normal maps, animated styles, bodygroups and changed MDLs.
