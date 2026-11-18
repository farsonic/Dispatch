#!/usr/bin/env python3
# mkcharsets.py - makes core/cstables.c, the character set tables core/charset.c decodes with, from
# the codecs of Python's standard library (the Unicode Consortium's and the vendors' mappings).
#
#   python3 tools/mkcharsets.py           write core/cstables.c
#   python3 tools/mkcharsets.py --check   only say whether core/cstables.c is as this makes it
#
# Single-byte sets: the 128 code points of bytes 0x80-0xFF (0 where a byte has none). Two-byte sets:
# one u16 per (lead, trail) pair over the ranges below (0 where the pair has none): Shift_JIS as
# Windows-932 (EUC-JP and ISO-2022-JP go through it by the JIS row/cell arithmetic), GBK as
# Windows-936 (GB2312 is part of it), Big5 as Windows-950, EUC-KR as Windows-949 (UHC).
# Also the Latin-1 stand-ins for the Latin letters of U+0100-U+024F and U+1E00-U+1EFF: the letter
# without its accent, or with the first accent when Latin-1 has that letter (U+1EBF -> e-circumflex).
import os, sys, unicodedata

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'core', 'cstables.c')

SBCS = [  # (name in C, Python codec)
    ('iso8859_2', 'iso8859_2'), ('iso8859_3', 'iso8859_3'), ('iso8859_4', 'iso8859_4'),
    ('iso8859_5', 'iso8859_5'), ('iso8859_6', 'iso8859_6'), ('iso8859_7', 'iso8859_7'),
    ('iso8859_8', 'iso8859_8'), ('iso8859_9', 'iso8859_9'), ('iso8859_10', 'iso8859_10'),
    ('iso8859_11', 'iso8859_11'), ('iso8859_13', 'iso8859_13'), ('iso8859_14', 'iso8859_14'),
    ('iso8859_15', 'iso8859_15'), ('iso8859_16', 'iso8859_16'),
    ('cp1250', 'cp1250'), ('cp1251', 'cp1251'), ('cp1252', 'cp1252'), ('cp1253', 'cp1253'),
    ('cp1254', 'cp1254'), ('cp1255', 'cp1255'), ('cp1256', 'cp1256'), ('cp1257', 'cp1257'),
    ('cp1258', 'cp1258'), ('koi8_r', 'koi8_r'), ('koi8_u', 'koi8_u'), ('cp437', 'cp437'),
    ('cp850', 'cp850'), ('cp852', 'cp852'), ('cp866', 'cp866'), ('macroman', 'mac_roman'),
    ('cp874', 'cp874'),
]
# Windows-1252's five holes (0x81 0x8D 0x8F 0x90 0x9D) are the C1 controls, as WHATWG has them
WIN1252_HOLES = {0x81: 0x81, 0x8D: 0x8D, 0x8F: 0x8F, 0x90: 0x90, 0x9D: 0x9D}

DBCS = [  # (name, codec, lead first, lead last, trail first, trail last)
    ('sjis', 'cp932', None, None, 0x40, 0xFC),     # leads 0x81-0x9F and 0xE0-0xFC: 60 rows
    ('gbk', 'cp936', 0x81, 0xFE, 0x40, 0xFE),
    ('big5', 'cp950', 0xA1, 0xF9, 0x40, 0xFE),
    ('uhc', 'cp949', 0x81, 0xFE, 0x41, 0xFE),
]
SJIS_LEADS = list(range(0x81, 0xA0)) + list(range(0xE0, 0xFD))

def sbcs_table(codec):
    out = []
    for b in range(0x80, 0x100):
        try: s = bytes([b]).decode(codec)
        except UnicodeDecodeError: s = ''
        cp = ord(s) if len(s) == 1 else 0
        if codec == 'cp1252' and not cp: cp = WIN1252_HOLES.get(b, 0)
        out.append(cp)
    return out

