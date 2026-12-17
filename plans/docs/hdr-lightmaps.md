# PrimeXT HDR lightmaps and extension container

`pxrad -hdr map.bsp` writes linear RGB16F lightmaps for BSP surfaces (including
brush submodels), alongside the usual RGB8 lighting lump. Legacy studio lighting
and ambient-probe formats remain unchanged; optional [HDR SH probes](hdr-probes.md)
and [HDR vertex lighting](hdr-vertex-lighting.md) use independent PXED chunks.
With `gl_hdr 1` the renderer uses HDR data when available; `gl_hdr 0` uses the RGB8 fallback.

## Container version 1

The payload of XASH extra lump `LUMP_EXTDATA_PRIMEXT` (index 6) is a `PXED`
container. BSP version, XASH extra version 4, face layouts and existing lump
indices do not change. All integers are unsigned little-endian unless noted.
No native C++ structure layout is used for serialization.

Header (24 bytes, six uint32 fields):

| Offset | Field | Value |
| --- | --- | --- |
| 0 | magic | FourCC `PXED` |
| 4 | version | 1 |
| 8 | header size | 24 |
| 12 | directory entry size | 24 |
| 16 | directory offset | 24, relative to the container |
| 20 | chunk count | number of directory entries |

Each directory entry contains six uint32 fields: type (FourCC), chunk version,
payload offset, payload byte length, flags, reserved (zero). Offsets are relative
to the container. Payloads follow the directory in entry order, do not overlap,
and begin on four-byte boundaries. Padding is zero and excluded from payload
lengths. Flags are zero for known version-1 chunks. Unknown chunk types/versions
are skipped by readers. Utilities preserve their bytes, version and flags when
updating other chunks. Unknown container versions can be copied unchanged but
cannot be edited by an older writer.

## `HLMP`, versions 1 and 2

Both versions begin with six uint32 fields:

1. Sample format: 1 = RGB16F (three little-endian IEEE 754 binary16 components).
2. BSP face count.
3. Face table offset, relative to this chunk (24 in version 1, 28 in version 2).
4. Face entry size (24).
5. Sample array offset, relative to this chunk.
6. Number of RGB samples across all faces and styles.

Version 2 appends a little-endian binary32 **decode scale** at byte offset 24.
It must be positive and finite, and must not overflow binary32 when multiplied
by 65504. The header is 28 bytes. Version 1 has a 24-byte header and an implicit
decode scale of 1; readers support both versions. Older readers that only support
version 1 fall back to the standard RGB8 lighting when encountering version 2.

One 24-byte entry per BSP face, in BSP face order:

| Offset | Field |
| --- | --- |
| 0 | First RGB sample index, or `UINT32_MAX` for no samples |
| 4 | Width in luxels |
| 8 | Height in luxels |
| 12 | Original signed RGB8 `lightofs`, for validating the binding |
| 16 | Four lightstyle bytes, in the same order as the BSP face |
| 20 | Reserved, zero |

Samples are stored style-major, then row-major within each style. Each sample is
six bytes. Only finite, nonnegative values are valid. Empty entries have zero
dimensions. The sample array follows the face table; unused trailing padding
is not part of the chunk. The binding includes offsets, dimensions and styles
so incompatible face data causes an LDR fallback rather than incorrect reads.

Before storage scaling, radiance is taken after lighting scale/minlight, before
output gamma, tonemap, log compression and the LDR upper bound. Its units match
the linear values recovered by the existing LDR shader before lightstyle multiplication. HDR
rendering keeps the existing lightstyle scale (including `1/128`) but removes
the final clamp to one. Minlight is converted from the legacy gamma-encoded
byte domain to these linear units.

The writer emits version 2 and premultiplies RGB by **0.25** before binary16
conversion, recording a decode scale of **4**. After hardware texture filtering,
the BSP/decal shader restores the original linear values in binary32 precision.
The RGB16F atlas itself remains scaled, extending the reconstructed range from
0–65504 to **0–262016** without changing scene brightness or the LDR fallback.
RGB16F conversion uses round-to-nearest-even and saturates at the stored value
65504 (262016 after decoding). Relative precision is retained for normal half
values, while the smallest representable unscaled positive value becomes
2^-22 instead of 2^-24. The storage scale is independent of photometric units;
it does not change legacy lightstyle normalization or renderer exposure.

## HDR environment light illuminance

