#!/usr/bin/env python3
# gapcount.py - recounts the marks of docs/mailcraft-gap.md and, with --write, puts the counts back
# into its section headers, its two summary tables and its summary lines.
#
#   python3 tools/gapcount.py docs/mailcraft-gap.md           print the counts
#   python3 tools/gapcount.py docs/mailcraft-gap.md --write   and write them into the document
#
# Part 1 (ribbon and menu commands): sections "### Tab (N: ✅ a · 🟨 b · ⬜ c · ➖ d)", one line
# per command starting "- " and its mark. Part 2 (beyond the ribbon): sections "### 2.k Title",
# lines "- " and a mark. The tables have rows "| Tab | N | a | b | c | d |" (part 1) and
# "| 2.k Title | a | b | c | d |" (part 2). After the shape of Quill's tools/gapcount.py.
import re, sys

MARKS = '✅🟨⬜➖'

def count(lines):
    part1, part2, order1, order2 = {}, {}, [], []
    sec, part = None, 0
    for ln in lines:
        if ln.startswith('## 1'): part = 1
        elif ln.startswith('## 2'): part = 2
        elif ln.startswith('## '): part = 0
        m = re.match(r'^### (.+?) \(\d+: ', ln) if part == 1 else re.match(r'^### (2\.\d+ .+)$', ln) if part == 2 else None
        if m:
            sec = m.group(1)
            (part1 if part == 1 else part2)[sec] = [0, 0, 0, 0]
            (order1 if part == 1 else order2).append(sec)
            continue
        if ln.startswith('## ') or ln.startswith('### '): sec = None
        if sec and ln.startswith('- ') and len(ln) > 2 and ln[2] in MARKS:
            (part1 if part == 1 else part2)[sec][MARKS.index(ln[2])] += 1
    return part1, order1, part2, order2

def pct(a, b): return round(100 * a / b) if b else 0

def main():
    if len(sys.argv) < 2:
        print(__doc__ or 'usage: gapcount.py FILE [--write]')
        return 2
    path = sys.argv[1]
    text = open(path, encoding='utf-8').read()
    lines = text.split('\n')
    p1, o1, p2, o2 = count(lines)
    T1 = [sum(p1[s][k] for s in o1) for k in range(4)]
    T2 = [sum(p2[s][k] for s in o2) for k in range(4)]
    for s in o1: print('%-16s %s' % (s, p1[s]))
    for s in o2: print('%-44s %s' % (s, p2[s]))
    print('part 1:', T1, sum(T1), ' part 2:', T2, sum(T2))
    if '--write' not in sys.argv: return 0
    out = []
    for ln in lines:
        m = re.match(r'^### (.+?) \((\d+): ✅ \d+ · 🟨 \d+ · ⬜ \d+ · ➖ \d+\)$', ln)
        if m and m.group(1) in p1:
            c = p1[m.group(1)]
            ln = '### %s (%d: ✅ %d · 🟨 %d · ⬜ %d · ➖ %d)' % (m.group(1), sum(c), c[0], c[1], c[2], c[3])
        m = re.match(r'^\| (.+?) \| \d+ \| \d+ \| \d+ \| \d+ \| \d+ \|$', ln)
        if m and m.group(1) in p1:
            c = p1[m.group(1)]
            ln = '| %s | %d | %d | %d | %d | %d |' % (m.group(1), sum(c), c[0], c[1], c[2], c[3])
        if re.match(r'^\| \*\*All\*\* \| \*\*\d+\*\* \|', ln):
            ln = '| **All** | **%d** | **%d** | **%d** | **%d** | **%d** |' % (sum(T1), T1[0], T1[1], T1[2], T1[3])
        m = re.match(r'^\| (2\.\d+ .+?) \| \d+ \| \d+ \| \d+ \| \d+ \|$', ln)
        if m and m.group(1) in p2:
            c = p2[m.group(1)]
            ln = '| %s | %d | %d | %d | %d |' % (m.group(1), c[0], c[1], c[2], c[3])
        if re.match(r'^\| \*\*All features\*\* \|', ln):
            ln = '| **All features** | **%d** | **%d** | **%d** | **%d** |' % (T2[0], T2[1], T2[2], T2[3])
        if ln.startswith('- **Ribbon and menu commands:**'):
            app = sum(T1) - T1[3]
            ln = ('- **Ribbon and menu commands:** %d in MailCraft\'s catalogue, %d of them applicable to Dispatch. Dispatch has **%d** (✅), '
                  '**%d** partly (🟨) and lacks **%d** (⬜); %d are ➖. So it covers %d%% of the applicable commands fully and %d%% at least in part.'
                  % (sum(T1), app, T1[0], T1[1], T1[2], T1[3], pct(T1[0], app), pct(T1[0] + T1[1], app)))
        if ln.startswith('- **Beyond the ribbon (section 2):**'):
            ln = '- **Beyond the ribbon (section 2):** %d features: ✅ %d, 🟨 %d, ⬜ %d, ➖ %d.' % (sum(T2), T2[0], T2[1], T2[2], T2[3])
        out.append(ln)
    open(path, 'w', encoding='utf-8').write('\n'.join(out))
    print('written')
    return 0

if __name__ == '__main__':
    sys.exit(main())
