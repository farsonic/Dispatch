#!/usr/bin/env python3
# run_dav.py - starts tests/servers/davserver.py with calendars and contacts of our own, runs the
# dispatch_dave2e binary (tests/dave2e.c) against it, makes changes on the server while it waits,
# then checks what the server was sent.
#
#   python3 tests/servers/run_dav.py <dispatch_dave2e binary> [tmpdir]
#
# The key and certificate (for "localhost") and the password are made here, at test time.
# SPDX-License-Identifier: GPL-2.0-only
import os, secrets, subprocess, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import davserver as ds

run = failed = 0


def check(cond, what):
    global run, failed
    run += 1
    if not cond:
        failed += 1
        print("FAIL (server side) " + what)


def ev(uid, summary, start, extra="", rrule=None, exc=None):
    s = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Test//DAV//EN\r\nBEGIN:VEVENT\r\nUID:%s\r\nDTSTAMP:20261101T120000Z\r\nDTSTART:%s\r\nDURATION:PT1H\r\nSUMMARY:%s\r\n%s" % (uid, start, summary, extra)
    if rrule:
        s += "RRULE:%s\r\n" % rrule
    s += "END:VEVENT\r\n"
    if exc:
        s += "BEGIN:VEVENT\r\nUID:%s\r\nDTSTAMP:20261101T120000Z\r\nRECURRENCE-ID:%s\r\nDTSTART:%s\r\nDURATION:PT1H\r\nSUMMARY:%s (moved)\r\nEND:VEVENT\r\n" % (uid, exc[0], exc[1], summary)
    return (s + "END:VCALENDAR\r\n").encode()


def card(uid, fn, family, given, email, extra=""):
    return ("BEGIN:VCARD\r\nVERSION:3.0\r\nUID:%s\r\nFN:%s\r\nN:%s;%s;;;\r\nEMAIL;TYPE=INTERNET:%s\r\n%sEND:VCARD\r\n" % (uid, fn, family, given, email, extra)).encode()


def populate(srv):
    w = srv.add(ds.Coll("/cal/ada/work/", "cal", "Work", ("VEVENT", "VTODO"), color="#3366CCFF"))
    w.change("standup.ics", ev("standup@example.org", "Standup", "20261116T090000Z", rrule="FREQ=DAILY;COUNT=10", exc=("20261117T090000Z", "20261117T100000Z")))
    w.change("lunch.ics", ev("lunch@example.org", "Lunch", "20261118T120000Z"))
    w.change("review one.ics", ev("review@example.org", "Review", "20261119T150000Z"))
    w.change("old.ics", ev("old@example.org", "Old meeting", "20261020T150000Z"))
    t = srv.add(ds.Coll("/cal/ada/chores/", "cal", "Chores", ("VTODO",)))
    t.change("t1.ics", b"BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Test//DAV//EN\r\nBEGIN:VTODO\r\nUID:t1@example.org\r\nDTSTAMP:20261101T120000Z\r\nSUMMARY:Pay the bills\r\nDUE:20261130T170000Z\r\nEND:VTODO\r\nEND:VCALENDAR\r\n")
    h = srv.add(ds.Coll("/cal/ada/holidays/", "cal", "Holidays", write=False, color="#CC3300", sync=False))
    h.change("ny.ics", ev("ny@example.org", "New Year", "20270101", "").replace(b"DTSTART:20270101", b"DTSTART;VALUE=DATE:20270101").replace(b"DURATION:PT1H", b"DURATION:P1D"))
    b = srv.add(ds.Coll("/cal/bob/team/", "cal", "Team", write=False))
    b.change("offsite.ics", ev("offsite@example.org", "Offsite", "20261210T090000Z"))
    f = srv.add(ds.Coll("/card/ada/friends/", "book", "Friends"))
    f.change("bob.vcf", card("bob@example.org", "Bob Builder", "Builder", "Bob", "bob@example.org"))
    f.change("carol.vcf", card("carol@example.org", "Carol Example", "Example", "Carol", "carol@example.net"))
    return w, f


