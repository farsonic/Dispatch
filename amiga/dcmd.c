/*
 * dcmd.c - Dispatch's command table, icons, menus, ribbons, lists and context menus (dcmd.h).
 * One line per command: its number, its label as the menu shows it (Outlook's words), its
 * shortcut, its icon, its help (what the bubble and Tell Me show) and its flags. The rest only
 * names commands by number. The icons are Dispatch's own drawings in the family's icon language.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <string.h>
#include "dcmd.h"
#include "rich.h"
#include "cs_util.h"

const char *const dispatch_icons[] = {
  "ci R 1 3 14 12 L 1 3 8 9 L 8 9 14 3",                                                  /* MAIL: an envelope */
  "ci R 1 3 14 14 F 1 3 14 5 L 4 1 4 3 L 11 1 11 3 ca F 4 8 5 9 F 7 8 8 9 F 10 8 11 9 F 4 11 5 12",   /* CALENDAR */
  "ci O 7 4 3 P 4 2 14 3 9 11 9 12 14",                                                   /* PEOPLE: a head and shoulders */
  "ci R 1 1 14 14 cg L 3 7 5 9 L 5 9 9 4 ci L 10 6 13 6 L 3 12 13 12",                    /* TASKS: a ticked list */
  "ci R 1 5 12 14 L 1 5 6 10 L 6 10 12 5 ca L 13 1 13 6 L 11 3 15 3",                     /* NEWMAIL: an envelope and a plus */
  ">ci P 4 14 13 12 8 7 8 2 8 ca L 2 8 6 4 L 2 8 6 12",                                   /* REPLY: an arrow back */
  ">ci P 4 14 13 12 8 9 8 5 8 ca L 5 8 9 4 L 5 8 9 12 L 1 8 5 4 L 1 8 5 12",              /* REPLYALL: two arrows back */
  ">ci P 4 1 13 3 8 8 8 13 8 ca L 13 8 9 4 L 13 8 9 12",                                  /* FORWARD: an arrow on */
  "ci R 1 2 14 5 R 2 5 13 14 ca L 6 8 9 8",                                               /* ARCHIVE: a box with a lid */
  "ci R 3 4 12 14 L 1 4 14 4 L 6 2 9 2 co L 6 7 6 12 L 9 7 9 12",                         /* JUNK: a bin, orange */
  ">ci P 6 1 3 5 3 6 5 10 5 10 13 1 13 L 1 13 1 3 ca L 7 9 14 9 L 11 6 14 9 L 11 12 14 9",   /* MOVE: a folder and an arrow */
  "ci R 1 1 14 14 ca L 3 4 12 4 L 3 8 9 8 L 3 12 11 12 E 12 8 1",                         /* RULES: lines and a dot */
  "ca P 6 1 1 9 1 14 6 9 14 1 9 1 1 cw E 4 4 1",                                          /* CATEGORY: a tag */
  "ci R 1 4 14 13 L 1 4 8 9 L 8 9 14 4 ca E 13 3 2",                                      /* UNREAD: an envelope and a dot */
  "ci L 3 1 3 14 cr F 4 2 12 7",                                                          /* FLAG: a red flag */
  "cg L 2 8 6 12 L 6 12 13 4",                                                            /* FLAGDONE: a tick */
  "ci L 8 9 8 15 R 5 2 10 6 L 3 9 12 9 L 5 6 4 9 L 10 6 11 9",                            /* PIN */
  "ci O 7 8 6 L 7 8 7 4 L 7 8 10 10 ca L 11 1 14 1 L 14 1 11 4 L 11 4 14 4",               /* SNOOZE: a clock and a z */
  "ci P 7 3 11 4 5 7 3 8 3 11 5 12 11 3 11 L 6 13 9 13",                                  /* REMINDER: a bell */
  "ca L 4 2 4 13 L 1 10 4 13 L 7 10 4 13 ci L 11 13 11 2 L 8 5 11 2 L 14 5 11 2",         /* SENDRECV: arrows down and up */
  "ci R 4 5 11 10 L 6 1 6 5 L 9 1 9 5 L 7 10 7 14 cr L 1 14 14 1",                        /* OFFLINE: a plug, struck through */
  "ci P 6 1 3 5 3 6 5 14 5 14 13 1 13 L 1 13 1 3",                                        /* FOLDER */
  "ci P 6 1 3 5 3 6 5 11 5 11 13 1 13 L 1 13 1 3 ca L 13 1 13 6 L 11 3 15 3",             /* NEWFOLDER */
  "co P 11 8 1 10 6 14 6 11 9 12 14 8 11 4 14 5 9 2 6 6 6 8 1",                           /* FAVORITE: a star */
  "ci R 1 1 10 7 L 3 7 3 9 ca R 5 6 14 12 L 12 12 12 14",                                 /* CONVERSATION: two balloons */
  "ci R 1 2 14 13 L 8 2 8 13 ca F 9 3 13 12",                                             /* READPANE: a window, a pane at the right */
  "ci P 5 1 2 14 2 9 8 9 14 6 12 L 6 12 6 8 L 6 8 1 2",                                   /* FILTER: a funnel */
  "ci R 3 1 13 14 F 2 3 3 4 F 2 7 3 8 F 2 11 3 12 ca O 8 6 2 L 5 11 11 11",               /* ADDRBOOK: a book with a person */
  "ci P 6 11 5 11 12 8 14 5 12 5 3 8 1 L 8 1 9 3 L 9 3 9 10",                             /* ATTACH: a paper clip */
  "ci P 5 1 12 3 9 5 12 7 9 9 12 ca L 10 9 14 5 L 9 10 10 9",                             /* SIGNATURE: a scribble and a pen */
  "cr F 7 2 8 10 F 7 12 8 13",                                                            /* HIGH: a red ! */
  "ca L 8 2 8 13 L 4 9 8 13 L 12 9 8 13",                                                 /* LOW: an arrow down */
  ">ca P 4 1 7 14 2 6 13 1 7 L 6 13 6 9 L 6 9 14 2",                                      /* SEND: a paper dart */
  "ci R 2 1 11 14 ca L 7 12 14 5 L 6 13 7 12",                                            /* DRAFT: a page and a pencil */
  "ci O 8 8 6 O 8 6 2 L 4 12 6 10 L 6 10 10 10 L 10 10 12 12",                            /* ACCOUNT: a person in a ring */
  "ci R 1 4 11 14 F 1 4 11 6 L 4 2 4 4 L 8 2 8 4 ca L 13 1 13 6 L 11 3 15 3",             /* NEWAPPT: a calendar and a plus */
  "ci R 1 3 11 14 cg L 3 9 5 11 L 5 11 9 6 ca L 13 1 13 6 L 11 3 15 3",                   /* TASKNEW */
  "ci O 6 5 3 P 4 1 14 2 10 9 10 10 14 ca L 13 1 13 6 L 11 3 15 3",                       /* CONTACTNEW */
  "ci L 5 4 1 8 L 1 8 5 12 L 10 4 14 8 L 14 8 10 12 ca L 9 3 6 13",                       /* SOURCE: </> */
  "ci P 4 1 8 4 3 11 3 14 8 R 1 8 14 13 ca L 5 8 6 10 L 6 10 9 10 L 9 10 10 8",           /* INBOX: a tray */
  ">ci P 4 1 7 14 2 6 13 1 7 L 6 13 6 9 L 6 9 14 2",                                      /* SENT: a paper dart */
  "ci R 3 4 12 14 L 1 4 14 4 L 6 2 9 2 L 6 7 6 12 L 9 7 9 12",                            /* TRASH: a bin */
  "ci R 1 8 14 13 ca L 8 1 8 10 L 5 4 8 1 L 11 4 8 1",                                    /* OUTBOX: a tray and an arrow up */
  "ca F 1 2 14 3 ci L 3 6 14 6 L 3 9 14 9 ca F 1 12 14 13",                               /* GROUPS: headings and lines */
  "ci R 1 1 14 14 L 1 5 14 5 L 5 5 5 14",                                                 /* VIEW */
  "ci R 3 4 12 14 L 1 4 14 4 L 6 2 9 2 cy L 12 1 14 1 L 13 0 13 2",                       /* EMPTY: a bin and a sparkle */
  "ci R 1 3 14 14 F 1 3 14 5 L 4 1 4 3 L 11 1 11 3 ca F 6 8 9 11",                        /* TODAY */
  "ci R 1 2 14 14 ca F 2 3 13 5 ci L 1 9 14 9",                                           /* DAY */
  "ci R 1 2 14 14 L 5 2 5 14 L 10 2 10 14 ca F 6 3 9 13",                                 /* WEEK */
  "ci R 1 2 14 14 L 1 6 14 6 L 1 10 14 10 L 5 2 5 14 L 10 2 10 14",                       /* MONTH */
  "ci R 1 6 14 10 ca F 2 7 9 9",                                                          /* PROGRESS: a bar */
  "ci R 1 4 11 12 L 1 4 6 8 L 6 8 11 4 cg L 9 12 11 14 L 11 14 15 9",                     /* RECEIPT: an envelope and a tick */
  "ci R 1 6 9 14 L 1 6 5 10 L 5 10 9 6 ca O 11 5 4 L 11 5 11 3 L 11 5 13 5",              /* DELAY: an envelope and a clock */
  "ci P 6 1 3 5 3 6 5 14 5 14 13 1 13 L 1 13 1 3 ca O 8 9 2 L 10 11 12 13",               /* SEARCHFOLDER */
  "ci R 2 1 13 5 L 13 3 14 3 L 14 3 14 7 L 14 7 8 7 L 8 7 8 9 ca F 7 9 9 14",               /* PAINTER: a paint roller */
  "ci B A cr F 2 12 13 14",                                                               /* FONTCOLOR: A over a red bar */
  "ci P 5 9 1 13 5 7 11 3 7 9 1 L 3 7 2 10 L 2 10 5 11 cy F 1 12 14 14",                    /* HIGHLIGHT: a marker over yellow */
};
const char *const dispatch_icon_names[] = {
  "MAIL", "CALENDAR", "PEOPLE", "TASKS", "NEWMAIL", "REPLY", "REPLYALL", "FORWARD", "ARCHIVE", "JUNK", "MOVE", "RULES",
  "CATEGORY", "UNREAD", "FLAG", "FLAGDONE", "PIN", "SNOOZE", "REMINDER", "SENDRECV", "OFFLINE", "FOLDER", "NEWFOLDER",
  "FAVORITE", "CONVERSATION", "READPANE", "FILTER", "ADDRBOOK", "ATTACH", "SIGNATURE", "HIGH", "LOW", "SEND", "DRAFT",
  "ACCOUNT", "NEWAPPT", "TASKNEW", "CONTACTNEW", "SOURCE", "INBOX", "SENT", "TRASH", "OUTBOX", "GROUPS", "VIEW", "EMPTY",
  "TODAY", "DAY", "WEEK", "MONTH", "PROGRESS", "RECEIPT", "DELAY", "SEARCHFOLDER", "PAINTER", "FONTCOLOR", "HIGHLIGHT",
};

