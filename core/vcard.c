/* vcard.c - see vcard.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "vcard.h"
#include "transfer.h"
#include "datetime.h"

#define MAX_LABELED 100

DnContact *dn_contact_new(void) { return (DnContact *)dn_calloc(1, sizeof(DnContact)); }
static void labeled_free(DnLabeled *l, int n)
{
  int i;
  for (i = 0; i < n; i++) { dn_free(l[i].value); dn_free(l[i].type); }
  dn_free(l);
}
static void postal_clear(DnPostal *a)
{
  dn_free(a->type); dn_free(a->pobox); dn_free(a->ext); dn_free(a->street); dn_free(a->city);
  dn_free(a->region); dn_free(a->code); dn_free(a->country);
}
void dn_contact_free(DnContact *c)
{
  int i;
  if (!c) return;
  dn_free(c->uid); dn_free(c->fn); dn_free(c->family); dn_free(c->given); dn_free(c->middle); dn_free(c->prefix); dn_free(c->suffix);
  dn_free(c->nickname); dn_free(c->org); dn_free(c->dept); dn_free(c->title); dn_free(c->role);
  labeled_free(c->email, c->nemail);
  labeled_free(c->tel, c->ntel);
  for (i = 0; i < c->nadr; i++) postal_clear(&c->adr[i]);
  dn_free(c->adr);
  labeled_free(c->url, c->nurl);
  labeled_free(c->impp, c->nimpp);
  dn_free(c->note);
  dn_ic_strings_free(c->cat, c->ncat);
  dn_ic_strings_free(c->member, c->nmember);
  dn_free(c->photo); dn_free(c->photo_type); dn_free(c->photo_uri);
  dn_free(c->extra);
  dn_free(c);
}
int dn_contact_set(char **field, const char *v) { return dn_item_set(field, v); }
int dn_labeled_add(DnLabeled **arr, int *n, const char *value, const char *type)
{
  DnLabeled *na;
  int i;
  if (!value || !*value) return DN_OK;
  for (i = 0; i < *n; i++) if (!dn_casecmp((*arr)[i].value, value)) return DN_OK;
  if (*n >= MAX_LABELED) return DN_ELIMIT;
  if (!(na = (DnLabeled *)dn_realloc(*arr, (size_t)(*n + 1) * sizeof *na))) return DN_ENOMEM;
  *arr = na;
  na[*n].value = dn_strdup(value);
  na[*n].type = dn_strdup(type ? type : "");
  if (!na[*n].value || !na[*n].type) { dn_free(na[*n].value); dn_free(na[*n].type); return DN_ENOMEM; }
  (*n)++;
  return DN_OK;
}
static int dupf(char **d, const char *s) { *d = NULL; return s && !(*d = dn_strdup(s)); }
int dn_contact_add_adr(DnContact *c, const DnPostal *a)
{
  DnPostal *na, *p;
  int bad;
  if (c->nadr >= MAX_LABELED) return DN_ELIMIT;
  if (!(na = (DnPostal *)dn_realloc(c->adr, (size_t)(c->nadr + 1) * sizeof *na))) return DN_ENOMEM;
  c->adr = na;
  p = &na[c->nadr];
  bad = dupf(&p->type, a->type ? a->type : "") | dupf(&p->pobox, a->pobox) | dupf(&p->ext, a->ext) | dupf(&p->street, a->street) |
        dupf(&p->city, a->city) | dupf(&p->region, a->region) | dupf(&p->code, a->code) | dupf(&p->country, a->country);
  if (bad) { postal_clear(p); return DN_ENOMEM; }
  c->nadr++;
  return DN_OK;
}
static int add_str(char ***arr, int *n, const char *v, int max)
{
  char **na, *d;
  int i;
  if (!v || !*v) return DN_OK;
  for (i = 0; i < *n; i++) if (!dn_casecmp((*arr)[i], v)) return DN_OK;
  if (*n >= max) return DN_ELIMIT;
  if (!(d = dn_strdup(v))) return DN_ENOMEM;
  if (!(na = (char **)dn_realloc(*arr, (size_t)(*n + 1) * sizeof *na))) { dn_free(d); return DN_ENOMEM; }
  *arr = na;
  na[(*n)++] = d;
  return DN_OK;
}
int dn_contact_add_cat(DnContact *c, const char *name) { return add_str(&c->cat, &c->ncat, name, 64); }
int dn_contact_add_member(DnContact *c, const char *uri) { return add_str(&c->member, &c->nmember, uri, 5000); }
DnContact *dn_contact_dup(const DnContact *s)
{
  DnContact *d = dn_contact_new();
  int i, bad = 0;
  if (!d) return NULL;
  d->id = s->id;
  bad |= dupf(&d->uid, s->uid) | dupf(&d->fn, s->fn) | dupf(&d->family, s->family) | dupf(&d->given, s->given) | dupf(&d->middle, s->middle);
  bad |= dupf(&d->prefix, s->prefix) | dupf(&d->suffix, s->suffix) | dupf(&d->nickname, s->nickname) | dupf(&d->org, s->org);
  bad |= dupf(&d->dept, s->dept) | dupf(&d->title, s->title) | dupf(&d->role, s->role) | dupf(&d->note, s->note);
  bad |= dupf(&d->photo_type, s->photo_type) | dupf(&d->photo_uri, s->photo_uri) | dupf(&d->extra, s->extra);
  for (i = 0; i < s->nemail && !bad; i++) bad = dn_labeled_add(&d->email, &d->nemail, s->email[i].value, s->email[i].type) != 0;
  for (i = 0; i < s->ntel && !bad; i++) bad = dn_labeled_add(&d->tel, &d->ntel, s->tel[i].value, s->tel[i].type) != 0;
  for (i = 0; i < s->nurl && !bad; i++) bad = dn_labeled_add(&d->url, &d->nurl, s->url[i].value, s->url[i].type) != 0;
  for (i = 0; i < s->nimpp && !bad; i++) bad = dn_labeled_add(&d->impp, &d->nimpp, s->impp[i].value, s->impp[i].type) != 0;
  for (i = 0; i < s->nadr && !bad; i++) bad = dn_contact_add_adr(d, &s->adr[i]) != 0;
  for (i = 0; i < s->ncat && !bad; i++) bad = dn_contact_add_cat(d, s->cat[i]) != 0;
  for (i = 0; i < s->nmember && !bad; i++) bad = dn_contact_add_member(d, s->member[i]) != 0;
  if (s->nphoto && !bad) {
    if (!(d->photo = (char *)dn_alloc(s->nphoto))) bad = 1;
    else { memcpy(d->photo, s->photo, s->nphoto); d->nphoto = s->nphoto; }
  }
  d->bday_y = s->bday_y; d->bday_m = s->bday_m; d->bday_d = s->bday_d;
  d->anniv_y = s->anniv_y; d->anniv_m = s->anniv_m; d->anniv_d = s->anniv_d;
  d->favorite = s->favorite;
  d->group = s->group;
  d->rev = s->rev;
  if (bad) { dn_contact_free(d); return NULL; }
  return d;
}

const char *dn_contact_name(const DnContact *c)
{
  static char buf[256];
  if (c->fn && *c->fn) return c->fn;
  if ((c->given && *c->given) || (c->family && *c->family)) {
    snprintf(buf, sizeof buf, "%s%s%s", c->given ? c->given : "", c->given && *c->given && c->family && *c->family ? " " : "", c->family ? c->family : "");
    return buf;
  }
  if (c->org && *c->org) return c->org;
  if (c->nemail) return c->email[0].value;
  return "";
}
int dn_contact_file_as(const DnContact *c, DnBuf *out)
{
  if (c->family && *c->family) {
    dn_buf_adds(out, c->family);
    if (c->given && *c->given) { dn_buf_adds(out, ", "); dn_buf_adds(out, c->given); }
  } else dn_buf_adds(out, dn_contact_name(c));
  return out->oom ? DN_ENOMEM : DN_OK;
}
static int has_type(const char *types, const char *t)
{
  size_t n = strlen(t);
  const char *s = types;
  while (s && *s) {
    const char *e = strchr(s, ',');
    size_t k = e ? (size_t)(e - s) : strlen(s);
    if (k == n && !dn_ncasecmp(s, t, n)) return 1;
    s = e ? e + 1 : NULL;
  }
  return 0;
}
const char *dn_contact_email(const DnContact *c)
{
  int i;
  for (i = 0; i < c->nemail; i++) if (has_type(c->email[i].type, "pref")) return c->email[i].value;
  return c->nemail ? c->email[0].value : NULL;
}
int dn_contact_has_email(const DnContact *c, const char *addr)
{
  int i;
  if (!addr) return 0;
  for (i = 0; i < c->nemail; i++) if (!dn_casecmp(c->email[i].value, addr)) return 1;
  return 0;
}
int dn_contact_set_name(DnContact *c, const char *name)
{
  static const char *const prefixes[] = { "Mr.", "Mrs.", "Ms.", "Dr.", "Prof.", "Mr", "Mrs", "Ms", "Dr", "Prof", "Herr", "Frau", "M.", "Mme", "Sr.", "Sra." };
  char *w[16], *copy, *p, *comma;
  int n = 0, i, first = 0, r;
  if (!name) return DN_OK;
  if (!(copy = dn_strdup(name))) return DN_ENOMEM;
  dn_trim(copy);
  if ((r = dn_contact_set(&c->fn, copy))) { dn_free(copy); return r; }
  dn_contact_set(&c->prefix, NULL); dn_contact_set(&c->given, NULL); dn_contact_set(&c->middle, NULL); dn_contact_set(&c->family, NULL);
  if ((comma = strchr(copy, ','))) {
    /* "Lovelace, Ada King" */
    *comma = 0;
    r = dn_contact_set(&c->family, dn_trim(copy));
    p = dn_trim(comma + 1);
    if (!r && *p) {
      char *sp = strchr(p, ' ');
      if (sp) { *sp = 0; r = dn_contact_set(&c->given, p) || dn_contact_set(&c->middle, dn_trim(sp + 1)); }
      else r = dn_contact_set(&c->given, p);
    }
    dn_free(copy);
    return r ? DN_ENOMEM : DN_OK;
  }
  for (p = strtok(copy, " \t"); p && n < 16; p = strtok(NULL, " \t")) w[n++] = p;
  r = 0;
  if (n > 1) for (i = 0; i < (int)(sizeof prefixes / sizeof *prefixes); i++) if (!strcmp(w[0], prefixes[i])) { r = dn_contact_set(&c->prefix, w[0]); first = 1; break; }
  if (n - first == 1) r |= dn_contact_set(&c->given, w[first]);
  else if (n - first >= 2) {
    DnBuf mid;
    dn_buf_init(&mid);
    for (i = first + 1; i < n - 1; i++) { if (mid.n) dn_buf_addc(&mid, ' '); dn_buf_adds(&mid, w[i]); }
    r |= dn_contact_set(&c->given, w[first]) | dn_contact_set(&c->family, w[n - 1]);
    if (mid.n) r |= dn_contact_set(&c->middle, dn_buf_str(&mid));
    if (mid.oom) r = 1;
    dn_buf_free(&mid);
  }
  dn_free(copy);
  return r ? DN_ENOMEM : DN_OK;
}

