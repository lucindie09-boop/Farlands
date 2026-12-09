#!/usr/bin/env python3
"""The fast loop: build one engine-free test against a prebuilt test_main.o and run it.

`scons test` is the end-of-batch check because it also compiles the extension-only
files and the whole suite in one binary. While iterating on a single test, that is
most of a minute spent on files nobody changed. This script keeps the test binary's
objects under `build/quick/`, builds `tests/test_main.cpp` once, and after that
compiles only the test source that changed and links it against the cached objects.

    py -3 tools/quick_check.py                 # every engine-free test
    py -3 tools/quick_check.py test_mining     # one test (also: mining, mining.cpp)
    py -3 tools/quick_check.py --jobs 4 --list # fewer compiles; show what would run

The object list mirrors SConstruct's test target: the parsed `shared_sources` plus
the sources that target compiles itself. It is not a second hand-written copy of
the list, so a source added to SConstruct is picked up here without an edit.

One line per test and a total with the measured wall time. Exit 1 if any test
fails. It runs from the repo root, because the tests open `data/`.

An object is rebuilt when the source is newer than it OR any header that source
includes, directly or through another project header, is newer. Without that the
loop would link an object built against an old `src/core/base_types.hpp` and print
PASS for code that no longer compiles.

A few tests assume the shared suite's global state. The block registry is loaded by
an earlier test file, and the first block registered in an empty registry gets id 0,
which is `BlockIDs::AIR`; built alone, `test_mining`, `test_terrain_cache_writer` and
`test_worldgen_loader` therefore fail. That is the suite's order dependence, not the
change under test, and `bin/run_tests` (all test files in one binary) is the check
that decides. The summary says so when anything fails.
"""

import argparse
import concurrent.futures
import glob
import os
import re
import shutil
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TESTS = os.path.join(ROOT, "tests")
BUILD = os.path.join(ROOT, "build", "quick")
OBJ_DIR = os.path.join(BUILD, "obj")
BIN_DIR = os.path.join(BUILD, "bin")
WINDOWS = sys.platform == "win32"

# The test target compiles these itself: they are either not in shared_sources or
# not shared with any other target. See SConstruct's test_env block.
EXTRA_SOURCES = [
    "src/core/chunk_data.cpp",
    "src/core/terrain_cache_format.cpp",
    "src/core/terrain_cache_key.cpp",
    "src/core/terrain_cache_manifest.cpp",
    "src/core/terrain_cache_reader.cpp",
    "src/core/terrain_cache_writer.cpp",
    "src/lighting/light_propagator.cpp",
    "src/lighting/light_propagator_sky.cpp",
    "src/render/crosshair_shape.cpp",
    "src/ui/item_names.cpp",
    "tests/mesh_manager_stub.cpp",
]

# The test env is cloned from godot-cpp's, so two shared sources that include
# `godot_bindings/convert.hpp` compile against godot-cpp's headers and defines even
# though nothing in the test binary calls the engine. Same includes and defines here.
GODOT_CPP_INCLUDES = ["-Igodot-cpp/gdextension", "-Igodot-cpp/include",
                      "-Igodot-cpp/gen/include"]
GODOT_CPP_DEFINES = ["-DTYPED_METHOD_BIND", "-DNOMINMAX", "-DWINDOWS_ENABLED",
                     "-D_HAS_EXCEPTIONS=0", "-DTHREADS_ENABLED", "-DHOT_RELOAD_ENABLED",
                     "-DGDEXTENSION"]
COMMON_FLAGS = (["-std=c++17", "-O2", "-DDEBUG_ENABLED", "-DDOCTEST_NO_MULTITHREADED",
                 "-DNDEBUG"] + GODOT_CPP_DEFINES +
                ["-Isrc", "-Itests", "-I."] + GODOT_CPP_INCLUDES)
