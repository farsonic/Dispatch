/* recur.c - see recur.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "recur.h"
#include "datetime.h"

extern const DnZone dn_tz_table[];
extern const int dn_tz_count;
extern const DnTzAlias dn_tz_windows[];
extern const int dn_tz_nwindows;

/* ---- walls */
static DnWall norm(long day, long sec)
{
  DnWall w;
  long d = sec / 86400;
  sec -= d * 86400;
  if (sec < 0) { sec += 86400; d--; }
  w.day = day + d;
  w.sec = (s32)sec;
  return w;
}
int dn_wall_cmp(DnWall a, DnWall b)
{
  if (a.day != b.day) return a.day < b.day ? -1 : 1;
  return a.sec < b.sec ? -1 : a.sec > b.sec ? 1 : 0;
}
DnWall dn_wall_make(int y, int mo, int d, int h, int mi, int s)
{
  return norm(dn_days_from_civil(y, mo, d), (long)h * 3600 + mi * 60 + s);
}
DnWall dn_wall_add(DnWall w, long secs)
{
  long days = secs / 86400;
  return norm(w.day + days, (long)w.sec + (secs - days * 86400));
}
long dn_wall_diff(DnWall a, DnWall b) { return (a.day - b.day) * 86400L + (a.sec - b.sec); }
int dn_wday(long day)
{
  long r = (day + 4) % 7;
  return (int)(r < 0 ? r + 7 : r);
}

static int digits(const char *s, int n, int *v)
{
  int i, x = 0;
  for (i = 0; i < n; i++) {
    if (s[i] < '0' || s[i] > '9') return 0;
    x = x * 10 + (s[i] - '0');
  }
  *v = x;
  return 1;
}
int dn_wall_parse(const char *s, DnWall *w, int *flags)
{
  int y, mo, d, h = 0, mi = 0, se = 0, f = DN_WP_DATE;
  const char *p = s;
  if (!s) return DN_EFORMAT;
  while (*p == ' ') p++;
  if (!digits(p, 4, &y)) return DN_EFORMAT;
  p += 4;
  if (*p == '-') p++;
  if (!digits(p, 2, &mo)) return DN_EFORMAT;
  p += 2;
  if (*p == '-') p++;
  if (!digits(p, 2, &d)) return DN_EFORMAT;
  p += 2;
  if (*p == 'T' || *p == 't') {
    p++;
    f = 0;
    if (!digits(p, 2, &h)) return DN_EFORMAT;
    p += 2;
    if (*p == ':') p++;
    if (!digits(p, 2, &mi)) return DN_EFORMAT;
    p += 2;
    if (*p == ':') p++;
    if (digits(p, 2, &se)) p += 2;
    if (*p == '.' || *p == ',') { p++; while (*p >= '0' && *p <= '9') p++; }
    if (*p == 'Z' || *p == 'z') { f |= DN_WP_UTC; p++; }
  }
  while (*p == ' ' || *p == '\r' || *p == '\n') p++;
  if (*p) return DN_EFORMAT;
  if (y < 1 || mo < 1 || mo > 12 || d < 1 || d > dn_days_in_month(y, mo) || h > 23 || mi > 59 || se > 60) return DN_EFORMAT;
  if (se == 60) se = 59;
  *w = dn_wall_make(y, mo, d, h, mi, se);
  if (flags) *flags = f;
  return DN_OK;
}
void dn_wall_format(DnWall w, int flags, char *buf)
{
  int y, m, d;
  dn_civil_from_days(w.day, &y, &m, &d);
  if (y < 0) y = 0;
  if (y > 9999) y = 9999;
  if (flags & DN_WP_DATE) sprintf(buf, "%04d%02d%02d", y, m, d);
  else sprintf(buf, "%04d%02d%02dT%02d%02d%02d%s", y, m, d, (int)(w.sec / 3600), (int)(w.sec / 60 % 60), (int)(w.sec % 60), flags & DN_WP_UTC ? "Z" : "");
}

/* ---- zones */
static const DnZone utc_zone = { "UTC", 0, 0, { 0, 0, 0, 0 }, { 0, 0, 0, 0 } };
const DnZone *dn_zone_utc(void) { return &utc_zone; }
int dn_zone_count(void) { return dn_tz_count; }
const DnZone *dn_zone_at(int i) { return i >= 0 && i < dn_tz_count ? &dn_tz_table[i] : NULL; }
int dn_zone_has_dst(const DnZone *z) { return z && z->to_dst.month && z->to_std.month && z->dst != z->std; }
void dn_zone_fixed(DnZone *z, const char *name, int minutes)
{
  memset(z, 0, sizeof *z);
  z->name = name;
  z->std = z->dst = (s16)minutes;
}

