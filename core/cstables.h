/* cstables.h - the tables tools/mkcharsets.py makes (core/cstables.c) */
#ifndef DN_CSTABLES_H
#define DN_CSTABLES_H
#include "dn.h"
extern const u16 cs_iso8859_2[128];
extern const u16 cs_iso8859_3[128];
extern const u16 cs_iso8859_4[128];
extern const u16 cs_iso8859_5[128];
extern const u16 cs_iso8859_6[128];
extern const u16 cs_iso8859_7[128];
extern const u16 cs_iso8859_8[128];
extern const u16 cs_iso8859_9[128];
extern const u16 cs_iso8859_10[128];
extern const u16 cs_iso8859_11[128];
extern const u16 cs_iso8859_13[128];
extern const u16 cs_iso8859_14[128];
extern const u16 cs_iso8859_15[128];
extern const u16 cs_iso8859_16[128];
extern const u16 cs_cp1250[128];
extern const u16 cs_cp1251[128];
extern const u16 cs_cp1252[128];
extern const u16 cs_cp1253[128];
extern const u16 cs_cp1254[128];
extern const u16 cs_cp1255[128];
extern const u16 cs_cp1256[128];
extern const u16 cs_cp1257[128];
extern const u16 cs_cp1258[128];
extern const u16 cs_koi8_r[128];
extern const u16 cs_koi8_u[128];
extern const u16 cs_cp437[128];
extern const u16 cs_cp850[128];
extern const u16 cs_cp852[128];
extern const u16 cs_cp866[128];
extern const u16 cs_macroman[128];
extern const u16 cs_cp874[128];
extern const u16 cs_sjis[11340];   /* cp932 */
#define CS_SJIS_T0 0x40
#define CS_SJIS_T1 0xFC
extern const u16 cs_gbk[24066];   /* cp936 */
#define CS_GBK_T0 0x40
#define CS_GBK_T1 0xFE
#define CS_GBK_L0 0x81
#define CS_GBK_L1 0xFE
extern const u16 cs_big5[16999];   /* cp950 */
#define CS_BIG5_T0 0x40
#define CS_BIG5_T1 0xFE
#define CS_BIG5_L0 0xA1
#define CS_BIG5_L1 0xF9
extern const u16 cs_uhc[23940];   /* cp949 */
#define CS_UHC_T0 0x41
#define CS_UHC_T1 0xFE
#define CS_UHC_L0 0x81
#define CS_UHC_L1 0xFE
extern const u8 cs_latin_ext[0x150];
extern const u8 cs_latin_add[0x100];
#endif
