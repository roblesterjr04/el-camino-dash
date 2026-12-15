#!/usr/bin/env bash
# Builds tools/doom_preview/build/doom_preview: the firmware's doomgeneric build and scaler, with a headless back end.
# The engine is the copy firmware/esp32_p4_doom fetches (run one PlatformIO build there first), or DOOMGENERIC_DIR.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
fw="${here}/../../firmware/esp32_p4_doom"
dg="${DOOMGENERIC_DIR:-${fw}/.pio/doomgeneric/doomgeneric}"
if [[ ! -f "${dg}/doomgeneric.h" ]]; then
  echo "doomgeneric not found at ${dg}: run 'pio run -e doom-waveshare3c4' in firmware/esp32_p4_doom once, or set DOOMGENERIC_DIR" >&2
  exit 1
fi
CC="${CC:-cc}"
out="${here}/build"
mkdir -p "${out}/obj"
srcs=()
for f in "${dg}"/*.c; do
  case "$(basename "$f")" in
    doomgeneric_*.c|i_allegro*.c|i_sdl*.c|w_file_posix.c) continue ;;
  esac
  srcs+=("$f")
done
flags=(-O2 -w -DFEATURE_SOUND=1 -DCMAP256=1 -DDOOMGENERIC_RESX=320 -DDOOMGENERIC_RESY=200 -I"${dg}" -I"${fw}/src")
objs=()
for f in "${srcs[@]}" "${fw}/src/doom_scale.c" "${fw}/src/doom_sound.c" "${here}/host.c"; do
  o="${out}/obj/$(basename "${f%.c}").o"
  if [[ ! -f "$o" || "$f" -nt "$o" ]]; then
    "${CC}" "${flags[@]}" -c "$f" -o "$o"
  fi
  objs+=("$o")
done
"${CC}" -o "${out}/doom_preview" "${objs[@]}" -lm
echo "built ${out}/doom_preview"