MSVC_FLAGS = (["/nologo", "/c", "/std:c++17", "/MT", "/O2", "/DDEBUG_ENABLED",
               "/DDOCTEST_NO_MULTITHREADED", "/DNDEBUG", "/utf-8"] + GODOT_CPP_DEFINES +
              ["/Isrc", "/Itests", "/I."] +
              [inc.replace("-I", "/I") for inc in GODOT_CPP_INCLUDES])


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
    for pattern in ("C:/Program Files*/Microsoft Visual Studio/*/*/VC/Auxiliary/Build/vcvars64.bat",
                    "C:/Program Files*/Microsoft Visual Studio/*/VC/Auxiliary/Build/vcvars64.bat"):
        found = sorted(glob.glob(pattern))
        if found:
            return found[-1]
    return None


def msvc_environment():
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
        self.kind = kind
        self.name = name
        self.exe = exe
        self.env = env

    def compile_command(self, source, obj):
        if self.kind == "gnu":
            return [self.exe] + COMMON_FLAGS + ["-pthread", "-c", source, "-o", obj]
        return [self.exe] + MSVC_FLAGS + ["/Fo" + obj, source]

    def link_command(self, response, exe):
        if self.kind == "gnu":
            return [self.exe, "@" + response, "-pthread", "-o", exe]
        return [self.exe, "/nologo", "@" + response, "/Fe:" + exe]


def pick_compiler():
    # The fast loop must run the tests the compiler `scons test` uses: a different
    # one is a different binary, and `test_base_types` is already known to see a
    # different AABB extent from clang -O2 than from MSVC or clang -O0.
    if WINDOWS:
        env = msvc_environment()
        # `cl` has no extension here, and CreateProcess does not use PATHEXT: the
        # full path `shutil.which` resolves is the one subprocess can run.
        exe = None if env is None else shutil.which("cl", path=env.get("PATH", ""))
        if exe:
            return Compiler("msvc", "cl", exe, env)
    for name in ("g++", "clang++"):
        exe = shutil.which(name)
        if exe:
            return Compiler("gnu", name, exe)
    for candidate in ("C:/Program Files/LLVM/bin/clang++.exe",
                      "C:/Program Files (x86)/LLVM/bin/clang++.exe"):
        if os.path.exists(candidate):
            return Compiler("gnu", "clang++", candidate)
    return None


def shared_sources():
    """The `shared_sources` list literal out of SConstruct, read not copied."""
    try:
        with open(os.path.join(ROOT, "SConstruct"), encoding="utf-8-sig") as handle:
            text = handle.read()
    except OSError:
        return []
    match = re.search(r"^shared_sources\s*=\s*\[(.*?)^\]", text, re.S | re.M)
    if not match:
        return []
    sources = []
    for line in match.group(1).splitlines():
        entry = re.match(r'\s*"([^"]+)"', line)
        if entry:
            sources.append(entry.group(1))
    return sources


def object_path(source):
    stem = re.sub(r"[^A-Za-z0-9]+", "_", os.path.splitext(source)[0]).strip("_")
    return os.path.join(OBJ_DIR, stem + ".obj")


def link_object(source):
    return object_path(source)


# A source plus every project header it reaches through `#include "..."`, resolved the
# way the compiler resolves them (the including file's directory first, then the tree's
# include roots). Memoised per run; the tree has a few hundred headers.
INCLUDE_LINE = re.compile(r'^\s*#\s*include\s*"([^"]+)"', re.MULTILINE)
INCLUDE_ROOTS = (ROOT, os.path.join(ROOT, "src"), TESTS)
_include_cache = {}


def quoted_includes(path):
    """The absolute paths `path` reaches through quoted includes, and `path` itself."""
    if path in _include_cache:
        return _include_cache[path]
    # Set before the recursion so a cycle (header A includes B includes A) terminates.
    _include_cache[path] = frozenset([path])
    found = {path}
    try:
        with open(path, encoding="utf-8-sig", errors="replace") as handle:
            text = handle.read()
    except OSError:
        return _include_cache[path]
    for name in INCLUDE_LINE.findall(text):
        for base in (os.path.dirname(path),) + INCLUDE_ROOTS:
            candidate = os.path.normpath(os.path.join(base, name))
            if os.path.exists(candidate):
                found.update(quoted_includes(candidate))
                break
    _include_cache[path] = frozenset(found)
    return _include_cache[path]


