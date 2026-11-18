#!/bin/sh
# Dispatch's native tests (no Amiga toolchain needed); what CI runs and build.sh runs first.
#   1. the core tests with ASan/UBSan (tests/coretest.c and the tests/test_*.c it includes);
#   2. the same built -m32, since the Amiga's long and pointers are 32 bits (skipped where the
#      compiler can't build 32-bit programs);
#   3. the network test: host/net_posix.c (POSIX sockets, OpenSSL) against a TLS server in a child
#      process, with a key and certificate made at test time by openssl (skipped without OpenSSL);
#   3b. the protocols end to end (phase 2a): tests/e2e.c (IMAP, SMTP, POP3 and account setup on
#      host/net_posix.c) against the Python servers of tests/servers/ (asyncio + ssl, strict about
#      the protocols), with a key, certificate and password made at test time;
#   4. a short fuzz of the header, MIME, HTML, charset, mbox and search parsers (1000 inputs,
#      a few seconds; FUZZ=<inputs> for more);
#   5. the interface strings: every one translated, amiga/lang_table.h made from lang/strings.txt.
# TMP=<dir> to build somewhere other than /tmp.
set -e
cd "$(dirname "$0")/.."
T=${TMP:-/tmp}
mkdir -p "$T"
CORE=$(ls core/*.c)
FLAGS="-std=c99 -O1 -g -Wall -Wextra -Wno-unused-parameter -fsanitize=address,undefined -fno-sanitize-recover=undefined"
cc $FLAGS $CORE tests/coretest.c -o "$T/dispatch_coretest"
TMP="$T" "$T/dispatch_coretest" | tail -3
if cc -m32 -fsanitize=address,undefined -x c - -o "$T/dispatch_m32probe" >/dev/null 2>&1 <<'C'
int main(void) { return sizeof(long) == 4 ? 0 : 1; }
C
then
  cc -m32 $FLAGS $CORE tests/coretest.c -o "$T/dispatch_coretest32"
  echo "-m32:"; TMP="$T" "$T/dispatch_coretest32" | tail -1
else
  echo "-m32: skipped (no 32-bit compiler support here)"
fi
if [ -f tests/nettest.c ] && [ -f /usr/include/openssl/ssl.h ] && command -v openssl >/dev/null 2>&1; then
  cc $FLAGS $CORE host/net_posix.c tests/nettest.c -o "$T/dispatch_nettest" -lssl -lcrypto
  TMP="$T" "$T/dispatch_nettest" | tail -1
else
  echo "nettest: skipped (no OpenSSL headers or openssl command)"
fi
if [ -f tests/e2e.c ] && [ -f /usr/include/openssl/ssl.h ] && command -v openssl >/dev/null 2>&1 && python3 -c "import ssl, asyncio" 2>/dev/null; then
  cc $FLAGS $CORE host/net_posix.c tests/e2e.c -o "$T/dispatch_e2e" -lssl -lcrypto
  python3 tests/servers/run_e2e.py "$T/dispatch_e2e" "$T" > "$T/dispatch_e2e.log" 2>&1 || { cat "$T/dispatch_e2e.log"; exit 1; }
  grep "^e2e" "$T/dispatch_e2e.log" | tail -3
else
  echo "e2e: skipped (no OpenSSL headers, openssl command or Python ssl)"
fi
if [ -f tests/fuzz.c ]; then
  cc $FLAGS $CORE tests/fuzz.c -o "$T/dispatch_fuzz"
  "$T/dispatch_fuzz" ${FUZZ:-1000} | tail -1
fi
python3 tools/mklang.py --check
python3 tools/langcheck.py | tail -1