/* ---- reading */
/* the types of a property as a lower-case comma list (TYPE=a,b;TYPE=c, 2.1's bare ones, PREF=1) */
static char *types_of(const DnIcProp *p)
{
  DnBuf b;
  int i;
  dn_buf_init(&b);
  for (i = 0; i < p->nparam; i++) {
    const char *v = p->param[i].value;
    if (!strcmp(p->param[i].name, "TYPE")) {
      for (; *v; v++) {
        if (*v == ',' || *v == ' ') { if (b.n && b.p[b.n - 1] != ',') dn_buf_addc(&b, ','); continue; }
        dn_buf_addc(&b, dn_lower((u8)*v));
      }
      if (b.n && b.p[b.n - 1] != ',') dn_buf_addc(&b, ',');
    } else if (!strcmp(p->param[i].name, "PREF")) dn_buf_adds(&b, "pref,");
  }
  while (b.n && b.p[b.n - 1] == ',') b.n--;
  if (b.p) b.p[b.n] = 0;
  /* "internet" (3.0's default for EMAIL) says nothing */
  {
    char *t = dn_buf_take(&b), *s;
    if (!t) return NULL;
    while ((s = strstr(t, "internet"))) {
      size_t k = 8;
      if (s[k] == ',') k++;
      else if (s > t && s[-1] == ',') { s--; k++; }
      memmove(s, s + k, strlen(s + k) + 1);
    }
    return t;
  }
}
static int read_date(const char *v, int *y, int *m, int *d)
{
  DnWall w;
  int fl, yy, mm, dd;
  while (*v == ' ') v++;
  if (v[0] == '-' && v[1] == '-') {
    /* --MMDD, --MM-DD */
    const char *p = v + 2;
    if (p[0] >= '0' && p[0] <= '9' && p[1] >= '0' && p[1] <= '9') {
      mm = (p[0] - '0') * 10 + (p[1] - '0');
      p += 2;
      if (*p == '-') p++;
      if (p[0] >= '0' && p[0] <= '9' && p[1] >= '0' && p[1] <= '9') {
        dd = (p[0] - '0') * 10 + (p[1] - '0');
        if (mm >= 1 && mm <= 12 && dd >= 1 && dd <= dn_days_in_month(2000, mm)) { *y = 0; *m = mm; *d = dd; return 1; }
      }
    }
    return 0;
  }
  {
    char tmp[40];
    size_t n = strlen(v);
    if (n >= sizeof tmp) return 0;
    memcpy(tmp, v, n + 1);
    if (n > 10 && tmp[10] == 'T') tmp[10] = 0;        /* 1965-06-15T00:00:00Z: the date */
    else if (n > 8 && tmp[8] == 'T') tmp[8] = 0;
    if (dn_wall_parse(tmp, &w, &fl)) return 0;
    dn_civil_from_days(w.day, &yy, &mm, &dd);
    /* Apple's 1604 for "no year" */
    *y = yy == 1604 ? 0 : yy;
    *m = mm;
    *d = dd;
    return 1;
  }
}
static const char *type_ext(const char *t)
{
  if (!t) return NULL;
  if (!dn_casecmp(t, "JPEG") || !dn_casecmp(t, "JPG")) return "image/jpeg";
  if (!dn_casecmp(t, "PNG")) return "image/png";
  if (!dn_casecmp(t, "GIF")) return "image/gif";
  if (!dn_casecmp(t, "BMP")) return "image/bmp";
  if (strchr(t, '/')) return t;
  return NULL;
}
static int read_photo(DnContact *c, const DnIcProp *p)
{
  const char *v = p->value, *enc = dn_ic_param(p, "ENCODING"), *t = dn_ic_param(p, "TYPE"), *mt = dn_ic_param(p, "MEDIATYPE");
  DnBuf b;
  const char *type = type_ext(mt ? mt : t);
  if (c->photo || c->photo_uri) return DN_OK;
  dn_buf_init(&b);
  if (dn_casestarts(v, "data:")) {
    const char *comma = strchr(v, ','), *semi;
    if (!comma) return DN_OK;
    semi = strchr(v, ';');
    if (semi && semi < comma && dn_casestarts(semi, ";base64")) {
      char tt[64];
      size_t k = (size_t)(semi - v - 5);
      if (k < sizeof tt) { memcpy(tt, v + 5, k); tt[k] = 0; if (!dn_contact_set(&c->photo_type, tt)) type = NULL; else return DN_ENOMEM; }
      dn_base64_decode(comma + 1, strlen(comma + 1), &b);
    } else return DN_OK;
  } else if (enc && (!dn_casecmp(enc, "b") || !dn_casecmp(enc, "BASE64"))) {
    dn_base64_decode(v, strlen(v), &b);
  } else {
    /* a link: kept, never fetched */
    return dn_contact_set(&c->photo_uri, v);
  }
  if (b.oom) { dn_buf_free(&b); return DN_ENOMEM; }
  if (!b.n || b.n > (size_t)DN_VCARD_PHOTO_MAX) { dn_buf_free(&b); return DN_OK; }
  c->nphoto = b.n;
  c->photo = dn_buf_take(&b);
  if (!c->photo) { c->nphoto = 0; return DN_ENOMEM; }
  if (type && !c->photo_type && dn_contact_set(&c->photo_type, type)) return DN_ENOMEM;
  return DN_OK;
}
static int read_card(const DnIcComp *k, DnContact **out)
{
  DnContact *c = dn_contact_new();
  DnBuf extra;
  int i, r = DN_OK;
  *out = NULL;
  if (!c) return DN_ENOMEM;
  dn_buf_init(&extra);
  for (i = 0; i < k->nprop && !r; i++) {
    const DnIcProp *p = &k->prop[i];
    const char *n = p->name;
    char **field = NULL;
    if (!strcmp(n, "VERSION") || !strcmp(n, "PRODID")) continue;
    if (!strcmp(n, "FN")) field = &c->fn;
    else if (!strcmp(n, "NICKNAME")) field = &c->nickname;
    else if (!strcmp(n, "TITLE")) field = &c->title;
    else if (!strcmp(n, "ROLE")) field = &c->role;
    else if (!strcmp(n, "NOTE")) field = &c->note;
    else if (!strcmp(n, "UID")) field = &c->uid;
    if (field) {
      if (*field) r = dn_ic_prop_write(&extra, p);
      else if (!(*field = dn_ic_text(p->value))) r = DN_ENOMEM;
    } else if (!strcmp(n, "N") && !c->family && !c->given) {
      char **v;
      int nv;
      if (dn_ic_split(p->value, ';', &v, &nv)) r = DN_ENOMEM;
      else {
        char **f[5];
        int j;
        f[0] = &c->family; f[1] = &c->given; f[2] = &c->middle; f[3] = &c->prefix; f[4] = &c->suffix;
        for (j = 0; j < nv && j < 5 && !r; j++) if (v[j][0]) r = dn_contact_set(f[j], dn_trim(v[j]));
        dn_ic_strings_free(v, nv);
      }
    } else if (!strcmp(n, "ORG") && !c->org) {
      char **v;
      int nv;
      if (dn_ic_split(p->value, ';', &v, &nv)) r = DN_ENOMEM;
      else {
        if (nv > 0 && v[0][0]) r = dn_contact_set(&c->org, v[0]);
        if (!r && nv > 1 && v[1][0]) r = dn_contact_set(&c->dept, v[1]);
        dn_ic_strings_free(v, nv);
      }
    } else if (!strcmp(n, "EMAIL") || !strcmp(n, "TEL") || !strcmp(n, "URL") || !strcmp(n, "IMPP") || !strcmp(n, "X-SKYPE")) {
      char *t = types_of(p), *v = dn_ic_text(p->value);
      if (!t || !v) r = DN_ENOMEM;
      else {
        const char *val = v;
        while (*val == ' ') val++;
        if (!strcmp(n, "EMAIL")) { if (dn_casestarts(val, "mailto:")) val += 7; r = dn_labeled_add(&c->email, &c->nemail, val, t); }
        else if (!strcmp(n, "TEL")) { if (dn_casestarts(val, "tel:")) val += 4; r = dn_labeled_add(&c->tel, &c->ntel, val, t); }
        else if (!strcmp(n, "URL")) r = dn_labeled_add(&c->url, &c->nurl, val, t);
        else r = dn_labeled_add(&c->impp, &c->nimpp, val, t);
        if (r == DN_ELIMIT) r = DN_OK;
      }
      dn_free(t);
      dn_free(v);
    } else if (!strcmp(n, "ADR")) {
      char **v, *t = types_of(p);
      int nv;
      if (!t || dn_ic_split(p->value, ';', &v, &nv)) r = DN_ENOMEM;
      else {
        DnPostal a;
        memset(&a, 0, sizeof a);
        a.type = t;
        if (nv > 0) a.pobox = v[0];
        if (nv > 1) a.ext = v[1];
        if (nv > 2) a.street = v[2];
        if (nv > 3) a.city = v[3];
        if (nv > 4) a.region = v[4];
        if (nv > 5) a.code = v[5];
        if (nv > 6) a.country = v[6];
        r = dn_contact_add_adr(c, &a);
        if (r == DN_ELIMIT) r = DN_OK;
        dn_ic_strings_free(v, nv);
      }
      dn_free(t);
    } else if (!strcmp(n, "BDAY")) {
      if (!read_date(p->value, &c->bday_y, &c->bday_m, &c->bday_d)) r = dn_ic_prop_write(&extra, p);
    } else if (!strcmp(n, "ANNIVERSARY") || !strcmp(n, "X-ANNIVERSARY") || !strcmp(n, "X-MS-ANNIVERSARY")) {
      if (c->anniv_m || !read_date(p->value, &c->anniv_y, &c->anniv_m, &c->anniv_d)) r = dn_ic_prop_write(&extra, p);
    } else if (!strcmp(n, "CATEGORIES")) {
      char **v;
      int nv, j;
      if (dn_ic_split(p->value, ',', &v, &nv)) r = DN_ENOMEM;
      else {
        for (j = 0; j < nv && !r; j++) { r = dn_contact_add_cat(c, dn_trim(v[j])); if (r == DN_ELIMIT) r = DN_OK; }
        dn_ic_strings_free(v, nv);
      }
    } else if (!strcmp(n, "PHOTO")) r = read_photo(c, p);
    else if (!strcmp(n, "KIND") || !strcmp(n, "X-ADDRESSBOOKSERVER-KIND")) {
      if (!dn_casecmp(p->value, "group")) c->group = 1;
      else if (dn_casecmp(p->value, "individual")) r = dn_ic_prop_write(&extra, p);
    } else if (!strcmp(n, "MEMBER") || !strcmp(n, "X-ADDRESSBOOKSERVER-MEMBER")) {
      r = dn_contact_add_member(c, p->value);
      if (r == DN_ELIMIT) r = DN_OK;
    } else if (!strcmp(n, "X-DISPATCH-FAVORITE")) c->favorite = atoi(p->value) != 0;
    else if (!strcmp(n, "REV")) {
      DnWall w;
      int fl;
      char tmp[40];
      size_t k = strlen(p->value);
      if (k < sizeof tmp) {
        /* 2026-11-18T09:00:00Z or 20261118T090000Z */
        size_t a = 0, b = 0;
        for (; a < k; a++) if (p->value[a] != '-' && p->value[a] != ':') tmp[b++] = p->value[a];
        tmp[b] = 0;
        if (!dn_wall_parse(tmp, &w, &fl)) c->rev = dn_zone_to_utc(dn_zone_utc(), w);
      }
    } else r = dn_ic_prop_write(&extra, p);
  }
  for (i = 0; i < k->nsub && !r; i++) r = dn_ic_comp_write(&extra, k->sub[i]);
  if (!r && extra.n && !(c->extra = dn_buf_take(&extra))) r = DN_ENOMEM;
  dn_buf_free(&extra);
  if (r) { dn_contact_free(c); return r; }
  *out = c;
  return DN_OK;
}
int dn_vcard_read(const char *s, size_t n, DnContact ***out, int *count)
{
  DnIcComp *root;
  DnContact **v = NULL;
  int i, k = 0, r;
  *out = NULL;
  *count = 0;
  if ((r = dn_ic_parse(s, n, &root))) return r;
  for (i = 0; i < root->nsub && !r; i++) {
    DnContact *c, **nv;
    if (strcmp(root->sub[i]->name, "VCARD") || k >= DN_CONTACTS_MAX) continue;
    if ((r = read_card(root->sub[i], &c))) break;
    if (!(nv = (DnContact **)dn_realloc(v, (size_t)(k + 1) * sizeof *nv))) { dn_contact_free(c); r = DN_ENOMEM; break; }
    v = nv;
    v[k++] = c;
  }
  dn_ic_free(root);
  if (r) {
    for (i = 0; i < k; i++) dn_contact_free(v[i]);
    dn_free(v);
    return r;
  }
  *out = v;
  *count = k;
  return DN_OK;
}

