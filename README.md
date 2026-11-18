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
  TLS there still needs AmiSSL working under AROS (see CLAUDE.md).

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

**Next:** `docs/mailcraft-gap.md` lists every MailCraft ribbon command and feature
and what Dispatch has of it.

## Building

Native tests (a C compiler and Python 3; OpenSSL headers and Python's ssl module for the network and
end-to-end tests):

    sh tools/test.sh

The Amiga program: `./build.sh` (vbcc 0.9h with the m68k-amigaos target, the NDK 3.2 headers and
the MUI 3.8 developer headers, and for TLS the AmiSSL 5 SDK; see CLAUDE.md for where they go). To
reach mail servers the Amiga needs a TCP/IP stack and AmiSSL 5 installed.

## Licence

GPL-2.0-only (see `LICENSE`). `Licenses.txt` lists the work by others Dispatch draws on. Dispatch is
not affiliated with Microsoft or with the MailCraft project; Outlook is a trademark of Microsoft
Corporation, named only to say what the layout follows.
