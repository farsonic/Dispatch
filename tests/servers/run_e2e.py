#!/usr/bin/env python3
# run_e2e.py - starts tests/servers/mailserver.py's servers with mail of our own, runs the
# dispatch_e2e binary (tests/e2e.c) against them, then checks what the servers were told.
#
#   python3 tests/servers/run_e2e.py <dispatch_e2e binary> [tmpdir]
#
# The key and certificate (for "localhost") and the password are made here, at test time, in
# the temporary directory; nothing secret is kept in the repository. Two runs: an IMAP server
# reached with STARTTLS offering CONDSTORE (synchronising literals), and one with TLS from the
# start offering QRESYNC and LITERAL+.
# SPDX-License-Identifier: GPL-2.0-only
import asyncio, os, secrets, subprocess, sys, threading, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mailserver as ms

run = failed = 0


def check(cond, what):
    global run, failed
    run += 1
    if not cond:
        failed += 1
        print("FAIL (server side) " + what)


def message(subject, i, big=False, frm="bob@example.org"):
    h = ("From: Bob <%s>\r\nTo: Ada <ada@example.com>\r\nSubject: %s\r\nDate: Tue, 17 Nov 2026 10:%02d:00 +0000\r\n"
         "Message-ID: <m%d@example.org>\r\nMIME-Version: 1.0\r\n" % (frm, subject, i % 60, i))
    if not big:
        return (h + "Content-Type: text/plain; charset=utf-8\r\n\r\nHello number %d.\r\n" % i).encode()
    att = "\r\n".join(["QUJDREVGR0hJSktMTU5PUFFSU1RVVldYWVphYmNkZWZnaGlqa2xtbm9wcXJzdHV2d3h5ejAxMjM0NTY3"] * 60)
    return (h + "Content-Type: multipart/mixed; boundary=\"b%d\"\r\n\r\n--b%d\r\nContent-Type: text/plain\r\n\r\n"
            "See the attachment.\r\n--b%d\r\nContent-Type: application/octet-stream; name=\"data%d.bin\"\r\n"
            "Content-Disposition: attachment; filename=\"data%d.bin\"\r\nContent-Transfer-Encoding: base64\r\n\r\n%s\r\n--b%d--\r\n"
            % (i, i, i, i, i, att, i)).encode()


def populate(srv):
    st = srv.store
    for name, special in (("INBOX", None), ("Sent", "\\Sent"), ("Drafts", "\\Drafts"), ("Trash", "\\Trash"),
                          ("Junk", "\\Junk"), ("Archive", "\\Archive"), ("Projects", "noselect"), ("Projects/Caf&AOk-", None)):
        st.boxes[name] = ms.Mailbox(name, special)
    now = time.time() - 3600
    for i in range(1, 31):
        big = i >= 28
        st.boxes["INBOX"].add(message(("Big %d" if big else "Message %d") % i, i, big), ["\\Seen"] if i % 3 == 0 else [], now + i, st)
    for i in (40, 41):
        st.boxes["Projects/Caf&AOk-"].add(message("Project %d" % i, i), [], now, st)
    for i in range(50, 55):
        st.pop.append(["u%d" % i, message("Pop %d" % i, i), False])


def subjects(box):
    out = []
    for m in box.msgs:
        for line in m.data.split(b"\r\n"):
            if line.startswith(b"Subject: "):
                out.append(line[9:].decode())
                break
    return out


