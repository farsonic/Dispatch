# CLAUDE.md - working on Dispatch

Dispatch is a mail, calendar, contacts and tasks program for AmigaOS 3.x (68040/68060 with FPU, MUI
3.8, AROS or MorphOS), written in C and laid out the way MailCraft is (github.com/UCS-Care-Group/mailcraft,
an Outlook-style program in Rust, MIT OR Apache-2.0): the rail (Mail, Calendar, People, Tasks), folder
pane, message list with reading pane, ribbon with menus alongside it. It joins the Amiga suite of
"Craft" ports: Quill (WordCraft), Ledger (GridCraft), Easel (PhotoCraft) and Folio (PDFCraft).
GPL-2.0-only (see `LICENSE`; `Licenses.txt` lists the work by others it draws on, MailCraft's
included). This file is for anyone, person or agent, picking the work up. Read it first, then
`README.md` (what Dispatch does) and `docs/mailcraft-gap.md` (the plan of record).

## Layout

| Path | What |
|---|---|
| `core/` | Portable C99, no AmigaOS calls; built and tested natively. `dn.h` (types, errors, buffers, allocation with a failure hook, UTF-8, hashing), `charset.c` (+ `cstables.c` made by `tools/mkcharsets.py`), `transfer.c` (base64, QP, Q, uuencode), `datetime.c`, `header.c` (fields, encoded words, addresses, ids, RFC 2231 parameters), `flowed.c`, `mime.c`, `html.c` (hostile HTML to blocks and runs), `summary.c` (a message's list entry), `model.h`/`model.c` (accounts, folders, messages, settings), `store.c` (the store on disk), `mbox.c` (.mbox/.eml), `compose.c` (messages out, replies, forwards), `search.c`, `thread.c` (conversations, sorting, groups), `rules.c`, `net.h`/`net.c` (the connection interface and its helpers), `net_mem.c` (a scripted fake server); phase 2a: `pt.h` (protothreads: how the protocols are written), `imapresp.c` (IMAP responses read and parsed), `imap.c` (the IMAP client and folder sync, the journal), `smtp.c` (SMTP and the Outbox), `pop3.c`, `auth.c` (server settings, SASL, MD5/APOP), `http.c` (one HTTPS GET), `autoconf.c` (account setup); round 4: `xml.c` (a bounded, namespace-aware XML reader), `dav.c` (CalDAV and CardDAV: discovery, the HTTP exchange, the sync), `sieve.c` (the vacation script and the ManageSieve client), `tnef.c` (winmail.dat's files), `smime.c` (S/MIME signatures checked), `words.c` (the word index: `w<folder>.wix`) on `pki.c`/`crypto.c` (copied from Folio, allocation through dn_alloc; `pki_util.c` stands in for Folio's util.c). |
| `host/` | Native-only code: `net_posix.c` (core/net.h on POSIX sockets and OpenSSL) for the tests and host tools. Never built for the Amiga. |
| `amiga/` | The MUI front end (phase 3). Cornerstone's kit copied in as `cs_*` (theme, ribbon with a simplified one-row layout added in `cs_ribbon.c`, pop-ups, scroll bar, status bar, File page column, Tell Me, dialogs, jobs, menus, context menus, start-up); Dispatch's portable parts, tested natively by `tests/uitest.c`: `dcmd.c` (every command, the menus, the ribbons, lists, context menus), `mlist.c` (the message list's rows, groups, conversations, selection, columns, dates), `fpane.c` (folder pane rows), `rlayout.c` (a DnDoc laid out for the reading pane), `undo.c`, `etext.c` (the composer's text); the MUI classes `railmui.c`, `fpanemui.c`, `mlistmui.c` (virtual list), `readmui.c`, `pimmui.c`, `editmui.c`; `main.c` (window, commands, states), `mailcmd.c` (what is done to messages and folders, through the IMAP journal), `composewin.c`, `dialogs.c`, `backstage.c`; `proto_ui.c` (Send/Receive stepped from the loop; passwords in memory only), `pim_core.c` (pim.h on the calendar, contacts and tasks core, with the editors' forms; tested natively by `tests/pimuitest.c`), `calview.c` (the calendar view's geometry, also tested there), `pimcmd.c` (the Calendar, Appointment, Meeting, People and Tasks commands, the reminders' timer), `pimwin.c` (their windows); `lang.c`/`lang_table.h`; `net_amiga.c`, `tls_amissl.c`; round 4: `picdt.c` (pictures through datatypes for the reading pane and the composer), `convert.c` (DispatchConvert, the Shell command: portable, built apart). |
| `lang/` | `strings.txt`: every interface string with German, French, Spanish and Italian (Outlook's terms in each); `ignore.txt`: literals that aren't words. `tools/mklang.py` makes `amiga/lang_table.h`, `tools/langcheck.py` checks the source (both run by `tools/test.sh`). |
| `tests/` | `coretest.c` (includes every `test_*.c`: util, charset, header, mime, html, store, mbox, compose, find, net, imap, send (SMTP, POP3), setup (autoconfig, HTTP, SASL)), `nettest.c` (host/net_posix.c against a local TLS server), `e2e.c` with `servers/` (`mailserver.py`: strict IMAP, SMTP and POP3 servers in Python; `run_e2e.py` runs e2e.c against them and checks what they were told; round 4: `davserver.py`, a strict CalDAV/CardDAV server, and `run_dav.py` for `dave2e.c`), `fuzz.c` (the parsers' fuzzer, and whole protocol sessions against hostile servers), `cs_samples.h` (character set samples made with Python's codecs). |
| `tools/` | `test.sh` (native tests, what CI runs), `mklang.py`, `langcheck.py`, `mkcharsets.py`, `gapcount.py`, `vbcc-aos68k-fpu` (the vbcc config for the 68040+FPU build); round 4: `package.sh` (the release .lha, refusing certificate or key material), `mkicons.py` (Dispatch's icons, drawn by the script; Folio's .info writer), `Install-Dispatch` (the Installer script). |
| `docs/` | `mailcraft-gap.md`: every MailCraft ribbon/menu command (its catalogue at `9a7786e`) and major feature with Dispatch's status and evidence. |

## Build and test

A fresh machine (or cloud session): `tools/setup-dev.sh` installs every toolchain and tool below into
`/opt/amiga` and the system (`--os314 ROM ADFDIR [PrismRTG.lha]` also installs AmigaOS 3.1.4 with
RTG for Copperline and FS-UAE from your own ROM and disks); see `docs/DEVELOPMENT.md`. Those three
files are the same in Quill, Ledger, Easel, Folio, Dispatch and Cornerstone: change them in all.

Native tests (need a C compiler and Python 3; OpenSSL headers and the `openssl` command for the network
test; CI runs them and they must stay green):

    sh tools/test.sh            # TMP=<dir> to build somewhere other than /tmp; FUZZ=<n> fuzzes n inputs

It builds the core tests with ASan/UBSan and runs them (expected: `1607 tests, 0 failed` or more), the
same built `-m32` (the Amiga has 32-bit `long` and pointers; skipped where the compiler can't),
`nettest` (`27 tests, 0 failed`), the end-to-end test (`e2e servers: 42 checks, 0 failed`, after two runs of
`e2e: 51 checks, 0 failed`; needs Python's ssl), the DAV end-to-end test (`dave2e: 34 checks`, `dav servers: 14 checks`), DispatchConvert, 1000 fuzzed inputs, then `mklang.py --check` and `langcheck.py`
(0 missing). `coretest <group>` runs one group (`util`, `charset`, `header`, `mime`, `html`, `store`,
`mbox`, `compose`, `find`, `net`, `imap`, `send`, `setup`, `oom`, and for calendar and contacts `recur`, `ical`,
`calendar`, `itip`, `contacts`, `tasks`, `pimoom`; `respath` for the suite's shared drawers). `tests/fuzzpim.c` fuzzes the iCalendar/vCard/iTIP readers;
`tests/check_pim.py` (through `tests/pimtool.c`) checks against Python's zoneinfo, dateutil,
icalendar and vobject, skipping what isn't installed (`PIM_PYTHON=<python>` for a venv that has
them). On the shared build machine run heavy suites under
`flock /tmp/claude-0/easel-test.lock` and build in `/tmp/claude-0/dispatch`.

Amiga binary: `./build.sh` (`./build.sh fast` skips the tests): vbcc compiles `amiga/*.c` and `core/*.c`
into `Dispatch` (330 KB with the character set tables). It needs, at these default paths (or set
`VBCC`, `NDK`, `MUI`):

- **vbcc** 0.9h with vasm and vlink and the m68k-amigaos target, in `/opt/amiga/vbcc`
  (http://www.compilers.de/vbcc.html), with the 68040 FPU maths library (`-lm040`); Dispatch uses the
  config in `tools/vbcc-aos68k-fpu` (Ledger's).
- **NDK 3.2** C headers in `/opt/amiga/ndk/Include_H` (Aminet `dev/misc/NDK3.2.lha`).
- **MUI 3.8 developer headers** in `/opt/amiga/mui/include` (Aminet `dev/mui/mui38dev.lha`, its
  `C/Include`; not in this repository because it may only be redistributed whole).
- **AmiSSL SDK** (AmiSSL 5, for TLS on the Amiga; not in this repository): `AMISSL_SDK` points at its
  `Developer` drawer (default `/opt/amiga/amissl/Developer`, where `tools/setup-dev.sh` puts it; see docs/DEVELOPMENT.md);
  build.sh compiles `amiga/tls_amissl.c` against it with `-DDN_AMISSL -O3` and without `-fpu` (its
  inline calls pass doubles in d0/d1). Without it Dispatch builds but reaches no server. The NDK's
  `SANA+RoadshowTCP-IP/netinclude` (`NETINC`) gives the socket headers.

The core tests also build with vbcc for the 68040 (`-DT_AMIGA`: files in T:, no shell) and run under
vamos (amitools): `vc +tools/vbcc-aos68k-fpu -c99 -O2 -cpu=68040 -fpu=68040 -dontwarn=175 -DT_AMIGA
-I. -I$NDK core/*.c tests/coretest.c -o coretest -lm040`, then `vamos -C 68040 -m 8000 -s 256 -V
work:<dir> -a T:work:t --cwd work: coretest` (make the `t/dispatch_test/<store>` drawers first: `store1`
to `store7`, `store_oom`, `imapstore`, `imapstore2`, `imapstore3`, `popstore`, `smtpstore`, `setupstore`).
vamos has no `ChangeMode()`, and vbcc's C library opens every update mode (`"r+b"`, `"ab"`, `"a+b"`)
with `Open()` and then `ChangeMode()` to an exclusive lock, so under vamos those `fopen`s fail; the test
finds that out at the start and skips the groups that change a store's files (store, mbox, find, imap,
send, oom): 534 checks then pass. With a `ChangeMode` that says yes (a five-line wrapper that sets
`amitools.vamos.lib.DosLibrary.DosLibrary.ChangeMode` and calls `amitools.tools.vamos.main`) every group
runs, and all of them pass at `-O2` and `-O0` (944 checks, as natively). On FS-UAE with the AROS ROM (68040, files on
a directory drive, `Set TMP DH0:<dir>/t` in the startup-sequence) the same two binaries pass all 944 too. (The "bad current-directory lock" crashes were what came after
those failed opens: tests going on with what wasn't there and writing through bad pointers.) vamos also
lets `Rename()` replace a file, which AmigaOS doesn't, and fails a path that starts with `/` from a
volume's root instead of returning an error, so only an emulator or a real Amiga checks those. The 68k run found and fixed: vbcc's `sscanf` ran a `%[a-z0-9.-]` set on to the closing `]`, so
`store.txt`'s sections were never read back (now `section_head` in store.c; don't use `%[` sets);
vbcc's startup ran `main` on a 4 KB stack where the Shell's was smaller, too little for the MIME reader's
nesting (now `__stack` in `amiga/main.c` and the test); one-at-a-time growth of the MIME part array
broke the memory into pieces until 8 MB wasn't enough (now doubled). vbcc says "this code is weird"
(warning 175) about the protothreads' case labels inside loops; it is legal C, but check the protocols
on a real 68040.

Files the store changes in place are opened with `"r+b"`, which on AmigaOS needs an exclusive lock:
while another program has a folder's `.mbx` or `.idx` open, appends and mark changes fail with
`DN_EIO` (and leave the files as they were; `append_file` never makes an existing file again).

Release packages are `.lha`, not committed (attach them to GitHub releases). Before one ships, search
it for certificate or key material (`BEGIN CERTIFICATE`, `PRIVATE KEY`, `*.crt`, `*.pem`, `*.key`) and
refuse if any is found.

## Rules of the project

- C99 that vbcc compiles (watch for: `memchr` with bytes > 0x7F passed as int, `%.*s` with precision 0
  printing everything, rare `-O2` miscompiles - rewrite the loop; vbcc warns about `(void)x;`, so
  don't write those). 68040 + FPU code. `int` is 32 bits on both sides: `u32` is `unsigned int`.
- Everything that reads mail treats it as hostile: bounded (sizes, depth, counts), never trusting a
  length it was given, fuzzed (`tests/fuzz.c`; add new readers to it). Nothing in a message runs,
  nothing is fetched unless the user asks. File names from mail go through `dn_part_filename`.
- Text is UTF-8 in the core; the front end converts for its Latin-1 fonts (`dn_utf8_to_latin1`) and
  from what the user types (`dn_latin1_to_utf8`).
- Every allocation goes through `dn_alloc`/`dn_realloc`/`dn_free` (`dn_alloc_fail_after` makes them fail
  in tests); a function that fails leaves things as they were and returns a `DN_E...` code.
- Every interface string goes through `tr()` (`amiga/lang.c`) and has a row in `lang/strings.txt` with
  all four translations, in Outlook's own words in each language; run `python3 tools/mklang.py` and
  `python3 tools/langcheck.py` after changing strings. English words the core gives the front end
  (folder titles `dn_folder_kind_title`, group labels `dn_group_label`, error texts `dn_strerror`)
  are shown through `tr()` too, so they need rows when the interface uses them.
- The window fits 640x480; menus alongside the ribbon for every command; Dispatch's own icons.
- Left out on purpose: printing to printers, ARexx/MCP/control channels, web services (translation,
  online help, cloud), what only Microsoft's servers offer (Graph, EWS); see the ➖ lines of the gap
  document.
- A new feature gets a native test, its line in `docs/mailcraft-gap.md` marked with evidence (then
  `python3 tools/gapcount.py docs/mailcraft-gap.md --write`), and a README note.
- No certificate or key material in the repository: tests make keys at test time in `$TMP` (openssl).
- Test mail uses example.com, example.org and example.net addresses only. Mail attached to issues may
  be private: never commit it; make a small message of your own.
- Shared files (the Bureau suite): never write `PROGDIR:Fonts` (or `PROGDIR:TrueType`) into the code;
  join names onto `cs_res_fonts`/`cs_res_truetype` with `res_join` (`core/respath.c`, the same file in
  all five suite programs: PROGDIR:, then Bureau:, then FONTS: for screen fonts). Mail, prefs and
  certificates stay in PROGDIR:.
- Don't use `rm -rf` in scripts or by hand on shared machines; move things aside (the store tests
  remove their own files by name).
- Commit identity: `Claude <noreply@anthropic.com>` or `Dispatch <dispatch@localhost>`. Never put a
  personal email address in commits, code or docs.

## The store (core/store.h)

A drawer (PROGDIR:Mail) holding `store.txt` and per folder `f<id>.mbx` and `f<id>.idx`:

- `store.txt`: text sections `[store]`, `[account N]`, `[folder N]`, `[category N]` and any other type
  (`[rule N]` now; `[signature N]`, `[calendar N]`, `[identity N]` ... later) as `key=value` lines
  (values escaped `\n`, `\\`). Written whole to `store.new`, the old one kept as `store.old`, then
  renamed; read from `store.txt`, else `store.new`, else `store.old`.
- `f<id>.mbx`: the folder's messages as received, each behind a 20-byte header (`DnM1`, length, id, the
  marks it came with, when it came). Only appended to, except by `dn_folder_compact`.
- `f<id>.idx`: a 16-byte header (`DnI1`, version) and per message a record: length and kind, id, marks,
  categories, follow-up due, snooze, server UID (those five changed in place, 4 bytes written), date,
  received, offset and length in the .mbx, the Message-ID/parent/root hashes, then six strings (sender
  name, address, recipients, subject, preview, server id). Moved, deleted or replaced messages get
  `MF_GONE` in their record; compacting rewrites both files.

Why: AmigaOS file systems are slow with thousands of files in a drawer and every file costs a block,
so maildir is out; mbox must be read through to list a folder and rewritten to change a mark. With
this layout a folder of 10,000 messages lists from one read of about 1.5 MB (no mail parsed; the
strings are used where they lie in the read buffer), a mark is a 4-byte write, only open folders take
memory, and the index can always be rebuilt from the data file. On load the store repairs what a
crash leaves: a cut index (records past the damage rebuilt from the data file), data appended but not
indexed, a missing or foreign index, a half-written message. Numbers are big-endian. Message ids are
per folder, increasing; `DnMsg` pointers stay valid until the folder gains or loses messages.

Accounts and folders keep settings the core doesn't model in their `kv` (DnKV), written back as they
are, so later versions' settings survive older ones. Keys in use or reserved:

| Key | Where | Meaning |
|---|---|---|
| `imap.host` `imap.port` `imap.tls` `imap.user` `imap.auth` | account | incoming IMAP server (tls: `none`, `starttls`, `tls`) |
| `pop3.host` `pop3.port` `pop3.tls` `pop3.user` `pop3.leave` | account | incoming POP3 server; leave mail on it |
| `smtp.host` `smtp.port` `smtp.tls` `smtp.user` `smtp.auth` | account | outgoing server |
| `tls.verify` | account | 0 only if the user said not to check certificates |
| `sync.days` `sync.minutes` | account | how far back mail is kept whole; how often to check |
| `signature.new` `signature.reply` | account | ids of `[signature N]` sections |
| `server.name` `imap.uidvalidity` `imap.uidnext` `imap.modseq` | folder | the folder's name on the server (modified UTF-7: `dn_mutf7_*`) and its sync state |
| `imap.lastuid` `imap.pending` | folder | the highest UID taken or passed over; the journal of changes made here not yet on the server (`F uid set clear`, `D uid`, `M uid folder newid`, `C ...`, `A id`) |
| `imap.whole` `imap.subscribed` `imap.delim` `imap.pending` | account | messages up to this size come whole (65536); only subscribed folders; the server's hierarchy delimiter; folder renames/deletions to send (`R id oldname`, `X name`) |
| `pop3.auth` `pop3.days` `pop3.whole` | account | `apop`/`user`/`plain`; with leave, delete from the server after N days; bigger messages come as headers only |
| `auth.oauth` | account | the provider wants OAuth 2.0 (XOAUTH2: the token is the caller's) |
| `junk.blocked` `junk.safe` | store | Junk E-mail Options' lists, an address or `@domain` a line (core/junk.c) |
| `autoreply.on` `autoreply.text` `autoreply.start` `autoreply.end` `autoreply.sent` | store | Automatic Replies kept on this computer; who was answered (core/autoreply.c) |
| `compose.format` | store | `plain`: new mail is written as plain text (else HTML) |
| `compose.autosave` | store | minutes after which a message being written goes to Drafts by itself (3; 0 never) |
| `autoreply.server` | store | 1: Automatic Replies are put on each IMAP account's server too (Sieve) |
| `dav.url` `dav.user` `dav.cal` `dav.card` `dav.shared` | account | the calendar and contacts server (a host or https:// address), its user name if not the mail one, calendars / contacts synced (1), more calendars' addresses (Open Shared Calendar, a line each) |
| `dav.calhome` `dav.cardhome` | account | the homes found (looked for again when the server changes or a home goes) |
| `sieve.host` `sieve.port` `sieve.on` | account | the ManageSieve server (else the IMAP host, 4190), 0: not used |

(Round 4) A `[dav N]` section per synced collection (account, kind `cal`/`book`, url, local: the
`[calendar]` or `[addressbook]` id, ctag, token, write, name, shared) and `dav<N>.txt` beside it, a line per
resource: href, etag, UID, the hash of our copy when last in step (a changed hash is a change to send).

Passwords are never written to store.txt; the protocols take them per session in a `DnAuth` and wipe
their own copies. POP3 keeps the UIDLs it has fetched, with when they first came, in `pop<account>.uidl`. Messages whose body is still on the server carry
`MF_PARTIAL`; `dn_msg_replace` puts the whole message in when it comes down.

## Interfaces for the next phases

**Network (core/net.h).** A `DnNet` makes `DnConn`s; a `DnConn` is a table of functions (`poll`, `send`,
`recv`, `starttls`, `wait`, `close`) plus buffers. Protocol code uses only the helpers: `dn_conn_open`,
`dn_conn_ready`, `dn_conn_puts`/`printf`/`write` + `dn_conn_flush`, `dn_conn_line` (bounded),
`dn_conn_read` (literals), `dn_conn_starttls` (drops what came before the handshake), `dn_conn_close`;
each takes a timeout in ms (0 = don't wait: `DN_EAGAIN`, to step from the MUI loop; > 0 = block that
long, for a network process). Errors are `DN_E...` with `c->err` in English. Implementations:
`host/net_posix.c` (`dn_posix_net()`, OpenSSL, `DnNetOpts.ca_file` for test certificates),
`core/net_mem.c` (`dn_memnet_new(script)`: `S:` server lines, `C:` expected client lines (`C: *` any),
`T:` TLS starts, `X:` close; `dn_memnet_done` says what differed) and `amiga/net_amiga.c`
(`dn_amiga_net()` opens bsdsocket.library for the calling process; `dn_amiga_net_exit()` at the end
closes it and AmiSSL; without AmiSSL secure connections fail with `DN_ENOTLS` and a sentence saying so).

**The protocols (phase 2a).** Each is a session object stepped like a connection: `dn_imap_new` +
`dn_imap_queue(im, DN_IMAP_SYNC | _FOLDERS | _SYNC_FOLDER | _FETCH | _IDLE | _LOGOUT, folder, msg)`
(and `dn_imap_queue_part`/`_structure` with an output buffer) then `dn_imap_step(im, 0)` until it
says `DN_OK` (queue empty; the connection stays open) or an error (`dn_imap_error`, English);
`dn_smtp_new` + `dn_smtp_queue_outbox` + `dn_smtp_step`; `dn_pop3_new` + `dn_pop3_step`. Progress:
`dn_imap_progress`, `dn_pop3_progress`; new mail: `dn_imap_new_mail`, `dn_pop3_new_mail`. The
interface changes IMAP messages only through `dn_imap_set_flags`, `dn_imap_delete`, `dn_imap_move`,
`dn_imap_copy`, `dn_imap_append_later`, `dn_imap_folder_rename`/`_delete` (they change the store now
and journal the change for the next sync; plain `dn_msg_*` calls would be undone by the server).
Mail out: `dn_outbox_add(store, account, compose, &id)`. Account setup: `dn_autoconf_builtin(address)`,
`dn_autoconf_xml(document)`, `dn_autoconf_lookup` (network, only when asked), `dn_account_setup`.
Credentials: a `DnAuth` (user, password or OAuth token) kept alive by the caller for the session.
The code is protothreads (`core/pt.h`): a routine's place is a line number in its struct, so no
local variable lives across a wait.

**Mail in.** A message arrives as bytes: `dn_msg_add(store, folder, raw, n, flags, received, &id)`
(summarized, indexed), or `dn_msg_add_ex` with a template `DnMsg` carrying the server's UID, a
non-numeric server id (`srvid`: a POP3 UIDL), marks, categories and dates; a UID that comes later
(APPEND's) with `dn_msg_set_uid`; rules run with
`dn_rules_load` + `dn_rules_apply`. Opening a message: `dn_msg_read` then `dn_mime_parse`;
`m.text`/`m.html` are the bodies (`dn_part_text`), `dn_html_parse` or `dn_text_doc` make the reading
pane's `DnDoc`; `dn_mime_attachments`, `dn_part_bytes`, `dn_part_filename`, `dn_mime_by_cid` (cid:
pictures).

**Mail out.** Fill a `DnCompose` (or `dn_compose_respond` from a message), `dn_compose_build(c, 0, &buf)`
for SMTP (no Bcc; envelope recipients are to+cc+bcc), `dn_compose_build(c, 1, &buf)` for the Sent and
Drafts copies; addresses for the envelope from `DnCompose.to/cc/bcc`.

**The list.** A folder's `DnMsg` array; `dn_query_parse`/`dn_query_match` (give `DnMatchEnv.body` when
`dn_query_wants_body`), `dn_thread` for conversations, `dn_sort` and `dn_group_of`/`dn_group_label`.

**Calendar, contacts, tasks (phase 2b, built).** `core/recur.c` (walls, zones, RRULE expansion; the zone
table `core/tzdata.c` is made by `tools/mktz.py` from zoneinfo: rerun it when the tz database changes;
`tools/mkrecur.py` makes `tests/recur_cases.h` with dateutil), `core/ical.c` (content lines shared with
vCard, `DnItem` for VEVENT/VTODO/VJOURNAL/VFREEBUSY, VTIMEZONE), `core/calendar.c` (`DnCalSet` of
`DnCal` collections: calendars, task lists, notes, journal; `dn_cal_instances`, `dn_view_days`,
`dn_layout_days`/`dn_layout_month`, `dn_cal_freebusy`/`dn_find_times`, `dn_cal_reminders`,
`dn_cal_search`, occurrences, import/export), `core/itip.c` (invitations in mail: `dn_invite_read`,
`dn_itip_reply_mail`, `dn_itip_request_mail`, `dn_itip_apply`, `dn_itip_send` into the Outbox; the reply is a `DnCompose` with
`calendar`/`calendar_method` set, which `dn_compose_build` writes as a text/calendar alternative),
`core/vcard.c`, `core/contacts.c` (`DnPeople`: address books, lists, `dn_people_complete` and
`dn_people_resolve` for compose, `dn_people_note_compose` after sending), `core/tasks.c` (to-dos,
Follow Up, flagged messages by Message-ID, notes, journal). Set `DnCalSet.view` to the user's zone. (Round 4) `core/dav.c` keeps them in step with a server: `dn_dav_new(store, account, cals, people, net, auth, opts)` + `dn_dav_step`; `DnDavOpts.fake` answers its requests in tests.

Files in the store drawer: `cal<N>.ics` per collection with `[calendar N]` (name, kind
events/tasks/notes/journal, color, visible, readonly), `ab<N>.vcf` per address book with
`[addressbook N]` (name, readonly), `people.txt` (who was mailed, how often, when: count, last, address,
name, tab-separated). Each written whole (.new, the one before kept as .old) like store.txt. Why
plain .ics/.vcf rather than the store's index-and-data layout: a few thousand items, not tens of
thousands of messages; the views need all of a calendar in memory anyway to expand recurrences; a
busy year is about 300 KB, read in one go; and the files are what other programs read, so they can
be copied, mailed and mended by hand. Times are `DnWall` (day + seconds, no zone) in `DnCalTime`
(date, floating, UTC or zoned); instances are `DnTime`. A series always includes its DTSTART (RFC
5545), where dateutil leaves out a start its rule doesn't give. CalDAV/CardDAV: round 4 (`core/dav.c`).

**The interface (phase 3, built).** Commands are numbers in `amiga/dcmd.h` (blocks by tab; `CMD=n` at
start runs one, for tests in an emulator) with one table for labels, icons, help and flags; the
menus, ribbons, lists and context menus only name them, and `main.c`'s `state()` answers enabled
and ticked for all of them. Classes report through `MUIM_Application_ReturnID` with hidden ids
(`ID_LISTCHG` ...); values that come with them are read back (OM_GET, or `MUIM_WriteLong` before
the ReturnID). Changes to messages go through `mailcmd.c`'s `mc_flags`/`mc_move_op`/`mc_copy_op`/
`mc_del` (the IMAP journal for a server's folders) and `undo.c` (given the same functions with
`un_set_ops`). Calendar, contacts and tasks only through `amiga/pim.h` (`pim_core.c`; the natively
tested stand-in is `tests/pim_stub.c`); the protocols only through `amiga/proto_ui.h` (`proto_ui.c`;
`tests/proto_stub.c`). Every string through `tr()`; `tests/uitest.c` checks every ribbon tab fits a
640-pixel window in all five languages with the real QuillSans 11 (`tests/fonts/`). Zune lacks
Balance in some builds (a gap instead), Radio (cs_radio's cycle) and Scrollgroup (not used).
`size_t __stack = 65536;` in main.c: vbcc's 4 KB default overruns in MUI's setup.

## Where work stands

**Phase 1 (2026-11-18), the foundation, is done**: the mail core above with native tests (703 core
checks, 27 network checks, 1000 fuzzed inputs per test run; 13,000 fuzzed while building it, nothing
found), the stub front end that links with vbcc and opens the store, five interface languages, the gap
document (`docs/mailcraft-gap.md`: 333 commands, all ⬜ or ➖ until the interface exists; 76 features
beyond the ribbon, 31 ✅). Nothing has been tried on an Amiga or in an emulator yet: the first check
there is the store's speed with 10,000 messages on a 68040 and vbcc's `-O2` on the parsers.

**Phase 2a (2026-11-18), the protocols, is built** (branch `proto`): IMAP4rev1 with the sync and the
journal, SMTP with the Outbox, POP3, account setup, the Amiga network layer with AmiSSL, tested by
scripts, by the end-to-end test against Python servers and by the fuzzer (20,000 inputs while
building it, whole sessions included). Not yet: DNS SRV/MX lookups in account setup, getting an OAuth
token, rules on IMAP folders, anything tried on an Amiga.

Next, in parallel:
**phase 2b** calendar, contacts and tasks (iCalendar, vCard, recurrence); **phase 3** the MUI interface.
Known gaps in the core (in the gap document): `<style>` sheets in HTML mail, GB18030 four-byte forms and
JIS X 0212, HTML replies, TNEF, signature checking, a word index for fast body search, junk filtering.

**Phase 2b (2026-11-18), calendar, contacts and tasks, is built in the core** (see "Calendar,
contacts, tasks" above; 663 checks, the PIM fuzzer, check_pim.py's 95 checks against Python's
libraries). Left: CalDAV/CardDAV, and drawing it all (phase 3: the core gives the layouts). On the
Amiga, check the speed of a calendar of a few thousand events (instances for a month view, the
month layout) and of address completion over a large people.txt.

**Phase 3 (2026-11-18), the interface, is built** (branch `ui`): every part of MailCraft's window
(see README "The interface"), 131 ribbon and menu commands done and 25 partly in the gap document,
996 interface strings in five languages, 826 native checks of its portable parts. Tried in FS-UAE
(AROS ROM, Zune, 68040) with a generated mailbox of 279 messages: it opens, lists, shows mail; the
screenshots are the first record. Not yet: real AmigaOS with MUI, a server reached from the
emulator, the composer's rich text (HTML), pictures in HTML mail drawn, dragging messages to
folders, a progress panel for Send/Receive, timed draft saving.

**Round 3, Calendar, People and Tasks (branch `r3-pim`):** see README. pim.h's ids are an item's id with its
collection's above it (`KEY(coll, item)` in pim_core.c: item ids are only unique in their calendar
or address book). Other people's free/busy (VFREEBUSY) is kept in `freebusy.ics` in the store
drawer (the calendars drop it). The reminders' timer is an MUI input handler (30 s) calling
`MUIM_Pim_Tick` on the calendar view, which returns `ID_TIMER`; the window opens for reminders not
seen yet. Tried in FS-UAE (Zune): cycle gadgets change only when their glyph is clicked there; the
emulator's string gadgets have no select-all. Still to check on AmigaOS 3.x with MUI 3.8: the
input handler's timer, the dialogs' sizes with MUI's fonts, the Internet calendar fetch over AmiSSL.

**Round 3, mail (branch `r3-mail`, 2026-11-18):** the composer's rich text (`amiga/etext.c` keeps an
attribute per letter, TA_ bits, and a list kind per line, with undo; `amiga/rich.c` writes it as HTML and
its plain alternative and reads HTML back; `amiga/editmui.c` draws it, rows as tall as their fonts);
`core/junk.c` (blocked and safe senders sorting mail as it comes, from `amiga/proto_ui.c` after each
download), `core/autoreply.c` (Automatic Replies while Dispatch runs, RFC 3834), Delay Delivery in
`core/smtp.c` (`DnSmtpOpts.now`, `dn_outbox_released`), `core/mailtools.c` (Remove Attachment, Save
Mailbox As), `DN_IMAP_SEARCH` in `core/imap.c` (More Results on the Server), `amiga/progresswin.c`
(Send/Receive Progress, `ui_sync_jobs`). Tests: `coretest mail2`, `imap_server_search`, uitest
`rich_text`. `THEN=n` start arguments run more commands after `CMD=n` (emulator tests). Not done: the
pictures themselves drawn in the composer (their names are), HTML replies quoting the original's HTML,
Sieve for server-side automatic replies, .pst import (left out).
Tried in FS-UAE (AROS ROM, Zune, 68040, Riptide over a veth pair to the host's 192.168.79.1, the test
servers of `tests/servers/mailserver.py` with TLS on fixed ports and a certificate made at test time):
the HTML draft drawn with its formatting and lists, the File page in QuillSans, "Calendar - Dispatch"
as the title, the Automatic Replies dialog, Send/Receive asking one password and the progress window
listing each step. TLS itself could not be tried there: AmiSSL 5.27 (Aminet util/libs/AmiSSL-v5-OS3)
was put in a drawer of its own, but under this AROS boot neither `Assign LIBS: ... ADD` nor the shell
commands that would show why took effect, so Dispatch reported "needs AmiSSL 5" (its error path, as
it should). The protocols over TLS are covered natively by `e2e`; on real AmigaOS 3.x with AmiSSL
installed, Send/Receive end to end is still to be checked, as are the rich text's fonts and colours
on an 8-bit palette screen.


**Round 4 (branch `r4`, 2026-11-18):** CalDAV/CardDAV (`core/dav.c` on `core/xml.c`; Send/Receive runs it
after an account's mail, Account Settings has its server, Open Shared Calendar adds a server's calendar;
tests: `coretest dav` with a fake server in memory and out-of-memory runs, `tests/dave2e.c` against
`tests/servers/davserver.py`), Automatic Replies on the server (`core/sieve.c`, ManageSieve), pictures
drawn in the reading pane and the composer (`amiga/picdt.c`, datatypes), HTML replies carrying the
original's HTML (`rich_html_reply`), fonts kept in drafts (`DnRun.face/.pt`), `<style>` sheets' simple
rules, TNEF (`core/tnef.c`), S/MIME signatures checked (`core/smime.c` on Folio's `core/pki.c`), a word
index (`core/words.c`), GB18030's four-byte forms, rules on IMAP through the journal, timed draft saving,
mailto: (a second start hands its address to the running Dispatch: the file
`T:Dispatch.mailto` (or RAM:) and a message to its port `Dispatch.started`; not MUI's SingleTask, which
fell over in Zune), Notes (Go > Notes), task reminders in the list, the invitation bar on two rows,
DispatchConvert (`amiga/convert.c`), and the release: `tools/package.sh`, `tools/mkicons.py`,
`tools/Install-Dispatch`. The gap document: 251 commands done, 2 partly; section 2: 68 done, 7 partly,
none missing. Still open: OpenPGP, trusted authorities for S/MIME, DNS SRV/MX in account setup, OAuth
sign-in, JIS X 0212, CSS beyond simple selectors; and everything that needs a server reached over TLS
from an Amiga (see the emulator notes in README).
Emulator pass (round 4, FS-UAE as above, AmiSSL 5.27 copied into `DH0:Libs` for the run, `PROGDIR:Certs`
or `AmiSSL:Certs` for the test certificate, `Assign`/`Version` taken from another drawer since this
AROS disk's C: lacks them, `T:` not assigned: scratch files fall back to RAM:): Send/Receive over TLS
worked end to end (SMTPS, IMAPS, CalDAV/CardDAV over HTTPS: "2 new, calendars and contacts: 3 in").
Found and fixed: (1) vbcc gives every block's locals in a function their own stack room, so
`pc_command` alone is about 67 KB; with `__stack = 65536` every command overran the stack and spoiled
other memory (the next program started couldn't make its MUI objects). `__stack` is 256 KB now, and the
icon asks for it; keep big structures out of many `case` blocks of one function. (2) The front end steps
protocols with 20 ms waits, and a wait running out was `DN_ETIMEDOUT` at once; `DnNet.patience`
(`core/net.h`) makes it `DN_EAGAIN` until 60 s of quiet. (3) Dialogs opened by `CMD=` (account settings)
don't end with `QUITAFTER=`: close them by hand in emulator scripts. Pictures: drawn only with an AVIF
datatype in that AROS (no PNG datatype there); datatypes run in a process of their own with a 256 KB
stack (`amiga/picdt.c`).

## Issues

Bugs and requests come in as GitHub issues (templates in `.github/ISSUE_TEMPLATE/`). To work on them:

1. `gh issue list --repo farsonic/Dispatch` and `gh issue view N --repo farsonic/Dispatch --comments`.
2. Reproduce first. Mail problems can almost always be reproduced natively: feed the message (or a
   small one of your own that shows the same) to the core in a test, write a failing test in `tests/`,
   then fix it in `core/`; add the case to `tests/fuzz.c`'s seeds if it was a parser's. Interface and
   network bugs on the Amiga need the Amiga build; say what you could and couldn't verify.
3. Fix on a branch named `issue-N-short-name`, keep `tools/test.sh` green, and open a pull request whose
   description says `Fixes #N`, what changed and how it was tested. Ask on the issue when information is
   missing rather than guessing. Don't close issues by hand unless asked; merging the PR closes them.
4. Attached messages may be private: never commit them; reproduce with a message of your own.

`.github/workflows/claude.yml` lets people mention `@claude` in an issue or pull request to have Claude
Code look at it (it needs the `ANTHROPIC_API_KEY` repository secret or the Claude GitHub App).