With `pxrad -hdr`, `light_environment` Brightness (`_light`) and Shade
(`_diffuse_light`) use **lux**, not legacy intensity units. The input is either
`R G B lux` (editor sRGB components from 0 to 255), or a single value for white
light. Other component counts, negative/nonfinite numbers and positive lux with
a black color are errors. A missing sunlight or sky value means zero.

RGB specifies chromaticity: exact sRGB decoding produces a linear color, then
normalization by `Y = 0.2126 R + 0.7152 G + 0.0722 B` makes its photometric Y
equal the requested lux. Changing the color therefore does not silently change
the specified illuminance. Individual RGB components can exceed the lux value;
pxrad warns if any final HDR component saturates the scaled RGB16F range.

- Brightness is **direct normal illuminance**, measured on a surface
  perpendicular to the sunlight. Visibility and the receiver cosine still
  apply; a horizontal surface receives `Brightness * sin(sun elevation)`.
- Shade is **diffuse horizontal illuminance** under an unobstructed, uniform
  upper sky hemisphere. The sky is independent of direct sunlight, including
  when Brightness is zero. The lower hemisphere supplies no analytic sky light;
  light reflected by geometry is handled by radiosity.
- The old sun/sky gradient is not used in HDR mode (`-solidsky` is unnecessary).
  `-hdr -envsky` is rejected because LDR skybox texels have no calibrated
  illuminance. Calibrated image-based sky lighting is a separate feature.
- Skylight aliases (`_sky`, `_sunlight`, `_sunlight2`) follow the same HDR lux
  convention. A scalar sun with a separate `_sunlight_color`/`_color`/`color`
  preserves the legacy alias's linear RGB tint, normalized to the supplied lux.
- Ordinary point/spot light intensity parsing is unchanged. Those inputs have
  not been calibrated to candelas/lumens; mixed-light maps are not yet a fully
  photometric lighting pipeline.

Example for a clear sunny day, before accounting for reflected light:

```text
"_light"         "255 245 230 100000"
"_diffuse_light" "160 190 255 15000"
"angles"         "-55 135 0"
"pitch"          "-55"
"_spread"        "0.25"
```

The unobstructed horizontal ground receives about 96915 lux (81915 direct plus
15000 sky). This models uniform sky irradiance, not an atmospheric sky model.

HDR output scale defaults to **1**, independently of the unchanged LDR output
scale default **0.5**. Explicit `-scale` sets both; `-dscale`, `-sky`, minlight
and other artistic controls can intentionally depart from the calibrated
reference. The changed HDR default also doubles ordinary lamps' HDR output
relative to earlier builds unless `-scale 0.5` is supplied. HDR output retains
the receiver cosine even with `-delambert` (which still affects LDR output).

Without `-hdr`, environment parsing and output scaling remain unchanged. With
`-hdr`, the RGB8 fallback uses the existing LDR postprocess and clamping; it does
not preserve physical lux or guarantee the same appearance as a separately
tuned LDR bake. Studio lighting/probes retain their existing LDR formats.
Runtime sunlight, lightstyle normalization and camera exposure are not calibrated
by this compiler change; visually overexposed HDR scenes still require the
subsequent renderer-side photometric work.

## Lifecycle and compatibility

- `pxvis` and `pxcsg -onlyents` preserve the extension lump.
- Geometry rebuilding discards geometry-dependent extension data.
- Running pxrad replaces `HLMP` with `-hdr`, or removes it without `-hdr`.
- `pxrad -onlylights` preserves existing HDR along with the existing lightmaps;
  combining it with `-hdr` is an error. The separate Paranoia 1 compiler build
  does not support `-hdr`, since it assigns different meanings to lightstyles.
- LDR gamma/tonemap options affect the fallback, not HDR radiance (except gamma
  defines the conversion of the legacy minlight setting).
- Old renderers continue reading the standard lighting lump. Old tools that do
  not preserve this extra lump can discard HDR; the LDR fallback remains usable.
- HDR textures use RGB16F, without a shadowmap/alpha channel. Deluxemaps keep
  their existing encoding. Realtime shadows use separate shadow textures.
- Switching `gl_hdr` rebuilds color atlas storage and invalidates BSP/studio
  uploads and shader variants without changing atlas coordinates. Studio slots
  in a float atlas still receive normalized RGB8 values and use the legacy
  gamma/clamping shaders. There is no second resident copy of the GPU atlases.

## Verification

HDR SH probes for non-static studio models are documented separately in
[hdr-probes.md](hdr-probes.md). Their `HPRB` chunk shares the PXED container but
does not replace the legacy LDR ambient-cube lump or the `HLMP` payload.

