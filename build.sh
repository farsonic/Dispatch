#!/bin/sh
# Build Dispatch for AmigaOS (vbcc 0.9h + NDK 3.2 + MUI 3.8 headers, 68040 with its FPU), after
# the native tests (tools/test.sh). "./build.sh fast" skips the tests. VBCC, NDK, MUI and TMP
# override the default paths.
set -e
export VBCC=${VBCC:-/opt/amiga/vbcc}
export PATH=$VBCC/bin:$PATH
NDK=${NDK:-/opt/amiga/ndk/Include_H}
MUI=${MUI:-/opt/amiga/mui/include}
# phase 2a: sockets (the NDK's Roadshow netinclude) and TLS (the AmiSSL 5 SDK, not in this
# repository: amiga/tls_amissl.c is built without it as a stub, and then no server can be reached)
NETINC=${NETINC:-/opt/amiga/ndk/SANA+RoadshowTCP-IP/netinclude}
AMISSL_SDK=${AMISSL_SDK:-/opt/amiga/amissl/Developer}   # where tools/setup-dev.sh puts it
[ -d "$AMISSL_SDK/include/openssl" ] || [ ! -d /home/user/farsonic/voyage/third_party/amissl-sdk/AmiSSL/Developer ] ||
  AMISSL_SDK=/home/user/farsonic/voyage/third_party/amissl-sdk/AmiSSL/Developer   # (the old place)
OBJ=${TMP:-/tmp}/dispatch-amiga
cd "$(dirname "$0")"
[ "$1" = fast ] || sh tools/test.sh
CORE=$(ls core/*.c)
AMIGA=$(ls amiga/*.c | grep -v tls_amissl.c | grep -v convert.c)
mkdir -p "$OBJ"
# AmiSSL's inline calls pass doubles in d0/d1, so no -fpu for it (it has no floating point); -O3
# lets vbcc drop OpenSSL's unused static inline functions (the SDK's README, "VBCC issues")
if [ -d "$AMISSL_SDK/include/openssl" ]; then
  vc +tools/vbcc-aos68k-fpu -c99 -O3 -cpu=68040 -DDN_AMISSL -I"$AMISSL_SDK/include" -I"$NDK" -c amiga/tls_amissl.c -o "$OBJ/tls_amissl.o"
else
  echo "build.sh: no AmiSSL SDK at $AMISSL_SDK (set AMISSL_SDK): built without TLS"
  vc +tools/vbcc-aos68k-fpu -c99 -O2 -cpu=68040 -I"$NDK" -c amiga/tls_amissl.c -o "$OBJ/tls_amissl.o"
fi
vc +tools/vbcc-aos68k-fpu -c99 -O2 -cpu=68040 -fpu=68040 -I. -I"$MUI" -I"$NDK" -I"$NETINC" $AMIGA $CORE "$OBJ/tls_amissl.o" -o Dispatch -lamiga -lm040
# (round 4) DispatchConvert, the Shell command: the core only
vc +tools/vbcc-aos68k-fpu -c99 -O2 -cpu=68040 -fpu=68040 -I. -I"$NDK" $CORE amiga/convert.c -o DispatchConvert -lm040
ls -l Dispatch DispatchConvert
