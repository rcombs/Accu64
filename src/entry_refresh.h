#ifndef ACCU64_ENTRY_REFRESH_H
#define ACCU64_ENTRY_REFRESH_H

/* Ages in Count ticks from the closing stamp of the rising BANK read. */
#define ACCU_ENTRY_REFRESH_CHECK 512
#define ACCU_ENTRY_REFRESH_RELEASE 576
#define ACCU_ENTRY_REFRESH_EDGE_WIDTH 40
#define ACCU_ENTRY_REFRESH_POLL_LIMIT 1200

#define ACCU_ENTRY_PHASE_NONE 0
#define ACCU_ENTRY_PHASE_REFRESH 1
#define ACCU_ENTRY_PHASE_GROUP 2

/* With the baseline row at zero, choose the next four-row group. */
#define ACCU_ENTRY_GROUP_REF_ROW 0x08000000
#define ACCU_ENTRY_GROUP_REF_MASK 0xfe080300
#define ACCU_ENTRY_GROUP_SETTLE 256
#define ACCU_ENTRY_GROUP_BUDGET 0x280000

/* Low six bits carry the device mask from accu_refresh_devices_busy(). */
#define ACCU_ENTRY_REFRESH_VI_BUSY 0x40
#define ACCU_ENTRY_REFRESH_DISABLED 0x80
#define ACCU_ENTRY_REFRESH_TIMEOUT 0x100
#define ACCU_ENTRY_REFRESH_MISSED 0x200
#define ACCU_ENTRY_FIELD_TIMEOUT 0x400
#define ACCU_ENTRY_REFRESH_FAILURE 0x10000

#endif
