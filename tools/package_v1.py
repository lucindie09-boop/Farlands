"""Package V1 for Windows: the executable, the data, the assets, a version stamp and a log folder.

Brief 46 of the migration plan (decision D7: Windows only). The package is a folder a player can
copy: `vulkan_v1_release.exe` beside `data/`, `assets/` and `schematics/`, with `version.txt`
naming the build and an empty `logs/` the client can write into.

    py -3 tools/package_v1.py [--out dist/v1] [--exe bin/vulkan_v1_release.exe]

Exit 0 when every part is in place, 1 when something is missing. Nothing is compressed and
nothing is signed: a zip and a signature are the release job's, not this script's.
"""

import argparse
import datetime
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
# What a run needs beside the executable. `data/` is the block, recipe and biome tables; `assets/`
# holds the textures and the shaders' sources; `schematics/` is what `/paste` reads.
PARTS = ["data", "assets", "schematics"]


def git_commit() -> str:
    try:
        out = subprocess.run(["git", "rev-parse", "--short", "HEAD"], cwd=ROOT,
                             capture_output=True, text=True, check=False)
        return out.stdout.strip() or "unknown"
    except OSError:
        return "unknown"


def main() -> int:
    parser = argparse.ArgumentParser(description="Package V1 for Windows.")
    parser.add_argument("--out", default="dist/v1", help="the folder to write")
    parser.add_argument("--exe", default="bin/vulkan_v1_release.exe", help="the client to copy")
    args = parser.parse_args()

    exe = ROOT / args.exe
    if not exe.is_file():
        print(f"[v1] package: no executable at {args.exe}; build it with `cmake --build --preset release`")
        return 1

    out = ROOT / args.out
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)

    shutil.copy2(exe, out / exe.name)
    copied = [exe.name]
    for part in PARTS:
        source = ROOT / part
        if not source.is_dir():
            print(f"[v1] package: no {part}/ in the tree")
            return 1
        shutil.copytree(source, out / part)
        copied.append(part + "/")

    # The version stamp: the commit, the day and the executable's own size, so a bug report names
    # one build rather than "the latest".
    stamp = (f"Farlands V1\ncommit {git_commit()}\nbuilt {datetime.date.today().isoformat()}\n"
             f"exe {exe.name} {exe.stat().st_size} bytes\n")
    (out / "version.txt").write_text(stamp, encoding="utf-8")
    copied.append("version.txt")

    # The log folder the client writes into; an empty folder does not survive a copy, so it holds
    # a note that says what it is for.
    logs = out / "logs"
    logs.mkdir()
    (logs / "README.txt").write_text(
        "V1 writes its logs here: spikes.log from /spikes, and the run's own lines.\n",
        encoding="utf-8")
    copied.append("logs/")

    print(f"[v1] package: {args.out} -- {', '.join(copied)}")
    print(f"[v1] package: commit {git_commit()}, {exe.stat().st_size} bytes of executable")
    return 0


if __name__ == "__main__":
    sys.exit(main())
