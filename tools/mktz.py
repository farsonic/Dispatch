#!/usr/bin/env python3
# mktz.py - makes core/tzdata.c, Dispatch's built-in time zones, from Python's zoneinfo (the IANA
# time zone database), and tests/tz_cases.h, offsets zoneinfo gives that the tests check against.
#
#   python3 tools/mktz.py           write both
#   python3 tools/mktz.py --check   only say whether they are as this makes them
#
# For each zone (links included) the rules in force now: the offsets and, for a zone with daylight
# time, the month, weekday, "on or after" day and wall-clock time of both changes, found from the
# changes zoneinfo makes in 2026-2037 (every year must follow the same rule). A zone whose changes
# follow no such rule (Morocco's move with Ramadan) gets the offset it has most of the year.
# The Windows names are CLDR's windowsZones.xml mapping (territory 001) for the zones Outlook and
# Exchange write.
import os, sys, datetime, zoneinfo, random

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'core', 'tzdata.c')
CASES = os.path.join(ROOT, 'tests', 'tz_cases.h')
YEARS = range(2026, 2038)
UTC = datetime.timezone.utc

WINDOWS = [
    ('Dateline Standard Time', 'Etc/GMT+12'), ('UTC-11', 'Etc/GMT+11'),
    ('Aleutian Standard Time', 'America/Adak'), ('Hawaiian Standard Time', 'Pacific/Honolulu'),
    ('Marquesas Standard Time', 'Pacific/Marquesas'), ('Alaskan Standard Time', 'America/Anchorage'),
    ('UTC-09', 'Etc/GMT+9'), ('Pacific Standard Time (Mexico)', 'America/Tijuana'),
    ('UTC-08', 'Etc/GMT+8'), ('Pacific Standard Time', 'America/Los_Angeles'),
    ('US Mountain Standard Time', 'America/Phoenix'), ('Mountain Standard Time (Mexico)', 'America/Mazatlan'),
    ('Mountain Standard Time', 'America/Denver'), ('Yukon Standard Time', 'America/Whitehorse'),
    ('Central America Standard Time', 'America/Guatemala'), ('Central Standard Time', 'America/Chicago'),
    ('Easter Island Standard Time', 'Pacific/Easter'), ('Central Standard Time (Mexico)', 'America/Mexico_City'),
    ('Canada Central Standard Time', 'America/Regina'), ('SA Pacific Standard Time', 'America/Bogota'),
    ('Eastern Standard Time (Mexico)', 'America/Cancun'), ('Eastern Standard Time', 'America/New_York'),
    ('Haiti Standard Time', 'America/Port-au-Prince'), ('Cuba Standard Time', 'America/Havana'),
    ('US Eastern Standard Time', 'America/Indiana/Indianapolis'), ('Turks And Caicos Standard Time', 'America/Grand_Turk'),
    ('Paraguay Standard Time', 'America/Asuncion'), ('Atlantic Standard Time', 'America/Halifax'),
    ('Venezuela Standard Time', 'America/Caracas'), ('Central Brazilian Standard Time', 'America/Cuiaba'),
    ('SA Western Standard Time', 'America/La_Paz'), ('Pacific SA Standard Time', 'America/Santiago'),
    ('Newfoundland Standard Time', 'America/St_Johns'), ('Tocantins Standard Time', 'America/Araguaina'),
    ('E. South America Standard Time', 'America/Sao_Paulo'), ('SA Eastern Standard Time', 'America/Cayenne'),
    ('Argentina Standard Time', 'America/Argentina/Buenos_Aires'), ('Greenland Standard Time', 'America/Nuuk'),
    ('Montevideo Standard Time', 'America/Montevideo'), ('Magallanes Standard Time', 'America/Punta_Arenas'),
    ('Saint Pierre Standard Time', 'America/Miquelon'), ('Bahia Standard Time', 'America/Bahia'),
    ('UTC-02', 'Etc/GMT+2'), ('Azores Standard Time', 'Atlantic/Azores'), ('Cape Verde Standard Time', 'Atlantic/Cape_Verde'),
    ('UTC', 'Etc/UTC'), ('Coordinated Universal Time', 'Etc/UTC'), ('GMT Standard Time', 'Europe/London'),
    ('Greenwich Standard Time', 'Atlantic/Reykjavik'), ('Sao Tome Standard Time', 'Africa/Sao_Tome'),
    ('Morocco Standard Time', 'Africa/Casablanca'), ('W. Europe Standard Time', 'Europe/Berlin'),
    ('Central Europe Standard Time', 'Europe/Budapest'), ('Romance Standard Time', 'Europe/Paris'),
    ('Central European Standard Time', 'Europe/Warsaw'), ('W. Central Africa Standard Time', 'Africa/Lagos'),
    ('Jordan Standard Time', 'Asia/Amman'), ('GTB Standard Time', 'Europe/Bucharest'),
    ('Middle East Standard Time', 'Asia/Beirut'), ('Egypt Standard Time', 'Africa/Cairo'),
    ('E. Europe Standard Time', 'Europe/Chisinau'), ('Syria Standard Time', 'Asia/Damascus'),
    ('West Bank Standard Time', 'Asia/Hebron'), ('South Africa Standard Time', 'Africa/Johannesburg'),
    ('FLE Standard Time', 'Europe/Kiev'), ('Israel Standard Time', 'Asia/Jerusalem'),
    ('South Sudan Standard Time', 'Africa/Juba'), ('Kaliningrad Standard Time', 'Europe/Kaliningrad'),
    ('Sudan Standard Time', 'Africa/Khartoum'), ('Libya Standard Time', 'Africa/Tripoli'),
    ('Namibia Standard Time', 'Africa/Windhoek'), ('Arabic Standard Time', 'Asia/Baghdad'),
    ('Turkey Standard Time', 'Europe/Istanbul'), ('Arab Standard Time', 'Asia/Riyadh'),
    ('Belarus Standard Time', 'Europe/Minsk'), ('Russian Standard Time', 'Europe/Moscow'),
    ('E. Africa Standard Time', 'Africa/Nairobi'), ('Volgograd Standard Time', 'Europe/Volgograd'),
    ('Iran Standard Time', 'Asia/Tehran'), ('Arabian Standard Time', 'Asia/Dubai'),
    ('Astrakhan Standard Time', 'Europe/Astrakhan'), ('Azerbaijan Standard Time', 'Asia/Baku'),
    ('Russia Time Zone 3', 'Europe/Samara'), ('Mauritius Standard Time', 'Indian/Mauritius'),
    ('Saratov Standard Time', 'Europe/Saratov'), ('Georgian Standard Time', 'Asia/Tbilisi'),
    ('Caucasus Standard Time', 'Asia/Yerevan'), ('Afghanistan Standard Time', 'Asia/Kabul'),
    ('West Asia Standard Time', 'Asia/Tashkent'), ('Ekaterinburg Standard Time', 'Asia/Yekaterinburg'),
    ('Pakistan Standard Time', 'Asia/Karachi'), ('Qyzylorda Standard Time', 'Asia/Qyzylorda'),
    ('India Standard Time', 'Asia/Kolkata'), ('Sri Lanka Standard Time', 'Asia/Colombo'),
    ('Nepal Standard Time', 'Asia/Kathmandu'), ('Central Asia Standard Time', 'Asia/Bishkek'),
    ('Bangladesh Standard Time', 'Asia/Dhaka'), ('Omsk Standard Time', 'Asia/Omsk'),
    ('Myanmar Standard Time', 'Asia/Yangon'), ('SE Asia Standard Time', 'Asia/Bangkok'),
    ('Altai Standard Time', 'Asia/Barnaul'), ('W. Mongolia Standard Time', 'Asia/Hovd'),
    ('North Asia Standard Time', 'Asia/Krasnoyarsk'), ('N. Central Asia Standard Time', 'Asia/Novosibirsk'),
    ('Tomsk Standard Time', 'Asia/Tomsk'), ('China Standard Time', 'Asia/Shanghai'),
    ('North Asia East Standard Time', 'Asia/Irkutsk'), ('Singapore Standard Time', 'Asia/Singapore'),
    ('W. Australia Standard Time', 'Australia/Perth'), ('Taipei Standard Time', 'Asia/Taipei'),
    ('Ulaanbaatar Standard Time', 'Asia/Ulaanbaatar'), ('Aus Central W. Standard Time', 'Australia/Eucla'),
    ('Transbaikal Standard Time', 'Asia/Chita'), ('Tokyo Standard Time', 'Asia/Tokyo'),
    ('North Korea Standard Time', 'Asia/Pyongyang'), ('Korea Standard Time', 'Asia/Seoul'),
    ('Yakutsk Standard Time', 'Asia/Yakutsk'), ('Cen. Australia Standard Time', 'Australia/Adelaide'),
    ('AUS Central Standard Time', 'Australia/Darwin'), ('E. Australia Standard Time', 'Australia/Brisbane'),
    ('AUS Eastern Standard Time', 'Australia/Sydney'), ('West Pacific Standard Time', 'Pacific/Port_Moresby'),
    ('Tasmania Standard Time', 'Australia/Hobart'), ('Vladivostok Standard Time', 'Asia/Vladivostok'),
    ('Lord Howe Standard Time', 'Australia/Lord_Howe'), ('Bougainville Standard Time', 'Pacific/Bougainville'),
    ('Russia Time Zone 10', 'Asia/Srednekolymsk'), ('Magadan Standard Time', 'Asia/Magadan'),
    ('Norfolk Standard Time', 'Pacific/Norfolk'), ('Sakhalin Standard Time', 'Asia/Sakhalin'),
    ('Central Pacific Standard Time', 'Pacific/Guadalcanal'), ('Russia Time Zone 11', 'Asia/Kamchatka'),
    ('New Zealand Standard Time', 'Pacific/Auckland'), ('UTC+12', 'Etc/GMT-12'),
    ('Fiji Standard Time', 'Pacific/Fiji'), ('Chatham Islands Standard Time', 'Pacific/Chatham'),
    ('UTC+13', 'Etc/GMT-13'), ('Tonga Standard Time', 'Pacific/Tongatapu'),
    ('Samoa Standard Time', 'Pacific/Apia'), ('Line Islands Standard Time', 'Pacific/Kiritimati'),
]


