/* charset.c - see charset.h
 * SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include "charset.h"
#include "cstables.h"

typedef struct { const char *label; int id; } Label;
/* labels with '-', '_' and spaces taken out, lower case */
static const Label labels[] = {
  { "utf8", CS_UTF8 }, { "unicode11utf8", CS_UTF8 }, { "xunicode20utf8", CS_UTF8 },
  { "usascii", CS_WIN1252 }, { "ascii", CS_WIN1252 }, { "ansix3.41968", CS_WIN1252 }, { "646", CS_WIN1252 },
  { "us", CS_WIN1252 }, { "iso88591", CS_WIN1252 }, { "latin1", CS_WIN1252 }, { "l1", CS_WIN1252 },
  { "iso885911987", CS_WIN1252 }, { "cp819", CS_WIN1252 }, { "ibm819", CS_WIN1252 }, { "isoir100", CS_WIN1252 },
  { "csisolatin1", CS_WIN1252 }, { "windows1252", CS_WIN1252 }, { "cp1252", CS_WIN1252 }, { "xcp1252", CS_WIN1252 },
  { "iso88592", CS_ISO8859_2 }, { "latin2", CS_ISO8859_2 }, { "l2", CS_ISO8859_2 }, { "csisolatin2", CS_ISO8859_2 },
  { "iso88593", CS_ISO8859_3 }, { "latin3", CS_ISO8859_3 }, { "l3", CS_ISO8859_3 },
  { "iso88594", CS_ISO8859_4 }, { "latin4", CS_ISO8859_4 }, { "l4", CS_ISO8859_4 },
  { "iso88595", CS_ISO8859_5 }, { "cyrillic", CS_ISO8859_5 }, { "csisolatincyrillic", CS_ISO8859_5 },
  { "iso88596", CS_ISO8859_6 }, { "arabic", CS_ISO8859_6 }, { "iso88596i", CS_ISO8859_6 }, { "iso88596e", CS_ISO8859_6 },
  { "iso88597", CS_ISO8859_7 }, { "greek", CS_ISO8859_7 }, { "greek8", CS_ISO8859_7 }, { "elot928", CS_ISO8859_7 },
  { "iso88598", CS_ISO8859_8 }, { "hebrew", CS_ISO8859_8 }, { "iso88598i", CS_ISO8859_8 }, { "iso88598e", CS_ISO8859_8 },
  { "visual", CS_ISO8859_8 }, { "logical", CS_ISO8859_8 },
  { "iso88599", CS_ISO8859_9 }, { "latin5", CS_ISO8859_9 }, { "l5", CS_ISO8859_9 },
  { "iso885910", CS_ISO8859_10 }, { "latin6", CS_ISO8859_10 }, { "l6", CS_ISO8859_10 },
  { "iso885911", CS_WIN874 }, { "tis620", CS_WIN874 }, { "windows874", CS_WIN874 }, { "cp874", CS_WIN874 }, { "dos874", CS_WIN874 },
  { "iso885913", CS_ISO8859_13 }, { "latin7", CS_ISO8859_13 },
  { "iso885914", CS_ISO8859_14 }, { "latin8", CS_ISO8859_14 },
  { "iso885915", CS_ISO8859_15 }, { "latin9", CS_ISO8859_15 }, { "l9", CS_ISO8859_15 }, { "csisolatin9", CS_ISO8859_15 },
  { "iso885916", CS_ISO8859_16 }, { "latin10", CS_ISO8859_16 },
  { "windows1250", CS_WIN1250 }, { "cp1250", CS_WIN1250 }, { "xcp1250", CS_WIN1250 },
  { "windows1251", CS_WIN1251 }, { "cp1251", CS_WIN1251 }, { "xcp1251", CS_WIN1251 },
  { "windows1253", CS_WIN1253 }, { "cp1253", CS_WIN1253 }, { "xcp1253", CS_WIN1253 },
  { "windows1254", CS_WIN1254 }, { "cp1254", CS_WIN1254 }, { "xcp1254", CS_WIN1254 },
  { "windows1255", CS_WIN1255 }, { "cp1255", CS_WIN1255 }, { "xcp1255", CS_WIN1255 },
  { "windows1256", CS_WIN1256 }, { "cp1256", CS_WIN1256 }, { "xcp1256", CS_WIN1256 },
  { "windows1257", CS_WIN1257 }, { "cp1257", CS_WIN1257 }, { "xcp1257", CS_WIN1257 },
  { "windows1258", CS_WIN1258 }, { "cp1258", CS_WIN1258 }, { "xcp1258", CS_WIN1258 },
  { "koi8r", CS_KOI8R }, { "koi8", CS_KOI8R }, { "koi", CS_KOI8R }, { "cskoi8r", CS_KOI8R },
  { "koi8u", CS_KOI8U }, { "koi8ru", CS_KOI8U },
  { "ibm437", CS_IBM437 }, { "cp437", CS_IBM437 }, { "437", CS_IBM437 },
  { "ibm850", CS_IBM850 }, { "cp850", CS_IBM850 }, { "850", CS_IBM850 },
  { "ibm852", CS_IBM852 }, { "cp852", CS_IBM852 }, { "852", CS_IBM852 },
  { "ibm866", CS_IBM866 }, { "cp866", CS_IBM866 }, { "866", CS_IBM866 }, { "csibm866", CS_IBM866 },
  { "macintosh", CS_MACROMAN }, { "mac", CS_MACROMAN }, { "xmacroman", CS_MACROMAN }, { "macroman", CS_MACROMAN },
  { "shiftjis", CS_SHIFTJIS }, { "sjis", CS_SHIFTJIS }, { "mskanji", CS_SHIFTJIS }, { "xsjis", CS_SHIFTJIS },
  { "windows31j", CS_SHIFTJIS }, { "cp932", CS_SHIFTJIS }, { "csshiftjis", CS_SHIFTJIS }, { "windows932", CS_SHIFTJIS },
  { "eucjp", CS_EUCJP }, { "xeucjp", CS_EUCJP }, { "cseucpkdfmtjapanese", CS_EUCJP },
  { "iso2022jp", CS_ISO2022JP }, { "csiso2022jp", CS_ISO2022JP },
  { "gbk", CS_GBK }, { "gb2312", CS_GBK }, { "gb18030", CS_GBK }, { "euccn", CS_GBK }, { "cp936", CS_GBK },
  { "xgbk", CS_GBK }, { "chinese", CS_GBK }, { "csgb2312", CS_GBK }, { "isoir58", CS_GBK }, { "gb231280", CS_GBK },
  { "windows936", CS_GBK }, { "cn", CS_GBK },
  { "big5", CS_BIG5 }, { "big5hkscs", CS_BIG5 }, { "cnbig5", CS_BIG5 }, { "xxbig5", CS_BIG5 }, { "csbig5", CS_BIG5 },
  { "cp950", CS_BIG5 }, { "windows950", CS_BIG5 },
  { "euckr", CS_EUCKR }, { "ksc56011987", CS_EUCKR }, { "cp949", CS_EUCKR }, { "windows949", CS_EUCKR },
  { "korean", CS_EUCKR }, { "ksc5601", CS_EUCKR }, { "isoir149", CS_EUCKR }, { "xwindows949", CS_EUCKR },
  { "cseuckr", CS_EUCKR }, { "ksc56011989", CS_EUCKR }, { "uhc", CS_EUCKR },
  { "utf16", CS_UTF16 }, { "utf16le", CS_UTF16LE }, { "utf16be", CS_UTF16BE }, { "ucs2", CS_UTF16BE },
  { "unicode", CS_UTF16LE }, { "utf7", CS_UTF7 }, { "unicode11utf7", CS_UTF7 }
};
static const char *const names[CS_COUNT] = {
  "UTF-8", "windows-1252", "ISO-8859-2", "ISO-8859-3", "ISO-8859-4", "ISO-8859-5", "ISO-8859-6",
  "ISO-8859-7", "ISO-8859-8", "ISO-8859-9", "ISO-8859-10", "ISO-8859-13", "ISO-8859-14",
  "ISO-8859-15", "ISO-8859-16", "windows-1250", "windows-1251", "windows-1253", "windows-1254",
  "windows-1255", "windows-1256", "windows-1257", "windows-1258", "KOI8-R", "KOI8-U", "IBM437",
  "IBM850", "IBM852", "IBM866", "macintosh", "windows-874", "Shift_JIS", "EUC-JP", "ISO-2022-JP",
  "GBK", "Big5", "EUC-KR", "UTF-16", "UTF-16LE", "UTF-16BE", "UTF-7", "ISO-8859-1"
};

