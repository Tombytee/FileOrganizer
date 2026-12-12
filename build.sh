#!/bin/sh
# Builds dist/FileOrganizer-Setup.exe (+ .sha256). Needs: g++-mingw-w64-x86-64 and nsis.
# UPDATE_REPO=owner/name tells the app where to look for new releases and where feedback goes (the GitHub workflow sets it).
# FEEDBACK_EMAIL (optional) adds a "Send by email instead" link for people without a GitHub account.
set -e
cd "$(dirname "$0")"
VERSION=$(tr -d ' \r\n' < VERSION)
mkdir -p build dist
cat > build/version.h <<H
#define APP_VERSION L"$VERSION"
#define UPDATE_REPO L"$(printf %s "${UPDATE_REPO:-}" | tr -cd 'A-Za-z0-9._/-')"
#define FEEDBACK_EMAIL L"$(printf %s "${FEEDBACK_EMAIL:-}" | tr -cd 'A-Za-z0-9._%+@-')"
#define VER_NUM $(echo "$VERSION" | awk -F. '{printf "%d,%d,%d,0", $1, $2, $3}')
#define VER_STR "$VERSION"
H
x86_64-w64-mingw32-windres -I res -I build res/app.rc build/app.res.o
x86_64-w64-mingw32-g++-posix -std=c++17 -O2 -Wall -Wextra -municode -mwindows -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -Ibuild \
  -static -s -Wl,--dynamicbase,--nxcompat,--high-entropy-va \
  src/main.cpp src/engine.cpp src/updater.cpp src/feedback.cpp build/app.res.o -o build/FileOrganizer.exe \
  -lgdiplus -lgdi32 -luser32 -lshell32 -lole32 -luuid -ladvapi32 -lwinhttp -lbcrypt
makensis -V2 -DVERSION="$VERSION" installer/installer.nsi
(cd dist && sha256sum FileOrganizer-Setup.exe > FileOrganizer-Setup.exe.sha256)
echo "Built version $VERSION"
