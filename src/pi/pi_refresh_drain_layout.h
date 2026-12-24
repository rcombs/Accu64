#ifndef ACCU64_PI_REFRESH_DRAIN_LAYOUT_H
#define ACCU64_PI_REFRESH_DRAIN_LAYOUT_H

#define PRD_LEAD         0
#define PRD_LENGTH       4
#define PRD_BANK         8
#define PRD_TAP_ADDR     12
#define PRD_TAP_AGE      16
#define PRD_PRIOR        20
#define PRD_ANCHOR       32
#define PRD_PHASE        44
#define PRD_OFFER_CLOSE  56
#define PRD_IRQ          60
#define PRD_POST         72
#define PRD_FOLLOW       84
#define PRD_TAP          96
#define PRD_DONE         108
#define PRD_CLOCK_BYTES  112
#define PRD_CODE_BYTES   0x400
#define PRD_BANK_COUNT   2979
#define PTM_CODE_BYTES   0x600

#define PRG_EXTRA        PRD_CLOCK_BYTES
#define PRG_OPEN0        (PRG_EXTRA + 24)
#define PRG_OPEN1        (PRG_OPEN0 + 4)
#define PRG_CLOSE1       (PRG_OPEN1 + 4)
#define PRG_CAUSE        (PRG_CLOSE1 + 4)
#define PRG_CLOCK_BYTES  (PRG_CAUSE + 4)
#define PRG_CODE_BYTES   0x800
#define PGK_PRIME_PORT   PRG_CLOCK_BYTES
#define PGK_PRIME        (PGK_PRIME_PORT + 4)
#define PGK_PRIME_AGE    160

#endif