int dn_charset_id(const char *name)
{
  char k[40];
  size_t i, n = 0;
  if (!name) return CS_UNKNOWN;
  for (; *name && n < sizeof k - 1; name++) {
    int c = (u8)*name;
    if (c == '-' || c == '_' || c == ' ' || c == '"' || c == '\'') continue;
    k[n++] = (char)dn_lower(c);
  }
  if (*name) return CS_UNKNOWN;
  k[n] = 0;
  for (i = 0; i < sizeof labels / sizeof labels[0]; i++) if (!strcmp(k, labels[i].label)) return labels[i].id;
  return CS_UNKNOWN;
}
const char *dn_charset_name(int id) { return id >= 0 && id < CS_COUNT ? names[id] : "UTF-8"; }

static const u16 *sbcs(int id)
{
  switch (id) {
  case CS_WIN1252: return cs_cp1252;
  case CS_ISO8859_2: return cs_iso8859_2;   case CS_ISO8859_3: return cs_iso8859_3;
  case CS_ISO8859_4: return cs_iso8859_4;   case CS_ISO8859_5: return cs_iso8859_5;
  case CS_ISO8859_6: return cs_iso8859_6;   case CS_ISO8859_7: return cs_iso8859_7;
  case CS_ISO8859_8: return cs_iso8859_8;   case CS_ISO8859_9: return cs_iso8859_9;
  case CS_ISO8859_10: return cs_iso8859_10; case CS_ISO8859_13: return cs_iso8859_13;
  case CS_ISO8859_14: return cs_iso8859_14; case CS_ISO8859_15: return cs_iso8859_15;
  case CS_ISO8859_16: return cs_iso8859_16; case CS_WIN1250: return cs_cp1250;
  case CS_WIN1251: return cs_cp1251; case CS_WIN1253: return cs_cp1253; case CS_WIN1254: return cs_cp1254;
  case CS_WIN1255: return cs_cp1255; case CS_WIN1256: return cs_cp1256; case CS_WIN1257: return cs_cp1257;
  case CS_WIN1258: return cs_cp1258; case CS_KOI8R: return cs_koi8_r; case CS_KOI8U: return cs_koi8_u;
  case CS_IBM437: return cs_cp437; case CS_IBM850: return cs_cp850; case CS_IBM852: return cs_cp852;
  case CS_IBM866: return cs_cp866; case CS_MACROMAN: return cs_macroman; case CS_WIN874: return cs_cp874;
  }
  return NULL;
}

