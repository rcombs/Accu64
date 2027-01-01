#ifndef ACCU_RDP_WORD_FIXTURE_H
#define ACCU_RDP_WORD_FIXTURE_H
#include "rdp_functional.h"
#include "word_checks.h"

/* SGI RDP Command Summary, edge coefficients and combine mode. Use a
 * guarded RGBA32 target with a known memory coverage and no dithering.
 * Tests select the RGB addend in each cycle, with alpha fixed at one. */
#define RW_BASE                                                                                    \
    (SOM_TF0_RGB | SOM_TF1_RGB | SOM_RGBDITHER_NONE | SOM_ALPHADITHER_NONE | (UINT64_C(15) << 32))
static inline void rw_combine(unsigned *n, unsigned first, unsigned second)
{
    rdpf_command(n, 0xfcffffff, 0xfffc7038 | first << 15 | second << 6 | 6 << 9 | 6);
}
static inline unsigned rw_begin(unsigned arm, uint64_t mode, unsigned first, unsigned second)
{
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(rdpf_frame), ACCU_rdpf_frame_BYTES);
    for (unsigned i = 0; i < RDPF_PIXELS; i++)
        rdpf_frame()[i] = i < 16 || i >= 112 ? rdpf_guard(i, arm) : 0x102030e0;
    rdpf_clear_commands();
    unsigned n = 0;
    rdpf_command(&n, 0xe7000000, 0);
    rdpf_command(&n, 0xef000000 | ((mode >> 32) & 0xffffff), mode);
    rdpf_command(&n, 0xed000000, (16 * 4 << 12) | (6 * 4));
    rdpf_command(&n, 0xff18000f, PhysicalAddr(ACCU_SCRATCH(rdpf_frame) + 64));
    rw_combine(&n, first, second);
    return n;
}
static inline bool rw_draw_tail(struct word_report *p, unsigned arm, unsigned n, uint16_t tail_mask,
                                uint32_t value)
{
    struct rdpf_io io = {0};
    rdpf_command(&n, 0xe9000000, 0);
    bool ok = rdpf_submit(&p->log, arm, n, &io);
    for (unsigned j = 0; j < n; j++)
        word_mask(p, arm, 0x8000 + j, RDPF_COMMANDS[j], 0, 0);
    for (unsigned i = 0; i < 16; i++) {
        word_expect(p, arm, 0x100 + i, rdpf_frame()[i], rdpf_guard(i, arm));
        word_expect(p, arm, 0x110 + i, rdpf_frame()[112 + i],
                    (tail_mask & (1u << i)) ? value : rdpf_guard(112 + i, arm));
    }
    return ok;
}
static inline bool rw_draw(struct word_report *p, unsigned arm, unsigned n)
{
    return rw_draw_tail(p, arm, n, 0, 0);
}
#endif