#define T CSC_TOGGLE
#define H CSC_HIDDEN
const CsCommand dispatch_commands[] = {
  /* ---- File */
  { ID_FILEPAGE,     "File",                      0,   0,              "Accounts, import and export, rules and options, on a page of their own.", CSC_NOSEARCH },
  { ID_INFO,         "Info",                      0,   CS_IC_INFO,     "The accounts, the mailbox and its size.", 0 },
  { ID_ACC_ADD,      "Add Account...",            0,   IC_ACCOUNT,     "Sets up another mail account.", 0 },
  { ID_ACC_EDIT,     "Account Settings...",       0,   CS_IC_OPTIONS,  "The servers, names and settings of an account.", 0 },
  { ID_ACC_REMOVE,   "Remove Account",            0,   CS_IC_DELETE,   "Removes an account and its mail from this computer.", 0 },
  { ID_STORE_OPEN,   "Open Mailbox...",           0,   CS_IC_OPEN,     "Opens another mail drawer.", 0 },
  { ID_STORE_SAVE,   "Save Mailbox",              0,   CS_IC_SAVE,     "Writes the mailbox's settings now (Dispatch saves as it goes).", 0 },
  { ID_STORE_SAVEAS, "Save Mailbox As...",        0,   CS_IC_SAVEAS,   "Writes every folder as an .mbox file into a drawer you choose.", 0 },
  { ID_IMPORT,       "Import...",                 0,   CS_IC_IMPORT,   "Brings in an .mbox or .eml file.", 0 },
  { ID_IMPORT_TREE,  "Import a Folder of Mailboxes...", 0, CS_IC_IMPORT, "Brings in every .mbox file of a drawer, each as a folder.", 0 },
  { ID_EXPORT_FOLDER, "Export Folder...",         0,   CS_IC_EXPORT,   "Writes the folder's mail to an .mbox file.", 0 },
  { ID_SAVE_MSG,     "Save Message As...",        0,   CS_IC_SAVEAS,   "Writes the message to an .eml file.", 0 },
  { ID_SAVE_ATTACH,  "Save Attachments...",       0,   IC_ATTACH,      "Writes the message's attachments to a drawer.", 0 },
  { ID_OPTIONS,      "Options...",                0,   CS_IC_OPTIONS,  "The language, the look, mail and reading settings.", 0 },
  { ID_SIGNATURES,   "Signatures...",             0,   IC_SIGNATURE,   "The words put under new messages and replies.", 0 },
  { ID_AUTOREPLY,    "Automatic Replies...",      0,   IC_REPLY,       "Answers each sender once while you are away (only while Dispatch runs).", 0 },
  { ID_REMOVE_ATTACH, "Remove Attachment",        0,   CS_IC_DELETE,   "Takes the attachment chosen off the message (it can't be brought back).", 0 },
  { ID_RULES,        "Rules and Alerts...",       0,   IC_RULES,       "Rules that file, flag and mark mail as it comes in.", 0 },
  { ID_ABOUT,        "About Dispatch...",         "?", CS_IC_ABOUT,    "Dispatch's version and licence.", 0 },
  { ID_QUIT,         "Quit",                      "Q", CS_IC_QUIT,     "Ends Dispatch.", 0 },
  { ID_OPEN_SHARED_CAL, "Open Shared Calendar...", 0,  IC_CALENDAR,    "Opens a calendar someone shares.", 0 },
  { ID_ACCOUNT_PAGE, "Account",            0,   IC_ACCOUNT,     "Dispatch's version, languages and licence.", 0 },
  { ID_EXPORT_CAL,   "Save Calendar...",          0,   CS_IC_EXPORT,   "Writes the calendar to an .ics file.", 0 },
  { ID_EXPORT_CONTACTS, "Export Contacts...",     0,   CS_IC_EXPORT,   "Writes the contacts to a .vcf file.", 0 },
  /* ---- Quick Access, Edit */
  { ID_UNDO,         "Undo",                      "Z", CS_IC_UNDO,     "Takes back the last change to messages.", 0 },
  { ID_REDO,         "Redo",                      "Y", CS_IC_REDO,     "Does again what Undo took back.", 0 },
  { ID_CUT,          "Cut",                       "X", CS_IC_CUT,      "Moves the selected text to the clipboard.", 0 },
  { ID_COPY,         "Copy",                      "C", CS_IC_COPY,     "Copies the selected text to the clipboard.", 0 },
  { ID_PASTE,        "Paste",                     "V", CS_IC_PASTE,    "Puts in the text the clipboard holds.", 0 },
  { ID_SELECTALL,    "Select All",                "A", CS_IC_SELECTALL, "Selects every message in the list.", 0 },
  { ID_TELLME,       "Tell Me...",                0,   CS_IC_SEARCH,   "Type what you want to do, and Dispatch finds the command.", 0 },
  { ID_KEYTIPS,      "Show KeyTips",              0,   CS_IC_HELP,     "A letter on each tab and tool: type it to choose the tool (also F10, or Alt).", 0 },
  /* ---- Home (Mail) */
  { ID_NEWMAIL,      "New Email",                 "N", IC_NEWMAIL,     "Starts a new message.", 0 },
  { ID_NEWMAIL_WINDOW, "New Email in a Window of Its Own", 0, IC_NEWMAIL, "Starts a new message in a window of its own.", 0 },
  { ID_NEWITEMS,     "New Items",                 0,   IC_NEWAPPT,     "A new appointment, meeting, contact or task.", 0 },
  { ID_NEWAPPT,      "New Appointment",           0,   IC_NEWAPPT,     "Puts a new appointment in the calendar.", 0 },
  { ID_NEWMEETING,   "New Meeting",               0,   IC_NEWAPPT,     "Invites people to a meeting.", 0 },
  { ID_NEWCONTACT,   "New Contact",               0,   IC_CONTACTNEW,  "Adds a person to your contacts.", 0 },
  { ID_NEWTASK,      "New Task",                  0,   IC_TASKNEW,     "Adds a task.", 0 },
  { ID_DELETE,       "Delete",                    "D", CS_IC_DELETE,   "Moves the selected messages to Deleted Items.", 0 },
  { ID_DELPERM,      "Permanently Delete",        0,   CS_IC_DELETE,   "Deletes the selected messages for good (it asks first).", 0 },
  { ID_ARCHIVE,      "Archive",                   0,   IC_ARCHIVE,     "Moves the selected messages to the Archive folder.", 0 },
  { ID_JUNKLIST,     "Junk",                      0,   IC_JUNK,        "Junk email: move it, block or trust its sender.", 0 },
  { ID_JUNK,         "Move to Junk",              "J", IC_JUNK,        "Moves the selected messages to Junk Email.", 0 },
  { ID_NOTJUNK,      "Not Junk",                  0,   IC_INBOX,       "Moves the selected messages back to the Inbox.", 0 },
  { ID_BLOCK,        "Block Sender",              0,   IC_JUNK,        "Mail from this sender goes to Junk Email from now on.", 0 },
  { ID_NEVERBLOCK,   "Never Block Sender",        0,   IC_INBOX,       "Mail from this sender is never treated as junk.", 0 },
  { ID_NEVERBLOCKDOM, "Never Block Sender's Domain", 0, IC_INBOX,      "Mail from this sender's domain is never treated as junk.", 0 },
  { ID_JUNKOPTS,     "Junk E-mail Options...",    0,   CS_IC_OPTIONS,  "The blocked and safe senders lists.", 0 },
  { ID_REPLY,        "Reply",                     "R", IC_REPLY,       "Answers the sender.", 0 },
  { ID_REPLYALL,     "Reply All",                 "L", IC_REPLYALL,    "Answers the sender and everyone else the message went to.", 0 },
  { ID_FORWARD,      "Forward",                   "F", IC_FORWARD,     "Sends the message on to someone else.", 0 },
  { ID_FWDATTACH,    "Forward as Attachment",     0,   IC_ATTACH,      "Sends the message on, whole, as an attachment.", 0 },
  { ID_REPLYMEETING, "Reply with Meeting",        0,   IC_NEWAPPT,     "Invites the message's people to a meeting.", 0 },
  { ID_REPLYDEL,     "Reply and Delete",          0,   IC_REPLY,       "Answers the sender and moves the message to Deleted Items.", 0 },
  { ID_MOVELIST,     "Move",                      0,   IC_MOVETO,        "Moves the selected messages to a folder.", 0 },
  { ID_MOVE,         "Move to Folder...",         "M", IC_MOVETO,        "Moves the selected messages to a folder you choose.", 0 },
  { ID_COPYTO,       "Copy to Folder...",         0,   CS_IC_COPY,     "Copies the selected messages to a folder you choose.", 0 },
  { ID_RULESLIST,    "Rules",                     0,   IC_RULES,       "Rules for mail like this.", 0 },
  { ID_RULE_CREATE,  "Create Rule...",            0,   IC_RULES,       "A new rule for messages like the selected one.", 0 },
  { ID_RULE_ALWAYS,  "Always Move Messages From...", 0, IC_MOVETO,       "A rule that moves this sender's mail to a folder.", 0 },
  { ID_RULE_DELETE,  "Delete Rule",               0,   CS_IC_DELETE,   "Removes a rule.", 0 },
  { ID_RULE_ENABLE,  "Enable Rule",               0,   CS_IC_TICK,     "Switches a rule on or off.", 0 },
  { ID_TOGGLEREAD,   "Unread/ Read",              0,   IC_UNREAD,      "Marks the selected messages read, or unread again.", 0 },
  { ID_MARKREAD,     "Mark as Read",              "K", IC_UNREAD,      "Marks the selected messages read.", 0 },
  { ID_MARKUNREAD,   "Mark as Unread",            "U", IC_UNREAD,      "Marks the selected messages unread.", 0 },
  { ID_CATLIST,      "Categorize",                0,   IC_CATEGORY,    "Gives the selected messages a colour category.", 0 },
  { ID_CLEARCATS,    "Clear All Categories",      0,   CS_IC_CLEAR,    "Takes every category off the selected messages.", 0 },
  { ID_CATS_ALL,     "All Categories...",         0,   IC_CATEGORY,    "The categories: new ones, their names and colours.", 0 },
  { ID_CAT_NEW,      "New Category...",           0,   IC_CATEGORY,    "Adds a colour category.", 0 },
  { ID_CAT_RENAME,   "Rename Category...",        0,   IC_CATEGORY,    "Gives a category another name.", 0 },
  { ID_CAT_DELETE,   "Delete Category",           0,   CS_IC_DELETE,   "Removes a category from the list and from every message.", 0 },
  { ID_FOLLOWLIST,   "Follow Up",                 0,   IC_FLAG,        "Flags the selected messages to deal with by a day.", 0 },
  { ID_FLAG_TODAY,   "Today",                     0,   IC_FLAG,        "Flags the messages for today.", 0 },
  { ID_FLAG_TOMORROW, "Tomorrow",                 0,   IC_FLAG,        "Flags the messages for tomorrow.", 0 },
  { ID_FLAG_THISWEEK, "This Week",                0,   IC_FLAG,        "Flags the messages for the end of this week.", 0 },
  { ID_FLAG_NEXTWEEK, "Next Week",                0,   IC_FLAG,        "Flags the messages for the end of next week.", 0 },
  { ID_FLAG_NODATE,  "No Date",                   0,   IC_FLAG,        "Flags the messages without a day.", 0 },
  { ID_FLAG_CUSTOM,  "Custom...",                 0,   IC_FLAG,        "Flags the messages for a day you choose.", 0 },
  { ID_FLAG,         "Flag Message",              "G", IC_FLAG,        "Flags the selected messages, or takes their flag off.", 0 },
  { ID_COMPLETE,     "Mark Complete",             0,   IC_FLAGDONE,    "Marks the selected messages' flags done.", 0 },
  { ID_CLEARFLAG,    "Clear Flag",                0,   CS_IC_CLEAR,    "Takes the flag off the selected messages.", 0 },
  { ID_REMINDER,     "Add Reminder...",           0,   IC_REMINDER,    "A reminder at the follow-up's time.", 0 },
  { ID_SNOOZELIST,   "Snooze",                    0,   IC_SNOOZE,      "Hides the selected messages until later.", 0 },
  { ID_SNOOZE_LATER, "Later Today",               0,   IC_SNOOZE,      "Back in three hours.", 0 },
  { ID_SNOOZE_TOMORROW, "Tomorrow Morning",       0,   IC_SNOOZE,      "Back at eight tomorrow.", 0 },
  { ID_SNOOZE_WEEKEND, "This Weekend",            0,   IC_SNOOZE,      "Back on Saturday morning.", 0 },
  { ID_SNOOZE_NEXTWEEK, "Next Week",              0,   IC_SNOOZE,      "Back on Monday morning.", 0 },
  { ID_PIN,          "Pin",                       "P", IC_PIN,         "Keeps the selected messages at the top of the folder.", T },
  { ID_ADDTASK,      "Add to Tasks",              0,   IC_TASKNEW,     "Makes a task of the selected message.", 0 },
  { ID_SEARCHPEOPLE, "Search People",             0,   IC_PEOPLE,      "Finds a person in your contacts.", 0 },
  { ID_ADDRBOOK,     "Address Book",              "B", IC_ADDRBOOK,    "Your contacts, to look up or write to.", 0 },
  { ID_FILTERLIST,   "Filter Email",              0,   IC_FILTER,      "Shows only some of the folder's messages.", 0 },
  { ID_FILTER_ALL,   "All",                       0,   IC_FILTER,      "Shows every message.", T },
  { ID_FILTER_UNREAD, "Unread",                   0,   IC_UNREAD,      "Shows only unread messages.", T },
  { ID_FILTER_FLAGGED, "Flagged",                 0,   IC_FLAG,        "Shows only flagged messages.", T },
  { ID_FILTER_ATTACH, "Has Attachments",          0,   IC_ATTACH,      "Shows only messages with attachments.", T },
  { ID_FILTER_IMPORTANT, "Important",             0,   IC_HIGH,        "Shows only messages of high importance.", T },
  { ID_FILTER_TOME,  "To Me",                     0,   IC_ACCOUNT,     "Shows only messages sent to you.", T },
  { ID_FILTER_CATEGORIZED, "Categorized",         0,   IC_CATEGORY,    "Shows only messages with a category.", T },
  { ID_FINDRELATED,  "Find Related Messages",     0,   IC_CONVERSATION, "The other messages of this conversation.", 0 },
  { ID_FROMSENDER,   "Messages from Sender",      0,   CS_IC_FIND,     "Every message from this sender.", 0 },
  { ID_ADDSENDER,    "Add Sender to Contacts",    0,   IC_CONTACTNEW,  "Adds the sender to your contacts.", 0 },
  { ID_VIEWSOURCE,   "View Source",               0,   IC_SOURCE,      "The message as it came, header and all.", 0 },
  { ID_RESEND,       "Resend Message",            0,   IC_SEND,        "Opens the message again to send it once more.", 0 },
  { ID_OPENMSG,      "Open",                      "O", CS_IC_OPEN,     "Opens the message in a window of its own (a draft to go on writing it).", 0 },
  /* ---- Send / Receive */
  { ID_SENDRECV,     "Send/Receive All Folders",  "S", IC_SENDRECV,    "Sends what waits in the Outbox and fetches new mail.", 0 },
  { ID_PROGRESS,     "Show Progress",             0,   IC_PROGRESS,    "What Send/Receive is doing.", 0 },
  { ID_CANCELALL,    "Cancel All",                0,   CS_IC_STOP,     "Stops Send/Receive.", 0 },
  { ID_OFFLINE,      "Work Offline",              0,   IC_OFFLINE,     "Dispatch doesn't connect to the servers until you switch this off.", T },
  /* ---- Folder */
  { ID_FOLDER_NEW,   "New Folder...",             0,   IC_NEWFOLDER,   "Makes a folder inside the selected one.", 0 },
  { ID_FOLDER_RENAME, "Rename Folder...",         0,   IC_FOLDER,      "Gives the folder another name.", 0 },
  { ID_FOLDER_MOVE,  "Move Folder...",            0,   IC_MOVETO,        "Puts the folder inside another.", 0 },
  { ID_FOLDER_DELETE, "Delete Folder",            0,   CS_IC_DELETE,   "Deletes the folder and its mail (it asks first).", 0 },
  { ID_FOLDER_GOTO,  "Go to Folder...",           0,   IC_FOLDER,      "Opens a folder by its name.", 0 },
  { ID_MARKALLREAD,  "Mark All as Read",          0,   IC_UNREAD,      "Marks every message in the folder read.", 0 },
  { ID_RUNRULES,     "Run Rules Now",             0,   IC_RULES,       "Runs the rules on the folder's messages.", 0 },
  { ID_EMPTY,        "Empty Folder",              0,   IC_EMPTY,       "Deletes every message in the folder for good (it asks first).", 0 },
  { ID_FAVORITE,     "Show in Favorites",         0,   IC_FAVORITE,    "Puts the folder at the top of the folder pane.", T },
  { ID_FOLDER_PROPS, "Folder Properties...",      0,   CS_IC_INFO,     "The folder's messages, size and settings.", 0 },
  { ID_COMPACT,      "Compact Folder",            0,   IC_ARCHIVE,     "Gives back the room deleted messages took on disk.", 0 },
  /* ---- View */
  { ID_VIEWLIST,     "Change View",               0,   IC_VIEW,        "How the message list is laid out.", 0 },
  { ID_VIEW_COMPACT, "Compact",                   0,   IC_VIEW,        "Two lines a message: sender and time, then the subject.", T },
  { ID_VIEW_SINGLE,  "Single",                    0,   IC_VIEW,        "One line a message, in columns.", T },
  { ID_VIEW_PREVIEW, "Preview",                   0,   IC_VIEW,        "Two lines a message and its first words.", T },
  { ID_RESETVIEW,    "Reset View",                0,   CS_IC_RECENT,   "The list as it was at first: by date, in groups.", 0 },
  { ID_CONVERSATIONS, "Show as Conversations",    0,   IC_CONVERSATION, "Messages of one conversation under one row.", T },
  { ID_PREVIEWLIST,  "Message Preview",           0,   IC_VIEW,        "How many lines of each message's first words show.", 0 },
  { ID_PREVIEW_OFF,  "Off",                       0,   IC_VIEW,        "No preview lines.", T },
  { ID_PREVIEW_1,    "1 Line",                    0,   IC_VIEW,        "One line of preview.", T },
  { ID_PREVIEW_2,    "2 Lines",                   0,   IC_VIEW,        "Two lines of preview.", T },
  { ID_PREVIEW_3,    "3 Lines",                   0,   IC_VIEW,        "Three lines of preview.", T },
  { ID_ARRANGELIST,  "Arrange By",                0,   CS_IC_SORT,     "The order of the list.", 0 },
  { ID_SORT_DATE,    "Date",                      0,   CS_IC_SORT,     "By the day it came.", T },
  { ID_SORT_FROM,    "From",                      0,   CS_IC_SORT,     "By sender.", T },
  { ID_SORT_TO,      "To",                        0,   CS_IC_SORT,     "By recipient.", T },
  { ID_SORT_SUBJECT, "Subject",                   0,   CS_IC_SORT,     "By subject.", T },
  { ID_SORT_SIZE,    "Size",                      0,   CS_IC_SORT,     "By size.", T },
  { ID_SORT_IMPORTANCE, "Importance",             0,   CS_IC_SORT,     "By importance.", T },
  { ID_SORT_FLAG,    "Flag: Due Date",            0,   CS_IC_SORT,     "By follow-up flag.", T },
  { ID_SORT_CATEGORY, "Categories",               0,   CS_IC_SORT,     "By category.", T },
  { ID_SORT_ATTACH,  "Attachments",               0,   CS_IC_SORT,     "With attachments, then without.", T },
  { ID_SORT_READ,    "Unread",                    0,   CS_IC_SORT,     "Unread first.", T },
  { ID_REVERSE,      "Reverse Sort",              0,   CS_IC_SORT,     "Turns the list's order over.", 0 },
  { ID_GROUPS,       "Show in Groups",            0,   IC_GROUPS,      "Headings such as Today, Yesterday, Last Week.", T },
  { ID_GROUPSLIST,   "Expand/Collapse",           0,   IC_GROUPS,      "Opens or closes the list's groups.", 0 },
  { ID_COLLAPSE_GROUP, "Collapse This Group",     0,   IC_GROUPS,      "Closes the group the selected message is in.", 0 },
  { ID_EXPAND_GROUP, "Expand This Group",         0,   IC_GROUPS,      "Opens the group the selected heading stands for.", 0 },
  { ID_COLLAPSE_ALL, "Collapse All Groups",       0,   IC_GROUPS,      "Closes every group.", 0 },
  { ID_EXPAND_ALL,   "Expand All Groups",         0,   IC_GROUPS,      "Opens every group.", 0 },
  { ID_FOLDERPANE,   "Folder Pane",               0,   CS_IC_PANE,     "Shows or hides the folders at the left.", T },
  { ID_READLIST,     "Reading Pane",              0,   IC_READPANE,    "Where the selected message is shown.", 0 },
  { ID_READ_RIGHT,   "Right",                     0,   IC_READPANE,    "The reading pane at the right of the list.", T },
  { ID_READ_BOTTOM,  "Bottom",                    0,   IC_READPANE,    "The reading pane under the list.", T },
  { ID_READ_OFF,     "Off",                       0,   IC_READPANE,    "No reading pane: messages open in windows of their own.", T },
  { ID_DENSITY,      "Use Tighter Spacing",       0,   IC_VIEW,        "Less room round each row of the list.", T },
  { ID_REMINDERS,    "Reminders Window",          0,   IC_REMINDER,    "The reminders due.", 0 },
  { ID_ZOOMLIST,     "Zoom",                      0,   CS_IC_ZOOMIN,   "The size of the reading pane's text.", 0 },
  { ID_ZOOM_SMALL,   "Smaller",                   0,   CS_IC_ZOOMOUT,  "Smaller text in the reading pane.", T },
  { ID_ZOOM_NORMAL,  "Normal",                    0,   CS_IC_ZOOM100,  "The reading pane's text at its usual size.", T },
  { ID_ZOOM_LARGE,   "Larger",                    0,   CS_IC_ZOOMIN,   "Larger text in the reading pane.", T },
  { ID_SIMPLIFIED,   "Simplified Ribbon",         0,   IC_VIEW,        "The ribbon as one row of tools, or the classic three.", T },
  { ID_MINIMISE,     "Collapse the Ribbon",       0,   CS_IC_ARROWUP,  "Only the ribbon's tabs are shown; click a tab to see its tools.", T },
  { ID_STATUSBAR,    "Status Bar",                0,   CS_IC_STATUSBAR, "Shows or hides the bar at the window's foot.", T },
  { ID_DARK,         "Dark Theme",                0,   CS_IC_DARK,     "Light letters on a dark background, or the other way round.", T },
  /* ---- Navigation */
  { ID_GO_MAIL,      "Mail",                      "1", IC_MAIL,        "Your mail.", T },
  { ID_GO_CAL,       "Calendar",                  "2", IC_CALENDAR,    "Your calendar.", T },
  { ID_GO_PEOPLE,    "People",                    "3", IC_PEOPLE,      "Your contacts.", T },
  { ID_GO_TASKS,     "Tasks",                     "4", IC_TASKS,       "Your tasks.", T },
  { ID_GO_NOTES,     "Notes...",                  "5", IC_TASKS,       "Your notes: short texts to keep.", 0 },
  /* ---- Search */
  { ID_SEARCH,       "Search Mailbox",            "E", CS_IC_FIND,     "Finds messages: words, or from:, subject:, has:attachment, is:unread ...", 0 },
  { ID_SCOPELIST,    "Search Scope",              0,   IC_SEARCHFOLDER, "Where the search looks.", 0 },
  { ID_SCOPE_FOLDER, "Current Folder",            0,   IC_FOLDER,      "Searches the folder shown.", T },
  { ID_SCOPE_SUB,    "Subfolders",                0,   IC_FOLDER,      "Searches the folder shown and the folders in it.", T },
  { ID_SCOPE_MAILBOX, "Current Mailbox",          0,   IC_ACCOUNT,     "Searches every folder of the account.", T },
  { ID_SCOPE_ALL,    "All Mailboxes",             0,   IC_MAIL,        "Searches every folder of every account.", T },
  { ID_CLOSESEARCH,  "Close Search",              0,   CS_IC_CROSS,    "Ends the search and shows the folder again.", 0 },
  { ID_REF_FROM,     "From",                      0,   IC_ACCOUNT,     "Only messages from someone (from:).", 0 },
  { ID_REF_SUBJECT,  "Subject",                   0,   CS_IC_FIND,     "Only messages whose subject has words (subject:).", 0 },
  { ID_REF_ATTACH,   "Has Attachments",           0,   IC_ATTACH,      "Only messages with attachments.", 0 },
  { ID_REF_CATEGORIZED, "Categorized",            0,   IC_CATEGORY,    "Only messages with a category.", 0 },
  { ID_REF_UNREAD,   "Unread",                    0,   IC_UNREAD,      "Only unread messages.", 0 },
  { ID_REF_FLAGGED,  "Flagged",                   0,   IC_FLAG,        "Only flagged messages.", 0 },
  { ID_REF_IMPORTANT, "Important",                0,   IC_HIGH,        "Only messages of high importance.", 0 },
  { ID_RECENTLIST,   "Recent Searches",           0,   CS_IC_RECENT,   "The last searches, to run again.", 0 },
  { ID_SERVERSEARCH, "More Results on the Server", 0,  IC_SENDRECV,    "Asks the server for more messages that match.", 0 },
  { ID_SEARCHING,    "Search",                    0,   0,              "", H },
  /* ---- Help */
  { ID_HELP,         "Help",                      0,   CS_IC_HELP,     "How Dispatch works (the README in Dispatch's drawer).", 0 },
  { ID_WHATSNEW,     "What's New",                0,   CS_IC_NOTE,     "What this version brings.", 0 },
  /* ---- the composer */
  { ID_C_SEND,       "Send",                      0  , IC_SEND,        "Sends the message.", 0 },
  { ID_C_SAVEDRAFT,  "Save Draft",                "W", CS_IC_SAVE,     "Keeps the message in Drafts to finish later.", 0 },
  { ID_C_DISCARD,    "Discard",                   0,   CS_IC_DELETE,   "Throws the message away (it asks first).", 0 },
  { ID_C_CLOSE,      "Close",                     0  , CS_IC_CLOSE,    "Closes the window (it offers to keep the draft).", 0 },
  { ID_C_CHECKNAMES, "Check Names",               0,   IC_ADDRBOOK,    "Checks every address and completes names you know.", 0 },
  { ID_C_ADDRBOOK,   "Address Book",              0,   IC_ADDRBOOK,    "Chooses recipients from your contacts.", 0 },
  { ID_C_ATTACH,     "Attach File...",            "I", IC_ATTACH,      "Attaches a file to the message.", 0 },
  { ID_C_REMOVEATT,  "Remove Attachment",         0,   CS_IC_DELETE,   "Takes the selected attachment off the message.", 0 },
  { ID_C_ATTACHITEM, "Attach Item...",            0,   IC_MAIL,        "Attaches a message from a folder.", 0 },
  { ID_C_SIGLIST,    "Signature",                 0,   IC_SIGNATURE,   "Puts in one of your signatures.", 0 },
  { ID_C_SIG_NONE,   "Signatures...",             0,   IC_SIGNATURE,   "Your signatures.", 0 },
  { ID_C_SIG_FIRST,  "(signature)",               0,   IC_SIGNATURE,   "", H },
  { ID_C_LINK,       "Link...",                   0,   CS_IC_LINK,     "Puts in a web address.", 0 },
  { ID_C_FOLLOWUP,   "Follow Up",                 0,   IC_FLAG,        "Flags the sent copy to follow up.", T },
  { ID_C_HIGH,       "High Importance",           0,   IC_HIGH,        "Marks the message important.", T },
  { ID_C_LOW,        "Low Importance",            0,   IC_LOW,         "Marks the message of low importance.", T },
  { ID_C_BCC,        "Bcc",                       0,   IC_ADDRBOOK,    "Shows the Bcc line: recipients the others don't see.", T },
  { ID_C_FROM,       "From",                      0,   IC_ACCOUNT,     "Shows the From line, to send from another account.", T },
  { ID_C_RECEIPT,    "Request a Read Receipt",    0,   IC_RECEIPT,     "Asks to be told when the message is read.", T },
  { ID_C_DELAY,      "Delay Delivery...",         0,   IC_DELAY,       "Keeps the message in the Outbox until a time you choose.", 0 },
  { ID_C_REPLYTO,    "Direct Replies To...",      0,   IC_REPLY,       "Where answers to the message should go.", 0 },
  { ID_C_PLAIN,      "Plain Text",                0,   CS_IC_NEW,      "The message as plain text (sent format=flowed).", T },
  { ID_C_HTML,       "HTML",                      0,   CS_IC_FONT,     "The message with formatting.", T },
  { ID_C_FIND,       "Find...",                   0  , CS_IC_FIND,     "Finds words in the message.", 0 },
  { ID_C_REPLACE,    "Replace...",                "H", CS_IC_REPLACE,  "Puts other words in place of the ones found.", 0 },
  { ID_C_WORDCOUNT,  "Word Count",                0,   CS_IC_WORDCOUNT, "Counts the message's words and characters.", 0 },
  { ID_C_DATETIME,   "Date & Time",               0,   CS_IC_DATE,     "Puts in today's date and the time.", 0 },
  { ID_C_SYMBOLLIST, "Symbol",                    0,   CS_IC_SYMBOL,   "Puts in a character the keyboard hasn't got.", 0 },
  { ID_C_PAINTER,    "Format Painter",            0,   IC_PAINTER, "Copies the formatting of the letters at the cursor; then select the text to give it to.", T },
  { ID_C_FONTLIST,   "Font",                      0,   CS_IC_FONT,     "The letters' typeface (HTML messages).", 0 },
  { ID_C_SIZELIST,   "Font Size",                 0,   CS_IC_GROW, "The letters' size in points (HTML messages).", 0 },
  { ID_C_COLORLIST,  "Font Color",                0,   IC_FONTCOLOR, "The letters' colour (HTML messages).", 0 },
  { ID_C_HILITELIST, "Text Highlight Color",      0,   IC_HIGHLIGHT, "Marks the text as with a highlighter pen (HTML messages).", 0 },
  { ID_C_BOLD,       "Bold",                      0,   CS_IC_BOLD,     "Bold letters (HTML messages).", T },
  { ID_C_ITALIC,     "Italic",                    0,   CS_IC_ITALIC,   "Slanted letters (HTML messages).", T },
  { ID_C_UNDERLINE,  "Underline",                 0,   CS_IC_UNDERLINE, "Underlined letters (HTML messages).", T },
  { ID_C_BULLETS,    "Bullets",                   0,   CS_IC_BULLETS,  "Makes the lines a bulleted list (in plain text, a bullet at the start).", T },
  { ID_C_NUMBERING,  "Numbering",                 0,   CS_IC_NUMBERS,  "Makes the lines a numbered list (in plain text, a number at the start).", T },
  { ID_C_CLEARFMT,   "Clear All Formatting",      0,   CS_IC_CLEAR,    "Plain letters again.", 0 },
  { ID_C_INDENT,     "Increase Indent",           0,   CS_IC_INDENT,   "Moves the lines in.", 0 },
  { ID_C_BUSINESSCARD, "Business Card",           0,   IC_CONTACTNEW,  "Attaches your own contact card (a .vcf file).", 0 },
  { ID_C_CALENDAR,   "Calendar",                  0,   IC_CALENDAR,    "Puts in your free times for the next days.", 0 },
  { ID_C_PICTURE,    "Pictures",                  0,   CS_IC_PICTURE,  "Puts a picture in the message (HTML messages).", 0 },
  { ID_C_POPOUT,     "Pop Out",                   0,   CS_IC_FULLSCREEN, "The message in a window of its own.", 0 },
  { ID_C_UNDO,       "Undo",                      0  , CS_IC_UNDO,     "Takes back the last change to the text.", 0 },
  { ID_C_REDO,       "Redo",                      0  , CS_IC_REDO,     "Does again what Undo took back.", 0 },
  { ID_C_SELECTALL,  "Select All",                0  , CS_IC_SELECTALL, "Selects the whole text.", 0 },
  /* ---- Calendar */
  { ID_CAL_NEWALLDAY, "New All Day Event",        0,   IC_NEWAPPT,     "An event that lasts the whole day.", 0 },
  { ID_CAL_NEWRECUR, "New Recurring Appointment", 0,   IC_NEWAPPT,     "An appointment that comes back.", 0 },
  { ID_CAL_TODAY,    "Today",                     0,   IC_TODAY,       "Shows today.", 0 },
  { ID_CAL_NEXT7,    "Next 7 Days",               0,   IC_WEEK,        "Shows the next seven days.", 0 },
  { ID_CAL_BACK,     "Back",                      0,   CS_IC_ARROWLEFT, "The days before.", 0 },
  { ID_CAL_FWD,      "Forward",                   0,   CS_IC_ARROWRIGHT, "The days after.", 0 },
  { ID_CAL_GOTO,     "Go to Date...",             0,   CS_IC_GOTO,     "Shows a day you choose.", 0 },
  { ID_CAL_DAY,      "Day",                       0,   IC_DAY,         "One day.", T },
  { ID_CAL_WORKWEEK, "Work Week",                 0,   IC_WEEK,        "Monday to Friday.", T },
  { ID_CAL_WEEK,     "Week",                      0,   IC_WEEK,        "The whole week.", T },
  { ID_CAL_MONTH,    "Month",                     0,   IC_MONTH,       "The whole month.", T },
  { ID_CAL_ADD,      "Add Calendar...",           0,   IC_CALENDAR,    "Adds a calendar.", 0 },
  { ID_CAL_REMOVE,   "Delete Calendar",           0,   CS_IC_DELETE,   "Removes a calendar.", 0 },
  { ID_CAL_OPEN,     "Open Calendar...",          0,   CS_IC_OPEN,     "Opens an .ics file as a calendar.", 0 },
  { ID_CAL_SUBSCRIBE, "Internet Calendars...",    0,   IC_SENDRECV,    "A calendar kept on the web.", 0 },
  { ID_CAL_SHOW,     "Show Calendar",             0,   IC_CALENDAR,    "Which calendars are shown.", T },
  { ID_CAL_OVERLAY,  "Overlay Mode",              0,   IC_CALENDAR,    "Calendars over one another.", T },
  { ID_CAL_EMAIL,    "Email Calendar...",         0,   IC_MAIL,        "Sends your calendar in a message.", 0 },
  { ID_CAL_SEARCH,   "Search Calendar",           0,   CS_IC_FIND,     "Finds appointments.", 0 },
  { ID_APPT_OPEN,    "Open Appointment",          0,   CS_IC_OPEN,     "Opens the appointment.", 0 },
  { ID_APPT_DELETE,  "Delete Appointment",        0,   CS_IC_DELETE,   "Deletes the appointment.", 0 },
  { ID_APPT_EDIT,    "Edit Series",               0,   IC_NEWAPPT,     "Opens the whole series to change it.", 0 },
  { ID_APPT_MOVE,    "Move Appointment...",       0,   IC_MOVETO,      "Gives the appointment another day and time.", 0 },
  { ID_APPT_DELOCC,  "Delete Occurrence",         0,   CS_IC_DELETE,   "Deletes only this occurrence of the series.", 0 },
  { ID_APPT_FORWARD, "Forward Appointment",       0,   IC_FORWARD,     "Sends the appointment in a message, as an iCalendar file.", 0 },
  { ID_APPT_SAVEICS, "Save as iCalendar...",      0,   CS_IC_EXPORT,   "Writes the appointment to an .ics file.", 0 },
  { ID_APPT_COPY,    "Copy to My Calendar",       0,   IC_CALENDAR,    "Copies it from a calendar you only read into your own.", 0 },
  { ID_APPT_FINDTIME, "Find a Time...",           0,   IC_WEEK,        "Times when you and those invited are free.", 0 },
  { ID_APPT_TRACKING, "Tracking...",              0,   IC_PEOPLE,      "Who has answered the meeting, and how.", 0 },
  { ID_APPT_INVITE,  "Invite Attendees...",       0,   IC_SEND,        "Sends the invitation (or its update) to the people invited.", 0 },
  { ID_APPT_CANCELMEET, "Cancel Meeting",         0,   CS_IC_CROSS,    "Tells those invited that the meeting is off.", 0 },
  { ID_APPT_CONTACT, "Contact Attendees",         0,   IC_NEWMAIL,     "Writes to the people invited.", 0 },
  { ID_APPT_SHOWASLIST, "Show As",                0,   IC_CALENDAR,    "How the time shows to others: free, busy ...", 0 },
  { ID_SHOWAS_FREE,  "Free",                      0,   IC_CALENDAR,    "The time shows as free.", T },
  { ID_SHOWAS_TENTATIVE, "Tentative",             0,   IC_CALENDAR,    "The time shows as tentative.", T },
  { ID_SHOWAS_BUSY,  "Busy",                      0,   IC_CALENDAR,    "The time shows as busy.", T },
  { ID_SHOWAS_OOF,   "Out of Office",             0,   IC_CALENDAR,    "The time shows as out of office.", T },
  { ID_SHOWAS_ELSEWHERE, "Working Elsewhere",     0,   IC_CALENDAR,    "The time shows as working elsewhere.", T },
  { ID_APPT_REMLIST, "Reminder",                  0,   IC_REMINDER,    "When you are reminded of it.", 0 },
  { ID_REM_NONE,     "None",                      0,   IC_REMINDER,    "No reminder.", T },
  { ID_REM_5,        "5 minutes",                 0,   IC_REMINDER,    "A reminder 5 minutes before.", T },
  { ID_REM_15,       "15 minutes",                0,   IC_REMINDER,    "A reminder 15 minutes before.", T },
  { ID_REM_30,       "30 minutes",                0,   IC_REMINDER,    "A reminder 30 minutes before.", T },
  { ID_REM_60,       "1 hour",                    0,   IC_REMINDER,    "A reminder an hour before.", T },
  { ID_REM_DAY,      "1 day",                     0,   IC_REMINDER,    "A reminder a day before.", T },
  { ID_APPT_RECUR,   "Recurrence...",             0,   IC_SNOOZE,      "Makes it come back: daily, weekly, monthly, yearly.", 0 },
  { ID_APPT_ZONES,   "Time Zones...",             0,   CS_IC_GOTO,     "The time zone its times are given in.", 0 },
  { ID_APPT_CATEGORIZE, "Categorize Appointment", 0,   IC_CATEGORY,    "Gives the appointment a colour category.", 0 },
  { ID_APPT_PRIVATE, "Private",                   0,   IC_PIN,         "Others who see your calendar don't see what it is.", T },
  { ID_APPT_HIGH,    "Important",                 0,   IC_HIGH,        "Marks the appointment of high importance.", T },
  { ID_CAL_REFRESH,  "Refresh Calendar",          0,   IC_SENDRECV,    "Fetches the Internet calendar again.", 0 },
  { ID_IMPORT_PIM,   "Import Calendar or Contacts...", 0, CS_IC_OPEN,  "Brings in an .ics or .vcf file.", 0 },
  /* ---- People */
  { ID_PPL_DELETE,   "Delete Contact",            0,   CS_IC_DELETE,   "Deletes the contact.", 0 },
  { ID_PPL_EMAIL,    "Email",                     0,   IC_NEWMAIL,     "Writes to the contact.", 0 },
  { ID_PPL_MEETING,  "Meeting",                   0,   IC_NEWAPPT,     "Invites the contact to a meeting.", 0 },
  { ID_PPL_EDIT,     "Edit Contact...",           0,   IC_PEOPLE,      "Changes the contact's details.", 0 },
  { ID_PPL_FAVORITE, "Add to Favorites",          0,   IC_FAVORITE,    "The contact at the top of the list.", T },
  { ID_PPL_FORWARD,  "Forward Contact",           0,   IC_FORWARD,     "Sends the contact's card in a message.", 0 },
  { ID_PPL_MERGE,    "Merge Duplicates",          0,   IC_PEOPLE,      "Joins contacts that share an address.", 0 },
  { ID_PPL_CATEGORIZE, "Categorize Contact",      0,   IC_CATEGORY,    "Gives the contact a colour category.", 0 },
  { ID_PPL_SEARCH,   "Search Contacts",           0,   CS_IC_FIND,     "Finds a contact.", 0 },
  { ID_PPL_NEWGROUP, "New Contact Group",         0,   IC_GROUPS,      "A list of people to write to at once.", 0 },
  /* ---- Meeting */
  { ID_MEET_ACCEPT,  "Accept",                    0,   IC_FLAGDONE,    "Accepts the meeting: it goes in your calendar and the organizer is told.", 0 },
  { ID_MEET_TENTATIVE, "Tentative",               0,   IC_NEWAPPT,     "Accepts the meeting for now: it shows as tentative.", 0 },
  { ID_MEET_DECLINE, "Decline",                   0,   CS_IC_CROSS,    "Declines the meeting and tells the organizer.", 0 },
  { ID_MEET_PROPOSE, "Propose New Time...",       0,   IC_WEEK,        "Answers tentatively and offers the organizer another time.", 0 },
  { ID_MEET_EMAIL,   "Respond with Email",        0,   IC_REPLY,       "Writes to the meeting's organizer.", 0 },
  /* ---- Tasks */
  { ID_TASK_DELETE,  "Delete Task",               0,   CS_IC_DELETE,   "Deletes the task.", 0 },
  { ID_TASK_COMPLETE, "Mark Task Complete",       0,   IC_FLAGDONE,    "Marks the task done.", 0 },
  { ID_TASK_REMOVE,  "Remove from List",          0,   CS_IC_CLEAR,    "Takes the task off the list (its message keeps its flag off).", 0 },
  { ID_TASK_EDIT,    "Edit Task...",              0,   IC_TASKS,       "Changes the task.", 0 },
  { ID_TASK_REPORT,  "Send Status Report",        0,   IC_SEND,        "Writes a message about the task.", 0 },
  { ID_TASK_TODAY,   "Due Today",                 0,   IC_FLAG,        "The task is due today.", 0 },
  { ID_TASK_TOMORROW, "Due Tomorrow",             0,   IC_FLAG,        "The task is due tomorrow.", 0 },
  { ID_TASK_THISWEEK, "Due This Week",            0,   IC_FLAG,        "The task is due this week.", 0 },
  { ID_TASK_NEXTWEEK, "Due Next Week",            0,   IC_FLAG,        "The task is due next week.", 0 },
  { ID_TASK_NODATE,  "No Due Date",               0,   IC_FLAG,        "The task has no day.", 0 },
  { ID_TASK_CUSTOM,  "Custom Due Date...",        0,   IC_FLAG,        "The task is due on a day you choose.", 0 },
  { ID_TASK_FILTERLIST, "Filter Tasks",           0,   IC_FILTER,      "Which tasks show.", 0 },
  { ID_TASK_F_ACTIVE, "Active",                   0,   IC_TASKS,       "Tasks not done.", T },
  { ID_TASK_F_ALL,   "All Tasks",                 0,   IC_TASKS,       "Every task.", T },
  { ID_TASK_F_COMPLETED, "Completed",             0,   IC_FLAGDONE,    "Tasks done.", T },
  { ID_TASK_F_TODAY, "Due Today",                 0,   IC_TODAY,       "Tasks due today.", T },
  { ID_TASK_F_OVERDUE, "Overdue",                 0,   IC_HIGH,        "Tasks past their day.", T },
  { ID_TASK_CATEGORIZE, "Categorize Task",        0,   IC_CATEGORY,    "Gives the task a colour category.", 0 },
  { ID_TASK_HIGH,    "High Importance",           0,   IC_HIGH,        "Marks the task important.", T },
  { ID_TASK_LOW,     "Low Importance",            0,   IC_LOW,         "Marks the task of low importance.", T },
  { ID_TASK_RECUR,   "Task Recurrence...",        0,   IC_SNOOZE,      "Makes the task come back.", 0 },
  /* ---- the classes' reports */
  { ID_LISTCHG, 0, 0, 0, 0, H }, { ID_LISTOPEN, 0, 0, 0, 0, H }, { ID_FOLDERCHG, 0, 0, 0, 0, H }, { ID_RAILCHG, 0, 0, 0, 0, H },
  { ID_STATUSCLICK, 0, 0, 0, 0, H }, { ID_BACKSTAGE, 0, 0, 0, 0, H }, { ID_SEARCHGO, 0, 0, 0, 0, H }, { ID_READLINK, 0, 0, 0, 0, H },
  { ID_ATTCLICK, 0, 0, 0, 0, H }, { ID_FOLDERDROP, 0, 0, 0, 0, H }, { ID_HEADERCLICK, 0, 0, 0, 0, H }, { ID_COMPOSE_EVENT, 0, 0, 0, 0, H },
  { ID_PIMCHG, 0, 0, 0, 0, H }, { ID_TIMER, 0, 0, 0, 0, H }, { ID_ESCAPE, 0, 0, 0, 0, H }, { ID_READHOVER, 0, 0, 0, 0, H },
  { ID_PIMOPEN, 0, 0, 0, 0, H }, { ID_APPT_SELECTED, 0, 0, 0, 0, H }, { ID_MEET_SELECTED, 0, 0, 0, 0, H }, { ID_READINVITE, 0, 0, 0, 0, H },
  { ID_DOUBLESTART, 0, 0, 0, 0, H },
};
const int dispatch_ncommands = (int)(sizeof dispatch_commands / sizeof dispatch_commands[0]);
#undef T
#undef H

