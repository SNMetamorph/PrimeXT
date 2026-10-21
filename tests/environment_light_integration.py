"""Verify HDR environment lux calibration using a generated, sky-enclosed map.

Usage: python tests/environment_light_integration.py --tools <devkit-directory>
No game assets are required. Fixture files and compiler logs are retained.
"""

import argparse
import math
from pathlib import Path
import struct
import subprocess
import tempfile

from hdr_lightmap_integration import brush, check, chunks, lump, make_wad


def make_environment_map(path, wad, sun, sky, pitch):
    # Only the floor is opaque. The entire upper hemisphere is unobstructed.
    walls = [
        ((-144, -144, -16), (144, 144, 0), "HDRTEST"),
        ((-144, -144, 128), (144, 144, 144), "sky"),
        ((-144, -144, 0), (-128, 144, 128), "sky"),
        ((128, -144, 0), (144, 144, 128), "sky"),
        ((-128, -144, 0), (128, -128, 128), "sky"),
        ((-128, 128, 0), (128, 144, 128), "sky"),
    ]
    text = '{\n"classname" "worldspawn"\n"mapversion" "220"\n'
    text += f'"wad" "{wad.as_posix()}"\n'
    text += "".join(brush(mins, maxs, texture) for mins, maxs, texture in walls) + "}\n"
    text += '{\n"classname" "info_player_start"\n"origin" "64 64 32"\n}\n'
    text += '{\n"classname" "light_environment"\n"origin" "0 0 64"\n'
    text += f'"_light" "{sun}"\n"_diffuse_light" "{sky}"\n'
    text += f'"angles" "{pitch} 0 0"\n"pitch" "{pitch}"\n"_spread" "0"\n}}\n'
    path.write_text(text, encoding="ascii")


