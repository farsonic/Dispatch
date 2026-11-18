#!/usr/bin/env python3
# mailserver.py - IMAP, SMTP and POP3 test servers for Dispatch's end-to-end test (asyncio + ssl).
#
# They share one mail store in memory and are strict: anything a client says that the RFCs don't
# allow (a command in the wrong state, a password before TLS, a literal sent before the server's
# go-ahead, a bare LF in SMTP data, a Bcc field left in a message sent, a SIZE that isn't the
# message's ...) is answered BAD/5xx and noted in Server.errors, which the test asserts empty.
# The certificate is made at test time with openssl (tests/servers/run_e2e.py); none is kept.
#
#   IMAP  (RFC 3501 + IDLE, UIDPLUS, MOVE, SPECIAL-USE, CONDSTORE, QRESYNC, ENABLE, ESEARCH,
#          SASL-IR, LITERAL+ by profile), STARTTLS or TLS from the start
#   SMTP  submission: EHLO, STARTTLS, AUTH PLAIN/LOGIN, SIZE, 8BITMIME, PIPELINING, DSN;
#          mail for the account's own address is delivered to its INBOX and POP3 drop
#   POP3  TLS from the start or STLS, USER/PASS, APOP, CAPA, UIDL, LIST, STAT, TOP, RETR, DELE, QUIT
#
# SPDX-License-Identifier: GPL-2.0-only
import asyncio, base64, email, email.policy, hashlib, re, ssl, time

CRLF = b"\r\n"
MONTHS = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"]


def idate(t):
    tm = time.gmtime(t)
    return '"%02d-%s-%04d %02d:%02d:%02d +0000"' % (tm.tm_mday, MONTHS[tm.tm_mon - 1], tm.tm_year, tm.tm_hour, tm.tm_min, tm.tm_sec)


def qstr(s):
    if isinstance(s, bytes):
        s = s.decode("utf-8", "replace")
    if s is None:
        return "NIL"
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


class Msg:
    def __init__(self, uid, data, flags=(), when=None, modseq=1):
        self.uid = uid
        self.data = data
        self.flags = set(flags)
        self.when = when or time.time()
        self.modseq = modseq


class Mailbox:
    def __init__(self, name, special=None, uidvalidity=None):
        self.name = name
        self.special = special
        self.uidvalidity = uidvalidity or 1000 + len(name)
        self.uidnext = 1
        self.msgs = []
        self.vanished = []          # (uid, modseq) expunged
        self.subscribed = True

    def add(self, data, flags=(), when=None, store=None):
        m = Msg(self.uidnext, data, flags, when, store.next_modseq() if store else 1)
        self.uidnext += 1
        self.msgs.append(m)
        return m

    def highest(self):
        return max([m.modseq for m in self.msgs] + [v[1] for v in self.vanished] + [1])


class Store:
    def __init__(self):
        self.modseq = 10
        self.boxes = {}
        self.pop = []               # [uidl, data, deleted]
        self.sent = []              # (from, rcpts, data) through SMTP
        self.listeners = []         # IMAP sessions in IDLE

    def next_modseq(self):
        self.modseq += 1
        return self.modseq

    def box(self, name):
        if name.upper() == "INBOX":
            name = "INBOX"
        return self.boxes.get(name)

    def deliver(self, data):
        self.box("INBOX").add(data, store=self)
        self.pop.append(["d%d" % (len(self.pop) + 1), data, False])
        for l in list(self.listeners):
            l.notify()


class Server:
    def __init__(self, user, password, certfile, keyfile):
        self.user = user
        self.password = password
        self.errors = []
        self.commands = []
        self.store = Store()
        self.ctx = ssl.create_default_context(ssl.Purpose.CLIENT_AUTH)
        self.ctx.load_cert_chain(certfile, keyfile)
        self.ctx.minimum_version = ssl.TLSVersion.TLSv1_2

    def error(self, proto, what):
        self.errors.append("%s: %s" % (proto, what))


# ------------------------------------------------------------------------------------------ IMAP

class Bad(Exception):
    pass


def tokenize(b):
    """an IMAP command line (literals already inlined as bytes) into a nested list"""
    out, stack, i = [], [], 0
    cur = out
    while i < len(b):
        c = b[i:i + 1]
        if c == b" ":
            i += 1
        elif c == b"(":
            n = []
            cur.append(n)
            stack.append(cur)
            cur = n
            i += 1
        elif c == b")":
            if not stack:
                raise Bad("unbalanced )")
            cur = stack.pop()
            i += 1
        elif c == b'"':
            j, s = i + 1, bytearray()
            while j < len(b) and b[j:j + 1] != b'"':
                if b[j:j + 1] == b"\\":
                    j += 1
                    if b[j:j + 1] not in (b'"', b"\\"):
                        raise Bad("bad escape in a quoted string")
                if b[j:j + 1] in (b"\r", b"\n"):
                    raise Bad("line break in a quoted string")
                s += b[j:j + 1]
                j += 1
            if j >= len(b):
                raise Bad("unterminated string")
            cur.append(bytes(s))
            i = j + 1
        elif c == b"\x00":           # a literal: \0 length \0 bytes
            j = b.index(b"\x00", i + 1)
            n = int(b[i + 1:j])
            cur.append(bytes(b[j + 1:j + 1 + n]))
            i = j + 1 + n
        else:
            j = i
            depth = 0
            while j < len(b):
                ch = b[j:j + 1]
                if ch == b"[":
                    depth += 1
                elif ch == b"]":
                    depth -= 1
                elif depth == 0 and ch in (b" ", b"(", b")"):
                    break
                j += 1
            cur.append(b[i:j].decode("latin-1"))
            i = j
    if stack:
        raise Bad("unbalanced (")
    return out


