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
#   3c. CalDAV/CardDAV end to end (round 4): tests/dave2e.c against tests/servers/davserver.py
#      (run_dav.py), with a certificate and password made at test time;
#   4. a short fuzz of the header, MIME, HTML, charset, mbox and search parsers (1000 inputs,
#      a few seconds; FUZZ=<inputs> for more), and of the iCalendar, vCard and iTIP readers
#      (tests/fuzzpim.c);
#   5. the calendar and contacts checked against Python's zoneinfo, dateutil, icalendar and vobject
#      (tests/check_pim.py; what isn't installed is skipped; PIM_PYTHON=<python> picks the Python);
#      a few seconds; FUZZ=<inputs> for more);
#   5b. the interface's portable parts (tests/uitest.c);
#   6. the interface strings: every one translated, amiga/lang_table.h made from lang/strings.txt.
# TMP=<dir> to build somewhere other than /tmp.
set -e
# the results go through tail below: pipefail (bash) so a failing test still fails the run
if [ -z "$BASH_VERSION" ] && command -v bash >/dev/null 2>&1; then exec bash "$0" "$@"; fi
if [ -n "$BASH_VERSION" ]; then set -o pipefail; fi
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
  { grep "^e2e" "$T/dispatch_e2e.log" || true; } | tail -3
  # (round 4) CalDAV and CardDAV end to end: tests/dave2e.c against tests/servers/davserver.py
  cc $FLAGS $CORE host/net_posix.c tests/dave2e.c -o "$T/dispatch_dave2e" -lssl -lcrypto
  python3 tests/servers/run_dav.py "$T/dispatch_dave2e" "$T" > "$T/dispatch_dave2e.log" 2>&1 || { cat "$T/dispatch_dave2e.log"; exit 1; }
  { grep "^dav" "$T/dispatch_dave2e.log" || true; } | tail -2
else
  echo "e2e: skipped (no OpenSSL headers, openssl command or Python ssl)"
fi
if [ -f tests/fuzz.c ]; then
  cc $FLAGS $CORE tests/fuzz.c -o "$T/dispatch_fuzz"
  "$T/dispatch_fuzz" ${FUZZ:-1000} | tail -1
fi
if [ -f tests/fuzzpim.c ]; then
  cc $FLAGS $CORE tests/fuzzpim.c -o "$T/dispatch_fuzzpim"
  TMP="$T" "$T/dispatch_fuzzpim" ${FUZZ:-1000} | tail -1
fi
# the calendar and contacts against Python's zoneinfo, dateutil, icalendar and vobject (those not
# installed are skipped; PIM_PYTHON=<python> to use one that has them, a venv's)
cc -std=c99 -O1 $CORE tests/pimtool.c -o "$T/dispatch_pimtool"
${PIM_PYTHON:-python3} tests/check_pim.py "$T/dispatch_pimtool" | tail -4
# the interface's portable parts (the amiga/ files with no AmigaOS calls): commands, menus, ribbons
# fitting 640 pixels in every language, the message list, folder pane, reading pane layout, undo
UI="amiga/cs_cmd.c amiga/cs_ribbon.c amiga/cs_util.c amiga/cs_iconset.c amiga/cs_lang.c amiga/lang.c amiga/dcmd.c amiga/mlist.c
    amiga/fpane.c amiga/rlayout.c amiga/undo.c amiga/etext.c amiga/rich.c tests/proto_stub.c tests/pim_stub.c"
cc $FLAGS $CORE $UI tests/uitest.c -o "$T/dispatch_uitest"
echo "uitest:"; TMP="$T" "$T/dispatch_uitest" | tail -1
# (round 3) the Calendar, People and Tasks windows' logic: amiga/pim_core.c on the real core, and the calendar view's geometry
cc $FLAGS $CORE amiga/pim_core.c amiga/calview.c amiga/lang.c amiga/cs_lang.c tests/pimuitest.c -o "$T/dispatch_pimuitest"
TMP="$T" "$T/dispatch_pimuitest" | tail -1
# (round 4) DispatchConvert, the Shell command, natively: an mbox in, the folder out again, the list
cc $FLAGS $CORE amiga/convert.c -o "$T/dispatch_convert"
mkdir -p "$T/dispatch_conv/store"
( cd "$T/dispatch_conv" && rm -f store/store.* store/f*.mbx store/f*.idx out.mbox
  printf 'From a@example.org Tue Nov 17 10:00:00 2026\nFrom: A <a@example.org>\nSubject: One\n\nHi\n\nFrom a@example.org Tue Nov 17 11:00:00 2026\nFrom: A <a@example.org>\nSubject: Two\n\n>From here\n' > in.mbox
  "$T/dispatch_convert" IMPORT in.mbox store Projects/2026 > log.txt && "$T/dispatch_convert" EXPORT store Projects/2026 out.mbox >> log.txt &&
  "$T/dispatch_convert" LIST store >> log.txt && grep -q "Subject: Two" out.mbox && grep -q '^>From here' out.mbox && grep -q "Projects/2026 *2" log.txt ) \
  && echo "convert: an mbox in and out again, ok" || { echo "convert: FAILED"; cat "$T/dispatch_conv/log.txt"; exit 1; }
python3 tools/mklang.py --check
python3 tools/langcheck.py | tail -1
