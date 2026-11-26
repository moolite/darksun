#!/usr/bin/env python3
"""Build the SDL_GPU HLSL shaders and embed them as C arrays.

The shaders live in platform/sdl3/shaders/*.hlsl. With a shadercross
executable this script compiles each one to SPIR-V (Vulkan), DXIL (D3D12)
and MSL (Metal), checks the reflected resource bindings, and embeds the
selected bytecode into shader_blobs.c/.h for the build directory.

Without shadercross it embeds the committed blobs in the prebuilt directory
and refuses to do so when their MANIFEST does not match the HLSL sources
(stale prebuilt blobs must be regenerated with --refresh).

Usage:
  tools/build_shaders.py --out build/generated/shaders \
      --shadercross /path/to/shadercross
  tools/build_shaders.py --out build/generated/shaders          # prebuilt
  tools/build_shaders.py --refresh --shadercross /path/to/shadercross

The MSL entry point is "main0" (shadercross/SPIRV-Cross renames it);
SPIR-V and DXIL use "main".
"""
import argparse
import hashlib
import json
import os
import subprocess
import sys

FORMATS = (
    ("spv", "SPIRV", "SDL3_SHADER_FORMAT_SPIRV", "main"),
    ("dxil", "DXIL", "SDL3_SHADER_FORMAT_DXIL", "main"),
    ("msl", "MSL", "SDL3_SHADER_FORMAT_MSL", "main0"),
)
STAGES = {
    "vert": ("VERTEX", "SDL3_SHADER_STAGE_VERTEX"),
    "frag": ("FRAGMENT", "SDL3_SHADER_STAGE_FRAGMENT"),
}

# Binding counts the SDL_GPU pipeline expects. Keep in sync with the shaders;
# a mismatch is the classic "second texture became a storage texture" bug.
EXPECT = {
    "palette.vert": {"samplers": 0, "storage_textures": 0, "inputs": 2},
    "palette.frag": {"samplers": 2, "storage_textures": 0, "inputs": 1},
    "ui.vert": {"samplers": 0, "storage_textures": 0, "inputs": 4},
    "ui.frag": {"samplers": 3, "storage_textures": 0, "inputs": 3},
}

MANIFEST = "MANIFEST"


def repo_root():
    return os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def discover(src_dir):
    names = sorted(f[:-5] for f in os.listdir(src_dir) if f.endswith(".hlsl"))
    if not names:
        sys.exit("build_shaders: no *.hlsl in %s" % src_dir)
    for name in names:
        if name.rsplit(".", 1)[-1] not in STAGES:
            sys.exit("build_shaders: %s needs a .vert/.frag suffix" % name)
    return names


def shader_path(src_dir, name):
    return os.path.join(src_dir, name + ".hlsl")


def compile_one(shadercross, src, out, name):
    proc = subprocess.run([shadercross, src, "-o", out],
                          capture_output=True, text=True)
    if proc.returncode != 0 or not os.path.isfile(out) or \
            os.path.getsize(out) == 0:
        sys.stderr.write(proc.stdout)
        sys.stderr.write(proc.stderr)
        sys.exit("build_shaders: compiling %s failed" % name)
    return os.path.getsize(out)


def reflect_one(shadercross, src, out, name):
    proc = subprocess.run([shadercross, src, "-d", "JSON", "-o", out],
                          capture_output=True, text=True)
    if proc.returncode != 0 or not os.path.isfile(out):
        sys.stderr.write(proc.stdout)
        sys.stderr.write(proc.stderr)
        sys.exit("build_shaders: reflecting %s failed" % name)
    with open(out, "r", encoding="utf-8") as f:
        return json.load(f)


def check_reflection(name, reflected):
    want = EXPECT.get(name)
    if not want:
        return
    errors = []
    for key, expected in want.items():
        got = len(reflected.get("inputs", [])) if key == "inputs" \
            else reflected.get(key, 0)
        if got != expected:
            errors.append("%s=%s (want %s)" % (key, got, expected))
    if errors:
        sys.exit("build_shaders: %s bindings: %s" %
                 (name, ", ".join(errors)))


def source_digest(src_dir, names):
    h = hashlib.sha256()
    for name in names:
        with open(shader_path(src_dir, name), "rb") as f:
            h.update(name.encode("ascii") + b"\0" + f.read())
    return h.hexdigest()


def read_manifest(path):
    try:
        with open(path, "r", encoding="utf-8") as f:
            return f.read().strip()
    except OSError:
        return None


def write_manifest(path, digest, names):
    with open(path, "w", encoding="utf-8") as f:
        f.write("sha256 %s\n" % digest)
        for name in names:
            f.write("shader %s\n" % name)


def build_prebuilt(shadercross, src_dir, prebuilt_dir, names):
    os.makedirs(prebuilt_dir, exist_ok=True)
    for name in names:
        src = shader_path(src_dir, name)
        for ext, _fmt, _enum, _entry in FORMATS:
            out = os.path.join(prebuilt_dir, "%s.%s" % (name, ext))
            size = compile_one(shadercross, src, out, name)
            print("shaders: %-16s %-4s %6d bytes" % (name, ext, size))
        json_path = os.path.join(prebuilt_dir, name + ".json")
        reflected = reflect_one(shadercross, src, json_path, name)
        check_reflection(name, reflected)
    write_manifest(os.path.join(prebuilt_dir, MANIFEST),
                   source_digest(src_dir, names), names)