def seqset(s, top):
    out = set()
    if not re.fullmatch(r"(\d+|\*)(:(\d+|\*))?(,(\d+|\*)(:(\d+|\*))?)*", s):
        raise Bad("bad sequence set " + s)
    for part in s.split(","):
        a, _, b = part.partition(":")
        a = top if a == "*" else int(a)
        b = a if not b else (top if b == "*" else int(b))
        if a == 0 or b == 0:
            raise Bad("0 in a sequence set")
        lo, hi = min(a, b), max(a, b)
        out.update(range(lo, hi + 1))
    return out


def uidset_str(uids):
    uids = sorted(uids)
    out, i = [], 0
    while i < len(uids):
        j = i
        while j + 1 < len(uids) and uids[j + 1] == uids[j] + 1:
            j += 1
        out.append(str(uids[i]) if i == j else "%d:%d" % (uids[i], uids[j]))
        i = j + 1
    return ",".join(out)


def bodystructure(m):
    if m.is_multipart():
        parts = "".join(bodystructure(p) for p in m.get_payload())
        b = m.get_param("boundary")
        return "(%s %s (\"boundary\" %s) NIL NIL NIL)" % (parts, qstr(m.get_content_subtype()), qstr(b))
    params = m.get_params() or []
    pl = " ".join("%s %s" % (qstr(k), qstr(v)) for k, v in params[1:]) if len(params) > 1 else ""
    payload = m.get_payload(decode=False)
    if isinstance(payload, list):
        payload = ""
    raw = payload.encode("utf-8", "replace") if isinstance(payload, str) else bytes(payload)
    enc = (m.get("Content-Transfer-Encoding") or "7bit").lower()
    disp = m.get("Content-Disposition")
    d = "NIL"
    if disp:
        dp = m.get_params(header="content-disposition") or []
        dl = " ".join("%s %s" % (qstr(k), qstr(v)) for k, v in dp[1:])
        d = "(%s %s)" % (qstr(dp[0][0]), "(" + dl + ")" if dl else "NIL")
    s = "(%s %s %s NIL NIL %s %d" % (qstr(m.get_content_maintype()), qstr(m.get_content_subtype()), "(" + pl + ")" if pl else "NIL", qstr(enc), len(raw))
    if m.get_content_maintype() == "text":
        s += " %d" % raw.count(b"\n")
    return s + " NIL %s NIL NIL)" % d


def section_bytes(data, sec):
    msg = email.message_from_bytes(data, policy=email.policy.compat32)
    if sec == "":
        return data
    if sec == "HEADER":
        k = data.find(b"\r\n\r\n")
        return data[:k + 4] if k >= 0 else data
    if sec == "TEXT":
        k = data.find(b"\r\n\r\n")
        return data[k + 4:] if k >= 0 else b""
    part = msg
    for n in sec.split("."):
        n = int(n)
        if part.is_multipart():
            part = part.get_payload()[n - 1]
        elif n != 1:
            raise Bad("no such section")
    p = part.get_payload(decode=False)
    return p.encode("latin-1", "replace") if isinstance(p, str) else b""


