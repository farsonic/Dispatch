/* datetime.c - see datetime.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include "datetime.h"

/* Howard Hinnant's days_from_civil / civil_from_days, in longs (32 bits on the Amiga suffice) */
long dn_days_from_civil(int y, int m, int d)
{
  long era, yoe, doy, doe;
  y -= m <= 2;
  era = (y >= 0 ? y : y - 399) / 400;
  yoe = y - era * 400;
  doy = (153L * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}
void dn_civil_from_days(long z, int *y, int *m, int *d)
{
  long era, doe, yoe, doy, mp;
  z += 719468;
  era = (z >= 0 ? z : z - 146096) / 146097;
  doe = z - era * 146097;
  yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  mp = (5 * doy + 2) / 153;
  *d = (int)(doy - (153 * mp + 2) / 5 + 1);
  *m = (int)(mp < 10 ? mp + 3 : mp - 9);
  *y = (int)(yoe + era * 400 + (*m <= 2));
}
int dn_days_in_month(int y, int m)
{
  static const int dm[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
  if (m < 1 || m > 12) return 0;
  if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
  return dm[m - 1];
}

DnTime dn_time_make(int y, int mo, int d, int h, int mi, int s, int tzoff)
{
  long days;
  double secs;
  if (y < 1970 || y > 2106 || mo < 1 || mo > 12 || d < 1 || d > 31) return 0;
  days = dn_days_from_civil(y, mo, d);
  /* in double: the sum can pass 2^31 before it is checked */
  secs = (double)days * 86400.0 + h * 3600.0 + mi * 60.0 + s - tzoff * 60.0;
  if (secs < 1 || secs > 4294967295.0) return 0;
  return (DnTime)secs;
}
void dn_time_split(DnTime t, int tzoff, DnTm *tm)
{
  long days, rem;
  double local = (double)t + tzoff * 60.0;
  if (local < 0) local = 0;
  days = (long)(local / 86400.0);
  rem = (long)(local - (double)days * 86400.0);
  dn_civil_from_days(days, &tm->year, &tm->month, &tm->day);
  tm->hour = (int)(rem / 3600);
  tm->min = (int)(rem / 60 % 60);
  tm->sec = (int)(rem % 60);
  tm->wday = (int)((days + 4) % 7);   /* 1970-01-01 was a Thursday */
  tm->yday = (int)(days - dn_days_from_civil(tm->year, 1, 1));
}
long dn_local_day(DnTime t, int tzoff)
{
  double local = (double)t + tzoff * 60.0;
  if (local < 0) return 0;
  return (long)(local / 86400.0);
}

static const char *const mon[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
static const char *const wdays[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };

void dn_date_format(DnTime t, int tzoff, char *buf)
{
  DnTm tm;
  int a = tzoff < 0 ? -tzoff : tzoff;
  dn_time_split(t, tzoff, &tm);
  sprintf(buf, "%s, %d %s %d %02d:%02d:%02d %c%02d%02d", wdays[tm.wday], tm.day, mon[tm.month - 1], tm.year,
          tm.hour, tm.min, tm.sec, tzoff < 0 ? '-' : '+', a / 60, a % 60);
}
void dn_date_iso(DnTime t, char *buf)
{
  DnTm tm;
  dn_time_split(t, 0, &tm);
  sprintf(buf, "%04d-%02d-%02dT%02d:%02d:%02dZ", tm.year, tm.month, tm.day, tm.hour, tm.min, tm.sec);
}

/* ---- reading */
typedef struct { const char *p, *e; } Sc;

static void skip_cfws(Sc *s)
{
  for (;;) {
    while (s->p < s->e && (dn_is_space((u8)*s->p) || *s->p == ',')) s->p++;
    if (s->p < s->e && *s->p == '(') {
      int depth = 0;
      while (s->p < s->e) {
        if (*s->p == '\\' && s->p + 1 < s->e) { s->p += 2; continue; }
        if (*s->p == '(') depth++;
        else if (*s->p == ')' && --depth == 0) { s->p++; break; }
        s->p++;
      }
      continue;
    }
    break;
  }
}
static int num(Sc *s, int maxd, long *v)
{
  int k = 0;
  *v = 0;
  while (s->p < s->e && *s->p >= '0' && *s->p <= '9' && k < maxd) { *v = *v * 10 + (*s->p - '0'); s->p++; k++; }
  return k;
}
static int word(Sc *s, char *w, int cap)
{
  int k = 0;
  while (s->p < s->e && ((*s->p >= 'A' && *s->p <= 'Z') || (*s->p >= 'a' && *s->p <= 'z') || *s->p == '.')) {
    if (k < cap - 1) w[k++] = (char)dn_lower((u8)*s->p);
    s->p++;
  }
  w[k] = 0;
  return k;
}
static int month_of(const char *w)
{
  static const char *const m[12] = { "jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec" };
  int i;
  if (strlen(w) < 3) return 0;
  for (i = 0; i < 12; i++) if (!strncmp(w, m[i], 3)) return i + 1;
  return 0;
}
/* a zone name or offset; 1 if one was read */
static int zone(Sc *s, int *off)
{
  char w[8];
  long v;
  skip_cfws(s);
  if (s->p < s->e && (*s->p == '+' || *s->p == '-')) {
    int neg = *s->p == '-', k;
    Sc save = *s;
    s->p++;
    k = num(s, 4, &v);
    if (k == 4 || k == 3) { *off = (int)(v / 100 * 60 + v % 100); if (neg) *off = -*off; return 1; }
    if (k == 2 || k == 1) {   /* "+01:00" or "+1" */
      long mm = 0;
      if (s->p < s->e && *s->p == ':') { s->p++; num(s, 2, &mm); }
      *off = (int)(v * 60 + mm);
      if (neg) *off = -*off;
      return 1;
    }
    *s = save;
    return 0;
  }
  if (word(s, w, sizeof w)) {
    static const struct { const char *n; int off; } z[] = {
      { "ut", 0 }, { "utc", 0 }, { "gmt", 0 }, { "z", 0 }, { "est", -300 }, { "edt", -240 }, { "cst", -360 },
      { "cdt", -300 }, { "mst", -420 }, { "mdt", -360 }, { "pst", -480 }, { "pdt", -420 }, { "cet", 60 },
      { "cest", 120 }, { "met", 60 }, { "mest", 120 }, { "eet", 120 }, { "eest", 180 }, { "bst", 60 },
      { "wet", 0 }, { "west", 60 }, { "jst", 540 }, { "kst", 540 }, { "ist", 330 }, { "msk", 180 },
      { "aest", 600 }, { "aedt", 660 }, { "nzst", 720 }, { "nzdt", 780 }, { "hkt", 480 }, { "sgt", 480 }
    };
    size_t i;
    for (i = 0; i < sizeof z / sizeof z[0]; i++) if (!strcmp(w, z[i].n)) { *off = z[i].off; return 1; }
    *off = 0;   /* military and other letters: RFC 5322 4.3 says take them as +0000 */
    return 1;
  }
  return 0;
}

int dn_date_parse(const char *str, DnTime *t, int *tzoff)
{
  Sc s;
  char w[16];
  long day = 0, year = 0, h = 0, mi = 0, sec = 0, v;
  int month = 0, off = 0, k;
  DnTime r;
  if (!str) return DN_EFORMAT;
  s.p = str;
  s.e = str + strlen(str);
  skip_cfws(&s);
  /* a weekday (or anything in letters before the date) */
  if (word(&s, w, sizeof w)) {
    if ((month = month_of(w)) && !strchr(w, '.') && strlen(w) <= 9) {
      /* asctime: "Nov 18 10:30:00 2026" after a weekday, or "Nov 18 2026" */
    } else month = 0;
    skip_cfws(&s);
    if (!month && word(&s, w, sizeof w)) { month = month_of(w); skip_cfws(&s); }
  }
  if (month) {
    /* month first: asctime and some broken programs */
    if (!num(&s, 2, &day)) return DN_EFORMAT;
    skip_cfws(&s);
    k = num(&s, 4, &v);
    if (s.p < s.e && *s.p == ':') {   /* the time, then the year */
      h = v; s.p++;
      num(&s, 2, &mi);
      if (s.p < s.e && *s.p == ':') { s.p++; num(&s, 2, &sec); }
      zone(&s, &off);
      skip_cfws(&s);
      if (num(&s, 4, &year) < 2) return DN_EFORMAT;
    } else {
      if (k < 2) return DN_EFORMAT;
      year = v;
      skip_cfws(&s);
      if (num(&s, 2, &h)) {
        if (s.p < s.e && *s.p == ':') { s.p++; num(&s, 2, &mi); }
        if (s.p < s.e && *s.p == ':') { s.p++; num(&s, 2, &sec); }
        zone(&s, &off);
      }
    }
  } else {
    if (!num(&s, 2, &day)) return DN_EFORMAT;
    skip_cfws(&s);
    if (s.p < s.e && *s.p == '-') s.p++;   /* "18-Nov-2026" */
    if (!word(&s, w, sizeof w) || !(month = month_of(w))) return DN_EFORMAT;
    if (s.p < s.e && *s.p == '-') s.p++;
    skip_cfws(&s);
    k = num(&s, 4, &year);
    if (k < 2) return DN_EFORMAT;
    if (k == 2) year += year < 50 ? 2000 : 1900;   /* RFC 5322 4.3 */
    else if (k == 3) year += 1900;
    skip_cfws(&s);
    if (num(&s, 2, &h)) {
      if (s.p < s.e && (*s.p == ':' || *s.p == '.')) { s.p++; num(&s, 2, &mi); }
      if (s.p < s.e && (*s.p == ':' || *s.p == '.')) { s.p++; num(&s, 2, &sec); }
      zone(&s, &off);
    }
  }
  if (year < 100) year += year < 50 ? 2000 : 1900;
  if (day < 1 || day > dn_days_in_month((int)year, month) || h > 23 || mi > 59 || sec > 60) return DN_EFORMAT;
  if (off < -1439 || off > 1439) off = 0;
  if (sec == 60) sec = 59;
  r = dn_time_make((int)year, month, (int)day, (int)h, (int)mi, (int)sec, off);
  if (!r) return DN_EFORMAT;
  *t = r;
  if (tzoff) *tzoff = off;
  return DN_OK;
}

int dn_date_iso_parse(const char *str, DnTime *t)
{
  int y, mo, d, h = 0, mi = 0, se = 0, off = 0, n = 0;
  char c = 0;
  if (sscanf(str, "%4d-%2d-%2d%n", &y, &mo, &d, &n) < 3) {
    if (sscanf(str, "%4d%2d%2d%n", &y, &mo, &d, &n) < 3) return DN_EFORMAT;
  }
  str += n;
  if (*str == 'T' || *str == ' ') {
    str++;
    n = 0;
    if (sscanf(str, "%2d:%2d:%2d%n", &h, &mi, &se, &n) < 3 && sscanf(str, "%2d%2d%2d%n", &h, &mi, &se, &n) < 3) return DN_EFORMAT;
    str += n;
    if (*str == '.') { str++; while (*str >= '0' && *str <= '9') str++; }
    c = *str;
    if (c == '+' || c == '-') {
      int oh = 0, om = 0;
      if (sscanf(str + 1, "%2d:%2d", &oh, &om) < 1 && sscanf(str + 1, "%2d%2d", &oh, &om) < 1) return DN_EFORMAT;
      off = (oh * 60 + om) * (c == '-' ? -1 : 1);
    }
  }
  if (mo < 1 || mo > 12 || d < 1 || d > dn_days_in_month(y, mo) || h > 23 || mi > 59 || se > 60) return DN_EFORMAT;
  *t = dn_time_make(y, mo, d, h, mi, se > 59 ? 59 : se, off);
  return *t ? DN_OK : DN_EFORMAT;
}

long dn_day_parse(const char *s, size_t n)
{
  long a = 0, b = 0, c = 0;
  int ka = 0, kb = 0, kc = 0, y, m, d;
  size_t i = 0;
  char sep;
  while (i < n && s[i] >= '0' && s[i] <= '9' && ka < 5) a = a * 10 + (s[i++] - '0'), ka++;
  if (i >= n || (s[i] != '-' && s[i] != '/' && s[i] != '.')) return -100000;
  sep = s[i++];
  while (i < n && s[i] >= '0' && s[i] <= '9' && kb < 3) b = b * 10 + (s[i++] - '0'), kb++;
  if (i >= n || s[i] != sep) return -100000;
  i++;
  while (i < n && s[i] >= '0' && s[i] <= '9' && kc < 5) c = c * 10 + (s[i++] - '0'), kc++;
  if (i != n || !ka || !kb || !kc) return -100000;
  if (ka == 4) { y = (int)a; m = (int)b; d = (int)c; }
  else if (kc == 4) {
    if (sep == '.') { d = (int)a; m = (int)b; }   /* 1.10.2026: day first, as Germans write it */
    else { m = (int)a; d = (int)b; }
    y = (int)c;
  } else return -100000;
  if (y < 1900 || y > 2200 || m < 1 || m > 12 || d < 1 || d > dn_days_in_month(y, m)) return -100000;
  return dn_days_from_civil(y, m, d);
}
