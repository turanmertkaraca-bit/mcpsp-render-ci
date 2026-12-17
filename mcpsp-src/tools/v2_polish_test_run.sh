#!/bin/sh
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
g++ -std=c++11 -O1 -Wall -Wextra -I "$HERE/../src" -o /tmp/v2_polish_test "$HERE/v2_polish_test.cpp" -lm
/tmp/v2_polish_test
