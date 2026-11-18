/* flowed.c - see flowed.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include "flowed.h"

int dn_flowed_decode(const char *s, size_t n, int delsp, DnBuf *out)
{
  size_t i = 0;
  int open_depth = -1;      /* the depth of the paragraph being joined, -1: none */
  while (i < n) {
    size_t e = i, ce;
    int depth = 0, soft;
    while (e < n && s[e] != '\n') e++;
    ce = e;
    if (ce > i && s[ce - 1] == '\r') ce--;
    while (i < ce && s[i] == '>') { depth++; i++; }
    if (i < ce && s[i] == ' ') i++;            /* space-stuffing (or the space after the quote marks) */
    /* the signature separator "-- " is never soft */
    soft = ce > i && s[ce - 1] == ' ' && !(ce - i == 3 && !memcmp(s + i, "-- ", 3));
    if (open_depth >= 0 && depth != open_depth) {   /* a soft line followed by another depth: ends there */
      dn_buf_addc(out, '\n');
      open_depth = -1;
    }
    if (open_depth < 0 && depth) {
      int k;
      for (k = 0; k < depth; k++) dn_buf_addc(out, '>');
      dn_buf_addc(out, ' ');
    }
    if (soft) {
      dn_buf_add(out, s + i, ce - i - (delsp ? 1 : 0));
      open_depth = depth;
    } else {
      dn_buf_add(out, s + i, ce - i);
      if (e < n) dn_buf_addc(out, '\n');
      open_depth = -1;
    }
    i = e < n ? e + 1 : e;
  }
  if (open_depth >= 0) dn_buf_addc(out, '\n');
  return out->oom ? DN_ENOMEM : DN_OK;
}

static void flowed_line(DnBuf *out, int depth, const char *t, size_t len, int soft, const char *eol)
{
  int k;
  for (k = 0; k < depth; k++) dn_buf_addc(out, '>');
  /* stuffed: after quote marks always (readable), else when the line could be misread */
  if (depth || (len && (t[0] == ' ' || t[0] == '>')) || (len >= 5 && !memcmp(t, "From ", 5))) dn_buf_addc(out, ' ');
  dn_buf_add(out, t, len);
  if (soft) dn_buf_addc(out, ' ');
  dn_buf_adds(out, eol);
}

int dn_flowed_encode(const char *s, size_t n, int width, const char *eol, DnBuf *out)
{
  size_t i = 0;
  if (width < 20) width = 20;
  if (width > 78) width = 78;
  if (!eol) eol = "\r\n";
  while (i < n) {
    size_t e = i, ce, p;
    int depth = 0, room;
    while (e < n && s[e] != '\n') e++;
    ce = e;
    if (ce > i && s[ce - 1] == '\r') ce--;
    while (i < ce && (s[i] == '>')) { depth++; i++; if (i < ce && s[i] == ' ' && i + 1 < ce && s[i + 1] == '>') i++; }
    if (depth && i < ce && s[i] == ' ') i++;
    while (ce > i && s[ce - 1] == ' ' && !(ce - i == 3 && !memcmp(s + i, "-- ", 3))) ce--;   /* trailing spaces would read as soft */
    room = width - depth - 2;
    if (room < 10) room = 10;
    p = i;
    if (p == ce) flowed_line(out, depth, s + p, 0, 0, eol);
    while (p < ce) {
      size_t len = ce - p, cut;
      if (len <= (size_t)room) { flowed_line(out, depth, s + p, len, 0, eol); break; }
      /* break after the last space within room; a word longer than room stays whole */
      cut = (size_t)room;
      while (cut > 0 && s[p + cut] != ' ') cut--;
      if (cut == 0) {
        cut = (size_t)room;
        while (p + cut < ce && s[p + cut] != ' ') cut++;
        if (p + cut >= ce) { flowed_line(out, depth, s + p, ce - p, 0, eol); break; }
      }
      flowed_line(out, depth, s + p, cut, 1, eol);
      p += cut + 1;
      while (p < ce && s[p] == ' ') p++;
    }
    i = e < n ? e + 1 : e;
  }
  return out->oom ? DN_ENOMEM : DN_OK;
}