/* Shift_JIS (Windows-932) pair to a code point, 0 if it has none */
static u32 sjis_pair(int lead, int trail)
{
  int row;
  if (lead >= 0x81 && lead <= 0x9F) row = lead - 0x81;
  else if (lead >= 0xE0 && lead <= 0xFC) row = lead - 0xE0 + 31;
  else return 0;
  if (trail < CS_SJIS_T0 || trail > CS_SJIS_T1 || trail == 0x7F) return 0;
  return cs_sjis[row * (CS_SJIS_T1 - CS_SJIS_T0 + 1) + trail - CS_SJIS_T0];
}
/* a JIS X 0208 row and cell (each 0x21-0x7E) through Shift_JIS's arithmetic */
static u32 jis_pair(int j1, int j2)
{
  int s1, s2;
  if (j1 < 0x21 || j1 > 0x7E || j2 < 0x21 || j2 > 0x7E) return 0;
  s1 = ((j1 + 1) >> 1) + (j1 <= 0x5E ? 0x70 : 0xB0);
  if (j1 & 1) s2 = j2 + (j2 >= 0x60 ? 0x20 : 0x1F);
  else s2 = j2 + 0x7E;
  return sjis_pair(s1, s2);
}
static u32 dbcs_pair(const u16 *tab, int l0, int l1, int t0, int t1, int lead, int trail)
{
  if (lead < l0 || lead > l1 || trail < t0 || trail > t1) return 0;
  return tab[(lead - l0) * (t1 - t0 + 1) + trail - t0];
}

static int put(DnBuf *out, u32 cp) { return dn_utf8_put(out, cp ? cp : 0xFFFD); }

static int decode_utf16(const u8 *p, size_t n, int be, DnBuf *out)
{
  size_t i = 0;
  if (n >= 2 && ((p[0] == 0xFE && p[1] == 0xFF) || (p[0] == 0xFF && p[1] == 0xFE))) { be = p[0] == 0xFE; i = 2; }
  for (; i + 1 < n; i += 2) {
    u32 c = be ? (u32)(p[i] << 8 | p[i + 1]) : (u32)(p[i + 1] << 8 | p[i]);
    if (c >= 0xD800 && c <= 0xDBFF && i + 3 < n) {
      u32 d = be ? (u32)(p[i + 2] << 8 | p[i + 3]) : (u32)(p[i + 3] << 8 | p[i + 2]);
      if (d >= 0xDC00 && d <= 0xDFFF) { c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00); i += 2; }
    }
    put(out, c);
  }
  if (i < n) put(out, 0xFFFD);
  return out->oom ? DN_ENOMEM : DN_OK;
}

