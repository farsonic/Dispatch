# Dispatch against MailCraft: what is missing

MailCraft (github.com/UCS-Care-Group/mailcraft, the Rust mail, calendar, contacts and tasks program laid out as Outlook is, MIT OR Apache-2.0) is the program Dispatch follows. This list was made on 2026-11-18 from MailCraft's `main` at commit **`9a7786e`** (2026-11-18 09:02 UTC): its feature catalogue (crates/engine/src/catalog.rs, the 333 ribbon and menu commands its `cargo xtask parity` checks, docs/parity-checklist.md), and for section 2 its README, ROADMAP.md, docs/file-format-parity.md, docs/ui-parity.md, docs/calendar-parity.md and docs/gaps.md. It is the plan of record: a command or feature is marked ✅ only with evidence (the function and the test), and `python3 tools/gapcount.py docs/mailcraft-gap.md --write` recounts it.

Marks: ✅ Dispatch has it · 🟨 partly (what is missing is said) · ⬜ missing · ➖ left out on purpose (printing to printers; web services, AI and agents' control channels; what only Microsoft's servers offer), or MailCraft hasn't it either (its catalogue lists 63 commands it hasn't built and 17 it leaves out; they are ➖ here too, with MailCraft's reason).

Phase 1 (2026-11-18) built the mail core, so section 2's reading, store, writing and finding are largely ✅, while every ribbon command is still ⬜: a command counts only when the interface reaches it. Where the core already does what a command needs, its line says "core ready" and names the function, so phase 3 knows what to call.

## Summary

- **Ribbon and menu commands:** 333 in MailCraft's catalogue, 254 of them applicable to Dispatch. Dispatch has **0** (✅), **0** partly (🟨) and lacks **254** (⬜); 79 are ➖. So it covers 0% of the applicable commands fully and 0% at least in part.
- **Beyond the ribbon (section 2):** 81 features: ✅ 44, 🟨 12, ⬜ 20, ➖ 5.
- **Strongest:** reading hostile mail safely (headers, MIME, character sets, HTML), the store, composing, search, conversations, rules.
- **Next:** phase 2, the protocols (IMAP, SMTP, POP3 on bsdsocket.library and AmiSSL) and calendar/contacts/tasks (iCalendar, vCard); phase 3, the MUI interface, which turns the ⬜ commands below into ✅.

| Tab | Commands | ✅ | 🟨 | ⬜ | ➖ |
|---|---|---|---|---|---|
| File | 24 | 0 | 0 | 21 | 3 |
| Quick Access | 3 | 0 | 0 | 3 | 0 |
| Search | 13 | 0 | 0 | 12 | 1 |
| Home | 64 | 0 | 0 | 55 | 9 |
| Send / Receive | 7 | 0 | 0 | 4 | 3 |
| Folder | 16 | 0 | 0 | 11 | 5 |
| View | 20 | 0 | 0 | 13 | 7 |
| Navigation | 5 | 0 | 0 | 5 | 0 |
| Message | 32 | 0 | 0 | 31 | 1 |
| Insert | 23 | 0 | 0 | 7 | 16 |
| Options | 12 | 0 | 0 | 5 | 7 |
| Format Text | 8 | 0 | 0 | 5 | 3 |
| Review | 6 | 0 | 0 | 1 | 5 |
| Attachments | 7 | 0 | 0 | 4 | 3 |
| Calendar | 26 | 0 | 0 | 21 | 5 |
| Appointment | 20 | 0 | 0 | 20 | 0 |
| Meeting | 5 | 0 | 0 | 5 | 0 |
| People | 18 | 0 | 0 | 12 | 6 |
| Tasks | 19 | 0 | 0 | 17 | 2 |
| Help | 5 | 0 | 0 | 2 | 3 |
| **All** | **333** | **0** | **0** | **254** | **79** |

| Area | ✅ | 🟨 | ⬜ | ➖ |
|---|---|---|---|---|
| 2.1 Reading mail: formats and parsing | 13 | 2 | 2 | 1 |
| 2.2 The mailbox on disk | 5 | 1 | 3 | 2 |
| 2.3 Writing mail | 2 | 2 | 4 | 0 |
| 2.4 Finding and arranging | 4 | 1 | 2 | 0 |
| 2.5 Accounts and servers | 5 | 4 | 1 | 1 |
| 2.6 Calendar, People and Tasks | 10 | 1 | 1 | 0 |
| 2.7 The interface | 0 | 1 | 5 | 0 |
| 2.8 Security and privacy | 5 | 0 | 1 | 0 |
| 2.9 Agents, control channel, command line | 0 | 0 | 1 | 1 |
| **All features** | **44** | **12** | **20** | **5** |

## 1. Ribbon and menu commands, tab by tab

In MailCraft's catalogue order (tab, then its groups). Each line: the mark, the command (its group) and MailCraft's command id, then Dispatch's evidence, what the core already has for it, or why it is left out.

### File (24: ✅ 0 · 🟨 0 · ⬜ 21 · ➖ 3)