def dbcs_table(codec, leads, t0, t1):
    out = []
    for lead in leads:
        for t in range(t0, t1 + 1):
            try: s = bytes([lead, t]).decode(codec)
            except UnicodeDecodeError: s = ''
            cp = ord(s) if len(s) == 1 and ord(s) < 0x10000 else 0
            out.append(cp)
    return out

def latin_standin(cp):
    ch = chr(cp)
    d = unicodedata.normalize('NFD', ch)
    if not d or ord(d[0]) > 0x7F: return 0
    if len(d) > 1:
        c = unicodedata.normalize('NFC', d[0] + d[1])
        if len(c) == 1 and 0xA0 <= ord(c) <= 0xFF: return ord(c)
    return ord(d[0])

def rows(vals, per=16):
    return ''.join('  ' + ', '.join(str(v) for v in vals[i:i + per]) + ',\n' for i in range(0, len(vals), per))

def make():
    o = ['/* cstables.c - made by tools/mkcharsets.py from Python\'s codecs: do not edit.\n'
         ' * SPDX-License-Identifier: GPL-2.0-only */\n#include "dn.h"\n#include "cstables.h"\n\n']
    for name, codec in SBCS:
        o.append('const u16 cs_%s[128] = {\n%s};\n' % (name, rows(sbcs_table(codec))))
    for name, codec, l0, l1, t0, t1 in DBCS:
        leads = SJIS_LEADS if name == 'sjis' else list(range(l0, l1 + 1))
        tab = dbcs_table(codec, leads, t0, t1)
        o.append('/* %s: %d lead bytes x trail 0x%02X-0x%02X */\nconst u16 cs_%s[%d] = {\n%s};\n'
                 % (codec, len(leads), t0, t1, name, len(tab), rows(tab, 20)))
    a = [latin_standin(c) for c in range(0x100, 0x250)]
    b = [latin_standin(c) for c in range(0x1E00, 0x1F00)]
    o.append('/* Latin-1 stand-ins for U+0100-U+024F and U+1E00-U+1EFF (0: none) */\n')
    o.append('const u8 cs_latin_ext[%d] = {\n%s};\n' % (len(a), rows(a, 24)))
    o.append('const u8 cs_latin_add[%d] = {\n%s};\n' % (len(b), rows(b, 24)))
    return ''.join(o)

def header():
    h = ['/* cstables.h - the tables tools/mkcharsets.py makes (core/cstables.c) */\n'
         '#ifndef DN_CSTABLES_H\n#define DN_CSTABLES_H\n#include "dn.h"\n']
    for name, codec in SBCS: h.append('extern const u16 cs_%s[128];\n' % name)
    for name, codec, l0, l1, t0, t1 in DBCS:
        leads = SJIS_LEADS if name == 'sjis' else list(range(l0, l1 + 1))
        h.append('extern const u16 cs_%s[%d];   /* %s */\n' % (name, len(leads) * (t1 - t0 + 1), codec))
        h.append('#define CS_%s_T0 0x%02X\n#define CS_%s_T1 0x%02X\n' % (name.upper(), t0, name.upper(), t1))
        if l0 is not None: h.append('#define CS_%s_L0 0x%02X\n#define CS_%s_L1 0x%02X\n' % (name.upper(), l0, name.upper(), l1))
    h.append('extern const u8 cs_latin_ext[0x150];\nextern const u8 cs_latin_add[0x100];\n#endif\n')
    return ''.join(h)

def main():
    files = {OUT: make(), OUT[:-1] + 'h': header()}
    if '--check' in sys.argv:
        bad = [p for p, t in files.items() if not os.path.exists(p) or open(p).read() != t]
        for p in bad: print('%s is out of date: run tools/mkcharsets.py' % os.path.relpath(p, ROOT))
        return 1 if bad else 0
    for p, t in files.items():
        with open(p, 'w', newline='\n') as f: f.write(t)
        print('%s: %d bytes' % (os.path.relpath(p, ROOT), len(t)))
    return 0

if __name__ == '__main__':
    sys.exit(main())
