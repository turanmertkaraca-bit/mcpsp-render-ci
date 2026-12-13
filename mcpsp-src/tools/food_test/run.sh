#!/bin/sh
# Host-side proof of the 1.7.10 FoodStats arithmetic (g++, not PSP).
# Rebuilds food_test.cpp by extracting the real FoodStats implementation from
# player.cpp, so the test can never drift from the shipped code.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
exec python3 "$HERE/gen.py"
