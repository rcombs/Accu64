#ifndef ACCU_VI_HANDLER_CACHE_LAYOUT_H
#define ACCU_VI_HANDLER_CACHE_LAYOUT_H

#define VHC_HANDLER       0x801a4400
#define VHC_RUNNER        0x801a6000
#define VHC_I_ALIAS       0x801a8400
#define VHC_I_SHAM        0x801a9400
#define VHC_FRAME         0x801b0800
#define VHC_D_SINK        0x801b1000
#define VHC_D_SHAM        0x801b1800
#define VHC_LIVE          0x801b1c00
#define VHC_D_ALIAS       0x801b2800
#define VHC_ANCHOR        510
#define VHC_LINE          514
#define VHC_EDGE_LIMIT    2000000
#define VHC_WAIT_LIMIT    30000
#define VHC_I_MAX         32
#define VHC_I_BYTES       (32 * VHC_I_MAX)
#define VHC_RUNNER_BYTES  0x800
#define VHC_REGS          16
#define VHC_DATA_LINES    12
#define VHC_D_LINES       (VHC_REGS + VHC_DATA_LINES)
#define VHC_FRAME_BYTES   (16 * VHC_D_LINES)
#define VHC_LINE_FIRST    0x5200
#define VHC_DIRTY_WORD    0x4e3a6c92

#define VHC_PRE_BEAM      0
#define VHC_BEAM          4
#define VHC_EDGE_LO       8
#define VHC_EDGE_HI       12
#define VHC_ENABLE        16
#define VHC_ARM_MI        20
#define VHC_ENTRY         24
#define VHC_SAVED         28
#define VHC_DISPATCH      32
#define VHC_BODY_END      36
#define VHC_ERET          40
#define VHC_RESUME        44
#define VHC_EPC           48
#define VHC_CAUSE         52
#define VHC_ENTRY_SR      56
#define VHC_EXIT_SR       60
#define VHC_MI_BEFORE     64
#define VHC_MI_AFTER      68
#define VHC_IRQ_BEAM      72
#define VHC_CHECKSUM      76
#define VHC_REG_ERRORS    80
#define VHC_DONE          84
#define VHC_TIMEOUT       88
#define VHC_STACK         92
#define VHC_STAMP_BYTES   96

#define VHC_FIRST         VHC_STAMP_BYTES
#define VHC_I_BEFORE      (2 * VHC_STAMP_BYTES)
#define VHC_I_AFTER       (VHC_I_BEFORE + 4 * VHC_I_MAX)
#define VHC_D_BEFORE      (VHC_I_AFTER + 4 * VHC_I_MAX)
#define VHC_D_AFTER       (VHC_D_BEFORE + 4 * VHC_D_LINES)
#define VHC_VICTIM_BEFORE (VHC_D_AFTER + 4 * VHC_D_LINES)
#define VHC_VICTIM_AFTER  (VHC_VICTIM_BEFORE + 8)
#define VHC_STORE         (VHC_VICTIM_AFTER + 8)
#define VHC_LIVE_BYTES    (VHC_STORE + 4)

#endif
