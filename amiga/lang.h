/*
 * lang.h - the languages Dispatch's interface speaks: English, German, French, Spanish, Italian.
 * Words are written in English in the code; tr() (Cornerstone's cs_lang.c) gives them in the
 * language chosen (File > Options; Locale prefs at the start) from the table made from
 * lang/strings.txt (lang_table.h). The custom parts (ribbon, File page, status bar, panes)
 * translate as they draw, so a new language shows at once; menus and windows take theirs when made.
 * Latin-1 in, Latin-1 out. lang.c is portable (the tests use it); the Locale part is cs_app.c's.
 */
#ifndef DISPATCH_LANG_H
#define DISPATCH_LANG_H

#include "cs_lang.h"

enum { LANG_EN = CS_LANG_EN, LANG_DE, LANG_FR, LANG_ES, LANG_IT, UI_NLANG };
#define ui_languages cs_language_names              /* each language's name in itself */

void lang_init(void);                               /* the table handed to cs_lang (once) */
void lang_set(int lang);                            /* the interface in language lang (LANG_) */
int  lang_current(void);
#define lang_system cs_lang_system                  /* the language Locale prefs prefer (cs_app.c, Amiga only) */
const char *lang_code(int lang);                    /* "en", "de" ... */
int  lang_by_code(const char *code);                /* -1: not known */
int  lang_rows(void);                               /* rows in the table (tests) */
const CsWords *lang_table(int *n);                  /* the table itself (tests: every row, every language) */

#endif
