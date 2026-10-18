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

## `HLMP`, version 1

The 24-byte header contains six uint32 fields:

1. Sample format: 1 = RGB16F (three little-endian IEEE 754 binary16 components).
2. BSP face count.
3. Face table offset, relative to this chunk (24).
4. Face entry size (24).
5. Sample array offset, relative to this chunk.
6. Number of RGB samples across all faces and styles.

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

Radiance is stored after lighting scale/minlight, before output gamma, tonemap,
log compression and the LDR upper bound. Its units match the linear values
recovered by the existing LDR shader before lightstyle multiplication. HDR
rendering keeps the existing lightstyle scale (including `1/128`) but removes
the final clamp to one. Minlight is converted from the legacy gamma-encoded
byte domain to these linear units. RGB16F conversion uses round-to-nearest-even;
values beyond 65504 saturate to the largest finite binary16 value.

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
