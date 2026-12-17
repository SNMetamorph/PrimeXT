"""Bake an asset-free HDR probe fixture using user-built map compilers.

python tests/hdr_probe_integration.py --tools <devkit-dir> --output <empty-dir>
This does not build PrimeXT. Requires a pxrad binary containing HPRB support.
"""
import argparse
import math
from pathlib import Path
import struct
import subprocess
import tempfile

from hdr_lightmap_integration import brush, check, chunks, lump, make_wad


def parse_field(bsp, require_high_hdr=True):
    version, flags, data = chunks(bsp)[b"HPRB"]
    check((version, flags) == (1, 0), "Unsupported probe chunk")
    header, visibility = struct.unpack_from("<2I", data)
    face_count, leaf_count = struct.unpack_from("<2I", data, 32)
    nodes, probes, styles, distances = struct.unpack_from("<4I", data, 48)
    strides = struct.unpack_from("<4I", data, 64)
    check((header, visibility, strides) == (80, 16, (36, 28, 112, 0)), "Unexpected HPRB layout")
    check(face_count == len(lump(bsp, 7)) // 20, "Probe/BSP faces differ")
    check(leaf_count == len(lump(bsp, 10)) // 28, "Probe/BSP leaves differ")
    check(nodes > 0 and probes > 0 and styles >= probes and distances == probes * 256, "Empty probe field")
    check(80 + nodes * 36 + probes * 28 + styles * 112 + distances * 4 == len(data), "Invalid table ranges")
    probe_offset = 80 + nodes * 36
    style_offset = probe_offset + probes * 28
    distance_offset = style_offset + styles * 112
    ids = set()
    largest = 0
    for i in range(probes):
        x, y, z, radius, first, count, depth = struct.unpack_from("<4f3I", data, probe_offset + i * 28)
        check(all(math.isfinite(v) for v in (x, y, z, radius)) and radius > 0, "Invalid probe geometry")
        check(first + count <= styles and count > 0 and depth == i * 256, "Invalid probe indices")
    for i in range(styles):
        style, *coefficients = struct.unpack_from("<I27f", data, style_offset + i * 112)
        check(style < 512 and style & 255 != 255, "Invalid style/category")
        check(all(math.isfinite(v) for v in coefficients), "Invalid SH coefficients")
        ids.add(style)
        largest = max(largest, max(abs(v) for v in coefficients))
    if require_high_hdr:
        check(largest > 65504, "Fixture did not retain a high HDR probe coefficient")
    for offset in range(distance_offset, len(data), 4):
        value = struct.unpack_from("<f", data, offset)[0]
        check(math.isfinite(value) and 0 <= value <= 262144, "Invalid visibility distance")
    return data, ids


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tools", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    tools = args.tools.resolve()
    output = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="primext-probes-"))
    output.mkdir(parents=True, exist_ok=True)
    check(not any(output.iterdir()), "Output directory must be empty")
    game = output / "fixture"
    maps = game / "maps"
    maps.mkdir(parents=True)
    (game / "gameinfo.txt").write_text('basedir "fixture"\ngamedir "fixture"\n', encoding="ascii")
    (game / "lights.rad").write_text("", encoding="ascii")
    wad = game / "fixture.wad"
    make_wad(wad)
    source = maps / "probe_fixture.map"
    bsp = source.with_suffix(".bsp")
    walls = [((-144,-144,-16),(144,144,0)), ((-144,-144,128),(144,144,144)),
             ((-144,-144,0),(-128,144,128)), ((128,-144,0),(144,144,128)),
             ((-128,-144,0),(128,-128,128)), ((-128,128,0),(128,144,128)),
             ((-2,-128,0),(2,-24,128)), ((-2,24,0),(2,128,128)), ((-2,-24,80),(2,24,128))]
    text = '{\n"classname" "worldspawn"\n"mapversion" "220"\n'
    text += f'"wad" "{wad.as_posix()}"\n' + "".join(brush(a,b) for a,b in walls) + "}\n"
    text += '{\n"classname" "info_player_start"\n"origin" "-64 0 32"\n}\n'
    text += '{\n"classname" "light"\n"origin" "-64 0 80"\n"_light" "255 32 8 100000000"\n}\n'
    text += '{\n"classname" "light"\n"origin" "64 0 80"\n"_light" "0 255 0 1000"\n"style" "32"\n"targetname" "switchable"\n}\n'
    source.write_text(text, encoding="ascii")
    step = 0

    def run(tool, *options):
        nonlocal step
        exe = tools / tool
        if not exe.is_file():
            exe = exe.with_suffix(".exe")
        result = subprocess.run([str(exe), *options, str(source)], cwd=game,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=600)
        step += 1
        log = output / f"{step:02}-{tool}.log"
        log.write_bytes(result.stdout)
        check(result.returncode == 0, f"{tool} failed: {log}\n{result.stdout[-5000:].decode(errors='replace')}")

    print(f"Fixture/logs: {output}", flush=True)
    for tool, options in (("pxcsg", ("-nowadtextures",)), ("pxbsp", ()), ("pxvis", ())):
        run(tool, "-threads", "1", *options)
    geometry = bsp.read_bytes()
    options = ("-hdr", "-bounce", "0", "-hdrprobe-rays", "64", "-hdrprobe-minstep", "16")
    run("pxrad", "-threads", "1", *options)
    first = bsp.read_bytes()
    data, styles = parse_field(first)
    check(32 in styles, "Switchable style was lost")
    ldr_probes = lump(first, 4, extra=True)
    check(ldr_probes, "Legacy ambient cubes were not retained")
    bsp.write_bytes(geometry)
    run("pxrad", "-threads", "1", *options, "-hdrprobe-budget", "64")
    bounded, _ = parse_field(bsp.read_bytes(), require_high_hdr=False)
    check(struct.unpack_from("<I", bounded, 52)[0] <= 64, "Adaptive refinement exceeded the probe budget")
    bsp.write_bytes(geometry)
    run("pxrad", "-threads", "2", *options)
    second_data, _ = parse_field(bsp.read_bytes())
    check(data == second_data, "Probe bake depends on worker count")
    bsp.write_bytes(geometry)
    run("pxrad", "-threads", "1", *options, "-nohdrprobes")
    without = bsp.read_bytes()
    check(b"HPRB" not in chunks(without) and b"HLMP" in chunks(without), "Probe opt-out affected HDR lightmaps")
    check(lump(without, 4, extra=True) == ldr_probes, "HDR probe baking modified legacy ambient cubes")
    bsp.write_bytes(first)
    run("pxrad", "-threads", "1", "-bounce", "0")
    check(b"HPRB" not in chunks(bsp.read_bytes()), "LDR rebake retained stale HDR probes")
    print("PASS: HDR probe bake, budget-limited refinement, styles, worker determinism, independent opt-out, LDR preservation and stale-chunk removal")


if __name__ == "__main__":
    main()