def one_run(binary, tmp, profile):
    global run, failed
    d = os.path.join(tmp, "e2e-" + profile.split()[0])
    os.makedirs(d, exist_ok=True)
    for f in os.listdir(d):
        if f.startswith(("store.", "f", "pop")):
            os.remove(os.path.join(d, f))
    key, cert = os.path.join(tmp, "e2e-key.pem"), os.path.join(tmp, "e2e-cert.pem")
    if not os.path.exists(cert):
        subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", key, "-out", cert, "-days", "1",
                        "-subj", "/CN=localhost", "-addext", "subjectAltName=DNS:localhost"], check=True, capture_output=True)
    password = secrets.token_urlsafe(12)
    srv = ms.Server("ada@example.com", password, cert, key)
    populate(srv)
    loop = asyncio.new_event_loop()
    ports = {}
    ready = threading.Event()

    def serve():
        asyncio.set_event_loop(loop)
        p, _ = loop.run_until_complete(ms.serve(srv, profile))
        ports.update(p)
        ready.set()
        loop.run_forever()
    threading.Thread(target=serve, daemon=True).start()
    ready.wait(10)
    args = [binary, d, cert, password] + ["%s=%d" % (k, ports[k]) for k in ("imap", "imaps", "smtp", "pop3s")]
    if "qresync" in profile:
        args.append("qresync")
    p = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    out = []
    for line in p.stdout:
        out.append(line)
        if line.startswith("PAUSE"):
            def change():
                inbox = srv.store.boxes["INBOX"]
                for m in inbox.msgs:
                    if b"Subject: Message 5\r\n" in m.data:
                        m.flags.add("\\Flagged")
                        m.modseq = srv.store.next_modseq()
                for i, m in enumerate(list(inbox.msgs)):
                    if b"Subject: Message 6\r\n" in m.data:
                        inbox.vanished.append((m.uid, srv.store.next_modseq()))
                        inbox.msgs.remove(m)
            done = threading.Event()
            loop.call_soon_threadsafe(lambda: (change(), done.set()))
            done.wait(5)
            p.stdin.write("go\n")
            p.stdin.flush()
    rc = p.wait(120)
    text = "".join(out)
    sys.stdout.write("".join(l for l in out if l.startswith(("FAIL", "imap:", "smtp:", "pop3:"))))
    last = [l for l in out if l.startswith("e2e:")]
    print("e2e (%s): %s" % (profile, last[-1].strip() if last else "no result (exit %d)" % rc))
    st = srv.store
    inbox = subjects(st.boxes["INBOX"])
    check(rc == 0, "the client's own checks (exit %d)" % rc)
    check("Message 1" in inbox and "Message 2" not in inbox and "Message 3" not in inbox, "the deletion and the move reached the INBOX")
    m1 = [m for m in st.boxes["INBOX"].msgs if b"Subject: Message 1\r\n" in m.data]
    check(m1 and {"\\Seen", "\\Flagged"} <= m1[0].flags, "Message 1 was flagged and read")
    check("Message 3" in subjects(st.boxes["Archive"]), "Message 3 moved to Archive")
    rb = st.boxes.get("Receipts &IKw-")
    check(rb is not None and "Message 4" in subjects(rb), "the new folder was made and Message 4 copied into it")
    check("My draft" in subjects(st.boxes["Drafts"]), "the draft was appended")
    check(len(st.boxes["Sent"].msgs) == 1, "the sent message was appended to Sent")
    check(len(st.sent) == 1 and sorted(st.sent[0][1]) == ["ada@example.com", "bob@example.org", "carol@example.net"] and st.sent[0][0] == "ada@example.com",
          "the envelope: from Ada to Bob, Ada and Carol (Bcc), nobody refused")
    check(not st.pop, "the POP3 drop was emptied")
    names = set(c[1] for c in srv.commands)
    for c in ("STARTTLS", "IDLE", "UID", "APPEND", "CREATE", "MAIL", "RCPT", "DATA", "RETR", "DELE"):
        check(c in names or (c == "STARTTLS" and "qresync" in profile), "the client used " + c)
    check(("SELECT-QRESYNC" if "qresync" in profile else "CHANGEDSINCE") in names, "the client used " + ("QRESYNC" if "qresync" in profile else "CHANGEDSINCE"))
    check(not srv.errors, "the servers saw no protocol errors: %s" % srv.errors)
    loop.call_soon_threadsafe(loop.stop)


def main():
    binary = sys.argv[1]
    tmp = sys.argv[2] if len(sys.argv) > 2 else os.environ.get("TMP", "/tmp")
    one_run(binary, tmp, "condstore")
    one_run(binary, tmp, "qresync literalplus")
    print("e2e servers: %d checks, %d failed" % (run, failed))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
