"""Compile a single Tier-4 cluster .cpp using its compile_commands.json entry.

Usage: py -3 tools/.hud_check.py healthbar.cpp [more.cpp ...]
Writes objects to .objcheck/ so no sibling's .obj is touched.
"""
import json
import os
import subprocess
import sys

with open("compile_commands.json", encoding="utf-8") as handle:
    entries = json.load(handle)

by_file = {}
for entry in entries:
    name = entry["file"].replace("\\", "/").split("/")[-1]
    by_file[name] = entry

os.makedirs(".objcheck", exist_ok=True)
failed = 0
for name in sys.argv[1:]:
    entry = by_file.get(name)
    if entry is None:
        print("no entry for", name)
        failed += 1
        continue
    command = entry["command"].replace(entry["file"], os.path.abspath(entry["file"]))
    # Redirect the object file into .objcheck so the tree's build outputs stay untouched.
    command = command.replace("/Fosrc", "/Fo.objcheck" + name.replace(".cpp", ""))
    result = subprocess.run(command, shell=True, cwd=entry["directory"],
                            capture_output=True, text=True)
    errors = [line for line in (result.stdout + result.stderr).splitlines()
              if ": error " in line or ": fatal error " in line]
    if result.returncode == 0:
        print(f"{name}: OK")
    else:
        failed += 1
        print(f"{name}: {len(errors)} error(s)")
        for line in errors[:12]:
            print("   ", line)
sys.exit(1 if failed else 0)
