#ifndef ACCU64_SI_BANK_LAYOUT_H
#define ACCU64_SI_BANK_LAYOUT_H

#define SBA_RING       0
#define SBA_PHASE      4
#define SBA_AGE        8
#define SBA_KIND       12
#define SBA_OFFER_LO   16
#define SBA_OFFER_HI   20
#define SBA_OPEN       24
#define SBA_CLOSE      28
#define SBA_FINAL      32
#define SBA_RI         36
#define SBA_CUT_BYTES  40

#define SBA_FULL       0
#define SBA_SHORT      1
#define SBA_WATCH      2
#define SBA_CODE_BYTES 0x300
#define SBA_QUIET      4096

#endif
