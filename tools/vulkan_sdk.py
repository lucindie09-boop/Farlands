"""Find the Vulkan SDK and glslc, for the CMake build and the shader check.

Two questions, answered separately because they come from different installs:
the SDK root supplies the headers and the loader library V1 compiles and links
against, while glslc may live in that SDK, in another installed version, or on
PATH. `VULKAN_SDK` names the root to try first (the SDK's installer sets it);
`GLSLC` names an explicit compiler and wins over every search.

The old discovery insisted that one directory hold the headers, the library and
`Bin/glslc.exe`, and only looked under `C:/VulkanSDK`. That skipped V1 on a
machine whose SDK came from a package manager, and could not pick a compiler
that is only on PATH.
"""
import os
import shutil


def candidate_roots():
    """SDK roots to inspect, most specific first."""
    roots = []
    explicit = os.environ.get("VULKAN_SDK")
    if explicit:
        roots.append(explicit)
    if os.name == "nt":
        base = "C:/VulkanSDK"
        if os.path.isdir(base):
            # Newest first: the installer keeps old versions side by side.
            for name in sorted(os.listdir(base), reverse=True):
                roots.append(os.path.join(base, name))
    else:
        roots.extend(["/usr/local", "/usr", "/opt/vulkan", os.path.expanduser("~/vulkan")])
    return roots


def _first_existing(paths):
    for path in paths:
        if os.path.exists(path):
            return path
    return None


def library_dirs(root):
    """Directories that can hold the loader inside one SDK root."""
    if os.name == "nt":
        return [os.path.join(root, "Lib")]
    candidates = [
        os.path.join(root, "lib"),
        os.path.join(root, "lib64"),
        # Debian/Ubuntu install the loader in a multiarch directory beside /usr/lib.
        os.path.join(root, "lib", "x86_64-linux-gnu"),
        os.path.join(root, "lib", "aarch64-linux-gnu"),
    ]
    existing = [path for path in candidates if os.path.isdir(path)]
    return existing or [os.path.join(root, "lib")]


def pieces(root):
    """(header, loader library, glslc) inside one SDK root; a missing piece is None."""
    if os.name == "nt":
        header = os.path.join(root, "Include", "vulkan", "vulkan.h")
        libraries = [os.path.join(root, "Lib", "vulkan-1.lib")]
        compilers = [os.path.join(root, "Bin", "glslc.exe")]
    else:
        header = os.path.join(root, "include", "vulkan", "vulkan.h")
        libraries = [os.path.join(libdir, name)
                     for libdir in library_dirs(root)
                     for name in ("libvulkan.so", "libvulkan.so.1", "libvulkan.dylib")]
        compilers = [os.path.join(root, "bin", "glslc")]
    return (header if os.path.exists(header) else None,
            _first_existing(libraries), _first_existing(compilers))


def find_sdk():
    """The SDK root with both the headers and the loader library, or None."""
    for root in candidate_roots():
        header, library, _ = pieces(root)
        if header and library:
            return root
    return None


def find_glslc():
    """`GLSLC` when set, else the compiler inside the SDK roots, else PATH."""
    explicit = os.environ.get("GLSLC")
    if explicit:
        return explicit if os.path.exists(explicit) else shutil.which(explicit)
    for root in candidate_roots():
        _, _, compiler = pieces(root)
        if compiler:
            return compiler
    return shutil.which("glslc")