def needs_build(source, obj):
    """True when the object is missing, or older than its source or any header it uses."""
    if not os.path.exists(obj):
        return True
    try:
        built = os.path.getmtime(obj)
        for dep in quoted_includes(source):
            if os.path.getmtime(dep) > built:
                return True
    except OSError:
        return True
    return False


def write_tree(path):
        os.makedirs(os.path.dirname(path), exist_ok=True)


def compile_source(compiler, source):
    obj = object_path(source)
    if not needs_build(os.path.join(ROOT, source), obj):
        return source, None
    write_tree(obj)
    command = compiler.compile_command(source, obj)
    try:
        done = subprocess.run(command, cwd=ROOT, env=compiler.env,
                              capture_output=True, text=True, timeout=600)
    except (OSError, subprocess.SubprocessError) as exc:
        return source, "cannot run the compiler: %s" % exc
    if done.returncode != 0:
        output = (done.stdout + done.stderr).replace("\r\n", "\n").splitlines()
        return source, "\n".join(output[-15:])
    return source, None


def requested_tests(names):
    available = sorted(os.path.basename(path)[:-4]
                       for path in glob.glob(os.path.join(TESTS, "test_*.cpp")))
    if not names:
        return available
    chosen = []
    unknown = []
    for name in names:
        stem = os.path.basename(name)
        if stem.endswith(".cpp"):
            stem = stem[:-4]
        if not stem.startswith("test_"):
            stem = "test_" + stem
        if stem in available:
            chosen.append(stem)
        else:
            unknown.append(name)
    if unknown:
        print("quick_check: no such test: %s" % ", ".join(unknown), file=sys.stderr)
    return [stem for stem in chosen if stem in available]


def godot_cpp_library():
    """The godot-cpp static library the test env inherits through `env.Clone()`.

    Two shared sources include `godot_bindings/convert.hpp`, so their objects name
    `godot::String` methods that only this library defines. It is the same trade the
    test target makes: `test_env.Append(LIBS=[])` appends nothing to the clone.
    """
    patterns = ("godot-cpp/bin/libgodot-cpp.*template_debug*.lib",
                "godot-cpp/bin/libgodot-cpp*.lib",
                "godot-cpp/bin/libgodot-cpp.*template_debug*.a",
                "godot-cpp/bin/libgodot-cpp*.a")
    for pattern in patterns:
        found = sorted(glob.glob(os.path.join(ROOT, pattern)))
        if found:
            return found[0]
    return None


def link_test(compiler, stem):
    exe = os.path.join(BIN_DIR, stem + (".exe" if WINDOWS else ""))
    write_tree(exe)
    response = os.path.join(BIN_DIR, stem + ".rsp")
    objects = [object_path(source) for source in all_sources] + [object_path("tests/test_main.cpp")]
    objects.append(object_path("tests/%s.cpp" % stem))
    library = godot_cpp_library()
    if library:
        objects.append(library)
    with open(response, "w", encoding="utf-8") as handle:
        for obj in objects:
            handle.write('"%s"\n' % obj.replace("\\", "/"))
    command = compiler.link_command(response, exe)
    try:
        done = subprocess.run(command, cwd=ROOT, env=compiler.env,
                              capture_output=True, text=True, timeout=600)
    except (OSError, subprocess.SubprocessError) as exc:
        return exe, "cannot run the linker: %s" % exc
    if done.returncode != 0:
        output = (done.stdout + done.stderr).replace("\r\n", "\n").splitlines()
        return exe, "\n".join(output[-15:])
    return exe, None