/* ---------------------------------------------------------------- menus */
const CsMenuItem dispatch_menus[] = {
  CS_MENU("Project"),
  CS_ITEM(ID_NEWMAIL), CS_ITEM(ID_NEWMAIL_WINDOW), CS_BAR, CS_ITEM(ID_OPENMSG), CS_ITEM(ID_SAVE_MSG), CS_ITEM(ID_SAVE_ATTACH), CS_ITEM(ID_REMOVE_ATTACH), CS_BAR,
  CS_SUB("Import and Export"), CS_SUBITEM(ID_IMPORT), CS_SUBITEM(ID_IMPORT_TREE), CS_SUBITEM(ID_EXPORT_FOLDER), CS_SUBBAR,
  CS_SUBITEM(ID_IMPORT_PIM), CS_SUBITEM(ID_EXPORT_CAL), CS_SUBITEM(ID_EXPORT_CONTACTS),
  CS_SUB("Mailbox"), CS_SUBITEM(ID_STORE_OPEN), CS_SUBITEM(ID_STORE_SAVE), CS_SUBITEM(ID_STORE_SAVEAS), CS_SUBBAR,
  CS_SUBITEM(ID_OPEN_SHARED_CAL),
  CS_BAR, CS_ITEM(ID_INFO), CS_ITEM(ID_ACC_ADD), CS_ITEM(ID_ACC_EDIT), CS_ITEM(ID_ACC_REMOVE), CS_ITEM(ID_AUTOREPLY), CS_BAR,
  CS_ITEM(ID_RULES), CS_ITEM(ID_SIGNATURES), CS_ITEM(ID_OPTIONS), CS_BAR, CS_ITEM(ID_QUIT),
  CS_MENU("Edit"),
  CS_ITEM(ID_UNDO), CS_ITEM(ID_REDO), CS_BAR, CS_ITEM(ID_CUT), CS_ITEM(ID_COPY), CS_ITEM(ID_PASTE), CS_ITEM(ID_SELECTALL), CS_BAR,
  CS_ITEM(ID_TELLME), CS_ITEM(ID_KEYTIPS),
  CS_MENU("Message"),
  CS_ITEM(ID_REPLY), CS_ITEM(ID_REPLYALL), CS_ITEM(ID_FORWARD), CS_ITEM(ID_FWDATTACH), CS_ITEM(ID_REPLYDEL), CS_ITEM(ID_REPLYMEETING),
  CS_ITEM(ID_RESEND), CS_BAR,
  CS_ITEM(ID_DELETE), CS_ITEM(ID_DELPERM), CS_ITEM(ID_ARCHIVE),
  CS_SUB("Junk"), CS_SUBITEM(ID_JUNK), CS_SUBITEM(ID_NOTJUNK), CS_SUBBAR, CS_SUBITEM(ID_BLOCK), CS_SUBITEM(ID_NEVERBLOCK),
  CS_SUBITEM(ID_NEVERBLOCKDOM), CS_SUBBAR, CS_SUBITEM(ID_JUNKOPTS),
  CS_ITEM(ID_MOVE), CS_ITEM(ID_COPYTO), CS_BAR,
  CS_ITEM(ID_TOGGLEREAD), CS_ITEM(ID_MARKREAD), CS_ITEM(ID_MARKUNREAD), CS_ITEM(ID_PIN),
  CS_SUB("Follow Up"), CS_SUBITEM(ID_FLAG_TODAY), CS_SUBITEM(ID_FLAG_TOMORROW), CS_SUBITEM(ID_FLAG_THISWEEK), CS_SUBITEM(ID_FLAG_NEXTWEEK),
  CS_SUBITEM(ID_FLAG_NODATE), CS_SUBITEM(ID_FLAG_CUSTOM), CS_SUBBAR, CS_SUBITEM(ID_FLAG), CS_SUBITEM(ID_COMPLETE), CS_SUBITEM(ID_CLEARFLAG),
  CS_SUBITEM(ID_REMINDER), CS_SUBBAR, CS_SUBITEM(ID_ADDTASK),
  CS_SUB("Snooze"), CS_SUBITEM(ID_SNOOZE_LATER), CS_SUBITEM(ID_SNOOZE_TOMORROW), CS_SUBITEM(ID_SNOOZE_WEEKEND), CS_SUBITEM(ID_SNOOZE_NEXTWEEK),
  CS_SUB("Categorize"), CS_SUBITEM(ID_CATS_ALL), CS_SUBITEM(ID_CLEARCATS), CS_SUBBAR, CS_SUBITEM(ID_CAT_NEW), CS_SUBITEM(ID_CAT_RENAME),
  CS_SUBITEM(ID_CAT_DELETE),
  CS_SUB("Rules"), CS_SUBITEM(ID_RULE_CREATE), CS_SUBITEM(ID_RULE_ALWAYS), CS_SUBBAR, CS_SUBITEM(ID_RULE_ENABLE),
  CS_SUBITEM(ID_RULE_DELETE),
  CS_SUB("Meeting"), CS_SUBITEM(ID_MEET_ACCEPT), CS_SUBITEM(ID_MEET_TENTATIVE), CS_SUBITEM(ID_MEET_DECLINE), CS_SUBITEM(ID_MEET_PROPOSE),
  CS_SUBITEM(ID_MEET_EMAIL),
  CS_BAR, CS_ITEM(ID_FINDRELATED), CS_ITEM(ID_FROMSENDER), CS_ITEM(ID_ADDSENDER), CS_ITEM(ID_VIEWSOURCE), CS_BAR,
  /* (round 3) the composer's commands, for the message being written in the window in front */
  CS_SUB("New Email"), CS_SUBITEM(ID_C_SEND), CS_SUBITEM(ID_C_SAVEDRAFT), CS_SUBITEM(ID_C_DISCARD), CS_SUBITEM(ID_C_CLOSE), CS_SUBBAR,
  CS_SUBITEM(ID_C_CHECKNAMES), CS_SUBITEM(ID_C_ADDRBOOK), CS_SUBBAR, CS_SUBITEM(ID_C_FOLLOWUP), CS_SUBITEM(ID_C_HIGH), CS_SUBITEM(ID_C_LOW), CS_SUBBAR,
  CS_SUBITEM(ID_C_BCC), CS_SUBITEM(ID_C_FROM), CS_SUBITEM(ID_C_RECEIPT), CS_SUBITEM(ID_C_DELAY), CS_SUBITEM(ID_C_REPLYTO), CS_SUBBAR,
  CS_SUBITEM(ID_C_FIND), CS_SUBITEM(ID_C_REPLACE), CS_SUBITEM(ID_C_WORDCOUNT),
  CS_SUB("Insert"), CS_SUBITEM(ID_C_ATTACH), CS_SUBITEM(ID_C_ATTACHITEM), CS_SUBITEM(ID_C_REMOVEATT), CS_SUBBAR, CS_SUBITEM(ID_C_BUSINESSCARD),
  CS_SUBITEM(ID_C_CALENDAR), CS_SUBITEM(ID_C_PICTURE), CS_SUBITEM(ID_C_LINK), CS_SUBITEM(ID_C_SIG_NONE), CS_SUBITEM(ID_C_DATETIME),
  CS_SUB("Format Text"), CS_SUBITEM(ID_C_PLAIN), CS_SUBITEM(ID_C_HTML), CS_SUBBAR, CS_SUBITEM(ID_C_FONTLIST), CS_SUBITEM(ID_C_SIZELIST),
  CS_SUBITEM(ID_C_BOLD), CS_SUBITEM(ID_C_ITALIC), CS_SUBITEM(ID_C_UNDERLINE), CS_SUBITEM(ID_C_COLORLIST), CS_SUBITEM(ID_C_HILITELIST),
  CS_SUBITEM(ID_C_PAINTER), CS_SUBITEM(ID_C_CLEARFMT), CS_SUBBAR, CS_SUBITEM(ID_C_BULLETS), CS_SUBITEM(ID_C_NUMBERING), CS_SUBITEM(ID_C_INDENT),
  CS_MENU("Folder"),
  CS_ITEM(ID_FOLDER_NEW), CS_ITEM(ID_FOLDER_RENAME), CS_ITEM(ID_FOLDER_MOVE), CS_ITEM(ID_FOLDER_DELETE), CS_ITEM(ID_FOLDER_GOTO), CS_BAR,
  CS_ITEM(ID_MARKALLREAD), CS_ITEM(ID_RUNRULES), CS_ITEM(ID_EMPTY), CS_ITEM(ID_COMPACT), CS_BAR, CS_ITEM(ID_FAVORITE), CS_ITEM(ID_FOLDER_PROPS),
  CS_MENU("View"),
  CS_SUB("Change View"), CS_SUBITEM(ID_VIEW_COMPACT), CS_SUBITEM(ID_VIEW_SINGLE), CS_SUBITEM(ID_VIEW_PREVIEW), CS_SUBBAR, CS_SUBITEM(ID_RESETVIEW),
  CS_ITEM(ID_CONVERSATIONS), CS_ITEM(ID_GROUPS),
  CS_SUB("Arrange By"), CS_SUBITEM(ID_SORT_DATE), CS_SUBITEM(ID_SORT_FROM), CS_SUBITEM(ID_SORT_TO), CS_SUBITEM(ID_SORT_SUBJECT),
  CS_SUBITEM(ID_SORT_SIZE), CS_SUBITEM(ID_SORT_IMPORTANCE), CS_SUBITEM(ID_SORT_FLAG), CS_SUBITEM(ID_SORT_CATEGORY), CS_SUBITEM(ID_SORT_ATTACH),
  CS_SUBITEM(ID_SORT_READ), CS_SUBBAR, CS_SUBITEM(ID_REVERSE),
  CS_SUB("Message Preview"), CS_SUBITEM(ID_PREVIEW_OFF), CS_SUBITEM(ID_PREVIEW_1), CS_SUBITEM(ID_PREVIEW_2), CS_SUBITEM(ID_PREVIEW_3),
  CS_SUB("Expand/Collapse"), CS_SUBITEM(ID_COLLAPSE_GROUP), CS_SUBITEM(ID_EXPAND_GROUP), CS_SUBITEM(ID_COLLAPSE_ALL), CS_SUBITEM(ID_EXPAND_ALL),
  CS_SUB("Filter Email"), CS_SUBITEM(ID_FILTER_ALL), CS_SUBITEM(ID_FILTER_UNREAD), CS_SUBITEM(ID_FILTER_FLAGGED), CS_SUBITEM(ID_FILTER_ATTACH),
  CS_SUBITEM(ID_FILTER_IMPORTANT), CS_SUBITEM(ID_FILTER_TOME), CS_SUBITEM(ID_FILTER_CATEGORIZED),
  CS_BAR, CS_ITEM(ID_FOLDERPANE),
  CS_SUB("Reading Pane"), CS_SUBITEM(ID_READ_RIGHT), CS_SUBITEM(ID_READ_BOTTOM), CS_SUBITEM(ID_READ_OFF),
  CS_SUB("Zoom"), CS_SUBITEM(ID_ZOOM_SMALL), CS_SUBITEM(ID_ZOOM_NORMAL), CS_SUBITEM(ID_ZOOM_LARGE),
  CS_ITEM(ID_DENSITY), CS_ITEM(ID_STATUSBAR), CS_BAR, CS_ITEM(ID_SIMPLIFIED), CS_ITEM(ID_MINIMISE), CS_ITEM(ID_DARK), CS_BAR,
  CS_ITEM(ID_REMINDERS),
  CS_MENU("Go"),
  CS_ITEM(ID_GO_MAIL), CS_ITEM(ID_GO_CAL), CS_ITEM(ID_GO_PEOPLE), CS_ITEM(ID_GO_TASKS), CS_ITEM(ID_GO_NOTES), CS_BAR,
  CS_ITEM(ID_SEARCH), CS_ITEM(ID_CLOSESEARCH),
  CS_SUB("Search Scope"), CS_SUBITEM(ID_SCOPE_FOLDER), CS_SUBITEM(ID_SCOPE_SUB), CS_SUBITEM(ID_SCOPE_MAILBOX), CS_SUBITEM(ID_SCOPE_ALL),
  CS_SUB("Refine"), CS_SUBITEM(ID_REF_FROM), CS_SUBITEM(ID_REF_SUBJECT), CS_SUBITEM(ID_REF_ATTACH), CS_SUBITEM(ID_REF_CATEGORIZED),
  CS_SUBITEM(ID_REF_UNREAD), CS_SUBITEM(ID_REF_FLAGGED), CS_SUBITEM(ID_REF_IMPORTANT),
  CS_ITEM(ID_RECENTLIST), CS_ITEM(ID_SERVERSEARCH), CS_BAR, CS_ITEM(ID_SEARCHPEOPLE), CS_ITEM(ID_ADDRBOOK),
  CS_MENU("Send/Receive"),
  CS_ITEM(ID_SENDRECV), CS_ITEM(ID_PROGRESS), CS_ITEM(ID_CANCELALL), CS_BAR, CS_ITEM(ID_OFFLINE),
  CS_MENU("Calendar"),
  CS_ITEM(ID_NEWAPPT), CS_ITEM(ID_NEWMEETING), CS_ITEM(ID_CAL_NEWALLDAY), CS_ITEM(ID_CAL_NEWRECUR), CS_BAR,
  CS_ITEM(ID_CAL_TODAY), CS_ITEM(ID_CAL_NEXT7), CS_ITEM(ID_CAL_BACK), CS_ITEM(ID_CAL_FWD), CS_ITEM(ID_CAL_GOTO), CS_BAR,
  CS_ITEM(ID_CAL_DAY), CS_ITEM(ID_CAL_WORKWEEK), CS_ITEM(ID_CAL_WEEK), CS_ITEM(ID_CAL_MONTH), CS_BAR,
  CS_ITEM(ID_CAL_ADD), CS_ITEM(ID_CAL_REMOVE), CS_ITEM(ID_CAL_OPEN), CS_ITEM(ID_CAL_SUBSCRIBE), CS_ITEM(ID_CAL_SHOW), CS_ITEM(ID_CAL_OVERLAY),
  CS_ITEM(ID_CAL_REFRESH), CS_ITEM(ID_CAL_EMAIL), CS_ITEM(ID_CAL_SEARCH), CS_BAR,
  CS_SUB("Appointment"), CS_SUBITEM(ID_APPT_OPEN), CS_SUBITEM(ID_APPT_EDIT), CS_SUBITEM(ID_APPT_MOVE), CS_SUBITEM(ID_APPT_DELETE),
  CS_SUBITEM(ID_APPT_DELOCC), CS_SUBBAR, CS_SUBITEM(ID_APPT_FORWARD), CS_SUBITEM(ID_APPT_SAVEICS), CS_SUBITEM(ID_APPT_COPY), CS_SUBBAR,
  CS_SUBITEM(ID_APPT_RECUR), CS_SUBITEM(ID_APPT_ZONES), CS_SUBITEM(ID_APPT_CATEGORIZE), CS_SUBITEM(ID_APPT_PRIVATE), CS_SUBITEM(ID_APPT_HIGH),
  CS_SUB("Show As"), CS_SUBITEM(ID_SHOWAS_FREE), CS_SUBITEM(ID_SHOWAS_TENTATIVE), CS_SUBITEM(ID_SHOWAS_BUSY), CS_SUBITEM(ID_SHOWAS_OOF),
  CS_SUBITEM(ID_SHOWAS_ELSEWHERE),
  CS_SUB("Reminder"), CS_SUBITEM(ID_REM_NONE), CS_SUBITEM(ID_REM_5), CS_SUBITEM(ID_REM_15), CS_SUBITEM(ID_REM_30), CS_SUBITEM(ID_REM_60),
  CS_SUBITEM(ID_REM_DAY),
  CS_SUB("Attendees"), CS_SUBITEM(ID_APPT_FINDTIME), CS_SUBITEM(ID_APPT_TRACKING), CS_SUBBAR, CS_SUBITEM(ID_APPT_INVITE), CS_SUBITEM(ID_APPT_CANCELMEET),
  CS_SUBITEM(ID_APPT_CONTACT),
  CS_MENU("Contacts"),
  CS_ITEM(ID_NEWCONTACT), CS_ITEM(ID_PPL_NEWGROUP), CS_ITEM(ID_PPL_EDIT), CS_ITEM(ID_PPL_DELETE), CS_BAR, CS_ITEM(ID_PPL_EMAIL), CS_ITEM(ID_PPL_MEETING),
  CS_ITEM(ID_PPL_FORWARD), CS_BAR, CS_ITEM(ID_PPL_FAVORITE), CS_ITEM(ID_PPL_CATEGORIZE), CS_ITEM(ID_PPL_MERGE), CS_ITEM(ID_PPL_SEARCH),
  CS_MENU("Tasks"),
  CS_ITEM(ID_NEWTASK), CS_ITEM(ID_TASK_EDIT), CS_ITEM(ID_TASK_DELETE), CS_ITEM(ID_TASK_COMPLETE), CS_ITEM(ID_TASK_REMOVE),
  CS_ITEM(ID_TASK_REPORT), CS_ITEM(ID_TASK_RECUR), CS_BAR,
  CS_SUB("Due"), CS_SUBITEM(ID_TASK_TODAY), CS_SUBITEM(ID_TASK_TOMORROW), CS_SUBITEM(ID_TASK_THISWEEK), CS_SUBITEM(ID_TASK_NEXTWEEK),
  CS_SUBITEM(ID_TASK_NODATE), CS_SUBITEM(ID_TASK_CUSTOM),
  CS_SUB("Filter Tasks"), CS_SUBITEM(ID_TASK_F_ACTIVE), CS_SUBITEM(ID_TASK_F_ALL), CS_SUBITEM(ID_TASK_F_COMPLETED), CS_SUBITEM(ID_TASK_F_TODAY),
  CS_SUBITEM(ID_TASK_F_OVERDUE),
  CS_ITEM(ID_TASK_CATEGORIZE), CS_ITEM(ID_TASK_HIGH), CS_ITEM(ID_TASK_LOW),
  CS_MENU("Help"),
  CS_ITEM(ID_HELP), CS_ITEM(ID_WHATSNEW), CS_BAR, CS_ITEM(ID_ABOUT),
  CS_MENUEND
};

