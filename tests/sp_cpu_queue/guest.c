#include <libdragon.h>
#include <stdint.h>
#include <usb.h>

#include "layout.h"

enum {
    MAGIC = 0x53435131, VISITS = 2, SHAPES = 4, BINARY = 2,
    PRIMARY_WORDS = 512, WATCHED = 0x7f8, NEXT_WORDS = 24, RESULT_WORDS = 16,
    LIMIT = 5000000, MI_SP = 1, IP2 = 0x400, SETUP = 1, BREAK_TIMEOUT = 2,
    LOCAL_GUARD = 1, PRIMARY_DATA = 2, NEXT_DATA = 4, NEXT_SOURCE = 8,
};
#define FIFO (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)
#define GUARD UINT32_C(0x9c5b7dd3)

static volatile uint32_t *const sp = (void *)0xa4040000u, *const pc = (void *)0xa4080000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u, *const imem = (void *)0xa4001000u;
static volatile uint32_t *const mi = (void *)0xa4300008u, *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const dp = (void *)0xa410000cu;
static volatile const uint32_t *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
extern const uint32_t producer[], producer_end[], offer_mem[], offer_dram[], offer_len[], after_break[];

static const uint32_t lengths[SHAPES] = {0x000ff000, 0x0001f038, 0x000031f8, 0x000007f8};
static _Alignas(2048) uint32_t source[PRIMARY_WORDS];
static _Alignas(64) uint32_t successor[NEXT_WORDS];

struct bracket { uint32_t lo, hi; };
struct owner { uint32_t status, full, busy, mem, dram, rd, wr; };
struct trial {
    uint32_t failed;
    struct bracket issue, release, load, irq;
    uint32_t value, cause, raw_mi, ack, ack_cause, pc, done, guards, status_after_load;
    struct owner rsp[2], terminal;
};
static _Alignas(16) struct {
    uint32_t magic, version, ready, tv, failed, completed, source, successor,
             retired_pc, watched, expected, initial[5], lengths[SHAPES];
    struct trial trials[VISITS][SHAPES][BINARY][BINARY];
} report;
_Static_assert(sizeof(struct owner) == 28 && sizeof(struct trial) == 156, "Owner and row layout");
_Static_assert(sizeof report == 5072, "USB layout");

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t tag(unsigned i)
{
    return 0x67b53ea4u ^ (i * 0x01047925u);
}

static uint32_t next_tag(unsigned i)
{
    return 0x42e8b169u ^ (i * 0x31458d79u);
}

static uint32_t opcode(const uint32_t *p, bool queue)
{
    return !queue && (p == offer_mem || p == offer_dram || p == offer_len) ? 0 : *p;
}

static void stage(bool queue)
{
    for (const uint32_t *p = producer; p < producer_end; ++p)
        imem[ENTRY / 4 + (p - producer)] = opcode(p, queue);
    imem[WATCHED / 4] = GUARD;
    imem[0xff0 / 4] = GUARD;
    for (unsigned i = DMEM_TARGET / 4 - 1; i <= DMEM_TARGET / 4 + RESULT_WORDS; ++i)
        dmem[i] = GUARD;
    dmem[IN_SOURCE / 4] = report.successor;
    for (unsigned i = OUT_BEFORE / 4; i <= OUT_DONE / 4; ++i)
        dmem[i] = 0;
    *pc = ENTRY;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    fence();
}

static struct owner mailbox_owner(unsigned offset)
{
    const volatile uint32_t *p = dmem + offset / 4;
    return (struct owner){p[0], p[1], p[2], p[3], p[4], p[5], p[6]};
}

static void verify_data(struct trial *t, bool queue)
{
    const volatile uint32_t *const input = UncachedAddr(source);
    const volatile uint32_t *const next = UncachedAddr(successor);
    for (unsigned i = 0; i < PRIMARY_WORDS; ++i)
        if (imem[i] != tag(i) || input[i] != tag(i))
            t->guards |= PRIMARY_DATA;
    for (unsigned i = 0; i < NEXT_WORDS; ++i)
        if (next[i] != next_tag(i))
            t->guards |= NEXT_SOURCE;
    for (unsigned i = 0; i < RESULT_WORDS; ++i) {
        const unsigned index = i < 8 ? i : i + 4;
        if (dmem[DMEM_TARGET / 4 + i] != (queue ? next_tag(index) : GUARD))
            t->guards |= NEXT_DATA;
    }
    for (const uint32_t *p = producer; p < producer_end; ++p)
        if (imem[ENTRY / 4 + (p - producer)] != opcode(p, queue))
            t->guards |= LOCAL_GUARD;
    if (imem[0xff0 / 4] != GUARD || dmem[DMEM_TARGET / 4 - 1] != GUARD ||
        dmem[DMEM_TARGET / 4 + RESULT_WORDS] != GUARD)
        t->guards |= LOCAL_GUARD;
}