def run_test(exe, timeout):
    started = time.perf_counter()
    try:
        done = subprocess.run([exe], cwd=ROOT, capture_output=True, text=True,
                              timeout=timeout)
        elapsed = time.perf_counter() - started
        output = (done.stdout + done.stderr).replace("\r\n", "\n")
        return done.returncode == 0, elapsed, output, done.returncode
    except subprocess.TimeoutExpired:
        return False, time.perf_counter() - started, "timed out after %d s" % timeout, -1
    except OSError as exc:
        return False, time.perf_counter() - started, "cannot run: %s" % exc, -1


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("tests", nargs="*", help="test names; default is every test")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 2,
                        help="compiles at once (default: the CPU count)")
    parser.add_argument("--timeout", type=int, default=600,
                        help="seconds one test may run (default 600)")
    parser.add_argument("--list", action="store_true", help="list the tests and exit")
    args = parser.parse_args()

    chosen = requested_tests(args.tests)
    if not chosen:
        print("quick_check: no tests matched", file=sys.stderr)
        return 1
    if args.list:
        for stem in chosen:
            print(stem)
        return 0

    compiler = pick_compiler()
    if compiler is None:
        print("quick_check: no C++ compiler found (g++, clang++ or MSVC cl)",
              file=sys.stderr)
        return 2

    missing = [source for source in all_sources if not os.path.exists(os.path.join(ROOT, source))]
    if missing:
        # SConstruct filters these out (`shared_sources = [s for s in shared_sources if
        # os.path.exists(str(s))]`): a name whose file has not been written yet is a
        # note, not a reason to stop the loop.
        print("quick_check: skipping %d source(s) SConstruct names but the tree lacks: %s"
              % (len(missing), ", ".join(missing)))

    prepare_build_dir(compiler)

    started = time.perf_counter()
    sources = list(all_sources) + ["tests/test_main.cpp"]
    sources += ["tests/%s.cpp" % stem for stem in chosen]
    failures = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        futures = [pool.submit(compile_source, compiler, source) for source in sources]
        for future in concurrent.futures.as_completed(futures):
            source, error = future.result()
            if error is not None:
                failures.append((source, error))

    if failures:
        for source, error in failures:
            print("FAIL  build %s" % source)
            for line in error.splitlines():
                print("  " + line)
        print("quick_check: %d source(s) did not compile (%s)"
              % (len(failures), compiler.name))
        return 1

    passed = 0
    failed = 0
    for stem in chosen:
        exe, error = link_test(compiler, stem)
        if error is not None:
            failed += 1
            print("FAIL  %-24s link failed" % stem)
            for line in error.splitlines():
                print("  " + line)
            continue
        ok, elapsed, output, code = run_test(exe, args.timeout)
        if ok:
            passed += 1
            print("PASS  %-24s %6.2fs" % (stem, elapsed))
        else:
            failed += 1
            print("FAIL  %-24s %6.2fs  (exit %s)" % (stem, elapsed, code))
            for line in output.splitlines()[-15:]:
                print("  " + line)

    wall = time.perf_counter() - started
    print("quick_check: %d passed, %d failed, %.1fs wall" % (passed, failed, wall))
    if failed:
        print("note: a test that needs state an earlier test file leaves behind (the block"
              " registry is loaded by test_block_types_digest.cpp) fails alone; run"
              " bin/run_tests for the whole suite.")
    return 1 if failed else 0


# A change to the flags above makes every cached object stale, and a source file's
# mtime cannot say so. The signature is compared once per run; a mismatch wipes the
# object directory rather than linking half a build.
FLAG_STAMP = os.path.join(BUILD, "flags.txt")


def prepare_build_dir(compiler):
    signature = "%s|%s|%s|%s" % (compiler.kind, " ".join(COMMON_FLAGS),
                                 " ".join(MSVC_FLAGS), godot_cpp_library())
    try:
        with open(FLAG_STAMP, encoding="utf-8") as handle:
            if handle.read() == signature:
                return
    except OSError:
        pass
    shutil.rmtree(OBJ_DIR, ignore_errors=True)
    write_tree(FLAG_STAMP)
    with open(FLAG_STAMP, "w", encoding="utf-8") as handle:
        handle.write(signature)


all_sources = []


def collect_sources():
    sources = shared_sources() + EXTRA_SOURCES
    seen = set()
    unique = []
    for source in sources:
        source = source.replace("\\", "/")
        if source in seen:
            continue
        seen.add(source)
        # SConstruct drops a name whose file is not in the tree; do the same here.
        if os.path.exists(os.path.join(ROOT, source)):
            unique.append(source)
    return unique


if __name__ == "__main__":
    all_sources = collect_sources()
    sys.exit(main())