static const DnZone *find_exact(const char *name, size_t n)
{
  int i;
  for (i = 0; i < dn_tz_count; i++)
    if (strlen(dn_tz_table[i].name) == n && !dn_ncasecmp(dn_tz_table[i].name, name, n)) return &dn_tz_table[i];
  for (i = 0; i < dn_tz_nwindows; i++)
    if (strlen(dn_tz_windows[i].name) == n && !dn_ncasecmp(dn_tz_windows[i].name, name, n)) return &dn_tz_table[dn_tz_windows[i].zone];
  return NULL;
}
const DnZone *dn_zone_find(const char *name)
{
  const DnZone *z;
  const char *p;
  size_t n;
  if (!name) return NULL;
  while (*name == ' ' || *name == '"') name++;
  n = strlen(name);
  while (n && (name[n - 1] == ' ' || name[n - 1] == '"')) n--;
  if (!n || n > 200) return NULL;
  if ((n == 1 && (*name == 'Z' || *name == 'z')) || (n == 3 && (!dn_ncasecmp(name, "UTC", 3) || !dn_ncasecmp(name, "GMT", 3)))) return &utc_zone;
  if ((z = find_exact(name, n))) return z;
  /* "/mozilla.org/20050126_1/Europe/Berlin", "/softwarestudio.org/Olson_20011030_5/America/New_York" */
  for (p = name; p < name + n; p++)
    if (*p == '/' && p + 1 < name + n && (z = find_exact(p + 1, (size_t)(name + n - p - 1)))) return z;
  return NULL;
}

int dn_zone_same(const DnZone *a, const DnZone *b)
{
  if (a->std != b->std) return 0;
  if (!dn_zone_has_dst(a) || !dn_zone_has_dst(b)) return !dn_zone_has_dst(a) && !dn_zone_has_dst(b);
  return a->dst == b->dst && !memcmp(&a->to_dst, &b->to_dst, sizeof a->to_dst) && !memcmp(&a->to_std, &b->to_std, sizeof a->to_std);
}
#define MAX_INTERN 256
static DnZone *interned[MAX_INTERN];
static int ninterned;
const DnZone *dn_zone_intern(const DnZone *z)
{
  const DnZone *b = dn_zone_find(z->name);
  DnZone *c;
  char *name;
  int i;
  if (b && dn_zone_same(b, z)) return b;
  for (i = 0; i < ninterned; i++)
    if (!strcmp(interned[i]->name, z->name ? z->name : "") && dn_zone_same(interned[i], z)) return interned[i];
  if (ninterned < MAX_INTERN && (c = (DnZone *)dn_alloc(sizeof *c))) {
    if ((name = dn_strdup(z->name ? z->name : ""))) {
      *c = *z;
      c->name = name;
      interned[ninterned++] = c;
      return c;
    }
    dn_free(c);
  }
  if (b) return b;
  for (i = 0; i < dn_tz_count; i++) if (dn_zone_same(&dn_tz_table[i], z)) return &dn_tz_table[i];
  for (i = 0; i < dn_tz_count; i++) if (dn_tz_table[i].std == z->std && !dn_zone_has_dst(&dn_tz_table[i])) return &dn_tz_table[i];
  return &utc_zone;
}
void dn_zones_release(void)
{
  int i;
  for (i = 0; i < ninterned; i++) { dn_free((char *)interned[i]->name); dn_free(interned[i]); }
  ninterned = 0;
}

long dn_zone_rule_day(const DnZoneRule *r, int y)
{
  long d;
  if (r->mday < 0) {
    d = dn_days_from_civil(y, r->month, dn_days_in_month(y, r->month));
    while (dn_wday(d) != r->wday) d--;
  } else {
    d = dn_days_from_civil(y, r->month, r->mday > 0 ? r->mday : 1);
    while (dn_wday(d) != r->wday) d++;
  }
  return d;
}
/* the changes of year y as walls before them */
static void changes(const DnZone *z, int y, DnWall *on, DnWall *off)
{
  *on = norm(dn_zone_rule_day(&z->to_dst, y), z->to_dst.at);
  *off = norm(dn_zone_rule_day(&z->to_std, y), z->to_std.at);
}
static int year_of(long day)
{
  int y, m, d;
  dn_civil_from_days(day, &y, &m, &d);
  return y;
}
/* offset at a UTC wall */
static int offset_utcwall(const DnZone *z, DnWall u)
{
  DnWall on, off;
  int north;
  if (!dn_zone_has_dst(z)) return z->std;
  changes(z, year_of(u.day), &on, &off);
  on = dn_wall_add(on, -(long)z->std * 60);
  off = dn_wall_add(off, -(long)z->dst * 60);
  north = z->to_dst.month < z->to_std.month;
  if (north) return dn_wall_cmp(u, on) >= 0 && dn_wall_cmp(u, off) < 0 ? z->dst : z->std;
  return dn_wall_cmp(u, on) >= 0 || dn_wall_cmp(u, off) < 0 ? z->dst : z->std;
}
/* offset for a local wall: a skipped time gets the offset before the change, a repeated one the first */
static int offset_wall(const DnZone *z, DnWall w)
{
  DnWall on, off;
  int north;
  if (!dn_zone_has_dst(z)) return z->std;
  changes(z, year_of(w.day), &on, &off);
  on = dn_wall_add(on, ((long)z->dst - z->std) * 60);    /* the end of the skipped hour */
  north = z->to_dst.month < z->to_std.month;
  if (north) return dn_wall_cmp(w, on) >= 0 && dn_wall_cmp(w, off) < 0 ? z->dst : z->std;
  return dn_wall_cmp(w, on) >= 0 || dn_wall_cmp(w, off) < 0 ? z->dst : z->std;
}
static DnWall utc_wall(DnTime t) { DnWall w; w.day = (long)(t / 86400u); w.sec = (s32)(t % 86400u); return w; }
static DnTime wall_time(DnWall u)
{
  if (u.day < 0 || u.day > 49709L) return 0;
  return (DnTime)u.day * 86400u + (DnTime)u.sec;
}
int dn_zone_offset(const DnZone *z, DnTime t) { return z ? offset_utcwall(z, utc_wall(t)) : 0; }
DnTime dn_zone_to_utc(const DnZone *z, DnWall w)
{
  int off = z ? offset_wall(z, w) : 0;
  return wall_time(dn_wall_add(w, -(long)off * 60));
}
DnWall dn_zone_wall(const DnZone *z, DnTime t)
{
  return dn_wall_add(utc_wall(t), (long)dn_zone_offset(z, t) * 60);
}