- ⬜ Info (Backstage) `file.info` — needs the interface
- ⬜ Add Account (Backstage) `account.add` — core ready: dn_autoconf_builtin / dn_autoconf_xml / dn_autoconf_lookup, then dn_account_setup (core/autoconf.c)
- ⬜ Account Settings (Backstage) `account.edit` — core ready: DnAccount kv settings (imap./pop3./smtp. keys, read by dn_server_of)
- ⬜ Remove Account (Backstage) `account.remove` — core ready: dn_account_remove
- ⬜ Open Mailbox File (Backstage) `file.open` — core ready: dn_store_open
- ⬜ Save Mailbox (Backstage) `file.save` — core ready: dn_store_save (the store saves as it goes)
- ⬜ Save Mailbox As (Backstage) `file.saveAs` — needs the interface
- ⬜ Import (Backstage) `file.import` — core ready: dn_mbox_import, dn_eml_import (core/mbox.c)
- ⬜ Import a Folder of Mailboxes (Backstage) `file.importFolderTree` — core ready: dn_mbox_import per file
- ⬜ Import a .pst File (Backstage) `file.importPst` — needs a .pst reader (MailCraft crates/pst)
- ⬜ Export Folder (Backstage) `file.exportFolder` — core ready: dn_mbox_export
- ⬜ Save Message As (Backstage) `file.exportMessage` — core ready: dn_eml_export
- ⬜ Save Calendar (Backstage) `file.exportCalendar` — core ready: dn_cal_export (a date range too); needs the interface
- ⬜ Export Contacts (Backstage) `file.exportContacts` — core ready: dn_book_export (vCard 3.0 or 4.0); needs the interface
- ⬜ Save Attachments (Backstage) `mail.saveAttachment` — core ready: dn_part_bytes, dn_part_filename (names safe for Amiga file systems)
- ➖ Print (Backstage) `file.print` — printing to printers is left out on purpose, as in Quill, Ledger, Easel and Folio
- ⬜ Options (Backstage) `file.options` — needs the interface
- ⬜ Signatures (Backstage) `signature.set` — needs the interface
- ⬜ Automatic Replies (Backstage) `account.automaticReplies` — needs the protocols (IMAP, SMTP, POP3: phase 2); automatic replies through Sieve (ManageSieve) where the server has it
- ➖ Mailbox Cleanup (Backstage) `file.cleanup` — MailCraft has not built it either
- ⬜ Rules and Alerts (Backstage) `rules.list` — core ready: core/rules.c (MailCraft's conditions and actions, kept in store.txt)
- ➖ Open Data File (Backstage) `file.openDataFile` — MailCraft has not built it either
- ⬜ Open Shared Calendar (Backstage) `calendar.openShared` — core ready: dn_cal_open_file for a file; a server's shared calendar needs CalDAV (2.6); needs the interface
- ⬜ Account (Backstage) `file.account` — needs the interface

### Quick Access (3: ✅ 0 · 🟨 0 · ⬜ 3 · ➖ 0)

- ⬜ Send/Receive All Folders (Toolbar) `sync.request` — core ready: dn_imap_queue(DN_IMAP_SYNC), dn_pop3_new, dn_smtp_queue_outbox, stepped by dn_*_step
- ⬜ Undo (Toolbar) `edit.undo` — needs the interface
- ⬜ Redo (Toolbar) `edit.redo` — needs the interface

### Search (13: ✅ 0 · 🟨 0 · ⬜ 12 · ➖ 1)

- ⬜ Search Mailbox (Search) `view.search` — core ready: core/search.c, MailCraft's query language
- ⬜ Search Scope (Search) `view.search` — core ready: core/search.c, MailCraft's query language
- ⬜ Close Search (Search) `view.clearSearch` — needs the interface
- ⬜ From (Refine) `view.search` — core ready: core/search.c, MailCraft's query language
- ⬜ Subject (Refine) `view.search` — core ready: core/search.c, MailCraft's query language
- ⬜ Has Attachments (Refine) `view.search` — core ready: core/search.c, MailCraft's query language
- ⬜ Categorized (Refine) `view.search` — core ready: core/search.c, MailCraft's query language
- ⬜ Unread (Refine) `view.search` — core ready: core/search.c, MailCraft's query language
- ⬜ Flagged (Refine) `view.search` — core ready: core/search.c, MailCraft's query language
- ⬜ Important (Refine) `view.search` — core ready: core/search.c, MailCraft's query language
- ⬜ More Results on the Server (Results) `sync.graphSearchRequest` — needs the protocols (IMAP, SMTP, POP3: phase 2)
- ⬜ Recent Searches (Options) `view.recentSearches` — needs the interface
- ➖ Search Folders (Options) `folder.newSearchFolder` — MailCraft has not built it either

### Home (64: ✅ 0 · 🟨 0 · ⬜ 55 · ➖ 9)

- ⬜ New Email (New) `mail.new` — core ready: dn_compose_build
- ⬜ New Email in a Window of Its Own (New) `mail.new` — core ready: dn_compose_build
- ⬜ New Appointment (New) `calendar.new` — core ready: dn_item_new + dn_cal_put; needs the interface
- ⬜ New Meeting (New) `calendar.newMeeting` — core ready: dn_item_add_attendee + dn_itip_request_mail; needs the interface
- ⬜ New Contact (New) `people.new` — core ready: dn_contact_new + dn_contact_put; needs the interface
- ⬜ New Task (New) `tasks.new` — core ready: dn_task_new; needs the interface
- ⬜ New Contact Group (New) `people.newGroup` — core ready: dn_group_new, dn_group_add_contact/dn_group_add_address (MailCraft has not built it); needs the interface
- ➖ Ignore Conversation (Delete) `mail.ignore` — MailCraft has not built it either
- ➖ Clean Up Conversation (Delete) `mail.cleanUp` — MailCraft has not built it either
- ⬜ Junk (Delete) `mail.junk` — core ready: dn_msg_move to FK_JUNK, MF_JUNK
- ⬜ Not Junk (Delete) `mail.notJunk` — core ready: dn_msg_move back to the Inbox
- ⬜ Block Sender (Delete) `junk.blockSender` — needs junk filtering (blocked and safe senders) and the interface
- ⬜ Never Block Sender (Delete) `junk.neverBlockSender` — needs junk filtering (blocked and safe senders) and the interface
- ⬜ Never Block Sender's Domain (Delete) `junk.neverBlockDomain` — needs junk filtering (blocked and safe senders) and the interface
- ⬜ Junk E-mail Options (Delete) `junk.list` — needs junk filtering (blocked and safe senders) and the interface
- ⬜ Delete (Delete) `mail.delete` — core ready: dn_msg_move to Deleted Items
- ⬜ Permanently Delete (Delete) `mail.deletePermanently` — core ready: dn_msg_delete, dn_folder_compact
- ⬜ Archive (Delete) `mail.archive` — core ready: dn_msg_move to FK_ARCHIVE
- ⬜ Reply (Respond) `mail.reply` — core ready: dn_compose_respond DN_REPLY
- ⬜ Reply All (Respond) `mail.replyAll` — core ready: dn_compose_respond DN_REPLY_ALL
- ⬜ Forward (Respond) `mail.forward` — core ready: dn_compose_respond DN_FORWARD
- ⬜ Reply with Meeting (Respond) `calendar.fromMessage` — core ready: the message's From/To (dn_addr_parse) as attendees + dn_itip_request_mail; needs the interface
- ⬜ Forward as Attachment (Respond) `mail.forwardAsAttachment` — core ready: dn_compose_respond DN_FORWARD_ATTACH
- ➖ Reply with IM (Respond) `mail.replyIm` — MailCraft leaves it out too: it opens a chat in Microsoft's own chat program; there is no open protocol for it
- ⬜ Move to Folder Action Shortcut (Action Shortcuts) `mail.move` — core ready: dn_msg_move
- ⬜ Reply and Delete (Action Shortcuts) `mail.replyAndDelete` — core ready: dn_compose_respond, dn_msg_move
- ➖ Create Action Shortcut (Action Shortcuts) `quickSteps.new` — MailCraft has not built it either
- ➖ Manage Action Shortcuts (Action Shortcuts) `quickSteps.manage` — MailCraft has not built it either
- ⬜ Move (Move) `mail.move` — core ready: dn_msg_move
- ⬜ Copy to Folder (Move) `mail.copy` — core ready: dn_msg_copy
- ⬜ Create Rule (Move) `rules.add` — core ready: core/rules.c (MailCraft's conditions and actions, kept in store.txt)
- ⬜ Always Move Messages From (Move) `rules.fromMessage` — core ready: core/rules.c (MailCraft's conditions and actions, kept in store.txt)
- ⬜ Manage Rules (Move) `rules.list` — core ready: core/rules.c (MailCraft's conditions and actions, kept in store.txt)
- ⬜ Delete Rule (Move) `rules.remove` — core ready: core/rules.c (MailCraft's conditions and actions, kept in store.txt)
- ⬜ Enable Rule (Move) `rules.enable` — core ready: core/rules.c (MailCraft's conditions and actions, kept in store.txt)
- ⬜ Unread/ Read (Tags) `mail.toggleRead` — core ready: dn_msg_set_flags MF_READ (store.c)
- ⬜ Mark as Read (Tags) `mail.markRead` — core ready: dn_msg_set_flags MF_READ
- ⬜ Mark as Unread (Tags) `mail.markUnread` — core ready: dn_msg_set_flags clear MF_READ
- ⬜ Categorize (Tags) `mail.categorize` — core ready: dn_msg_set_cats
- ⬜ Clear All Categories (Tags) `mail.clearCategories` — core ready: dn_msg_set_cats 0
- ⬜ All Categories (Tags) `category.list` — core ready: dn_cat_add/find/rename/remove (store.c), Outlook's six to start
- ⬜ New Category (Tags) `category.set` — core ready: dn_cat_add/find/rename/remove (store.c), Outlook's six to start
- ⬜ Rename Category (Tags) `category.rename` — core ready: dn_cat_add/find/rename/remove (store.c), Outlook's six to start
- ⬜ Delete Category (Tags) `category.remove` — core ready: dn_cat_add/find/rename/remove (store.c), Outlook's six to start
- ⬜ Follow Up (Tags) `mail.flag` — core ready: MF_FLAGGED and dn_msg_set_due
- ⬜ Snooze (Tags) `mail.snooze` — core ready: dn_msg_set_snooze
- ⬜ Flag Message (Tags) `mail.toggleFlag` — core ready: MF_FLAGGED
- ⬜ Mark Complete (Tags) `mail.complete` — core ready: MF_COMPLETE
- ⬜ Clear Flag (Tags) `mail.clearFlag` — core ready: MF_FLAGGED/MF_COMPLETE cleared
- ⬜ Add Reminder (Tags) `mail.reminder` — core ready: dn_msg_set_due + MF_REMINDER
- ⬜ Pin (Tags) `mail.pin` — core ready: MF_PINNED, dn_sort pinned first, the Pinned group
- ⬜ Add to Tasks (Tags) `tasks.fromMessage` — core ready: dn_task_from_message (flags the message, keeps the link by Message-ID); needs the interface
- ⬜ Search People (Find) `people.search` — core ready: dn_people_search; needs the interface
- ⬜ Address Book (Find) `people.addressBook` — core ready: dn_people_search + dn_group_expand; needs the interface
- ⬜ Filter Email (Find) `view.filter` — core ready: search terms is:unread, has:attachment ...
- ⬜ Find Related Messages (Find) `mail.findRelated` — core ready: dn_thread (conversations)
- ⬜ Messages from Sender (Find) `mail.findFromSender` — core ready: search from:
- ⬜ Add Sender to Contacts (Actions) `people.fromMessage` — core ready: dn_addr_parse of From
- ⬜ View Source (Actions) `mail.viewSource` — core ready: dn_msg_read gives the raw message
- ➖ Translate (Actions) `mail.translate` — it needs an online translation service (no network features beyond mail)
- ➖ Read Aloud (Actions) `mail.readAloud` — MailCraft has not built it either
- ⬜ Resend Message (Actions) `mail.resend` — core ready: dn_msg_read + dn_compose
- ➖ Recall Message (Actions) `mail.recall` — MailCraft leaves it out too: Exchange offers no way for other programs to recall a message, and one delivered to another server cannot be taken back
- ➖ Edit Message (Actions) `mail.edit` — MailCraft leaves it out too: it would rewrite a received message and replace the server's copy of it

### Send / Receive (7: ✅ 0 · 🟨 0 · ⬜ 4 · ➖ 3)

- ⬜ Send/Receive All Folders (Send & Receive) `sync.request` — core ready: dn_imap_queue(DN_IMAP_SYNC), dn_pop3_new, dn_smtp_queue_outbox, stepped by dn_*_step
- ➖ Update Folder (Send & Receive) `sync.folder` — MailCraft has not built it either
- ➖ Send All (Send & Receive) `sync.sendAll` — MailCraft has not built it either
- ➖ Send/Receive Groups (Send & Receive) `sync.groups` — MailCraft leaves it out too: each account is kept in step on its own; there are no Send/Receive groups
- ⬜ Show Progress (Download) `sync.progress` — core ready: dn_imap_progress, dn_pop3_progress (folder, done of total)
- ⬜ Cancel All (Download) `sync.cancel` — core ready: dn_imap_free / dn_smtp_free / dn_pop3_free at any step (the journal keeps what wasn't sent); Ctrl-C ends a blocking wait (DN_EBREAK)
- ⬜ Work Offline (Preferences) `sync.offline` — core ready: MF_PARTIAL messages, the store works without a connection, changes kept in each folder's journal (dn_imap_set_flags/delete/move/copy) and the Outbox until the next sync

### Folder (16: ✅ 0 · 🟨 0 · ⬜ 11 · ➖ 5)

- ⬜ New Folder (New) `folder.new` — core ready: dn_folder_add
- ➖ New Search Folder (New) `folder.newSearchFolder` — MailCraft has not built it either
- ⬜ Rename Folder (Actions) `folder.rename` — core ready: dn_folder_rename
- ➖ Copy Folder (Actions) `folder.copy` — MailCraft has not built it either
- ⬜ Move Folder (Actions) `folder.move` — core ready: dn_folder_move
- ⬜ Delete Folder (Actions) `folder.delete` — core ready: dn_folder_delete
- ⬜ Go to Folder (Actions) `folder.select` — needs the interface
- ⬜ Select All (Actions) `mail.selectAll` — needs the interface
- ⬜ Mark All as Read (Clean Up) `mail.markAllRead` — core ready: dn_msg_set_flags over the folder
- ⬜ Run Rules Now (Clean Up) `rules.run` — core ready: core/rules.c (MailCraft's conditions and actions, kept in store.txt)
- ➖ Clean Up Folder (Clean Up) `folder.cleanUp` — MailCraft has not built it either
- ⬜ Empty Folder (Clean Up) `folder.empty` — core ready: dn_msg_delete over the folder, dn_folder_compact
- ➖ Recover Deleted Items (Clean Up) `folder.recover` — MailCraft has not built it either
- ⬜ Add to Favorites (Favorites) `folder.favorite` — core ready: DN_FF_FAVORITE
- ➖ Folder Permissions (Properties) `folder.permissions` — MailCraft has not built it either
- ⬜ Folder Properties (Properties) `folder.properties` — core ready: DnFolder (counts, kv settings)

### View (20: ✅ 0 · 🟨 0 · ⬜ 13 · ➖ 7)

- ⬜ Change View (Current View) `view.changeView` — needs the interface
- ➖ View Settings (Current View) `view.settings` — MailCraft has not built it either
- ⬜ Reset View (Current View) `view.reset` — needs the interface
- ⬜ Show as Conversations (Messages) `view.conversations` — core ready: dn_thread
- ➖ Conversation Settings (Messages) `view.conversationSettings` — MailCraft has not built it either
- ⬜ Message Preview (Arrangement) `view.previewLines` — needs the interface
- ⬜ Arrange By (Arrangement) `view.sort` — core ready: dn_sort, every column
- ⬜ Reverse Sort (Arrangement) `view.reverseSort` — core ready: dn_sort descending
- ➖ Add Columns (Arrangement) `view.columns` — MailCraft has not built it either
- ⬜ Expand/Collapse Groups (Arrangement) `view.groups` — core ready: dn_group_of (Outlook's date, sender, importance, flag, size groups)
- ⬜ Single Line (Arrangement) `view.oneLine` — needs the interface
- ⬜ Folder Pane (Layout) `view.folderPane` — needs the interface
- ⬜ Reading Pane (Layout) `view.readingPane` — needs the interface
- ➖ To-Do Bar (Layout) `view.todoBar` — MailCraft has not built it either
- ⬜ Use Tighter Spacing (Layout) `view.density` — needs the interface
- ➖ People Pane (People Pane) `view.peoplePane` — MailCraft has not built it either
- ⬜ Reminders Window (Window) `view.reminders` — core ready: dn_cal_reminders, dn_cal_dismiss, dn_cal_snooze; needs the interface
- ➖ Open in New Window (Window) `view.newWindow` — MailCraft has not built it either
- ➖ Focus Reading (Window) `view.immersiveReader` — MailCraft has not built it either
- ⬜ Zoom (Window) `view.zoom` — needs the interface

### Navigation (5: ✅ 0 · 🟨 0 · ⬜ 5 · ➖ 0)

- ⬜ Mail (Modules) `view.mail` — needs the interface
- ⬜ Calendar (Modules) `view.calendar` — core ready: dn_cals_open, dn_cal_instances; needs the interface
- ⬜ People (Modules) `view.people` — core ready: dn_people_open, dn_people_search (sorted by File As); needs the interface
- ⬜ Tasks (Modules) `view.tasks` — core ready: dn_tasks_list, dn_task_group; needs the interface
- ⬜ Notes (Modules) `view.notes` — core ready: dn_note_new, dn_notes_list (MailCraft keeps notes from .pst only); needs the interface

### Message (32: ✅ 0 · 🟨 0 · ⬜ 31 · ➖ 1)

- ⬜ Paste (Clipboard) `edit.paste` — needs the interface
- ⬜ Cut (Clipboard) `edit.cut` — needs the interface
- ⬜ Copy (Clipboard) `edit.copy` — needs the interface
- ⬜ Format Painter (Clipboard) `edit.formatPainter` — needs the interface
- ⬜ Font (Basic Text) `format.font` — needs the interface
- ⬜ Font Size (Basic Text) `format.size` — needs the interface
- ⬜ Bold (Basic Text) `format.bold` — needs the interface
- ⬜ Italic (Basic Text) `format.italic` — needs the interface
- ⬜ Underline (Basic Text) `format.underline` — needs the interface
- ⬜ Bullets (Basic Text) `format.bullets` — needs the interface
- ⬜ Numbering (Basic Text) `format.numbering` — needs the interface
- ⬜ Font Color (Basic Text) `format.color` — needs the interface
- ⬜ Text Highlight Color (Basic Text) `format.highlight` — needs the interface
- ➖ Align Text (Basic Text) `format.align` — MailCraft has not built it either
- ⬜ Clear All Formatting (Basic Text) `format.clear` — needs the interface
- ⬜ Address Book (Names) `people.addressBook` — core ready: dn_people_search + dn_group_expand; needs the interface
- ⬜ Check Names (Names) `compose.checkNames` — core ready: dn_people_resolve; needs the interface
- ⬜ Attach File (Include) `compose.attach` — core ready: dn_compose_attach
- ⬜ Remove Attachment (Include) `compose.removeAttachment` — core ready: DnCompose.att
- ⬜ Attach Item (Include) `compose.attachItem` — core ready: message/rfc822 attachments
- ⬜ Signature (Include) `compose.signature` — needs the interface
- ⬜ Link (Include) `compose.link` — needs the interface
- ⬜ Follow Up (Tags) `compose.followUp` — core ready: MF_FLAGGED on the sent copy
- ⬜ High Importance (Tags) `compose.highImportance` — core ready: DnCompose.importance
- ⬜ Low Importance (Tags) `compose.lowImportance` — core ready: DnCompose.importance
- ⬜ Send (Send) `compose.send` — core ready: dn_outbox_add, then dn_smtp_queue_outbox + dn_smtp_step (core/smtp.c)
- ⬜ Save Draft (Send) `compose.saveDraft` — core ready: dn_compose_build keep_bcc + dn_msg_add/replace in Drafts
- ⬜ Discard (Send) `compose.discard` — needs the interface
- ⬜ Close (Send) `compose.close` — needs the interface
- ⬜ Edit Message Fields (Send) `compose.set` — core ready: DnCompose fields (Bcc, From)
- ⬜ Pop Out (Window) `compose.popOut` — needs the interface
- ⬜ Open Draft (Send) `mail.editDraft` — core ready: dn_msg_replace for drafts

### Insert (23: ✅ 0 · 🟨 0 · ⬜ 7 · ➖ 16)

- ⬜ Item (Include) `compose.attachItem` — core ready: message/rfc822 attachments
- ⬜ Business Card (Include) `insert.businessCard` — core ready: dn_vcard_write as a .vcf attachment; needs the interface
- ⬜ Calendar (Include) `insert.calendar` — core ready: dn_cal_export with a date range; needs the interface
- ➖ Table (Tables) `insert.table` — MailCraft has not built it either
- ⬜ Pictures (Illustrations) `insert.picture` — needs the interface
- ➖ Shapes (Illustrations) `insert.shape` — MailCraft leaves it out too: it needs a drawing model and a library of shapes; none is planned for the composer
- ➖ Icons (Illustrations) `insert.icon` — MailCraft leaves it out too: it needs a library of icons, and no vendor's may be used
- ➖ 3D Models (Illustrations) `insert.models3d` — MailCraft leaves it out too: it needs a 3D model viewer and a library of models, and no vendor's may be used
- ➖ Diagram (Illustrations) `insert.diagram` — MailCraft leaves it out too: it needs a drawing model for diagrams; none is planned for the composer
- ➖ Chart (Illustrations) `insert.chart` — MailCraft leaves it out too: it needs a drawing model for charts; none is planned for the composer
- ➖ Screenshot (Illustrations) `insert.screenshot` — MailCraft leaves it out too: it needs a screen-capture permission from the system; a picture can be inserted instead
- ⬜ Link (Links) `compose.link` — needs the interface
- ➖ Bookmark (Links) `insert.bookmark` — MailCraft has not built it either
- ➖ Text Box (Text) `insert.textBox` — MailCraft leaves it out too: it needs a drawing model for floating boxes; the composer holds text in a flow
- ➖ Saved Text (Text) `insert.quickParts` — MailCraft has not built it either
- ➖ Text Effects (Text) `insert.textEffects` — MailCraft leaves it out too: it needs a drawing model for styled text; no vendor's effects may be used
- ➖ Drop Cap (Text) `insert.dropCap` — MailCraft leaves it out too: it needs a drawing model for text laid round a letter; the composer holds text in a flow
- ⬜ Date & Time (Text) `insert.dateTime` — needs the interface
- ➖ Object (Text) `insert.object` — MailCraft leaves it out too: it embeds another program's document, which needs that program's components
- ⬜ Symbol (Symbols) `insert.symbol` — needs the interface
- ➖ Equation (Symbols) `insert.equation` — MailCraft has not built it either
- ➖ Horizontal Line (Symbols) `insert.rule` — MailCraft has not built it either
- ➖ Emoji (Symbols) `insert.emoji` — MailCraft has not built it either

### Options (12: ✅ 0 · 🟨 0 · ⬜ 5 · ➖ 7)

- ➖ Themes (Themes) `options.theme` — MailCraft has not built it either
- ➖ Page Color (Themes) `options.pageColor` — MailCraft has not built it either
- ⬜ Bcc (Show Fields) `compose.set` — core ready: DnCompose fields (Bcc, From)
- ⬜ From (Show Fields) `compose.set` — core ready: DnCompose fields (Bcc, From)
- ➖ Encrypt (Encrypt) `compose.encrypt` — MailCraft has not built it either
- ➖ Sign (Encrypt) `compose.sign` — MailCraft has not built it either
- ➖ Use Voting Buttons (Tracking) `compose.voting` — MailCraft has not built it either
- ➖ Request a Delivery Receipt (Tracking) `compose.deliveryReceipt` — MailCraft has not built it either
- ⬜ Request a Read Receipt (Tracking) `compose.readReceipt` — core ready: DnCompose.read_receipt
- ➖ Save Sent Item To (More Options) `compose.saveSentTo` — MailCraft has not built it either
- ⬜ Delay Delivery (More Options) `compose.delay` — needs the interface
- ⬜ Direct Replies To (More Options) `compose.replyTo` — core ready: DnCompose.reply_to

### Format Text (8: ✅ 0 · 🟨 0 · ⬜ 5 · ➖ 3)

- ⬜ HTML (Format) `compose.formatHtml` — core ready: DnCompose.html with its text alternative
- ⬜ Plain Text (Format) `compose.formatPlain` — core ready: text/plain, format=flowed
- ➖ Rich Text (Format) `compose.formatRich` — MailCraft has not built it either
- ➖ Line Spacing (Paragraph) `format.lineSpacing` — MailCraft has not built it either
- ⬜ Indent (Paragraph) `format.indent` — needs the interface
- ➖ Styles (Styles) `format.styles` — MailCraft has not built it either
- ⬜ Find (Editing) `edit.find` — needs the interface
- ⬜ Replace (Editing) `edit.replace` — needs the interface

### Review (6: ✅ 0 · 🟨 0 · ⬜ 1 · ➖ 5)

- ➖ Spelling & Grammar (Proofing) `review.spelling` — MailCraft has not built it either
- ➖ Thesaurus (Proofing) `review.thesaurus` — MailCraft has not built it either
- ⬜ Word Count (Proofing) `review.wordCount` — needs the interface
- ➖ Check Accessibility (Accessibility) `review.accessibility` — MailCraft has not built it either
- ➖ Translate (Language) `review.translate` — it needs an online translation service
- ➖ Language (Language) `review.language` — MailCraft has not built it either

### Attachments (7: ✅ 0 · 🟨 0 · ⬜ 4 · ➖ 3)

- ⬜ Open (Actions) `mail.openAttachment` — core ready: dn_mime_attachments, dn_part_bytes
- ⬜ Save As (Actions) `mail.saveAttachment` — core ready: dn_part_bytes, dn_part_filename (names safe for Amiga file systems)
- ⬜ Save All Attachments (Actions) `mail.saveAllAttachments` — core ready: dn_mime_attachments, dn_part_filename
- ⬜ Remove Attachment (Actions) `mail.removeAttachment` — core ready: dn_mime parts + dn_msg_replace
- ➖ Quick Print (Actions) `mail.printAttachment` — printing to printers is left out on purpose
- ➖ Select All (Selection) `mail.selectAllAttachments` — MailCraft has not built it either
- ➖ Copy (Selection) `mail.copyAttachment` — MailCraft has not built it either

### Calendar (26: ✅ 0 · 🟨 0 · ⬜ 21 · ➖ 5)

- ⬜ New Appointment (New) `calendar.new` — core ready: dn_item_new + dn_cal_put; needs the interface
- ⬜ New Meeting (New) `calendar.newMeeting` — core ready: dn_item_add_attendee + dn_itip_request_mail; needs the interface
- ⬜ New All Day Event (New) `calendar.new` — core ready: dn_ct_date + dn_cal_put; needs the interface
- ⬜ New Recurring Appointment (New) `calendar.new` — core ready: dn_rrule_parse/dn_item_set_rrule; needs the interface
- ⬜ Today (Go To) `view.today` — core ready: dn_view_days + dn_cal_instances; needs the interface
- ⬜ Next 7 Days (Go To) `view.next7Days` — core ready: dn_cal_instances over seven days; needs the interface
- ⬜ Back (Go To) `view.previous` — core ready: dn_view_step(-1); needs the interface
- ⬜ Forward (Go To) `view.next` — core ready: dn_view_step(+1); needs the interface
- ⬜ Go to Date (Go To) `view.goToDate` — core ready: dn_view_days for the day chosen; needs the interface
- ⬜ Day (Arrange) `view.day` — core ready: dn_view_days(DN_VIEW_DAY) + dn_layout_days; needs the interface
- ⬜ Work Week (Arrange) `view.workWeek` — core ready: dn_view_days(DN_VIEW_WORKWEEK) + dn_layout_days; needs the interface
- ⬜ Week (Arrange) `view.week` — core ready: dn_view_days(DN_VIEW_WEEK) + dn_layout_days; needs the interface
- ⬜ Month (Arrange) `view.month` — core ready: dn_view_days(DN_VIEW_MONTH) + dn_layout_month; needs the interface
- ➖ Schedule View (Arrange) `view.schedule` — MailCraft has not built it either
- ⬜ Add Calendar (Manage Calendars) `calendar.addCalendar` — core ready: dn_cal_add; needs the interface
- ⬜ Delete Calendar (Manage Calendars) `calendar.removeCalendar` — core ready: dn_cal_remove; needs the interface
- ⬜ Open Calendar (Manage Calendars) `calendar.openShared` — core ready: dn_cal_open_file; needs the interface
- ⬜ Internet Calendars (Manage Calendars) `calendar.subscribe` — core ready: dn_cal_open_file (read-only) once the file is fetched; needs the interface
- ⬜ Show Calendar (Manage Calendars) `calendar.showCalendar` — core ready: dn_cal_set_visible; needs the interface
- ➖ Calendar Groups (Manage Calendars) `calendar.groups` — MailCraft has not built it either
- ⬜ Overlay Mode (Manage Calendars) `view.overlay` — core ready: dn_cal_instances over the visible calendars (DnInst.cal); needs the interface
- ⬜ Email Calendar (Share) `calendar.email` — core ready: dn_cal_export with a date range, attached; needs the interface
- ➖ Share Calendar (Share) `calendar.share` — MailCraft has not built it either
- ➖ Publish Online (Share) `calendar.publish` — MailCraft has not built it either
- ➖ Calendar Permissions (Share) `calendar.permissions` — MailCraft has not built it either
- ⬜ Search Calendar (Find) `calendar.search` — core ready: dn_cal_search; needs the interface

### Appointment (20: ✅ 0 · 🟨 0 · ⬜ 20 · ➖ 0)

- ⬜ Open (Actions) `calendar.select` — core ready: dn_cal_item; needs the interface
- ⬜ Edit (Actions) `calendar.edit` — core ready: dn_cal_changed; dn_cal_change_occurrence for one occurrence; needs the interface
- ⬜ Move (Actions) `calendar.move` — core ready: dn_cal_move (with its exceptions); needs the interface
- ⬜ Delete (Actions) `calendar.delete` — core ready: dn_cal_delete; needs the interface
- ⬜ Delete Occurrence (Actions) `calendar.delete` — core ready: dn_cal_delete_occurrence; dn_cal_split for "this and following"; needs the interface
- ⬜ Forward (Actions) `calendar.forward` — core ready: dn_ical_write as an .ics attachment; needs the interface
- ⬜ Save as iCalendar (Actions) `file.exportCalendar` — core ready: dn_ical_write; needs the interface
- ⬜ Copy to My Calendar (Actions) `calendar.copy` — core ready: dn_cal_copy; needs the interface
- ⬜ Find a Time (Show) `calendar.freeBusy` — core ready: dn_cal_freebusy + dn_find_times; needs the interface
- ⬜ Tracking (Show) `calendar.tracking` — core ready: DnItem.att partstat, kept up by dn_itip_apply (REPLY); needs the interface
- ⬜ Invite Attendees (Attendees) `calendar.edit` — core ready: dn_item_add_attendee + dn_itip_request_mail; needs the interface
- ⬜ Cancel Meeting (Attendees) `calendar.delete` — core ready: dn_itip_request_mail(DN_ITIP_CANCEL); needs the interface
- ⬜ Contact Attendees (Attendees) `calendar.contactAttendees` — core ready: DnItem.att into DnCompose.to; needs the interface
- ⬜ Show As (Options) `calendar.showAs` — core ready: DnItem.busy (TRANSP, X-MICROSOFT-CDO-BUSYSTATUS); needs the interface
- ⬜ Reminder (Options) `calendar.reminder` — core ready: dn_item_add_alarm, dn_cal_reminders; needs the interface
- ⬜ Recurrence (Options) `calendar.edit` — core ready: dn_rrule_parse/dn_rrule_format, dn_item_set_rrule; needs the interface
- ⬜ Time Zones (Options) `calendar.timeZones` — core ready: dn_zone_at/dn_zone_find, dn_ct_zoned; needs the interface
- ⬜ Categorize (Tags) `calendar.categorize` — core ready: dn_item_add_cat; needs the interface
- ⬜ Private (Tags) `calendar.private` — core ready: DnItem.cls; needs the interface
- ⬜ High Importance (Tags) `calendar.importance` — core ready: dn_item_set_importance; needs the interface

### Meeting (5: ✅ 0 · 🟨 0 · ⬜ 5 · ➖ 0)

- ⬜ Accept (Respond) `calendar.respond` — core ready: dn_itip_reply_mail(DN_PS_ACCEPTED) + dn_itip_apply; needs the interface
- ⬜ Tentative (Respond) `calendar.respond` — core ready: dn_itip_reply_mail(DN_PS_TENTATIVE) + dn_itip_apply; needs the interface
- ⬜ Decline (Respond) `calendar.respond` — core ready: dn_itip_reply_mail(DN_PS_DECLINED) + dn_itip_apply; needs the interface
- ⬜ Propose New Time (Respond) `calendar.propose` — core ready: dn_itip_reply_mail with new times (METHOD:COUNTER); needs the interface
- ⬜ Respond with Email (Respond) `calendar.respondEmail` — core ready: a DnCompose to the organizer (DnItem.org_addr); needs the interface

### People (18: ✅ 0 · 🟨 0 · ⬜ 12 · ➖ 6)

- ⬜ New Contact (New) `people.new` — core ready: dn_contact_new + dn_contact_put; needs the interface
- ⬜ New Contact Group (New) `people.newGroup` — core ready: dn_group_new, dn_group_add_contact/dn_group_add_address (MailCraft has not built it); needs the interface
- ⬜ Delete (Delete) `people.delete` — core ready: dn_contact_delete; needs the interface
- ⬜ Email (Communicate) `people.email` — core ready: dn_contact_email into DnCompose.to (lists: dn_group_expand); needs the interface
- ⬜ Meeting (Communicate) `people.meeting` — core ready: dn_item_add_attendee + dn_itip_request_mail; needs the interface
- ⬜ People (Current View) `view.people` — core ready: dn_people_open, dn_people_search (sorted by File As); needs the interface
- ➖ Business Card (Current View) `people.viewCards` — MailCraft has not built it either
- ➖ List (Current View) `people.viewList` — MailCraft has not built it either
- ⬜ Edit Contact (Actions) `people.edit` — core ready: dn_contact_changed; needs the interface
- ⬜ Add to Favorites (Actions) `people.favorite` — core ready: DnContact.favorite, dn_people_favorites; needs the interface
- ⬜ Forward Contact (Actions) `people.forward` — core ready: dn_vcard_write as a .vcf attachment; needs the interface
- ➖ Link Contacts (Actions) `people.link` — MailCraft has not built it either
- ⬜ Merge Duplicates (Actions) `people.merge` — core ready: dn_people_duplicates + dn_contact_merge; needs the interface
- ➖ Mail Merge (Actions) `people.mailMerge` — MailCraft has not built it either
- ⬜ Categorize (Tags) `people.categorize` — core ready: dn_contact_add_cat; needs the interface
- ➖ Follow Up (Tags) `people.followUp` — MailCraft leaves it out too: contacts are read-only from the server (Contacts.Read), so the flag would stay on this computer
- ➖ Private (Tags) `people.private` — MailCraft leaves it out too: contacts are read-only from the server (Contacts.Read), so the mark would stay on this computer
- ⬜ Search People (Find) `people.search` — core ready: dn_people_search; needs the interface

### Tasks (19: ✅ 0 · 🟨 0 · ⬜ 17 · ➖ 2)

- ⬜ New Task (New) `tasks.new` — core ready: dn_task_new; needs the interface
- ⬜ Delete (Delete) `tasks.delete` — core ready: dn_cal_delete; needs the interface
- ⬜ Mark Complete (Manage Task) `tasks.complete` — core ready: dn_task_complete + dn_task_sync_message; needs the interface
- ⬜ Remove from List (Manage Task) `tasks.delete` — core ready: dn_cal_delete; needs the interface
- ⬜ Edit Task (Manage Task) `tasks.edit` — core ready: dn_cal_changed; needs the interface
- ➖ Assign Task (Manage Task) `tasks.assign` — MailCraft has not built it either
- ⬜ Send Status Report (Manage Task) `tasks.statusReport` — core ready: dn_task_status_report; needs the interface
- ⬜ Recurrence (Manage Task) `tasks.recurrence` — core ready: dn_item_set_rrule; dn_task_complete moves a recurring to-do on (MailCraft has not built it); needs the interface
- ⬜ Today (Follow Up) `tasks.edit` — core ready: dn_task_follow_up(DN_FOLLOW_TODAY); needs the interface
- ⬜ Tomorrow (Follow Up) `tasks.edit` — core ready: dn_task_follow_up(DN_FOLLOW_TOMORROW); needs the interface
- ⬜ This Week (Follow Up) `tasks.edit` — core ready: dn_task_follow_up(DN_FOLLOW_THIS_WEEK); needs the interface
- ⬜ Next Week (Follow Up) `tasks.edit` — core ready: dn_task_follow_up(DN_FOLLOW_NEXT_WEEK); needs the interface
- ⬜ No Date (Follow Up) `tasks.edit` — core ready: dn_task_follow_up(DN_FOLLOW_NO_DATE); needs the interface
- ⬜ Custom (Follow Up) `tasks.edit` — core ready: dn_task_follow_up(DN_FOLLOW_CUSTOM); needs the interface
- ⬜ Filter Tasks (Current View) `view.taskFilter` — core ready: dn_tasks_list(DN_TF_...); needs the interface
- ⬜ Categorize (Tags) `tasks.categorize` — core ready: dn_item_add_cat; needs the interface
- ➖ Private (Tags) `tasks.private` — MailCraft leaves it out too: Microsoft To Do has no private tasks
- ⬜ High Importance (Tags) `tasks.edit` — core ready: dn_item_set_importance(DN_IMP_HIGH); needs the interface
- ⬜ Low Importance (Tags) `tasks.edit` — core ready: dn_item_set_importance(DN_IMP_LOW); needs the interface

### Help (5: ✅ 0 · 🟨 0 · ⬜ 2 · ➖ 3)

- ⬜ Help (Help) `help.help` — needs the interface
- ➖ Contact Support (Help) `help.support` — it opens a web page of the vendor; Dispatch has no network features beyond mail
- ➖ Feedback (Help) `help.feedback` — it sends to a web service; issues go to GitHub instead (README)
- ➖ Show Training (Help) `help.training` — online training videos: a web service
- ⬜ What's New (Help) `help.whatsNew` — needs the interface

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
- 🟨 **Character sets** — core/charset.c with tables made by tools/mkcharsets.py: UTF-8, UTF-16 (BOM), UTF-7, ISO-8859-1..16 (Latin-1 as Windows-1252, as WHATWG and MailCraft read it), Windows-1250..1258, KOI8-R/U, IBM 437/850/852/866, Mac Roman, Windows-874, Shift_JIS (Windows-932), EUC-JP, ISO-2022-JP, GBK/GB2312, Big5 (Windows-950), EUC-KR (UHC); labelled us-ascii that is UTF-8 read as UTF-8. Missing: GB18030's four-byte forms and JIS X 0212 (shown as U+FFFD), Big5-HKSCS extensions, the rest of WHATWG's list (MailCraft has all of it). tests/test_charset.c (27 samples checked against Python's codecs).
- ✅ **UTF-8 shown in Latin-1** — `dn_utf8_to_latin1`: Latin-1 as it is, stand-ins for quotes, dashes, the euro, ligatures, accented letters Latin-1 lacks (with the nearest Latin-1 letter: U+1EBF as e-circumflex), Cyrillic and Greek spelled out, zero-width characters dropped. tests `latin1_standins`.
- 🟨 **HTML mail shown safely** — core/html.c `dn_html_parse`: paragraphs, headings, lists (numbered from start/value), quotes, preformatted text, rules, pictures, tables (cells with row, column, span, background; nesting recorded); bold, italic, underline, strike, monospace, super/subscript, small/big, colours, backgrounds, links; entities (HTML5's numeric rules); hidden text dropped (display:none, visibility, font-size 0-2px, max-height 0 with overflow hidden, opacity 0, mso-hide, hidden); scripts, styles, frames, objects, forms dropped; javascript:/data: links not links; remote pictures counted, never fetched, tracking pixels without a block; bounded (2 MB, 20,000 blocks, 256 levels). tests/test_html.c. Missing against MailCraft: `<style>` sheets are not read (only inline styles), background pictures, inline-block layout, bidi.
- ✅ **Plain text bodies** — `dn_text_doc` (quote depth from ">", web and mail addresses as links) and format=flowed reading (core/flowed.c `dn_flowed_decode`, delsp). tests `text_docs`, `flowed`.
- ✅ **Attachments** — `dn_mime_attachments`: nested messages as one, cid pictures marked inline, signatures and the other alternatives left out; `dn_part_filename` gives names safe on Amiga file systems (no ':' devices, paths or wildcards). tests `mime_tree`, `mime_signed_and_names`.
- ✅ **A message's list entry** — core/summary.c `dn_summarize`: sender, recipients, subject, date, Message-ID/In-Reply-To/References hashes, importance (Importance, X-Priority, Priority, X-MSMail-Priority), read-receipt requests, attachment/HTML/signed/encrypted marks, a 120-byte preview. tests/test_store.c `summaries`.
- ⬜ **TNEF (winmail.dat)** — Outlook's rich attachments; MailCraft reads them inside .pst only.
- ⬜ **S/MIME and OpenPGP signatures checked** — MailCraft checks both (crates/smime, crates/openpgp); Dispatch only marks signed mail (MF_SIGNED).
- ➖ **Opening encrypted mail, signing and encrypting** — MailCraft hasn't built it either (#30).
- ✅ **Fuzzed** — tests/fuzz.c runs every reader above on mutated messages under ASan/UBSan with a 2-second work bound per input (13,000 inputs in phase 1, seeds 1 and 101: nothing found).

### 2.2 The mailbox on disk

- ✅ **Local store** — core/store.c: per folder one data file and one compact index read in one go; marks changed in place; store.txt for accounts, folders, categories, rules and settings; designed for 10,000s of messages on a 68040 (CLAUDE.md "The store"). tests/test_store.c `store_basics`, `store_categories_and_many` (2,000 messages).
- ✅ **Never losing mail** — the data file is written before the index; a cut index, data not yet indexed, a missing or damaged index (rebuilt from the data file), a half-written message, store.txt lost while being written: all repaired at load. tests `store_recovery`.
- ✅ **Compacting** — `dn_folder_compact` (current marks written into the data file's record headers, so a rebuild keeps them).
- ✅ **.eml in and out** — core/mbox.c `dn_eml_import`, `dn_eml_export`. tests/test_mbox.c.
- ✅ **.mbox in and out** — `dn_mbox_import` (a line at a time: any size; mboxo and mboxrd; CRLF or LF; From-line times), `dn_mbox_export` (mboxrd). tests/test_mbox.c.
- ⬜ **A folder tree of mbox files at once** — MailCraft `file.importFolderTree`.
- ⬜ **.pst import** — MailCraft crates/pst (mail, contacts, calendar, tasks, notes, journal).
- ➖ **.msg, .ost, .olm, .oft** — MailCraft hasn't them either (its gap #12).
- ⬜ **A word index for searching bodies fast** — MailCraft keeps `<file>.words`; Dispatch reads bodies when a search asks for them (`dn_query_wants_body`).
- 🟨 **Headers only, body on the server** — MF_PARTIAL and `dn_msg_replace` are there for it; the protocols that use them are phase 2.
- ➖ **The .mailcraft file** — MailCraft's own mailbox format; Dispatch's store is its own (above).

### 2.3 Writing mail

- ✅ **RFC 5322/MIME messages** — core/compose.c `dn_compose_build`: CRLF, folding at 78, encoded words (Q or B, never splitting a character), quoted or encoded names, US-ASCII or UTF-8 text with format=flowed and quoted-printable when needed, HTML with its text alternative, cid pictures in multipart/related, base64 attachments with RFC 2231 names, Message-IDs, importance, read receipts, Bcc kept for drafts only. tests/test_compose.c `compose_build`, `compose_html_and_ascii`, `header_writing`.
- ✅ **Reply, Reply All, Forward, Forward as Attachment** — `dn_compose_respond`: Reply-To honoured, one's own addresses and repeats left out, one's own sent mail answered to its recipients, "RE: "/"FW: " once (dn_subject_base strips Re, Fw, Fwd, AW, WG, SV, VS, TR, RIF, Antw ...), References bounded, the original quoted with "> " or under Outlook's From/Sent/To/Cc/Subject block, a forward's attachments carried. tests `compose_reply`.
- 🟨 **Replies in HTML** — replies are plain text with the original's text; MailCraft carries the original HTML below.
- ⬜ **Drafts saved as you write** — the store can keep and replace drafts; the composer is phase 3.
- ⬜ **Signatures** — store.txt sections are there for them ([signature N]); nothing uses them yet.
- 🟨 **Recipients suggested as you type, Check Names** — core/contacts.c `dn_people_complete` (words of names, starts of addresses and their parts, case and accents ignored; most mailed and most lately first, from people.txt kept by `dn_people_note_compose` and first built by `dn_people_scan_sent`; contacts and lists too) and `dn_people_resolve` (Check Names; lists expanded). tests/test_contacts.c `people_store`, `people_scan_sent`. Missing: the compose window's list (phase 3).
- ⬜ **mailto: links** — the Amiga has openurl.library; Dispatch would register as its mailer.
- ⬜ **Delay Delivery** — MailCraft has it (compose.delay).

### 2.4 Finding and arranging

- ✅ **The search language** — core/search.c: MailCraft's words (start of a word, case and accents ignored), phrases, -negation, from:/to:/cc: (whole addresses exactly), subject:, body:, attachment:, category:, has:attachment, is:unread/read/flagged/important/pinned, importance:, before:/after:/on: (exclusive, by the day sent; M/D of this year), received: (a day, ranges, comparisons, today ... this year, weeks from the Locale's first day). tests/test_find.c `search_language`, `search_categories`.
- ✅ **Conversations** — core/thread.c `dn_thread`: Message-ID, In-Reply-To and References, replies without references by subject, depth for indenting, conversations newest first with their unread, flagged and attachment counts. tests `conversations`.
- ✅ **Sorting and grouping** — `dn_sort` (date, sent, from, to, subject without RE:, size, importance, flag, category, attachment, read; pinned first) and `dn_group_of` (Today, Yesterday, the days of this week, Last Week, Two Weeks Ago, Three Weeks Ago, Last Month, Older; sender, subject, importance, flag, size, attachments, read, category). tests `sorting_and_groups`.
- ✅ **Rules** — core/rules.c: MailCraft's conditions and actions, all conditions must match, stop processing, per account, kept in store.txt, a rule with something this version doesn't know switched off. tests `rules`.
- 🟨 **Rules run on new mail** — POP3 runs them on each message that comes down (core/pop3.c `store_msg`; tests/test_send.c). Missing: on IMAP folders (a rule's move there should go through the journal, `dn_imap_move`).
- ⬜ **Junk filtering, blocked and safe senders** — MailCraft crates/model/src/junk.rs.
- ⬜ **Search in every mailbox, recent searches** — the core searches any folder given; the list of folders and history are the interface's.

### 2.5 Accounts and servers

- ✅ **The network layer's interface** — core/net.h: non-blocking connections with TLS from the start or after STARTTLS, lines, literals, a send queue, timeouts; input before STARTTLS dropped. tests/test_net.c (scripted server), tests/nettest.c.
- ✅ **TLS on the host** — host/net_posix.c with OpenSSL: TLS 1.2 or later, chain and name checked, a user's own certificate list (ca_file), not checking only when asked. tests/nettest.c (a server with a certificate made at test time: plain, STARTTLS with an injected line, implicit TLS, a wrong name, an untrusted certificate, refused).
- 🟨 **TCP/IP and TLS on the Amiga** — amiga/net_amiga.c on bsdsocket.library (FIONBIO sockets, a non-blocking connect, WaitSelect with Ctrl-C as DN_EBREAK) and amiga/tls_amissl.c on AmiSSL 5 (TLS 1.2+, AmiSSL:Certs, host name checked, SNI), after Seafarer's; links with vbcc against the NDK's netinclude and the AmiSSL SDK (build.sh AMISSL_SDK). Missing: tried on an Amiga or in an emulator; names are looked up with a blocking gethostbyname; IPv4 only.
- ✅ **IMAP4rev1** — core/imapresp.c (responses, literals {n}/{n+}, bounded, fuzzed), core/imap.c: CAPABILITY, STARTTLS (required when asked), LOGIN, AUTHENTICATE PLAIN/LOGIN/XOAUTH2 (SASL-IR), ENABLE QRESYNC, LIST/LSUB with special-use folders (or their usual names), CREATE/RENAME/DELETE, SELECT with CONDSTORE/QRESYNC (VANISHED), UIDVALIDITY, UID FETCH (sizes first, small messages whole, big ones headers + BODYSTRUCTURE, bodies and parts <offset.length> on demand), UID SEARCH/ESEARCH, UID STORE, UID COPY/MOVE (COPYUID), APPEND (APPENDUID, LITERAL+/-), EXPUNGE/UID EXPUNGE, IDLE, Gmail's X-GM-LABELS as categories, IMAP4rev2-only servers; flags both ways through each folder's journal, deletions, sync.days. tests/test_imap.c (scripted), tests/e2e.c against tests/servers/mailserver.py (STARTTLS+CONDSTORE and TLS+QRESYNC+LITERAL+), tests/fuzz.c (responses and whole sessions).
- ✅ **SMTP submission** — core/smtp.c: EHLO, STARTTLS (required when asked) or TLS, AUTH PLAIN/LOGIN/XOAUTH2, SIZE, 8BITMIME, SMTPUTF8, DSN, PIPELINING, dot-stuffing; the Outbox (Bcc taken out, sent ones to Sent Items and up to the IMAP Sent folder, refused ones kept with the reason). tests/test_send.c, tests/e2e.c.
- ✅ **POP3** — core/pop3.c: STLS, USER/PASS, APOP, AUTH PLAIN/XOAUTH2, CAPA, UIDL (what came remembered in pop<N>.uidl), TOP for big messages and RETR when asked, leave on server, delete there after N days, rules on new mail (MailCraft hasn't it yet: #437). tests/test_send.c, tests/e2e.c.
- 🟨 **Account setup from the address** — core/autoconf.c: a built-in table (Gmail, Outlook.com, Yahoo, iCloud, GMX, Fastmail, AOL, mail.com, Zoho), Thunderbird's clientConfig/ISPDB documents (bounded XML, no plain-text servers), and when the user asks an HTTPS lookup of autoconfig.<domain> and .well-known (core/http.c). tests/test_setup.c, tests/e2e.c. Missing: MailCraft's DNS SRV (RFC 6186) and MX lookups.
- 🟨 **Send/Receive by itself, Work Offline, how far back mail is kept** — IDLE keeps a folder in step (DN_IMAP_IDLE, renewed every 25 minutes, NOOP without IDLE), changes made offline wait in the journal, sync.days keeps older mail on the server only. Missing: the timer for sync.minutes and the Work Offline switch (the interface's).
- 🟨 **OAuth 2.0 (Microsoft, Google)** — XOAUTH2 in IMAP, SMTP and POP3 with a token the caller gives (DnAuth.token; tests/test_imap.c `imap_resync`). Missing: getting the token (a browser sign-in; on the Amiga perhaps through IBrowse/AWeb and a pasted code). Undecided.
- ➖ **Microsoft Graph, Exchange Web Services, JMAP** — MailCraft's Microsoft- and browser-specific paths; Dispatch speaks the open protocols.
- ⬜ **Passwords kept safely** — never in store.txt (CLAUDE.md); the protocols take them per session (DnAuth) and wipe their copies after use. The Amiga has no keychain, so they are asked for once a session unless the user lets Dispatch keep them in a file of its own (the interface's choice).

### 2.6 Calendar, People and Tasks

- ✅ **iCalendar (.ics) in and out** — core/ical.c `dn_ical_read`/`dn_ical_write`: VEVENT, VTODO, VJOURNAL, VFREEBUSY, VALARM, VTIMEZONE (read into zones, written for the zones used), attendees and organizer, categories, classes, Outlook's busy status; unknown properties and components kept and written back; folded at 75 octets; hostile input bounded and fuzzed (tests/fuzzpim.c). tests/test_ical.c; tests/check_pim.py checks both ways against Python's icalendar.
- ✅ **Recurrence** — core/recur.c: every RRULE part (BYDAY with ordinals, BYMONTHDAY, BYYEARDAY, BYWEEKNO, BYSETPOS, COUNT/UNTIL, WKST, SECONDLY to YEARLY), RDATE, EXDATE, RECURRENCE-ID exceptions (moved, cancelled), all-day and floating times; 77 rules checked against python-dateutil (tests/recur_cases.h, tools/mkrecur.py), series in zones across their changes in tests/check_pim.py. tests/test_recur.c, tests/test_calendar.c `cal_instances`.
- ✅ **Time zones** — core/tzdata.c (tools/mktz.py from zoneinfo: every IANA zone and link with its current rules, and Windows' zone names as Outlook writes them), skipped and repeated hours as RFC 5545 has them; zones a file defines interned (`dn_zone_intern`). tests `recur_zones` (zoneinfo's offsets), `ical_zones`. Only the rules in force now: a time years before a zone last changed its rules may be an hour out unless its file brings a VTIMEZONE.
- 🟨 **Calendar views** — core/calendar.c: `dn_cal_instances` (several calendars overlaid), `dn_view_days`/`dn_view_step` (day, work week, week, month; Back, Forward), `dn_layout_days` (overlapping events side by side, the all-day band, events past midnight) and `dn_layout_month` (bars across days and weeks, lanes, "n more"); reminders (`dn_cal_reminders`, dismiss, snooze); this occurrence or the series (`dn_cal_change_occurrence`, `dn_cal_delete_occurrence`, `dn_cal_split`). tests/test_calendar.c. Missing: the drawing (phase 3).
- ✅ **Calendars in the store** — one .ics file per calendar, task list, notes and journal with `[calendar N]` sections (CLAUDE.md says why); import (by UID and SEQUENCE), export of a date range, a file opened as a read-only calendar, move and copy. tests `cal_store`, `cal_occurrences_and_files`.
- ✅ **Free/busy and Find a Time** — `dn_cal_freebusy` (merged, out of office over busy over tentative, declined meetings left out), VFREEBUSY both ways, `dn_find_times` for several people on workdays. tests `cal_freebusy_reminders_search`.
- ✅ **Meeting invitations and replies** — core/itip.c: the calendar a message carries (text/calendar or an .ics attachment), Accept, Tentative, Decline and Propose New Time (COUNTER) as a reply built through compose (DnCompose.calendar, a text/calendar alternative), invitations and cancellations as the organizer, REQUEST/REPLY/CANCEL applied to the calendar. tests/test_itip.c.
- ✅ **vCard (.vcf) 2.1/3.0/4.0 in and out** — core/vcard.c: quoted-printable and charsets (2.1), Apple's lists (3.0), KIND/MEMBER/data: photos/PREF (4.0); photos kept, linked ones never fetched; written as 3.0 or 4.0. tests/test_contacts.c `vcard_read_write`; tests/check_pim.py against vobject.
- ✅ **Contacts and contact groups** — core/contacts.c: address books as .vcf files with `[addressbook N]` sections, several addresses, phones and postal addresses, favourites, categories, lists (nested, loops stopped), search, Merge Duplicates, Add Sender to Contacts. tests `people_store`.
- ✅ **Tasks** — core/tasks.c: to-dos with start and due dates, importance, percentage, completion, recurrence (a done copy and the series moved on), Outlook's Follow Up dates, groups and filters, status reports; linked to the flagged message they came from by Message-ID (`dn_task_from_message`, `dn_task_sync_message`). tests/test_tasks.c.
- ✅ **Notes and journal** — `dn_note_new` (text, colour), `dn_journal_new` (activity, start, length) as VJOURNAL; MailCraft has them from .pst files. tests `tasks_messages_notes_journal`.
- ⬜ **CalDAV and CardDAV** — not built yet (MailCraft has them in part, crates/dav): an HTTP client over core/net.h with PROPFIND/REPORT, ETags and a test server; until then calendars and contacts travel as .ics and .vcf files.

### 2.7 The interface

- ⬜ **Outlook's layout** — the rail (Mail, Calendar, People, Tasks), folder pane with favourites, message list (one line or two, grouped), reading pane (right, bottom, off), ribbon (one row or three) with menus alongside it, all within 640x480. amiga/main.c is a stub window with the rail's buttons and menus.
- 🟨 **Interface languages** — English, German, French, Spanish and Italian through lang/strings.txt (16 strings so far); MailCraft has eleven.
- ⬜ **Themes, density, dark mode** — on the Amiga, MUI's own settings and the screen's palette.
- ⬜ **Undo and redo for everything** — MailCraft's engine.
- ⬜ **A message in a window of its own, several composers at once** — MUI windows.
- ⬜ **Pictures in HTML mail drawn** — cid: and data: pictures (PNG, JPEG, GIF) through datatypes; remote ones only when asked.

### 2.8 Security and privacy

- ✅ **Nothing in a message runs** — core/html.c drops scripts, event attributes, frames, objects, forms; links to javascript:, vbscript:, data:, file: are not links. tests `html_safety`.
- ✅ **Nothing is fetched** — pictures on the web are counted (DnDoc.remote), never downloaded by the core.
- ✅ **Attachment names cannot reach other places** — `dn_part_filename` strips paths, device names (':') and wildcards. tests `mime_signed_and_names`.
- ✅ **Certificates checked, no silent downgrade** — host/net_posix.c and amiga/tls_amissl.c; STARTTLS injection guarded in core/net.c; IMAP, SMTP and POP3 refuse to log in without TLS, fail when STARTTLS/STLS isn't offered, and refuse tls=none. tests/nettest.c, tests/test_imap.c `imap_resync`, tests/test_send.c `smtp_outbox`, tests/servers (servers that note any password before TLS).
- ✅ **No passwords in Dispatch's files** — the store keeps none (model.h, CLAUDE.md).
- ⬜ **Links show where they go** — the reading pane's job (DnDoc.links has the addresses).

### 2.9 Agents, control channel, command line

- ➖ **MCP server, JSON control channel, agents** — left out on purpose (as ARexx and scripting are in Ledger, Easel and Folio).
- ⬜ **A command line tool** — import, export and convert mailboxes from the Shell (like EaselConvert); the core has all it needs.
