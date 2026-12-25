#ifndef ACCU64_IFETCH_YOUNGER_REFILL_LAYOUT_H
#define ACCU64_IFETCH_YOUNGER_REFILL_LAYOUT_H

#define YRF_FORWARD      0x14
#define YRF_REVERSE      0x18
#define YRF_RUNNER       0x801ea000
#define YRF_BODY         0x801ea800
#define YRF_LINE_BYTES   32
#define YRF_LINES        4
#define YRF_BODY_BYTES   (YRF_LINES * YRF_LINE_BYTES)
#define YRF_COLD_LINE    2
#define YRF_TARGET       (YRF_BODY + YRF_COLD_LINE * YRF_LINE_BYTES)
#define YRF_ALIAS_DELTA  0x4000
#define YRF_DONOR        (YRF_TARGET ^ YRF_ALIAS_DELTA)
#define YRF_PRIME        (YRF_BODY + 0x100)
#define YRF_PRIME_WORD   0x16a97e43
#define YRF_CODE_BYTES   0x400
#define YRF_MARK         0x36a7
#define YRF_AGE          384

#define YRF_STAMPS       0
#define YRF_EDGE         24
#define YRF_RI           32
#define YRF_SEED         40
#define YRF_PRIMED       44
#define YRF_MARKER       48
#define YRF_VI           52
#define YRF_DONE         56
#define YRF_PRE          60
#define YRF_POST         (YRF_PRE + YRF_LINES * 4)
#define YRF_TAGLO        (YRF_POST + YRF_LINES * 4)
#define YRF_TAGHI        (YRF_TAGLO + 4)
#define YRF_SAVED        104
#define YRF_LIVE_BYTES   (YRF_SAVED + 64)

#ifndef __ASSEMBLER__
struct accu_result;
void accu_ifetch_younger_refill(struct accu_result *, unsigned profile);
#endif

#endif
