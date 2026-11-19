# Dispatch

**Mail, calendar, contacts and tasks for AmigaOS 3.x**: a native MUI program, written in C, laid out
the way MailCraft (and so Outlook) is: the rail on the left (Mail, Calendar, People, Tasks), the
folder pane, the message list with its reading pane, a ribbon with menus alongside it, conversations,
flags, categories, rules and search.

It joins the Amiga suite that follows the "Craft" programs: Quill (word processor, after WordCraft),
Ledger (spreadsheet, after GridCraft), Easel (pictures) and Folio (PDF). It runs on a 68040 or 68060
with an FPU, MUI 3.8 (or Zune on AROS, or MorphOS), in a window that fits 640x480, in English,
German, French, Spanish and Italian.

## Where it stands

**Phase 1, the foundation, is built:** the mail core, with native tests. **Phase 3, the interface,
is built** (see "The interface" below) and runs in FS-UAE with AROS and Zune; it has not been tried
on real AmigaOS with MUI yet.

What the core does today (all in `core/`, portable C99, tested natively with ASan and UBSan, 64-
and 32-bit):

- **Messages in:** RFC 5322 headers (folded lines, comments, groups, obsolete dates and zones),
  RFC 2047 encoded words, RFC 2231 parameters, MIME trees (multipart of every kind, nested
  messages, base64 and quoted-printable, inline and attached parts), the text and HTML bodies and
  the attachments of a message.
- **Character sets:** UTF-8, UTF-16, ISO-8859-1 to -16, Windows-1250 to -1258, KOI8-R and KOI8-U,
  IBM 437/850/852/866, Mac Roman, Shift_JIS, EUC-JP, ISO-2022-JP, GB2312/GBK/GB18030 (two-byte
  part), Big5 and EUC-KR/UHC, all stored as UTF-8; UTF-8 shown in Latin-1 with sensible stand-ins
  (curly quotes, dashes, the euro, letters with accents Latin-1 lacks, Cyrillic and Greek spelled
  out in Latin letters).
- **HTML mail, safely:** turned into paragraphs, headings, lists, quotes, tables and pictures with
  bold, italic, underline, colours and links, drawn by Dispatch itself: nothing in a message runs,
  and pictures on the web are not fetched (they are counted, so the reading pane can offer to).
- **Messages out:** RFC 5322/MIME messages with encoded words, quoted-printable, format=flowed,
  HTML with a plain-text part, attachments; Reply, Reply All, Forward and Forward as Attachment
  with the original quoted.
- **The local store:** a folder's messages in one data file and one compact index, read in one go
  (a folder of 10,000 messages opens in a moment on a 68040), changed in place, recovered after a
  crash; `.eml` and `.mbox` in and out.
