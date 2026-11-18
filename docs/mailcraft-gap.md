# Dispatch against MailCraft: what is missing

MailCraft (github.com/UCS-Care-Group/mailcraft, the Rust mail, calendar, contacts and tasks program laid out as Outlook is, MIT OR Apache-2.0) is the program Dispatch follows. This list was made on 2026-11-18 from MailCraft's `main` at commit **`9a7786e`** (2026-11-18 09:02 UTC): its feature catalogue (crates/engine/src/catalog.rs, the 333 ribbon and menu commands its `cargo xtask parity` checks, docs/parity-checklist.md), and for section 2 its README, ROADMAP.md, docs/file-format-parity.md, docs/ui-parity.md, docs/calendar-parity.md and docs/gaps.md. It is the plan of record: a command or feature is marked ✅ only with evidence (the function and the test), and `python3 tools/gapcount.py docs/mailcraft-gap.md --write` recounts it.

Marks: ✅ Dispatch has it · 🟨 partly (what is missing is said) · ⬜ missing · ➖ left out on purpose (printing to printers; web services, AI and agents' control channels; what only Microsoft's servers offer), or MailCraft hasn't it either (its catalogue lists 63 commands it hasn't built and 17 it leaves out; they are ➖ here too, with MailCraft's reason).

Phase 1 (2026-11-18) built the mail core, so section 2's reading, store, writing and finding are largely ✅, while every ribbon command is still ⬜: a command counts only when the interface reaches it. Where the core already does what a command needs, its line says "core ready" and names the function, so phase 3 knows what to call.

## Summary

- **Ribbon and menu commands:** 333 in MailCraft's catalogue, 253 of them applicable to Dispatch. Dispatch has **251** (✅), **2** partly (🟨) and lacks **0** (⬜); 80 are ➖. So it covers 99% of the applicable commands fully and 100% at least in part.
- **Beyond the ribbon (section 2):** 81 features: ✅ 68, 🟨 7, ⬜ 0, ➖ 6.
- **Strongest:** reading hostile mail safely (headers, MIME, character sets, HTML), the store, composing, search, conversations, rules.
- **Next** (after round 4: CalDAV/CardDAV, Sieve, pictures drawn, HTML replies, TNEF, S/MIME, Notes, DispatchConvert): OpenPGP checking and trusted authorities for S/MIME; and the checks only real AmigaOS 3.x with MUI 3.8 can make (TLS from an emulated Amiga works since round 4; a real network and the usual picture datatypes are still to try).

| Tab | Commands | ✅ | 🟨 | ⬜ | ➖ |
|---|---|---|---|---|---|
| File | 24 | 20 | 0 | 0 | 4 |
| Quick Access | 3 | 3 | 0 | 0 | 0 |
| Search | 13 | 12 | 0 | 0 | 1 |
| Home | 64 | 55 | 0 | 0 | 9 |
| Send / Receive | 7 | 4 | 0 | 0 | 3 |
| Folder | 16 | 11 | 0 | 0 | 5 |
| View | 20 | 13 | 0 | 0 | 7 |
| Navigation | 5 | 5 | 0 | 0 | 0 |
| Message | 32 | 30 | 1 | 0 | 1 |
| Insert | 23 | 7 | 0 | 0 | 16 |
| Options | 12 | 5 | 0 | 0 | 7 |
| Format Text | 8 | 5 | 0 | 0 | 3 |
| Review | 6 | 1 | 0 | 0 | 5 |
| Attachments | 7 | 4 | 0 | 0 | 3 |
| Calendar | 26 | 20 | 1 | 0 | 5 |
| Appointment | 20 | 20 | 0 | 0 | 0 |
| Meeting | 5 | 5 | 0 | 0 | 0 |
| People | 18 | 12 | 0 | 0 | 6 |
| Tasks | 19 | 17 | 0 | 0 | 2 |
| Help | 5 | 2 | 0 | 0 | 3 |
| **All** | **333** | **251** | **2** | **0** | **80** |

| Area | ✅ | 🟨 | ⬜ | ➖ |
|---|---|---|---|---|
| 2.1 Reading mail: formats and parsing | 14 | 3 | 0 | 1 |
| 2.2 The mailbox on disk | 8 | 0 | 0 | 3 |
| 2.3 Writing mail | 8 | 0 | 0 | 0 |
| 2.4 Finding and arranging | 7 | 0 | 0 | 0 |
| 2.5 Accounts and servers | 8 | 2 | 0 | 1 |
| 2.6 Calendar, People and Tasks | 12 | 0 | 0 | 0 |
| 2.7 The interface | 4 | 2 | 0 | 0 |
| 2.8 Security and privacy | 6 | 0 | 0 | 0 |
| 2.9 Agents, control channel, command line | 1 | 0 | 0 | 1 |
| **All features** | **68** | **7** | **0** | **6** |

## 1. Ribbon and menu commands, tab by tab

In MailCraft's catalogue order (tab, then its groups). Each line: the mark, the command (its group) and MailCraft's command id, then Dispatch's evidence, what the core already has for it, or why it is left out.

### File (24: ✅ 20 · 🟨 0 · ⬜ 0 · ➖ 4)

