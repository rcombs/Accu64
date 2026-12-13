#ifndef ACCU64_SP_RETIRE_OBSERVER_H
#define ACCU64_SP_RETIRE_OBSERVER_H

#include <stdbool.h>
#include <stdint.h>

#ifndef RETIRE_SHARED_INLINE
#define RETIRE_SHARED_INLINE
#endif

#define RETIRE_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.15.sp_retirement")))

enum {
    RETIRE_BRACKET_BUSY, RETIRE_POST_BUSY, RETIRE_BRACKET_STATUS, RETIRE_POST_STATUS,
    RETIRE_WORD, RETIRE_DRAM, RETIRE_CPU,
    RETIRE_EARLY = 8, RETIRE_FIRST = 12, RETIRE_LAST = 27, RETIRE_SETTLED = 60,
    RETIRE_SLOTS = RETIRE_LAST - RETIRE_FIRST + 3, RETIRE_WORD_KINDS = RETIRE_DRAM + 1,
    RETIRE_LW = 0x8c000000, RETIRE_MFC0 = 0x40000000, RETIRE_SW = 0xac000000,
    RETIRE_BUSY_BIT = 4,
};

struct retire_span { uint32_t lo, hi; };
struct retire_sample { uint32_t first, word, last; };
struct retire_row {
    uint32_t sequence, flags, visit, placement, peer, observer, slot;
    uint32_t source, expected, epoch, beam_line;
    struct retire_span beam, release, start, end_offer, cpu_tap;
    uint32_t ri_before, ri_after, cpu_value;
    struct retire_sample sample;
    uint32_t sp_status, terminal_addr, terminal_len, tag_hi, tag_lo;
    uint32_t dp_current, dp_status, mi, ack;
};
struct retire_packet {
    uint32_t magic, version, count, complete, flags, stride;
    uint32_t offer_pc, sample_pc, destination, line;
    struct retire_row rows[];
};

static inline unsigned retire_slot(unsigned index)
{
    return !index ? RETIRE_EARLY : index == RETIRE_SLOTS - 1 ? RETIRE_SETTLED : RETIRE_FIRST + index - 1;
}

static inline bool retire_reads_busy(unsigned observer)
{
    return observer <= RETIRE_POST_STATUS;
}

static inline unsigned retire_busy_mask(unsigned observer)
{
    return observer < RETIRE_BRACKET_STATUS ? 1 : RETIRE_BUSY_BIT;
}

static inline RETIRE_SHARED_INLINE void retire_stage_taps(volatile uint32_t *pc, unsigned observer,
                                     unsigned destination, unsigned result_register)
{
    /* All variants keep the LW at pc. A read of the same COP0 register at
       pc+1 is present in both orderings. The first read moves from pc-1
       to pc+1, and the second moves from pc+1 to pc+2. */
    for (int i = -2; i <= 3; ++i)
        pc[i] = 0;
    if (observer == RETIRE_CPU)
        return;
    if (observer == RETIRE_DRAM) {
        pc[0] = RETIRE_MFC0 | (result_register << 16) | (1 << 11);
        return;
    }
    pc[0] = RETIRE_LW | (result_register << 16) | destination;
    if (retire_reads_busy(observer)) {
        const bool post = observer & 1;
        const unsigned cop0 = observer < RETIRE_BRACKET_STATUS ? 6 : 4;
        const uint32_t mfc0 = RETIRE_MFC0 | (cop0 << 11);
        pc[post ? 1 : -1] = mfc0 | (13 << 16);
        pc[post ? 2 : 1] = mfc0 | (14 << 16);
    }
}

static inline bool retire_data_ok(const volatile struct retire_row *r, uint32_t old, bool settled)
{
    const uint32_t value = r->sample.word;
    return (value == old || value == r->expected) &&
           (r->slot != RETIRE_EARLY || value == old) &&
           (!settled || value == r->expected);
}

static inline RETIRE_SHARED_INLINE bool retire_busy_ok(const volatile struct retire_row *r, bool settled)
{
    const struct retire_sample s = r->sample;
    const unsigned mask = retire_busy_mask(r->observer);
    const uint32_t invalid = mask == 1 ? ~1u : 0xbu; /* HALT, BROKE, DMA_FULL. */
    return !((s.first | s.last) & invalid) &&
           (!settled || !((s.first | s.last) & mask));
}

#endif