static int b64val(int c)
{
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/' || c == ',') return 63;
  return -1;
}
/* UTF-7 (RFC 2152; modified: '&' shifts and ',' is the 63rd digit, RFC 3501) */
static int decode_utf7(const u8 *p, size_t n, int modified, DnBuf *out)
{
  size_t i = 0;
  int shift = modified ? '&' : '+';
  while (i < n) {
    if (p[i] != shift) { put(out, p[i] < 0x80 ? p[i] : 0xFFFD); i++; continue; }
    i++;
    if (i < n && p[i] == '-') { put(out, (u32)shift); i++; continue; }
    {
      u32 bits = 0, hi = 0;
      int nb = 0, v;
      while (i < n && (v = b64val(p[i])) >= 0 && !(modified && p[i] == '/') && !(!modified && p[i] == ',')) {
        bits = (bits << 6) | (u32)v;
        nb += 6;
        i++;
        if (nb >= 16) {
          u32 c = (bits >> (nb - 16)) & 0xFFFF;
          nb -= 16;
          if (hi) {
            if (c >= 0xDC00 && c <= 0xDFFF) put(out, 0x10000 + ((hi - 0xD800) << 10) + (c - 0xDC00));
            else { put(out, 0xFFFD); put(out, c >= 0xD800 && c <= 0xDBFF ? 0xFFFD : c); }
            hi = 0;
          } else if (c >= 0xD800 && c <= 0xDBFF) hi = c;
          else put(out, c);
        }
      }
      if (hi) put(out, 0xFFFD);
      if (i < n && p[i] == '-') i++;
    }
  }
  return out->oom ? DN_ENOMEM : DN_OK;
}

/* (round 4) GB18030's four-byte forms: the BMP's through core/gb18030.c's runs, the planes above
   by their place (0x90308130 is U+10000) */