/* ---------------------------------------------------------------- lists */
#define NLISTS 32
#define LISTMAX 24
static struct { unsigned long id; const char *lab[LISTMAX + 1]; unsigned long to[LISTMAX]; int n; char own[LISTMAX][48]; } lists[NLISTS];
static int nlists;
static void def_list(unsigned long id, const unsigned long *to, int n)
{
  int i;
  if (nlists >= NLISTS) return;
  lists[nlists].id = id;
  for (i = 0; i < n && i < LISTMAX; i++) {
    const CsCommand *c = cs_cmd_find(to[i]);
    lists[nlists].to[i] = to[i];
    lists[nlists].lab[i] = c && c->label ? c->label : "";
  }
  lists[nlists].lab[i] = NULL;
  lists[nlists].n = i;
  nlists++;
}
static int find_list(unsigned long id) { int i; for (i = 0; i < nlists; i++) if (lists[i].id == id) return i; return -1; }
const char *const *dc_list(unsigned long id) { int i = find_list(id); return i >= 0 ? lists[i].lab : NULL; }
unsigned long dc_list_target(unsigned long id, long value)
{
  int i = find_list(id);
  if (i < 0) return id;
  if (value < 0 || value >= lists[i].n) {
    /* the button itself: the list's usual entry */
    switch (id) {
    case ID_JUNKLIST: return ID_JUNK;
    case ID_FOLLOWLIST: return ID_FLAG;
    case ID_MOVELIST: return ID_MOVE;
    case ID_SNOOZELIST: return ID_SNOOZE_TOMORROW;
    case ID_RULESLIST: return ID_RULE_CREATE;
    case ID_CATLIST: return ID_CATS_ALL;
    case ID_FILTERLIST: return ID_FILTER_UNREAD;
    case ID_NEWITEMS: return ID_NEWAPPT;
    case ID_APPT_SHOWASLIST: return ID_SHOWAS_BUSY;
    case ID_APPT_REMLIST: return ID_REM_15;
    }
    return lists[i].n ? lists[i].to[0] : id;
  }
  return lists[i].to[value];
}
void dc_set_list(unsigned long id, const char *const *labels, const unsigned long *ids, int n)
{
  int i = find_list(id), k;
  if (i < 0) { if (nlists >= NLISTS) return; i = nlists++; lists[i].id = id; }
  for (k = 0; k < n && k < LISTMAX; k++) {
    cs_strlcpy(lists[i].own[k], labels[k], sizeof lists[i].own[k]);
    lists[i].lab[k] = lists[i].own[k];
    lists[i].to[k] = ids[k];
  }
  lists[i].lab[k] = NULL;
  lists[i].n = k;
}