class Imap:
    def __init__(self, srv, reader, writer, implicit, profile):
        self.srv, self.r, self.w = srv, reader, writer
        self.tls = implicit
        self.profile = profile
        self.state = "notauth"
        self.box = None
        self.readonly = False
        self.qresync = False
        self.condstore = False
        self.idle_event = None

    def caps(self):
        c = ["IMAP4rev1"]
        if not self.tls:
            return c + ["STARTTLS", "LOGINDISABLED"]
        c += ["AUTH=PLAIN", "SASL-IR", "UIDPLUS", "MOVE", "SPECIAL-USE", "IDLE", "ENABLE", "ESEARCH", "LIST-EXTENDED"]
        if "condstore" in self.profile:
            c += ["CONDSTORE"]
        if "qresync" in self.profile:
            c += ["CONDSTORE", "QRESYNC"]
        if "literalplus" in self.profile:
            c += ["LITERAL+"]
        return c

    def bad(self, what):
        self.srv.error("imap", what)

    async def send(self, s):
        self.w.write(s.encode("utf-8") + CRLF if isinstance(s, str) else s)
        await self.w.drain()

    async def read_command(self):
        """a whole command, literals in as \\0n\\0bytes; None at the end"""
        out = bytearray()
        while True:
            line = await self.r.readline()
            if not line:
                return None
            if not line.endswith(CRLF):
                self.bad("a line not ended by CRLF: %r" % line[:60])
                line = line.rstrip(b"\n") + CRLF
            line = line[:-2]
            m = re.search(rb"\{(\d+)(\+?)\}$", line)
            if not m:
                out += line
                return bytes(out)
            n, plus = int(m.group(1)), m.group(2) == b"+"
            out += line[:m.start()]
            if plus and "literalplus" not in self.profile:
                self.bad("LITERAL+ used though not offered")
            if not plus:
                # the client must wait for the go-ahead: nothing may have come yet
                try:
                    early = await asyncio.wait_for(self.r.read(1), 0.15)
                    if early:
                        self.bad("literal data sent before the server's continuation")
                        out += b"\x00%d\x00" % n + early + await self.r.readexactly(n - 1)
                        continue
                except asyncio.TimeoutError:
                    pass
                await self.send("+ Ready for literal data")
            out += b"\x00%d\x00" % n + await self.r.readexactly(n)

    async def run(self):
        await self.send("* OK [CAPABILITY %s] Dispatch test IMAP server ready" % " ".join(self.caps()))
        while True:
            cmd = await self.read_command()
            if cmd is None:
                return
            try:
                toks = tokenize(cmd)
            except (Bad, ValueError) as e:
                self.bad("unparsable command %r: %s" % (cmd[:80], e))
                await self.send("* BAD what")
                continue
            if len(toks) < 2 or not isinstance(toks[0], str) or not re.fullmatch(r"[A-Za-z0-9.]+", toks[0]):
                self.bad("no tag or command: %r" % cmd[:80])
                await self.send("* BAD no tag")
                continue
            tag, name, args = toks[0], toks[1].upper(), toks[2:]
            self.srv.commands.append(("imap", name))
            try:
                done = await self.dispatch(tag, name, args)
                if done == "logout":
                    return
            except Bad as e:
                self.bad("%s %s: %s" % (name, args[:3], e))
                await self.send("%s BAD %s" % (tag, e))

    def need(self, *states):
        if self.state not in states:
            raise Bad("not allowed in state " + self.state)

    def mbox_name(self, a):
        if isinstance(a, bytes):
            a = a.decode("utf-8")
        if not isinstance(a, str):
            raise Bad("mailbox name expected")
        if not re.fullmatch(r"[\x20-\x7e]+", a):
            raise Bad("mailbox name not in modified UTF-7")
        return "INBOX" if a.upper() == "INBOX" else a

    async def dispatch(self, tag, name, a):
        srv, st = self.srv, self.srv.store
        if name == "CAPABILITY":
            await self.send("* CAPABILITY " + " ".join(self.caps()))
        elif name == "NOOP":
            pass
        elif name == "LOGOUT":
            await self.send("* BYE see you")
            await self.send(tag + " OK LOGOUT done")
            return "logout"
        elif name == "STARTTLS":
            self.need("notauth")
            if self.tls:
                raise Bad("TLS is on already")
            await self.send(tag + " OK begin TLS")
            # anything the client sent after STARTTLS before the handshake is an error
            if self.r._buffer:
                self.bad("data after STARTTLS before the handshake")
            await self.w.start_tls(srv.ctx)
            self.tls = True
            return
        elif name == "LOGIN":
            self.need("notauth")
            if not self.tls:
                await self.send(tag + " NO [PRIVACYREQUIRED] LOGINDISABLED")
                self.bad("LOGIN before TLS")
                return
            if len(a) != 2:
                raise Bad("LOGIN takes two arguments")
            u, p = [x.decode() if isinstance(x, bytes) else x for x in a]
            if u != srv.user or p != srv.password:
                await self.send(tag + " NO [AUTHENTICATIONFAILED] no")
                return
            self.state = "auth"
        elif name == "AUTHENTICATE":
            self.need("notauth")
            if not self.tls:
                raise Bad("AUTHENTICATE before TLS")
            if not a or a[0].upper() != "PLAIN":
                raise Bad("only PLAIN here")
            if len(a) > 1:
                resp = a[1]
            else:
                await self.send("+ ")
                resp = (await self.r.readline()).rstrip(b"\r\n").decode()
            try:
                z, u, p = base64.b64decode(resp, validate=True).split(b"\0")
            except Exception:
                raise Bad("bad PLAIN response")
            if u.decode() != srv.user or p.decode() != srv.password:
                await self.send(tag + " NO [AUTHENTICATIONFAILED] no")
                return
            self.state = "auth"
            await self.send(tag + " OK [CAPABILITY %s] logged in" % " ".join(self.caps()))
            return
        elif name == "ENABLE":
            self.need("auth")
            en = [x.upper() for x in a]
            if "QRESYNC" in en and "qresync" in self.profile:
                self.qresync = self.condstore = True
                await self.send("* ENABLED QRESYNC")
        elif name in ("LIST", "LSUB"):
            self.need("auth", "selected")
            if len(a) < 2:
                raise Bad("LIST takes a reference and a pattern")
            special = len(a) >= 4 and str(a[2]).upper() == "RETURN" and isinstance(a[3], list)
            for b in sorted(st.boxes.values(), key=lambda b: b.name):
                if name == "LSUB" and not b.subscribed:
                    continue
                attrs = [] if "/" in b.name or not any(x.startswith(b.name + "/") for x in st.boxes) else ["\\HasChildren"]
                if b.special == "noselect":
                    attrs.append("\\Noselect")
                elif b.special and (special or name == "LIST"):
                    attrs.append(b.special)
                await self.send("* %s (%s) \"/\" %s" % (name, " ".join(attrs), qstr(b.name)))
        elif name in ("SELECT", "EXAMINE"):
            self.need("auth", "selected")
            b = st.box(self.mbox_name(a[0]) if a else "")
            if not b or b.special == "noselect":
                self.state = "auth"
                await self.send(tag + " NO no such mailbox")
                return
            self.box, self.state, self.readonly = b, "selected", name == "EXAMINE"
            params = a[1] if len(a) > 1 else None
            q = None
            if params is not None:
                if not isinstance(params, list):
                    raise Bad("SELECT parameters must be a list")
                if params and params[0].upper() == "CONDSTORE":
                    if "condstore" not in self.profile and "qresync" not in self.profile:
                        raise Bad("CONDSTORE not offered")
                    self.condstore = True
                elif params and params[0].upper() == "QRESYNC":
                    if not self.qresync:
                        raise Bad("QRESYNC used without ENABLE")
                    q = params[1]
            await self.send("* FLAGS (\\Seen \\Answered \\Flagged \\Deleted \\Draft $Forwarded $Junk)")
            await self.send("* %d EXISTS" % len(b.msgs))
            await self.send("* OK [UIDVALIDITY %d] ok" % b.uidvalidity)
            await self.send("* OK [UIDNEXT %d] ok" % b.uidnext)
            if self.condstore:
                await self.send("* OK [HIGHESTMODSEQ %d] ok" % b.highest())
            if q is not None:
                srv.commands.append(("imap", "SELECT-QRESYNC"))
                uv, ms = int(q[0]), int(q[1])
                if uv == b.uidvalidity:
                    gone = [u for u, m in b.vanished if m > ms]
                    if gone:
                        await self.send("* VANISHED (EARLIER) " + uidset_str(gone))
                    for i, m in enumerate(b.msgs):
                        if m.modseq > ms:
                            await self.send("* %d FETCH (UID %d FLAGS (%s) MODSEQ (%d))" % (i + 1, m.uid, " ".join(sorted(m.flags)), m.modseq))
            await self.send("%s OK [%s] done" % (tag, "READ-ONLY" if self.readonly else "READ-WRITE"))
            return
        elif name == "CREATE":
            self.need("auth", "selected")
            n = self.mbox_name(a[0])
            if st.box(n):
                await self.send(tag + " NO [ALREADYEXISTS] exists")
                return
            st.boxes[n] = Mailbox(n, uidvalidity=5000 + len(st.boxes))
        elif name == "DELETE":
            self.need("auth", "selected")
            n = self.mbox_name(a[0])
            if n == "INBOX" or not st.box(n):
                await self.send(tag + " NO can't")
                return
            del st.boxes[n]
        elif name == "RENAME":
            self.need("auth", "selected")
            o, n = self.mbox_name(a[0]), self.mbox_name(a[1])
            if not st.box(o) or st.box(n):
                await self.send(tag + " NO can't")
                return
            b = st.boxes.pop(o)
            b.name = n
            st.boxes[n] = b
        elif name == "SUBSCRIBE":
            self.need("auth", "selected")
        elif name == "APPEND":
            self.need("auth", "selected")
            b = st.box(self.mbox_name(a[0]))
            flags, when, i = [], None, 1
            if i < len(a) and isinstance(a[i], list):
                flags = a[i]
                i += 1
            if i < len(a) and isinstance(a[i], bytes) and re.fullmatch(rb"\d{1,2}-[A-Z][a-z]{2}-\d{4} \d\d:\d\d:\d\d [+-]\d{4}", a[i]):
                when = time.mktime(time.strptime(a[i][:20].decode(), "%d-%b-%Y %H:%M:%S")) - time.timezone
                i += 1
            if i != len(a) - 1 or not isinstance(a[i], bytes):
                raise Bad("APPEND takes a literal")
            for f in flags:
                if f not in ("\\Seen", "\\Answered", "\\Flagged", "\\Draft", "\\Deleted", "$Forwarded", "$Junk"):
                    raise Bad("strange flag " + f)
            if not b:
                await self.send(tag + " NO [TRYCREATE] no such mailbox")
                return
            data = a[i]
            if b"\n" in data.replace(CRLF, b""):
                self.bad("APPEND with bare LF line ends")
            m = b.add(data, flags, when, st)
            await self.send("%s OK [APPENDUID %d %d] appended" % (tag, b.uidvalidity, m.uid))
            return
        elif name == "IDLE":
            self.need("selected")
            await self.send("+ idling")
            self.idle_event = asyncio.Event()
            st.listeners.append(self)
            seen = len(self.box.msgs)
            try:
                while True:
                    rd = asyncio.ensure_future(self.r.readline())
                    ev = asyncio.ensure_future(self.idle_event.wait())
                    done, _ = await asyncio.wait([rd, ev], return_when=asyncio.FIRST_COMPLETED)
                    if ev in done:
                        self.idle_event.clear()
                        if len(self.box.msgs) != seen:
                            seen = len(self.box.msgs)
                            await self.send("* %d EXISTS" % seen)
                    if rd in done:
                        line = rd.result()
                        if line != b"DONE\r\n":
                            self.bad("IDLE ended by %r" % line)
                        ev.cancel()
                        break
                    rd.cancel()
            finally:
                st.listeners.remove(self)
        elif name == "CLOSE":
            self.need("selected")
            self.expunge(None)
            self.state, self.box = "auth", None
        elif name == "EXPUNGE":
            self.need("selected")
            for s in self.expunge(None):
                await self.send("* %d EXPUNGE" % s)
        elif name == "UID":
            self.need("selected")
            if not a:
                raise Bad("UID what")
            return await self.uid(tag, a[0].upper(), a[1:])
        elif name == "STATUS":
            self.need("auth", "selected")
            b = st.box(self.mbox_name(a[0]))
            await self.send("* STATUS %s (MESSAGES %d UIDNEXT %d)" % (qstr(b.name), len(b.msgs), b.uidnext))
        else:
            raise Bad("unknown command " + name)
        await self.send(tag + " OK " + name + " done")

    def notify(self):
        if self.idle_event:
            self.idle_event.set()

    def expunge(self, uids):
        b, out = self.box, []
        for i in range(len(b.msgs) - 1, -1, -1):
            m = b.msgs[i]
            if "\\Deleted" in m.flags and (uids is None or m.uid in uids):
                out.append(i + 1)
                b.vanished.append((m.uid, self.srv.store.next_modseq()))
                del b.msgs[i]
        return out

    async def uid(self, tag, cmd, a):
        b, st = self.box, self.srv.store
        top = b.msgs[-1].uid if b.msgs else 0
        if cmd == "FETCH":
            uids = seqset(a[0], top) if top else set()
            items = a[1] if isinstance(a[1], list) else [a[1]]
            changed = None
            if len(a) > 2:
                if not isinstance(a[2], list) or len(a[2]) != 2 or a[2][0].upper() != "CHANGEDSINCE":
                    raise Bad("bad FETCH modifier")
                if not self.condstore and "condstore" not in self.profile and "qresync" not in self.profile:
                    raise Bad("CHANGEDSINCE without CONDSTORE")
                changed = int(a[2][1])
                self.srv.commands.append(("imap", "CHANGEDSINCE"))
            want = [str(x).upper() for x in items]
            if any(isinstance(x, list) for x in items):
                raise Bad("nested lists in FETCH items")
            if not top and a[0].endswith("*"):
                pass
            # "n:*" with n past the last UID still gives the last one (RFC 3501 6.4.8)
            if top and a[0].endswith(":*") and int(a[0].split(":")[0]) > top:
                uids = {top}
            for i, m in enumerate(b.msgs):
                if m.uid not in uids or (changed is not None and m.modseq <= changed):
                    continue
                parts = ["UID %d" % m.uid]
                lits = []
                for it in want:
                    if it == "UID":
                        continue
                    if it == "FLAGS":
                        parts.append("FLAGS (%s)" % " ".join(sorted(m.flags)))
                    elif it == "RFC822.SIZE":
                        parts.append("RFC822.SIZE %d" % len(m.data))
                    elif it == "INTERNALDATE":
                        parts.append("INTERNALDATE " + idate(m.when))
                    elif it == "MODSEQ":
                        parts.append("MODSEQ (%d)" % m.modseq)
                    elif it == "BODYSTRUCTURE":
                        parts.append("BODYSTRUCTURE " + bodystructure(email.message_from_bytes(m.data, policy=email.policy.compat32)))
                    elif it.startswith("BODY.PEEK[") or it.startswith("BODY["):
                        mm = re.fullmatch(r"BODY(?:\.PEEK)?\[([0-9.]*|HEADER|TEXT)\](?:<(\d+)\.(\d+)>)?", it)
                        if not mm:
                            raise Bad("FETCH item " + it)
                        data = section_bytes(m.data, mm.group(1))
                        name = "BODY[%s]" % mm.group(1)
                        if mm.group(2):
                            o, l = int(mm.group(2)), int(mm.group(3))
                            data = data[o:o + l]
                            name += "<%d>" % o
                        if not it.startswith("BODY.PEEK"):
                            m.flags.add("\\Seen")
                        parts.append(None)
                        lits.append((name, data))
                    else:
                        raise Bad("FETCH item " + it)
                if changed is not None and "MODSEQ" not in want:
                    parts.append("MODSEQ (%d)" % m.modseq)
                out = ("* %d FETCH (" % (i + 1)).encode()
                li = 0
                first = True
                for p in parts:
                    if not first:
                        out += b" "
                    first = False
                    if p is None:
                        n, d = lits[li]
                        li += 1
                        out += ("%s {%d}" % (n, len(d))).encode() + CRLF + d
                    else:
                        out += p.encode()
                await self.send(out + b")" + CRLF)
        elif cmd == "STORE":
            if self.readonly:
                raise Bad("STORE in a read-only folder")
            uids = seqset(a[0], top) if top else set()
            op = a[1].upper()
            if op not in ("+FLAGS", "-FLAGS", "FLAGS", "+FLAGS.SILENT", "-FLAGS.SILENT", "FLAGS.SILENT"):
                raise Bad("STORE " + op)
            fl = a[2] if isinstance(a[2], list) else [a[2]]
            for f in fl:
                if f not in ("\\Seen", "\\Answered", "\\Flagged", "\\Draft", "\\Deleted", "$Forwarded", "$Junk"):
                    raise Bad("strange flag " + f)
            for i, m in enumerate(b.msgs):
                if m.uid not in uids:
                    continue
                if op.startswith("+"):
                    m.flags |= set(fl)
                elif op.startswith("-"):
                    m.flags -= set(fl)
                else:
                    m.flags = set(fl)
                m.modseq = st.next_modseq()
                if not op.endswith(".SILENT"):
                    await self.send("* %d FETCH (UID %d FLAGS (%s))" % (i + 1, m.uid, " ".join(sorted(m.flags))))
        elif cmd == "SEARCH":
            ret = None
            if a and str(a[0]).upper() == "RETURN":
                ret = a[1]
                a = a[2:]
            crit = [str(x).upper() for x in a]
            uids = [m.uid for m in b.msgs]
            if crit == ["ALL"]:
                pass
            elif len(crit) == 2 and crit[0] == "UID":
                s = seqset(crit[1], top) if top else set()
                uids = [u for u in uids if u in s]
            else:
                raise Bad("SEARCH " + " ".join(crit))
            if ret is not None:
                await self.send("* ESEARCH (TAG %s) UID%s" % (qstr(tag), (" ALL " + uidset_str(uids)) if uids else ""))
            else:
                await self.send("* SEARCH" + "".join(" %d" % u for u in uids))
        elif cmd in ("COPY", "MOVE"):
            uids = seqset(a[0], top) if top else set()
            dest = st.box(self.mbox_name(a[1]))
            if not dest:
                await self.send(tag + " NO [TRYCREATE] no such mailbox")
                return
            src, dst = [], []
            for m in list(b.msgs):
                if m.uid in uids:
                    n = dest.add(m.data, m.flags - {"\\Deleted"}, m.when, st)
                    src.append(m.uid)
                    dst.append(n.uid)
            code = "[COPYUID %d %s %s]" % (dest.uidvalidity, uidset_str(src), uidset_str(dst)) if src else ""
            if cmd == "MOVE":
                await self.send("* OK %s moved" % code)
                for m in b.msgs:
                    if m.uid in uids:
                        m.flags.add("\\Deleted")
                for s in self.expunge(set(uids)):
                    await self.send("* %d EXPUNGE" % s)
                await self.send(tag + " OK MOVE done")
            else:
                await self.send("%s OK %s copied" % (tag, code))
            for l in list(st.listeners):
                l.notify()
            return
        elif cmd == "EXPUNGE":
            uids = seqset(a[0], top) if top else set()
            for s in self.expunge(uids):
                await self.send("* %d EXPUNGE" % s)
        else:
            raise Bad("UID " + cmd)
        await self.send(tag + " OK UID " + cmd + " done")


