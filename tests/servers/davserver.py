#!/usr/bin/env python3
# davserver.py - a CalDAV and CardDAV server for Dispatch's end-to-end test (http.server + ssl),
# strict about what Dispatch must do:
#
#   - TLS always; Basic authentication only in answer to a 401 (a password sent unasked on a
#     connection that wasn't challenged yet is noted), and the right password;
#   - RFC 6764: /.well-known/caldav and /.well-known/carddav redirect (301) to /dav/, where
#     current-user-principal names /principals/ada/, which has the homes;
#   - PROPFIND (Depth 0 or 1 only, a well-formed DAV:propfind body), REPORT sync-collection
#     (RFC 6578: tokens, 404 for what went, 403 valid-sync-token for a token too old),
#     calendar-multiget and addressbook-multiget (hrefs only of the collection's), PUT with
#     If-Match / If-None-Match (412 when they don't hold), the right Content-Type and a body that
#     is one iCalendar object or vCard with a UID, DELETE with If-Match;
#   - getctag and getetag change with every change; a read-only calendar (no write privilege)
#     answers 403 to a PUT; some answers are chunked, and the connection is closed every few
#     requests so the client must reconnect.
#
# Anything else goes into Server.errors, which the test checks is empty.
# SPDX-License-Identifier: GPL-2.0-only
import base64, hashlib, http.server, re, socketserver, ssl, threading, urllib.parse
import xml.etree.ElementTree as ET

D, C, R, CS, A = "DAV:", "urn:ietf:params:xml:ns:caldav", "urn:ietf:params:xml:ns:carddav", "http://calendarserver.org/ns/", "http://apple.com/ns/ical/"


class Coll:
    def __init__(self, path, kind, name, comps=("VEVENT",), write=True, color=None, sync=True):
        self.path, self.kind, self.name, self.comps, self.write, self.color = path, kind, name, comps, write, color
        self.sync = sync          # False: no sync-token, no sync-collection (the client lists the etags)
        self.items = {}           # name -> (etag, body bytes)
        self.seq = 1
        self.log = []             # (seq, name, deleted)
        self.min_seq = 0          # tokens older than this are refused

    def change(self, name, body=None):
        self.seq += 1
        if body is None:
            self.items.pop(name, None)
            self.log.append((self.seq, name, True))
        else:
            self.items[name] = ('"%s"' % hashlib.sha1(body + str(self.seq).encode()).hexdigest()[:16], body)
            self.log.append((self.seq, name, False))

    def token(self):
        return "http://example.org/sync/%s/%d" % (self.path.strip("/").replace("/", "-"), self.seq)

    def ctag(self):
        return "ctag-%d" % self.seq


class Server:
    def __init__(self, user, password):
        self.user, self.password = user, password
        self.errors, self.requests = [], []
        self.colls = {}
        self.lock = threading.Lock()
        self.close_every = 7
        self.challenged = False

    def add(self, c):
        self.colls[c.path] = c
        return c

    def find(self, path):
        for p, c in self.colls.items():
            if path == p:
                return c, None
            if path.startswith(p) and "/" not in path[len(p):]:
                return c, path[len(p):]
        return None, None


def x(ns, tag):
    return "{%s}%s" % (ns, tag)