def offset(z, t):
    return round(datetime.datetime.fromtimestamp(t, UTC).astimezone(z).utcoffset().total_seconds() / 60)


def changes(z, y):
    """[(utc seconds, minutes before, minutes after)] in year y"""
    a = int(datetime.datetime(y, 1, 1, tzinfo=UTC).timestamp())
    b = int(datetime.datetime(y + 1, 1, 1, tzinfo=UTC).timestamp())
    out = []
    t, prev = a, offset(z, a)
    while t < b:
        n = min(t + 86400, b)
        o = offset(z, n)
        if o != prev:
            lo, hi = t, n            # offset(lo) == prev, offset(hi) == o
            while hi - lo > 1:
                m = (lo + hi) // 2
                if offset(z, m) == prev: lo = m
                else: hi = m
            out.append((hi, prev, o))
        t, prev = n, o
    return out


def wall(t, minutes):
    d = datetime.datetime.fromtimestamp(t + minutes * 60, UTC)
    return d


def fit(events):
    """events: [(year, local datetime before the change)]: (month, wday, mday, at) or None"""
    months = {e[1].month for e in events}
    if len(months) != 1: return None
    month = months.pop()
    ats = set()
    wdays = set()
    for y, d in events:
        midnight = datetime.datetime(d.year, d.month, d.day, tzinfo=UTC)
        ats.add(int((d - midnight).total_seconds()))
        wdays.add((d.weekday() + 1) % 7)
    if len(ats) != 1 or len(wdays) != 1: return None
    at, wday = ats.pop(), wdays.pop()
    def first_on_or_after(y, md):
        dt = datetime.date(y, month, md)
        while (dt.weekday() + 1) % 7 != wday: dt += datetime.timedelta(days=1)
        return dt
    def last(y):
        nxt = datetime.date(y + (month == 12), month % 12 + 1, 1)
        dt = nxt - datetime.timedelta(days=1)
        while (dt.weekday() + 1) % 7 != wday: dt -= datetime.timedelta(days=1)
        return dt
    if all(last(y) == d.date() for y, d in events): return (month, wday, -1, at)
    for md in [1, 8, 15, 22] + list(range(2, 26)):
        try:
            if all(first_on_or_after(y, md) == d.date() for y, d in events): return (month, wday, md, at)
        except ValueError:
            pass
    return None


