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

**Phase 1, the foundation, is built:** the mail core, with native tests. There is no usable
program on the Amiga yet; the Amiga binary is a stub that opens its window and the mail store.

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
- **The network layer's interface:** a non-blocking connection with TLS from the start or after
  STARTTLS, implemented on the host with POSIX sockets and OpenSSL (for the tests) and, next, on the
  Amiga with bsdsocket.library and AmiSSL; plus a scripted fake server for protocol tests.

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

The tests: 703 checks of the core (also built 32-bit, as the Amiga is), 27 of the network layer
against a local TLS server, and a fuzzer over every reader of mail.

**Next:** IMAP, SMTP and POP3 over that layer; the calendar (iCalendar), contacts (vCard) and tasks;
and the MUI interface. `docs/mailcraft-gap.md` lists every MailCraft ribbon command and feature
and what Dispatch has of it.

## Building

Native tests (a C compiler and Python 3; OpenSSL headers for the network test):

    sh tools/test.sh

The Amiga program: `./build.sh` (vbcc 0.9h with the m68k-amigaos target, the NDK 3.2 headers and
the MUI 3.8 developer headers; see CLAUDE.md for where they go).

## Licence

GPL-2.0-only (see `LICENSE`). `Licenses.txt` lists the work by others Dispatch draws on. Dispatch is
not affiliated with Microsoft or with the MailCraft project; Outlook is a trademark of Microsoft
Corporation, named only to say what the layout follows.
