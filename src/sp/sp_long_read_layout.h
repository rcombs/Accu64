#ifndef ACCU64_SP_LONG_READ_LAYOUT_H
#define ACCU64_SP_LONG_READ_LAYOUT_H

#define LRP_CODE        0x801a6000
#define LRP_CODE_BYTES  0x400
#define LRP_LIVE        0x801b1c00
#define LRP_LOCAL       0x03f0
#define LRP_START_AGE   256
#define LRP_FOUND      1
#define LRP_PREVIOUS   2
#define LRP_OFFERED    4

#define LRP_DESC          0
#define LRP_REGISTER      4
#define LRP_PERIOD        8
#define LRP_START        12
#define LRP_LIMIT        16
#define LRP_MASK         20
#define LRP_EXPECTED     24
#define LRP_EDGE_LO      28
#define LRP_EDGE_HI      32
#define LRP_OFFER_LO     36
#define LRP_OFFER_HI     40
#define LRP_BEFORE_LO    44
#define LRP_BEFORE_VAL   48
#define LRP_BEFORE_HI    52
#define LRP_AFTER_LO     56
#define LRP_AFTER_VAL    60
#define LRP_AFTER_HI     64
#define LRP_DONE         68
#define LRP_BYTES        72

#define LRP_RDK_CLEAR_FORWARD 0x10
#define LRP_RDK_CLEAR_REVERSE 0x11
#define LRP_RDK_CLEAR_COMPACT 0x12
#define LRP_RDK_WRITE_FORWARD 0x13
#define LRP_RDK_WRITE_REVERSE 0x14
#define LRP_RDK_BOUNDARY_FORWARD 0x15
#define LRP_RDK_BOUNDARY_REVERSE 0x16
#define LRP_RDK_REARM_FORWARD 0x17
#define LRP_RDK_REARM_REVERSE 0x18
#define LRP_RDK_STRIDE_FORWARD 0x19
#define LRP_RDK_STRIDE_REVERSE 0x1a
#define LRP_RDK_CADENCE_FORWARD 0x1b
#define LRP_RDK_CADENCE_REVERSE 0x1c
#define LRP_RDK_LAUNCH_FORWARD 0x1d
#define LRP_RDK_LAUNCH_REVERSE 0x1e

#ifndef __ASSEMBLER__
struct accu_result;
void accu_rdk_sp_clear(struct accu_result *, unsigned argument);
void accu_rdk_sp_write_service(struct accu_result *, unsigned argument);
void accu_rdk_sp_write_boundary(struct accu_result *, unsigned argument);
void accu_rdk_sp_tail_rearm(struct accu_result *, unsigned argument);
void accu_rdk_sp_rearm_stride(struct accu_result *, unsigned argument);
void accu_rdk_sp_full_cadence(struct accu_result *, unsigned argument);
void accu_rdk_sp_launch_reply(struct accu_result *, unsigned argument);
#endif

#endif