/* ---- rules */
static const char *const wcodes[7] = { "SU", "MO", "TU", "WE", "TH", "FR", "SA" };
const char *dn_wday_code(int wday) { return wday >= 0 && wday < 7 ? wcodes[wday] : "MO"; }
static int wday_of(const char *s)
{
  int i;
  for (i = 0; i < 7; i++) if (dn_lower(s[0]) == dn_lower(wcodes[i][0]) && dn_lower(s[1]) == dn_lower(wcodes[i][1])) return i;
  return -1;
}
void dn_rrule_init(DnRRule *r)
{
  memset(r, 0, sizeof *r);
  r->interval = 1;
  r->wkst = 1;
}
/* a signed number in [lo, hi] (0 not allowed when nozero) */
static int number(const char *s, size_t n, long lo, long hi, int nozero, long *v)
{
  long x = 0;
  int neg = 0;
  size_t i = 0;
  if (i < n && (s[i] == '+' || s[i] == '-')) { neg = s[i] == '-'; i++; }
  if (i >= n) return 0;
  for (; i < n; i++) {
    if (s[i] < '0' || s[i] > '9') return 0;
    x = x * 10 + (s[i] - '0');
    if (x > 100000000L) return 0;
  }
  if (neg) x = -x;
  if (x < lo || x > hi || (nozero && x == 0)) return 0;
  *v = x;
  return 1;
}
/* each comma-separated item of v[0..n) to fn; 0 if one is bad */
typedef int (*ItemFn)(DnRRule *r, const char *s, size_t n);
static int items(DnRRule *r, const char *v, size_t n, ItemFn fn)
{
  size_t i = 0, j;
  int k = 0;
  while (i <= n) {
    for (j = i; j < n && v[j] != ','; j++) ;
    if (j > i && !fn(r, v + i, j - i)) return 0;
    if (++k > 500) return 0;
    i = j + 1;
  }
  return 1;
}
static int it_second(DnRRule *r, const char *s, size_t n) { long v; if (!number(s, n, 0, 60, 0, &v)) return 0; r->bysecond[v >> 5] |= 1u << (v & 31); return 1; }
static int it_minute(DnRRule *r, const char *s, size_t n) { long v; if (!number(s, n, 0, 59, 0, &v)) return 0; r->byminute[v >> 5] |= 1u << (v & 31); return 1; }
static int it_hour(DnRRule *r, const char *s, size_t n) { long v; if (!number(s, n, 0, 23, 0, &v)) return 0; r->byhour |= 1u << v; return 1; }
static int it_month(DnRRule *r, const char *s, size_t n) { long v; if (!number(s, n, 1, 12, 0, &v)) return 0; r->bymonth |= 1u << v; return 1; }
static int it_mday(DnRRule *r, const char *s, size_t n)
{
  long v;
  if (!number(s, n, -31, 31, 1, &v)) return 0;
  if (v > 0) r->bymday_pos |= 1u << v; else r->bymday_neg |= 1u << -v;
  return 1;
}
static int it_yday(DnRRule *r, const char *s, size_t n)
{
  long v;
  if (!number(s, n, -366, 366, 1, &v)) return 0;
  if (r->nbyyday < DN_RR_MAXLIST) r->byyday[r->nbyyday++] = (s16)v;
  return 1;
}
static int it_weekno(DnRRule *r, const char *s, size_t n)
{
  long v;
  if (!number(s, n, -53, 53, 1, &v)) return 0;
  if (r->nbyweekno < DN_RR_MAXLIST) r->byweekno[r->nbyweekno++] = (s8)v;
  return 1;
}
static int it_setpos(DnRRule *r, const char *s, size_t n)
{
  long v;
  if (!number(s, n, -366, 366, 1, &v)) return 0;
  if (r->nbysetpos < DN_RR_MAXLIST) r->bysetpos[r->nbysetpos++] = (s16)v;
  return 1;
}
static int it_day(DnRRule *r, const char *s, size_t n)
{
  long v = 0;
  int w, i;
  while (n && s[0] == ' ') { s++; n--; }
  while (n && s[n - 1] == ' ') n--;
  if (n < 2 || (w = wday_of(s + n - 2)) < 0) return 0;
  if (n > 2 && !number(s, n - 2, -53, 53, 1, &v)) return 0;
  for (i = 0; i < r->nbyday; i++) if (r->byday[i].wday == w && r->byday[i].nth == v) return 1;
  if (r->nbyday < DN_RR_MAXLIST) { r->byday[r->nbyday].nth = (s8)v; r->byday[r->nbyday].wday = (s8)w; r->nbyday++; }
  return 1;
}

