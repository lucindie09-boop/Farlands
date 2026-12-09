#!/usr/bin/env python3
"""Compile every public header on its own, and fail on the ones that do not.

A header that compiles only because the file including it happened to include
something else first is a trap: it works in the tree and breaks the moment a new
translation unit includes it first. `src/ui/screen_stack.hpp` used `size_t`
without `<cstddef>` and compiled only because every includer had already pulled
it in.

    py -3 tools/check_headers.py            # the check; exit 1 on any failure
    py -3 tools/check_headers.py --jobs 4   # fewer compiles at once
    py -3 tools/check_headers.py --verbose  # one line per header

Compiles each `*.hpp` under `src/core`, `src/ui` and `tools/vk` alone with a
syntax-only flag, in parallel, and prints the compiler it used.

What it can catch depends on the standard library the compiler ships. MSVC's
`<array>` pulls `size_t` in transitively and libstdc++'s does not, so the missing
`<cstddef>` is reported only by the g++ path; a missing project include, a
missing `std::` header or a use of an undeclared type is caught by all of them.
Run it with g++ where one is installed for the strict answer.

The compilers are tried in this order: `g++`, `clang++`, then MSVC `cl` (through
`vcvars64.bat`). The Vulkan SDK and GLFW include directories are added when they
exist, so `tools/vk` headers can be compiled alone.
"""

import argparse
import concurrent.futures
import glob
import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HEADER_DIRS = ("src/core", "src/ui", "tools/vk")
WINDOWS = sys.platform == "win32"


def newest_vulkan_sdk():
    """The Vulkan SDK directory SConstruct would pick."""
    candidates = []
    if os.environ.get("VULKAN_SDK"):
        candidates.append(os.environ["VULKAN_SDK"])
    root = "C:/VulkanSDK"
    if os.path.isdir(root):
        for name in sorted(os.listdir(root), reverse=True):
            candidates.append(os.path.join(root, name))
    for cand in candidates:
        if os.path.exists(os.path.join(cand, "Include", "vulkan", "vulkan.h")):
            return cand
    return None


def glfw_dir():
    cand = os.environ.get("GLFW_DIR", "C:/glfw-3.5.1")
    if os.path.exists(os.path.join(cand, "include", "GLFW", "glfw3.h")):
        return cand
    return None


def find_vcvars():
    """The vcvars64.bat of the newest Visual Studio with C++ tools."""
    vswhere = os.path.join(os.environ.get("ProgramFiles(x86)", "C:/Program Files (x86)"),
                           "Microsoft Visual Studio", "Installer", "vswhere.exe")
    if os.path.exists(vswhere):
        try:
            done = subprocess.run(
                [vswhere, "-latest", "-products", "*",
                 "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
                 "-property", "installationPath"],
                capture_output=True, text=True, timeout=60)
            path = done.stdout.strip().splitlines()
            if path:
                bat = os.path.join(path[0], "VC", "Auxiliary", "Build", "vcvars64.bat")
                if os.path.exists(bat):
                    return bat
        except (OSError, subprocess.SubprocessError):
            pass
    patterns = [
        "C:/Program Files*/Microsoft Visual Studio/*/*/VC/Auxiliary/Build/vcvars64.bat",
        "C:/Program Files*/Microsoft Visual Studio/*/VC/Auxiliary/Build/vcvars64.bat",
    ]
    for pattern in patterns:
        found = sorted(glob.glob(pattern))
        if found:
            return found[-1]
    return None


def msvc_environment():
    """Run vcvars64.bat once and keep the environment it sets."""
    bat = find_vcvars()
    if bat is None:
        return None
    try:
        done = subprocess.run('call "{}" >nul && set'.format(bat), shell=True,
                              capture_output=True, text=True, timeout=180)
    except (OSError, subprocess.SubprocessError):
        return None
    if done.returncode != 0:
        return None
    env = dict(os.environ)
    for line in done.stdout.splitlines():
        key, sep, value = line.partition("=")
        if sep and key and "=" not in key:
            env[key] = value
    return env