static const unsigned long l_newitems[] = { ID_NEWAPPT, ID_NEWMEETING, ID_NEWCONTACT, ID_PPL_NEWGROUP, ID_NEWTASK, ID_NEWMAIL_WINDOW };
static const unsigned long l_showas[] = { ID_SHOWAS_FREE, ID_SHOWAS_TENTATIVE, ID_SHOWAS_BUSY, ID_SHOWAS_OOF, ID_SHOWAS_ELSEWHERE };
static const unsigned long l_rem[] = { ID_REM_NONE, ID_REM_5, ID_REM_15, ID_REM_30, ID_REM_60, ID_REM_DAY };
static const unsigned long l_junk[] = { ID_JUNK, ID_NOTJUNK, ID_BLOCK, ID_NEVERBLOCK, ID_NEVERBLOCKDOM, ID_JUNKOPTS };
static const unsigned long l_move[] = { ID_MOVE, ID_COPYTO };
static const unsigned long l_rules[] = { ID_RULE_CREATE, ID_RULE_ALWAYS, ID_RULES };
static const unsigned long l_cats[] = { ID_CATS_ALL, ID_CLEARCATS, ID_CAT_NEW };
static const unsigned long l_follow[] = { ID_FLAG_TODAY, ID_FLAG_TOMORROW, ID_FLAG_THISWEEK, ID_FLAG_NEXTWEEK, ID_FLAG_NODATE, ID_FLAG_CUSTOM,
                                          ID_REMINDER, ID_COMPLETE, ID_CLEARFLAG, ID_ADDTASK };