int dn_rrule_parse(const char *s, DnRRule *r)
{
  static const char *const freqs[8] = { "", "SECONDLY", "MINUTELY", "HOURLY", "DAILY", "WEEKLY", "MONTHLY", "YEARLY" };
  size_t i = 0, n, j, k;
  int parts = 0;
  dn_rrule_init(r);
  if (!s) return DN_EFORMAT;
  if (dn_casestarts(s, "RRULE:")) s += 6;
  n = strlen(s);
  if (n > 4096) return DN_EFORMAT;
  while (i < n) {
    char key[16];
    const char *v;
    size_t vn;
    for (j = i; j < n && s[j] != ';'; j++) ;
    for (k = i; k < j && s[k] != '='; k++) ;
    if (++parts > 64) return DN_EFORMAT;
    if (k < j && k - i < sizeof key) {
      size_t a = i, b = k;
      while (a < b && s[a] == ' ') a++;
      while (b > a && s[b - 1] == ' ') b--;
      memcpy(key, s + a, b - a);
      key[b - a] = 0;
      v = s + k + 1;
      vn = j - k - 1;
      while (vn && (v[vn - 1] == ' ' || v[vn - 1] == '\r' || v[vn - 1] == '\n')) vn--;
      if (!dn_casecmp(key, "FREQ")) {
        int f;
        for (f = 1; f < 8; f++) if (strlen(freqs[f]) == vn && !dn_ncasecmp(v, freqs[f], vn)) break;
        if (f == 8) return DN_EFORMAT;
        r->freq = f;
      } else if (!dn_casecmp(key, "INTERVAL")) {
        long x;
        if (!number(v, vn, 1, 100000, 0, &x)) return DN_EFORMAT;
        r->interval = (int)x;
      } else if (!dn_casecmp(key, "COUNT")) {
        long x;
        if (!number(v, vn, 1, 100000000L, 0, &x)) return DN_EFORMAT;
        r->count = x;
      } else if (!dn_casecmp(key, "UNTIL")) {
        char tmp[40];
        int fl;
        if (vn >= sizeof tmp) return DN_EFORMAT;
        memcpy(tmp, v, vn);
        tmp[vn] = 0;
        if (dn_wall_parse(tmp, &r->until, &fl)) return DN_EFORMAT;
        r->has_until = 1;
        r->until_utc = (fl & DN_WP_UTC) != 0;
        r->until_date = (fl & DN_WP_DATE) != 0;
      } else if (!dn_casecmp(key, "WKST")) {
        if (vn != 2 || (r->wkst = wday_of(v)) < 0) return DN_EFORMAT;
      } else {
        ItemFn fn = NULL;
        if (!dn_casecmp(key, "BYSECOND")) fn = it_second;
        else if (!dn_casecmp(key, "BYMINUTE")) fn = it_minute;
        else if (!dn_casecmp(key, "BYHOUR")) fn = it_hour;
        else if (!dn_casecmp(key, "BYDAY")) fn = it_day;
        else if (!dn_casecmp(key, "BYMONTHDAY")) fn = it_mday;
        else if (!dn_casecmp(key, "BYYEARDAY")) fn = it_yday;
        else if (!dn_casecmp(key, "BYWEEKNO")) fn = it_weekno;
        else if (!dn_casecmp(key, "BYMONTH")) fn = it_month;
        else if (!dn_casecmp(key, "BYSETPOS")) fn = it_setpos;
        if (fn && !items(r, v, vn, fn)) return DN_EFORMAT;
      }
    }
    i = j + 1;
  }
  if (!r->freq) return DN_EFORMAT;
  return DN_OK;
}

