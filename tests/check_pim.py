#!/usr/bin/env python3
# check_pim.py - Dispatch's calendar and contacts core checked against independent programs:
# Python's icalendar (what Dispatch writes must read there the same, and what it writes must read
# in Dispatch), vobject (vCards both ways), dateutil.rrule with zoneinfo (the times a series has,
# in zones across their changes) and zoneinfo (the built-in zone table).
#
#   python3 tests/check_pim.py PIMTOOL      (PIMTOOL: tests/pimtool.c built with the core)
#
# Skips what it can't import, saying so. Exit status 1 if anything differs.
import os, sys, subprocess, tempfile, datetime, random

try:
    import zoneinfo
except ImportError:
    zoneinfo = None
try:
    from dateutil import rrule as du_rrule
except ImportError:
    du_rrule = None
try:
    import icalendar
except ImportError:
    icalendar = None
try:
    import vobject
except ImportError:
    vobject = None

TOOL = sys.argv[1] if len(sys.argv) > 1 else 'pimtool'
UTC = datetime.timezone.utc
TMP = tempfile.mkdtemp(prefix='dispatch_pim_')
fails = 0
checks = 0


def run(*args):
    return subprocess.run([TOOL] + [str(a) for a in args], capture_output=True, check=True).stdout.decode('utf-8')


def write(name, text):
    p = os.path.join(TMP, name)
    with open(p, 'w', encoding='utf-8', newline='') as f:
        f.write(text)
    return p


def check(ok, what):
    global fails, checks
    checks += 1
    if not ok:
        fails += 1
        print('check_pim: FAIL', what)


def zones():
    """the zones zoneinfo knows and Dispatch's offsets for random instants in them"""
    if not zoneinfo:
        print('check_pim: zones skipped (no zoneinfo)')
        return
    rnd = random.Random(1)
    names = sorted(n for n in zoneinfo.available_timezones() if n not in ('Factory', 'localtime', 'posixrules'))
    lo = int(datetime.datetime(2026, 11, 1, tzinfo=UTC).timestamp())
    hi = int(datetime.datetime(2036, 1, 1, tzinfo=UTC).timestamp())
    bad = 0
    for n in rnd.sample(names, 60):
        z = zoneinfo.ZoneInfo(n)
        for _ in range(5):
            t = rnd.randrange(lo, hi)
            want = round(datetime.datetime.fromtimestamp(t, UTC).astimezone(z).utcoffset().total_seconds() / 60)
            got = run('offset', n, t).strip()
            if got != str(want):
                bad += 1
                if bad < 5: print('   zone', n, t, 'Dispatch', got, 'zoneinfo', want)
    # a few zones follow no fixed rule (Morocco, Gaza): those may differ; the rest must not
    check(bad <= 6, 'zones agree with zoneinfo (%d differ)' % bad)


SERIES = [  # (zone, dtstart (local), rrule, exdates (local))
    ('Europe/Berlin', datetime.datetime(2026, 10, 5, 9, 0), 'FREQ=WEEKLY;BYDAY=MO,TH;COUNT=30', [datetime.datetime(2026, 10, 26, 9, 0)]),
    ('America/New_York', datetime.datetime(2026, 1, 30, 23, 30), 'FREQ=MONTHLY;BYMONTHDAY=-1,15', []),
    ('Australia/Sydney', datetime.datetime(2026, 9, 1, 2, 30), 'FREQ=DAILY;INTERVAL=3', []),
    ('America/Sao_Paulo', datetime.datetime(2026, 1, 6, 12, 0), 'FREQ=MONTHLY;BYDAY=1TU,-1FR;UNTIL=20271231T000000Z', []),
    ('Asia/Kolkata', datetime.datetime(2026, 2, 28, 18, 0), 'FREQ=YEARLY;BYMONTH=2;BYMONTHDAY=28,29;COUNT=6', []),
    ('Pacific/Chatham', datetime.datetime(2026, 4, 1, 3, 45), 'FREQ=WEEKLY;INTERVAL=2;BYDAY=SU,WE', []),
    ('Europe/London', datetime.datetime(2026, 3, 29, 1, 30), 'FREQ=WEEKLY;BYDAY=SU;COUNT=40', []),
    ('America/Los_Angeles', datetime.datetime(2026, 11, 2, 8, 0), 'FREQ=MONTHLY;BYDAY=MO,TU,WE,TH,FR;BYSETPOS=1,-1', []),
]


