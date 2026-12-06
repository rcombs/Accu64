#pragma once

#define DRIVER_PC 0x520
#define SLOT_PC 0x240
#define SLED_PC 0x800
#define LOOP_PC 0xf00
#define IMEM_BYTES 0x1000
#define RAW_LOCAL 0x1a3d
#define COPIED_TOKEN 0x80
#define MAILBOX 0x100

#define RESIDENT 0
#define ACTIVE 1
#define DRAINED 2
#define OUT_VISITS 16
#define OUT_FIRST_TOKEN 20
#define OUT_RESIDENT_RANK 24
#define OUT_COPY_RANK 28
#define OUT_LAST_TOKEN 32
#define LAST_RESIDENT 64
#define FIRST_COPY 112
#define CAPTURE_WORDS 12
#define VISIT_LIMIT 1024