# ------------------------------------------------------------------------------------------ SMTP

class Smtp:
    def __init__(self, srv, reader, writer, implicit):
        self.srv, self.r, self.w = srv, reader, writer
        self.tls = implicit
        self.ehlo = False
        self.authed = False
        self.mail = None
        self.rcpt = []
        self.size = None

    def bad(self, what):
        self.srv.error("smtp", what)

    async def send(self, s):
        self.w.write(s.encode() + CRLF)
        await self.w.drain()

    async def run(self):
        await self.send("220 smtp.example.com ESMTP Dispatch test")
        while True:
            line = await self.r.readline()
            if not line:
                return
            if not line.endswith(CRLF):
                self.bad("a line not ended by CRLF")
            line = line.rstrip(b"\r\n").decode("utf-8", "replace")
            verb = line.split(" ")[0].upper()
            self.srv.commands.append(("smtp", verb))
            if verb == "EHLO":
                self.ehlo = True
                self.mail, self.rcpt = None, []
                ext = ["smtp.example.com hello", "SIZE 10000000", "8BITMIME", "PIPELINING", "DSN", "ENHANCEDSTATUSCODES"]
                ext += ["AUTH PLAIN LOGIN"] if self.tls else ["STARTTLS"]
                for i, e in enumerate(ext):
                    await self.send("250%s%s" % (" " if i == len(ext) - 1 else "-", e))
            elif verb == "STARTTLS":
                if self.tls or not self.ehlo:
                    self.bad("STARTTLS out of place")
                    await self.send("503 5.5.1 no")
                    continue
                await self.send("220 2.0.0 go ahead")
                if self.r._buffer:
                    self.bad("data after STARTTLS before the handshake")
                await self.w.start_tls(self.srv.ctx)
                self.tls, self.ehlo = True, False
            elif verb == "AUTH":
                if not self.tls or not self.ehlo or self.authed:
                    self.bad("AUTH out of place (TLS %s)" % self.tls)
                    await self.send("503 5.5.1 no")
                    continue
                p = line.split(" ")
                if p[1].upper() == "PLAIN":
                    resp = p[2] if len(p) > 2 else None
                    if resp is None:
                        await self.send("334 ")
                        resp = (await self.r.readline()).rstrip(b"\r\n").decode()
                    try:
                        _, u, pw = base64.b64decode(resp, validate=True).split(b"\0")
                        u, pw = u.decode(), pw.decode()
                    except Exception:
                        u = pw = None
                elif p[1].upper() == "LOGIN":
                    await self.send("334 VXNlcm5hbWU6")
                    u = base64.b64decode((await self.r.readline()).strip()).decode()
                    await self.send("334 UGFzc3dvcmQ6")
                    pw = base64.b64decode((await self.r.readline()).strip()).decode()
                else:
                    await self.send("504 5.5.4 no such mechanism")
                    continue
                if u == self.srv.user and pw == self.srv.password:
                    self.authed = True
                    await self.send("235 2.7.0 Authentication successful")
                else:
                    await self.send("535 5.7.8 no")
            elif verb == "MAIL":
                m = re.fullmatch(r"MAIL FROM:<([^<>]*)>((?: [A-Z0-9]+=[^ ]+| SMTPUTF8)*)", line, re.I)
                if not self.authed or not m or self.mail is not None:
                    self.bad("MAIL out of place or malformed: " + line)
                    await self.send("503 5.5.1 no")
                    continue
                params = dict(x.split("=", 1) if "=" in x else (x, "") for x in m.group(2).split())
                self.size = int(params["SIZE"]) if "SIZE" in params else None
                self.mail, self.rcpt = m.group(1), []
                await self.send("250 2.1.0 ok")
            elif verb == "RCPT":
                m = re.fullmatch(r"RCPT TO:<([^<>@]+@[^<>]+)>( NOTIFY=[A-Z,]+)?", line, re.I)
                if self.mail is None or not m:
                    self.bad("RCPT out of place or malformed: " + line)
                    await self.send("503 5.5.1 no")
                    continue
                if m.group(1).startswith("nobody@"):
                    await self.send("550 5.1.1 no such user")
                    continue
                self.rcpt.append(m.group(1))
                await self.send("250 2.1.5 ok")
            elif verb == "DATA":
                if self.mail is None or not self.rcpt:
                    await self.send("554 5.5.1 no valid recipients")
                    continue
                await self.send("354 go ahead")
                data = bytearray()
                while True:
                    l = await self.r.readline()
                    if not l.endswith(CRLF) or b"\n" in l[:-2] or b"\r" in l[:-2]:
                        self.bad("bare CR or LF in DATA")
                    if l == b".\r\n":
                        break
                    if len(l) > 1000:
                        self.bad("a line longer than 998 in DATA")
                    if l.startswith(b"."):
                        l = l[1:]
                    data += l
                data = bytes(data)
                hdr = data.split(b"\r\n\r\n", 1)[0]
                if re.search(rb"(?im)^bcc:", hdr):
                    self.bad("a Bcc field in the message sent")
                if self.size is not None and self.size != len(data):
                    self.bad("SIZE=%d but the message is %d bytes" % (self.size, len(data)))
                self.srv.store.sent.append((self.mail, list(self.rcpt), data))
                if self.srv.user in self.rcpt:
                    self.srv.store.deliver(data)
                self.mail, self.rcpt = None, []
                await self.send("250 2.0.0 queued")
            elif verb == "RSET":
                self.mail, self.rcpt = None, []
                await self.send("250 ok")
            elif verb == "NOOP":
                await self.send("250 ok")
            elif verb == "QUIT":
                await self.send("221 bye")
                return
            else:
                self.bad("unknown command " + line)
                await self.send("500 5.5.2 what")