static void bits(DnBuf *out, const char *name, const u32 *m, int lo, int hi)
{
  int i, first = 1;
  for (i = lo; i <= hi; i++)
    if (m[i >> 5] & (1u << (i & 31))) {
      if (first) dn_buf_printf(out, ";%s=%d", name, i); else dn_buf_printf(out, ",%d", i);
      first = 0;
    }
}
int dn_rrule_format(const DnRRule *r, DnBuf *out)
{
  static const char *const freqs[8] = { "", "SECONDLY", "MINUTELY", "HOURLY", "DAILY", "WEEKLY", "MONTHLY", "YEARLY" };
  int i;
  dn_buf_printf(out, "FREQ=%s", freqs[r->freq >= 1 && r->freq <= 7 ? r->freq : 4]);
  if (r->has_until) {
    char b[24];
    dn_wall_format(r->until, (r->until_date ? DN_WP_DATE : 0) | (r->until_utc ? DN_WP_UTC : 0), b);
    dn_buf_printf(out, ";UNTIL=%s", b);
  } else if (r->count) dn_buf_printf(out, ";COUNT=%ld", r->count);
  if (r->interval > 1) dn_buf_printf(out, ";INTERVAL=%d", r->interval);
  bits(out, "BYSECOND", r->bysecond, 0, 60);
  bits(out, "BYMINUTE", r->byminute, 0, 59);
  bits(out, "BYHOUR", &r->byhour, 0, 23);
  for (i = 0; i < r->nbyday; i++) {
    dn_buf_adds(out, i ? "," : ";BYDAY=");
    if (r->byday[i].nth) dn_buf_printf(out, "%d", r->byday[i].nth);
    dn_buf_adds(out, dn_wday_code(r->byday[i].wday));
  }
  if (r->bymday_pos || r->bymday_neg) {
    int first = 1;
    for (i = 1; i <= 31; i++) if (r->bymday_pos & (1u << i)) { dn_buf_printf(out, first ? ";BYMONTHDAY=%d" : ",%d", i); first = 0; }
    for (i = 1; i <= 31; i++) if (r->bymday_neg & (1u << i)) { dn_buf_printf(out, first ? ";BYMONTHDAY=-%d" : ",-%d", i); first = 0; }
  }
  for (i = 0; i < r->nbyyday; i++) dn_buf_printf(out, i ? ",%d" : ";BYYEARDAY=%d", r->byyday[i]);
  for (i = 0; i < r->nbyweekno; i++) dn_buf_printf(out, i ? ",%d" : ";BYWEEKNO=%d", r->byweekno[i]);
  bits(out, "BYMONTH", &r->bymonth, 1, 12);
  for (i = 0; i < r->nbysetpos; i++) dn_buf_printf(out, i ? ",%d" : ";BYSETPOS=%d", r->bysetpos[i]);
  if (r->wkst != 1) dn_buf_printf(out, ";WKST=%s", dn_wday_code(r->wkst));
  return out->oom ? DN_ENOMEM : DN_OK;
}

/* ---- expansion */
#define MAX_SET 20000
#define BUDGET 200000L
static long last_day;   /* nothing after 2200-01-01 */

static int has_bit(const u32 *m, int i) { return (m[i >> 5] >> (i & 31)) & 1; }

void dn_recur_init(DnRecur *it, const DnRRule *r, DnWall start, const DnZone *zone)
{
  DnRRule *e = &it->rr;
  int y, m, d;
  memset(it, 0, sizeof *it);
  *e = *r;
  if (e->interval < 1) e->interval = 1;
  if (e->wkst < 0 || e->wkst > 6) e->wkst = 1;
  it->start = start;
  it->zone = zone;
  it->left = r->count ? r->count : -1;
  it->budget = BUDGET;
  if (!last_day) last_day = dn_days_from_civil(2200, 1, 1);
  dn_civil_from_days(start.day, &y, &m, &d);
  it->py = y;
  it->pm = m;
  /* what dateutil takes from the start */
  if (!e->nbyweekno && !e->nbyyday && !e->bymday_pos && !e->bymday_neg && !e->nbyday) {
    if (e->freq == DN_FREQ_YEARLY) {
      if (!e->bymonth) e->bymonth = 1u << m;
      e->bymday_pos = 1u << d;
    } else if (e->freq == DN_FREQ_MONTHLY) e->bymday_pos = 1u << d;
    else if (e->freq == DN_FREQ_WEEKLY) { e->byday[0].nth = 0; e->byday[0].wday = (s8)dn_wday(start.day); e->nbyday = 1; }
  }
  /* ordinals mean something only in a month or a year */
  if (e->freq != DN_FREQ_MONTHLY && e->freq != DN_FREQ_YEARLY) {
    int i;
    for (i = 0; i < e->nbyday; i++) e->byday[i].nth = 0;
  }
  if (e->freq > DN_FREQ_HOURLY && !e->byhour) e->byhour = 1u << (start.sec / 3600);
  if (e->freq > DN_FREQ_MINUTELY && !e->byminute[0] && !e->byminute[1]) { int v = (int)(start.sec / 60 % 60); e->byminute[v >> 5] |= 1u << (v & 31); }
  if (e->freq > DN_FREQ_SECONDLY && !e->bysecond[0] && !e->bysecond[1]) { int v = (int)(start.sec % 60); e->bysecond[v >> 5] |= 1u << (v & 31); }
  switch (e->freq) {
  case DN_FREQ_YEARLY: it->day = dn_days_from_civil(y, 1, 1); break;
  case DN_FREQ_MONTHLY: it->day = dn_days_from_civil(y, m, 1); break;
  case DN_FREQ_WEEKLY: it->day = start.day - ((dn_wday(start.day) - e->wkst + 7) % 7); break;
  case DN_FREQ_DAILY: it->day = start.day; break;
  default: it->cur = start; it->day = start.day; break;
  }
  if (e->freq < DN_FREQ_SECONDLY || e->freq > DN_FREQ_YEARLY) it->done = 1;
}
void dn_recur_free(DnRecur *it)
{
  dn_free(it->set);
  dn_free(it->days);
  it->set = NULL;
  it->days = NULL;
  it->capset = it->capdays = 0;
}

