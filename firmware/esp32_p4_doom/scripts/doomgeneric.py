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


# The engine's big tables are static arrays, which the linker puts in internal RAM: about 200 KB, and with that gone the
# display's loop stack and draw buffers do not fit (the center reset at boot). They become pointers that
# doomgeneric_Create() fills with calloc(): on the P4 anything over 4 KB comes from PSRAM. Nothing in the engine takes
# their sizeof. PlatformIO's "RAM:" line does not count this memory (.dram1.bss); see the .map file.
# (file, the definition, its replacement, the header's extern and its replacement, the pointer, count, element size)
BIG_TABLES = [
    ("r_plane.c", "visplane_t\t\tvisplanes[MAXVISPLANES];", "visplane_t*\t\tvisplanes;", None, "visplanes", "MAXVISPLANES"),
    ("r_plane.c", "short\t\t\topenings[MAXOPENINGS];", "short*\t\t\topenings;", None, "openings", "MAXOPENINGS"),
    ("d_loop.c", "static ticcmd_set_t ticdata[BACKUPTICS];", "static ticcmd_set_t *ticdata;", None, "ticdata", "BACKUPTICS"),
    ("r_main.c", "int\t\t\tviewangletox[FINEANGLES/2];", "int*\t\t\tviewangletox;",
     ("r_state.h", "extern int\t\tviewangletox[FINEANGLES/2];", "extern int*\t\tviewangletox;"), "viewangletox", "FINEANGLES/2"),
    ("r_main.c", "lighttable_t*\t\tzlight[LIGHTLEVELS][MAXLIGHTZ];", "lighttable_t*\t\t(*zlight)[MAXLIGHTZ];",
     ("r_main.h", "extern lighttable_t*\tzlight[LIGHTLEVELS][MAXLIGHTZ];", "extern lighttable_t*\t(*zlight)[MAXLIGHTZ];"),
     "zlight", "LIGHTLEVELS"),
    ("r_bsp.c", "drawseg_t\tdrawsegs[MAXDRAWSEGS];", "drawseg_t*\tdrawsegs;",
     ("r_bsp.h", "extern drawseg_t\tdrawsegs[MAXDRAWSEGS];", "extern drawseg_t*\tdrawsegs;"), "drawsegs", "MAXDRAWSEGS"),
    ("r_things.c", "vissprite_t\tvissprites[MAXVISSPRITES];", "vissprite_t*\tvissprites;",
     ("r_things.h", "extern vissprite_t\tvissprites[MAXVISSPRITES];", "extern vissprite_t*\tvissprites;"),
     "vissprites", "MAXVISSPRITES"),
    ("statdump.c", "static wbstartstruct_t captured_stats[MAX_CAPTURES];", "static wbstartstruct_t *captured_stats;", None,
     "captured_stats", "MAX_CAPTURES"),
]


def _replace(name, old, new):
    """One replacement in an engine file; nothing when it is already done. Stops the build if the text is not there."""
    path = os.path.join(src, name)
    with open(path, encoding="latin-1", newline="") as f:
        text = f.read()
    if new in text:
        return
    if text.count(old) != 1:
        raise SystemExit("doomgeneric: %s is not as expected (%r)" % (name, old))
    with open(path, "w", encoding="latin-1", newline="") as f:
        f.write(text.replace(old, new))


for _file, _old, _new, _extern, _name, _count in BIG_TABLES:
    _alloc = ("\nvoid elc_alloc_%s(void) { if (!%s) %s = calloc(%s, sizeof(*%s)); "
              "if (!%s) I_Error(\"no memory for %s\"); }" % (_name, _name, _name, _count, _name, _name, _name))
    _replace(_file, _old, "extern void* calloc(size_t, size_t); extern void I_Error(char *, ...);\n" + _new + _alloc)
    if _extern:
        _replace(*_extern)
_calls = "".join("\n\t{ extern void elc_alloc_%s(void); elc_alloc_%s(); }" % (t[4], t[4]) for t in BIG_TABLES)
_replace("doomgeneric.c", "    myargv = argv;", "    myargv = argv;" + _calls)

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
