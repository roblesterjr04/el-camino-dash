#!/bin/sh
# Host tests of the plain C++ parts: sh run_tests.sh
set -e
cd "$(dirname "$0")"
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
c++ -std=c++17 -O1 -fsanitize=address,undefined -Wall -Wno-unknown-attributes -Wno-ignored-attributes test_color_gain.cpp -o "$T/t"
"$T/t"
