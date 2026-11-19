/* test_respath.c - core/respath.c: where the Bureau suite's shared fonts and dictionaries are */

/* ud is a list of the drawers that "exist", ending with NULL; every question is counted */
static int rp_asked;
static int rp_exists(const char *dir, void *ud)
{
  const char *const *have = (const char *const *)ud;
  rp_asked++;
  for (; *have; have++) if (!strcmp(*have, dir)) return 1;
  return 0;
}

TEST(respath_pick)
{
  const char *alone[] = { "PROGDIR:Fonts", "PROGDIR:TrueType", "PROGDIR:Dict",
                          "Bureau:Fonts", "Bureau:TrueType", "Bureau:Dict", NULL };
  const char *suite[] = { "Bureau:Fonts", "Bureau:TrueType", "Bureau:Dict", NULL };
  const char *suite_nofonts[] = { "Bureau:TrueType", "Bureau:Dict", NULL };
  const char *none[] = { NULL };
  /* 1st: the program's own drawers win, even with the suite installed */
  CHECK_STR(res_pick(RES_FONTS, rp_exists, (void *)alone), "PROGDIR:Fonts");
  CHECK_STR(res_pick(RES_TRUETYPE, rp_exists, (void *)alone), "PROGDIR:TrueType");
  CHECK_STR(res_pick(RES_DICT, rp_exists, (void *)alone), "PROGDIR:Dict");
  /* 2nd: the suite's */
  CHECK_STR(res_pick(RES_FONTS, rp_exists, (void *)suite), "Bureau:Fonts");
  CHECK_STR(res_pick(RES_TRUETYPE, rp_exists, (void *)suite), "Bureau:TrueType");
  CHECK_STR(res_pick(RES_DICT, rp_exists, (void *)suite), "Bureau:Dict");
  /* 3rd: the screen fonts in FONTS: (the suite installs them there), not asked about */
  rp_asked = 0;
  CHECK_STR(res_pick(RES_FONTS, rp_exists, (void *)suite_nofonts), "FONTS:");
  CHECK_INT(rp_asked, 2);
  /* no Bureau: and nothing beside the program */
  CHECK_STR(res_pick(RES_FONTS, rp_exists, (void *)none), "FONTS:");
  CHECK(res_pick(RES_TRUETYPE, rp_exists, (void *)none) == NULL);
  CHECK(res_pick(RES_DICT, rp_exists, (void *)none) == NULL);
  /* a kind that isn't one */
  CHECK(res_pick(-1, rp_exists, (void *)alone) == NULL);
  CHECK(res_pick(3, rp_exists, (void *)alone) == NULL);
}

TEST(respath_join)
{
  char b[32];
  CHECK_INT(res_join(b, sizeof b, "FONTS:", "QuillSans.font"), 1);
  CHECK_STR(b, "FONTS:QuillSans.font");
  CHECK_INT(res_join(b, sizeof b, "PROGDIR:Fonts", "QuillSans.font"), 1);
  CHECK_STR(b, "PROGDIR:Fonts/QuillSans.font");
  CHECK_INT(res_join(b, sizeof b, "Work:Bureau/", "Dict"), 1);
  CHECK_STR(b, "Work:Bureau/Dict");
  CHECK_INT(res_join(b, sizeof b, "Bureau:Fonts", "QuillSans/13"), 1);
  CHECK_STR(b, "Bureau:Fonts/QuillSans/13");
  CHECK_INT(res_join(b, sizeof b, "", "x.font"), 1);
  CHECK_STR(b, "x.font");
  /* just fits: 12 + 1 + 6 characters and the NUL in 20 bytes */
  CHECK_INT(res_join(b, 20, "Bureau:Fonts", "x.font"), 1);
  CHECK_STR(b, "Bureau:Fonts/x.font");
  /* one byte short, and far too small: nothing half-written */
  strcpy(b, "old");
  CHECK_INT(res_join(b, 19, "Bureau:Fonts", "x.font"), 0);
  CHECK_STR(b, "");
  strcpy(b, "old");
  CHECK_INT(res_join(b, 7, "FONTS:", "x.font"), 0);
  CHECK_STR(b, "");
  CHECK_INT(res_join(b, 8, "FONTS:", "x"), 1);
  CHECK_STR(b, "FONTS:x");
  CHECK_INT(res_join(b, 0, "FONTS:", "x"), 0);
}

static void respath_tests(void)
{
  RUN(respath_pick);
  RUN(respath_join);
}
