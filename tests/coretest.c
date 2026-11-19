/* coretest.c - Dispatch's native core tests. Every tests/test_*.c is included here and run in
 * turn; the last line says how many checks ran and failed. Run from the repository root (tests read
 * tests/data/). TMP=<dir> puts the files the tests make somewhere other than /tmp.
 * SPDX-License-Identifier: GPL-2.0-only */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../core/dn.h"
#include "test.h"
#include "../core/charset.h"
#include "../core/transfer.h"
#include "../core/datetime.h"
#include "../core/header.h"
#include "../core/flowed.h"
#include "../core/mime.h"
#include "../core/html.h"
#include "../core/model.h"
#include "../core/summary.h"
#include "../core/store.h"
#include "../core/mbox.h"
#include "../core/compose.h"
#include "../core/search.h"
#include "../core/thread.h"
#include "../core/rules.h"
#include "../core/net.h"
#include "../core/imap.h"
#include "../core/smtp.h"
#include "../core/pop3.h"
#include "../core/autoconf.h"
#include "../core/http.h"
/* calendar, contacts, tasks (phase 2b) */
#include "../core/recur.h"
#include "../core/ical.h"
#include "../core/calendar.h"
#include "../core/itip.h"
#include "../core/contacts.h"
#include "../core/tasks.h"
#include "../core/respath.h"

int t_run, t_fail;
/* built for the Amiga (vbcc; run under vamos or on a real machine) with -DT_AMIGA: files go in T:
   and no shell is asked to make drawers (they must be there: tools/vamostest.sh makes them) */
#ifdef T_AMIGA
size_t __stack = 65536;      /* as amiga/main.c: vbcc's startup otherwise runs main on 4 KB here */
#define T_TMP_DEFAULT "T:"
#define T_NOSHELL
#else
#define T_TMP_DEFAULT "/tmp"
#endif
const char *t_name = "";

const char *t_tmpdir(void)
{
  static char dir[512];
  if (!dir[0]) {
    const char *t = getenv("TMP");
    if (!t || !*t) t = T_TMP_DEFAULT;
    snprintf(dir, sizeof dir, "%s%sdispatch_test", t, t[strlen(t) - 1] == ':' ? "" : "/");
  }
  return dir;
}
const char *t_path(const char *name)
{
  static char p[600];
  snprintf(p, sizeof p, "%s/%s", t_tmpdir(), name);
  return p;
}
void t_show(const char *label, const char *s)
{
  printf("   %s \"", label);
  if (!s) { printf("(null)\"\n"); return; }
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '\n') printf("\\n");
    else if (c == '\t') printf("\\t");
    else if (c == '\r') printf("\\r");
    else if (c < 32 || c >= 127) printf("\\%03o", c);
    else putchar(c);
  }
  printf("\"\n");
}
/* a drawer made (with the shell; built with T_NOSHELL it must be there already, as under vamos) */
int t_mkdir(const char *dir)
{
  char cmd[700];
#ifdef T_NOSHELL
  return 0;
#else
  snprintf(cmd, sizeof cmd, "mkdir -p '%s'", dir);
  return system(cmd);
#endif
}
char *t_slurp(const char *path, size_t *n)
{
  FILE *f = fopen(path, "rb");
  char *p;
  long len;
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  len = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (len < 0 || !(p = (char *)dn_alloc((size_t)len + 1))) { fclose(f); return NULL; }
  if (fread(p, 1, (size_t)len, f) != (size_t)len) { fclose(f); dn_free(p); return NULL; }
  fclose(f);
  p[len] = 0;
  if (n) *n = (size_t)len;
  return p;
}

#include "test_util.c"
#include "test_charset.c"
#include "test_header.c"
#include "test_mime.c"
#include "test_html.c"
#include "test_store.c"
#include "test_mbox.c"
#include "test_compose.c"
#include "test_find.c"
#include "test_net.c"
#include "test_imap.c"
#include "test_send.c"
#include "test_setup.c"
#include "test_oom.c"
/* calendar, contacts, tasks (phase 2b) */
#include "test_recur.c"
#include "test_ical.c"
#include "test_calendar.c"
#include "test_itip.c"
#include "test_contacts.c"
#include "test_tasks.c"
#include "test_pimoom.c"
#include "test_mail2.c"
#include "test_dav.c"
#include "test_sieve.c"
#include "test_tnef.c"
#include "test_smime.c"
#include "test_words.c"
#include "test_respath.c"

/* can an existing file be opened to be changed ("r+b")? vbcc's C library does it with Open() and
   ChangeMode(), which vamos hasn't got: there the groups that change a store's files are skipped */
static int t_can_update(void)
{
  FILE *f = fopen(t_path("update.probe"), "wb");
  int ok;
  if (!f) return 0;
  fputs("probe", f);
  fclose(f);
  f = fopen(t_path("update.probe"), "r+b");
  ok = f != NULL;
  if (f) fclose(f);
  remove(t_path("update.probe"));
  return ok;
}

int main(int argc, char **argv)
{
  const char *only = argc > 1 ? argv[1] : NULL;
  int update;
#ifdef T_AMIGA
  setvbuf(stdout, NULL, _IONBF, 0);   /* what was printed survives a crash */
#endif
  if (t_mkdir(t_tmpdir()) != 0) printf("could not make %s\n", t_tmpdir());
  update = t_can_update();
  if (!update) printf("files can't be opened for update here (vamos has no ChangeMode): store, mbox, find, imap, send and oom skipped\n");
#define GROUP(name, fn) if (!only || !strcmp(only, name)) fn()
#define STORE_GROUP(name, fn) if ((!only || !strcmp(only, name)) && update) fn()
  GROUP("util", util_tests);
  GROUP("charset", charset_tests);
  GROUP("header", header_tests);
  GROUP("mime", mime_tests);
  GROUP("html", html_tests);
  STORE_GROUP("store", store_tests);
  STORE_GROUP("mbox", mbox_tests);
  GROUP("compose", compose_tests);
  STORE_GROUP("find", find_tests);
  GROUP("net", net_tests);
  STORE_GROUP("imap", imap_tests);
  STORE_GROUP("send", send_tests);
  GROUP("setup", setup_tests);
  STORE_GROUP("oom", oom_tests);
  GROUP("recur", recur_tests);
  GROUP("ical", ical_tests);
  STORE_GROUP("calendar", calendar_tests);
  STORE_GROUP("itip", itip_tests);
  STORE_GROUP("contacts", contacts_tests);
  STORE_GROUP("tasks", tasks_tests);
  STORE_GROUP("pimoom", pimoom_tests);
  STORE_GROUP("mail2", mail2_tests);
  STORE_GROUP("dav", dav_tests);
  STORE_GROUP("sieve", sieve_tests);
  GROUP("tnef", tnef_tests);
  GROUP("smime", smime_tests);
  STORE_GROUP("words", words_tests);
  GROUP("respath", respath_tests);
#undef GROUP
#undef STORE_GROUP
  printf("%d tests, %d failed\n", t_run, t_fail);
  return t_fail ? 1 : 0;
}
