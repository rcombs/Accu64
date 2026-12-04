#ifndef ACCU64_IMEM_OBSERVER_H
#define ACCU64_IMEM_OBSERVER_H

#define IMEM_OBSERVER_VERSION 4
#define IO_PERIOD 0
#define IO_DELAY 4
#define IO_CPU_PAD 8
#define IO_EDGE_LO 12
#define IO_EDGE_HI 16
#define IO_RI_BEFORE 20
#define IO_BEAM 24
#define IO_STAMP0 28
#define IO_STAMP1 32
#define IO_START 36
#define IO_FINISH 40
#define IO_STATUS 44
#define IO_POLLS 48
#define IO_BUSY_LO 52
#define IO_BUSY_HI 56
#define IO_FULL_LO 60
#define IO_FULL_HI 64
#define IO_IRQ 68
#define IO_DRAM 72
#define IO_FAILURE 76
#define IO_HANDOFF_TICKS 12000

#ifndef __ASSEMBLER__
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
struct imem_observer {
    uint32_t period, delay, cpu_pad; /* pad low nibble; bit 8 omits event branches; bit 9 stops VI. */
    uint32_t edge_lo, edge_hi, ri_before, beam, stamps[3];
    uint32_t finish, status, polls, busy_lo, busy_hi, full_lo, full_hi;
    uint32_t irq, dram, failure;
};
/* A marker written by the RSP after WR_LEN makes the handoff independent
 * of transient DMA_FULL observations while the first descriptor starts. */
static inline bool accu_imem_observer_valid(const struct imem_observer *o, bool marker)
{
    uint32_t a = o->stamps[1] - o->stamps[0], b = o->stamps[2] - o->stamps[1];
    uint32_t duration = o->finish - o->stamps[2];
    if (o->failure || a < 1 || a > 2 || b < 2 || b > 3 || a+b != 4 ||
        o->edge_hi-o->edge_lo > 32 || o->stamps[2]-o->edge_hi > o->delay+256 ||
        duration < IO_HANDOFF_TICKS || duration > IO_HANDOFF_TICKS+128 ||
        (o->status & 12u) != 12u || (marker && !(o->status & 0x100u)) ||
        (o->irq & 1u) || !(o->ri_before & (1u<<17)))
        return false;
    if ((o->period == 0) != (o->polls == 0))
        return false;
    if (!o->period || (o->cpu_pad & 0x100u))
        return !(o->busy_lo | o->busy_hi | o->full_lo | o->full_hi);
    return o->busy_lo && o->busy_lo <= o->busy_hi && o->busy_hi <= o->full_hi &&
           o->busy_lo <= o->full_lo && o->full_lo <= o->full_hi && o->full_hi < IO_HANDOFF_TICKS;
}

/* Verify that instrumentation preserves every other word and both PCs. */
static inline bool accu_imem_programs_match(const uint32_t *sampled, const uint32_t *control,
                                           size_t words, size_t sample, size_t publish)
{
    if (sample >= words || publish >= words || sample >= publish ||
        sampled[sample] != 0x400b0800u || sampled[publish] != 0xac0b0110u)
        return false;
    for (size_t i = 0; i < words; ++i)
        if (control[i] != ((i == sample || i == publish) ? 0 : sampled[i]))
            return false;
    return true;
}

/* period=0: Count-only; period=1: unthrottled SP polling; larger values
 * specify a minimum Count interval between starts of identical MMIO groups.
 * No RAM access occurs between the SP release and the common handoff. */
void accu_imem_observe(struct imem_observer *);
#ifdef ACCU64_CURSOR_STUDY
extern unsigned accu_cursor_mode, accu_cursor_offset, accu_cursor_delay, accu_cursor_pad, accu_cursor_period;
#endif
#endif
#endif
