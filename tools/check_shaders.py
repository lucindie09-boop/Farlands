#!/usr/bin/env python3
"""Compile every V1 shader, or list the ones the build compiles.

`cmake --build --preset debug` compiles `src/client/render/shaders/*.vert`, `*.frag` and `*.comp` through
glslc with the flags below. That only runs on a machine that can build V1 (the
Vulkan SDK, MSVC, GLFW), so a shader typo otherwise leaves CI green and fails
on the next local build. This runs the same glob and the same flags without a
compiler, a window library or a GPU.

    py -3 tools/check_shaders.py             # list them; exit 0
    py -3 tools/check_shaders.py --compile   # compile each to a temp .spv; exit 1 on any error
"""
import argparse
import os
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vulkan_sdk  # noqa: E402  (beside this file; same search as the build)

SHADER_DIR = os.path.join("src", "client", "render", "shaders")
FLAGS = ["-O", "--target-env=vulkan1.1", "-I", SHADER_DIR]


def shaders():
    """The files the client build compiles: the same `.vert`/`.frag`/`.comp` glob, in name order."""
    return sorted(name for name in os.listdir(SHADER_DIR)
                  if name.endswith((".vert", ".frag", ".comp")))


def compile_all(compiler, names, out_dir):
    """Compile each shader into out_dir; return (name, diagnostics) for every failure."""
    failed = []
    for name in names:
        source = os.path.join(SHADER_DIR, name)
        target = os.path.join(out_dir, name + ".spv")
        done = subprocess.run([compiler] + FLAGS + ["-o", target, source],
                              capture_output=True, text=True)
        if done.returncode != 0:
            failed.append((name, done.stderr.strip() or done.stdout.strip()))
    return failed


def main(argv):
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--compile", action="store_true",
                        help="compile each shader with glslc; exit 1 on any error")
    args = parser.parse_args(argv[1:])

    names = shaders()
    if not names:
        print("check_shaders: no .vert, .frag or .comp under %s" % SHADER_DIR)
        return 1
    print("check_shaders: %d shaders under %s" % (len(names), SHADER_DIR))
    if not args.compile:
        for name in names:
            print("  " + name)
        return 0

    compiler = vulkan_sdk.find_glslc()
    if compiler is None:
        print("check_shaders: glslc not found -- set GLSLC, VULKAN_SDK or put it on PATH",
              file=sys.stderr)
        return 1
    with tempfile.TemporaryDirectory(prefix="farlands-shaders-") as out_dir:
        failed = compile_all(compiler, names, out_dir)
        # hiz_depth.comp builds twice in CMake (the -D HIZ_MSAA variant reads
        # the multisampled depth); check that branch too.
        msaa_source = os.path.join(SHADER_DIR, "hiz_depth.comp")
        if os.path.exists(msaa_source):
            done = subprocess.run(
                [compiler] + FLAGS + ["-DHIZ_MSAA", "-o",
                                      os.path.join(out_dir, "hiz_depth_msaa.spv"),
                                      msaa_source],
                capture_output=True, text=True)
            if done.returncode != 0:
                failed.append(("hiz_depth.comp (HIZ_MSAA)",
                               done.stderr.strip() or done.stdout.strip()))
    if failed:
        for name, text in failed:
            print("check_shaders: %s failed:\n%s" % (name, text), file=sys.stderr)
        print("check_shaders: %d of %d shaders failed" % (len(failed), len(names)),
              file=sys.stderr)
        return 1
    print("check_shaders: all %d compiled with %s" % (len(names), compiler))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