/* ---- writing */
static void put_types(DnBuf *name, const char *types, int version, int email)
{
  const char *s = types;
  int first = 1, pref = 0;
  if (email && version == 3) { dn_buf_adds(name, ";TYPE=INTERNET"); first = 0; }
  while (s && *s) {
    const char *e = strchr(s, ',');
    size_t k = e ? (size_t)(e - s) : strlen(s), j;
    if (k == 4 && !dn_ncasecmp(s, "pref", 4)) pref = 1;
    else if (k) {
      int ok = 1;
      for (j = 0; j < k; j++) if (!((s[j] >= 'a' && s[j] <= 'z') || (s[j] >= 'A' && s[j] <= 'Z') || (s[j] >= '0' && s[j] <= '9') || s[j] == '-')) ok = 0;
      if (ok) {
        dn_buf_adds(name, first ? ";TYPE=" : ",");
        for (j = 0; j < k; j++) dn_buf_addc(name, version == 3 ? dn_upper((u8)s[j]) : dn_lower((u8)s[j]));
        first = 0;
      }
    }
    s = e ? e + 1 : NULL;
  }
  if (pref) dn_buf_adds(name, version == 3 ? (first ? ";TYPE=PREF" : ",PREF") : ";PREF=1");
}
static void put_list(DnBuf *out, const char *prop, const DnLabeled *l, int n, int version, int email)
{
  int i;
  for (i = 0; i < n; i++) {
    DnBuf nm, v;
    dn_buf_init(&nm);
    dn_buf_init(&v);
    dn_buf_adds(&nm, prop);
    put_types(&nm, l[i].type, version, email);
    dn_ic_escape(&v, l[i].value);
    if (nm.oom || v.oom) out->oom = 1;
    else dn_ic_put(out, dn_buf_str(&nm), dn_buf_str(&v));
    dn_buf_free(&nm);
    dn_buf_free(&v);
  }
}
static void structured(DnBuf *v, const char *const *parts, int n)
{
  int i;
  for (i = 0; i < n; i++) { if (i) dn_buf_addc(v, ';'); dn_ic_escape(v, parts[i] ? parts[i] : ""); }
}
static void put_date(DnBuf *out, const char *prop, int y, int m, int d, int version)
{
  char b[64];
  if (!m) return;
  if (y) sprintf(b, version == 3 ? "%s:%04d-%02d-%02d\r\n" : "%s:%04d%02d%02d\r\n", prop, y, m, d);
  else sprintf(b, version == 3 ? "%s:--%02d-%02d\r\n" : "%s:--%02d%02d\r\n", prop, m, d);
  dn_buf_adds(out, b);
}
int dn_vcard_write(const DnContact *c, int version, DnBuf *out)
{
  DnBuf v;
  int i;
  if (version != 4) version = 3;
  dn_buf_printf(out, "BEGIN:VCARD\r\nVERSION:%d.0\r\nPRODID:-//Dispatch//Dispatch for AmigaOS//EN\r\n", version);
  if (version == 4 && c->group) dn_buf_adds(out, "KIND:group\r\n");
  if (version == 3 && c->group) dn_buf_adds(out, "X-ADDRESSBOOKSERVER-KIND:group\r\n");
  if (c->uid) dn_ic_put(out, "UID", c->uid);
  dn_ic_put_text(out, "FN", dn_contact_name(c));
  dn_buf_init(&v);
  {
    const char *n[5];
    n[0] = c->family; n[1] = c->given; n[2] = c->middle; n[3] = c->prefix; n[4] = c->suffix;
    if (c->group && !c->family && !c->given) n[0] = dn_contact_name(c);
    structured(&v, n, 5);
    dn_ic_put(out, "N", dn_buf_str(&v));
  }
  if (c->nickname) dn_ic_put_text(out, "NICKNAME", c->nickname);
  if (c->org || c->dept) {
    const char *o[2];
    o[0] = c->org; o[1] = c->dept;
    dn_buf_clear(&v);
    structured(&v, o, c->dept ? 2 : 1);
    dn_ic_put(out, "ORG", dn_buf_str(&v));
  }
  if (c->title) dn_ic_put_text(out, "TITLE", c->title);
  if (c->role) dn_ic_put_text(out, "ROLE", c->role);
  put_list(out, "EMAIL", c->email, c->nemail, version, 1);
  put_list(out, "TEL", c->tel, c->ntel, version, 0);
  for (i = 0; i < c->nadr; i++) {
    const DnPostal *a = &c->adr[i];
    const char *pp[7];
    DnBuf nm;
    dn_buf_init(&nm);
    dn_buf_adds(&nm, "ADR");
    put_types(&nm, a->type, version, 0);
    pp[0] = a->pobox; pp[1] = a->ext; pp[2] = a->street; pp[3] = a->city; pp[4] = a->region; pp[5] = a->code; pp[6] = a->country;
    dn_buf_clear(&v);
    structured(&v, pp, 7);
    if (nm.oom) out->oom = 1; else dn_ic_put(out, dn_buf_str(&nm), dn_buf_str(&v));
    dn_buf_free(&nm);
  }
  put_list(out, "URL", c->url, c->nurl, version, 0);
  put_list(out, "IMPP", c->impp, c->nimpp, version, 0);
  put_date(out, "BDAY", c->bday_y, c->bday_m, c->bday_d, version);
  put_date(out, version == 4 ? "ANNIVERSARY" : "X-ANNIVERSARY", c->anniv_y, c->anniv_m, c->anniv_d, version);
  if (c->note) dn_ic_put_text(out, "NOTE", c->note);
  if (c->ncat) {
    dn_buf_clear(&v);
    for (i = 0; i < c->ncat; i++) { if (i) dn_buf_addc(&v, ','); dn_ic_escape(&v, c->cat[i]); }
    dn_ic_put(out, "CATEGORIES", dn_buf_str(&v));
  }
  if (c->nphoto) {
    const char *t = c->photo_type ? c->photo_type : "image/jpeg";
    dn_buf_clear(&v);
    if (version == 4) {
      dn_buf_printf(&v, "data:%s;base64,", t);
      dn_base64_encode(c->photo, c->nphoto, 0, "", &v);
      dn_ic_put(out, "PHOTO", dn_buf_str(&v));
    } else {
      char nm[64];
      const char *sl = strchr(t, '/');
      size_t j;
      sprintf(nm, "PHOTO;ENCODING=b;TYPE=");
      for (j = 0, sl = sl ? sl + 1 : t; sl[j] && j < 16; j++) nm[22 + j] = (char)dn_upper((u8)sl[j]);
      nm[22 + j] = 0;
      dn_base64_encode(c->photo, c->nphoto, 0, "", &v);
      dn_ic_put(out, nm, dn_buf_str(&v));
    }
  } else if (c->photo_uri) dn_ic_put(out, version == 4 ? "PHOTO" : "PHOTO;VALUE=uri", c->photo_uri);
  for (i = 0; i < c->nmember; i++) dn_ic_put(out, version == 4 ? "MEMBER" : "X-ADDRESSBOOKSERVER-MEMBER", c->member[i]);
  if (c->favorite) dn_buf_adds(out, "X-DISPATCH-FAVORITE:1\r\n");
  if (c->rev) {
    char b[24];
    dn_wall_format(dn_ct_utc(c->rev).w, DN_WP_UTC, b);
    dn_ic_put(out, "REV", b);
  }
  if (c->extra) dn_buf_adds(out, c->extra);
  dn_buf_adds(out, "END:VCARD\r\n");
  if (v.oom) out->oom = 1;
  dn_buf_free(&v);
  return out->oom ? DN_ENOMEM : DN_OK;
}