extern const unsigned int dn_gb18030_runs[][3];
extern const int dn_gb18030_nruns;
static u32 gb18030_four(const unsigned char *p)
{
  long idx;
  int lo = 0, hi = dn_gb18030_nruns - 1;
  if (p[0] >= 0x90 && p[0] <= 0xE3) {
    idx = (((long)(p[0] - 0x90) * 10 + (p[1] - 0x30)) * 126 + (p[2] - 0x81)) * 10 + (p[3] - 0x30);
    return p[2] <= 0xFE && idx < 0x100000 ? (u32)(0x10000 + idx) : 0xFFFD;
  }
  if (p[0] > 0x84 || p[2] > 0xFE) return 0xFFFD;
  idx = (((long)(p[0] - 0x81) * 10 + (p[1] - 0x30)) * 126 + (p[2] - 0x81)) * 10 + (p[3] - 0x30);
  while (lo < hi) { int mid = (lo + hi + 1) / 2; if ((long)dn_gb18030_runs[mid][0] <= idx) lo = mid; else hi = mid - 1; }
  if (idx >= (long)dn_gb18030_runs[lo][0] && idx < (long)(dn_gb18030_runs[lo][0] + dn_gb18030_runs[lo][2])) return dn_gb18030_runs[lo][1] + (u32)(idx - (long)dn_gb18030_runs[lo][0]);
  return 0xFFFD;
}
int dn_decode_id(int id, const char *src, size_t n, DnBuf *out)
{
  const u8 *p = (const u8 *)src;
  const u16 *tab;
  size_t i = 0;
  if (id == CS_UNKNOWN) id = dn_utf8_valid(src, n) ? CS_UTF8 : CS_WIN1252;
  if (id == CS_UTF8) {
    const char *s = src, *e = src + n;
    if (n >= 3 && p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) s += 3;
    if (dn_utf8_valid(s, (size_t)(e - s))) return dn_buf_add(out, s, (size_t)(e - s));
    while (s < e) dn_utf8_put(out, dn_utf8_next(&s, e));
    return out->oom ? DN_ENOMEM : DN_OK;
  }
  if (id == CS_LATIN1_STRICT) return dn_latin1_to_utf8(src, n, out);
  if ((tab = sbcs(id))) {
    for (i = 0; i < n; i++) put(out, p[i] < 0x80 ? p[i] : tab[p[i] - 0x80]);
    return out->oom ? DN_ENOMEM : DN_OK;
  }
  switch (id) {
  case CS_UTF16: return decode_utf16(p, n, 1, out);
  case CS_UTF16BE: return decode_utf16(p, n, 1, out);
  case CS_UTF16LE: return decode_utf16(p, n, 0, out);
  case CS_UTF7: return decode_utf7(p, n, 0, out);
  case CS_SHIFTJIS:
    while (i < n) {
      int b = p[i];
      if (b < 0x80) { put(out, (u32)b); i++; }
      else if (b == 0x80) { put(out, 0x80); i++; }
      else if (b >= 0xA1 && b <= 0xDF) { put(out, 0xFF61 + (u32)(b - 0xA1)); i++; }
      else if (i + 1 < n && sjis_pair(b, p[i + 1])) { put(out, sjis_pair(b, p[i + 1])); i += 2; }
      else { put(out, 0xFFFD); i += (i + 1 < n && p[i + 1] >= 0x40 && p[i + 1] != 0x7F && p[i + 1] <= 0xFC && b != 0xA0 && b < 0xFD) ? 2 : 1; }
    }
    break;
  case CS_EUCJP:
    while (i < n) {
      int b = p[i];
      if (b < 0x80) { put(out, (u32)b); i++; }
      else if (b == 0x8E && i + 1 < n && p[i + 1] >= 0xA1 && p[i + 1] <= 0xDF) { put(out, 0xFF61 + (u32)(p[i + 1] - 0xA1)); i += 2; }
      else if (b == 0x8F && i + 2 < n && p[i + 1] >= 0xA1 && p[i + 2] >= 0xA1) { put(out, 0xFFFD); i += 3; }   /* JIS X 0212 */
      else if (b >= 0xA1 && b <= 0xFE && i + 1 < n && p[i + 1] >= 0xA1 && p[i + 1] <= 0xFE) {
        put(out, jis_pair(b & 0x7F, p[i + 1] & 0x7F));
        i += 2;
      } else { put(out, 0xFFFD); i++; }
    }
    break;
  case CS_ISO2022JP: {
    int mode = 0;   /* 0 ASCII/Roman, 1 JIS X 0208, 2 half-width katakana */
    while (i < n) {
      int b = p[i];
      if (b == 0x1B && i + 2 < n) {
        if (p[i + 1] == '(' && (p[i + 2] == 'B' || p[i + 2] == 'J')) { mode = 0; i += 3; continue; }
        if (p[i + 1] == '(' && p[i + 2] == 'I') { mode = 2; i += 3; continue; }
        if (p[i + 1] == '$' && (p[i + 2] == '@' || p[i + 2] == 'B')) { mode = 1; i += 3; continue; }
        if (p[i + 1] == '$' && p[i + 2] == '(' && i + 3 < n) { mode = 1; i += 4; continue; }   /* ESC $ ( D: 0212, shown as U+FFFD */
      }
      if (b == '\n' || b == '\r') { mode = 0; put(out, (u32)b); i++; continue; }
      if (mode == 1 && b >= 0x21 && b <= 0x7E && i + 1 < n) { put(out, jis_pair(b, p[i + 1])); i += 2; continue; }
      if (mode == 2 && b >= 0x21 && b <= 0x5F) { put(out, 0xFF61 + (u32)(b - 0x21)); i++; continue; }
      put(out, b < 0x80 ? (u32)b : 0xFFFD);
      i++;
    }
    break;
  }
  case CS_GBK:
    while (i < n) {
      int b = p[i];
      if (b < 0x80) { put(out, (u32)b); i++; }
      else if (b == 0x80) { put(out, 0x20AC); i++; }
      else if (b <= 0xFE && i + 3 < n && p[i + 1] >= 0x30 && p[i + 1] <= 0x39 && p[i + 2] >= 0x81 && p[i + 3] >= 0x30 && p[i + 3] <= 0x39) {
        put(out, gb18030_four(p + i)); i += 4;   /* (round 4) GB18030's four-byte forms */
      } else if (i + 1 < n && dbcs_pair(cs_gbk, CS_GBK_L0, CS_GBK_L1, CS_GBK_T0, CS_GBK_T1, b, p[i + 1])) {
        put(out, dbcs_pair(cs_gbk, CS_GBK_L0, CS_GBK_L1, CS_GBK_T0, CS_GBK_T1, b, p[i + 1])); i += 2;
      } else { put(out, 0xFFFD); i += (i + 1 < n && p[i + 1] >= 0x40 && b <= 0xFE) ? 2 : 1; }
    }
    break;
  case CS_BIG5:
    while (i < n) {
      int b = p[i];
      if (b < 0x80) { put(out, (u32)b); i++; }
      else if (i + 1 < n && dbcs_pair(cs_big5, CS_BIG5_L0, CS_BIG5_L1, CS_BIG5_T0, CS_BIG5_T1, b, p[i + 1])) {
        put(out, dbcs_pair(cs_big5, CS_BIG5_L0, CS_BIG5_L1, CS_BIG5_T0, CS_BIG5_T1, b, p[i + 1])); i += 2;
      } else { put(out, 0xFFFD); i += (b >= 0x81 && b <= 0xFE && i + 1 < n && p[i + 1] >= 0x40) ? 2 : 1; }
    }
    break;
  case CS_EUCKR:
    while (i < n) {
      int b = p[i];
      if (b < 0x80) { put(out, (u32)b); i++; }
      else if (i + 1 < n && dbcs_pair(cs_uhc, CS_UHC_L0, CS_UHC_L1, CS_UHC_T0, CS_UHC_T1, b, p[i + 1])) {
        put(out, dbcs_pair(cs_uhc, CS_UHC_L0, CS_UHC_L1, CS_UHC_T0, CS_UHC_T1, b, p[i + 1])); i += 2;
      } else { put(out, 0xFFFD); i += (b >= 0x81 && b <= 0xFE && i + 1 < n && p[i + 1] >= 0x41) ? 2 : 1; }
    }
    break;
  default:
    return dn_decode_id(CS_UNKNOWN, src, n, out);
  }
  return out->oom ? DN_ENOMEM : DN_OK;
}

