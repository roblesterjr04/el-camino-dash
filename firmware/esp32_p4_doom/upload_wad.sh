#!/usr/bin/env bash
# Writes an IWAD into the "wad" flash partition, where the Doom firmware finds it when the TF card has none.
#
#   ./upload_wad.sh -e doom-waveshare3c4 --port /dev/cu.usbmodem… path/to/doom1.wad
#
# The partition starts at 0x410000 in both tables (partitions_32mb.csv: 28 MB, partitions_16mb.csv: 12 MB). Flash the
# firmware first (./flash.sh): it writes the partition table. Flashing the firmware again leaves the WAD alone;
# ./flash.sh --erase-first erases it.
set -euo pipefail
cd "$(dirname "$0")"

ENV="doom-waveshare3c4"
PORT=""
BAUD="921600"
WAD=""
while [[ $# -gt 0 ]]; do
  case "$1" in
    -e|--environment) ENV="$2"; shift 2 ;;
    -p|--port|--upload-port) PORT="$2"; shift 2 ;;
    -b|--baud) BAUD="$2"; shift 2 ;;
    -h|--help) sed -n '2,9p' "$0"; exit 0 ;;
    *) WAD="$1"; shift ;;
  esac
done

case "${ENV}" in
  doom-waveshare3c4) CSV=partitions_32mb.csv ;;
  doom-waveshare4c) CSV=partitions_16mb.csv ;;
  *) echo "unknown env ${ENV} (doom-waveshare3c4 | doom-waveshare4c)" >&2; exit 2 ;;
esac
[[ -n "${WAD}" && -f "${WAD}" ]] || { echo "usage: $0 -e ENV --port PORT FILE.wad" >&2; exit 2; }
[[ -n "${PORT}" ]] || { echo "--port is required (the board's USB serial port)" >&2; exit 2; }

magic="$(head -c 4 "${WAD}")"
if [[ "${magic}" != "IWAD" && "${magic}" != "PWAD" ]]; then
  echo "${WAD} is not a WAD file (header '${magic}')" >&2
  exit 1
fi

read -r OFFSET SIZE < <(awk -F, '$1 ~ /^wad/ {gsub(/ /,""); print $4, $5}' "${CSV}")
wad_bytes=$(wc -c < "${WAD}" | tr -d ' ')
if (( wad_bytes > SIZE )); then
  echo "${WAD} is ${wad_bytes} bytes; the wad partition in ${CSV} holds $((SIZE)) bytes. Use the TF card instead." >&2
  exit 1
fi

PIO_CORE="${PLATFORMIO_CORE_DIR:-$HOME/.platformio}"
ESPTOOL="${PIO_CORE}/packages/tool-esptoolpy/esptool.py"
PY="${PIO_CORE}/penv/bin/python"
[[ -x "${PY}" ]] || PY="$(command -v python3)"
if [[ ! -f "${ESPTOOL}" ]]; then
  echo "esptool not found at ${ESPTOOL}: build or flash the firmware once (./flash.sh) so PlatformIO installs it" >&2
  exit 1
fi

echo "Writing ${WAD} (${wad_bytes} bytes) at ${OFFSET} on ${PORT}"
exec "${PY}" "${ESPTOOL}" --chip esp32p4 --port "${PORT}" --baud "${BAUD}" write_flash "${OFFSET}" "${WAD}"
