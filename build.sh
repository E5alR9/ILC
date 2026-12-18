#!/bin/sh
# Cross-builds Sandogh.exe (32-bit, runs on Windows 7 and newer, 32- and 64-bit) with mingw-w64.
#   apt-get install mingw-w64 && ./build.sh
set -e
cd "$(dirname "$0")"
mkdir -p build dist
FLAGS="-std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0601 -municode -mwindows -static -s"
LIBS="-lusp10 -lcomdlg32 -lcomctl32 -lgdi32 -luser32 -lkernel32"
for ARCH in i686 x86_64; do
  ${ARCH}-w64-mingw32-windres -I res res/app.rc -O coff -o build/res-${ARCH}.o
  ${ARCH}-w64-mingw32-g++ $FLAGS src/core.cpp src/ui.cpp src/app.cpp src/prince.cpp build/res-${ARCH}.o -o build/Sandogh-${ARCH}.exe $LIBS
done
cp build/Sandogh-i686.exe dist/Sandogh.exe
ls -la build/*.exe dist/Sandogh.exe
