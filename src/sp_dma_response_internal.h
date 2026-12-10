#pragma once

#include "sp_dma_response.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"

#include <libdragon.h>
#include <stddef.h>

enum {
    MAGIC = 0x53445232, VISITS = 2,
    SOURCE = (ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_sp_dma_response_source_OFFSET,
    PRIME_SOURCE = SOURCE + 0x80, PRIME_LOCAL = 0x440,
    PAYLOAD_WORDS = 12, RESULT_WORD = 2, FINISH_WAIT = 2048,
    BAD_SETUP = 1, BAD_STOP = 2, BAD_CURSOR = 4, BAD_PAYLOAD = 8, BAD_IRQ = 16, BAD_BUSY = 32,
    BAD_SAMPLE_CURSOR = 64, BAD_SAMPLE_LEN = 128, BAD_SAMPLE_DATA = 256, BAD_SHAM = 512, BAD_STAMP = 1024,
};
#define GUARD UINT32_C(0xa2df90c4)
#define DMA_FLAGS (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)
static volatile uint32_t *const sp = (void *)0xa4040000u, *const pc = (void *)0xa4080000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u, *const imem = (void *)0xa4001000u;
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ai = (void *)0xa4500000u, *const dpc = (void *)0xa410000cu;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;

struct stamp { uint32_t issue_lo, issue_hi, read_lo, read_hi, value; };
struct device_state { uint32_t vi_control, h_start, v_start, beam, ai_len, ai_status, dpc, pi, si, mi; };
struct arm {
    uint32_t sequence, errors, mode, gap, observer, opcode;
    struct stamp stamp;
    uint32_t raw_sp, status, mem, dram, rd_len, wr_len, raw_acked, pc;
    uint32_t payload[PAYLOAD_WORDS], guard_errors;
};
static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t tag(unsigned word)
{
    return UINT32_C(0x76a92d10) ^ (word * UINT32_C(0x0103070b));
}

static struct device_state device_state(void)
{
    return (struct device_state){vi[0], vi[9], vi[10], vi[4], ai[1], ai[3], *dpc, *pi, *si, *mi};
}

static bool drain(void)
{
    const uint32_t start = TICKS_READ();
    do {
        if (!(sp[4] & DMA_FLAGS))
            return true;
    } while (TICKS_READ() - start < 20000);
    return false;
}

static bool prepare(uint32_t length)
{
    if ((sp[4] & (SP_STATUS_HALTED | DMA_FLAGS)) != SP_STATUS_HALTED)
        return false;
    sp[4] = SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_INTR_BREAK |
            SP_WSTATUS_CLEAR_SSTEP;
    sp[0] = PRIME_LOCAL;
    sp[1] = PRIME_SOURCE;
    sp[2] = 7;
    sync_bus();
    if (!drain() || dmem[PRIME_LOCAL / 4] != tag(PAYLOAD_WORDS) ||
            dmem[PRIME_LOCAL / 4 + 1] != tag(PAYLOAD_WORDS + 1) ||
            sp[0] != PRIME_LOCAL + 8 || sp[1] != PRIME_SOURCE + 8 || sp[2] != 0xff8)
        return false;

    for (unsigned i = RESPONSE_DESTINATION / 4 - 1; i <= RESPONSE_DESTINATION / 4 + PAYLOAD_WORDS; ++i)
        dmem[i] = GUARD;
    dmem[0] = SOURCE;
    dmem[1] = length ? length - 1 : 7;
    dmem[RESULT_WORD] = GUARD;
    *pc = 0;
    sync_bus();
    return !(*mi & 1);
}
