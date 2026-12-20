#ifndef ACCU64_MEMORY_H
#define ACCU64_MEMORY_H

/* Shared C/assembly layout. All pointers are 32-bit VR4300 KSEG addresses. */
#define MEM_DATA       0
#define MEM_VICTIM     4
#define MEM_DELAY      8
#define MEM_PREP      12
#define MEM_DMA       16
#define MEM_ELAPSED   20
#define MEM_FINAL     24
#define MEM_BUSY_PRE  28
#define MEM_BUSY_POST 32
#define MEM_LOCK      36
#define MEM_EDGE_LO   40
#define MEM_EDGE_HI   44
#define MEM_EDGE_FAIL 48
#define MEM_START     52
#define MEM_TRIGGER   56
#define MEM_VALUE     60
#define MEM_BUSY_ADDR 64
#define MEM_BUSY_MASK 68
#define MEM_SIZE      72

#define MEM_HIT        0
#define MEM_MISS       1
#define MEM_CLEAN      2
#define MEM_DIRTY      3
#define MEM_UNCACHED   4
#define MEM_DMA_LEN    0x0001ffff /* 4096-byte rows, count 32: 128 KiB */
#define MEM_STORE     0x31415926
#define MEM_FETCH_BODY 0x1a0
#define MEM_FETCH_IMAGE_BYTES (MEM_FETCH_BODY + 1024)

#ifndef __ASSEMBLER__
#include <stddef.h>
#include <stdint.h>
struct memory_sample {
    uint32_t data, victim, delay, prep, dma;
    uint32_t elapsed, final, busy_pre, busy_post;
    uint32_t lock, edge_lo, edge_hi, edge_fail, start;
    uint32_t trigger, trigger_value, busy_address, busy_mask;
};
_Static_assert(sizeof(struct memory_sample) == MEM_SIZE, "assembly sample size");
_Static_assert(offsetof(struct memory_sample, elapsed) == MEM_ELAPSED, "assembly result offset");
_Static_assert(offsetof(struct memory_sample, busy_post) == MEM_BUSY_POST, "assembly witness offset");
_Static_assert(offsetof(struct memory_sample, start) == MEM_START, "assembly phase offset");
void accu_memory_load(struct memory_sample *);
void accu_memory_load_long(struct memory_sample *);
void accu_memory_alu(struct memory_sample *);
void accu_memory_read(struct memory_sample *);
void accu_memory_store(struct memory_sample *);
extern const uint32_t accu_memory_fetch_image[], accu_memory_fetch_image_end[];
#endif
#endif
