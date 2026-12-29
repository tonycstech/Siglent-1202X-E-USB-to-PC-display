#!/bin/sh
# Builds Scope-Display.exe (64-bit, no runtime needed). Needs g++-mingw-w64-x86-64.
set -e
cd "$(dirname "$0")"
P=x86_64-w64-mingw32
mkdir -p build
$P-windres src/app.rc -I src -O coff -o build/app.o
$P-g++ -std=c++17 -O2 -Wall -Wno-missing-field-initializers -Wno-cast-function-type -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0601 -DWINVER=0x0601 \
  -municode -mwindows -static -s -o build/Scope-Display.exe src/main.cpp build/app.o -lgdiplus -lgdi32 -lcomdlg32 -lws2_32