class Compiler:
    def __init__(self, kind, name, exe, env=None):
        self.kind = kind          # "gnu" or "msvc"
        self.name = name          # what the summary line says
        self.exe = exe
        self.env = env

    def command(self, header, includes):
        if self.kind == "gnu":
            return [self.exe, "-std=c++17", "-fsyntax-only", "-x", "c++"] + \
                   ["-I" + inc for inc in includes] + [header]
        return [self.exe, "/nologo", "/Zs", "/TP", "/std:c++17", "/utf-8"] + \
               ["/I" + inc for inc in includes] + [header]


def pick_compiler():
    for name in ("g++", "clang++"):
        exe = shutil.which(name)
        if exe:
            return Compiler("gnu", name, exe)
    # A clang++ installed but not on PATH is still the strictest local compiler.
    for candidate in ("C:/Program Files/LLVM/bin/clang++.exe",
                      "C:/Program Files (x86)/LLVM/bin/clang++.exe"):
        if os.path.exists(candidate):
            return Compiler("gnu", "clang++", candidate)
    if WINDOWS:
        env = msvc_environment()
        if env is not None and shutil.which("cl", path=env.get("PATH", "")):
            return Compiler("msvc", "cl", "cl", env)
    return None


# A file that is included at the bottom of its parent is not a header in its own right,
# and compiling it alone can only fail. `chunk_map_inline.hpp` says as much in its own
# `#error`. Every other header in the three directories is held to the rule.
NOT_ALONE = {
    "src/core/chunk_map_inline.hpp":
        "included at the bottom of chunk_map.hpp, which its #error requires",
}


def headers():
    found = []
    for directory in HEADER_DIRS:
        base = os.path.join(ROOT, directory)
        for path in sorted(glob.glob(os.path.join(base, "**", "*.hpp"), recursive=True)):
            rel = os.path.relpath(path, ROOT).replace(os.sep, "/")
            if rel not in NOT_ALONE:
                found.append(rel)
    return found


def compile_one(compiler, header, includes):
    command = compiler.command(header, includes)
    try:
        done = subprocess.run(command, cwd=ROOT, env=compiler.env,
                              capture_output=True, text=True, timeout=300)
    except subprocess.TimeoutExpired:
        return header, ["timed out after 300 s"], command
    except OSError as exc:
        return header, ["cannot run the compiler: %s" % exc], command
    if done.returncode == 0:
        return header, None, command
    output = (done.stdout + done.stderr).replace("\r\n", "\n").splitlines()
    # The first lines that name an error say more than the banner before them.
    errors = [line for line in output if " error" in line or "fatal error" in line]
    return header, (errors or output)[:6], command


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 2,
                        help="headers compiled at once (default: the CPU count)")
    parser.add_argument("--verbose", action="store_true", help="one line per header")
    args = parser.parse_args()

    compiler = pick_compiler()
    if compiler is None:
        print("check_headers: no C++ compiler found (g++, clang++ or MSVC cl)",
              file=sys.stderr)
        return 2

    includes = [os.path.join(ROOT, "src"), ROOT]
    sdk = newest_vulkan_sdk()
    if sdk:
        includes.append(os.path.join(sdk, "Include"))
    glfw = glfw_dir()
    if glfw:
        includes.append(os.path.join(glfw, "include"))

    found = headers()
    failures = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        futures = {pool.submit(compile_one, compiler, header, includes): header
                   for header in found}
        for future in concurrent.futures.as_completed(futures):
            header, errors, command = future.result()
            if errors is None:
                if args.verbose:
                    print("ok  " + header)
            else:
                failures.append((header, errors, command))

    failures.sort(key=lambda item: item[0])
    for header, errors, command in failures:
        print("FAIL " + header)
        for line in errors:
            print("  " + line.strip())

    if failures:
        print("check_headers: %d of %d headers failed (%s)"
              % (len(failures), len(found), compiler.name))
        return 1
    print("check_headers: %d headers compile alone (compiler %s)"
          % (len(found), compiler.name))
    return 0


if __name__ == "__main__":
    sys.exit(main())