static const unsigned long l_snooze[] = { ID_SNOOZE_LATER, ID_SNOOZE_TOMORROW, ID_SNOOZE_WEEKEND, ID_SNOOZE_NEXTWEEK };
static const unsigned long l_filter[] = { ID_FILTER_ALL, ID_FILTER_UNREAD, ID_FILTER_FLAGGED, ID_FILTER_ATTACH, ID_FILTER_IMPORTANT,
                                          ID_FILTER_TOME, ID_FILTER_CATEGORIZED };
static const unsigned long l_view[] = { ID_VIEW_COMPACT, ID_VIEW_SINGLE, ID_VIEW_PREVIEW };
static const unsigned long l_preview[] = { ID_PREVIEW_OFF, ID_PREVIEW_1, ID_PREVIEW_2, ID_PREVIEW_3 };
static const unsigned long l_arrange[] = { ID_SORT_DATE, ID_SORT_FROM, ID_SORT_TO, ID_SORT_SUBJECT, ID_SORT_SIZE, ID_SORT_IMPORTANCE,
                                           ID_SORT_FLAG, ID_SORT_CATEGORY, ID_SORT_ATTACH, ID_SORT_READ };
static const unsigned long l_groups[] = { ID_COLLAPSE_GROUP, ID_EXPAND_GROUP, ID_COLLAPSE_ALL, ID_EXPAND_ALL };
static const unsigned long l_read[] = { ID_READ_RIGHT, ID_READ_BOTTOM, ID_READ_OFF };
static const unsigned long l_zoom[] = { ID_ZOOM_SMALL, ID_ZOOM_NORMAL, ID_ZOOM_LARGE };
static const unsigned long l_scope[] = { ID_SCOPE_FOLDER, ID_SCOPE_SUB, ID_SCOPE_MAILBOX, ID_SCOPE_ALL };
static const unsigned long l_taskf[] = { ID_TASK_F_ACTIVE, ID_TASK_F_ALL, ID_TASK_F_COMPLETED, ID_TASK_F_TODAY, ID_TASK_F_OVERDUE };
static const unsigned long l_sig[] = { ID_C_SIG_NONE };
static const unsigned long l_recent[] = { ID_SEARCH };
/* the Symbol list's entries are the characters themselves (Latin-1); ID_C_SYMBOLLIST's value says which */
static const char *const symbols[] = { "\251", "\256", "\247", "\266", "\260", "\261", "\327", "\367", "\274", "\275", "\276",
                                       "\243", "\245", "\242", "\253", "\273", NULL };

