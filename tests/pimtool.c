/*
 * pimtool.c - the calendar and contacts core on the command line, for tests/check_pim.py (which
 * checks it against Python's icalendar, vobject, dateutil and zoneinfo):
 *
 *   pimtool ics FILE                 the file read and written back (iCalendar)
 *   pimtool vcf FILE 3|4             the cards read and written back as vCard 3.0 or 4.0
 *   pimtool instances FILE FROM TO ZONE
 *                                    every instance in [FROM, TO) (UTC, 20261118T000000Z), seen
 *                                    from ZONE: "start end summary" in UTC, one a line
 *   pimtool offset ZONE T            the built-in zone's offset (minutes) at UTC instant T (seconds)
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../core/dn.h"
#include "../core/datetime.h"
#include "../core/recur.h"
#include "../core/ical.h"
#include "../core/calendar.h"
#include "../core/vcard.h"

static char *slurp(const char *path, size_t *n)
{
  FILE *fp = fopen(path, "rb");
  long len;
  char *p;
  if (!fp) return NULL;
  fseek(fp, 0, SEEK_END);
  len = ftell(fp);
  fseek(fp, 0, SEEK_SET);
  if (len < 0 || !(p = (char *)dn_alloc((size_t)len + 1))) { fclose(fp); return NULL; }
  if (fread(p, 1, (size_t)len, fp) != (size_t)len) { fclose(fp); dn_free(p); return NULL; }
  fclose(fp);
  p[len] = 0;
  *n = (size_t)len;
  return p;
}
static DnTime utc(const char *s)
{
  DnWall w;
  int fl;
  if (dn_wall_parse(s, &w, &fl)) { fprintf(stderr, "pimtool: bad time %s\n", s); exit(2); }
  return dn_zone_to_utc(dn_zone_utc(), w);
}

int main(int argc, char **argv)
{
  char *d;
  size_t n;
  DnBuf out;
  if (argc >= 4 && !strcmp(argv[1], "offset")) {
    const DnZone *z = dn_zone_find(argv[2]);
    if (!z) { printf("none\n"); return 1; }
    printf("%d\n", dn_zone_offset(z, (DnTime)strtoul(argv[3], NULL, 10)));
    return 0;
  }
  if (argc < 3 || !(d = slurp(argv[2], &n))) { fprintf(stderr, "usage: pimtool ics|vcf|instances FILE ...\n"); return 2; }
  dn_buf_init(&out);
  if (!strcmp(argv[1], "ics")) {
    DnIcal c;
    if (dn_ical_read(d, n, &c)) return 1;
    dn_ical_write(c.item, c.n, c.method, c.name, &out);
    fwrite(out.p, 1, out.n, stdout);
    dn_ical_free(&c);
  } else if (!strcmp(argv[1], "vcf") && argc >= 4) {
    DnContact **v;
    int k, i;
    if (dn_vcard_read(d, n, &v, &k)) return 1;
    for (i = 0; i < k; i++) { dn_vcard_write(v[i], atoi(argv[3]), &out); dn_contact_free(v[i]); }
    dn_free(v);
    if (out.n) fwrite(out.p, 1, out.n, stdout);
  } else if (!strcmp(argv[1], "instances") && argc >= 6) {
    DnIcal c;
    DnCalSet set;
    DnCal cal, *cp = &cal;
    DnInstList l;
    int i;
    if (dn_ical_read(d, n, &c)) return 1;
    memset(&set, 0, sizeof set);
    memset(&cal, 0, sizeof cal);
    cal.kind = DN_CAL_EVENTS;
    cal.visible = 1;
    cal.item = c.item;
    cal.n = c.n;
    set.cal = &cp;
    set.ncal = 1;
    if (!(set.view = dn_zone_find(argv[5]))) { fprintf(stderr, "pimtool: no zone %s\n", argv[5]); return 2; }
    if (dn_cal_instances(&set, NULL, utc(argv[3]), utc(argv[4]), &l)) return 1;
    for (i = 0; i < l.n; i++) {
      char a[24], b[24];
      dn_wall_format(dn_ct_utc(l.v[i].start).w, DN_WP_UTC, a);
      dn_wall_format(dn_ct_utc(l.v[i].end).w, DN_WP_UTC, b);
      printf("%s %s %s\n", a, b, l.v[i].item->summary ? l.v[i].item->summary : "");
    }
    dn_insts_free(&l);
    dn_ical_free(&c);
  } else return 2;
  dn_buf_free(&out);
  dn_free(d);
  return 0;
}
