/* test.h - the native tests' few macros. Each test file is #included by tests/coretest.c, which
 * counts and reports. SPDX-License-Identifier: GPL-2.0-only */
#ifndef DN_TEST_H
#define DN_TEST_H
#include <stdio.h>
#include <string.h>

extern int t_run, t_fail;
extern const char *t_name;

#define CHECK(cond) do { t_run++; if (!(cond)) { t_fail++; printf("FAIL %s (%s:%d): %s\n", t_name, __FILE__, __LINE__, #cond); } } while (0)
void t_show(const char *label, const char *s);   /* s with control characters escaped */
#define CHECK_STR(got, want) do { const char *g_ = (got), *w_ = (want); t_run++; \
    if (!g_ || strcmp(g_, w_)) { t_fail++; printf("FAIL %s (%s:%d): %s\n", t_name, __FILE__, __LINE__, #got); \
      t_show("got ", g_); t_show("want", w_); } } while (0)
#define CHECK_INT(got, want) do { long g_ = (long)(got), w_ = (long)(want); t_run++; \
    if (g_ != w_) { t_fail++; printf("FAIL %s (%s:%d): %s = %ld, want %ld\n", t_name, __FILE__, __LINE__, #got, g_, w_); } } while (0)
#define TEST(name) static void name(void)
#define RUN(name) do { t_name = #name; name(); } while (0)

/* a scratch directory for files the tests make (TMP or /tmp), and a path in it */
const char *t_tmpdir(void);
const char *t_path(const char *name);   /* static buffer: copy before the next call */
/* a file's bytes (NUL-terminated, *n its length), NULL if it can't be read; free with dn_free */
char *t_slurp(const char *path, size_t *n);
int t_mkdir(const char *dir);

#endif
