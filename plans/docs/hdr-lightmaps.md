# PrimeXT HDR lightmaps and extension container

`pxrad -hdr map.bsp` writes linear RGB16F lightmaps for BSP surfaces (including
brush submodels), alongside the usual RGB8 lighting lump. Studio surface/vertex
lighting and ambient probes retain their existing formats. With `gl_hdr 1` the
renderer uses HDR data when available; `gl_hdr 0` uses the RGB8 fallback.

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
2^-22 instead of 2^-24. This storage convention does not introduce lux units or
change light intensity parsing, legacy lightstyle normalization or exposure.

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