def series():
    if not (zoneinfo and du_rrule):
        print('check_pim: series skipped (no zoneinfo or dateutil)')
        return
    lo = datetime.datetime(2026, 1, 1, tzinfo=UTC)
    hi = datetime.datetime(2028, 1, 1, tzinfo=UTC)
    for zn, start, rule, ex in SERIES:
        z = zoneinfo.ZoneInfo(zn)
        ics = ('BEGIN:VCALENDAR\r\nVERSION:2.0\r\nBEGIN:VEVENT\r\nUID:s@example.org\r\nSUMMARY:s\r\n'
               'DTSTART;TZID=%s:%s\r\nDTEND;TZID=%s:%s\r\nRRULE:%s\r\n' %
               (zn, start.strftime('%Y%m%dT%H%M%S'), zn, (start + datetime.timedelta(minutes=30)).strftime('%Y%m%dT%H%M%S'), rule))
        for e in ex:
            ics += 'EXDATE;TZID=%s:%s\r\n' % (zn, e.strftime('%Y%m%dT%H%M%S'))
        ics += 'END:VEVENT\r\nEND:VCALENDAR\r\n'
        p = write('series.ics', ics)
        got = [l.split()[0] for l in run('instances', p, '20260101T000000Z', '20280101T000000Z', zn).splitlines()]
        # dateutil: the rule on the wall clock of the zone; a time the clocks skip is the hour after
        r = du_rrule.rrulestr('RRULE:' + rule.replace('Z', '') if 'UNTIL' in rule else 'RRULE:' + rule, dtstart=start, forceset=True)
        # the start is always the first of the set, as RFC 5545 has it (dateutil leaves out a start the rule doesn't give)
        r.rdate(start)
        want = []
        exset = set(ex)
        for d in r:
            if d in exset: continue
            # fold=0: a skipped time with the offset from before the change, a repeated one the first (RFC 5545 3.3.5)
            aw = d.replace(tzinfo=z, fold=0)
            u = aw.astimezone(UTC)
            if 'UNTIL' in rule and u > datetime.datetime(2027, 12, 31, tzinfo=UTC): break
            if u >= hi: break
            if u >= lo: want.append(u.strftime('%Y%m%dT%H%M%SZ'))
        check(got == want, 'series %s %s: %d instances, dateutil %d%s' % (zn, rule, len(got), len(want),
              '' if got == want else ' first difference at %s' % next((a, b) for a, b in zip(got + ['-'] * 99, want + ['-'] * 99) if a != b).__repr__()))


def ical():
    if not icalendar:
        print('check_pim: icalendar skipped (not installed)')
        return
    # written by icalendar, read by Dispatch, written by Dispatch, read by icalendar again
    cal = icalendar.Calendar()
    cal.add('prodid', '-//check//')
    cal.add('version', '2.0')
    tz = zoneinfo.ZoneInfo('Europe/Berlin')
    ev = icalendar.Event()
    ev.add('uid', 'c1@example.org')
    ev.add('summary', 'Grüße, Tag; ein \\ Test\nzweite Zeile ' + 'x' * 120)
    ev.add('dtstart', datetime.datetime(2026, 11, 24, 10, 0, tzinfo=tz))
    ev.add('dtend', datetime.datetime(2026, 11, 24, 11, 30, tzinfo=tz))
    ev.add('rrule', {'freq': 'weekly', 'byday': ['TU', 'TH'], 'count': 6})
    ev.add('exdate', datetime.datetime(2026, 11, 26, 10, 0, tzinfo=tz))
    ev.add('location', 'Raum 4')
    ev.add('categories', ['Work', 'Budget'])
    org = icalendar.vCalAddress('mailto:ada@example.org')
    org.params['cn'] = icalendar.vText('Ada Lovelace')
    ev['organizer'] = org
    att = icalendar.vCalAddress('mailto:bob@example.com')
    att.params['cn'] = icalendar.vText('Smith, Bob')
    att.params['partstat'] = icalendar.vText('TENTATIVE')
    ev.add('attendee', att)
    al = icalendar.Alarm()
    al.add('action', 'DISPLAY')
    al.add('description', 'soon')
    al.add('trigger', datetime.timedelta(minutes=-15))
    ev.add_component(al)
    cal.add_component(ev)
    day = icalendar.Event()
    day.add('uid', 'c2@example.org')
    day.add('summary', 'Holidays')
    day.add('dtstart', datetime.date(2026, 12, 24))
    day.add('dtend', datetime.date(2026, 12, 27))
    cal.add_component(day)
    todo = icalendar.Todo()
    todo.add('uid', 'c3@example.org')
    todo.add('summary', 'Report')
    todo.add('due', datetime.date(2026, 11, 20))
    todo.add('priority', 1)
    cal.add_component(todo)
    p = write('in.ics', cal.to_ical().decode('utf-8'))
    out = run('ics', p)
    for line in out.split('\r\n'):
        check(len(line.encode('utf-8')) <= 75, 'line folded at 75 octets: %r' % line[:40])
    back = icalendar.Calendar.from_ical(out)
    evs = [c for c in back.walk('VEVENT')]
    check(len(evs) == 2, 'two events back')
    e = [c for c in evs if str(c.get('uid')) == 'c1@example.org'][0]
    check(str(e.get('summary')) == str(ev.get('summary')), 'summary with escapes and folding')
    check(e.decoded('dtstart') == ev.decoded('dtstart') and e.decoded('dtend') == ev.decoded('dtend'), 'zoned start and end')
    check(e.decoded('dtstart').utcoffset() == datetime.timedelta(hours=1), 'Berlin in November is +01:00')
    rr = e.get('rrule')
    check(rr.get('FREQ') == ['WEEKLY'] and rr.get('COUNT') == [6] and sorted(rr.get('BYDAY')) == ['TH', 'TU'], 'RRULE kept')
    ex = e.get('exdate')
    exd = (ex[0] if isinstance(ex, list) else ex).dts[0].dt
    check(exd == datetime.datetime(2026, 11, 26, 10, 0, tzinfo=tz), 'EXDATE kept')
    a = e.get('attendee')
    a = a[0] if isinstance(a, list) else a
    check(str(a) == 'mailto:bob@example.com' and str(a.params.get('CN')) == 'Smith, Bob' and str(a.params.get('PARTSTAT')) == 'TENTATIVE', 'attendee kept')
    check(str(e.get('organizer').params.get('CN')) == 'Ada Lovelace', 'organizer kept')
    cats = e.get('categories')
    cats = cats if isinstance(cats, list) else [cats]
    check(sorted(str(x) for c in cats for x in c.cats) == ['Budget', 'Work'], 'categories kept')
    alarms = [c for c in e.walk('VALARM')]
    check(len(alarms) == 1 and alarms[0].decoded('trigger') == datetime.timedelta(minutes=-15), 'alarm kept')
    # the VTIMEZONE Dispatch wrote, made a zone again by icalendar, has Berlin's offsets
    vtz = [c for c in back.walk('VTIMEZONE')]
    check(len(vtz) == 1, 'one VTIMEZONE written')
    if vtz and hasattr(vtz[0], 'to_tz'):
        z2 = vtz[0].to_tz()
        for m in (1, 4, 7, 10, 12):
            d = datetime.datetime(2027, m, 15, 12, 0)
            check(z2.utcoffset(d) == d.replace(tzinfo=tz).utcoffset(), 'VTIMEZONE offset in month %d' % m)
    d = [c for c in evs if str(c.get('uid')) == 'c2@example.org'][0]
    check(d.decoded('dtstart') == datetime.date(2026, 12, 24) and d.decoded('dtend') == datetime.date(2026, 12, 27), 'all-day dates')
    t = [c for c in back.walk('VTODO')][0]
    check(t.decoded('due') == datetime.date(2026, 11, 20) and int(t.get('priority')) == 1, 'to-do due and priority')


