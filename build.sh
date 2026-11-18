#!/bin/sh
# Build Dispatch for AmigaOS (vbcc 0.9h + NDK 3.2 + MUI 3.8 headers, 68040 with its FPU), after
# the native tests (tools/test.sh). "./build.sh fast" skips the tests. VBCC, NDK, MUI and TMP
# override the default paths.
set -e
export VBCC=${VBCC:-/opt/amiga/vbcc}
export PATH=$VBCC/bin:$PATH
NDK=${NDK:-/opt/amiga/ndk/Include_H}
MUI=${MUI:-/opt/amiga/mui/include}
cd "$(dirname "$0")"
[ "$1" = fast ] || sh tools/test.sh
CORE=$(ls core/*.c)
vc +tools/vbcc-aos68k-fpu -c99 -O2 -cpu=68040 -fpu=68040 -I. -I"$MUI" -I"$NDK" amiga/*.c $CORE -o Dispatch -lamiga -lm040
ls -l Dispatch
