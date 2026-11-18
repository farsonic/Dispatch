#!/usr/bin/env python3
# mkgb18030.py - makes core/gb18030.c: GB18030's four-byte forms for the BMP as runs (where both the
# index and the code point go up by one), from Python's gb18030 codec. (round 4)
#   python3 tools/mkgb18030.py > core/gb18030.c
# SPDX-License-Identifier: GPL-2.0-only
runs = []
for i in range(0, 39420):
    b1, r = divmod(i, 12600); b2, r = divmod(r, 1260); b3, b4 = divmod(r, 10)
    bs = bytes([0x81 + b1, 0x30 + b2, 0x81 + b3, 0x30 + b4])
    try:
        cp = ord(bs.decode('gb18030'))
    except Exception:
        continue
    if runs and i == runs[-1][0] + runs[-1][2] and cp == runs[-1][1] + runs[-1][2]:
        runs[-1][2] += 1
    else:
        runs.append([i, cp, 1])
print("/* gb18030.c - made by tools/mkgb18030.py from Python's gb18030 codec: GB18030's four-byte")
print(" * forms of the BMP as runs (index of the four bytes, first code point, how many). */")
print('#include "dn.h"')
print("const unsigned int dn_gb18030_runs[%d][3] = {" % len(runs))
for k in range(0, len(runs), 4):
    print("  " + ", ".join("{ %d, 0x%04X, %d }" % tuple(r) for r in runs[k:k + 4]) + ",")
print("};")
print("const int dn_gb18030_nruns = %d;" % len(runs))