### Framebuffer precision and exposure

Lightmaps remain scaled RGB16F, but **unscaled HDR render targets use RGBA32F**
(`TF_HDR_RENDER_TARGET`). This includes the scene/MSAA buffers, screen copies,
postprocess targets, luminance/exposure textures, HDR subviews and reflection
captures/filters. Otherwise a decoded value above 65504 would be lost again on
the first FP16 framebuffer write. RGBA32F also avoids relying on optional RGB32F
color attachments. Color storage uses twice the memory of RGBA16F; FP32 MSAA
falls back to single-sample HDR if the requested framebuffer is unsupported.

Automatic exposure stores `log2(max(luminance, 0.0001))` in the red channel and
raw luminance in green for debug readback. The old `L/(1+L)` encoding rounded to
one at high brightness and made its inverse singular. Exposure now operates
directly on log luminance, retaining the existing adaptation rates and maximum
exposure of one, but allowing exposure down to `1e-10` for bright HDR scenes.
Bloom no longer applies its old arbitrary 25000 upper clamp.

Temporal exposure adaptation interpolates `log2(exposure)` (photographic stops),
not linear exposure multipliers. Otherwise a dark-to-bright transition from 1
to approximately `1e-7` retains enough of the old multiplier to wash out the
image for many seconds. The existing bright/dark rates use the time weight
`1 - exp(-rate * dt)` for a frame-rate-independent response. Zero-initialized
history is an explicit unset sentinel: the first metered frame seeds exposure
from scene luminance, including when paused. This initialization is not NaN/Inf
recovery. GPU regressions cover both transition directions at 30/60/144 FPS,
first-frame initialization, and completed adaptation to bright HDR values.

The allocated mip counts are tracked separately from new viewport dimensions,
so recreation does not free an old framebuffer array using the new mip count.
This range fix does not recalibrate lightstyles, realtime lights or BRDF units.
Existing BSPs need no rebake: update the client DLL and GLSL files together and
restart the renderer.

`tests/hdr_framebuffer_test.cpp` is a standalone Windows OpenGL smoke test.
Build/run commands are in the file. It creates a hidden compatibility context,
compiles the production GLSL, and checks >65504 values through RGBA32F rendering,
additive blending, 4x MSAA resolve, screen copy, luminance readback, exposure and bloom. It also
tests scaled RGB16F lightmap decoding into an FP32 target. This tests the GPU
math/format path without launching the game; engine-level rendering still needs
an in-game check.

### Numerical safety and bloom feedback

Bloom composition uses a separate half-resolution FP32 texture. Reading scene
mip 1 while rendering back into it was an undefined framebuffer feedback loop;
the final additive pass now reads only the independent composite. During bloom
and luminance reduction, `GL_TEXTURE_MAX_LEVEL` excludes the attached destination
mip from sampling, and the full mip range is restored afterwards. Bloom obtains
actual mip dimensions and clamps requests to the allocated chain for tiny/NPOT
viewports. The temporary composite is recreated on resize/HDR mode changes.

The MGS5 tonemapper no longer evaluates an inactive shoulder at its pole
(`0.6 - 0.45333`), nor uses arithmetic `mix` to select between an HDR input and
its compressed output. Safe normalization, parallel-axis cubemap intersection,
and grazing-angle/secant guards in parallax mapping remove view-dependent
undefined arithmetic at its sources. BRDF derivatives are evaluated before
per-fragment early exits.

Postprocessing does not replace NaN/Inf radiance or exposure history with fallback
values. That blanket sanitization was removed for an in-game comparison after
the artifact disappeared: it could hide an unresolved upstream failure. The
feedback-loop, tonemapper and view-dependent arithmetic fixes remain in place.
This comparison isolates postprocess sanitization, not the individual source
fixes; recurrence still needs checking in the original game scene after a
restart. Only GLSL changes are needed relative to the fixed client library.

Log-luminance reduction preserves negative finite values. Gaussian accumulation
normalizes its intermediate range to avoid overflow and driver reassociation;
its scale also avoids denormal reciprocals on flush-to-zero GPUs. These changes
prevent numerical errors for valid input rather than replacing invalid results.

The GPU regression reproduces NaN in the original tonemapper, then checks the
fixed shoulder/high-HDR curve, bloom reduction/composition/additive passes at
1x1, 2x1 and NPOT sizes, unmasked injected NaN/Inf in raw luminance, signed log reduction,
extreme finite Gaussian input, and degenerate BRDF/cubemap/parallax directions.
Normal-map, cubemap and parallax shader variants are compiled too. This harness
tests production GLSL and the framebuffer algorithm, not the in-game renderer's
C++ integration. Deploy both the rebuilt client library and updated `glsl`
directory; no BSP rebake is required.