static void measure(struct trial *t, unsigned shape, bool load, bool queue)
{
    stage(queue);
    if (C0_CAUSE() & IP2) {
        t->failed = SETUP;
        return;
    }
    sp[0] = 0x1000;
    sp[1] = report.source;
    fence();
    const uint32_t origin = TICKS_READ();
    sp[2] = lengths[shape];
    fence();
    t->issue = (struct bracket){0, TICKS_READ() - origin};
    t->release.lo = TICKS_READ() - origin;
    sp[4] = SP_WSTATUS_CLEAR_HALT;
    fence();
    t->release.hi = TICKS_READ() - origin;

    if (load) {
        /* Keep the dependent consume inside the Count bracket. */
        uint32_t lo, hi, value;
        __asm__ volatile(
            "mfc0 %0,$9\n\tlw %2,0(%3)\n\tor %2,%2,$zero\n\tmfc0 %1,$9\n\tnop\n\tnop"
            : "=&r"(lo), "=&r"(hi), "=&r"(value) : "r"(imem + WATCHED / 4) : "memory");
        t->load = (struct bracket){lo - origin, hi - origin};
        t->value = value;
        t->status_after_load = sp[4];
    }

    uint32_t previous = t->release.lo;
    do {
        const uint32_t before = TICKS_READ() - origin;
        t->cause = C0_CAUSE();
        if (t->cause & IP2) {
            t->irq = (struct bracket){previous, TICKS_READ() - origin};
            break;
        }
        previous = before;
    } while (previous < LIMIT);
    if (!t->irq.hi) {
        t->failed = BREAK_TIMEOUT;
        return;
    }
    t->raw_mi = mi[0];
    t->pc = *pc;
    t->terminal = (struct owner){sp[4], sp[5], sp[6], sp[0], sp[1], sp[2], sp[3]};
    sp[4] = SP_WSTATUS_CLEAR_INTR;
    fence();
    t->ack = mi[0];
    t->ack_cause = C0_CAUSE();
    t->rsp[0] = mailbox_owner(OUT_BEFORE);
    t->rsp[1] = mailbox_owner(OUT_AFTER);
    t->done = dmem[OUT_DONE / 4];
    verify_data(t, queue);
}

int main(void)
{
    report.magic = MAGIC;
    report.version = 1;
    report.tv = get_tv_type();
    report.source = PhysicalAddr(source);
    report.successor = PhysicalAddr(successor);
    report.retired_pc = ENTRY + (after_break - producer) * 4;
    report.watched = WATCHED;
    report.expected = tag(WATCHED / 4);
    memcpy(report.lengths, lengths, sizeof lengths);
    disable_interrupts();
    const uint32_t saved_vi = vi[0], saved_mask = mi[1];
    vi[0] = 0;
    fence();
    report.initial[0] = sp[4];
    report.initial[1] = *dp;
    report.initial[2] = ai[3];
    report.initial[3] = ai[1];
    report.initial[4] = *pi | *si;
    if (report.tv != TV_NTSC || (sp[4] & (SP_STATUS_HALTED | FIFO)) != SP_STATUS_HALTED ||
        (*dp & 0x740) || (ai[3] & 0x80000000u) || ai[1] || ((*pi | *si) & 3) ||
        producer_end - producer >= (0xff0 - ENTRY) / 4) {
        report.failed = SETUP;
    } else {
        mi[1] = 0x555;
        mi[1] = 2; /* Leave only SP able to publish Cause.IP2. */
        for (unsigned i = 0; i < PRIMARY_WORDS; ++i)
            source[i] = tag(i);
        for (unsigned i = 0; i < NEXT_WORDS; ++i)
            successor[i] = next_tag(i);
        data_cache_hit_writeback(source, sizeof source);
        data_cache_hit_writeback(successor, sizeof successor);
        for (unsigned visit = 0; visit < VISITS && !report.failed; ++visit)
            for (unsigned i = 0; i < SHAPES && !report.failed; ++i)
                for (unsigned j = 0; j < BINARY && !report.failed; ++j)
                    for (unsigned k = 0; k < BINARY && !report.failed; ++k) {
                        const unsigned shape = visit ? SHAPES - 1 - i : i;
                        const bool load = j ^ visit, queue = k ^ visit;
                        struct trial *const t = &report.trials[visit][shape][load][queue];
                        measure(t, shape, load, queue);
                        report.failed = t->failed;
                        report.completed += !t->failed;
                    }
        sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                SP_WSTATUS_CLEAR_INTR_BREAK;
        mi[1] = 0x555;
        uint32_t mask = 0;
        for (unsigned i = 0; i < 6; ++i)
            if (saved_mask & (1u << i))
                mask |= 2u << (2 * i);
        mi[1] = mask;
    }
    vi[0] = saved_vi;
    fence();
    enable_interrupts();
    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    if (usb_initialize())
        usb_write(DATATYPE_RAWBINARY, &report, sizeof report);
    for (;;) {}
}