- **Finding and arranging:** MailCraft's search language (`budget from:ada has:attachment
  -draft after:2026-10-01 is:unread`), conversations from References and In-Reply-To, sorting and
  Outlook's groups (Today, Yesterday, Last Week ...), and rules (conditions and actions as MailCraft
  has them).
- **The network layer:** a non-blocking connection with TLS from the start or after STARTTLS, on
  the Amiga with bsdsocket.library (Roadshow, AmiTCP, Miami, Genesis) and AmiSSL 5 (certificates
  and host names checked), on the host with POSIX sockets and OpenSSL for the tests.
- **Phase 2a, the mail protocols** (all stepped from the interface's loop without blocking):
  - *IMAP:* folders with their special uses (Sent, Drafts, Deleted Items, Junk, Archive), new mail
    in the background (IDLE), small messages whole and big ones as their headers until opened,
    attachments fetched in parts, flags, moves, copies, deletions and drafts made here sent to the
    server at the next sync (and kept until then: Dispatch works offline), changes made elsewhere
    taken in quickly (CONDSTORE, QRESYNC), Gmail's labels as categories.
  - *SMTP:* the Outbox sent (Bcc kept private), sent mail filed in Sent Items and on the server,
    refusals kept with the server's reason; *POP3:* mail fetched into the Inbox, left on the
    server or deleted there after so many days, rules run on what comes.
  - *Setting an account up:* the servers of Gmail, Outlook.com, Yahoo, iCloud, GMX, Fastmail and
    others built in, Thunderbird's autoconfig files read, and (only when asked) looked up on the
    domain's web server. Passwords or OAuth tokens are never written to the store, and nothing is
    sent unencrypted: a server that should offer STARTTLS and doesn't is refused.

- **Calendar, contacts and tasks (phase 2b):** iCalendar in and out (events, to-dos, journal,
  free/busy, alarms, time zones with a built-in table of every zone's current rules and Windows'
  zone names), recurrence with every RRULE part, exceptions and all-day and floating times (checked
  against python-dateutil), calendars, task lists, notes and journal kept as .ics files in the
  store's drawer, the day/work week/week/month layouts computed for the interface (overlapping
  events side by side), free/busy and Find a Time, reminders, meeting invitations answered from the
  message (Accept, Tentative, Decline, Propose New Time) with the reply built as mail; vCard 2.1, 3.0
  and 4.0, address books, contact lists, favourites, Merge Duplicates, and address completion from
  who you mail most; to-dos with Outlook's Follow Up dates, recurrence and the link to the flagged
  message they came from.

- **The interface (phase 3):** the MUI window laid out as MailCraft's: the ribbon (File, Home, Send /
  Receive, Folder, View, Help, and a Search tab while searching; Calendar, People and Tasks have
  their own Home tab), classic in three rows or simplified in one, its groups folding from the
  right into buttons when the window is narrow (every tab fits 640 pixels in all five languages),
  KeyTips (Alt or F10), Tell Me, Quick Access; the rail; the folder pane with Favorites and nested
  folders and their unread counts; the message list, drawn row by row as it scrolls (tens of
  thousands of messages), grouped by date (or sender, size ...), sorted by any column, as
  conversations, Compact, Single (columns) or Preview (1-3 lines), with All/Unread tabs and quick
  filters; the reading pane at the right, at the bottom or off, drawing HTML and plain text itself
  (quoted text with bars, lists, headings, links that say where they go, pictures as framed boxes:
  pictures on the web are never fetched), with attachment chips (Open through MultiView and
  datatypes, Save As, Save All); the composer (To, Cc, Bcc completed as you type, Check Names,
  attachments, signatures, importance, read receipts, plain text sent format=flowed, drafts); the
  search box with MailCraft's language over a folder, its subfolders, the account or everything;
  Rules and Alerts, Account Settings (or just the address for a known provider), Options,
  Categories, Signatures, Junk E-mail Options, Folder Properties, View Source; the File page; Undo
  and Redo of what is done to messages; menus with every command alongside the ribbon, right-click
  menus; Send/Receive stepped from the window's loop (passwords asked once a session and kept in
  memory only); the Calendar (month, week, work week, day), People and Tasks views on the phase 2b
  core, and meeting invitations answered from the reading pane.

- **Round 3, mail (branch `r3-mail`):** the composer writes **HTML** (new mail by default; replies
  in the format they answer; Format Text > Plain Text asks before it drops the formatting): Font
  (drawn in QuillSans, QuillSerif, QuillMono or QuillSansC, sent as Arial, Times New Roman, Courier
  New, Arial Narrow), Font Size (8 to 36 points, each line as tall as its tallest letters), Bold,
  Italic, Underline, Font Color, Text Highlight Color, Clear All Formatting, Format Painter, real
  bulleted and numbered lists, pictures put in the text (sent inline as `cid:` in a
  multipart/related; shown in the composer as their names), your own Business Card (.vcf) and your
  free times from the calendar; the HTML sent is small and plain (`<div>`, `<ul>`/`<ol>`, `<b>`,
  `<i>`, `<u>`, one `<span style>`, links for the web addresses typed) with its text/plain
  alternative. **Junk E-mail Options' lists now sort mail** as it arrives (and the Inbox again on
  request). **Delay Delivery** holds a message in the Outbox until its time and then sends it.
  **Send/Receive Progress** is a window of its own with a line per account and step, a gauge and
  Cancel All. **Remove Attachment** on a received message, **Save Mailbox As** (every folder as
  .mbox), **Automatic Replies** (answered from this computer while Dispatch runs and fetches mail,
  once per sender, never to lists or robots), **More Results on the Server** (IMAP SEARCH; the
  matches not here come down as headers). The window's title follows the module shown, and the File
  page uses the interface's font. Tried in FS-UAE (AROS, Zune) against the test servers over Riptide;
  TLS there worked in round 4, with AmiSSL 5 copied into LIBS: (see below).

The tests: 920 checks of the core (also built 32-bit, as the Amiga is), 27 of the network layer
against a local TLS server, an end-to-end test of IMAP, SMTP, POP3 and account setup against
strict test servers written in Python (two runs of 51 checks here, 42 on the servers' side), and a
fuzzer over every reader of mail and of what servers say; and 826 checks of the interface's
portable parts (tests/uitest.c: the ribbon's fit at 640 pixels in every language, measured with the
real screen font, the message list with 20,000 messages, the folder pane, the reading pane's
layout, Undo).

**Calendar, People and Tasks in the interface (round 3, branch `r3-pim`):** the calendar is drawn
from the core's layouts: Day, Work Week and Week with the hours, the all-day band, events side by
side where they overlap and the time now; Month with bars and "n more"; several calendars over one
another or side by side (Overlay Mode). A click selects, a double click opens or makes an
appointment at that day and time, the right button has the appointment's menu, the wheel moves
through the hours. The appointment and meeting window has subject, location, start and end, all
day, a time zone (any IANA zone), recurrence (daily, every weekday, weekly on chosen days, monthly
by day or weekday, yearly; n times or until a day), show as, reminder, categories, importance,
private, notes and attendees, with Find a Time (your calendar and any free/busy files the
attendees sent) and Send. The Appointment and Meeting tabs appear while one is selected: Open,
Edit Series, Move, Delete, Delete Occurrence, Forward, Save as iCalendar, Copy to My Calendar,
Tracking, Invite Attendees, Cancel Meeting, Contact Attendees, Show As, Reminder, Recurrence, Time
Zones, Categorize, Private, Important; Accept, Tentative, Decline, Propose New Time and Respond
with Email answer someone else's meeting, and a message carrying an invitation shows them as
buttons under its header; replies and cancellations that come in are noted in the calendar.
Calendars are added, deleted, shown or hidden, opened from .ics files, subscribed to over https
(Internet Calendars, read-only, with Refresh), mailed (Email Calendar) and searched. People has a
contact window (three addresses, four phones, address, web page, birthday, categories, notes,
favourite), contact groups, the selected contact's card, Email, Meeting, Forward Contact (vCard),
Merge Duplicates, Search People and the Address Book (also the composer's). Tasks has a task window
(dates, status, % complete, priority, reminder, recurrence), Outlook's groups, the box to tick,
Follow Up, Send Status Report, Add to Tasks from a message. The Reminders window (View > Reminders
Window) lists events, tasks and flagged messages due, with Dismiss, Dismiss All, Snooze and Open
Item, and opens by itself when one comes due. .ics and .vcf files come in through File > Import and
Export > Import Calendar or Contacts and go out through Save Calendar and Export Contacts. The logic
behind the windows is tested natively (tests/pimuitest.c, 349 checks); the flows were tried in
FS-UAE (AROS, Zune) in English and German.

**Round 4 (branch `r4`, 2026-11-18): calendar servers, Sieve, pictures, the Shell, a package.**

- **CalDAV and CardDAV.** An account can have a calendar server (Account Settings: its name or https://
  address, and a user name if it isn't the mail one). Send/Receive then keeps its calendars, task lists
  and address books in step both ways: found from the address (RFC 6764's /.well-known, the principal,
  its homes), what changed here sent first (with the etag it had, so a change made on the server
  meanwhile wins and comes back), then only what changed there (sync tokens, else the etags; nothing
  at all when the server's ctag says nothing changed). Calendars the server shares with you come along;
  Open Shared Calendar adds one by its address. Read-only calendars stay read-only. The password goes
  only over TLS, only when the server asks for it, only to the account's own hosts (`core/dav.c`).
- **Automatic Replies on the server.** Where the IMAP server has ManageSieve (RFC 5804), the Automatic
  Replies dialog can put them there as a Sieve vacation script, so they go while Dispatch isn't running.
  A script of your own that is already active there is left alone (Dispatch says so).
- **Pictures drawn**: in the reading pane, a message's own pictures (cid: and data:, never the web's);
  in the composer, the pictures you put in. Through datatypes, so whatever your system reads.
- **HTML replies carry the original's HTML** below what you write (while you leave the quoted part as it
  is), with its pictures. A draft opened again keeps its fonts and sizes.
- Go > Notes keeps short notes (a window: new, change, delete). Task reminders show in the task list; a message being written is saved to Drafts by itself every
  three minutes (`compose.autosave`); rules run on IMAP mail too (their moves reach the server);
  **mailto:** links: set OpenURL's mailer to `Dispatch "%u"`, and a running Dispatch opens the message;
  the invitation bar's buttons go on two rows in a narrow reading pane; a folder tree of mailboxes
  (Thunderbird's .sbd drawers too) comes in at once.
- **winmail.dat** (Outlook's TNEF): the files inside it are listed as the message's attachments. **S/MIME signatures** are checked: the reading pane says whether a signed message is as it was signed (Folio's signature code, offline; OpenPGP is only named).
- A **word index** per folder makes searching message text fast after the first search (`w<id>.wix` in the Mail drawer).
- **DispatchConvert**, the Shell command: `LIST`, `IMPORT`, `EXPORT`, `EXPORTALL` mailboxes of a store,
  `ICS` and `VCF` its calendars and contacts (see the top of `amiga/convert.c`).
- **Tried in FS-UAE** (68040, AROS ROM, Zune, 640x480, English and German): Send/Receive over TLS
  from the emulated Amiga (AmiSSL 5.27 copied into `LIBS:`, the test servers' certificate made at
  run time and trusted through `AmiSSL:Certs`): mail sent over SMTPS, received over IMAPS, calendars
  and contacts synced over HTTPS; the calendar, people, tasks with a reminder, the invitation bar,
  a picture drawn (with an AVIF datatype: the AROS disk had no PNG one), account settings and
  Automatic Replies (with the Sieve choice) in German, Notes, What's New, a new HTML message.
  Two bugs found and fixed: a 64 KB stack overran on every command (now 256 KB; the next program
  started could not make its window), and a 20 ms network step counted as a timeout (a server
  answering later failed Send/Receive). Still to check on real AmigaOS 3.x with MUI 3.8: the same
  over a real network, and pictures with the usual datatypes.
- Tests: `coretest dav` and `sieve` (a fake DAV server in memory, scripted ManageSieve servers, out of
  memory everywhere), `tests/dave2e.c` against `tests/servers/davserver.py` (a strict CalDAV/CardDAV
  server over TLS: discovery, tokens, conflicts, read-only calendars, reconnects), DispatchConvert in
  `tools/test.sh`, the fuzzer on DAV answers and ManageSieve sessions.

**Next:** `docs/mailcraft-gap.md` lists every MailCraft ribbon command and feature
and what Dispatch has of it.

## Building

Native tests (a C compiler and Python 3; OpenSSL headers and Python's ssl module for the network and
end-to-end tests):

    sh tools/test.sh

The Amiga programs: `./build.sh` (`./build.sh fast` skips the tests) makes `Dispatch` and
`DispatchConvert` with vbcc 0.9h (the m68k-amigaos target), the NDK 3.2 headers, the MUI 3.8 developer
headers, and for TLS the AmiSSL 5 SDK; see CLAUDE.md for where they go.

A release: `tools/package.sh <version> <workdir>` (after `./build.sh`) makes `Dispatch-<version>.lha`:
the Dispatch drawer with Dispatch, DispatchConvert, README.md, Licenses.txt, LICENSE, Install-Dispatch,
the Fonts and TrueType drawers (shared with Quill: taken from a Quill checkout, `QUILL=<dir>`, or from an
earlier package's drawer, `FONTS=<dir>`) and Source/, each with Dispatch's own icon
(`tools/mkicons.py`, drawn by the script). It refuses to finish, and moves the archive aside, if any
certificate or key material went in. Packages are not committed; they go with GitHub releases.

## Installing

Unpack `Dispatch-<version>.lha` anywhere (RAM: will do) and double-click **Install-Dispatch**
(Installer 43 or AROS's). It asks where Dispatch should go and makes a Dispatch drawer there; installing
over an older one keeps your mail, calendars and contacts (the Mail drawer) and settings. It checks for
a 68040 or better, MUI 3.8 or later and AmiSSL 5 (`LIBS:amisslmaster.library`), and can put
DispatchConvert into C:. Removing asks whether to keep the Mail drawer.

To reach mail, calendar and contacts servers the Amiga needs a TCP/IP stack (Roadshow, AmiTCP, Miami)
and **AmiSSL 5** (Aminet util/libs/AmiSSL-v5-OS3.lha, or github.com/jens-maus/amissl): Dispatch only
connects with TLS. Everything else works without them. Without the installer: copy the Dispatch drawer
where you like; Dispatch makes its Mail drawer at the first start.

### Bureau

Dispatch is also part of **Bureau**, the suite package of Quill, Ledger, Easel, Folio and Dispatch with
one installer (`Install-Bureau`) and the shared files installed once: the screen fonts (QuillSans,
QuillSerif, QuillMono) in `FONTS:`, the TrueType fonts in `Bureau:TrueType`, each program in its own
drawer (`Bureau:Dispatch`), and `Assign Bureau: <drawer>` in `S:User-Startup`. Dispatch looks for its
screen fonts in `PROGDIR:Fonts`, then `Bureau:Fonts`, then `FONTS:`, and for the TrueType drawer in
`PROGDIR:TrueType`, then `Bureau:TrueType`: the first that is there wins, so Dispatch unpacked on its
own works as before. (A missing `Bureau:` never brings up a "Please insert volume" requester.) With the
suite installed, Install-Dispatch puts Dispatch into `Bureau:Dispatch` and leaves out the Fonts and
TrueType drawers. Mail, settings and certificates stay in Dispatch's own drawer either way.

## Licence

GPL-2.0-only (see `LICENSE`). `Licenses.txt` lists the work by others Dispatch draws on. Dispatch is
not affiliated with Microsoft or with the MailCraft project; Outlook is a trademark of Microsoft
Corporation, named only to say what the layout follows.