- ✅ Info (Backstage) `file.info` — amiga/backstage.c: the File page's Info (accounts, servers, the mailbox drawer and its counts)
- ✅ Add Account (Backstage) `account.add` — amiga/dialogs.c dlg_account: from the address alone for known providers (dn_autoconf_builtin, dn_account_setup), else the servers typed; Test Account Settings (proto_ui.c ui_test_account)
- ✅ Account Settings (Backstage) `account.edit` — amiga/dialogs.c dlg_account: name, address, IMAP/POP3 servers, ports, TLS or STARTTLS (no plain text), user, SMTP, certificate check, days offline, leave on server
- ✅ Remove Account (Backstage) `account.remove` — amiga/main.c ID_ACC_REMOVE (asks first; dn_account_remove)
- ✅ Open Mailbox File (Backstage) `file.open` — amiga/main.c ID_STORE_OPEN: another mail drawer
- ✅ Save Mailbox (Backstage) `file.save` — amiga/main.c ID_STORE_SAVE (dn_store_save_force)
- ✅ Save Mailbox As (Backstage) `file.saveAs` — amiga/mailcmd.c mc_save_mailbox_as: every folder as an .mbox file in a drawer chosen (core/mailtools.c dn_mbox_export_all, Latin-1 file names "Account - Folder.mbox"); tests/test_mail2.c save_mailbox_as
- ✅ Import (Backstage) `file.import` — amiga/mailcmd.c mc_import: .mbox or .eml (dn_mbox_sniff), or every mailbox of a drawer as folders, as a job with Abort
- ✅ Import a Folder of Mailboxes (Backstage) `file.importFolderTree` — amiga/mailcmd.c mc_import: .mbox or .eml (dn_mbox_sniff), or every mailbox of a drawer as folders, as a job with Abort
- ➖ Import a .pst File (Backstage) `file.importPst` — left out: a .pst is Outlook for Windows' own file (MS-PST, a B-tree database of several hundred megabytes) and needs its NDB/LTP/messaging layers; MailCraft's crates/pst is some 6,000 lines of Rust. On an Amiga the way in is to export from Outlook to .mbox/.eml (File > Import reads both); a .pst reader would be a project of its own
- ✅ Export Folder (Backstage) `file.exportFolder` — amiga/mailcmd.c mc_export_folder (dn_mbox_export)
- ✅ Save Message As (Backstage) `file.exportMessage` — amiga/mailcmd.c mc_save_message (dn_eml_export)
- ✅ Save Calendar (Backstage) `file.exportCalendar` — pimcmd.c ID_EXPORT_CAL: a calendar chosen, pim_calendar_export, written where the file requester says; tests/pimuitest.c calendars.
- ✅ Export Contacts (Backstage) `file.exportContacts` — pimcmd.c ID_EXPORT_CONTACTS: pim_contacts_export (every address book, vCard 3.0); tests/pimuitest.c contacts.
- ✅ Save Attachments (Backstage) `mail.saveAttachment` — amiga/mailcmd.c mc_save_attachments (one with its name, or all to a drawer; names through dn_part_filename)
- ➖ Print (Backstage) `file.print` — printing to printers is left out on purpose, as in Quill, Ledger, Easel and Folio
- ✅ Options (Backstage) `file.options` — amiga/dialogs.c dlg_options: language, dark theme, text size, bubbles, simplified ribbon, list view, preview lines, reading pane, conversations, groups, spacing, mark as read, format=flowed, checking every N minutes
- ✅ Signatures (Backstage) `signature.set` — amiga/dialogs.c dlg_signatures: [signature N] sections, one for new mail and one for replies per account; the composer puts it in
- ✅ Automatic Replies (Backstage) `account.automaticReplies` — amiga/dialogs.c dlg_auto_replies, core/autoreply.c: kept on this computer and sent during Send/Receive (proto_ui.c after each IMAP/POP3 download), once per sender while on, only inside the times given, by RFC 3834's rules (no lists, robots, automatic mail, blocked senders, mail not to you; Auto-Submitted: auto-replied). (Round 4) Also on the server when asked: core/sieve.c puts a vacation script (RFC 5228/5230, the times with RFC 5260's date) up with ManageSieve (RFC 5804, STARTTLS always; a script of the user's own that is active is left alone), proto_ui.c ui_sieve_apply; then they go while Dispatch isn't running. MailCraft has them only on a Microsoft server (Graph). tests/test_mail2.c autoreply_rules, tests/test_sieve.c sieve_script, sieve_sessions
- ➖ Mailbox Cleanup (Backstage) `file.cleanup` — MailCraft has not built it either
- ✅ Rules and Alerts (Backstage) `rules.list` — amiga/dialogs.c dlg_rules: the list in order, new, change, delete, on/off, up/down, Run Rules Now; the rule editor has every condition and action of core/rules.c
- ➖ Open Data File (Backstage) `file.openDataFile` — MailCraft has not built it either
- ✅ Open Shared Calendar (Backstage) `calendar.openShared` — amiga/pimcmd.c open_shared: with a calendar server (CalDAV) on an account, a calendar someone shares there by its address (kept in dav.shared, synced at every Send/Receive, read-only when the server says so: core/dav.c), else an .ics file opened as a read-only calendar of its own (pim_calendar_open); calendars shared with you that the server lists in your home come by themselves. tests/test_dav.c, tests/dave2e.c (Bob's "Team" calendar opened through dav.shared, read-only, nothing sent to it)
- ✅ Account (Backstage) `file.account` — amiga/backstage.c: the Account page (version, languages, licence)

### Quick Access (3: ✅ 3 · 🟨 0 · ⬜ 0 · ➖ 0)

- ✅ Send/Receive All Folders (Toolbar) `sync.request` — amiga/proto_ui.c ui_sync_start/ui_sync_step: SMTP with the Outbox, then each account's IMAP sync or POP3, stepped 20 ms at a time from the MUI loop (main.c), passwords asked once a session (dlg_password); F9 too. Not yet tried against a server from the emulator
- ✅ Undo (Toolbar) `edit.undo` — amiga/undo.c (marks, categories, follow-up dates, moves; IMAP changes through the journal), tests/uitest.c undo_redo
- ✅ Redo (Toolbar) `edit.redo` — amiga/undo.c (marks, categories, follow-up dates, moves; IMAP changes through the journal), tests/uitest.c undo_redo

### Search (13: ✅ 12 · 🟨 0 · ⬜ 0 · ➖ 1)

- ✅ Search Mailbox (Search) `view.search` — amiga/main.c search_run: the box above the list (core/search.c's language), Esc or Close Search ends it; the contextual Search tab
- ✅ Search Scope (Search) `view.search` — amiga/main.c sources(): Current Folder, Subfolders, Current Mailbox, All Mailboxes (dcmd.c ID_SCOPE_*)
- ✅ Close Search (Search) `view.clearSearch` — amiga/main.c search_run: the box above the list (core/search.c's language), Esc or Close Search ends it; the contextual Search tab
- ✅ From (Refine) `view.search` — amiga/main.c refine(): the term added to the box's query (from:, subject:, has:attachment, category:, is:unread, is:flagged, is:important)
- ✅ Subject (Refine) `view.search` — amiga/main.c refine(): the term added to the box's query (from:, subject:, has:attachment, category:, is:unread, is:flagged, is:important)
- ✅ Has Attachments (Refine) `view.search` — amiga/main.c refine(): the term added to the box's query (from:, subject:, has:attachment, category:, is:unread, is:flagged, is:important)
- ✅ Categorized (Refine) `view.search` — amiga/main.c refine(): the term added to the box's query (from:, subject:, has:attachment, category:, is:unread, is:flagged, is:important)
- ✅ Unread (Refine) `view.search` — amiga/main.c refine(): the term added to the box's query (from:, subject:, has:attachment, category:, is:unread, is:flagged, is:important)
- ✅ Flagged (Refine) `view.search` — amiga/main.c refine(): the term added to the box's query (from:, subject:, has:attachment, category:, is:unread, is:flagged, is:important)
- ✅ Important (Refine) `view.search` — amiga/main.c refine(): the term added to the box's query (from:, subject:, has:attachment, category:, is:unread, is:flagged, is:important)
- ✅ More Results on the Server (Results) `sync.graphSearchRequest` — core/imap.c DN_IMAP_SEARCH (dn_imap_queue_search: UID SEARCH [CHARSET UTF-8] TEXT, then the headers of the matches not here, the newest 200, as MF_PARTIAL), proto_ui.c ui_server_search, amiga/main.c ID_SERVERSEARCH (the search's words, the folder shown, the search shown again); tests/test_imap.c imap_server_search
- ✅ Recent Searches (Options) `view.recentSearches` — amiga/main.c: the last ten searches (kept in Dispatch.prefs) as the Recent Searches list
- ➖ Search Folders (Options) `folder.newSearchFolder` — MailCraft has not built it either

### Home (64: ✅ 55 · 🟨 0 · ⬜ 0 · ➖ 9)

- ✅ New Email (New) `mail.new` — amiga/composewin.c compose_open CM_NEW: a window of its own each (up to eight)
- ✅ New Email in a Window of Its Own (New) `mail.new` — amiga/composewin.c compose_open CM_NEW: a window of its own each (up to eight)
- ✅ New Appointment (New) `calendar.new` — amiga/pimcmd.c new_event: the appointment window (pimwin.c pw_event: subject, location, start and end, all day, time zone, recurrence, show as, reminder, categories, importance, private, notes) at the day and time selected, then pim.h pim_event_save; tests/pimuitest.c appointments. Tried in FS-UAE (AROS, Zune).
- ✅ New Meeting (New) `calendar.newMeeting` — pimwin.c pw_event with Attendees (typed, or from the Address Book) and Send: pim_event_mail(PIM_MAIL_INVITE) builds the REQUEST, pim_mail_send puts it in the Outbox; tests/pimuitest.c organizing. Tried in FS-UAE (AROS, Zune).
- ✅ New Contact (New) `people.new` — pimcmd.c ID_NEWCONTACT: the contact window (pimwin.c pw_contact: name, company, job title, three addresses, four phones, address, web page, birthday, categories, notes, favourite) and pim_contact_save; tests/pimuitest.c contacts. Tried in FS-UAE (AROS, Zune).
- ✅ New Task (New) `tasks.new` — pimcmd.c ID_NEWTASK: the task window (pimwin.c pw_task: subject, start and due dates, status, % complete, priority, reminder, recurrence, categories, notes) and pim_task_save; tests/pimuitest.c tasks. Tried in FS-UAE (AROS, Zune).
- ✅ New Contact Group (New) `people.newGroup` — pimcmd.c ID_PPL_NEWGROUP: pw_contact for a group (name, members typed or from the Address Book: contacts kept by UID, others by address), pim_contact_save; tests/pimuitest.c contacts.
- ➖ Ignore Conversation (Delete) `mail.ignore` — MailCraft has not built it either
- ➖ Clean Up Conversation (Delete) `mail.cleanUp` — MailCraft has not built it either
- ✅ Junk (Delete) `mail.junk` — amiga/mailcmd.c mc_move_kind FK_JUNK / FK_INBOX (MF_JUNK set or cleared)
- ✅ Not Junk (Delete) `mail.notJunk` — amiga/mailcmd.c mc_move_kind FK_JUNK / FK_INBOX (MF_JUNK set or cleared)
- ✅ Block Sender (Delete) `junk.blockSender` — amiga/mailcmd.c mc_block_sender, core/junk.c (MailCraft's junk.rs: addresses or @domains, one list at a time, safe wins, your own addresses never blocked); mail from blocked senders goes to Junk Email as it arrives (proto_ui.c, dn_junk_sort through the IMAP journal); tests/test_mail2.c junk_lists_and_sorting
- ✅ Never Block Sender (Delete) `junk.neverBlockSender` — amiga/mailcmd.c mc_block_sender, core/junk.c dn_junk_add(DN_JUNK_SAFE): safe senders' mail is never moved; tests/test_mail2.c junk_lists_and_sorting
- ✅ Never Block Sender's Domain (Delete) `junk.neverBlockDomain` — amiga/mailcmd.c mc_block_sender, core/junk.c (@domain entries, not their subdomains); tests/test_mail2.c junk_lists_and_sorting
- ✅ Junk E-mail Options (Delete) `junk.list` — amiga/dialogs.c dlg_junk_options: both lists (tidied by dn_junk_add, what isn't an address or domain reported), and "Move mail from blocked senders in the Inbox to Junk Email now" (dn_junk_sort on every Inbox); tests/test_mail2.c
- ✅ Delete (Delete) `mail.delete` — amiga/mailcmd.c mc_move_kind FK_DELETED (in Deleted Items: for good, asking first); Del in the list
- ✅ Permanently Delete (Delete) `mail.deletePermanently` — amiga/mailcmd.c mc_delete_perm (asks first)
- ✅ Archive (Delete) `mail.archive` — amiga/mailcmd.c mc_move_kind FK_ARCHIVE
- ✅ Reply (Respond) `mail.reply` — amiga/composewin.c compose_open with dn_compose_respond (Outlook's header quoting, the signature above it)
- ✅ Reply All (Respond) `mail.replyAll` — amiga/composewin.c compose_open with dn_compose_respond (Outlook's header quoting, the signature above it)
- ✅ Forward (Respond) `mail.forward` — amiga/composewin.c compose_open with dn_compose_respond (Outlook's header quoting, the signature above it)
- ✅ Reply with Meeting (Respond) `calendar.fromMessage` — pimcmd.c ID_REPLYMEETING: pim_meeting_from_message (subject, From/To/Cc without me as attendees) into the meeting window; tests/pimuitest.c invitations.
- ✅ Forward as Attachment (Respond) `mail.forwardAsAttachment` — amiga/composewin.c compose_open with dn_compose_respond (Outlook's header quoting, the signature above it)
- ➖ Reply with IM (Respond) `mail.replyIm` — MailCraft leaves it out too: it opens a chat in Microsoft's own chat program; there is no open protocol for it
- ✅ Move to Folder Action Shortcut (Action Shortcuts) `mail.move` — amiga/main.c fill_lists: the Move list (the account's Inbox, Archive, Deleted Items, Junk, Other Folder..., Copy to Folder...)
- ✅ Reply and Delete (Action Shortcuts) `mail.replyAndDelete` — amiga/main.c ID_REPLYDEL (a reply, the message to Deleted Items)
- ➖ Create Action Shortcut (Action Shortcuts) `quickSteps.new` — MailCraft has not built it either
- ➖ Manage Action Shortcuts (Action Shortcuts) `quickSteps.manage` — MailCraft has not built it either
- ✅ Move (Move) `mail.move` — amiga/dialogs.c dlg_pick_folder (Move Items, Copy Items), mailcmd.c move_refs
- ✅ Copy to Folder (Move) `mail.copy` — amiga/dialogs.c dlg_pick_folder (Move Items, Copy Items), mailcmd.c move_refs
- ✅ Create Rule (Move) `rules.add` — amiga/dialogs.c dlg_rule_from_message (the sender, and the subject for Create Rule; a folder for Always Move)
- ✅ Always Move Messages From (Move) `rules.fromMessage` — amiga/dialogs.c dlg_rule_from_message (the sender, and the subject for Create Rule; a folder for Always Move)
- ✅ Manage Rules (Move) `rules.list` — amiga/dialogs.c dlg_rules
- ✅ Delete Rule (Move) `rules.remove` — amiga/dialogs.c dlg_rules
- ✅ Enable Rule (Move) `rules.enable` — amiga/dialogs.c dlg_rules
- ✅ Unread/ Read (Tags) `mail.toggleRead` — amiga/mailcmd.c mc_mark, mc_toggle_read (through undo.c)
- ✅ Mark as Read (Tags) `mail.markRead` — amiga/mailcmd.c mc_mark, mc_toggle_read (through undo.c)
- ✅ Mark as Unread (Tags) `mail.markUnread` — amiga/mailcmd.c mc_mark, mc_toggle_read (through undo.c)
- ✅ Categorize (Tags) `mail.categorize` — amiga/mailcmd.c mc_categorize (the Categorize list holds the store's categories; colours in the list)
- ✅ Clear All Categories (Tags) `mail.clearCategories` — amiga/mailcmd.c mc_categorize (the Categorize list holds the store's categories; colours in the list)
- ✅ All Categories (Tags) `category.list` — amiga/dialogs.c dlg_categories (dn_cat_add/rename/remove)
- ✅ New Category (Tags) `category.set` — amiga/dialogs.c dlg_categories (dn_cat_add/rename/remove)
- ✅ Rename Category (Tags) `category.rename` — amiga/dialogs.c dlg_categories (dn_cat_add/rename/remove)
- ✅ Delete Category (Tags) `category.remove` — amiga/dialogs.c dlg_categories (dn_cat_add/rename/remove)
- ✅ Follow Up (Tags) `mail.flag` — amiga/mailcmd.c mc_flag: Today, Tomorrow, This Week, Next Week, No Date, Custom (a day typed), Mark Complete, Clear Flag; the due day in the reading pane
- ✅ Snooze (Tags) `mail.snooze` — amiga/mailcmd.c mc_snooze: Later Today, Tomorrow Morning, This Weekend, Next Week (dn_msg_set_snooze; hidden from the list until then, mlist.c)
- ✅ Flag Message (Tags) `mail.toggleFlag` — amiga/mailcmd.c mc_flag: Today, Tomorrow, This Week, Next Week, No Date, Custom (a day typed), Mark Complete, Clear Flag; the due day in the reading pane
- ✅ Mark Complete (Tags) `mail.complete` — amiga/mailcmd.c mc_flag: Today, Tomorrow, This Week, Next Week, No Date, Custom (a day typed), Mark Complete, Clear Flag; the due day in the reading pane
- ✅ Clear Flag (Tags) `mail.clearFlag` — amiga/mailcmd.c mc_flag: Today, Tomorrow, This Week, Next Week, No Date, Custom (a day typed), Mark Complete, Clear Flag; the due day in the reading pane
- ✅ Add Reminder (Tags) `mail.reminder` — amiga/mailcmd.c mc_flag ID_REMINDER (the due time and MF_REMINDER); the Reminders window (pimwin.c pw_reminders, pim_mail_reminders) opens when it comes due, from the timer (pimcmd.c pc_tick); tests/pimuitest.c reminders. Tried in FS-UAE (AROS, Zune).
- ✅ Pin (Tags) `mail.pin` — amiga/main.c ID_PIN (MF_PINNED, the Pinned group first)
- ✅ Add to Tasks (Tags) `tasks.fromMessage` — pimcmd.c ID_ADDTASK: pim_task_from_message (the message flagged, linked by Message-ID; completing the task completes the flag).
- ✅ Search People (Find) `people.search` — pimcmd.c ID_PPL_SEARCH/ID_SEARCHPEOPLE: the words asked for filter the People view (MUIA_Pim_Filter, pim_contacts); tests/pimuitest.c contacts.
- ✅ Address Book (Find) `people.addressBook` — pimwin.c pw_address_book: contacts and groups searched as one types, picked into To, Cc and Bcc, a new message with them.
- ✅ Filter Email (Find) `view.filter` — amiga/main.c ID_FILTER_*: All, Unread, Flagged, Has Attachments, Important, To Me, Categorized (mlist.c), also the list's All/Unread tabs
- ✅ Find Related Messages (Find) `mail.findRelated` — amiga/main.c ID_FINDRELATED (subject: in the mailbox), ID_FROMSENDER (from:)
- ✅ Messages from Sender (Find) `mail.findFromSender` — amiga/main.c ID_FINDRELATED (subject: in the mailbox), ID_FROMSENDER (from:)
- ✅ Add Sender to Contacts (Actions) `people.fromMessage` — pimcmd.c ID_ADDSENDER: pim_contact_add (the existing contact with that address, else a new one) and the contact window to complete it.
- ✅ View Source (Actions) `mail.viewSource` — amiga/dialogs.c dlg_source (the message as it came, 256 KB at most)
- ➖ Translate (Actions) `mail.translate` — it needs an online translation service (no network features beyond mail)
- ➖ Read Aloud (Actions) `mail.readAloud` — MailCraft has not built it either
- ✅ Resend Message (Actions) `mail.resend` — amiga/composewin.c CM_RESEND (the message's fields, text and attachments in a new composer)
- ➖ Recall Message (Actions) `mail.recall` — MailCraft leaves it out too: Exchange offers no way for other programs to recall a message, and one delivered to another server cannot be taken back
- ➖ Edit Message (Actions) `mail.edit` — MailCraft leaves it out too: it would rewrite a received message and replace the server's copy of it

### Send / Receive (7: ✅ 4 · 🟨 0 · ⬜ 0 · ➖ 3)

- ✅ Send/Receive All Folders (Send & Receive) `sync.request` — amiga/proto_ui.c ui_sync_start/ui_sync_step: SMTP with the Outbox, then each account's IMAP sync or POP3, stepped 20 ms at a time from the MUI loop (main.c), passwords asked once a session (dlg_password); F9 too. Not yet tried against a server from the emulator
- ➖ Update Folder (Send & Receive) `sync.folder` — MailCraft has not built it either
- ➖ Send All (Send & Receive) `sync.sendAll` — MailCraft has not built it either
- ➖ Send/Receive Groups (Send & Receive) `sync.groups` — MailCraft leaves it out too: each account is kept in step on its own; there are no Send/Receive groups
- ✅ Show Progress (Download) `sync.progress` — amiga/progresswin.c: the Send/Receive Progress window (not modal): a line per step (each account's sending, IMAP sync or POP3 download: what, n of m, done, failed and why, waiting, cancelled), a gauge, Cancel All, Close; proto_ui.c ui_sync_jobs
- ✅ Cancel All (Download) `sync.cancel` — amiga/proto_ui.c ui_sync_cancel
- ✅ Work Offline (Preferences) `sync.offline` — amiga/main.c ID_OFFLINE: no connection, no timed checks; mail written waits in the Outbox; the status bar says so

### Folder (16: ✅ 11 · 🟨 0 · ⬜ 0 · ➖ 5)

- ✅ New Folder (New) `folder.new` — amiga/mailcmd.c mc_folder_new (inside the folder shown)
- ➖ New Search Folder (New) `folder.newSearchFolder` — MailCraft has not built it either
- ✅ Rename Folder (Actions) `folder.rename` — amiga/mailcmd.c mc_folder_rename (dn_imap_folder_rename for a server's folder)
- ➖ Copy Folder (Actions) `folder.copy` — MailCraft has not built it either
- ✅ Move Folder (Actions) `folder.move` — amiga/mailcmd.c mc_folder_move
- ✅ Delete Folder (Actions) `folder.delete` — amiga/mailcmd.c mc_folder_delete (asks first; dn_imap_folder_delete for a server's folder)
- ✅ Go to Folder (Actions) `folder.select` — amiga/main.c ID_FOLDER_GOTO (dlg_pick_folder)
- ✅ Select All (Actions) `mail.selectAll` — amiga/main.c ID_SELECTALL (ml_select_all), tests/uitest.c message_list
- ✅ Mark All as Read (Clean Up) `mail.markAllRead` — amiga/mailcmd.c mc_mark_all_read (one undo step)
- ✅ Run Rules Now (Clean Up) `rules.run` — amiga/mailcmd.c mc_run_rules (dn_rules_apply on every message, bodies read when a rule asks; a job with Abort)
- ➖ Clean Up Folder (Clean Up) `folder.cleanUp` — MailCraft has not built it either
- ✅ Empty Folder (Clean Up) `folder.empty` — amiga/mailcmd.c mc_empty_folder (asks first; then compacts)
- ➖ Recover Deleted Items (Clean Up) `folder.recover` — MailCraft has not built it either
- ✅ Add to Favorites (Favorites) `folder.favorite` — amiga/main.c ID_FAVORITE (DN_FF_FAVORITE: Favorites at the top of the folder pane, fpane.c)
- ➖ Folder Permissions (Properties) `folder.permissions` — MailCraft has not built it either
- ✅ Folder Properties (Properties) `folder.properties` — amiga/dialogs.c dlg_folder_props (counts, size on disk, room compacting would give back, Compact Now)

### View (20: ✅ 13 · 🟨 0 · ⬜ 0 · ➖ 7)

- ✅ Change View (Current View) `view.changeView` — amiga/mlistmui.c: Compact, Single (one line in columns whose titles sort) and Preview (1-3 lines); dcmd.c ID_VIEW_*
- ➖ View Settings (Current View) `view.settings` — MailCraft has not built it either
- ✅ Reset View (Current View) `view.reset` — amiga/main.c ID_RESETVIEW
- ✅ Show as Conversations (Messages) `view.conversations` — amiga/mlist.c conversations (a row per conversation, its others under it when opened), mlistmui.c triangles; tests/uitest.c message_list
- ➖ Conversation Settings (Messages) `view.conversationSettings` — MailCraft has not built it either
- ✅ Message Preview (Arrangement) `view.previewLines` — amiga/mlistmui.c Preview with 1, 2 or 3 lines (ID_PREVIEW_*)
- ✅ Arrange By (Arrangement) `view.sort` — amiga/main.c ID_SORT_*, ID_REVERSE; the list's header (By Date and its arrow, column titles)
- ✅ Reverse Sort (Arrangement) `view.reverseSort` — amiga/main.c ID_SORT_*, ID_REVERSE; the list's header (By Date and its arrow, column titles)
- ➖ Add Columns (Arrangement) `view.columns` — MailCraft has not built it either
- ✅ Expand/Collapse Groups (Arrangement) `view.groups` — amiga/mlist.c groups (Outlook's date, sender, size ... headings), ml_toggle, ml_expand_all; ID_COLLAPSE_*/ID_EXPAND_*; tests/uitest.c
- ✅ Single Line (Arrangement) `view.oneLine` — amiga/mlistmui.c: Compact, Single (one line in columns whose titles sort) and Preview (1-3 lines); dcmd.c ID_VIEW_*
- ✅ Folder Pane (Layout) `view.folderPane` — amiga/main.c ID_FOLDERPANE
- ✅ Reading Pane (Layout) `view.readingPane` — amiga/main.c place_reading: right, bottom or off
- ➖ To-Do Bar (Layout) `view.todoBar` — MailCraft has not built it either
- ✅ Use Tighter Spacing (Layout) `view.density` — amiga/main.c ID_DENSITY (the list's and folder pane's rows)
- ➖ People Pane (People Pane) `view.peoplePane` — MailCraft has not built it either
- ✅ Reminders Window (Window) `view.reminders` — pimwin.c pw_reminders: events, tasks and flagged messages due (one line a series), Dismiss, Dismiss All, Snooze (5 minutes to a week), Open Item; opened by itself from a 30-second timer (pimcmd.c pc_init: an MUI input handler) for reminders not shown yet; tests/pimuitest.c reminders. Tried in FS-UAE (AROS, Zune).
- ➖ Open in New Window (Window) `view.newWindow` — MailCraft has not built it either
- ➖ Focus Reading (Window) `view.immersiveReader` — MailCraft has not built it either
- ✅ Zoom (Window) `view.zoom` — amiga/readmui.c MUIA_Read_Zoom: smaller, normal, larger

### Navigation (5: ✅ 5 · 🟨 0 · ⬜ 0 · ➖ 0)

- ✅ Mail (Modules) `view.mail` — amiga/railmui.c, main.c show_module (Amiga-1)
- ✅ Calendar (Modules) `view.calendar` — amiga/railmui.c and pimmui.c: the module's view, the calendar (Day, Work Week, Week, Month), fed by amiga/pim_core.c on the calendar, contacts and tasks core (round 3); tests/pimuitest.c
- ✅ People (Modules) `view.people` — amiga/railmui.c and pimmui.c: the module's view, the contacts and their card, fed by amiga/pim_core.c on the calendar, contacts and tasks core (round 3); tests/pimuitest.c
- ✅ Tasks (Modules) `view.tasks` — amiga/railmui.c and pimmui.c: the module's view, the tasks in Outlook's groups, fed by amiga/pim_core.c on the calendar, contacts and tasks core (round 3); tests/pimuitest.c
- ✅ Notes (Modules) `view.notes` — amiga/pimwin.c pw_notes (round 4, Go > Notes, Amiga-5): the notes newest first, a new one, changed, deleted, through pim.h pim_notes / pim_note_save / pim_note_delete on core/tasks.c dn_note_new, dn_notes_list (kept in the Notes collection, notes.ics); a window rather than a fifth rail button, so the rail keeps fitting 480 lines. tests/pimuitest.c tasks. MailCraft keeps notes from .pst only.

### Message (32: ✅ 30 · 🟨 1 · ⬜ 0 · ➖ 1)

- ✅ Paste (Clipboard) `edit.paste` — amiga/composewin.c compose_event (the clipboard through clip.c)
- ✅ Cut (Clipboard) `edit.cut` — amiga/composewin.c compose_event (the clipboard through clip.c)
- ✅ Copy (Clipboard) `edit.copy` — amiga/composewin.c compose_event (the clipboard through clip.c)
- ✅ Format Painter (Clipboard) `edit.formatPainter` — amiga/composewin.c ID_C_PAINTER: the style at the cursor picked up, given to the next text selected with the mouse (editmui.c MUIA_View_Selected); HTML messages
- ✅ Font (Basic Text) `format.font` — Arial, Times New Roman, Courier New, Arial Narrow (drawn with QuillSans, QuillSerif, QuillMono, QuillSansC); amiga/composewin.c and rich.c (HTML messages): attributes per letter in etext.c (text_apply_style, one undo step), drawn by editmui.c (QuillSans/Serif/Mono at the size chosen, colours, highlights); sent as clean HTML with its text/plain alternative (rich_html, rich_plain); tests/uitest.c rich_text
- ✅ Font Size (Basic Text) `format.size` — 8 to 36 points, rows as tall as their tallest letters; amiga/composewin.c and rich.c (HTML messages): attributes per letter in etext.c (text_apply_style, one undo step), drawn by editmui.c (QuillSans/Serif/Mono at the size chosen, colours, highlights); sent as clean HTML with its text/plain alternative (rich_html, rich_plain); tests/uitest.c rich_text
- ✅ Bold (Basic Text) `format.bold` — amiga/composewin.c and rich.c (HTML messages): attributes per letter in etext.c (text_apply_style, one undo step), drawn by editmui.c (QuillSans/Serif/Mono at the size chosen, colours, highlights); sent as clean HTML with its text/plain alternative (rich_html, rich_plain); tests/uitest.c rich_text
- ✅ Italic (Basic Text) `format.italic` — amiga/composewin.c and rich.c (HTML messages): attributes per letter in etext.c (text_apply_style, one undo step), drawn by editmui.c (QuillSans/Serif/Mono at the size chosen, colours, highlights); sent as clean HTML with its text/plain alternative (rich_html, rich_plain); tests/uitest.c rich_text
- ✅ Underline (Basic Text) `format.underline` — amiga/composewin.c and rich.c (HTML messages): attributes per letter in etext.c (text_apply_style, one undo step), drawn by editmui.c (QuillSans/Serif/Mono at the size chosen, colours, highlights); sent as clean HTML with its text/plain alternative (rich_html, rich_plain); tests/uitest.c rich_text
- ✅ Bullets (Basic Text) `format.bullets` — HTML: the lines a <ul> list (TLine.para, a bullet drawn in the margin, Enter goes on, Enter on an empty item ends it); plain text: a bullet at the start; amiga/composewin.c and rich.c (HTML messages): attributes per letter in etext.c (text_apply_style, one undo step), drawn by editmui.c (QuillSans/Serif/Mono at the size chosen, colours, highlights); sent as clean HTML with its text/plain alternative (rich_html, rich_plain); tests/uitest.c rich_text
- ✅ Numbering (Basic Text) `format.numbering` — HTML: the lines an <ol> list, numbered as drawn and in the plain alternative; plain text: "1. " at the start; amiga/composewin.c and rich.c (HTML messages): attributes per letter in etext.c (text_apply_style, one undo step), drawn by editmui.c (QuillSans/Serif/Mono at the size chosen, colours, highlights); sent as clean HTML with its text/plain alternative (rich_html, rich_plain); tests/uitest.c rich_text
- ✅ Font Color (Basic Text) `format.color` — Outlook's ten standard colours, black, grey, white, Automatic (pens from ObtainBestPen); amiga/composewin.c and rich.c (HTML messages): attributes per letter in etext.c (text_apply_style, one undo step), drawn by editmui.c (QuillSans/Serif/Mono at the size chosen, colours, highlights); sent as clean HTML with its text/plain alternative (rich_html, rich_plain); tests/uitest.c rich_text
- ✅ Text Highlight Color (Basic Text) `format.highlight` — eight highlights and No Color (background-color); amiga/composewin.c and rich.c (HTML messages): attributes per letter in etext.c (text_apply_style, one undo step), drawn by editmui.c (QuillSans/Serif/Mono at the size chosen, colours, highlights); sent as clean HTML with its text/plain alternative (rich_html, rich_plain); tests/uitest.c rich_text
- ➖ Align Text (Basic Text) `format.align` — MailCraft has not built it either
- ✅ Clear All Formatting (Basic Text) `format.clear` — the selection's styles and lists taken off (pictures stay); amiga/composewin.c and rich.c (HTML messages): attributes per letter in etext.c (text_apply_style, one undo step), drawn by editmui.c (QuillSans/Serif/Mono at the size chosen, colours, highlights); sent as clean HTML with its text/plain alternative (rich_html, rich_plain); tests/uitest.c rich_text
- ✅ Address Book (Names) `people.addressBook` — amiga/composewin.c ID_C_ADDRBOOK: pimwin.c pw_address_book fills To, Cc and Bcc.
- ✅ Check Names (Names) `compose.checkNames` — amiga/composewin.c check_names: every address checked, names completed when only one person matches
- ✅ Attach File (Include) `compose.attach` — amiga/composewin.c attach_file (memory checked first)
- ✅ Remove Attachment (Include) `compose.removeAttachment` — amiga/composewin.c ID_C_REMOVEATT
- ✅ Attach Item (Include) `compose.attachItem` — amiga/composewin.c attach_item (a message as message/rfc822)
- ✅ Signature (Include) `compose.signature` — amiga/composewin.c ID_C_SIGLIST (the account's signature; dlg_signatures)
- ✅ Link (Include) `compose.link` — amiga/composewin.c ID_C_LINK (the address typed into the text)
- ✅ Follow Up (Tags) `compose.followUp` — amiga/composewin.c: Follow Up flags the sent copy; High and Low Importance (DnCompose.importance)
- ✅ High Importance (Tags) `compose.highImportance` — amiga/composewin.c: Follow Up flags the sent copy; High and Low Importance (DnCompose.importance)
- ✅ Low Importance (Tags) `compose.lowImportance` — amiga/composewin.c: Follow Up flags the sent copy; High and Low Importance (DnCompose.importance)
- ✅ Send (Send) `compose.send` — amiga/composewin.c send: dn_outbox_add, then SMTP for the account (proto_ui.c); offline it waits in the Outbox. Not yet tried against a server from the emulator
- ✅ Save Draft (Send) `compose.saveDraft` — amiga/composewin.c save_draft (dn_msg_replace locally; delete and dn_imap_append_later for a server's Drafts)
- ✅ Discard (Send) `compose.discard` — amiga/composewin.c ID_C_DISCARD (asks), close_one (Save / Don't Save / Cancel; quitting keeps every open message in Drafts)
- ✅ Close (Send) `compose.close` — amiga/composewin.c ID_C_DISCARD (asks), close_one (Save / Don't Save / Cancel; quitting keeps every open message in Drafts)
- ✅ Edit Message Fields (Send) `compose.set` — amiga/composewin.c: From (the accounts), To, Cc, Bcc, Subject; addresses completed as one types (pim_complete)
- 🟨 Pop Out (Window) `compose.popOut` — amiga/composewin.c: every message is written in a window of its own already, so there is nothing to pop out (the command is greyed)
- ✅ Open Draft (Send) `mail.editDraft` — amiga/main.c ID_OPENMSG on a draft: compose_open CM_DRAFT

### Insert (23: ✅ 7 · 🟨 0 · ⬜ 0 · ➖ 16)

- ✅ Item (Include) `compose.attachItem` — amiga/composewin.c attach_item (a message as message/rfc822)
- ✅ Business Card (Include) `insert.businessCard` — amiga/composewin.c business_card: your own card (the contact with the account's address, else the account's name and address) as a vCard 3.0 .vcf attachment (rich.c rich_card, core/vcard.c); tests/uitest.c rich_text
- ✅ Calendar (Include) `insert.calendar` — amiga/composewin.c free_times: your free times of the next seven days (working days, 09:00-17:00, around the calendar's busy events, pim_events) as text (rich.c rich_free_text); tests/uitest.c rich_text
- ➖ Table (Tables) `insert.table` — MailCraft has not built it either
- ✅ Pictures (Illustrations) `insert.picture` — amiga/composewin.c insert_picture: a PNG, JPEG, GIF or BMP put at the cursor (one letter standing for it, drawn as its name), sent inline as cid: in a multipart/related (core/compose.c); only pictures still in the text go. The picture itself is not drawn in the composer (no decoder in Dispatch yet)
- ➖ Shapes (Illustrations) `insert.shape` — MailCraft leaves it out too: it needs a drawing model and a library of shapes; none is planned for the composer
- ➖ Icons (Illustrations) `insert.icon` — MailCraft leaves it out too: it needs a library of icons, and no vendor's may be used
- ➖ 3D Models (Illustrations) `insert.models3d` — MailCraft leaves it out too: it needs a 3D model viewer and a library of models, and no vendor's may be used
- ➖ Diagram (Illustrations) `insert.diagram` — MailCraft leaves it out too: it needs a drawing model for diagrams; none is planned for the composer
- ➖ Chart (Illustrations) `insert.chart` — MailCraft leaves it out too: it needs a drawing model for charts; none is planned for the composer
- ➖ Screenshot (Illustrations) `insert.screenshot` — MailCraft leaves it out too: it needs a screen-capture permission from the system; a picture can be inserted instead
- ✅ Link (Links) `compose.link` — amiga/composewin.c ID_C_LINK (the address typed into the text)
- ➖ Bookmark (Links) `insert.bookmark` — MailCraft has not built it either
- ➖ Text Box (Text) `insert.textBox` — MailCraft leaves it out too: it needs a drawing model for floating boxes; the composer holds text in a flow
- ➖ Saved Text (Text) `insert.quickParts` — MailCraft has not built it either
- ➖ Text Effects (Text) `insert.textEffects` — MailCraft leaves it out too: it needs a drawing model for styled text; no vendor's effects may be used
- ➖ Drop Cap (Text) `insert.dropCap` — MailCraft leaves it out too: it needs a drawing model for text laid round a letter; the composer holds text in a flow
- ✅ Date & Time (Text) `insert.dateTime` — amiga/composewin.c ID_C_DATETIME
- ➖ Object (Text) `insert.object` — MailCraft leaves it out too: it embeds another program's document, which needs that program's components
- ✅ Symbol (Symbols) `insert.symbol` — amiga/composewin.c ID_C_SYMBOLLIST (16 Latin-1 characters)
- ➖ Equation (Symbols) `insert.equation` — MailCraft has not built it either
- ➖ Horizontal Line (Symbols) `insert.rule` — MailCraft has not built it either
- ➖ Emoji (Symbols) `insert.emoji` — MailCraft has not built it either

### Options (12: ✅ 5 · 🟨 0 · ⬜ 0 · ➖ 7)

- ➖ Themes (Themes) `options.theme` — MailCraft has not built it either
- ➖ Page Color (Themes) `options.pageColor` — MailCraft has not built it either
- ✅ Bcc (Show Fields) `compose.set` — amiga/composewin.c show_fields (ID_C_BCC, ID_C_FROM)
- ✅ From (Show Fields) `compose.set` — amiga/composewin.c show_fields (ID_C_BCC, ID_C_FROM)
- ➖ Encrypt (Encrypt) `compose.encrypt` — MailCraft has not built it either
- ➖ Sign (Encrypt) `compose.sign` — MailCraft has not built it either
- ➖ Use Voting Buttons (Tracking) `compose.voting` — MailCraft has not built it either
- ➖ Request a Delivery Receipt (Tracking) `compose.deliveryReceipt` — MailCraft has not built it either
- ✅ Request a Read Receipt (Tracking) `compose.readReceipt` — amiga/composewin.c ID_C_RECEIPT (DnCompose.read_receipt)
- ➖ Save Sent Item To (More Options) `compose.saveSentTo` — MailCraft has not built it either
- ✅ Delay Delivery (More Options) `compose.delay` — amiga/composewin.c ID_C_DELAY (X-Dispatch-Send-After); core/smtp.c: the Outbox holds the message until then (DnSmtpOpts.now) and takes the field out of what is sent; amiga/main.c sync_timer sends it when its time comes (dn_outbox_released, every half minute); tests/test_mail2.c delay_delivery
- ✅ Direct Replies To (More Options) `compose.replyTo` — amiga/composewin.c ID_C_REPLYTO (DnCompose.reply_to)

### Format Text (8: ✅ 5 · 🟨 0 · ⬜ 0 · ➖ 3)

- ✅ HTML (Format) `compose.formatHtml` — amiga/composewin.c set_format: new mail is HTML (unless the store's compose.format is plain), replies take the original's format, drafts come back with their formatting (rich_from_doc); to plain text asks first and drops the formatting; amiga/composewin.c and rich.c (HTML messages): attributes per letter in etext.c (text_apply_style, one undo step), drawn by editmui.c (QuillSans/Serif/Mono at the size chosen, colours, highlights); sent as clean HTML with its text/plain alternative (rich_html, rich_plain); tests/uitest.c rich_text
- ✅ Plain Text (Format) `compose.formatPlain` — amiga/composewin.c: plain text, sent format=flowed (File > Options)
- ➖ Rich Text (Format) `compose.formatRich` — MailCraft has not built it either
- ➖ Line Spacing (Paragraph) `format.lineSpacing` — MailCraft has not built it either
- ✅ Indent (Paragraph) `format.indent` — amiga/composewin.c ID_C_INDENT (text_indent)
- ➖ Styles (Styles) `format.styles` — MailCraft has not built it either
- ✅ Find (Editing) `edit.find` — amiga/composewin.c ID_C_FIND, ID_C_REPLACE (one or all)
- ✅ Replace (Editing) `edit.replace` — amiga/composewin.c ID_C_FIND, ID_C_REPLACE (one or all)

### Review (6: ✅ 1 · 🟨 0 · ⬜ 0 · ➖ 5)

- ➖ Spelling & Grammar (Proofing) `review.spelling` — MailCraft has not built it either
- ➖ Thesaurus (Proofing) `review.thesaurus` — MailCraft has not built it either
- ✅ Word Count (Proofing) `review.wordCount` — amiga/composewin.c ID_C_WORDCOUNT (words, characters with and without spaces, paragraphs, lines)
- ➖ Check Accessibility (Accessibility) `review.accessibility` — MailCraft has not built it either
- ➖ Translate (Language) `review.translate` — it needs an online translation service
- ➖ Language (Language) `review.language` — MailCraft has not built it either

### Attachments (7: ✅ 4 · 🟨 0 · ⬜ 0 · ➖ 3)

- ✅ Open (Actions) `mail.openAttachment` — amiga/mailcmd.c mc_save_attachments open: written to T: and shown by MultiView (datatypes); programs and scripts are only saved
- ✅ Save As (Actions) `mail.saveAttachment` — amiga/mailcmd.c mc_save_attachments; the reading pane's attachment chips (Open, Save As, Save All)
- ✅ Save All Attachments (Actions) `mail.saveAllAttachments` — amiga/mailcmd.c mc_save_attachments; the reading pane's attachment chips (Open, Save As, Save All)
- ✅ Remove Attachment (Actions) `mail.removeAttachment` — amiga/mailcmd.c mc_remove_attachment (the attachment chip's menu, Project menu, ID_REMOVE_ATTACH; asks first): core/mailtools.c dn_mime_remove_part takes the part out with its delimiter, the rest byte for byte; dn_msg_replace, or for a server's folder the new message appended and the old deleted through the journal; tests/test_mail2.c remove_attachment
- ➖ Quick Print (Actions) `mail.printAttachment` — printing to printers is left out on purpose
- ➖ Select All (Selection) `mail.selectAllAttachments` — MailCraft has not built it either
- ➖ Copy (Selection) `mail.copyAttachment` — MailCraft has not built it either

### Calendar (26: ✅ 20 · 🟨 1 · ⬜ 0 · ➖ 5)

- ✅ New Appointment (New) `calendar.new` — amiga/pimcmd.c new_event: the appointment window (pimwin.c pw_event: subject, location, start and end, all day, time zone, recurrence, show as, reminder, categories, importance, private, notes) at the day and time selected, then pim.h pim_event_save; tests/pimuitest.c appointments. Tried in FS-UAE (AROS, Zune).
- ✅ New Meeting (New) `calendar.newMeeting` — pimwin.c pw_event with Attendees (typed, or from the Address Book) and Send: pim_event_mail(PIM_MAIL_INVITE) builds the REQUEST, pim_mail_send puts it in the Outbox; tests/pimuitest.c organizing. Tried in FS-UAE (AROS, Zune).
- ✅ New All Day Event (New) `calendar.new` — pimcmd.c new_event(allday): pw_event with All day event ticked (DATE values, shown as free); tests/pimuitest.c appointments.
- ✅ New Recurring Appointment (New) `calendar.new` — pimcmd.c new_event(recurring): the Recurrence dialog first (pimwin.c pw_recurrence: daily, every weekday, weekly on chosen days, monthly by day or by weekday, yearly, every n; no end, n times or until a day) then the window; tests/pimuitest.c recurring. Tried in FS-UAE (AROS, Zune).
- ✅ Today (Go To) `view.today` — amiga/pimmui.c draws the core's layouts placed by amiga/calview.c (cv_days: hours, all-day band, overlapping events side by side, the time now; cv_month: bars, "n more"), clicks hit-tested (cv_hit); main.c moves the day and view; tests/pimuitest.c appointments, month_geometry. Tried in FS-UAE (AROS, Zune).
- ✅ Next 7 Days (Go To) `view.next7Days` — amiga/pimmui.c draws the core's layouts placed by amiga/calview.c (cv_days: hours, all-day band, overlapping events side by side, the time now; cv_month: bars, "n more"), clicks hit-tested (cv_hit); main.c moves the day and view; tests/pimuitest.c appointments, month_geometry. Tried in FS-UAE (AROS, Zune).
- ✅ Back (Go To) `view.previous` — amiga/pimmui.c draws the core's layouts placed by amiga/calview.c (cv_days: hours, all-day band, overlapping events side by side, the time now; cv_month: bars, "n more"), clicks hit-tested (cv_hit); main.c moves the day and view; tests/pimuitest.c appointments, month_geometry. Tried in FS-UAE (AROS, Zune).
- ✅ Forward (Go To) `view.next` — amiga/pimmui.c draws the core's layouts placed by amiga/calview.c (cv_days: hours, all-day band, overlapping events side by side, the time now; cv_month: bars, "n more"), clicks hit-tested (cv_hit); main.c moves the day and view; tests/pimuitest.c appointments, month_geometry. Tried in FS-UAE (AROS, Zune).
- ✅ Go to Date (Go To) `view.goToDate` — amiga/pimmui.c draws the core's layouts placed by amiga/calview.c (cv_days: hours, all-day band, overlapping events side by side, the time now; cv_month: bars, "n more"), clicks hit-tested (cv_hit); main.c moves the day and view; tests/pimuitest.c appointments, month_geometry. Tried in FS-UAE (AROS, Zune).
- ✅ Day (Arrange) `view.day` — amiga/pimmui.c draws the core's layouts placed by amiga/calview.c (cv_days: hours, all-day band, overlapping events side by side, the time now; cv_month: bars, "n more"), clicks hit-tested (cv_hit); main.c moves the day and view; tests/pimuitest.c appointments, month_geometry. Tried in FS-UAE (AROS, Zune).
- ✅ Work Week (Arrange) `view.workWeek` — amiga/pimmui.c draws the core's layouts placed by amiga/calview.c (cv_days: hours, all-day band, overlapping events side by side, the time now; cv_month: bars, "n more"), clicks hit-tested (cv_hit); main.c moves the day and view; tests/pimuitest.c appointments, month_geometry. Tried in FS-UAE (AROS, Zune).
- ✅ Week (Arrange) `view.week` — amiga/pimmui.c draws the core's layouts placed by amiga/calview.c (cv_days: hours, all-day band, overlapping events side by side, the time now; cv_month: bars, "n more"), clicks hit-tested (cv_hit); main.c moves the day and view; tests/pimuitest.c appointments, month_geometry. Tried in FS-UAE (AROS, Zune).
- ✅ Month (Arrange) `view.month` — amiga/pimmui.c draws the core's layouts placed by amiga/calview.c (cv_days: hours, all-day band, overlapping events side by side, the time now; cv_month: bars, "n more"), clicks hit-tested (cv_hit); main.c moves the day and view; tests/pimuitest.c appointments, month_geometry. Tried in FS-UAE (AROS, Zune).
- ➖ Schedule View (Arrange) `view.schedule` — MailCraft has not built it either
- ✅ Add Calendar (Manage Calendars) `calendar.addCalendar` — pimcmd.c ID_CAL_ADD (and Show Calendar's Add): pim_calendar_add with a colour of its own; tests/pimuitest.c calendars.
- ✅ Delete Calendar (Manage Calendars) `calendar.removeCalendar` — pimcmd.c ID_CAL_REMOVE: pim_calendar_remove (the last calendar of events stays); tests/pimuitest.c calendars.
- ✅ Open Calendar (Manage Calendars) `calendar.openShared` — pimcmd.c import_file: an .ics opened as a read-only calendar (pim_calendar_open) or imported into mine (pim_calendar_import, by UID and SEQUENCE); tests/pimuitest.c calendars.
- 🟨 Internet Calendars (Manage Calendars) `calendar.subscribe` — pimcmd.c subscribe: an https:// (or webcal://) address (pim_url_split refuses others), fetched with core/http.c over the Amiga network layer after asking, kept read-only with its address (Refresh Calendar fetches it again: pim_calendar_refresh); tests/pimuitest.c calendars. (Round 4) A server's calendars come through CalDAV instead (core/dav.c, 2.6). (Round 4) HTTPS from the Amiga works in FS-UAE (CalDAV synced through it, 2.6); a subscribed web calendar itself not fetched there yet (it needs a public address).
- ✅ Show Calendar (Manage Calendars) `calendar.showCalendar` — pimwin.c pw_calendars: each calendar shown or hidden (pim_calendar_show), added, deleted; tests/pimuitest.c calendars.
- ➖ Calendar Groups (Manage Calendars) `calendar.groups` — MailCraft has not built it either
- ✅ Overlay Mode (Manage Calendars) `view.overlay` — pimmui.c: the visible calendars drawn over one another, or side by side (up to three, each with its name) with Overlay Mode off (MUIA_Pim_Overlay; pim_events_cal).
- ✅ Email Calendar (Share) `calendar.email` — pimcmd.c ID_CAL_EMAIL: the next 7 or 30 days or the whole calendar (pim_calendar_export with a range) attached as Calendar.ics to a new message (composewin.c compose_open_with); tests/pimuitest.c calendars.
- ➖ Share Calendar (Share) `calendar.share` — MailCraft has not built it either
- ➖ Publish Online (Share) `calendar.publish` — MailCraft has not built it either
- ➖ Calendar Permissions (Share) `calendar.permissions` — MailCraft has not built it either
- ✅ Search Calendar (Find) `calendar.search` — pimcmd.c ID_CAL_SEARCH: pim_calendar_search (dn_cal_search), the appointments found listed, the one opened shown and selected; tests/pimuitest.c appointments.

### Appointment (20: ✅ 20 · 🟨 0 · ⬜ 0 · ➖ 0)

- ✅ Open (Actions) `calendar.select` — pimcmd.c ID_APPT_OPEN (a double click, Return): the occurrence or the series (asked), in pimwin.c pw_event; pim_event_get. tests/pimuitest.c recurring. Tried in FS-UAE (AROS, Zune).
- ✅ Edit (Actions) `calendar.edit` — pimcmd.c ID_APPT_EDIT (Edit Series): the whole series; pim_event_save changes it (an occurrence opened alone becomes an exception: dn_cal_change_occurrence). tests/pimuitest.c recurring.
- ✅ Move (Actions) `calendar.move` — pimcmd.c ID_APPT_MOVE: a new day and time, as long as before (pim_event_move; the occurrence only for one of a series; an update offered to those invited). tests/pimuitest.c appointments.
- ✅ Delete (Actions) `calendar.delete` — pimcmd.c ID_APPT_DELETE: the appointment or (asked) the series; a meeting I organize offers the cancellation, someone else's the decline. pim_event_remove. tests/pimuitest.c appointments. Tried in FS-UAE (AROS, Zune).
- ✅ Delete Occurrence (Actions) `calendar.delete` — pimcmd.c ID_APPT_DELOCC: pim_event_remove(occurrence) (an EXDATE, its exception gone too). tests/pimuitest.c recurring. Tried in FS-UAE (AROS, Zune).
- ✅ Forward (Actions) `calendar.forward` — pimcmd.c ID_APPT_FORWARD: pim_event_mail(PIM_MAIL_FORWARD), the event and its exceptions as an .ics attachment in a new message. tests/pimuitest.c organizing.
- ✅ Save as iCalendar (Actions) `file.exportCalendar` — pimcmd.c ID_APPT_SAVEICS: pim_event_ics to a file. tests/pimuitest.c appointments.
- ✅ Copy to My Calendar (Actions) `calendar.copy` — pimcmd.c ID_APPT_COPY: pim_event_copy (a new UID) into a calendar of mine chosen; from a read-only (opened, subscribed) calendar. tests/pimuitest.c calendars.
- ✅ Find a Time (Show) `calendar.freeBusy` — pimwin.c pw_find_time: pim_find_time over my calendar and the attendees' free/busy known from VFREEBUSY files (kept in freebusy.ics), workdays 8:00-18:00 in half hours, the meeting itself left out. tests/pimuitest.c organizing. Tried in FS-UAE (AROS, Zune).
- ✅ Tracking (Show) `calendar.tracking` — pimwin.c pw_tracking: the organizer and each attendee with their role and answer (pim_event_attendees; REPLY mail noted by pim_invite_apply when shown). tests/pimuitest.c organizing.
- ✅ Invite Attendees (Attendees) `calendar.edit` — pimcmd.c ID_APPT_INVITE and the window's Send: pim_event_mail(PIM_MAIL_INVITE) (ORGANIZER me, RSVP, SEQUENCE up for an update) into the Outbox. tests/pimuitest.c organizing. Tried in FS-UAE (AROS, Zune).
- ✅ Cancel Meeting (Attendees) `calendar.delete` — pimcmd.c ID_APPT_CANCELMEET: pim_event_mail(PIM_MAIL_CANCEL) (STATUS:CANCELLED, SEQUENCE up) to everyone invited, then the meeting deleted. tests/pimuitest.c organizing.
- ✅ Contact Attendees (Attendees) `calendar.contactAttendees` — pimcmd.c ID_APPT_CONTACT: a new message to the attendees (pim_event_mail(PIM_MAIL_CONTACT)). tests/pimuitest.c organizing.
- ✅ Show As (Options) `calendar.showAs` — Appointment > Show As (Free, Tentative, Busy, Out of Office, Working Elsewhere) and the window's Show as; tentative ones drawn hatched. tests/pimuitest.c appointments. Tried in FS-UAE (AROS, Zune).
- ✅ Reminder (Options) `calendar.reminder` — Appointment > Reminder (none, 5 minutes to a day) and the window's (0 minutes to a week); the Reminders window. tests/pimuitest.c reminders.
- ✅ Recurrence (Options) `calendar.edit` — pimcmd.c ID_APPT_RECUR and the window's Recurrence: pimwin.c pw_recurrence (rules it can't show kept, or replaced when asked); pim_recur_text says it in words. tests/pimuitest.c recurring. Tried in FS-UAE (AROS, Zune).
- ✅ Time Zones (Options) `calendar.timeZones` — pimwin.c pw_zone: every built-in zone, found as one types; the times kept in that zone (DnCalTime zoned); pim_zone_time/pim_zone_split. tests/pimuitest.c appointments.
- ✅ Categorize (Tags) `calendar.categorize` — pimcmd.c ID_APPT_CATEGORIZE: pimwin.c pw_categories (the store's colour categories). tests/pimuitest.c appointments.
- ✅ Private (Tags) `calendar.private` — pimcmd.c ID_APPT_PRIVATE: CLASS:PRIVATE, drawn with a lock mark. tests/pimuitest.c appointments.
- ✅ High Importance (Tags) `calendar.importance` — pimcmd.c ID_APPT_HIGH: PRIORITY from DN_IMP_HIGH. tests/pimuitest.c appointments.

### Meeting (5: ✅ 5 · 🟨 0 · ⬜ 0 · ➖ 0)

- ✅ Accept (Respond) `calendar.respond` — pimcmd.c: from the reading pane's invitation bar (readmui.c MUIA_Read_Invite), the Meeting tab, the menus: pim_invite_respond_ex (REPLY through the Outbox, the meeting in the calendar) or for one in the calendar pim_event_respond. tests/pimuitest.c invitations. Tried in FS-UAE (AROS, Zune).
- ✅ Tentative (Respond) `calendar.respond` — As Accept, PARTSTAT=TENTATIVE (shown hatched). tests/pimuitest.c invitations.
- ✅ Decline (Respond) `calendar.respond` — As Accept, PARTSTAT=DECLINED; the meeting taken out of the calendar. tests/pimuitest.c invitations.
- ✅ Propose New Time (Respond) `calendar.propose` — pimcmd.c ID_MEET_PROPOSE: a new day and time and a note; METHOD:COUNTER with a tentative answer. tests/pimuitest.c invitations.
- ✅ Respond with Email (Respond) `calendar.respondEmail` — pimcmd.c ID_MEET_EMAIL: a message to the organizer (pim_event_mail(PIM_MAIL_ORGANIZER)), or a reply to the invitation. tests/pimuitest.c invitations.

### People (18: ✅ 12 · 🟨 0 · ⬜ 0 · ➖ 6)

- ✅ New Contact (New) `people.new` — pimcmd.c ID_NEWCONTACT: the contact window (pimwin.c pw_contact: name, company, job title, three addresses, four phones, address, web page, birthday, categories, notes, favourite) and pim_contact_save; tests/pimuitest.c contacts. Tried in FS-UAE (AROS, Zune).
- ✅ New Contact Group (New) `people.newGroup` — pimcmd.c ID_PPL_NEWGROUP: pw_contact for a group (name, members typed or from the Address Book: contacts kept by UID, others by address), pim_contact_save; tests/pimuitest.c contacts.
- ✅ Delete (Delete) `people.delete` — pimcmd.c ID_PPL_DELETE (also Del in the view): pim_contact_delete. tests/pimuitest.c contacts.
- ✅ Email (Communicate) `people.email` — pimcmd.c ID_PPL_EMAIL: a new message to the contact (a group expanded: pim_contact_addresses). tests/pimuitest.c contacts.
- ✅ Meeting (Communicate) `people.meeting` — pimcmd.c ID_PPL_MEETING: the meeting window with the contact (or group) invited.
- ✅ People (Current View) `view.people` — amiga/pimmui.c People: favourites first, then by File As, each with its picture letter, address and company; the selected one's card at the right; a double click edits. Tried in FS-UAE (AROS, Zune).
- ➖ Business Card (Current View) `people.viewCards` — MailCraft has not built it either
- ➖ List (Current View) `people.viewList` — MailCraft has not built it either
- ✅ Edit Contact (Actions) `people.edit` — pimcmd.c ID_PPL_EDIT (a double click): pw_contact, pim_contact_save. tests/pimuitest.c contacts. Tried in FS-UAE (AROS, Zune).
- ✅ Add to Favorites (Actions) `people.favorite` — pimcmd.c ID_PPL_FAVORITE: pim_contact_favorite; favourites listed first. tests/pimuitest.c contacts.
- ✅ Forward Contact (Actions) `people.forward` — pimcmd.c ID_PPL_FORWARD: pim_contact_vcard (vCard 3.0) attached to a new message. tests/pimuitest.c contacts.
- ➖ Link Contacts (Actions) `people.link` — MailCraft has not built it either
- ✅ Merge Duplicates (Actions) `people.merge` — pimcmd.c merge: each pair (pim_duplicates: an address or name in common) asked about, pim_contact_merge. tests/pimuitest.c contacts. Tried in FS-UAE (AROS, Zune).
- ➖ Mail Merge (Actions) `people.mailMerge` — MailCraft has not built it either
- ✅ Categorize (Tags) `people.categorize` — pimcmd.c ID_PPL_CATEGORIZE: pw_categories into the contact's CATEGORIES. tests/pimuitest.c contacts.
- ➖ Follow Up (Tags) `people.followUp` — MailCraft leaves it out too: contacts are read-only from the server (Contacts.Read), so the flag would stay on this computer
- ➖ Private (Tags) `people.private` — MailCraft leaves it out too: contacts are read-only from the server (Contacts.Read), so the mark would stay on this computer
- ✅ Search People (Find) `people.search` — pimcmd.c ID_PPL_SEARCH/ID_SEARCHPEOPLE: the words asked for filter the People view (MUIA_Pim_Filter, pim_contacts); tests/pimuitest.c contacts.

### Tasks (19: ✅ 17 · 🟨 0 · ⬜ 0 · ➖ 2)

- ✅ New Task (New) `tasks.new` — pimcmd.c ID_NEWTASK: the task window (pimwin.c pw_task: subject, start and due dates, status, % complete, priority, reminder, recurrence, categories, notes) and pim_task_save; tests/pimuitest.c tasks. Tried in FS-UAE (AROS, Zune).
- ✅ Delete (Delete) `tasks.delete` — pimcmd.c ID_TASK_DELETE: pim_task_delete (a flagged message's flag cleared). tests/pimuitest.c tasks.
- ✅ Mark Complete (Manage Task) `tasks.complete` — pimcmd.c ID_TASK_COMPLETE and the box in the view: pim_task_done (a recurring one moves to its next date; the message's flag completed). tests/pimuitest.c tasks. Tried in FS-UAE (AROS, Zune).
- ✅ Remove from List (Manage Task) `tasks.delete` — pimcmd.c ID_TASK_REMOVE: the task gone, its message's flag cleared.
- ✅ Edit Task (Manage Task) `tasks.edit` — pimcmd.c ID_TASK_EDIT (a double click): pw_task, pim_task_save. tests/pimuitest.c tasks. Tried in FS-UAE (AROS, Zune).
- ➖ Assign Task (Manage Task) `tasks.assign` — MailCraft has not built it either
- ✅ Send Status Report (Manage Task) `tasks.statusReport` — pimcmd.c ID_TASK_REPORT: pim_task_report (subject, dates, status, % complete, priority, notes in the user's language) in a new message. tests/pimuitest.c tasks.
- ✅ Recurrence (Manage Task) `tasks.recurrence` — pimcmd.c ID_TASK_RECUR and the task window: pw_recurrence; completing moves it on. tests/pimuitest.c tasks.
- ✅ Today (Follow Up) `tasks.edit` — pimcmd.c ID_TASK_TODAY: pim_task_follow(DN_FOLLOW_TODAY). tests/pimuitest.c tasks.
- ✅ Tomorrow (Follow Up) `tasks.edit` — pimcmd.c ID_TASK_TOMORROW: pim_task_follow. tests/pimuitest.c tasks.
- ✅ This Week (Follow Up) `tasks.edit` — pimcmd.c ID_TASK_THISWEEK: pim_task_follow.
- ✅ Next Week (Follow Up) `tasks.edit` — pimcmd.c ID_TASK_NEXTWEEK: pim_task_follow.
- ✅ No Date (Follow Up) `tasks.edit` — pimcmd.c ID_TASK_NODATE: pim_task_follow. tests/pimuitest.c tasks.
- ✅ Custom (Follow Up) `tasks.edit` — pimcmd.c ID_TASK_CUSTOM: a day asked, pim_task_follow(DN_FOLLOW_CUSTOM). tests/pimuitest.c tasks.
- ✅ Filter Tasks (Current View) `view.taskFilter` — amiga/pimmui.c Tasks: Active, All, Completed, Due Today, Overdue, in Outlook's groups (Overdue, Today, Tomorrow, This Week ...), due dates, importance, recurring and message marks. Tried in FS-UAE (AROS, Zune).
- ✅ Categorize (Tags) `tasks.categorize` — pimcmd.c ID_TASK_CATEGORIZE: pw_categories. tests/pimuitest.c tasks.
- ➖ Private (Tags) `tasks.private` — MailCraft leaves it out too: Microsoft To Do has no private tasks
- ✅ High Importance (Tags) `tasks.edit` — pimcmd.c ID_TASK_HIGH (a toggle): pim_task_save. tests/pimuitest.c tasks.
- ✅ Low Importance (Tags) `tasks.edit` — pimcmd.c ID_TASK_LOW (a toggle): pim_task_save.

### Help (5: ✅ 2 · 🟨 0 · ⬜ 0 · ➖ 3)

- ✅ Help (Help) `help.help` — amiga/main.c ID_HELP: the README in MultiView
- ➖ Contact Support (Help) `help.support` — it opens a web page of the vendor; Dispatch has no network features beyond mail
- ➖ Feedback (Help) `help.feedback` — it sends to a web service; issues go to GitHub instead (README)
- ➖ Show Training (Help) `help.training` — online training videos: a web service
- ✅ What's New (Help) `help.whatsNew` — amiga/dialogs.c dlg_whats_new (round 4): the README's newest round (its notes, Markdown's marks taken out) in a window of its own, a list of lines where Zune has no Floattext; Help still opens the whole README in MultiView.

## 2. Beyond the ribbon

Same marks. MailCraft's side comes from its README, ROADMAP.md, docs/file-format-parity.md, docs/ui-parity.md, docs/calendar-parity.md and docs/gaps.md, and its crates (mime, mime-model, charset, html, ical, vcard, model, proto, net, engine). Dispatch's side cites the core function and the test that shows it (tests/test_*.c, run by tools/test.sh).

### 2.1 Reading mail: formats and parsing

- ✅ **RFC 5322 header fields** — core/header.c `dn_fields_parse`: folded lines, obsolete "Name :" spacing, garbage before the first field, a body without the blank line, a leading mbox From line; bounded at 2,000 fields. tests/test_header.c `fields`.
- ✅ **RFC 2047 encoded words** — `dn_words_decode`: Q and B, whitespace between words dropped, a character split across two words of one charset joined, RFC 2231 language suffixes, raw 8-bit text as UTF-8 or Windows-1252, encoded words inside words (as MailCraft accepts). tests `encoded_words`.
- ✅ **Address lists** — `dn_addr_parse`: quoted names with escapes, comments as names, groups, obsolete routes, encoded names, bare local parts, broken angle brackets; bounded. tests `addresses`.
- ✅ **Message-ID lists** — `dn_ids_parse` (References, In-Reply-To; bare ids when there are no brackets; repeats dropped). tests `message_ids`.
- ✅ **Parameters with RFC 2231** — `dn_params_parse`: continuations out of order, charset and language, Outlook's encoded words in quoted names. tests `parameters`.
- ✅ **Dates** — core/datetime.c `dn_date_parse`: RFC 5322, obsolete zones (EST, CET ...), military letters as +0000, two- and three-digit years, no seconds, asctime, "18-Nov-2026"; ISO 8601 both ways. tests `dates`.
- ✅ **MIME structure** — core/mime.c `dn_mime_parse`: multipart of every kind, nested messages, digests (message/rfc822 by default), boundaries missing or unclosed, the body chosen as RFC 2046 has it (the last alternative, related's root, signed content), bounded at 24 levels and 1,000 parts. tests/test_mime.c `mime_tree`, `mime_simple_and_broken`, `mime_limits`.
- ✅ **Transfer encodings** — core/transfer.c: base64 (lenient: junk skipped, joined parts), quoted-printable (soft breaks, transport padding, bad escapes kept), uuencode. tests `base64`, `quoted_printable`, `uuencode`.
- 🟨 **Character sets** — core/charset.c with tables made by tools/mkcharsets.py: UTF-8, UTF-16 (BOM), UTF-7, ISO-8859-1..16 (Latin-1 as Windows-1252, as WHATWG and MailCraft read it), Windows-1250..1258, KOI8-R/U, IBM 437/850/852/866, Mac Roman, Windows-874, Shift_JIS (Windows-932), EUC-JP, ISO-2022-JP, GBK/GB2312, Big5 (Windows-950), EUC-KR (UHC); labelled us-ascii that is UTF-8 read as UTF-8. GB18030's four-byte forms (round 4: core/gb18030.c made by tools/mkgb18030.py from Python's codec; tests/test_charset.c gb18030_four_bytes). Missing: JIS X 0212 (shown as U+FFFD), Big5-HKSCS extensions, the rest of WHATWG's list (MailCraft has all of it). tests/test_charset.c (27 samples checked against Python's codecs).
- ✅ **UTF-8 shown in Latin-1** — `dn_utf8_to_latin1`: Latin-1 as it is, stand-ins for quotes, dashes, the euro, ligatures, accented letters Latin-1 lacks (with the nearest Latin-1 letter: U+1EBF as e-circumflex), Cyrillic and Greek spelled out, zero-width characters dropped. tests `latin1_standins`.
- 🟨 **HTML mail shown safely** — core/html.c `dn_html_parse`: paragraphs, headings, lists (numbered from start/value), quotes, preformatted text, rules, pictures, tables (cells with row, column, span, background; nesting recorded); bold, italic, underline, strike, monospace, super/subscript, small/big, colours, backgrounds, links; entities (HTML5's numeric rules); hidden text dropped (display:none, visibility, font-size 0-2px, max-height 0 with overflow hidden, opacity 0, mso-hide, hidden); scripts, styles, frames, objects, forms dropped; javascript:/data: links not links; remote pictures counted, never fetched, tracking pixels without a block; bounded (2 MB, 20,000 blocks, 256 levels). tests/test_html.c. (Round 4) `<style>` sheets are read for their simple rules (tag, .class, #id and those joined; comma lists), applied before an element's own style attribute: tests/test_html.c html_style_sheets. Missing against MailCraft: descendant, child and attribute selectors, pseudo-classes, @media, background pictures, inline-block layout, bidi.
- ✅ **Plain text bodies** — `dn_text_doc` (quote depth from ">", web and mail addresses as links) and format=flowed reading (core/flowed.c `dn_flowed_decode`, delsp). tests `text_docs`, `flowed`.
- ✅ **Attachments** — `dn_mime_attachments`: nested messages as one, cid pictures marked inline, signatures and the other alternatives left out; `dn_part_filename` gives names safe on Amiga file systems (no ':' devices, paths or wildcards). tests `mime_tree`, `mime_signed_and_names`.
- ✅ **A message's list entry** — core/summary.c `dn_summarize`: sender, recipients, subject, date, Message-ID/In-Reply-To/References hashes, importance (Importance, X-Priority, Priority, X-MSMail-Priority), read-receipt requests, attachment/HTML/signed/encrypted marks, a 120-byte preview. tests/test_store.c `summaries`.
- ✅ **TNEF (winmail.dat)** — core/tnef.c (round 4): the files inside Outlook's winmail.dat (attAttachTitle, or the long name among the attachment's MAPI properties, and attAttachData; checksums checked, bounded, fuzzed), listed in the reading pane in its place, opened and saved like any attachment (amiga/main.c dp_att_bytes); names made safe (dn_part_filename_of). tests/test_tnef.c. MailCraft reads TNEF inside .pst only.
- 🟨 **S/MIME and OpenPGP signatures checked** — (round 4) S/MIME: core/smime.c checks a multipart/signed message's application/pkcs7-signature against the part it signs with Folio's core/pki.c (RSA, ECDSA, X.509, CMS; copied in), and the reading pane says whether the signature is good, the message changed after signing, or it couldn't be checked; offline (no revocation lists), and with no store of authorities yet a certificate is "one Dispatch can't vouch for". tests/test_smime.c (a message signed by openssl at test time, then changed), the fuzzer. Missing: OpenPGP (only named), trusted authorities, encrypted mail.
- ➖ **Opening encrypted mail, signing and encrypting** — MailCraft hasn't built it either (#30).
- ✅ **Fuzzed** — tests/fuzz.c runs every reader above on mutated messages under ASan/UBSan with a 2-second work bound per input (13,000 inputs in phase 1, seeds 1 and 101: nothing found).

### 2.2 The mailbox on disk

- ✅ **Local store** — core/store.c: per folder one data file and one compact index read in one go; marks changed in place; store.txt for accounts, folders, categories, rules and settings; designed for 10,000s of messages on a 68040 (CLAUDE.md "The store"). tests/test_store.c `store_basics`, `store_categories_and_many` (2,000 messages).
- ✅ **Never losing mail** — the data file is written before the index; a cut index, data not yet indexed, a missing or damaged index (rebuilt from the data file), a half-written message, store.txt lost while being written: all repaired at load. tests `store_recovery`.
- ✅ **Compacting** — `dn_folder_compact` (current marks written into the data file's record headers, so a rebuild keeps them).
- ✅ **.eml in and out** — core/mbox.c `dn_eml_import`, `dn_eml_export`. tests/test_mbox.c.
- ✅ **.mbox in and out** — `dn_mbox_import` (a line at a time: any size; mboxo and mboxrd; CRLF or LF; From-line times), `dn_mbox_export` (mboxrd). tests/test_mbox.c.
- ✅ **A folder tree of mbox files at once** — amiga/mailcmd.c mc_import (File > Import a Folder of Mailboxes): every mailbox of a drawer as a folder, and (round 4) its drawers as folders with theirs inside (Thunderbird's Name.sbd drawers too), 8 levels; DispatchConvert IMPORT from the Shell (amiga/convert.c, checked by tools/test.sh). MailCraft `file.importFolderTree`.
- ➖ **.pst import** — MailCraft crates/pst (mail, contacts, calendar, tasks, notes, journal); left out here (see File > Import a .pst File): export to .mbox/.eml from Outlook instead.
- ➖ **.msg, .ost, .olm, .oft** — MailCraft hasn't them either (its gap #12).
- ✅ **A word index for searching bodies fast** — core/words.c (round 4): per folder w<id>.wix, the hashes of the first 3 and 4 letters of every word of a message's sender, recipients, subject, text and attachment names; a search that looks into bodies reads only the messages the index lets through for the terms that must be there (amiga/main.c keep_query, wix_skip), and brings the index up to date as it goes (newer messages are always read). tests/test_words.c. MailCraft keeps `<file>.words`.
- ✅ **Headers only, body on the server** — core/imap.c (imap.whole: bigger messages come as headers and their structure, MF_PARTIAL, the body when opened: DN_IMAP_FETCH, `dn_msg_replace`), core/pop3.c (pop3.whole: TOP); tests/e2e.c (three big messages headers only, then one brought down whole), tests/test_send.c.
- ➖ **The .mailcraft file** — MailCraft's own mailbox format; Dispatch's store is its own (above).

### 2.3 Writing mail

- ✅ **RFC 5322/MIME messages** — core/compose.c `dn_compose_build`: CRLF, folding at 78, encoded words (Q or B, never splitting a character), quoted or encoded names, US-ASCII or UTF-8 text with format=flowed and quoted-printable when needed, HTML with its text alternative, cid pictures in multipart/related, base64 attachments with RFC 2231 names, Message-IDs, importance, read receipts, Bcc kept for drafts only. tests/test_compose.c `compose_build`, `compose_html_and_ascii`, `header_writing`.
- ✅ **Reply, Reply All, Forward, Forward as Attachment** — `dn_compose_respond`: Reply-To honoured, one's own addresses and repeats left out, one's own sent mail answered to its recipients, "RE: "/"FW: " once (dn_subject_base strips Re, Fw, Fwd, AW, WG, SV, VS, TR, RIF, Antw ...), References bounded, the original quoted with "> " or under Outlook's From/Sent/To/Cc/Subject block, a forward's attachments carried. tests `compose_reply`.
- ✅ **Replies in HTML** — amiga/composewin.c (round 4): an HTML message is answered in HTML, and below what is written the original's own HTML goes out (core/html.c dn_html_body_inner: inside its <body>, scripts, styles and frames left out) under Outlook's header, with the pictures it shows (cid:) attached again, while the quoted part isn't changed (amiga/rich.c rich_html_reply); tests/test_html.c html_body_inner, tests/test_rich.c. MailCraft carries the original HTML below too.
- ✅ **Drafts saved as you write** — amiga/composewin.c save_draft: Save Draft, on closing (asks), on quitting (every open message kept in Drafts), and (round 4) by itself when a message has been changed and not kept for compose.autosave minutes (3, as Outlook's default; compose_autosave from the main loop).
- ✅ **Signatures** — amiga/dialogs.c dlg_signatures ([signature N] sections, the account's signature.new/signature.reply), put in by the composer.
- ✅ **Recipients suggested as you type, Check Names** — amiga/composewin.c typed/check_names through pim.h pim_complete: the contacts and contact lists (dn_people_complete, the most mailed first), then the senders of the folders opened; Check Names through dn_people_resolve. tests/uitest.c completion, tests/test_contacts.c.
- ✅ **mailto: links** — core/compose.c dn_mailto_parse (RFC 6068: to, cc, bcc, subject, body; other fields left out), amiga/main.c: a mailto: address as a start argument opens a new message (OpenURL's mailer set to Dispatch "%u"), also in a Dispatch already running (its public port "Dispatch.started": a second start sends a message there and ends, and the running one takes the address from T: or RAM:); links in mail open a composer as before. tests/test_compose.c mailto.
- ✅ **Delay Delivery** — amiga/composewin.c asks the time and writes it in the message (X-Dispatch-Send-After); core/smtp.c holds it in the Outbox until then and strips the field; main.c sends it when due. tests/test_mail2.c `delay_delivery`.

### 2.4 Finding and arranging

- ✅ **The search language** — core/search.c: MailCraft's words (start of a word, case and accents ignored), phrases, -negation, from:/to:/cc: (whole addresses exactly), subject:, body:, attachment:, category:, has:attachment, is:unread/read/flagged/important/pinned, importance:, before:/after:/on: (exclusive, by the day sent; M/D of this year), received: (a day, ranges, comparisons, today ... this year, weeks from the Locale's first day). tests/test_find.c `search_language`, `search_categories`.
- ✅ **Conversations** — core/thread.c `dn_thread`: Message-ID, In-Reply-To and References, replies without references by subject, depth for indenting, conversations newest first with their unread, flagged and attachment counts. tests `conversations`.
- ✅ **Sorting and grouping** — `dn_sort` (date, sent, from, to, subject without RE:, size, importance, flag, category, attachment, read; pinned first) and `dn_group_of` (Today, Yesterday, the days of this week, Last Week, Two Weeks Ago, Three Weeks Ago, Last Month, Older; sender, subject, importance, flag, size, attachments, read, category). tests `sorting_and_groups`.
- ✅ **Rules** — core/rules.c: MailCraft's conditions and actions, all conditions must match, stop processing, per account, kept in store.txt, a rule with something this version doesn't know switched off. tests `rules`.
- ✅ **Rules run on new mail** — POP3 runs them on each message that comes down (core/pop3.c `store_msg`; tests/test_send.c); (round 4) IMAP's Inbox's new mail after each sync (amiga/proto_ui.c), and what rules do to a server's folder goes through the journal (core/rules.c: dn_imap_move, dn_imap_copy, dn_imap_set_flags), so it reaches the server at the next sync. tests/test_sieve.c rules_on_imap.
- ✅ **Junk filtering, blocked and safe senders** — core/junk.c (ported from MailCraft's crates/model/src/junk.rs): blocked senders' mail moved to Junk Email as it arrives (IMAP and POP3, proto_ui.c), and the Inbox sorted again on request. Like MailCraft, no content filter (no Bayes). tests/test_mail2.c.
- ✅ **Search in every mailbox, recent searches** — amiga/main.c sources() (Current Folder, Subfolders, Current Mailbox, All Mailboxes), bodies read when the query asks; the last ten searches kept.

### 2.5 Accounts and servers

- ✅ **The network layer's interface** — core/net.h: non-blocking connections with TLS from the start or after STARTTLS, lines, literals, a send queue, timeouts; input before STARTTLS dropped. tests/test_net.c (scripted server), tests/nettest.c.
- ✅ **TLS on the host** — host/net_posix.c with OpenSSL: TLS 1.2 or later, chain and name checked, a user's own certificate list (ca_file), not checking only when asked. tests/nettest.c (a server with a certificate made at test time: plain, STARTTLS with an injected line, implicit TLS, a wrong name, an untrusted certificate, refused).
- ✅ **TCP/IP and TLS on the Amiga** — amiga/net_amiga.c on bsdsocket.library (FIONBIO sockets, a non-blocking connect, WaitSelect with Ctrl-C as DN_EBREAK) and amiga/tls_amissl.c on AmiSSL 5 (TLS 1.2+, AmiSSL:Certs, host name checked, SNI), after Seafarer's; links with vbcc against the NDK's netinclude and the AmiSSL SDK (build.sh AMISSL_SDK). (Round 4) Checked in FS-UAE (68040, AROS ROM, Zune, Riptide, AmiSSL 5.27 in LIBS:): Send/Receive sent over SMTPS, received over IMAPS and synced CalDAV/CardDAV over HTTPS against tests/servers' servers with a certificate made at run time and trusted through AmiSSL:Certs; that run found and fixed 20 ms steps counting as timeouts (DnNet.patience, tests/test_net.c). Left: names are looked up with a blocking gethostbyname; IPv4 only; real AmigaOS 3.x with a real network still to try.
- ✅ **IMAP4rev1** — core/imapresp.c (responses, literals {n}/{n+}, bounded, fuzzed), core/imap.c: CAPABILITY, STARTTLS (required when asked), LOGIN, AUTHENTICATE PLAIN/LOGIN/XOAUTH2 (SASL-IR), ENABLE QRESYNC, LIST/LSUB with special-use folders (or their usual names), CREATE/RENAME/DELETE, SELECT with CONDSTORE/QRESYNC (VANISHED), UIDVALIDITY, UID FETCH (sizes first, small messages whole, big ones headers + BODYSTRUCTURE, bodies and parts <offset.length> on demand), UID SEARCH/ESEARCH, UID STORE, UID COPY/MOVE (COPYUID), APPEND (APPENDUID, LITERAL+/-), EXPUNGE/UID EXPUNGE, IDLE, Gmail's X-GM-LABELS as categories, IMAP4rev2-only servers; flags both ways through each folder's journal, deletions, sync.days. tests/test_imap.c (scripted), tests/e2e.c against tests/servers/mailserver.py (STARTTLS+CONDSTORE and TLS+QRESYNC+LITERAL+), tests/fuzz.c (responses and whole sessions).
- ✅ **SMTP submission** — core/smtp.c: EHLO, STARTTLS (required when asked) or TLS, AUTH PLAIN/LOGIN/XOAUTH2, SIZE, 8BITMIME, SMTPUTF8, DSN, PIPELINING, dot-stuffing; the Outbox (Bcc taken out, sent ones to Sent Items and up to the IMAP Sent folder, refused ones kept with the reason). tests/test_send.c, tests/e2e.c.
- ✅ **POP3** — core/pop3.c: STLS, USER/PASS, APOP, AUTH PLAIN/XOAUTH2, CAPA, UIDL (what came remembered in pop<N>.uidl), TOP for big messages and RETR when asked, leave on server, delete there after N days, rules on new mail (MailCraft hasn't it yet: #437). tests/test_send.c, tests/e2e.c.
- 🟨 **Account setup from the address** — core/autoconf.c: a built-in table (Gmail, Outlook.com, Yahoo, iCloud, GMX, Fastmail, AOL, mail.com, Zoho), Thunderbird's clientConfig/ISPDB documents (bounded XML, no plain-text servers), and when the user asks an HTTPS lookup of autoconfig.<domain> and .well-known (core/http.c). tests/test_setup.c, tests/e2e.c. Missing: MailCraft's DNS SRV (RFC 6186) and MX lookups.
- ✅ **Send/Receive by itself, Work Offline, how far back mail is kept** — IDLE keeps a folder in step (DN_IMAP_IDLE, renewed every 25 minutes, NOOP without IDLE), changes made offline wait in the journal, sync.days keeps older mail on the server only; amiga/main.c sync_timer checks every sync.minutes (File > Options) and sends delayed mail when its time comes, Work Offline (Send / Receive) stops both.
- 🟨 **OAuth 2.0 (Microsoft, Google)** — XOAUTH2 in IMAP, SMTP and POP3 with a token the caller gives (DnAuth.token; tests/test_imap.c `imap_resync`). Missing: getting the token (a browser sign-in; on the Amiga perhaps through IBrowse/AWeb and a pasted code). Undecided.
- ➖ **Microsoft Graph, Exchange Web Services, JMAP** — MailCraft's Microsoft- and browser-specific paths; Dispatch speaks the open protocols.
- ✅ **Passwords kept safely** — never in store.txt or any file (CLAUDE.md); the protocols take them per session (DnAuth) and wipe their copies after use; amiga/proto_ui.c asks once a session and keeps them in memory only, wiped at the end (ui_proto_exit) or when a server refuses one. MailCraft keeps them in the system's keychain; the Amiga has none, so a file of its own would be the only alternative, and Dispatch doesn't write one.

### 2.6 Calendar, People and Tasks

- ✅ **iCalendar (.ics) in and out** — core/ical.c `dn_ical_read`/`dn_ical_write`: VEVENT, VTODO, VJOURNAL, VFREEBUSY, VALARM, VTIMEZONE (read into zones, written for the zones used), attendees and organizer, categories, classes, Outlook's busy status; unknown properties and components kept and written back; folded at 75 octets; hostile input bounded and fuzzed (tests/fuzzpim.c). tests/test_ical.c; tests/check_pim.py checks both ways against Python's icalendar.
- ✅ **Recurrence** — core/recur.c: every RRULE part (BYDAY with ordinals, BYMONTHDAY, BYYEARDAY, BYWEEKNO, BYSETPOS, COUNT/UNTIL, WKST, SECONDLY to YEARLY), RDATE, EXDATE, RECURRENCE-ID exceptions (moved, cancelled), all-day and floating times; 77 rules checked against python-dateutil (tests/recur_cases.h, tools/mkrecur.py), series in zones across their changes in tests/check_pim.py. tests/test_recur.c, tests/test_calendar.c `cal_instances`.
- ✅ **Time zones** — core/tzdata.c (tools/mktz.py from zoneinfo: every IANA zone and link with its current rules, and Windows' zone names as Outlook writes them), skipped and repeated hours as RFC 5545 has them; zones a file defines interned (`dn_zone_intern`). tests `recur_zones` (zoneinfo's offsets), `ical_zones`. Only the rules in force now: a time years before a zone last changed its rules may be an hour out unless its file brings a VTIMEZONE.
- ✅ **Calendar views** — core/calendar.c: `dn_cal_instances` (several calendars overlaid), `dn_view_days`/`dn_view_step` (day, work week, week, month; Back, Forward), `dn_layout_days` (overlapping events side by side, the all-day band, events past midnight) and `dn_layout_month` (bars across days and weeks, lanes, "n more"); reminders (`dn_cal_reminders`, dismiss, snooze); this occurrence or the series (`dn_cal_change_occurrence`, `dn_cal_delete_occurrence`, `dn_cal_split`). tests/test_calendar.c. Drawn by amiga/pimmui.c with amiga/calview.c (round 3; tests/pimuitest.c).
- ✅ **Calendars in the store** — one .ics file per calendar, task list, notes and journal with `[calendar N]` sections (CLAUDE.md says why); import (by UID and SEQUENCE), export of a date range, a file opened as a read-only calendar, move and copy. tests `cal_store`, `cal_occurrences_and_files`.
- ✅ **Free/busy and Find a Time** — `dn_cal_freebusy` (merged, out of office over busy over tentative, declined meetings left out), VFREEBUSY both ways, `dn_find_times` for several people on workdays. tests `cal_freebusy_reminders_search`.
- ✅ **Meeting invitations and replies** — core/itip.c: the calendar a message carries (text/calendar or an .ics attachment), Accept, Tentative, Decline and Propose New Time (COUNTER) as a reply built through compose (DnCompose.calendar, a text/calendar alternative), invitations and cancellations as the organizer, REQUEST/REPLY/CANCEL applied to the calendar. tests/test_itip.c.
- ✅ **vCard (.vcf) 2.1/3.0/4.0 in and out** — core/vcard.c: quoted-printable and charsets (2.1), Apple's lists (3.0), KIND/MEMBER/data: photos/PREF (4.0); photos kept, linked ones never fetched; written as 3.0 or 4.0. tests/test_contacts.c `vcard_read_write`; tests/check_pim.py against vobject.
- ✅ **Contacts and contact groups** — core/contacts.c: address books as .vcf files with `[addressbook N]` sections, several addresses, phones and postal addresses, favourites, categories, lists (nested, loops stopped), search, Merge Duplicates, Add Sender to Contacts. tests `people_store`.
- ✅ **Tasks** — core/tasks.c: to-dos with start and due dates, importance, percentage, completion, recurrence (a done copy and the series moved on), Outlook's Follow Up dates, groups and filters, status reports; linked to the flagged message they came from by Message-ID (`dn_task_from_message`, `dn_task_sync_message`). tests/test_tasks.c.
- ✅ **Notes and journal** — `dn_note_new` (text, colour), `dn_journal_new` (activity, start, length) as VJOURNAL; MailCraft has them from .pst files. tests `tasks_messages_notes_journal`.
- ✅ **CalDAV and CardDAV** — core/dav.c (round 4): RFC 6764 discovery (.well-known, current-user-principal, calendar-home-set / addressbook-home-set), the home's collections (names, colours, ctag, sync-token, components: a VTODO-only calendar is a task list, privileges: read-only ones stay so), changes here sent first (PUT with If-Match or If-None-Match: *, DELETE with If-Match; 412: the server's copy wins), then what changed there (sync-collection, RFC 6578, or a Depth 1 etag listing; nothing asked when the ctag and token are as before), calendar-multiget / addressbook-multiget; Basic only over TLS, only after a 401, only to the account's own hosts, never to Google's or Microsoft's; core/xml.c reads the answers (bounded, no DTD). In Send/Receive (proto_ui.c) and Account Settings (the calendar server and its user name). tests/test_dav.c (a fake server in memory, out of memory everywhere), tests/dave2e.c against tests/servers/davserver.py (strict: discovery, tokens, conflicts, read-only calendars, reconnects), the fuzzer. MailCraft has DAV documents and discovery only (crates/dav), no sync. Not yet tried against a real server from an Amiga (AmiSSL under AROS: see README).

### 2.7 The interface

- ✅ **Outlook's layout** — amiga/main.c: the ribbon per module (classic three rows or simplified one, groups collapsing from the right to fit 640 pixels: tests/uitest.c ribbon_fit in all five languages), the rail (railmui.c), the folder pane with Favorites and nested folders (fpane.c, fpanemui.c), the message list grouped by date with sorting, conversations and three arrangements (mlist.c, mlistmui.c: a virtual list, 20,000 messages in tests/uitest.c), the reading pane right, bottom or off (rlayout.c, readmui.c), the File page (backstage.c), the status bar, menus alongside the ribbon and right-click menus (dcmd.c).
- 🟨 **Interface languages** — English, German, French, Spanish and Italian through lang/strings.txt (1,441 strings), in Outlook's words in each; MailCraft has eleven.
- ✅ **Themes, density, dark mode** — Cornerstone's light and dark themes (View > Dark Theme), Use Tighter Spacing, larger interface text, the reading pane's zoom (amiga/cs_theme.c, main.c).
- 🟨 **Undo and redo for everything** — amiga/undo.c: marks, categories, follow-up dates and moves (32 steps; tests/uitest.c undo_redo), the composer's text; deleting for good and folder changes ask instead.
- ✅ **A message in a window of its own, several composers at once** — amiga/dialogs.c dlg_message_window (Open, a double click), composewin.c (up to eight composers, each its window).
- ✅ **Pictures in HTML mail drawn** — amiga/picdt.c (round 4): a picture's bytes through datatypes (whatever the system reads: PNG, JPEG, GIF, ILBM ...) into a bitmap for the screen, made smaller to fit; the reading pane draws a message's cid: and data: pictures (amiga/readmui.c, amiga/rlayout.c imgsize; main.c read_img), never the web's (still counted and not fetched), and the composer draws the pictures put in (amiga/editmui.c). tests/uitest.c reading_layout (the picture's size laid out); drawing needs the Amiga.

### 2.8 Security and privacy

- ✅ **Nothing in a message runs** — core/html.c drops scripts, event attributes, frames, objects, forms; links to javascript:, vbscript:, data:, file: are not links. tests `html_safety`.
- ✅ **Nothing is fetched** — pictures on the web are counted (DnDoc.remote), never downloaded by the core.
- ✅ **Attachment names cannot reach other places** — `dn_part_filename` strips paths, device names (':') and wildcards. tests `mime_signed_and_names`.
- ✅ **Certificates checked, no silent downgrade** — host/net_posix.c and amiga/tls_amissl.c; STARTTLS injection guarded in core/net.c; IMAP, SMTP and POP3 refuse to log in without TLS, fail when STARTTLS/STLS isn't offered, and refuse tls=none. tests/nettest.c, tests/test_imap.c `imap_resync`, tests/test_send.c `smtp_outbox`, tests/servers (servers that note any password before TLS).
- ✅ **No passwords in Dispatch's files** — the store keeps none (model.h, CLAUDE.md).
- ✅ **Links show where they go** — amiga/readmui.c: the address in the status bar as the pointer passes a link; a click asks before openurl.library opens it (mailto: opens a composer).

### 2.9 Agents, control channel, command line

- ➖ **MCP server, JSON control channel, agents** — left out on purpose (as ARexx and scripting are in Ledger, Easel and Folio).
- ✅ **A command line tool** — DispatchConvert (amiga/convert.c, round 4; portable, the core only): LIST a store's folders, IMPORT an .mbox or .eml into a folder, EXPORT a folder as .mbox, EXPORTALL, ICS and VCF (the calendars and address books out); built by build.sh, checked natively by tools/test.sh.