### BRDF diffuse accumulation

`LightingData` contains initialized diffuse/specular contributions, not a
deferred `kD` multiplier. The Cook-Torrance path applies its Fresnel/metalness
diffuse weight per light before accumulation; callers apply albedo/pi once.
Previously the lightmap path accumulated only diffuse/specular, then brush
shaders read an uninitialized `lighting.kD`. This could remove colored diffuse
lighting and leave only achromatic specular. Assigning the last light's `kD`
would still be wrong when multiple lightstyles have different directions.

Lightmapped accumulators start at zero. The no-deluxemap fallback and studio
ambient/probe paths apply the corresponding indirect diffuse weight. Lighting
debug modes bypass that material weight to retain incident-light visualization;
the non-BRDF path keeps its existing diffuse calculation.

The OpenGL test renders colored materials through the complete brush fragment
shader with HDR/LDR lightmaps, with/without deluxemaps and glossmaps. It verifies
diffuse color, pure-metal/zero-light cases, unweighted debug output, additivity
and order independence of lightstyles, and compiles the shared BRDF consumers
for brush/studio scenes, decals and dynamic lights. Shader-only fixes require
updating `game_dir/glsl` in the game and restarting it, not rebaking BSPs.

### Compiler and format tests

`tests/bsp_extdata_test.cpp` is a standalone C++17 test executable. It checks
binary16 rounding (including every finite nonnegative half value), values near
100k and the scaled upper bound, legacy version-1 decoding, invalid scales,
unknown chunk round-trips, truncated/overlapping ranges and malformed HDR payloads.
Build/run commands are in the file. Project builds still require the toolchain
and vcpkg setup described in `AGENTS.md`.

An asset-independent compiler integration test is also available:

```text
python tests/hdr_lightmap_integration.py --tools build/RelWithDebInfo/primext/devkit
```

It generates a sealed room, brush submodel and WAD in a temporary directory,
then runs pxcsg, pxbsp, pxvis and pxrad. It checks reconstructed HDR values near
100k without binary16 saturation, decode-scale metadata, retained
styles that round to RGB8 black, unchanged BSP versions, RGB8 equivalence with an
LDR-only rebake, preservation through `-onlyents`/`-onlylights`/pxvis, unknown
chunk round-trips, and removal of stale HDR on an LDR rebake. The fixture and
per-command logs are retained at the path printed by the script. This does not
exercise the GPU rendering path; that still needs an engine/OpenGL session.

`tests/photometry_test.cpp` is a second standalone C++17 test for the input
parser, sRGB conversion and color-independent illuminance. Compiler-level
photometric checks can be run with:

```text
python tests/environment_light_integration.py --tools build/RelWithDebInfo/primext/devkit
```

This generates its own sky-enclosed map and WAD, checks direct-normal and cosine
illuminance, independent sky illumination, color/gamma invariance, explicit
scaling, `-delambert`, clipping diagnostics, invalid inputs and unchanged legacy
LDR environment brightness. Use `-bounce 0` in calibration fixtures so radiosity
does not add reflected light to the analytical reference.

For an end-to-end check, compile the same map with and without `pxrad -hdr`.
Include a bright colored light, a very dim switched lightstyle, a brush model,
normal-mapped surfaces, decals, and a studio surface-lightmapped model. Check:

1. An old renderer loads the HDR BSP using its LDR fallback.
2. `gl_hdr 1` retains bright-light color/detail and responds to exposure; no
   gamma is applied twice. `gl_hdr 0` uses the original LDR lighting.
3. Toggle HDR in both directions, including loading the map with HDR disabled;
   restart the map and video mode. Atlas coordinates and studio lighting stay
   valid, and brush decals use the same range as their surfaces.
4. Switched styles retain their indices after reduction, including styles that
   are black after RGB8 rounding but nonzero in binary16.
5. Run pxvis and pxcsg `-onlyents` after baking: the extension bytes survive.
   Rebake without `-hdr`: `HLMP` is removed. `-onlylights` preserves it.
6. Corrupt an HDR chunk offset, version, dimensions or sample: the client logs
   a warning and uses LDR. A valid unrelated chunk is skipped and preserved by
   tools when the lightmap chunk is replaced.