static int year_len(int y) { return dn_days_in_month(y, 2) == 29 ? 366 : 365; }
/* the first day of week 1 of year y (weeks begin on wkst; week 1 has at least 4 days of y) */
static long week1(int y, int wkst)
{
  long jan1 = dn_days_from_civil(y, 1, 1);
  long ws = jan1 - ((dn_wday(jan1) - wkst + 7) % 7);
  return jan1 - ws >= 4 ? ws + 7 : ws;
}
static int weekno_match(const DnRRule *r, long day)
{
  int y = year_of(day), n, total, i, yy;
  long w1 = week1(y, r->wkst), w1n = week1(y + 1, r->wkst);
  if (day < w1) { yy = y - 1; w1n = w1; w1 = week1(yy, r->wkst); }
  else if (day >= w1n) { yy = y + 1; w1 = w1n; w1n = week1(yy + 1, r->wkst); }
  n = (int)((day - w1) / 7) + 1;
  total = (int)((w1n - w1) / 7);
  for (i = 0; i < r->nbyweekno; i++)
    if (r->byweekno[i] == n || r->byweekno[i] == n - total - 1) return 1;
  return 0;
}
static int add_day(DnRecur *it, long d)
{
  if (it->ndays == it->capdays) {
    int nc = it->capdays ? it->capdays * 2 : 32;
    long *nd = (long *)dn_realloc(it->days, (size_t)nc * sizeof *nd);
    if (!nd) return DN_ENOMEM;
    it->days = nd;
    it->capdays = nc;
  }
  it->days[it->ndays++] = d;
  return DN_OK;
}
/* the days the ordinal BYDAY parts pick in the current period */
static int nth_days(DnRecur *it)
{
  const DnRRule *r = &it->rr;
  int i, m, have = 0;
  it->ndays = 0;
  for (i = 0; i < r->nbyday; i++) if (r->byday[i].nth) have = 1;
  if (!have) return DN_OK;
  for (m = 1; m <= 12; m++) {
    long first, last;
    int j;
    if (r->freq == DN_FREQ_MONTHLY) {
      if (m != it->pm) continue;
      first = dn_days_from_civil(it->py, m, 1);
      last = first + dn_days_in_month(it->py, m) - 1;
    } else if (r->bymonth) {
      if (!(r->bymonth & (1u << m))) continue;
      first = dn_days_from_civil(it->py, m, 1);
      last = first + dn_days_in_month(it->py, m) - 1;
    } else {
      if (m != 1) continue;
      first = dn_days_from_civil(it->py, 1, 1);
      last = first + year_len(it->py) - 1;
    }
    for (j = 0; j < r->nbyday; j++) {
      int n = r->byday[j].nth, w = r->byday[j].wday;
      long d;
      if (!n) continue;
      if (n > 0) { d = first + (long)(n - 1) * 7; d += (w - dn_wday(d) + 7) % 7; }
      else { d = last + (long)(n + 1) * 7; d -= (dn_wday(d) - w + 7) % 7; }
      if (d >= first && d <= last && add_day(it, d)) return DN_ENOMEM;
    }
  }
  return DN_OK;
}
static int day_ok(DnRecur *it, long day)
{
  const DnRRule *r = &it->rr;
  int y, m, d, i;
  dn_civil_from_days(day, &y, &m, &d);
  if (r->bymonth && !(r->bymonth & (1u << m))) return 0;
  if (r->nbyweekno && !weekno_match(r, day)) return 0;
  if (r->nbyday) {
    int ok = 0, w = dn_wday(day), plain = 0, nth = 0;
    for (i = 0; i < r->nbyday; i++) {
      if (r->byday[i].nth) nth = 1;
      else { plain = 1; if (r->byday[i].wday == w) ok = 1; }
    }
    if (!ok && nth) for (i = 0; i < it->ndays; i++) if (it->days[i] == day) { ok = 1; break; }
    if (!ok && (plain || nth)) return 0;
  }
  if (r->bymday_pos || r->bymday_neg) {
    int neg = dn_days_in_month(y, m) - d + 1;
    if (!(r->bymday_pos & (1u << d)) && !(r->bymday_neg & (1u << neg))) return 0;
  }
  if (r->nbyyday) {
    int yd = (int)(day - dn_days_from_civil(y, 1, 1)) + 1, nyd = yd - year_len(y) - 1, ok = 0;
    for (i = 0; i < r->nbyyday; i++) if (r->byyday[i] == yd || r->byyday[i] == nyd) ok = 1;
    if (!ok) return 0;
  }
  return 1;
}
static int add_set(DnRecur *it, long day, long sec)
{
  if (it->nset == it->capset) {
    int nc = it->capset ? it->capset * 2 : 32;
    DnWall *ns;
    if (nc > MAX_SET) return DN_ELIMIT;
    if (!(ns = (DnWall *)dn_realloc(it->set, (size_t)nc * sizeof *ns))) return DN_ENOMEM;
    it->set = ns;
    it->capset = nc;
  }
  it->set[it->nset++] = norm(day, sec);
  return DN_OK;
}
static int wall_sort(const void *a, const void *b) { return dn_wall_cmp(*(const DnWall *)a, *(const DnWall *)b); }