def fit2(events):
    """fit, else the same a day earlier at 24:00 or later ("the last Thursday at 24:00", Egypt's)"""
    r = fit(events)
    if r: return r
    r = fit([(y, d - datetime.timedelta(days=1)) for y, d in events])
    return (r[0], r[1], r[2], r[3] + 86400) if r else None


def zone_rules(name):
    z = zoneinfo.ZoneInfo(name)
    per = {y: changes(z, y) for y in YEARS}
    if all(not c for c in per.values()):
        o = offset(z, int(datetime.datetime(2026, 7, 1, tzinfo=UTC).timestamp()))
        return (o, o, None, None, '')
    ok = all(len(c) == 2 for c in per.values())
    if ok:
        offs = {(min(a[1], a[2]), max(a[1], a[2])) for c in per.values() for a in c}
        ok = len(offs) == 1
    if ok:
        std, dst = offs.pop()
        up = [(y, wall(t, b)) for y, c in per.items() for (t, b, a) in c if a > b]
        down = [(y, wall(t, b)) for y, c in per.items() for (t, b, a) in c if a < b]
        r1, r2 = fit2(up), fit2(down)
        if r1 and r2 and len(up) == len(down) == len(YEARS):
            return (std, dst, r1, r2, '')
    # no rule: the offset it has most of the year
    counts = {}
    a = int(datetime.datetime(2026, 1, 1, tzinfo=UTC).timestamp())
    for i in range(365):
        o = offset(z, a + i * 86400)
        counts[o] = counts.get(o, 0) + 1
    o = max(counts, key=counts.get)
    return (o, o, None, None, ' /* changes follow no fixed rule: kept at its usual offset */')