int dn_decode(const char *charset, const char *src, size_t n, DnBuf *out)
{
  return dn_decode_id(charset && *charset ? dn_charset_id(charset) : CS_UNKNOWN, src, n, out);
}

int dn_latin1_to_utf8(const char *s, size_t n, DnBuf *out)
{
  size_t i;
  for (i = 0; i < n; i++) dn_utf8_put(out, (u8)s[i]);
  return out->oom ? DN_ENOMEM : DN_OK;
}
char *dn_utf8_dup_latin1(const char *latin1)
{
  DnBuf b;
  dn_buf_init(&b);
  dn_latin1_to_utf8(latin1, strlen(latin1), &b);
  return dn_buf_take(&b);
}

/* ---- stand-ins */
typedef struct { u16 cp; const char *s; } Standin;
static const Standin punct[] = {
  { 0x0152, "OE" }, { 0x0153, "oe" }, { 0x0141, "L" }, { 0x0142, "l" }, { 0x0110, "D" }, { 0x0111, "d" },
  { 0x0131, "i" }, { 0x0126, "H" }, { 0x0127, "h" }, { 0x0166, "T" }, { 0x0167, "t" }, { 0x0138, "k" },
  { 0x013F, "L" }, { 0x0140, "l" }, { 0x0149, "'n" }, { 0x014A, "N" }, { 0x014B, "n" }, { 0x017F, "s" },
  { 0x0132, "IJ" }, { 0x0133, "ij" }, { 0x0180, "b" }, { 0x0189, "D" }, { 0x0191, "F" }, { 0x0192, "f" },
  { 0x01C4, "DZ" }, { 0x01C5, "Dz" }, { 0x01C6, "dz" }, { 0x01C7, "LJ" }, { 0x01C8, "Lj" }, { 0x01C9, "lj" },
  { 0x01CA, "NJ" }, { 0x01CB, "Nj" }, { 0x01CC, "nj" }, { 0x0218, "S" }, { 0x0219, "s" }, { 0x021A, "T" }, { 0x021B, "t" },
  { 0x02BC, "'" }, { 0x02C6, "^" }, { 0x02DC, "~" }, { 0x02BB, "'" },
  { 0x2002, " " }, { 0x2003, " " }, { 0x2004, " " }, { 0x2005, " " }, { 0x2006, " " }, { 0x2007, " " },
  { 0x2008, " " }, { 0x2009, " " }, { 0x200A, " " }, { 0x200B, "" }, { 0x200C, "" }, { 0x200D, "" },
  { 0x200E, "" }, { 0x200F, "" }, { 0x2010, "-" }, { 0x2011, "-" }, { 0x2012, "-" }, { 0x2013, "-" },
  { 0x2014, "-" }, { 0x2015, "-" }, { 0x2018, "'" }, { 0x2019, "'" }, { 0x201A, "'" }, { 0x201B, "'" },
  { 0x201C, "\"" }, { 0x201D, "\"" }, { 0x201E, "\"" }, { 0x201F, "\"" }, { 0x2020, "+" }, { 0x2021, "+" },
  { 0x2022, "\267" }, { 0x2023, ">" }, { 0x2026, "..." }, { 0x2028, "\n" }, { 0x2029, "\n" }, { 0x202F, " " },
  { 0x2030, "0/00" }, { 0x2032, "'" }, { 0x2033, "\"" }, { 0x2039, "<" }, { 0x203A, ">" }, { 0x2044, "/" },
  { 0x205F, " " }, { 0x2060, "" }, { 0x20AC, "EUR" }, { 0x20A4, "\243" }, { 0x20BD, "RUB" }, { 0x20B9, "INR" },
  { 0x2116, "No." }, { 0x2122, "(TM)" }, { 0x2190, "<-" }, { 0x2192, "->" }, { 0x2191, "^" }, { 0x2193, "v" },
  { 0x2194, "<->" }, { 0x21D2, "=>" }, { 0x2212, "-" }, { 0x2215, "/" }, { 0x2217, "*" }, { 0x2248, "~" },
  { 0x2260, "!=" }, { 0x2264, "<=" }, { 0x2265, ">=" }, { 0x2500, "-" }, { 0x2502, "|" }, { 0x25CF, "\267" },
  { 0x25AA, "\267" }, { 0x25E6, "o" }, { 0x2605, "*" }, { 0x2610, "[ ]" }, { 0x2611, "[x]" }, { 0x2612, "[x]" },
  { 0x2713, "v" }, { 0x2714, "v" }, { 0x2715, "x" }, { 0x2717, "x" }, { 0xFB01, "fi" }, { 0xFB02, "fl" },
  { 0xFEFF, "" }, { 0xFFFD, "?" }, { 0xFF0C, "," }, { 0xFF0E, "." }
};
/* Cyrillic U+0400-U+045F in Latin letters (as Russian and Ukrainian are commonly spelled out) */
static const char *const cyr[96] = {
  "E", "E", "Dj", "G", "Ye", "Dz", "I", "Yi", "J", "Lj", "Nj", "C", "K", "I", "U", "Dz",
  "A", "B", "V", "G", "D", "E", "Zh", "Z", "I", "J", "K", "L", "M", "N", "O", "P",
  "R", "S", "T", "U", "F", "Kh", "Ts", "Ch", "Sh", "Shch", "\"", "Y", "'", "E", "Yu", "Ya",
  "a", "b", "v", "g", "d", "e", "zh", "z", "i", "j", "k", "l", "m", "n", "o", "p",
  "r", "s", "t", "u", "f", "kh", "ts", "ch", "sh", "shch", "\"", "y", "'", "e", "yu", "ya",
  "e", "e", "dj", "g", "ye", "dz", "i", "yi", "j", "lj", "nj", "c", "k", "i", "u", "dz"
};
/* Greek U+0386-U+03CE */
static const char *const grk[73] = {
  "A", "\267", "E", "I", "I", 0, "O", 0, "Y", "O", "i",
  "A", "V", "G", "D", "E", "Z", "I", "Th", "I", "K", "L", "M", "N", "X", "O", "P", "R", 0, "S", "T", "Y",
  "F", "Ch", "Ps", "O", "I", "Y", "a", "e", "i", "i", "y",
  "a", "v", "g", "d", "e", "z", "i", "th", "i", "k", "l", "m", "n", "x", "o", "p", "r", "s", "s", "t", "y",
  "f", "ch", "ps", "o", "i", "y", "o", "y", "o"
};

