"""Verify HDR vertex baking with user-built map tools and a supplied studio model.

python tests/hdr_vertexlight_integration.py --tools <devkit> --model <embedded-texture.mdl>
Copies the model into an isolated generated fixture; does not modify game assets
or build PrimeXT. Use a small, closed, vertex-lightable model with valid normals.
"""
import argparse
import math
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile

from hdr_lightmap_integration import check, chunks, lump, make_map, make_wad


def verify(bsp):
    extensions = chunks(bsp)
    check(b"HVLT" in extensions, "No HVLT chunk: use updated pxrad and a vertex-lightable studio model")
    version, flags, data = extensions[b"HVLT"]
    check((version, flags) == (1, 0), "Unexpected HVLT version")
    fmt, models, stride, table, samples, vertices = struct.unpack_from("<6I", data)
    check((fmt, stride, table) == (1, 272, 24), "Unexpected HVLT layout")
    check(samples == 24 + models * 272 and len(data) == samples + vertices * 96, "Invalid HVLT ranges")
    legacy = lump(bsp, 9, extra=True)
    ident, old_version, old_models = struct.unpack_from("<4sii", legacy)
    check((ident, old_version, old_models) == (b"VLIT", 1, models), "VLIT/HVLT cache tables differ")
    next_vertex = 0
    populated = 0
    styles_seen = set()
    for cache in range(models):
        entry = table + cache * stride
        crc, count, first, styles = struct.unpack_from("<3I4s", data, entry)
        check(first == next_vertex, "Noncontiguous HDR vertex samples")
        offset = struct.unpack_from("<i", legacy, 12 + cache * 4)[0]
        if not count:
            continue
        check(offset >= 0, "HDR cache has no legacy binding")
        old_crc, old_count, old_styles = struct.unpack_from("<Ii4s", legacy, offset)
        check((crc, count, styles) == (old_crc, old_count, old_styles), "CRC/count/styles mismatch")
        check(data[entry + 16:entry + 272] == legacy[offset + 12:offset + 268], "Submodel mapping mismatch")
        styles_seen.update(styles.split(b"\xff", 1)[0])
        for vertex in range(count):
            for style in range(4):
                values = struct.unpack_from("<6f", data, samples + (first + vertex) * 96 + style * 24)
                check(all(math.isfinite(value) for value in values), "Invalid HDR sample")
                check(all(value >= 0 for value in values[:3]), "Negative irradiance")
                check(sum(value * value for value in values[3:]) <= 1.001, "Invalid world direction")
        populated += 1
        next_vertex += count
    check(next_vertex == vertices and populated >= 2, "Two static instances were not baked")
    check(0 in styles_seen, "Default lighting style missing")
    return data, legacy


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tools", type=Path, required=True)
    parser.add_argument("--model", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    tools, model = args.tools.resolve(), args.model.resolve()
    check(model.is_file(), "Studio model not found")
    output = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="primext-hvlt-"))
    output.mkdir(parents=True, exist_ok=True)
    check(not any(output.iterdir()), "Output directory must be empty")
    game = output / "fixture"
    maps, models = game / "maps", game / "models"
    maps.mkdir(parents=True)
    models.mkdir()
    model_header = model.read_bytes()[:184]
    check(len(model_header) == 184 and struct.unpack_from("<4si", model_header) == (b"IDST", 10),
          "Fixture requires a GoldSrc studio model")
    check(struct.unpack_from("<i", model_header, 180)[0] > 0, "Fixture requires embedded model textures")
    shutil.copyfile(model, models / "fixture.mdl")
    (game / "gameinfo.txt").write_text('basedir "fixture"\ngamedir "fixture"\n', encoding="ascii")
    (game / "lights.rad").write_text("", encoding="ascii")
    wad = game / "fixture.wad"
    make_wad(wad)
    source = maps / "vertex_fixture.map"
    make_map(source, wad)
    with source.open("a", encoding="ascii") as file:
        for x, angle in ((-64, 0), (64, 90)):
            file.write('{\n"classname" "env_static"\n"model" "models/fixture.mdl"\n'
                       f'"origin" "{x} -32 32"\n"angles" "0 {angle} 0"\n"spawnflags" "4"\n}}\n')
    bsp = source.with_suffix(".bsp")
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
        check(result.returncode == 0, f"{tool} failed; see {log}\n{result.stdout[-5000:].decode(errors='replace')}")

    print(f"Fixture/logs: {output}", flush=True)
    for tool, options in (("pxcsg", ("-nowadtextures",)), ("pxbsp", ()), ("pxvis", ())):
        run(tool, "-threads", "1", *options)
    geometry = bsp.read_bytes()
    run("pxrad", "-threads", "1", "-hdr", "-nohdrprobes", "-bounce", "0")
    first = bsp.read_bytes()
    hdr, legacy = verify(first)
    bsp.write_bytes(geometry)
    run("pxrad", "-threads", "2", "-hdr", "-nohdrprobes", "-bounce", "0")
    threaded, threaded_legacy = verify(bsp.read_bytes())
    check(hdr == threaded and legacy == threaded_legacy, "Vertex output depends on worker count")
    bsp.write_bytes(first)
    run("pxrad", "-threads", "1", "-bounce", "0")
    ldr = bsp.read_bytes()
    check(b"HVLT" not in chunks(ldr), "LDR rebake retained stale HDR vertex data")
    check(legacy == lump(ldr, 9, extra=True), "HDR baking changed VLIT output")
    print("PASS: HVLT/VLIT bindings, two instances, rotated submodels, worker determinism and LDR compatibility")


if __name__ == "__main__":
    main()
