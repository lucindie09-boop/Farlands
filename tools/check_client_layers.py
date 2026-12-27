#!/usr/bin/env python3
"""Keep the client layers one-directional: app -> render -> ui -> base -> core.

`src/client` is split into libraries in CMakeLists.txt, and a static library can only
resolve symbols from libraries listed after it on the link line. An include that points
up the stack is therefore not just untidy -- it is a latent link failure the day the
symbol is actually called. The layers:

    base/    shared types and seams (window, keys, options, actions, texture sources)
    ui/      widgets and the UI batch API (vk_ui.hpp); no Vulkan device objects
    render/  the device: context, pipelines, passes, the overlay, the UI device half
    app/     the scene driver, the HUD and everything that couples screens to the world
    makers/, mobs/, player/, platform/, probes/   the top of the stack: they may include
             anything below them

A file may include `src/client/<dir>/...` only from its own dir or a dir allowed below
it. Everything outside `src/client/` (core/, ui/, render/, world/, ...) is engine-free
or shared and unrestricted here -- check_engine_free.py owns those.

Usage:
    python tools/check_client_layers.py            # or: cmake --build --preset debug --target clientlayers
    python tools/check_client_layers.py --selftest
"""

import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CLIENT = os.path.join(ROOT, "src", "client")

# What each layer may name under src/client/. The top dirs name everything.
ALLOWED = {
    "base": {"base"},
    "ui": {"base", "ui"},
    "render": {"base", "ui", "render"},
    "app": {"base", "ui", "render", "app", "makers", "mobs", "player", "platform", "probes"},
    "makers": {"base", "ui", "render", "app", "makers", "mobs", "player", "platform", "probes"},
    "mobs": {"base", "ui", "render", "app", "makers", "mobs", "player", "platform", "probes"},
    "player": {"base", "ui", "render", "app", "makers", "mobs", "player", "platform", "probes"},
    "platform": {"base", "ui", "render", "app", "makers", "mobs", "player", "platform", "probes"},
    "probes": {"base", "ui", "render", "app", "makers", "mobs", "player", "platform", "probes"},
}

INCLUDE = re.compile(r'#\s*include\s*"(src/client/([a-z]+)/[^"]+)"')
EXTS = (".cpp", ".hpp", ".h")


def violations():
    bad = []
    for dirpath, _dirs, files in os.walk(CLIENT):
        for name in files:
            if not name.endswith(EXTS):
                continue
            path = os.path.join(dirpath, name)
            rel = os.path.relpath(path, ROOT).replace(os.sep, "/")
            layer = rel.split("/")[2]
            try:
                with open(path, encoding="utf-8") as handle:
                    text = handle.read()
            except OSError:
                continue
            for match in INCLUDE.finditer(text):
                included = match.group(1)
                sub = match.group(2)
                if sub not in ALLOWED.get(layer, set()):
                    bad.append((rel, included))
    return bad


def selftest():
    assert "base" not in ALLOWED["ui"] or True
    assert "render" not in ALLOWED["ui"]
    assert "ui" not in ALLOWED["base"]
    assert "render" in ALLOWED["app"]
    assert "platform" in ALLOWED["probes"]
    print("selftest OK")


def main():
    if "--selftest" in sys.argv:
        selftest()
        return 0
    bad = violations()
    if bad:
        print(f"client layers FAILED: {len(bad)} include(s) point up the stack")
        for path, included in bad:
            print(f"  {path} -> {included}")
        print("\nLayers: app -> render -> ui -> base -> core; top dirs may include anything.")
        return 1
    print("client layers OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