int dn_cp_latin1(u32 cp, char *out)
{
  size_t i;
  const char *s = NULL;
  out[0] = 0;
  if (cp < 0x80 || (cp >= 0xA0 && cp <= 0xFF)) { out[0] = (char)cp; out[1] = 0; return 1; }
  if (cp >= 0x100 && cp < 0x250 && cs_latin_ext[cp - 0x100]) { out[0] = (char)cs_latin_ext[cp - 0x100]; out[1] = 0; return 1; }
  if (cp >= 0x1E00 && cp < 0x1F00 && cs_latin_add[cp - 0x1E00]) { out[0] = (char)cs_latin_add[cp - 0x1E00]; out[1] = 0; return 1; }
  if (cp >= 0x400 && cp < 0x460) s = cyr[cp - 0x400];
  else if (cp == 0x490) s = "G";
  else if (cp == 0x491) s = "g";
  else if (cp >= 0x386 && cp <= 0x3CE) s = grk[cp - 0x386];
  else if (cp >= 0xFF01 && cp <= 0xFF5E) { out[0] = (char)(cp - 0xFF01 + 0x21); out[1] = 0; return 1; }   /* full-width ASCII */
  else if (cp >= 0x300 && cp < 0x370) s = "";   /* combining accents: dropped */
  else {
    for (i = 0; i < sizeof punct / sizeof punct[0]; i++) if (punct[i].cp == cp) { s = punct[i].s; break; }
  }
  if (!s) s = "?";
  for (i = 0; s[i] && i < 7; i++) out[i] = s[i];
  out[i] = 0;
  return (int)i;
}

