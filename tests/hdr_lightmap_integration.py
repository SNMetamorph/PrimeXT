"""Bake a self-contained test map and verify HDR/LDR BSP compatibility.

Usage: python tests/hdr_lightmap_integration.py --tools <compiled-devkit-dir>
Requires Python 3.9+ and the four map compilers, but no game assets or engine.
All generated files are kept in a temporary directory for inspection.
"""

import argparse
import math
from pathlib import Path
import struct
import subprocess
import tempfile


def check(condition, message):
    if not condition:
        raise AssertionError(message)


def make_wad(path, names=("HDRTEST",)):
    sizes = [256, 64, 16, 4]
    offsets = [40 + sum(sizes[:i]) for i in range(4)]
    textures = bytearray()
    directory = bytearray()
    for texture_name in names:
        name = texture_name.encode("ascii").ljust(16, b"\0")
        texture = struct.pack("<16s6I", name, 16, 16, *offsets)
        texture += b"\x80" * sum(sizes)
        texture += struct.pack("<H", 256)
        texture += bytes(channel for gray in range(256) for channel in [gray] * 3)
        texture += b"\0\0"
        directory += struct.pack("<iiiBBH16s", 12 + len(textures), len(texture), len(texture), 0x43, 0, 0, name)
        textures += texture
    path.write_bytes(struct.pack("<4sii", b"WAD3", len(names), 12 + len(textures)) + textures + directory)


def brush(mins, maxs, texture="HDRTEST"):
    x0, y0, z0 = mins
    x1, y1, z1 = maxs
    planes = [
        ((x0, y0, z1), (x0, y0, z0), (x0, y1, z1)),
        ((x1, y1, z1), (x1, y1, z0), (x1, y0, z1)),
        ((x0, y1, z1), (x0, y1, z0), (x1, y1, z1)),
        ((x1, y0, z1), (x1, y0, z0), (x0, y0, z1)),
        ((x0, y1, z0), (x0, y0, z0), (x1, y1, z0)),
        ((x1, y0, z1), (x0, y0, z1), (x1, y1, z1)),
    ]
    axes = ["[ 0 1 0 0 ] [ 0 0 -1 0 ]"] * 2
    axes += ["[ 1 0 0 0 ] [ 0 0 -1 0 ]"] * 2
    axes += ["[ 1 0 0 0 ] [ 0 -1 0 0 ]"] * 2
    faces = []
    for points, axis in zip(planes, axes):
        plane = " ".join("( %d %d %d )" % point for point in points)
        faces.append(f"{plane} {texture} {axis} 0 1 1")
    return "{\n" + "\n".join(faces) + "\n}\n"


def make_map(path, wad):
    walls = [
        ((-144, -144, -16), (144, 144, 0)),
        ((-144, -144, 128), (144, 144, 144)),
        ((-144, -144, 0), (-128, 144, 128)),
        ((128, -144, 0), (144, 144, 128)),
        ((-128, -144, 0), (128, -128, 128)),
        ((-128, 128, 0), (128, 144, 128)),
    ]
    text = '{\n"classname" "worldspawn"\n"mapversion" "220"\n'
    text += f'"wad" "{wad.as_posix()}"\n'
    text += "".join(brush(mins, maxs) for mins, maxs in walls) + "}\n"
    text += '{\n"classname" "func_wall"\n"targetname" "hdr_brush"\n'
    text += brush((-32, -32, 0), (0, 0, 32)) + "}\n"
    text += '{\n"classname" "info_player_start"\n"origin" "64 64 32"\n}\n'
    text += '{\n"classname" "light"\n"origin" "0 0 96"\n'
    # Produce samples near 100k, above the unscaled binary16 ceiling.
    text += '"_light" "255 96 32 10000000"\n}\n'
    text += '{\n"classname" "light"\n"origin" "64 64 96"\n'
    text += '"_light" "0 255 0 1"\n"style" "32"\n"targetname" "dim_light"\n}\n'
    path.write_text(text, encoding="ascii")


def lump(bsp, index, extra=False):
    base = 124 + 8 if extra else 4
    offset, size = struct.unpack_from("<ii", bsp, base + index * 8)
    check(offset >= 0 and size >= 0 and offset + size <= len(bsp), "BSP lump outside file")
    return bsp[offset:offset + size]


def chunks(bsp):
    data = lump(bsp, 6, extra=True)
    if not data:
        return {}
    magic, version, header_size, entry_size, directory, count = struct.unpack_from("<4s5I", data)
    check((magic, version, header_size, entry_size, directory) == (b"PXED", 1, 24, 24, 24),
          "Unexpected extension container")
    result = {}
    for i in range(count):
        kind, version, offset, size, flags, reserved = struct.unpack_from("<4s5I", data, 24 + i * 24)
        check(reserved == 0 and offset + size <= len(data), "Invalid chunk bounds")
        check(kind not in result, "Duplicate extension chunk")
        result[kind] = (version, flags, data[offset:offset + size])
    return result


