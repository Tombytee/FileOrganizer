#!/bin/sh
# Builds the updater tests and runs them against a throwaway local "GitHub" (tests/fake_release.py) under Wine.
set -e
cd "$(dirname "$0")/.."
x86_64-w64-mingw32-g++-posix -std=c++17 -O2 -Wall -Wextra -municode -DUNICODE -D_UNICODE -static src/updater.cpp tests/test_updater.cpp -o /tmp/fo_uptest.exe -lwinhttp -lbcrypt
W="env -i HOME=$HOME PATH=/usr/bin:/bin WINEPREFIX=${WINEPREFIX:-$HOME/.wine} WINEDEBUG=-all LANG=C.UTF-8"
$W wine /tmp/fo_uptest.exe
for s in newer same badhash notfound nohash; do
  python3 tests/fake_release.py $s 8765 & srv=$!
  sleep 1
  echo "--- $s"; $W FILEORG_UPDATE_API=http://127.0.0.1:8765/api wine /tmp/fo_uptest.exe $s | tail -2
  kill $srv 2>/dev/null; wait $srv 2>/dev/null || true
done
