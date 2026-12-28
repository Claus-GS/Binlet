#!/bin/sh
# Needs: gcc-mingw-w64-x86-64 (Ubuntu/Debian) or MSYS2's mingw-w64 gcc.
set -e
cd "$(dirname "$0")"
OUT=${1:-binlet.exe}
P=${CROSS-x86_64-w64-mingw32-}
RES=$(mktemp --suffix=.o)
${P}windres binlet.rc -O coff -o "$RES"
# 64 KB of committed stack replaces the runtime's stack probes.
${P}gcc -Os -Wall -Wextra -Wno-missing-field-initializers -Wno-cast-function-type \
  -ffreestanding -fno-stack-protector -mno-stack-arg-probe -fno-asynchronous-unwind-tables -fno-ident \
  -ffunction-sections -fdata-sections -nostdlib -s -mwindows -Wl,-e,start -Wl,--gc-sections \
  -Xlinker --stack -Xlinker 1048576,65536 -Wl,--dynamicbase,--nxcompat,--high-entropy-va \
  binlet.c "$RES" -o "$OUT" -lkernel32 -luser32 -lgdi32 -luuid
rm -f "$RES"