# ------------------------------------------------------------------------------------------ POP3

class Pop3:
    def __init__(self, srv, reader, writer, implicit):
        self.srv, self.r, self.w = srv, reader, writer
        self.tls = implicit
        self.state = "auth"
        self.user = None
        self.stamp = "<%d.%d@pop.example.com>" % (int(time.time()), id(self) % 100000)
        self.deleted = set()

    def bad(self, what):
        self.srv.error("pop3", what)

    async def send(self, s):
        self.w.write((s.encode() if isinstance(s, str) else s) + CRLF)
        await self.w.drain()

    async def multi(self, lines):
        out = bytearray()
        for l in lines:
            if l.startswith(b"."):
                l = b"." + l
            out += l + CRLF
        out += b"." + CRLF
        self.w.write(bytes(out))
        await self.w.drain()

    def msgs(self):
        return self.srv.store.pop

    async def run(self):
        await self.send("+OK POP3 ready " + self.stamp)
        while True:
            line = await self.r.readline()
            if not line:
                return
            line = line.rstrip(b"\r\n").decode("utf-8", "replace")
            p = line.split(" ")
            verb = p[0].upper()
            self.srv.commands.append(("pop3", verb))
            drop = self.msgs()

            def num(i):
                n = int(p[i])
                if n < 1 or n > len(drop) or (n - 1) in self.deleted:
                    raise ValueError
                return n - 1
            try:
                if verb == "CAPA":
                    caps = [b"UIDL", b"TOP", b"USER", b"SASL PLAIN"] + ([] if self.tls else [b"STLS"])
                    await self.send("+OK")
                    await self.multi(caps)
                elif verb == "STLS":
                    if self.tls or self.state != "auth":
                        raise ValueError
                    await self.send("+OK begin TLS")
                    await self.w.start_tls(self.srv.ctx)
                    self.tls = True
                elif verb in ("USER", "PASS", "APOP") and self.state == "auth":
                    if not self.tls:
                        self.bad(verb + " before TLS")
                        await self.send("-ERR TLS first")
                        continue
                    if verb == "USER":
                        self.user = p[1]
                        await self.send("+OK")
                    elif verb == "PASS":
                        if self.user == self.srv.user and line[5:] == self.srv.password:
                            self.state = "trans"
                            await self.send("+OK in")
                        else:
                            await self.send("-ERR no")
                    else:
                        want = hashlib.md5((self.stamp + self.srv.password).encode()).hexdigest()
                        if p[1] == self.srv.user and p[2] == want:
                            self.state = "trans"
                            await self.send("+OK in")
                        else:
                            await self.send("-ERR no")
                elif verb == "QUIT":
                    if self.state == "trans":
                        for i in sorted(self.deleted, reverse=True):
                            drop[i][2] = True
                        self.srv.store.pop = [m for m in drop if not m[2]]
                    await self.send("+OK bye")
                    return
                elif self.state != "trans":
                    raise ValueError
                elif verb == "STAT":
                    live = [m for i, m in enumerate(drop) if i not in self.deleted]
                    await self.send("+OK %d %d" % (len(live), sum(len(m[1]) for m in live)))
                elif verb in ("UIDL", "LIST"):
                    if len(p) > 1:
                        i = num(1)
                        await self.send("+OK %d %s" % (i + 1, drop[i][0] if verb == "UIDL" else len(drop[i][1])))
                    else:
                        await self.send("+OK")
                        await self.multi([("%d %s" % (i + 1, m[0] if verb == "UIDL" else len(m[1]))).encode() for i, m in enumerate(drop) if i not in self.deleted])
                elif verb == "RETR":
                    i = num(1)
                    await self.send("+OK")
                    await self.multi(drop[i][1].split(CRLF)[:-1] if drop[i][1].endswith(CRLF) else drop[i][1].split(CRLF))
                elif verb == "TOP":
                    i, n = num(1), int(p[2])
                    d = drop[i][1]
                    k = d.find(b"\r\n\r\n")
                    head, body = (d[:k], d[k + 4:]) if k >= 0 else (d, b"")
                    await self.send("+OK")
                    await self.multi(head.split(CRLF) + [b""] + body.split(CRLF)[:n])
                elif verb == "DELE":
                    self.deleted.add(num(1))
                    await self.send("+OK deleted")
                elif verb == "NOOP":
                    await self.send("+OK")
                elif verb == "RSET":
                    self.deleted = set()
                    await self.send("+OK")
                else:
                    raise ValueError
            except (ValueError, IndexError):
                self.bad("bad command: " + line)
                await self.send("-ERR what")