def esc(s):
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    server_version = "TestDAV"

    def log_message(self, *a):
        pass

    def setup(self):
        super().setup()
        self.count = 0

    @property
    def S(self):
        return self.server.dav

    def err(self, what):
        self.S.errors.append("%s %s: %s" % (self.command, self.path, what))

    def send(self, status, body=b"", ctype="application/xml; charset=utf-8", headers=(), chunked=False):
        self.count += 1
        close = self.count % self.S.close_every == 0
        self.send_response(status)
        for k, v in headers:
            self.send_header(k, v)
        if status == 401:
            self.send_header("WWW-Authenticate", 'Basic realm="Test DAV", charset="UTF-8"')
        if body:
            self.send_header("Content-Type", ctype)
        if chunked and body:
            self.send_header("Transfer-Encoding", "chunked")
        elif status != 204:
            self.send_header("Content-Length", str(len(body)))
        if close:
            self.send_header("Connection", "close")
        self.end_headers()
        if chunked and body:
            for i in range(0, len(body), 700):
                part = body[i:i + 700]
                self.wfile.write(b"%x\r\n" % len(part) + part + b"\r\n")
            self.wfile.write(b"0\r\n\r\n")
        else:
            self.wfile.write(body)
        if close:
            self.close_connection = True

    def authed(self):
        h = self.headers.get("Authorization")
        if not h:
            return False
        if not self.S.challenged:
            self.err("the password was sent on a connection before the server asked for it")
        try:
            kind, val = h.split(" ", 1)
            u, p = base64.b64decode(val).decode().split(":", 1)
        except Exception:
            self.err("a bad Authorization header")
            return False
        return kind == "Basic" and u == self.S.user and p == self.S.password

    def body(self):
        if self.headers.get("Transfer-Encoding"):
            self.err("the client sent a chunked body")
        n = int(self.headers.get("Content-Length", "0"))
        return self.rfile.read(n) if n else b""

    def common(self):
        self.S.requests.append((self.command, self.path, self.headers.get("Depth"), bool(self.headers.get("Authorization"))))
        if not self.headers.get("Host"):
            self.err("no Host header")
        b = self.body()
        path = urllib.parse.unquote(self.path)
        if path.startswith("/.well-known/"):
            if self.headers.get("Authorization") and not self.S.challenged:
                self.err("the password went to the well-known address before any challenge")
            if path.rstrip("/") in ("/.well-known/caldav", "/.well-known/carddav"):
                self.send(301, headers=[("Location", "/dav/")])
            else:
                self.send(404)
            return None, None
        if not self.authed():
            if self.headers.get("Authorization"):
                self.send(401, b"wrong password", "text/plain")
            else:
                self.S.challenged = True
                self.send(401, b"sign in", "text/plain")
            return None, None
        return path, b

    # ---------------------------------------------------------------- PROPFIND
    def do_PROPFIND(self):
        path, b = self.common()
        if path is None:
            return
        depth = self.headers.get("Depth")
        if depth not in ("0", "1"):
            self.err("PROPFIND without Depth 0 or 1")
            return self.send(400)
        try:
            root = ET.fromstring(b)
            assert root.tag == x(D, "propfind")
            want = [p.tag for p in root.find(x(D, "prop"))]
        except Exception as e:
            self.err("PROPFIND body isn't a DAV:propfind (%s)" % e)
            return self.send(400)
        out = []
        with self.S.lock:
            if path in ("/dav/", "/"):
                out.append(self.resp(path, want, principal=True))
            elif path == "/principals/ada/":
                out.append(self.resp(path, want, principal=True, homes=True))
            elif path in ("/cal/ada/", "/card/ada/"):
                out.append(self.resp(path, want, coll=None))
                if depth == "1":
                    for p, c in sorted(self.S.colls.items()):
                        if p.startswith(path):
                            out.append(self.resp(p, want, coll=c))
            else:
                c, name = self.S.find(path)
                if not c:
                    return self.send(404)
                if name:
                    if name not in c.items:
                        return self.send(404)
                    out.append(self.resp(path, want, item=c.items[name]))
                else:
                    out.append(self.resp(path, want, coll=c))
                    if depth == "1":
                        for n, it in sorted(c.items.items()):
                            out.append(self.resp(c.path + n, want, item=it))
        self.multistatus(out)

    def resp(self, href, want, principal=False, homes=False, coll=None, item=None):
        ok, missing = [], []
        for t in want:
            v = None
            if t == x(D, "current-user-principal") and principal:
                v = "<d:href>/principals/ada/</d:href>"
            elif t == x(C, "calendar-home-set") and homes:
                v = "<d:href>/cal/ada/</d:href>"
            elif t == x(R, "addressbook-home-set") and homes:
                v = "<d:href>https://%s/card/ada/</d:href>" % self.headers.get("Host")    # absolute, as some servers give it
            elif t == x(D, "resourcetype"):
                v = ("<d:collection/>" + ("<c:calendar/>" if coll.kind == "cal" else "<r:addressbook/>")) if coll else ("" if item else "<d:collection/>")
            elif t == x(D, "displayname") and coll:
                v = esc(coll.name)
            elif t == x(CS, "getctag") and coll:
                v = coll.ctag()
            elif t == x(D, "sync-token") and coll and coll.sync:
                v = esc(coll.token())
            elif t == x(D, "getetag") and item:
                v = esc(item[0])
            elif t == x(C, "supported-calendar-component-set") and coll and coll.kind == "cal":
                v = "".join('<c:comp name="%s"/>' % k for k in coll.comps)
            elif t == x(A, "calendar-color") and coll and coll.color:
                v = coll.color
            elif t == x(D, "current-user-privilege-set") and coll:
                v = "<d:privilege><d:read/></d:privilege>" + ("<d:privilege><d:write/></d:privilege>" if coll.write else "")
            tag = t.split("}")[1]
            pre = {D: "d", C: "c", R: "r", CS: "cs", A: "a"}[t[1:].split("}")[0]]
            if v is None:
                missing.append("<%s:%s/>" % (pre, tag))
            else:
                ok.append("<%s:%s>%s</%s:%s>" % (pre, tag, v, pre, tag))
        s = "<d:response><d:href>%s</d:href>" % esc(urllib.parse.quote(href))
        if ok:
            s += "<d:propstat><d:prop>%s</d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat>" % "".join(ok)
        if missing:
            s += "<d:propstat><d:prop>%s</d:prop><d:status>HTTP/1.1 404 Not Found</d:status></d:propstat>" % "".join(missing)
        return s + "</d:response>"

    def multistatus(self, parts, extra="", chunked=False):
        body = ('<?xml version="1.0" encoding="utf-8"?>\n<d:multistatus xmlns:d="DAV:" xmlns:c="%s" xmlns:r="%s" xmlns:cs="%s" xmlns:a="%s">%s%s</d:multistatus>'
                % (C, R, CS, A, "".join(parts), extra)).encode()
        self.send(207, body, chunked=chunked)

    # ---------------------------------------------------------------- REPORT
    def do_REPORT(self):
        path, b = self.common()
        if path is None:
            return
        c, name = self.S.find(path)
        if not c or name:
            return self.send(404)
        try:
            root = ET.fromstring(b)
        except Exception as e:
            self.err("REPORT body isn't XML (%s)" % e)
            return self.send(400)
        with self.S.lock:
            if root.tag == x(D, "sync-collection"):
                if not c.sync:
                    self.err("sync-collection on a collection that gave no sync-token")
                    return self.send(403, b'<?xml version="1.0"?><d:error xmlns:d="DAV:"><d:supported-report/></d:error>')
                if self.headers.get("Depth") not in (None, "0"):
                    self.err("sync-collection with a Depth other than 0")
                tok = (root.findtext(x(D, "sync-token")) or "").strip()
                if root.findtext(x(D, "sync-level")) != "1":
                    self.err("sync-collection without sync-level 1")
                if tok:
                    m = re.match(r"^http://example\.org/sync/.+/(\d+)$", tok)
                    if not m or int(m.group(1)) < c.min_seq or int(m.group(1)) > c.seq:
                        return self.send(403, b'<?xml version="1.0"?><d:error xmlns:d="DAV:"><d:valid-sync-token/></d:error>')
                    since = int(m.group(1))
                    names = {}
                    for seq, n, gone in c.log:
                        if seq > since:
                            names[n] = gone
                    out = []
                    for n, gone in sorted(names.items()):
                        if gone or n not in c.items:
                            out.append("<d:response><d:href>%s</d:href><d:status>HTTP/1.1 404 Not Found</d:status></d:response>" % esc(urllib.parse.quote(c.path + n)))
                        else:
                            out.append("<d:response><d:href>%s</d:href><d:propstat><d:prop><d:getetag>%s</d:getetag></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>" % (esc(urllib.parse.quote(c.path + n)), esc(c.items[n][0])))
                else:
                    out = ["<d:response><d:href>%s</d:href><d:propstat><d:prop><d:getetag>%s</d:getetag></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>" % (esc(urllib.parse.quote(c.path + n)), esc(it[0])) for n, it in sorted(c.items.items())]
                self.S.requests.append(("sync", tok))
                return self.multistatus(out, "<d:sync-token>%s</d:sync-token>" % esc(c.token()))
            if root.tag in (x(C, "calendar-multiget"), x(R, "addressbook-multiget")):
                want = x(C, "calendar") if c.kind == "cal" else x(R, "addressbook")
                if (root.tag == x(C, "calendar-multiget")) != (c.kind == "cal"):
                    self.err("a multiget of the wrong kind")
                data = "c:calendar-data" if c.kind == "cal" else "r:address-data"
                out = []
                for h in root.findall(x(D, "href")):
                    p = urllib.parse.unquote(h.text or "")
                    cc, n = self.S.find(p)
                    if cc is not c or not n:
                        self.err("multiget of an href not in the collection: %s" % p)
                        continue
                    if n not in c.items:
                        out.append("<d:response><d:href>%s</d:href><d:status>HTTP/1.1 404 Not Found</d:status></d:response>" % esc(p))
                        continue
                    et, body = c.items[n]
                    # the data as CDATA every other item, escaped otherwise: both are XML
                    txt = body.decode()
                    dv = ("<![CDATA[%s]]>" % txt) if len(out) % 2 else esc(txt)
                    out.append("<d:response><d:href>%s</d:href><d:propstat><d:prop><d:getetag>%s</d:getetag><%s>%s</%s></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>"
                               % (esc(urllib.parse.quote(p)), esc(et), data, dv, data))
                return self.multistatus(out, chunked=True)
        self.err("a REPORT it doesn't know: %s" % root.tag)
        self.send(400)

    # ---------------------------------------------------------------- PUT, DELETE, GET
    def do_PUT(self):
        path, b = self.common()
        if path is None:
            return
        c, name = self.S.find(path)
        if not c or not name:
            self.err("PUT outside a collection")
            return self.send(409)
        ct = self.headers.get("Content-Type", "")
        want = "text/calendar" if c.kind == "cal" else "text/vcard"
        if not ct.startswith(want):
            self.err("PUT with Content-Type %s" % ct)
        text = b.decode("utf-8", "replace")
        uids = set(re.findall(r"^UID:(.*?)\r?$", text, re.M))
        if (c.kind == "cal" and (not text.startswith("BEGIN:VCALENDAR") or text.count("BEGIN:VCALENDAR") != 1)) or \
           (c.kind == "book" and (not text.startswith("BEGIN:VCARD") or text.count("BEGIN:VCARD") != 1)) or len(uids) != 1:
            self.err("PUT body isn't one object with one UID")
            return self.send(400)
        with self.S.lock:
            if not c.write:
                return self.send(403)
            cur = c.items.get(name)
            im, inm = self.headers.get("If-Match"), self.headers.get("If-None-Match")
            if inm == "*" and cur:
                return self.send(412)
            if im and (not cur or cur[0] != im):
                return self.send(412)
            if cur and not im and inm != "*":
                self.err("a PUT changing an item without If-Match")
            for n, (et, bb) in c.items.items():
                if n != name and set(re.findall(r"^UID:(.*?)\r?$", bb.decode(), re.M)) == uids:
                    self.err("a PUT of a UID that is already there under another name")
            c.change(name, b)
            et = c.items[name][0]
        self.S.requests.append(("put", path))
        self.send(204 if cur else 201, headers=[("ETag", et)])

    def do_DELETE(self):
        path, b = self.common()
        if path is None:
            return
        c, name = self.S.find(path)
        if not c or not name:
            self.err("DELETE of a collection")
            return self.send(403)
        with self.S.lock:
            cur = c.items.get(name)
            im = self.headers.get("If-Match")
            if not im:
                self.err("DELETE without If-Match")
            if not cur:
                return self.send(404)
            if im and cur[0] != im:
                return self.send(412)
            c.change(name, None)
        self.S.requests.append(("delete", path))
        self.send(204)

    def do_GET(self):
        path, b = self.common()
        if path is None:
            return
        c, name = self.S.find(path)
        if not c or not name or name not in c.items:
            return self.send(404)
        et, body = c.items[name]
        self.send(200, body, "text/calendar" if c.kind == "cal" else "text/vcard", headers=[("ETag", et)])

    def do_OPTIONS(self):
        self.body()
        self.send(200, headers=[("DAV", "1, 2, 3, calendar-access, addressbook"), ("Allow", "OPTIONS, GET, PUT, DELETE, PROPFIND, REPORT")])


class TLSServer(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True
    allow_reuse_address = True


def serve(dav, cert, key, port=0, host="localhost"):
    httpd = TLSServer((host, port), Handler)
    httpd.dav = dav
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.minimum_version = ssl.TLSVersion.TLSv1_2
    ctx.load_cert_chain(cert, key)
    httpd.socket = ctx.wrap_socket(httpd.socket, server_side=True)
    threading.Thread(target=httpd.serve_forever, daemon=True).start()
    return httpd, httpd.server_address[1]