def server_changes(srv, w, f):
    with srv.lock:
        w.change("standup.ics", ev("standup@example.org", "Standup", "20261116T090000Z", "DESCRIPTION:Changed on the server\r\n", rrule="FREQ=DAILY;COUNT=10", exc=("20261117T090000Z", "20261117T100000Z")))
        w.change("retro.ics", ev("retro@example.org", "Retro", "20261127T160000Z"))
        w.change("old.ics", None)
        f.change("eve.vcf", card("eve@example.org", "Eve Example", "Example", "Eve", "eve@example.com"))
        f.min_seq = f.seq          # the client's token for Friends is now too old: it must list everything


def main():
    binary = sys.argv[1]
    tmp = sys.argv[2] if len(sys.argv) > 2 else os.environ.get("TMP", "/tmp")
    d = os.path.join(tmp, "dave2e-store")
    os.makedirs(d, exist_ok=True)
    for x in os.listdir(d):
        if x.startswith(("store.", "cal", "ab", "dav", "people", "f")):
            os.remove(os.path.join(d, x))
    key, cert = os.path.join(tmp, "dav-key.pem"), os.path.join(tmp, "dav-cert.pem")
    if not os.path.exists(cert):
        subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", key, "-out", cert, "-days", "1",
                        "-subj", "/CN=localhost", "-addext", "subjectAltName=DNS:localhost"], check=True, capture_output=True)
    password = secrets.token_urlsafe(12)
    srv = ds.Server("ada", password)
    w, f = populate(srv)
    httpd, port = ds.serve(srv, cert, key)
    p = subprocess.Popen([binary, d, cert, password, str(port)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    out = []
    for line in p.stdout:
        out.append(line)
        if line.startswith("PAUSE server"):
            server_changes(srv, w, f)
            p.stdin.write("go\n"); p.stdin.flush()
        elif line.startswith("PAUSE check"):
            p.stdin.write("go\n"); p.stdin.flush()
    rc = p.wait(120)
    sys.stdout.write("".join(l for l in out if l.startswith(("FAIL", "dav:"))))
    last = [l for l in out if l.startswith("dave2e:")]
    print("dave2e: %s" % (last[-1].strip()[8:] if last else "no result (exit %d)" % rc))
    check(rc == 0, "the client's own checks (exit %d)" % rc)
    body = lambda c, n: c.items[n][1].decode() if n in c.items else ""
    allw = "".join(body(w, n) for n in w.items)
    check("SUMMARY:Planning" in allw, "the new event reached Work")
    check("LOCATION:The canteen" in body(w, "lunch.ics"), "the edited event reached Work")
    check("review one.ics" not in w.items, "the deleted event went from Work")
    check("Changed on the server" in body(w, "standup.ics") and "Changed here" not in body(w, "standup.ics"), "the conflict: the server's copy stayed")
    check("Water the plants" in "".join(body(srv.colls["/cal/ada/chores/"], n) for n in srv.colls["/cal/ada/chores/"].items), "the new to-do reached Chores")
    check(any("FN:Dora Explorer" in body(f, n) for n in f.items), "the new contact reached Friends")
    check("NOTE:Met at the fair" in body(f, "carol.vcf"), "the edited contact reached Friends")
    check(not any(r[0] in ("put", "delete") and "/holidays/" in r[1] or "/bob/" in r[1] for r in srv.requests if r[0] in ("put", "delete")), "nothing was sent to the read-only calendars")
    syncs = [r for r in srv.requests if r[0] == "sync"]
    check(any(r[1] for r in syncs) and any(not r[1] for r in syncs), "sync-collection with and without a token")
    check(any(r[0] == "PROPFIND" and r[1] == "/.well-known/caldav" for r in srv.requests), "discovery through /.well-known/caldav")
    check(any(r[0] == "PROPFIND" and r[1] == "/cal/ada/holidays/" and r[2] == "1" for r in srv.requests), "a collection without sync-token listed by its etags (Depth 1)")
    check(any(r[0] == "PROPFIND" and r[1] == "/.well-known/carddav" for r in srv.requests), "discovery through /.well-known/carddav")
    check(not srv.errors, "the server saw no protocol errors: %s" % srv.errors)
    httpd.shutdown()
    print("dav servers: %d checks, %d failed" % (run, failed))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