def inject_unknown_chunk(path):
    bsp = bytearray(path.read_bytes())
    payload = b"unknown extension must survive rebaking"
    data = struct.pack("<4s5I", b"PXED", 1, 24, 24, 24, 1)
    data += struct.pack("<4s5I", b"TEST", 73, 48, len(payload), 42, 0) + payload
    bsp += b"\0" * (-len(bsp) % 4)
    struct.pack_into("<ii", bsp, 124 + 8 + 6 * 8, len(bsp), len(data))
    path.write_bytes(bsp + data)
    return (73, 42, payload)


def verify_hdr(bsp):
    check(struct.unpack_from("<i", bsp)[0] == 30, "Standard BSP version was changed")
    check(struct.unpack_from("<4si", bsp, 124) == (b"XASH", 4), "XASH extra header was changed")
    version, flags, data = chunks(bsp)[b"HLMP"]
    check((version, flags) == (2, 0), "Unexpected HDR chunk version")
    fmt, face_count, table, entry_size, samples, sample_count = struct.unpack_from("<6I", data)
    decode_scale = struct.unpack_from("<f", data, 24)[0]
    check(decode_scale == 4, "Expected premultiplication by 0.25 and decoding by 4")
    faces = lump(bsp, 7)
    ldr = lump(bsp, 8)
    check(fmt == 1 and table == 28 and entry_size == 24, "Invalid HDR header")
    check(face_count == len(faces) // 20, "BSP/HDR face counts differ")
    check(samples + sample_count * 6 == len(data), "HDR sample array size mismatch")
    next_sample = 0
    style_ids = set()
    retained_dim_style = False
    for i in range(face_count):
        start, width, height, light_offset, styles, reserved = struct.unpack_from("<IIIi4sI", data, table + i * 24)
        check(styles == faces[i * 20 + 12:i * 20 + 16], "Lightstyle binding mismatch")
        check(light_offset == struct.unpack_from("<i", faces, i * 20 + 16)[0], "Light offset mismatch")
        check(reserved == 0, "HDR face reserved field is not zero")
        if start == 0xFFFFFFFF:
            check(width == height == 0, "Unlit face has dimensions")
            continue
        active_styles = styles.split(b"\xff", 1)[0]
        style_ids.update(active_styles)
        count = width * height * len(active_styles)
        check(start == next_sample and width > 0 and height > 0, "Invalid HDR face range")
        check(light_offset >= 0 and light_offset + count * 3 <= len(ldr), "Invalid LDR fallback range")
        for slot, style in enumerate(active_styles):
            begin = slot * width * height
            rgb = ldr[light_offset + begin * 3:light_offset + (begin + width * height) * 3]
            hdr = data[samples + (start + begin) * 6:samples + (start + begin + width * height) * 6]
            if style == 32 and not any(rgb) and any(hdr):
                retained_dim_style = True
        next_sample += count
    check(next_sample == sample_count and sample_count > 0, "No HDR lighting was baked")
    stored_values = [value[0] for value in struct.iter_unpack("<e", data[samples:])]
    values = [value * decode_scale for value in stored_values]
    check(all(math.isfinite(value) and value >= 0 for value in values), "Nonfinite or negative radiance")
    check(max(stored_values) < 65504, "Fixture unexpectedly saturated binary16 storage")
    check(100000 < max(values) < 110000, "Scaled samples did not preserve radiance near 100k")
    check(32 in style_ids, "Switched lightstyle was lost")
    check(retained_dim_style, "Fixture did not retain any HDR style that rounded to RGB8 black")
    check(len(lump(bsp, 14)) // 64 > 1, "Fixture must include a brush submodel")
    return sample_count, max(values)


def verify_ldr_fallback(hdr_bsp, ldr_bsp):
    """HDR can retain additional black RGB8 styles, but must not change RGB8 values."""
    data = chunks(hdr_bsp)[b"HLMP"][2]
    _, face_count, table, _, _, _ = struct.unpack_from("<6I", data)
    hdr_rgb = lump(hdr_bsp, 8)
    ldr_rgb = lump(ldr_bsp, 8)
    ldr_faces = lump(ldr_bsp, 7)
    check(len(ldr_faces) // 20 == face_count, "LDR rebake changed BSP face count")
    for i in range(face_count):
        start, width, height, offset, styles, _ = struct.unpack_from("<IIIi4sI", data, table + i * 24)
        if start == 0xFFFFFFFF:
            continue
        pixel_bytes = width * height * 3
        ldr_styles = ldr_faces[i * 20 + 12:i * 20 + 16].split(b"\xff", 1)[0]
        ldr_offset = struct.unpack_from("<i", ldr_faces, i * 20 + 16)[0]
        for slot, style in enumerate(styles.split(b"\xff", 1)[0]):
            original = hdr_rgb[offset + slot * pixel_bytes:offset + (slot + 1) * pixel_bytes]
            if style in ldr_styles:
                other = ldr_styles.index(style)
                rebaked = ldr_rgb[ldr_offset + other * pixel_bytes:ldr_offset + (other + 1) * pixel_bytes]
                check(original == rebaked, f"HDR baking changed RGB8 samples on face {i}, style {style}")
            else:
                check(not any(original), "HDR added a nonblack style missing from the LDR rebake")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tools", type=Path, required=True)
    parser.add_argument("--output", type=Path, help="An empty directory for the generated fixture")
    args = parser.parse_args()
    tools = args.tools.resolve()
    output = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="primext-hdr-"))
    output.mkdir(parents=True, exist_ok=True)
    check(not any(output.iterdir()), "Output directory must be empty")
    game = output / "fixture"
    maps = game / "maps"
    maps.mkdir(parents=True)
    (game / "gameinfo.txt").write_text('basedir "fixture"\ngamedir "fixture"\n', encoding="ascii")
    (game / "lights.rad").write_text("", encoding="ascii")
    make_wad(game / "hdr_fixture.wad")
    source = maps / "hdr_fixture.map"
    make_map(source, game / "hdr_fixture.wad")
    bsp_path = source.with_suffix(".bsp")
    print(f"Fixture and logs: {output}", flush=True)
    step = 0

    def run(tool, *options):
        nonlocal step
        executable = tools / tool
        if not executable.is_file():
            executable = executable.with_suffix(".exe")
        command = [str(executable), *options, str(source)]
        result = subprocess.run(command, cwd=game, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, timeout=120)
        step += 1
        log = output / f"{step:02}-{tool}.log"
        log.write_bytes(result.stdout)
        check(result.returncode == 0,
              f"{tool} failed ({result.returncode}); see {log}\n{result.stdout[-5000:].decode(errors='replace')}")
        print(f"PASS: {tool} {' '.join(options)}", flush=True)

    run("pxcsg", "-nowadtextures", "-threads", "1")
    run("pxbsp", "-threads", "1")
    portal_path = source.with_suffix(".prt")
    portals = portal_path.read_bytes()
    run("pxvis", "-threads", "1")
    unknown = inject_unknown_chunk(bsp_path)
    # Keep this legacy point-light regression independent of the HDR default
    # output scale, which is now 1 rather than the legacy LDR default of 0.5.
    bake_options = ("-bounce", "0", "-threads", "1", "-gamma", "1", "-scale", "0.5")
    run("pxrad", "-hdr", *bake_options)
    hdr_bsp = bsp_path.read_bytes()
    sample_count, maximum = verify_hdr(hdr_bsp)
    check(chunks(hdr_bsp)[b"TEST"] == unknown, "Unknown chunk was lost during HDR baking")
    extension = lump(hdr_bsp, 6, extra=True)
    ldr = lump(hdr_bsp, 8)
    # Compilers may remove their intermediate portal file after using it.
    portal_path.write_bytes(portals)
    run("pxvis", "-threads", "1")
    check(lump(bsp_path.read_bytes(), 6, extra=True) == extension, "pxvis changed extensions")
    run("pxcsg", "-onlyents")
    check(lump(bsp_path.read_bytes(), 6, extra=True) == extension, "-onlyents changed extensions")
    run("pxrad", "-onlylights", "-threads", "1")
    check(lump(bsp_path.read_bytes(), 6, extra=True) == extension, "-onlylights changed extensions")
    check(lump(bsp_path.read_bytes(), 8) == ldr, "-onlylights changed LDR samples")
    run("pxrad", *bake_options)
    ldr_bsp = bsp_path.read_bytes()
    check(b"HLMP" not in chunks(ldr_bsp), "LDR rebake left stale HDR data")
    check(chunks(ldr_bsp)[b"TEST"] == unknown, "LDR rebake lost an unknown chunk")
    check(lump(ldr_bsp, 8), "LDR rebake produced no lightmaps")
    verify_ldr_fallback(hdr_bsp, ldr_bsp)
    print(f"All compiler integration checks passed: {sample_count} HDR samples, max radiance {maximum:g}.")


if __name__ == "__main__":
    main()