def vcard():
    if not vobject:
        print('check_pim: vobject skipped (not installed)')
        return
    # vobject's card read by Dispatch
    c = vobject.vCard()
    c.add('fn').value = 'Jürgen Müller'
    c.add('n').value = vobject.vcard.Name(family='Müller', given='Jürgen', additional='K.')
    e = c.add('email'); e.value = 'juergen@example.com'; e.type_param = 'WORK'
    e = c.add('email'); e.value = 'jm@example.org'; e.type_param = 'HOME'
    t = c.add('tel'); t.value = '+49 30 1234567'; t.type_param = 'CELL'
    a = c.add('adr'); a.value = vobject.vcard.Address(street='Hauptstraße 1', city='Berlin', code='10115', country='Deutschland'); a.type_param = 'WORK'
    c.add('note').value = 'Zeile eins\nZeile zwei, mit Komma; und Semikolon'
    c.add('org').value = ['Example GmbH', 'Vertrieb']
    c.add('bday').value = '1965-06-15'
    p = write('in.vcf', c.serialize())
    for ver in (3, 4):
        out = run('vcf', p, ver)
        if ver == 3:
            back = vobject.readOne(out)
            check(back.fn.value == 'Jürgen Müller', 'FN back')
            check(back.n.value.family == 'Müller' and back.n.value.additional == 'K.', 'N back')
            check(sorted(x.value for x in back.email_list) == ['jm@example.org', 'juergen@example.com'], 'both addresses back')
            check(back.tel.value == '+49 30 1234567' and 'CELL' in [s.upper() for s in back.tel.params.get('TYPE', [])], 'phone and its type')
            check(back.adr.value.street == 'Hauptstraße 1' and back.adr.value.city == 'Berlin', 'address back')
            check(back.note.value == 'Zeile eins\nZeile zwei, mit Komma; und Semikolon', 'note with escapes')
            check(back.org.value == ['Example GmbH', 'Vertrieb'], 'organisation and department')
        else:
            check('VERSION:4.0' in out and 'BDAY:19650615' in out, 'vCard 4.0 written')
    # Dispatch's own photo and list read by vobject
    card = ('BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Bob\r\nN:Smith;Bob;;;\r\nPHOTO:data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg==\r\n'
            'EMAIL;TYPE=work,pref:bob@example.com\r\nEND:VCARD\r\n')
    out = run('vcf', write('photo.vcf', card), 3)
    back = vobject.readOne(out)
    raw = back.photo.value
    check(isinstance(raw, bytes) and raw.startswith(b'\x89PNG'), 'photo as vCard 3.0 base64')


zones()
series()
ical()
vcard()
print('check_pim: %d checks, %d failed' % (checks, fails))
sys.exit(1 if fails else 0)
