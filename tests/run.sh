#!/bin/sh
# Build the engine tests for Windows and run them under Wine. On Windows, just compile and run the exe.
set -e
cd "$(dirname "$0")/.."
x86_64-w64-mingw32-g++-posix -std=c++17 -O2 -Wall -Wextra -DUNICODE -D_UNICODE -static src/engine.cpp tests/test_engine.cpp -o /tmp/fo_test.exe
env -i HOME="$HOME" PATH=/usr/bin:/bin WINEPREFIX="${WINEPREFIX:-$HOME/.wine}" WINEDEBUG=-all LANG=C.UTF-8 wine /tmp/fo_test.exe