def embed(out_dir, names, fmt_dir):
    arrays = []
    entries = []
    for name in names:
        stage_key = name.rsplit(".", 1)[-1]
        _stage, stage_enum = STAGES[stage_key]
        for ext, _fmt, fmt_enum, entry in FORMATS:
            path = os.path.join(fmt_dir, "%s.%s" % (name, ext))
            with open(path, "rb") as f:
                data = f.read()
            if not data:
                sys.exit("build_shaders: %s is empty" % path)
            ident = "blob_" + name.replace(".", "_") + "_" + ext
            arrays.append((ident, data))
            entries.append((name, stage_enum, fmt_enum, entry, ident))

    header_lines = [
        "/* generated by tools/build_shaders.py — do not edit */",
        "#ifndef SDL3_SHADER_BLOBS_H",
        "#define SDL3_SHADER_BLOBS_H",
        "",
        "#include <stddef.h>",
        "",
        "typedef enum sdl3_shader_stage {",
        "    SDL3_SHADER_STAGE_VERTEX = 0,",
        "    SDL3_SHADER_STAGE_FRAGMENT = 1",
        "} sdl3_shader_stage;",
        "",
        "typedef enum sdl3_shader_format {",
        "    SDL3_SHADER_FORMAT_SPIRV = 0,",
        "    SDL3_SHADER_FORMAT_DXIL = 1,",
        "    SDL3_SHADER_FORMAT_MSL = 2",
        "} sdl3_shader_format;",
        "",
        "typedef struct sdl3_shader_blob {",
        '    const char *name;        /* "palette.vert" */',
        "    sdl3_shader_stage stage;",
        "    sdl3_shader_format format;",
        '    const char *entrypoint;  /* "main" or "main0" */',
        "    const unsigned char *data;",
        "    size_t size;",
        "} sdl3_shader_blob;",
        "",
        "extern const sdl3_shader_blob sdl3_shader_blobs[];",
        "extern const size_t sdl3_shader_blob_count;",
        "",
        "#endif",
        "",
    ]

    c_lines = [
        "/* generated by tools/build_shaders.py — do not edit */",
        '#include "shader_blobs.h"',
        "",
    ]
    for ident, data in arrays:
        c_lines.append("static const unsigned char %s[] = {" % ident)
        for i in range(0, len(data), 12):
            chunk = ", ".join("0x%02x" % b for b in data[i:i + 12])
            c_lines.append("    " + chunk + ",")
        c_lines.append("};")
        c_lines.append("")
    c_lines.append("const sdl3_shader_blob sdl3_shader_blobs[] = {")
    for name, stage_enum, fmt_enum, entry, ident in entries:
        c_lines.append('    {"%s", %s, %s, "%s", %s, sizeof %s},' %
                       (name, stage_enum, fmt_enum, entry, ident, ident))
    c_lines.append("};")
    c_lines.append("")
    c_lines.append("const size_t sdl3_shader_blob_count =")
    c_lines.append("    sizeof sdl3_shader_blobs / sizeof sdl3_shader_blobs[0];")
    c_lines.append("")

    os.makedirs(out_dir, exist_ok=True)
    with open(os.path.join(out_dir, "shader_blobs.h"), "w",
              encoding="utf-8") as f:
        f.write("\n".join(header_lines))
    with open(os.path.join(out_dir, "shader_blobs.c"), "w",
              encoding="utf-8") as f:
        f.write("\n".join(c_lines))
    print("shaders: embedded %d blobs from %s" %
          (len(entries), os.path.basename(fmt_dir)))


def main():
    root = repo_root()
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--src", default=os.path.join(root, "platform", "sdl3",
                                                  "shaders"))
    ap.add_argument("--prebuilt", default=None)
    ap.add_argument("--out", required=True)
    ap.add_argument("--shadercross", default=None)
    ap.add_argument("--refresh", action="store_true",
                    help="rewrite the committed prebuilt blobs")
    args = ap.parse_args()

    src_dir = os.path.abspath(args.src)
    prebuilt_dir = os.path.abspath(args.prebuilt or
                                   os.path.join(src_dir, "prebuilt"))
    names = discover(src_dir)
    digest = source_digest(src_dir, names)

    if args.refresh:
        if not args.shadercross:
            sys.exit("build_shaders: --refresh needs --shadercross")
        build_prebuilt(args.shadercross, src_dir, prebuilt_dir, names)
        print("shaders: refreshed %s" % prebuilt_dir)

    if args.shadercross:
        build_dir = os.path.join(args.out, "compiled")
        os.makedirs(build_dir, exist_ok=True)
        for name in names:
            src = shader_path(src_dir, name)
            for ext, _fmt, _enum, _entry in FORMATS:
                out = os.path.join(build_dir, "%s.%s" % (name, ext))
                compile_one(args.shadercross, src, out, name)
            reflected = reflect_one(args.shadercross, src,
                                    os.path.join(build_dir, name + ".json"),
                                    name)
            check_reflection(name, reflected)
        print("shaders: compiled with %s" % args.shadercross)
        fmt_dir = build_dir
    else:
        manifest = read_manifest(os.path.join(prebuilt_dir, MANIFEST))
        if manifest is None:
            sys.exit("build_shaders: %s missing; install shadercross or "
                     "run --refresh" % os.path.join(prebuilt_dir, MANIFEST))
        want = "sha256 %s" % digest
        if manifest.splitlines()[0] != want:
            sys.exit("build_shaders: prebuilt blobs are stale for the "
                     "current HLSL sources; run tools/build_shaders.py "
                     "--refresh --shadercross PATH")
        for name in names:
            for ext, _fmt, _enum, _entry in FORMATS:
                path = os.path.join(prebuilt_dir, "%s.%s" % (name, ext))
                if not os.path.isfile(path) or os.path.getsize(path) == 0:
                    sys.exit("build_shaders: missing prebuilt %s" % path)
        print("shaders: using prebuilt blobs")
        fmt_dir = prebuilt_dir

    embed(args.out, names, fmt_dir)


if __name__ == "__main__":
    main()