/* the times of one period into it->set, sorted, BYSETPOS applied; returns 1 if its days were all filtered */
static int fill(DnRecur *it)
{
  const DnRRule *r = &it->rr;
  long d0, d1, d;
  int h, mi, s, any = 0, err;
  it->nset = it->iset = 0;
  if (r->freq >= DN_FREQ_DAILY) {
    switch (r->freq) {
    case DN_FREQ_YEARLY: d0 = it->day; d1 = d0 + year_len(it->py); break;
    case DN_FREQ_MONTHLY: d0 = it->day; d1 = d0 + dn_days_in_month(it->py, it->pm); break;
    case DN_FREQ_WEEKLY: d0 = it->day; d1 = d0 + 7; if (d0 < it->start.day) d0 = it->start.day; break;   /* dateutil's first week starts at the start */
    default: d0 = it->day; d1 = d0 + 1; break;
    }
    if ((err = nth_days(it))) { it->err = err; it->done = 1; return 0; }
    for (d = d0; d < d1; d++) {
      if (!day_ok(it, d)) continue;
      any = 1;
      for (h = 0; h < 24; h++) {
        if (!(r->byhour & (1u << h))) continue;
        for (mi = 0; mi < 60; mi++) {
          if (!has_bit(r->byminute, mi)) continue;
          for (s = 0; s <= 60; s++) {
            if (!has_bit(r->bysecond, s) || s == 60) continue;
            if ((err = add_set(it, d, (long)h * 3600 + mi * 60 + s))) { it->err = err; it->done = 1; return 0; }
          }
        }
      }
    }
  } else {
    DnWall c = it->cur;
    int ch = (int)(c.sec / 3600), cm = (int)(c.sec / 60 % 60), cs = (int)(c.sec % 60);
    int y, m, dd;
    dn_civil_from_days(c.day, &y, &m, &dd);
    it->py = y;
    it->pm = m;
    if ((err = nth_days(it))) { it->err = err; it->done = 1; return 0; }
    if (!day_ok(it, c.day)) return 1;
    any = 1;
    if (r->byhour && !(r->byhour & (1u << ch))) return 0;
    if (r->freq <= DN_FREQ_MINUTELY && (r->byminute[0] || r->byminute[1]) && !has_bit(r->byminute, cm)) return 0;
    if (r->freq == DN_FREQ_SECONDLY && (r->bysecond[0] || r->bysecond[1]) && !has_bit(r->bysecond, cs)) return 0;
    for (mi = 0; mi < 60; mi++) {
      if (r->freq == DN_FREQ_HOURLY ? !has_bit(r->byminute, mi) : mi != cm) continue;
      for (s = 0; s < 60; s++) {
        if (r->freq == DN_FREQ_SECONDLY ? s != cs : !has_bit(r->bysecond, s)) continue;
        if ((err = add_set(it, c.day, (long)ch * 3600 + mi * 60 + s))) { it->err = err; it->done = 1; return 0; }
      }
    }
  }
  if (it->nset > 1) qsort(it->set, (size_t)it->nset, sizeof *it->set, wall_sort);
  if (r->nbysetpos && it->nset) {
    DnWall pick[DN_RR_MAXLIST];
    int np = 0, i, j;
    for (i = 0; i < r->nbysetpos; i++) {
      int p = r->bysetpos[i], k = p > 0 ? p - 1 : it->nset + p;
      if (k < 0 || k >= it->nset) continue;
      for (j = 0; j < np; j++) if (!dn_wall_cmp(pick[j], it->set[k])) break;
      if (j == np) pick[np++] = it->set[k];
    }
    if (np > 1) qsort(pick, (size_t)np, sizeof *pick, wall_sort);
    memcpy(it->set, pick, (size_t)np * sizeof *pick);
    it->nset = np;
  }
  return !any;
}
static void advance(DnRecur *it, int filtered)
{
  const DnRRule *r = &it->rr;
  long step;
  switch (r->freq) {
  case DN_FREQ_YEARLY:
    it->py += r->interval;
    it->day = dn_days_from_civil(it->py, 1, 1);
    break;
  case DN_FREQ_MONTHLY:
    {
      long mm = (long)it->pm - 1 + r->interval;
      it->py += (int)(mm / 12);
      it->pm = (int)(mm % 12) + 1;
      it->day = dn_days_from_civil(it->py, it->pm, 1);
    }
    break;
  case DN_FREQ_WEEKLY: it->day += 7L * r->interval; break;
  case DN_FREQ_DAILY: it->day += r->interval; break;
  default:
    step = r->freq == DN_FREQ_HOURLY ? 3600L : r->freq == DN_FREQ_MINUTELY ? 60L : 1L;
    step *= r->interval;
    if (filtered && step < 86400) {
      /* the whole day is out: to the last step in it */
      long left = 86399L - it->cur.sec;
      it->cur = dn_wall_add(it->cur, left / step * step);
    }
    it->cur = dn_wall_add(it->cur, step);
    it->day = it->cur.day;
    break;
  }
  if (it->day > last_day || it->py > 2200) it->done = 1;
  if (--it->budget <= 0) { it->done = 1; it->err = DN_ELIMIT; }
}
static int past_until(DnRecur *it, DnWall w)
{
  const DnRRule *r = &it->rr;
  if (!r->has_until) return 0;
  if (r->until_date) return w.day > r->until.day;
  if (r->until_utc && it->zone) {
    int off = offset_wall(it->zone, w);
    w = dn_wall_add(w, -(long)off * 60);
  }
  return dn_wall_cmp(w, r->until) > 0;
}
int dn_recur_next(DnRecur *it, DnWall *w)
{
  for (;;) {
    while (it->iset < it->nset) {
      DnWall c = it->set[it->iset++];
      if (past_until(it, c)) { it->done = 1; it->nset = 0; return DN_ENOTFOUND; }
      if (dn_wall_cmp(c, it->start) < 0) continue;
      if (it->left >= 0) {
        if (it->left == 0) { it->done = 1; it->nset = 0; return DN_ENOTFOUND; }
        it->left--;
      }
      if (it->has_min && dn_wall_cmp(c, it->min) < 0) continue;
      *w = c;
      return DN_OK;
    }
    if (it->done) return DN_ENOTFOUND;
    {
      int filtered = fill(it);
      if (it->done) return DN_ENOTFOUND;
      advance(it, filtered);
    }
  }
}
void dn_recur_skip(DnRecur *it, DnWall from)
{
  const DnRRule *r = &it->rr;
  it->min = from;
  it->has_min = 1;
  if (it->left >= 0 || it->done || dn_wall_cmp(from, it->start) <= 0) return;
  it->nset = it->iset = 0;
  switch (r->freq) {
  case DN_FREQ_YEARLY:
    {
      int y = year_of(from.day), k = (y - 1 - it->py) / r->interval;
      if (k > 0) { it->py += k * r->interval; it->day = dn_days_from_civil(it->py, 1, 1); }
    }
    break;
  case DN_FREQ_MONTHLY:
    {
      int y, m, d;
      long have, want, k;
      dn_civil_from_days(from.day, &y, &m, &d);
      have = (long)it->py * 12 + it->pm - 1;
      want = (long)y * 12 + m - 1 - 1;
      k = (want - have) / r->interval;
      if (k > 0) {
        have += k * r->interval;
        it->py = (int)(have / 12);
        it->pm = (int)(have % 12) + 1;
        it->day = dn_days_from_civil(it->py, it->pm, 1);
      }
    }
    break;
  case DN_FREQ_WEEKLY:
    {
      long k = (from.day - 7 - it->day) / (7L * r->interval);
      if (k > 0) it->day += k * 7L * r->interval;
    }
    break;
  case DN_FREQ_DAILY:
    {
      long k = (from.day - 1 - it->day) / r->interval;
      if (k > 0) it->day += k * r->interval;
    }
    break;
  default:
    break;
  }
}