/* ---------------------------------------------------------------- ribbons */
#define B(id)      { CSK_BUTTON, CSZ_SMALL, 0, (id), NULL, 0, NULL }
#define BL(id)     { CSK_BUTTON, CSZ_LARGE, 0, (id), NULL, 0, NULL }
#define BN(id)     { CSK_BUTTON, CSZ_SMALL, CSF_NEWCOL, (id), NULL, 0, NULL }
#define D(id)      { CSK_DROP, CSZ_SMALL, 0, (id), NULL, 0, NULL }
#define DN(id)     { CSK_DROP, CSZ_SMALL, CSF_NEWCOL, (id), NULL, 0, NULL }
#define DL(id)     { CSK_DROP, CSZ_LARGE, 0, (id), NULL, 0, NULL }
#define S(id)      { CSK_SPLIT, CSZ_SMALL, 0, (id), NULL, 0, NULL }
#define SL(id)     { CSK_SPLIT, CSZ_LARGE, 0, (id), NULL, 0, NULL }
#define C(id)      { CSK_CHECK, CSZ_SMALL, 0, (id), NULL, 0, NULL }
#define G(name, a) { name, CS_RB_ITEMS(a) }

/* Mail: Home */
static CsRbItem h_new[] = { BL(ID_NEWMAIL), D(ID_NEWITEMS) };
static CsRbItem h_del[] = { BL(ID_DELETE), BL(ID_ARCHIVE), S(ID_JUNKLIST), B(ID_DELPERM) };
static CsRbItem h_resp[] = { BL(ID_REPLY), BL(ID_REPLYALL), BL(ID_FORWARD), B(ID_FWDATTACH), B(ID_REPLYDEL), B(ID_REPLYMEETING) };
static CsRbItem h_move[] = { DL(ID_MOVELIST), B(ID_COPYTO), D(ID_RULESLIST) };
static CsRbItem h_tags[] = { B(ID_TOGGLEREAD), D(ID_CATLIST), S(ID_FOLLOWLIST), BN(ID_PIN), D(ID_SNOOZELIST) };
static CsRbItem h_find[] = { B(ID_SEARCHPEOPLE), B(ID_ADDRBOOK), D(ID_FILTERLIST) };
static CsRbItem h_act[] = { B(ID_VIEWSOURCE), B(ID_ADDSENDER), B(ID_RESEND), BN(ID_MEET_ACCEPT), B(ID_MEET_TENTATIVE), B(ID_MEET_DECLINE) };
static const CsRbGroup g_home[] = { G("New", h_new), G("Delete", h_del), G("Respond", h_resp), G("Move", h_move), G("Tags", h_tags),
                                    G("Find", h_find), G("Actions", h_act) };
/* Send / Receive */
static CsRbItem s_sr[] = { BL(ID_SENDRECV) };
static CsRbItem s_dl[] = { B(ID_PROGRESS), B(ID_CANCELALL) };
static CsRbItem s_pref[] = { BL(ID_OFFLINE) };
static const CsRbGroup g_sendrecv[] = { G("Send & Receive", s_sr), G("Download", s_dl), G("Preferences", s_pref) };
/* Folder */
static CsRbItem f_new[] = { BL(ID_FOLDER_NEW) };
static CsRbItem f_act[] = { B(ID_FOLDER_RENAME), B(ID_FOLDER_MOVE), B(ID_FOLDER_DELETE), BN(ID_FOLDER_GOTO), B(ID_SELECTALL) };
static CsRbItem f_clean[] = { B(ID_MARKALLREAD), B(ID_RUNRULES), B(ID_EMPTY), BN(ID_COMPACT) };
static CsRbItem f_fav[] = { BL(ID_FAVORITE) };
static CsRbItem f_prop[] = { BL(ID_FOLDER_PROPS) };
static const CsRbGroup g_folder[] = { G("New", f_new), G("Actions", f_act), G("Clean Up", f_clean), G("Favorites", f_fav), G("Properties", f_prop) };
/* View */
static CsRbItem v_cur[] = { DL(ID_VIEWLIST), B(ID_RESETVIEW) };
static CsRbItem v_msg[] = { C(ID_CONVERSATIONS) };
static CsRbItem v_arr[] = { D(ID_ARRANGELIST), B(ID_REVERSE), C(ID_GROUPS), DN(ID_GROUPSLIST), D(ID_PREVIEWLIST) };
static CsRbItem v_lay[] = { C(ID_FOLDERPANE), D(ID_READLIST), C(ID_DENSITY), BN(ID_SIMPLIFIED), C(ID_STATUSBAR), C(ID_DARK) };
static CsRbItem v_win[] = { B(ID_REMINDERS), D(ID_ZOOMLIST) };
static const CsRbGroup g_view[] = { G("Current View", v_cur), G("Messages", v_msg), G("Arrangement", v_arr), G("Layout", v_lay), G("Window", v_win) };
/* Help */
static CsRbItem hp_help[] = { BL(ID_HELP), B(ID_WHATSNEW), B(ID_KEYTIPS), B(ID_ABOUT) };
static const CsRbGroup g_help[] = { G("Help", hp_help) };
/* Search (shown while searching) */
static CsRbItem q_scope[] = { DL(ID_SCOPELIST) };
static CsRbItem q_ref[] = { B(ID_REF_FROM), B(ID_REF_SUBJECT), B(ID_REF_ATTACH), BN(ID_REF_CATEGORIZED), B(ID_REF_UNREAD), B(ID_REF_FLAGGED),
                            BN(ID_REF_IMPORTANT) };
static CsRbItem q_res[] = { B(ID_SERVERSEARCH) };
static CsRbItem q_opt[] = { D(ID_RECENTLIST) };
static CsRbItem q_close[] = { BL(ID_CLOSESEARCH) };
static const CsRbGroup g_search[] = { G("Scope", q_scope), G("Refine", q_ref), G("Results", q_res), G("Options", q_opt), G("Close", q_close) };

static const CsRbTab t_mail[] = {
  { "Home", CS_RB_ITEMS(g_home), 0 }, { "Send / Receive", CS_RB_ITEMS(g_sendrecv), 0 }, { "Folder", CS_RB_ITEMS(g_folder), 0 },
  { "View", CS_RB_ITEMS(g_view), 0 }, { "Help", CS_RB_ITEMS(g_help), 0 }, { "Search", CS_RB_ITEMS(g_search), ID_SEARCHING },
};
/* Calendar: Home */
static CsRbItem c_new[] = { BL(ID_NEWAPPT), B(ID_NEWMEETING), B(ID_CAL_NEWALLDAY), B(ID_CAL_NEWRECUR) };
static CsRbItem c_go[] = { BL(ID_CAL_TODAY), B(ID_CAL_NEXT7), B(ID_CAL_BACK), B(ID_CAL_FWD), BN(ID_CAL_GOTO) };
static CsRbItem c_arr[] = { BL(ID_CAL_DAY), BL(ID_CAL_WORKWEEK), BL(ID_CAL_WEEK), BL(ID_CAL_MONTH) };
static CsRbItem c_man[] = { B(ID_CAL_ADD), B(ID_CAL_REMOVE), B(ID_CAL_OPEN), BN(ID_CAL_SUBSCRIBE), B(ID_CAL_REFRESH), C(ID_CAL_SHOW), BN(ID_CAL_OVERLAY) };
static CsRbItem c_share[] = { B(ID_CAL_EMAIL), B(ID_CAL_SEARCH) };
static const CsRbGroup g_cal[] = { G("New", c_new), G("Go To", c_go), G("Arrange", c_arr), G("Manage Calendars", c_man), G("Share", c_share) };
/* Calendar: Appointment and Meeting (shown while an appointment, or someone else's meeting, is selected) */
static CsRbItem a_act[] = { BL(ID_APPT_OPEN), B(ID_APPT_EDIT), B(ID_APPT_MOVE), B(ID_APPT_DELETE), BN(ID_APPT_DELOCC), B(ID_APPT_FORWARD),
                            B(ID_APPT_SAVEICS), BN(ID_APPT_COPY) };
static CsRbItem a_show[] = { B(ID_APPT_FINDTIME), B(ID_APPT_TRACKING) };
static CsRbItem a_att[] = { B(ID_APPT_INVITE), B(ID_APPT_CANCELMEET), B(ID_APPT_CONTACT) };
static CsRbItem a_opt[] = { D(ID_APPT_SHOWASLIST), D(ID_APPT_REMLIST), B(ID_APPT_RECUR), BN(ID_APPT_ZONES) };
static CsRbItem a_tags[] = { B(ID_APPT_CATEGORIZE), B(ID_APPT_PRIVATE), B(ID_APPT_HIGH) };
static const CsRbGroup g_appt[] = { G("Actions", a_act), G("Show", a_show), G("Attendees", a_att), G("Options", a_opt), G("Tags", a_tags) };
static CsRbItem e_resp[] = { BL(ID_MEET_ACCEPT), BL(ID_MEET_TENTATIVE), BL(ID_MEET_DECLINE), B(ID_MEET_PROPOSE), B(ID_MEET_EMAIL) };
static const CsRbGroup g_meet[] = { G("Respond", e_resp), G("Show", a_show) };
static const CsRbTab t_cal[] = {
  { "Home", CS_RB_ITEMS(g_cal), 0 }, { "Send / Receive", CS_RB_ITEMS(g_sendrecv), 0 }, { "View", CS_RB_ITEMS(g_view), 0 }, { "Help", CS_RB_ITEMS(g_help), 0 },
  { "Appointment", CS_RB_ITEMS(g_appt), ID_APPT_SELECTED }, { "Meeting", CS_RB_ITEMS(g_meet), ID_MEET_SELECTED },
};
/* People: Home */
static CsRbItem p_new[] = { BL(ID_NEWCONTACT), B(ID_PPL_NEWGROUP) };
static CsRbItem p_del[] = { BL(ID_PPL_DELETE) };
static CsRbItem p_com[] = { BL(ID_PPL_EMAIL), B(ID_PPL_MEETING) };
static CsRbItem p_act[] = { B(ID_PPL_EDIT), B(ID_PPL_FAVORITE), B(ID_PPL_FORWARD), BN(ID_PPL_MERGE) };
static CsRbItem p_tags[] = { B(ID_PPL_CATEGORIZE) };
static CsRbItem p_find[] = { B(ID_PPL_SEARCH), B(ID_ADDRBOOK) };
static const CsRbGroup g_ppl[] = { G("New", p_new), G("Delete", p_del), G("Communicate", p_com), G("Actions", p_act), G("Tags", p_tags), G("Find", p_find) };
static const CsRbTab t_ppl[] = {
  { "Home", CS_RB_ITEMS(g_ppl), 0 }, { "Send / Receive", CS_RB_ITEMS(g_sendrecv), 0 }, { "View", CS_RB_ITEMS(g_view), 0 }, { "Help", CS_RB_ITEMS(g_help), 0 },
};
/* Tasks: Home */
static CsRbItem k_new[] = { BL(ID_NEWTASK) };
static CsRbItem k_del[] = { BL(ID_TASK_DELETE) };
static CsRbItem k_man[] = { BL(ID_TASK_COMPLETE), B(ID_TASK_REMOVE), B(ID_TASK_EDIT), BN(ID_TASK_REPORT), B(ID_TASK_RECUR) };
static CsRbItem k_fol[] = { B(ID_TASK_TODAY), B(ID_TASK_TOMORROW), B(ID_TASK_THISWEEK), BN(ID_TASK_NEXTWEEK), B(ID_TASK_NODATE), B(ID_TASK_CUSTOM) };
static CsRbItem k_view[] = { D(ID_TASK_FILTERLIST) };
static CsRbItem k_tags[] = { B(ID_TASK_CATEGORIZE), B(ID_TASK_HIGH), B(ID_TASK_LOW) };
static const CsRbGroup g_tasks[] = { G("New", k_new), G("Delete", k_del), G("Manage Task", k_man), G("Follow Up", k_fol), G("Current View", k_view), G("Tags", k_tags) };
static const CsRbTab t_tasks[] = {
  { "Home", CS_RB_ITEMS(g_tasks), 0 }, { "Send / Receive", CS_RB_ITEMS(g_sendrecv), 0 }, { "View", CS_RB_ITEMS(g_view), 0 }, { "Help", CS_RB_ITEMS(g_help), 0 },
};
/* the composer: Message, Insert, Options, Format Text, Review */
static CsRbItem m_send[] = { BL(ID_C_SEND), B(ID_C_SAVEDRAFT), B(ID_C_DISCARD), B(ID_C_CLOSE) };
static CsRbItem m_clip[] = { B(ID_PASTE), B(ID_CUT), B(ID_COPY), BN(ID_C_PAINTER) };
static CsRbItem m_text[] = { D(ID_C_FONTLIST), D(ID_C_SIZELIST), B(ID_C_CLEARFMT), BN(ID_C_BOLD), B(ID_C_ITALIC), B(ID_C_UNDERLINE), BN(ID_C_BULLETS), B(ID_C_NUMBERING),
                             D(ID_C_HILITELIST), BN(ID_C_COLORLIST) };
