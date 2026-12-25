#ifndef ACCU64_SI_SERIAL_SP_FETCH_H
#define ACCU64_SI_SERIAL_SP_FETCH_H

#define SFE_BODY_OFFSET 0x800
#define SFE_SHORT 8
#define SFE_LONG 40
#define SFE_BODY_WORDS (SFE_LONG + 2)
#define SFE_SEED 0x3520

#define SFE_BODY_PC 0
#define SFE_PAYLOAD 4
#define SFE_ORIGIN 8
#define SFE_EDGE 12
#define SFE_RI 20
#define SFE_OFFER 28
#define SFE_PRE 36
#define SFE_STAMPS 48
#define SFE_POST 72
#define SFE_RETURN 84
#define SFE_COMPLETION 88

#endif
