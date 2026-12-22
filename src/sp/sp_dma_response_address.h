#ifndef ACCU64_SP_DMA_RESPONSE_ADDRESS_H
#define ACCU64_SP_DMA_RESPONSE_ADDRESS_H

#include "sp_dma_response_internal.h"
#include "rdp/rdp_vi.h"

extern void accu_sp_response_warm_release(void);
extern void accu_sp_response_release(uint32_t, volatile struct stamp *);

enum {
    ADDRESS_MAGIC = 0x53444131, VIDEO_MODES = 2,
    ADDRESS_LENGTH = 8, ADDRESS_LINE = 192,
    BLANK_CONTROL = 0x13016, BLANK_V_START = 0x002501ff, EMPTY_V_START = 0x03ff0000,
    BAD_VIDEO = 2048,
};

struct address_arm {
    struct arm transfer;
    uint32_t beam, anchor_lo, anchor_hi;
};
extern const uint32_t sp_response_address[], sp_response_address_early[];
extern const uint32_t sp_response_address_offer[], sp_response_address_slots[], sp_response_address_end[];

static bool address_video(bool blank)
{
    vi[0] = 0;
    const uint32_t mode[14] = {
        BLANK_CONTROL, PhysicalAddr(accu_scratch), 320, 1023, 0, 0x03e52239,
        525, 3093, 0x0c150c15, 0, EMPTY_V_START, 0x000e0204, 512, 1024,
    };
    for (unsigned i = 1; i < 14; ++i)
        if (i != 4)
            vi[i] = mode[i];
    if (!accu_vi_start_scanout(BLANK_CONTROL, 0, blank ? BLANK_V_START : EMPTY_V_START))
        return false;
    if (!blank)
        accu_vi_stop_scanout();
    return true;
}

static bool idle_devices(struct device_state state)
{
    return !state.ai_len && !(state.ai_status & 0xc0000000u) && !(state.dpc & 0x742) &&
           !((state.pi | state.si) & 3) && !(state.mi & 1);
}

static bool address_video_guard(struct device_state state, bool blank)
{
    return state.vi_control == (blank ? BLANK_CONTROL : 0) && !state.h_start &&
           state.v_start == (blank ? BLANK_V_START : EMPTY_V_START) && idle_devices(state);
}

static bool address_anchor(volatile struct address_arm *r, bool blank)
{
    if (!blank) {
        r->beam = vi[4];
        uint32_t anchor;
        __asm__ volatile("mfc0 %0,$9; nop; nop; nop" : "=r"(anchor));
        r->anchor_lo = anchor;
        r->anchor_hi = anchor;
        return true;
    }
    const uint32_t start = TICKS_READ();
    uint32_t previous = start;
    bool preceding_line = false;
    do {
        const uint32_t lo = TICKS_READ();
        const uint32_t beam = vi[4];
        const uint32_t hi = TICKS_READ();
        if (preceding_line && (beam & 0x3fe) == ADDRESS_LINE) {
            r->beam = beam;
            r->anchor_lo = previous;
            r->anchor_hi = hi;
            return true;
        }
        preceding_line = (beam & 0x3fe) == ADDRESS_LINE - 2;
        previous = lo;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static unsigned finish_address_arm(volatile struct arm *r, unsigned end_pc)
{
    r->status = sp[4];
    r->raw_sp = *mi;
    r->mem = sp[0];
    r->dram = sp[1];
    r->rd_len = sp[2];
    r->wr_len = sp[3];
    r->pc = *pc;
    unsigned failed = 0;
    if ((r->status & (SP_STATUS_HALTED | SP_STATUS_BROKE | DMA_FLAGS)) !=
            (SP_STATUS_HALTED | SP_STATUS_BROKE) || r->pc != end_pc)
        failed |= BAD_STOP;
    if (!(r->raw_sp & 1))
        failed |= BAD_IRQ;
    if (r->mem != RESPONSE_DESTINATION + ADDRESS_LENGTH || r->dram != SOURCE + ADDRESS_LENGTH ||
            r->rd_len != 0xff8 || r->wr_len != 0xff8)
        failed |= BAD_CURSOR;
    for (unsigned i = 0; i < PAYLOAD_WORDS; ++i) {
        r->payload[i] = dmem[RESPONSE_DESTINATION / 4 + i];
        if (r->payload[i] != (i < ADDRESS_LENGTH / 4 ? tag(i) : GUARD))
            failed |= BAD_PAYLOAD;
    }
    r->guard_errors = (dmem[RESPONSE_DESTINATION / 4 - 1] != GUARD) |
                      (dmem[RESPONSE_DESTINATION / 4 + PAYLOAD_WORDS] != GUARD) << 1;
    if (r->guard_errors)
        failed |= BAD_PAYLOAD;
    sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    sync_bus();
    r->raw_acked = *mi;
    return failed | ((r->raw_acked & 1) ? BAD_IRQ : 0);
}

static void prepare_source(void)
{
    uint32_t *const src = (void *)ACCU_SCRATCH(sp_dma_response_source);
    const unsigned source_words = ACCU_sp_dma_response_source_BYTES / sizeof *src;
    data_cache_hit_writeback_invalidate(src, source_words * sizeof(uint32_t));
    volatile uint32_t *const bus = UncachedAddr(src);
    for (unsigned i = 0; i < PAYLOAD_WORDS; ++i)
        bus[i] = tag(i);
    bus[source_words - 2] = tag(PAYLOAD_WORDS);
    bus[source_words - 1] = tag(PAYLOAD_WORDS + 1);
}

#endif