def floor_samples(bsp):
    data = chunks(bsp)[b"HLMP"][2]
    _, face_count, table, _, samples, _ = struct.unpack_from("<6I", data)
    scale = struct.unpack_from("<f", data, 24)[0]
    faces, planes = lump(bsp, 7), lump(bsp, 1)
    results = []
    for i in range(face_count):
        start, width, height, _, styles, _ = struct.unpack_from("<IIIi4sI", data, table + i * 24)
        plane, side = struct.unpack_from("<Hh", faces, i * 20)
        normal_z = struct.unpack_from("<3f", planes, plane * 20)[2] * (-1 if side else 1)
        if start == 0xFFFFFFFF or normal_z < 0.99:
            continue
        # Sum all styles at the center of the floor face. Geometry is fixed
        # across rebakes, and there is no surface texture/albedo factor here.
        pixel = (height // 2) * width + width // 2
        color = [0.0, 0.0, 0.0]
        for slot, _ in enumerate(styles.split(b"\xff", 1)[0]):
            sample = samples + (start + slot * width * height + pixel) * 6
            for channel, value in enumerate(struct.unpack_from("<3e", data, sample)):
                color[channel] += value * scale
        results.append((i, width, height, color))
    check(results, "No illuminated floor faces found")
    return results


def illuminance(color):
    return sum(channel * weight for channel, weight in zip(color, (0.2126, 0.7152, 0.0722)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tools", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    tools = args.tools.resolve()
    output = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="primext-lux-"))
    output.mkdir(parents=True, exist_ok=True)
    check(not any(output.iterdir()), "Output directory must be empty")
    game = output / "fixture"
    maps = game / "maps"
    maps.mkdir(parents=True)
    (game / "gameinfo.txt").write_text('basedir "fixture"\ngamedir "fixture"\n', encoding="ascii")
    (game / "lights.rad").write_text("", encoding="ascii")
    wad = game / "fixture.wad"
    make_wad(wad, ("HDRTEST", "sky"))
    source = maps / "environment_fixture.map"
    bsp_path = source.with_suffix(".bsp")
    print(f"Fixture and logs: {output}", flush=True)
    step = 0

    def run(tool, *options, failure=False):
        nonlocal step
        executable = tools / tool
        if not executable.is_file():
            executable = executable.with_suffix(".exe")
        result = subprocess.run([str(executable), *options, str(source)], cwd=game,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
        step += 1
        log = output / f"{step:02}-{tool}.log"
        log.write_bytes(result.stdout)
        check((result.returncode != 0) == failure,
              f"Unexpected {tool} exit {result.returncode}; see {log}\n{result.stdout[-5000:].decode(errors='replace')}")
        return result.stdout.decode(errors="replace")

    make_environment_map(source, wad, "255 255 255 100000", "0", -90)
    run("pxcsg", "-nowadtextures", "-threads", "1")
    run("pxbsp", "-threads", "1")
    run("pxvis", "-threads", "1")
    geometry = bsp_path.read_bytes()
    common = ("-bounce", "0", "-threads", "1")

    def bake(name, sun, sky="0", pitch=-90, options=("-hdr",), expected=100000, tolerance=0.002):
        make_environment_map(source, wad, sun, sky, pitch)
        bsp_path.write_bytes(geometry)
        run("pxcsg", "-onlyents")
        log = run("pxrad", *options, *common)
        samples = floor_samples(bsp_path.read_bytes())
        for _, _, _, color in samples:
            actual = illuminance(color)
            check(math.isfinite(actual) and abs(actual - expected) <= expected * tolerance,
                  f"{name}: expected {expected:g} lux, got {actual:g} ({color})")
        print(f"PASS: {name}: {illuminance(samples[0][3]):g} lux", flush=True)
        return samples, log

    reference, _ = bake("perpendicular white sun", "255 255 255 100000")
    bake("scalar white sun", "100000")
    bake("bake gamma does not change HDR lux", "100000", options=("-hdr", "-gamma", "0.7"))
    bake("cosine law at 30 degree elevation", "255 255 255 100000", pitch=-30, expected=50000)
    bake("-delambert must not remove the HDR surface cosine", "255 255 255 100000",
         pitch=-30, options=("-hdr", "-delambert"), expected=50000)
    colored, _ = bake("sun color preserves photometric intensity", "255 245 230 100000")
    check(colored[0][3][0] > colored[0][3][1] > colored[0][3][2], "Sun color was lost")
    bake("explicit scale before -hdr", "100000", options=("-scale", "0.5", "-hdr"), expected=50000)
    bake("explicit scale after -hdr", "100000", options=("-hdr", "-scale", "0.5"), expected=50000)
    bake("explicit direct-light scale", "100000", options=("-hdr", "-dscale", "2"), expected=200000)
    bake("sky works without the sun", "0", sky="255 255 255 15000", expected=15000, tolerance=0.02)
    bake("colored sky preserves photometric intensity", "0", sky="160 190 255 15000",
         expected=15000, tolerance=0.02)
    bake("independent sun plus sky", "100000", sky="255 255 255 15000", expected=115000, tolerance=0.005)
    _, log = bake("HDR saturation is reported", "300000", expected=262016)
    check("were saturated" in log, "Missing HDR saturation warning")

    # Legacy mode still divides the RGB8 intensity by 255, applies scale 0.5,
    # and writes RGB8. 200 * 0.5 = 100 for a perpendicular white sun at gamma 1.
    make_environment_map(source, wad, "255 255 255 200", "0", -90)
    bsp_path.write_bytes(geometry)
    run("pxcsg", "-onlyents")
    run("pxrad", "-solidsky", "-gamma", "1", *common)
    bsp = bsp_path.read_bytes()
    faces, lighting = lump(bsp, 7), lump(bsp, 8)
    for index, width, height, _ in reference:
        offset = struct.unpack_from("<i", faces, index * 20 + 16)[0]
        pixel = (height // 2) * width + width // 2
        check(lighting[offset + pixel * 3:offset + pixel * 3 + 3] == bytes([100] * 3),
              "Legacy sun brightness or default LDR scale changed")
    print("PASS: legacy environment intensity and LDR default scale are unchanged", flush=True)

    # Legacy mode also retains the historical sun-to-sky gradient when
    # -solidsky is absent. For a zenith sun its hemispherical contribution is
    # 5/6 of direct normal illuminance, giving about 183 RGB8 at brightness 200.
    run("pxrad", "-gamma", "1", *common)
    bsp = bsp_path.read_bytes()
    faces, lighting = lump(bsp, 7), lump(bsp, 8)
    for index, width, height, _ in reference:
        offset = struct.unpack_from("<i", faces, index * 20 + 16)[0]
        pixel = (height // 2) * width + width // 2
        styles = faces[index * 20 + 12:index * 20 + 16].split(b"\xff", 1)[0]
        rgb = [sum(lighting[offset + (slot * width * height + pixel) * 3 + channel]
                   for slot in range(len(styles))) for channel in range(3)]
        check(all(abs(channel - 183) <= 3 for channel in rgb), "Legacy sun/sky gradient changed")
    print("PASS: legacy sun/sky gradient is unchanged", flush=True)

    original = bsp_path.read_bytes()
    log = run("pxrad", "-hdr", "-envsky", failure=True)
    check("no calibrated illuminance" in log, "Missing -envsky diagnostic")
    check(bsp_path.read_bytes() == original, "Failed command modified the BSP")
    make_environment_map(source, wad, "255 255 255 nan", "0", -90)
    run("pxcsg", "-onlyents")
    original = bsp_path.read_bytes()
    log = run("pxrad", "-hdr", *common, failure=True)
    check("invalid HDR" in log, "Invalid intensity was not diagnosed")
    check(bsp_path.read_bytes() == original, "Invalid intensity modified the BSP")
    print("All environment illuminance integration checks passed.")


if __name__ == "__main__":
    main()
