#!/bin/sh
# package.sh version workdir: builds the Dispatch-<version>.lha release from the current tree (after
# ./build.sh, which makes Dispatch and DispatchConvert). The drawer holds Dispatch, DispatchConvert,
# README.md, Licenses.txt, LICENSE, Install-Dispatch, the Fonts and TrueType drawers (shared with
# Quill: its fonts-amiga/ and fonts/, QUILL=<its checkout>, or FONTS=<a drawer holding Fonts and
# TrueType> from an earlier package) and Source/ (the C source, tools, tests without what they make,
# the strings and the gap document); then the icons (tools/mkicons.py), the archive, and a check
# that no certificate or key went in: if one did, the archive is moved aside and it fails.
# Nothing is deleted with rm -rf: a workdir already used is refused.
set -e
V=$1; W=$2
[ -n "$V" ] && [ -n "$W" ] || { echo "usage: package.sh version workdir"; exit 2; }
E=$(cd "$(dirname "$0")/.." && pwd)
QUILL=${QUILL:-/home/user/quill}
P=$W/Dispatch
[ -e "$P" ] && { echo "$P is there already: give a new workdir"; exit 2; }
[ -x "$E/Dispatch" ] && [ -x "$E/DispatchConvert" ] || { echo "build Dispatch and DispatchConvert first (./build.sh)"; exit 2; }
mkdir -p "$P/Source"
cp "$E/Dispatch" "$E/DispatchConvert" "$E/README.md" "$E/Licenses.txt" "$E/LICENSE" "$E/tools/Install-Dispatch" "$P/"
if [ -n "$FONTS" ]; then
  cp -r "$FONTS/Fonts" "$FONTS/TrueType" "$P/"
else
  cp -r "$QUILL/fonts-amiga" "$P/Fonts"
  mkdir -p "$P/TrueType"
  cp "$QUILL"/fonts/*.ttf "$QUILL/fonts/LICENSE-fonts.txt" "$P/TrueType/"
fi
[ -f "$P/Fonts/QuillSans.font" ] || { echo "no Fonts drawer with QuillSans.font"; exit 2; }
if [ -f "$P/TrueType/LICENSE-fonts.txt" ]; then
  sed -i "s/are not part of Quill's own code/are not part of Dispatch's own code/" "$P/TrueType/LICENSE-fonts.txt"
fi
cd "$E"
# the source: not CLAUDE.md (notes for whoever works on it), no binaries, no caches
cp -r amiga core host lang docs build.sh README.md Licenses.txt LICENSE "$P/Source/"
mkdir -p "$P/Source/tools" "$P/Source/tests/servers" "$P/Source/tests/fonts"
cp tools/*.py tools/*.sh tools/Install-Dispatch tools/vbcc-aos68k-fpu "$P/Source/tools/"
cp tests/*.c tests/*.h tests/*.py "$P/Source/tests/"
cp tests/servers/*.py "$P/Source/tests/servers/"
cp tests/fonts/* "$P/Source/tests/fonts/"
python3 "$E/tools/mkicons.py" "$W" >/dev/null
N=$E/Dispatch-$V.lha
T=$E/.Dispatch-$V.lha.new
(cd "$W" && lha -aq "$T" Dispatch Dispatch.info >/dev/null 2>&1)
mv "$T" "$N"
# the release must never carry a certificate or key (the tests make theirs at test time)
D=$(mktemp -d "$W/../dchk.XXXX")
(cd "$D" && lha -xq "$N" >/dev/null 2>&1)
if grep -rlE "BEGIN CERT""IFICATE|BEGIN (RSA |EC |ENCRYPTED )?PRIVATE KEY|sandbox-test""-only" "$D" ||
   find "$D" -iname '*.crt' -o -iname '*.pem' -o -iname '*.key' -o -iname '*.p12' -o -iname '*.pfx' | grep -q .; then
  mv "$N" "$N.REFUSED"
  echo "CERTIFICATE OR KEY MATERIAL FOUND: $N moved aside as $N.REFUSED"
  exit 1
fi
echo "certificate and key check: clean"
ls -l "$N"
