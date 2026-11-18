/* lang.c - see lang.h: Dispatch's table of words handed to Cornerstone's cs_lang.c */
#include <string.h>
#include "lang.h"

/* the table: English, then each other language in order (NULL: as English); generated from
   lang/strings.txt by tools/mklang.py */
static const CsWords table[] = {
#include "lang_table.h"
  { { NULL } }
};
#define NWORDS ((int)(sizeof table / sizeof table[0]) - 1)
static int ready;

void lang_init(void) { if (!ready) { cs_lang_init(table, NWORDS); ready = 1; } }
void lang_set(int lang) { lang_init(); cs_lang_set(lang); }
int lang_current(void) { return cs_lang_current(); }
const char *lang_code(int lang) { return cs_lang_code(lang); }
int lang_by_code(const char *code) { return cs_lang_by_code(code); }
int lang_rows(void) { lang_init(); return cs_lang_rows(); }
const CsWords *lang_table(int *n) { *n = NWORDS; return table; }
