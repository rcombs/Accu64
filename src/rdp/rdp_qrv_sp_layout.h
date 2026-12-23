#ifndef ACCU64_RDP_QRV_SP_LAYOUT_H
#define ACCU64_RDP_QRV_SP_LAYOUT_H

#define QSV_RELEASE_AGE 128
#define QSV_DP_AGE 14500
#define QSV_RSP_BIAS 56
#define QSV_DEST 0x1c0
#define QSV_IMEM 0x180

/* The common QRV prologue uses offsets through QDR_OFFER+4. */
#define QSV_RELEASE 60
#define QSV_CPU 72
#define QSV_SP_OLD 84
#define QSV_SP_NEW 96
#define QSV_DP_OLD 108
#define QSV_DP_NEW 120

#endif
