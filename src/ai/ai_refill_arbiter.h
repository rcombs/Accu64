#ifndef ACCU64_AI_REFILL_ARBITER_H
#define ACCU64_AI_REFILL_ARBITER_H

#define AFR_SP_AGE 0
#define AFR_TAP_ADDRESS 4
#define AFR_TAP_AGE 8
#define AFR_LENGTH 12
#define AFR_NEXT 16
#define AFR_ORIGIN 20
#define AFR_PHASE 24
#define AFR_PRIME 28
#define AFR_DAC_GATE 32

#define AFR_BANK_LO 0
#define AFR_BANK_HI 4
#define AFR_BANK_OK 8
#define AFR_OPEN 12
#define AFR_OFFER_LO 24
#define AFR_OFFER_HI 28
#define AFR_SP_LO 32
#define AFR_SP_HI 36
#define AFR_TAP_LO 40
#define AFR_TAP_HI 44
#define AFR_VALUE 48
#define AFR_DAC 52
#define AFR_PRIMED 56
#define AFR_QUEUE_LO 60
#define AFR_QUEUE_HI 64
#define AFR_QUEUE_STATUS 68
#define AFR_QUEUE_MI 72
#define AFR_DAC_LO 76
#define AFR_DAC_HI 80

#define AFR_PRIMARY_BYTES 32
#define AFR_NEXT_BYTES 16
#define AFR_QUEUE_AGE 192
#define AFR_XOR 0x5a5a
#define AFR_SP_OFF 0x7fffffff
#define ARS_DAC_MARGIN 16

#endif