static CsRbItem m_names[] = { B(ID_C_ADDRBOOK), B(ID_C_CHECKNAMES) };
static CsRbItem m_incl[] = { BL(ID_C_ATTACH), B(ID_C_ATTACHITEM), D(ID_C_SIGLIST), B(ID_C_REMOVEATT) };
static CsRbItem m_tags[] = { B(ID_C_FOLLOWUP), B(ID_C_HIGH), B(ID_C_LOW) };
static const CsRbGroup g_msg[] = { G("Send", m_send), G("Clipboard", m_clip), G("Basic Text", m_text), G("Names", m_names), G("Include", m_incl), G("Tags", m_tags) };
static CsRbItem i_incl[] = { B(ID_C_ATTACH), B(ID_C_ATTACHITEM), B(ID_C_BUSINESSCARD), BN(ID_C_CALENDAR), D(ID_C_SIGLIST) };
static CsRbItem i_ill[] = { BL(ID_C_PICTURE) };
static CsRbItem i_links[] = { BL(ID_C_LINK) };
static CsRbItem i_text[] = { B(ID_C_DATETIME), D(ID_C_SYMBOLLIST) };
static const CsRbGroup g_ins[] = { G("Include", i_incl), G("Illustrations", i_ill), G("Links", i_links), G("Text", i_text) };
static CsRbItem o_show[] = { C(ID_C_BCC), C(ID_C_FROM) };
static CsRbItem o_track[] = { C(ID_C_RECEIPT) };
static CsRbItem o_more[] = { B(ID_C_DELAY), B(ID_C_REPLYTO) };
static const CsRbGroup g_opt[] = { G("Show Fields", o_show), G("Tracking", o_track), G("More Options", o_more) };
static CsRbItem x_fmt[] = { C(ID_C_PLAIN), C(ID_C_HTML) };
static CsRbItem x_font[] = { D(ID_C_FONTLIST), D(ID_C_SIZELIST), B(ID_C_PAINTER), BN(ID_C_BOLD), B(ID_C_ITALIC), B(ID_C_UNDERLINE), BN(ID_C_COLORLIST), D(ID_C_HILITELIST), B(ID_C_CLEARFMT) };
static CsRbItem x_par[] = { B(ID_C_BULLETS), B(ID_C_NUMBERING), B(ID_C_INDENT) };
static CsRbItem x_edit[] = { B(ID_C_FIND), B(ID_C_REPLACE), B(ID_C_SELECTALL) };
static const CsRbGroup g_fmt[] = { G("Format", x_fmt), G("Font", x_font), G("Paragraph", x_par), G("Editing", x_edit) };
static CsRbItem r_proof[] = { BL(ID_C_WORDCOUNT) };
static const CsRbGroup g_rev[] = { G("Proofing", r_proof) };
static const CsRbTab t_compose[] = {
  { "Message", CS_RB_ITEMS(g_msg), 0 }, { "Insert", CS_RB_ITEMS(g_ins), 0 }, { "Options", CS_RB_ITEMS(g_opt), 0 },
  { "Format Text", CS_RB_ITEMS(g_fmt), 0 }, { "Review", CS_RB_ITEMS(g_rev), 0 },
};

static const unsigned long qa_main[] = { ID_SENDRECV, ID_UNDO, ID_REDO };
static const unsigned long qa_compose[] = { ID_C_SAVEDRAFT, ID_C_UNDO, ID_C_REDO };
const CsRibbonDef dispatch_ribbons[RB_N] = {
  { CS_RB_ITEMS(t_mail), ID_FILEPAGE, CS_RB_ITEMS(qa_main), ID_TELLME },
  { CS_RB_ITEMS(t_cal), ID_FILEPAGE, CS_RB_ITEMS(qa_main), ID_TELLME },
  { CS_RB_ITEMS(t_ppl), ID_FILEPAGE, CS_RB_ITEMS(qa_main), ID_TELLME },
  { CS_RB_ITEMS(t_tasks), ID_FILEPAGE, CS_RB_ITEMS(qa_main), ID_TELLME },
  { CS_RB_ITEMS(t_compose), 0, CS_RB_ITEMS(qa_compose), ID_TELLME },
};

/* the lists hung on the ribbon's drop-down items (their CsRbItem.list), filled in dc_init */
static void hang(CsRbItem *items, int n)
{
  int i;
  for (i = 0; i < n; i++) if (items[i].kind == CSK_DROP || items[i].kind == CSK_SPLIT) items[i].list = dc_list(items[i].id);
}
#define HANG(a) hang(a, (int)(sizeof(a) / sizeof((a)[0])))

/* ---------------------------------------------------------------- context menus */
const unsigned long dc_ctx_message[] = { ID_OPENMSG, 0, ID_REPLY, ID_REPLYALL, ID_FORWARD, 0, ID_TOGGLEREAD, ID_FLAG, ID_PIN, ID_CATS_ALL, 0,
                                         ID_MOVE, ID_COPYTO, ID_RULE_CREATE, 0, ID_ARCHIVE, ID_JUNK, ID_DELETE, 0, ID_FINDRELATED, ID_FROMSENDER,
                                         ID_VIEWSOURCE };
const int dc_nctx_message = (int)(sizeof dc_ctx_message / sizeof dc_ctx_message[0]);
const unsigned long dc_ctx_folder[] = { ID_FOLDER_NEW, ID_FOLDER_RENAME, ID_FOLDER_MOVE, ID_FOLDER_DELETE, 0, ID_FAVORITE, 0, ID_MARKALLREAD,
                                        ID_RUNRULES, ID_EMPTY, ID_COMPACT, 0, ID_IMPORT, ID_EXPORT_FOLDER, 0, ID_FOLDER_PROPS };
const int dc_nctx_folder = (int)(sizeof dc_ctx_folder / sizeof dc_ctx_folder[0]);
const unsigned long dc_ctx_reading[] = { ID_MEET_ACCEPT, ID_MEET_TENTATIVE, ID_MEET_DECLINE, 0, ID_COPY, ID_SELECTALL, 0, ID_REPLY, ID_REPLYALL, ID_FORWARD, 0, ID_VIEWSOURCE, ID_SAVE_MSG,
                                         ID_SAVE_ATTACH, 0, ID_ZOOM_SMALL, ID_ZOOM_NORMAL, ID_ZOOM_LARGE };
const int dc_nctx_reading = (int)(sizeof dc_ctx_reading / sizeof dc_ctx_reading[0]);
const unsigned long dc_ctx_appt[] = { ID_APPT_OPEN, ID_APPT_EDIT, 0, ID_APPT_MOVE, ID_APPT_COPY, ID_APPT_FORWARD, ID_APPT_SAVEICS, 0,
                                      ID_APPT_PRIVATE, ID_APPT_HIGH, ID_APPT_CATEGORIZE, 0, ID_APPT_DELOCC, ID_APPT_DELETE };
const int dc_nctx_appt = (int)(sizeof dc_ctx_appt / sizeof dc_ctx_appt[0]);
const unsigned long dc_ctx_calday[] = { ID_NEWAPPT, ID_NEWMEETING, ID_CAL_NEWALLDAY, ID_CAL_NEWRECUR, 0, ID_CAL_TODAY, ID_CAL_GOTO };
const int dc_nctx_calday = (int)(sizeof dc_ctx_calday / sizeof dc_ctx_calday[0]);
const unsigned long dc_ctx_contact[] = { ID_PPL_EDIT, ID_PPL_EMAIL, ID_PPL_MEETING, 0, ID_PPL_FAVORITE, ID_PPL_CATEGORIZE, ID_PPL_FORWARD, 0, ID_PPL_DELETE };
const int dc_nctx_contact = (int)(sizeof dc_ctx_contact / sizeof dc_ctx_contact[0]);
const unsigned long dc_ctx_task[] = { ID_TASK_EDIT, ID_TASK_COMPLETE, 0, ID_TASK_TODAY, ID_TASK_TOMORROW, ID_TASK_THISWEEK, ID_TASK_NEXTWEEK, ID_TASK_NODATE,
                                      0, ID_TASK_HIGH, ID_TASK_LOW, ID_TASK_CATEGORIZE, 0, ID_TASK_REPORT, ID_TASK_DELETE };
const int dc_nctx_task = (int)(sizeof dc_ctx_task / sizeof dc_ctx_task[0]);
const unsigned long dc_ctx_attach[] = { ID_OPENMSG, ID_SAVE_ATTACH, 0, ID_REMOVE_ATTACH };
const int dc_nctx_attach = (int)(sizeof dc_ctx_attach / sizeof dc_ctx_attach[0]);
const unsigned long dc_ctx_compose[] = { ID_CUT, ID_COPY, ID_PASTE, 0, ID_C_SELECTALL, 0, ID_C_BOLD, ID_C_ITALIC, ID_C_UNDERLINE, ID_C_CLEARFMT, 0,
                                         ID_C_DATETIME, ID_C_LINK };
const int dc_nctx_compose = (int)(sizeof dc_ctx_compose / sizeof dc_ctx_compose[0]);

const unsigned long dc_filepage[] = { ID_INFO, ID_OPTIONS, ID_RULES, ID_SIGNATURES, ~0UL, ID_IMPORT, ID_EXPORT_FOLDER, ID_SAVE_MSG,
                                      ID_SAVE_ATTACH, ~0UL, ID_ACC_ADD, ID_ACC_EDIT, ID_ACCOUNT_PAGE, ~0UL, ID_ABOUT, ID_QUIT, 0 };

void dc_init(void)
{
  static int done;
  if (done) return;
  done = 1;
  cs_cmd_register(dispatch_commands, dispatch_ncommands);
  cs_icon_set_app(dispatch_icons, dispatch_icon_names, DISPATCH_NICONS);
  def_list(ID_NEWITEMS, l_newitems, 6);
  def_list(ID_APPT_SHOWASLIST, l_showas, 5);
  def_list(ID_APPT_REMLIST, l_rem, 6);
  def_list(ID_JUNKLIST, l_junk, 6);
  def_list(ID_MOVELIST, l_move, 2);
  def_list(ID_RULESLIST, l_rules, 3);
  def_list(ID_CATLIST, l_cats, 3);
  def_list(ID_FOLLOWLIST, l_follow, 10);
  def_list(ID_SNOOZELIST, l_snooze, 4);
  def_list(ID_FILTERLIST, l_filter, 7);
  def_list(ID_VIEWLIST, l_view, 3);
  def_list(ID_PREVIEWLIST, l_preview, 4);
  def_list(ID_ARRANGELIST, l_arrange, 10);
  def_list(ID_GROUPSLIST, l_groups, 4);
  def_list(ID_READLIST, l_read, 3);
  def_list(ID_ZOOMLIST, l_zoom, 3);
  def_list(ID_SCOPELIST, l_scope, 4);
  def_list(ID_TASK_FILTERLIST, l_taskf, 5);
  def_list(ID_C_SIGLIST, l_sig, 1);
  def_list(ID_RECENTLIST, l_recent, 1);
  {
    /* the symbols: entries that are the characters, each to the list's own command */
    int i = nlists++, k;
    lists[i].id = ID_C_SYMBOLLIST;
    for (k = 0; symbols[k]; k++) { lists[i].lab[k] = symbols[k]; lists[i].to[k] = ID_C_SYMBOLLIST; }
    lists[i].lab[k] = NULL; lists[i].n = k;
  }
  {
    /* (round 3) the Font, Font Size, Font Color and Highlight lists: each entry its list's own command, the value saying which */
    static const unsigned long ids[4] = { ID_C_FONTLIST, ID_C_SIZELIST, ID_C_COLORLIST, ID_C_HILITELIST };
    const char *const *labs[4];
    int j, k;
    labs[0] = rich_face_names; labs[1] = rich_size_names; labs[2] = rich_color_names; labs[3] = rich_hilite_names;
    for (j = 0; j < 4; j++) {
      int i = nlists++;
      lists[i].id = ids[j];
      for (k = 0; labs[j][k] && k < LISTMAX; k++) { lists[i].lab[k] = labs[j][k]; lists[i].to[k] = ids[j]; }
      lists[i].lab[k] = NULL; lists[i].n = k;
    }
  }
  HANG(h_new); HANG(h_del); HANG(h_move); HANG(h_tags); HANG(h_find); HANG(v_cur); HANG(v_arr); HANG(v_lay); HANG(v_win);
  HANG(q_scope); HANG(q_opt); HANG(k_view); HANG(a_opt); HANG(m_incl); HANG(i_incl); HANG(i_text); HANG(m_text); HANG(x_font);
}