def tzlinks():
    """the database's links ("Asia/Calcutta" for Asia/Kolkata): tzdata.zi has them even where the
    files for them are not installed"""
    out = {}
    for d in zoneinfo.TZPATH:
        try:
            with open(os.path.join(d, 'tzdata.zi'), encoding='ascii') as f:
                for line in f:
                    p = line.split()
                    if len(p) == 3 and p[0] == 'L': out[p[2]] = p[1]
            break
        except OSError:
            pass
    return out


def tzversion():
    for d in zoneinfo.TZPATH:
        try:
            with open(os.path.join(d, 'tzdata.zi'), encoding='ascii') as f:
                first = f.readline().split()
                if len(first) == 3 and first[1] == 'version': return ' ' + first[2]
        except OSError:
            pass
    return ''


def cstr(s):
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'


def rule_c(r):
    if not r: return '{ 0, 0, 0, 0 }'
    return '{ %d, %d, %d, %d }' % r


def make():
    zones = set(n for n in zoneinfo.available_timezones() if n not in ('Factory', 'localtime', 'posixrules'))
    links = {k: v for k, v in tzlinks().items() if v in zones and k not in zones}
    names = sorted(zones | set(links))
    lines = ['/* tzdata.c - made by tools/mktz.py from Python\'s zoneinfo (the IANA time zone database%s,' % tzversion(),
             ' * public domain) and CLDR\'s Windows zone names: do not edit.',
             ' * Each zone: name, standard and daylight offsets (minutes east of UTC), and the rules for',
             ' * the change to daylight time and back (month, weekday 0=Sunday, the first such weekday on or',
             ' * after that day of the month or -1 for the last, wall-clock seconds before the change).',
             ' * SPDX-License-Identifier: GPL-2.0-only */',
             '#include "recur.h"', '', 'const DnZone dn_tz_table[] = {']
    index = {}
    rules = {}
    for i, n in enumerate(names):
        std, dst, r1, r2, note = zone_rules(links.get(n, n))
        rules[n] = (std, dst, r1, r2)
        index[n] = i
        lines.append('  { %s, %d, %d, %s, %s },%s' % (cstr(n), std, dst, rule_c(r1), rule_c(r2), note))
    lines.append('};')
    lines.append('const int dn_tz_count = %d;' % len(names))
    lines.append('')
    lines.append('/* Windows\' names (what Outlook writes as a TZID) and the zone each stands for */')
    lines.append('const DnTzAlias dn_tz_windows[] = {')
    nwin = 0
    for w, iana in WINDOWS:
        if iana not in index:
            continue
        lines.append('  { %s, %d },' % (cstr(w), index[iana]))
        nwin += 1
    lines.append('};')
    lines.append('const int dn_tz_nwindows = %d;' % nwin)
    return '\n'.join(lines) + '\n', rules


