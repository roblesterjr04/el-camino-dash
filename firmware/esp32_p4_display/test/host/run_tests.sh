#!/usr/bin/env bash
# Host tests for the display firmware's portable parts (no board needed).
set -euo pipefail
cd "$(dirname "$0")"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
c++ -std=c++17 -Wall -Wextra -Werror -O1 -o "$out/test_pad_hid" test_pad_hid.cpp ../../src/pad_hid.cpp
"$out/test_pad_hid"
