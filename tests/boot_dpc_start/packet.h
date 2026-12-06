#pragma once

#define DPC_ENTRY_MAGIC 0x44504353
#define DPC_ENTRY_VERSION 1
#define DPC_ENTRY_SETTLE 4096
#define DPC_ENTRY_OUTCOME 12
#define DPC_ENTRY_OPCODE 16
#define DPC_ENTRY_CP0_STATUS 20
#define DPC_ENTRY_METADATA 24
#define DPC_ENTRY_VI_CONTROL 28
#define DPC_ENTRY_BEFORE 32
#define DPC_ENTRY_AT_BREAK 72
#define DPC_ENTRY_SETTLED 112
#define DPC_ENTRY_SIZE 152

#ifndef __ASSEMBLER__
#include <stddef.h>
#include <stdint.h>

struct dpc_entry_sample {
    uint32_t count_lo, status, start, end, current, clock, mi, sp_status, sp_pc, count_hi;
};

struct dpc_entry_packet {
    uint32_t magic, version, ready, outcome, opcode, cp0_status, metadata, vi_control;
    struct dpc_entry_sample before, at_break, settled;
};

_Static_assert(offsetof(struct dpc_entry_packet, before) == DPC_ENTRY_BEFORE, "Entry snapshot offset");
_Static_assert(offsetof(struct dpc_entry_packet, at_break) == DPC_ENTRY_AT_BREAK, "BREAK snapshot offset");
_Static_assert(offsetof(struct dpc_entry_packet, settled) == DPC_ENTRY_SETTLED, "Settled snapshot offset");
_Static_assert(sizeof(struct dpc_entry_packet) == DPC_ENTRY_SIZE, "DPC entry packet size");

extern const struct dpc_entry_packet dpc_entry_report;
#endif