def make_cases(rules):
    rnd = random.Random(5545)
    zones = ['Europe/Berlin', 'Europe/London', 'Europe/Dublin', 'America/New_York', 'America/Los_Angeles',
             'America/Sao_Paulo', 'America/Santiago', 'America/St_Johns', 'America/Havana', 'Asia/Jerusalem',
             'Asia/Kolkata', 'Asia/Kathmandu', 'Asia/Tokyo', 'Australia/Sydney', 'Australia/Lord_Howe',
             'Australia/Adelaide', 'Pacific/Auckland', 'Pacific/Chatham', 'Africa/Cairo', 'America/Asuncion',
             'Asia/Beirut', 'America/Phoenix', 'Europe/Moscow', 'Pacific/Apia', 'Asia/Tehran', 'Etc/GMT+5',
             'America/Nuuk']
    out = ['/* tz_cases.h - made by tools/mktz.py: offsets Python\'s zoneinfo gives, which core/tzdata.c',
           ' * must agree with. { zone, UTC seconds, minutes east } and around every change of 2027 one second',
           ' * before and at it. SPDX-License-Identifier: GPL-2.0-only */',
           'static const struct { const char *zone; unsigned int t; int off; } tz_cases[] = {']
    lo = int(datetime.datetime(2026, 1, 1, tzinfo=UTC).timestamp())
    hi = int(datetime.datetime(2037, 12, 31, tzinfo=UTC).timestamp())
    for n in zones:
        if n not in rules: continue
        z = zoneinfo.ZoneInfo(n)
        for i in range(12):
            t = rnd.randrange(lo, hi)
            out.append('  { %s, %du, %d },' % (cstr(n), t, offset(z, t)))
        for t, b, a in changes(z, 2027):
            out.append('  { %s, %du, %d },' % (cstr(n), t - 1, b))
            out.append('  { %s, %du, %d },' % (cstr(n), t, a))
    out.append('};')
    return '\n'.join(out) + '\n'


def main():
    text, rules = make()
    cases = make_cases(rules)
    if '--check' in sys.argv:
        same = all(os.path.exists(p) and open(p, encoding='utf-8').read() == s for p, s in ((OUT, text), (CASES, cases)))
        print('core/tzdata.c is up to date' if same else 'core/tzdata.c or tests/tz_cases.h differs from what tools/mktz.py makes')
        return 0 if same else 1
    with open(OUT, 'w', encoding='utf-8') as f: f.write(text)
    with open(CASES, 'w', encoding='utf-8') as f: f.write(cases)
    print('wrote', OUT, 'and', CASES)
    return 0


if __name__ == '__main__':
    sys.exit(main())
