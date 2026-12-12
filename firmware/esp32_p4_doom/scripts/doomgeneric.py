# PlatformIO pre-build script: fetch doomgeneric (GPL-2.0) at a pinned commit for the build.
#
# The engine is not stored in this repository (the repository is MIT / CERN-OHL; doomgeneric is GPL-2.0). It is
# cloned into .pio/doomgeneric on the first build and reused after that. The firmware binary that links it is
# GPL-2.0; see ../README.md.
#
# Also used by tools/doom_preview/build.sh through the same pinned commit (DOOMGENERIC_COMMIT below).
import os
import subprocess

Import("env")  # noqa: F821  # SCons

DOOMGENERIC_URL = "https://github.com/ozkl/doomgeneric.git"
DOOMGENERIC_COMMIT = "e257a09527062bfb986b6e5e0780839b6cbd5b71"

project_dir = env.subst("$PROJECT_DIR")  # noqa: F821
dest = os.path.join(project_dir, ".pio", "doomgeneric")
src = os.path.join(dest, "doomgeneric")


def _git(*args, cwd=None):
    subprocess.check_call(["git", *args], cwd=cwd)


def _head(path):
    try:
        return subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=path, text=True).strip()
    except Exception:
        return ""


if _head(dest) != DOOMGENERIC_COMMIT:
    print("doomgeneric: fetching %s @ %s" % (DOOMGENERIC_URL, DOOMGENERIC_COMMIT[:12]))
    if not os.path.isdir(os.path.join(dest, ".git")):
        os.makedirs(dest, exist_ok=True)
        _git("init", "-q", dest)
        _git("remote", "add", "origin", DOOMGENERIC_URL, cwd=dest)
    _git("fetch", "-q", "--depth", "1", "origin", DOOMGENERIC_COMMIT, cwd=dest)
    _git("checkout", "-q", "--force", "FETCH_HEAD", cwd=dest)

env.Append(CPPPATH=[src])  # noqa: F821

# The engine sources are compiled as project sources (build_src_filter in platformio.ini names them, so they get
# the framework's flags); this middleware quiets the 1990s C for those files only.
ENGINE_CCFLAGS = [
    "-O2",
    "-Wno-error",
    "-Wno-unused-variable",
    "-Wno-unused-but-set-variable",
    "-Wno-unused-function",
    "-Wno-pointer-sign",
    "-Wno-format",
    "-Wno-format-truncation",
    "-Wno-format-overflow",
    "-Wno-stringop-truncation",
    "-Wno-maybe-uninitialized",
    "-Wno-misleading-indentation",
    "-Wno-dangling-else",
    "-Wno-parentheses",
    "-Wno-implicit-function-declaration",
    "-Wno-incompatible-pointer-types",
    "-Wno-int-conversion",
    "-Wno-char-subscripts",
    "-Wno-address",
    "-Wno-array-bounds",
    "-Wno-enum-conversion",
    "-Wno-sign-compare",
    "-Wno-switch",
    "-Wno-type-limits",
    "-Wno-unused-value",
    "-Wno-unused-label",
    "-Wno-missing-field-initializers",
    "-Wno-old-style-declaration",
    "-Wno-implicit-fallthrough",
    "-Wno-shift-negative-value",
    "-Wno-stringop-overflow",
    "-Wno-unused-parameter",
    "-Wno-discarded-qualifiers",
]


def _engine_flags(node):
    if "doomgeneric" + os.sep + "doomgeneric" not in node.srcnode().get_abspath():
        return node
    return env.Object(node, CCFLAGS=env["CCFLAGS"] + ENGINE_CCFLAGS)  # noqa: F821


env.AddBuildMiddleware(_engine_flags)  # noqa: F821