int dn_utf8_to_latin1(const char *s, size_t n, DnBuf *out)
{
  const char *p = s, *e = s + n;
  char t[8];
  while (p < e) {
    u32 c = dn_utf8_next(&p, e);
    int k;
    if (c >= 0x80 && c < 0xA0) { dn_buf_addc(out, '?'); continue; }
    k = dn_cp_latin1(c, t);
    dn_buf_add(out, t, (size_t)k);
  }
  return out->oom ? DN_ENOMEM : DN_OK;
}
char *dn_latin1_dup(const char *utf8)
{
  DnBuf b;
  dn_buf_init(&b);
  dn_utf8_to_latin1(utf8, strlen(utf8), &b);
  return dn_buf_take(&b);
}

/* ---- folding */
u32 dn_fold_cp(u32 c, char *extra)
{
  *extra = 0;
  if (c < 0x80) return (u32)dn_lower((int)c);
  if (c >= 0xC0 && c <= 0xFF) {
    static const char lat[] = "aaaaaaaceeeeiiiidnooooo\327ouuuuyts" "aaaaaaaceeeeiiiidnooooo\367ouuuuyty";
    if (c == 0xC6 || c == 0xE6) { *extra = 'e'; return 'a'; }
    if (c == 0xDF) { *extra = 's'; return 's'; }
    if (c == 0xDE || c == 0xFE) { *extra = 'h'; return 't'; }
    if (c == 0xD7 || c == 0xF7) return c;
    return (u8)lat[c - 0xC0];
  }
  if ((c >= 0x100 && c < 0x250 && cs_latin_ext[c - 0x100]) || (c >= 0x1E00 && c < 0x1F00 && cs_latin_add[c - 0x1E00])) {
    u32 b = c < 0x250 ? cs_latin_ext[c - 0x100] : cs_latin_add[c - 0x1E00];
    return b >= 0xC0 ? dn_fold_cp(b, extra) : (u32)dn_lower((int)b);
  }
  if (c == 0x152 || c == 0x153) { *extra = 'e'; return 'o'; }
  if (c == 0x141 || c == 0x142) return 'l';
  if (c == 0x110 || c == 0x111) return 'd';
  if (c == 0x131) return 'i';
  if (c >= 0x410 && c <= 0x42F) return c + 0x20;
  if (c >= 0x400 && c <= 0x40F) return c + 0x50;
  if (c >= 0x391 && c <= 0x3AB && c != 0x3A2) return c + 0x20;
  if (c == 0x3C2) return 0x3C3;
  return c;
}
int dn_fold(const char *s, size_t n, DnBuf *out)
{
  const char *p = s, *e = s + n;
  while (p < e) {
    char x;
    u32 c = dn_utf8_next(&p, e);
    if (c >= 0x300 && c < 0x370) continue;   /* combining accents */
    dn_utf8_put(out, dn_fold_cp(c, &x));
    if (x) dn_buf_addc(out, x);
  }
  return out->oom ? DN_ENOMEM : DN_OK;
}

/* ---- modified UTF-7 */
int dn_mutf7_decode(const char *s, size_t n, DnBuf *out) { return decode_utf7((const u8 *)s, n, 1, out); }
int dn_mutf7_encode(const char *utf8, size_t n, DnBuf *out)
{
  static const char dig[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+,";
  const char *p = utf8, *e = utf8 + n;
  while (p < e) {
    u32 c = (u8)*p;
    if (c >= 0x20 && c < 0x7F) {
      if (c == '&') dn_buf_adds(out, "&-"); else dn_buf_addc(out, (int)c);
      p++;
      continue;
    }
    {
      u32 bits = 0;
      int nb = 0;
      dn_buf_addc(out, '&');
      while (p < e && !((u8)*p >= 0x20 && (u8)*p < 0x7F)) {
        u32 u = dn_utf8_next(&p, e), units[2];
        int k, nu = 1;
        if (u >= 0x10000) { units[0] = 0xD800 + ((u - 0x10000) >> 10); units[1] = 0xDC00 + ((u - 0x10000) & 0x3FF); nu = 2; }
        else units[0] = u;
        for (k = 0; k < nu; k++) {
          bits = (bits << 16) | units[k];
          nb += 16;
          while (nb >= 6) { dn_buf_addc(out, dig[(bits >> (nb - 6)) & 63]); nb -= 6; }
          bits &= (1u << nb) - 1;
        }
      }
      if (nb) dn_buf_addc(out, dig[(bits << (6 - nb)) & 63]);
      dn_buf_addc(out, '-');
    }
  }
  return out->oom ? DN_ENOMEM : DN_OK;
}
