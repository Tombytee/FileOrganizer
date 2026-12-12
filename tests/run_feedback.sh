#!/bin/sh
set -e
cd "$(dirname "$0")/.."
x86_64-w64-mingw32-g++-posix -std=c++17 -O2 -Wall -Wextra -DUNICODE -D_UNICODE -static src/feedback.cpp tests/test_feedback.cpp -o /tmp/fo_fbtest.exe
env -i HOME="$HOME" PATH=/usr/bin:/bin WINEPREFIX="${WINEPREFIX:-$HOME/.wine}" WINEDEBUG=-all LANG=C.UTF-8 wine /tmp/fo_fbtest.exe
