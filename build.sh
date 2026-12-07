#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p dist build
compiler="${CXX:-x86_64-w64-mingw32-g++}"
resource_compiler="${WINDRES:-x86_64-w64-mingw32-windres}"
(cd src && "$resource_compiler" app.rc -O coff -o ../build/app.res)
"$compiler" -std=c++17 -O2 -Wall -Wextra -Wpedantic -Werror -municode -mwindows -static \
  -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 src/main.cpp src/overlay_renderer.cpp src/laptop_brightness.cpp build/app.res \
  -o dist/EdgeLight.exe -lcomctl32 -lshell32 -lole32 -loleaut32 -lwbemuuid -luuid -ladvapi32 -lgdi32 -luser32 -luxtheme -lshcore
echo "Built dist/EdgeLight.exe"