async def serve(srv, profile="condstore", host="127.0.0.1", fixed=None):
    """start every server on host (127.0.0.1; an emulator's side of a veth pair), on the ports in
    fixed ({name: port}) or any free one; returns {name: port} and the asyncio servers"""
    ports, servers = {}, []

    def handler(kind, implicit):
        async def h(r, w):
            try:
                if kind == "imap":
                    await Imap(srv, r, w, implicit, profile).run()
                elif kind == "smtp":
                    await Smtp(srv, r, w, implicit).run()
                else:
                    await Pop3(srv, r, w, implicit).run()
            except (ConnectionError, asyncio.IncompleteReadError, ssl.SSLError):
                pass
            except Exception as e:
                srv.error(kind, "server crashed: %r" % e)
            finally:
                try:
                    w.close()
                except Exception:
                    pass
        return h
    for name, kind, implicit in (("imap", "imap", False), ("imaps", "imap", True), ("smtp", "smtp", False),
                                 ("smtps", "smtp", True), ("pop3s", "pop3", True), ("pop3", "pop3", False)):
        s = await asyncio.start_server(handler(kind, implicit), host, (fixed or {}).get(name, 0), ssl=srv.ctx if implicit else None)
        ports[name] = s.sockets[0].getsockname()[1]
        servers.append(s)
    return ports, servers
