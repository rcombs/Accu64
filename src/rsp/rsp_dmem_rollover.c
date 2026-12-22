#include "cpu/cpu_rsp_timing.h"
#include "contention/device_overlap.h"
#include "rdp/rdp_startup.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <string.h>

static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile uint32_t *const ai = (void *)0xa4500000;
static volatile uint32_t *const mi_mask = (void *)0xa430000c;
static volatile uint32_t *const sp_regs = (void *)0xa4040000;
static volatile uint32_t *const dmem = (void *)0xa4000000;
static volatile uint32_t *const sp_pc = (void *)0xa4080000;
#define accu_opaque_workspace ACCU_SCRATCH_ARRAY(opaque_workspace, uint8_t)
ACCU_SCRATCH_CHECK(opaque_workspace, (ACCU_OPAQUE_BYTES) * sizeof(uint8_t), ACCU_OPAQUE_ALIGN);

struct bracket { uint32_t lo, hi; };
struct status_sample { struct bracket ticks; uint32_t status; };

static void wait_until(uint32_t start, uint32_t target)
{
    while (TICKS_READ() - start < target) {}
}

static void release_sp(struct bracket *release, uint32_t origin)
{
    release->lo = TICKS_READ() - origin;
    *sp_status = SP_WSTATUS_CLEAR_HALT;
    dma_barrier();
    release->hi = TICKS_READ() - origin;
}

static bool sp_ip2(void)
{
    uint32_t cause;
    __asm__ volatile("mfc0 %0,$13" : "=r"(cause) :: "memory");
    return cause & 0x400;
}

static struct status_sample read_status(uint32_t origin)
{
    struct status_sample s;
    s.ticks.lo = TICKS_READ() - origin;
    s.status = *sp_status;
    s.ticks.hi = TICKS_READ() - origin;
    return s;
}

static unsigned saved_mask;

static void restore_rollover(void)
{
    accu_overlap_sp_restore();
    uint32_t command = 0;
    for (unsigned i = 1; i < 6; ++i)
        command |= (1u + !!(saved_mask & (1u << i))) << (2 * i);
    *mi_mask = command;
    dma_barrier();
}

enum {
    ROLL_IDLE, ROLL_SINGLE, ROLL_QUEUE,
    ROLL_PRIMARY_BYTES = 2048, ROLL_FIRST_OFFSET = 0x19000, ROLL_SECOND_OFFSET = 0x1a000,
    ROLL_VISITS = 2, ROLL_PHASES = 19, ROLL_EARLY = 176, ROLL_SETTLED = 768,
    ROLL_PRE_STATUS = 96, ROLL_LIMIT = 32768,
    ROLL_ORIGINAL = 0x67a92c51, ROLL_FIRST = 0x18db6e43, ROLL_NEXT = 0x936cd280,
    ROLL_GUARD = 0x395da471, ROLL_DMA = SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL,
    ROLL_PAYLOAD = 1, ROLL_INTERRUPT = 2, ROLL_REFERENCE = 4, ROLL_LOAD = 8, ROLL_ORDER = 16,
};

static const int16_t roll_phases[ROLL_PHASES] = {
    -(int)ROLL_EARLY, -144, -126, -108, -90, -72, -54, -36, -18, 0, 18, 36, 54, 72, 90, 108, 126, 144, ROLL_SETTLED,
};
struct roll_cursor {
    struct bracket ticks;
    uint32_t status, mem, dram[2], length, status_after;
};
struct roll_anchor {
    struct bracket release, promotion;
    struct roll_cursor promoted;
    uint32_t dram[2], status[2], failed;
};
struct roll_run {
    struct bracket release, read, irq;
    struct status_sample pre, post;
    struct roll_cursor cursor;
    uint32_t returned, before_ip2, after_ip2, sentinel, pc, status, mem, dram, len[2], raw, ack, failed;
};
struct roll_visit {
    struct roll_anchor anchor;
    struct roll_run load[ROLL_PHASES], reference[ROLL_PHASES], control[2][2];
};
static struct roll_visit *roll_trace;
static uint32_t roll_source[2];
static unsigned roll_visits;

static void roll_stage(unsigned mode)
{
    volatile uint32_t *const code = (void *)(0xa4001000 + RSP_STARTUP_IMEM);
    code[accu_dmem_roll_first - accu_dmem_roll_begin] = mode ? *accu_dmem_roll_first : 0;
    code[accu_dmem_roll_second - accu_dmem_roll_begin] = mode == ROLL_QUEUE ? *accu_dmem_roll_second : 0;
    volatile uint32_t *const data = dmem + RSP_STARTUP_DATA / 4;
    for (unsigned i = 0; i < ROLL_PRIMARY_BYTES / 4; ++i)
        data[i] = ROLL_ORIGINAL ^ i;
    data[-1] = data[ROLL_PRIMARY_BYTES / 4] = ROLL_GUARD;
    dmem[RSP_STARTUP_INPUT / 4] = roll_source[0];
    dmem[RSP_STARTUP_INPUT / 4 + 1] = roll_source[1];
    *sp_pc = RSP_STARTUP_IMEM;
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE |
                 SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    dma_barrier();
}

static struct roll_cursor roll_observe(uint32_t origin)
{
    struct roll_cursor c;
    c.ticks.lo = TICKS_READ() - origin;
    c.status = *sp_status;
    c.dram[0] = sp_regs[1];
    c.mem = sp_regs[0];
    c.length = sp_regs[2];
    c.dram[1] = sp_regs[1];
    c.status_after = *sp_status;
    c.ticks.hi = TICKS_READ() - origin;
    return c;
}

static unsigned roll_owner(const struct roll_cursor *c)
{
    for (unsigned i = 0; i < 2; ++i) {
        const uint32_t base = roll_source[i], length = i ? RSP_STARTUP_BYTES : ROLL_PRIMARY_BYTES;
        if (c->dram[0] >= base && c->dram[1] <= base + length && c->dram[1] >= c->dram[0] &&
            c->mem >= RSP_STARTUP_DATA && c->mem <= RSP_STARTUP_DATA + length &&
            c->mem - RSP_STARTUP_DATA >= c->dram[0] - base &&
            c->mem - RSP_STARTUP_DATA <= c->dram[1] - base)
            return i + 1;
    }
    return 0;
}

static bool roll_finish(struct roll_run *r, uint32_t origin, unsigned mode)
{
    r->irq.lo = r->release.lo;
    do {
        const uint32_t before = TICKS_READ() - origin;
        if (sp_ip2())
            r->irq.hi = TICKS_READ() - origin;
        else
            r->irq.lo = before;
    } while (!r->irq.hi && r->irq.lo < ROLL_LIMIT);

    r->raw = *mi_interrupt;
    r->status = *sp_status;
    r->pc = *sp_pc;
    r->mem = sp_regs[0];
    r->dram = sp_regs[1];
    r->len[0] = sp_regs[2];
    r->len[1] = sp_regs[3];
    *sp_status = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    dma_barrier();
    r->ack = *mi_interrupt;

    const unsigned pc = RSP_STARTUP_IMEM + 4 * (accu_dmem_roll_end - accu_dmem_roll_begin);
    if (!r->irq.hi || !(r->raw & 1u) || (r->ack & 1u) ||
        sp_ip2() || (r->status & 15) != 3 || r->pc != pc) {
        r->failed |= ROLL_INTERRUPT;
        return false;
    }
    if (mode) {
        const unsigned length = mode == ROLL_QUEUE ? RSP_STARTUP_BYTES : ROLL_PRIMARY_BYTES;
        if (r->mem != RSP_STARTUP_DATA + length || r->dram != roll_source[mode - 1] + length ||
            r->len[0] != 0xff8 || r->len[1] != 0xff8)
            r->failed |= ROLL_PAYLOAD;
    }

    volatile const uint32_t *const data = dmem + RSP_STARTUP_DATA / 4;
    r->sentinel = data[ROLL_PRIMARY_BYTES / 4];
    if (r->sentinel != ROLL_GUARD || data[-1] != ROLL_GUARD)
        r->failed |= ROLL_PAYLOAD;
    for (unsigned i = 0; i < ROLL_PRIMARY_BYTES / 4; ++i) {
        const uint32_t tag = !mode ? ROLL_ORIGINAL :
            mode == ROLL_QUEUE && i < RSP_STARTUP_BYTES / 4 ? ROLL_NEXT : ROLL_FIRST;
        if (data[i] != (tag ^ i))
            r->failed |= ROLL_PAYLOAD;
    }
    return true;
}

static bool roll_calibrate(struct roll_anchor *a)
{
    struct roll_run r = {0};
    roll_stage(ROLL_QUEUE);
    const uint32_t origin = TICKS_READ();
    release_sp(&a->release, origin);
    const uint32_t first = roll_source[0], next = roll_source[1];
    uint32_t last_before = 0, primary_dram = 0, primary_status = 0;
    uint32_t before;
    do {
        before = TICKS_READ() - origin;

        const uint32_t status = *sp_status;
        const uint32_t dram = sp_regs[1];
        if ((status & ROLL_DMA) == ROLL_DMA && dram - first < ROLL_PRIMARY_BYTES) {
            last_before = before;
            primary_dram = dram;
            primary_status = status;
        } else if (dram - next <= RSP_STARTUP_BYTES) {
            a->promotion.hi = TICKS_READ() - origin;
            a->dram[1] = dram;
            a->status[1] = status;
            break;
        }
    } while (before < ROLL_LIMIT);

    a->promotion.lo = last_before;
    a->dram[0] = primary_dram;
    a->status[0] = primary_status;
    a->promoted = roll_observe(origin);
    r.release = a->release;
    const bool finished = roll_finish(&r, origin, ROLL_QUEUE);
    a->failed = r.failed;
    if (!last_before || !a->promotion.hi || a->promotion.hi <= last_before)
        a->failed |= ROLL_REFERENCE;
    return finished && !(a->failed & ROLL_REFERENCE);
}

/* Sample DMEM while the DMA cursor wraps. The returned word tells us which
 * version of the location the CPU saw near rollover. */
static void roll_read(struct roll_run *r, uint32_t origin)
{
    uint32_t before, after, data;
    volatile const uint32_t *const word = dmem + RSP_STARTUP_DATA / 4;
    __asm__ volatile(
        "mfc0 %0,$9\n\t"
        "lw %1,0(%3)\n\t"
        "or %1,%1,$0\n\t"
        "mfc0 %2,$9"
        : "=&r"(before), "=&r"(data), "=&r"(after) : "r"(word) : "memory");
    r->read = (struct bracket){before - origin, after - origin};
    r->returned = data;
}

static bool roll_measure(struct roll_run *r, unsigned mode, uint32_t target, bool load)
{
    roll_stage(mode);
    r->before_ip2 = sp_ip2();
    const uint32_t origin = TICKS_READ();
    release_sp(&r->release, origin);
    wait_until(origin, target > ROLL_PRE_STATUS ? target - ROLL_PRE_STATUS : 0);
    r->pre = read_status(origin);
    wait_until(origin, target);

    if (load)
        roll_read(r, origin);
    else
        r->cursor = roll_observe(origin);
    r->post = read_status(origin);
    r->after_ip2 = sp_ip2();
    if (load)
        r->cursor = roll_observe(origin);

    const bool complete = roll_finish(r, origin, mode);
    if (r->before_ip2 || r->after_ip2)
        r->failed |= ROLL_INTERRUPT;
    if (load && (r->read.lo < r->pre.ticks.hi || r->read.hi > r->post.ticks.lo ||
        (!mode ? r->returned != ROLL_ORIGINAL :
         mode == ROLL_SINGLE ? r->returned != ROLL_FIRST :
         r->returned != ROLL_FIRST && r->returned != ROLL_NEXT)))
        r->failed |= ROLL_LOAD;
    return complete;
}

__attribute__((cold)) static void dmem_rollover_case(struct accu_result *result)
{
    roll_visits = 0;
    if ((vi[0] & 3u) || ai[1] || (ai[3] & 0x80000000u) || (dpc[DPC_STATUS] & DPC_BUSY)) {
        accu_skip(result, 1);
        return;
    }
    saved_mask = *mi_mask;
    if (!accu_overlap_sp_claim(result))
        return;
    accu_on_cleanup(restore_rollover);

    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    static __typeof__(*roll_trace) layout[ROLL_VISITS] ACCU_TRACE_LAYOUT;
    roll_trace = accu_trace_work(&layout, sizeof layout);
    if (!accu_rsp_dma_work_prepare(accu_dmem_roll_begin, accu_dmem_roll_end - accu_dmem_roll_begin)) {
        accu_skip(result, 2);
        return;
    }

    memset(roll_trace, 0, ROLL_VISITS * sizeof *roll_trace);
    *mi_mask = 0x554 | 2; /* Only SP contributes to IP2. */
    dma_barrier();

    _Static_assert(ACCU_OPAQUE_ALIGN == ROLL_PRIMARY_BYTES &&
                   ROLL_FIRST_OFFSET % ROLL_PRIMARY_BYTES == 0 &&
                   ROLL_SECOND_OFFSET % ROLL_PRIMARY_BYTES == 0,
                   "Both DMA sources start on 2 KiB page boundaries");
    uint32_t *const first = (void *)(accu_opaque_workspace + ROLL_FIRST_OFFSET);
    uint32_t *const next = (void *)(accu_opaque_workspace + ROLL_SECOND_OFFSET);
    roll_source[0] = (uintptr_t)first & 0x007fffffu;
    roll_source[1] = (uintptr_t)next & 0x007fffffu;
    for (unsigned i = 0; i < ROLL_PRIMARY_BYTES / 4; ++i)
        first[i] = ROLL_FIRST ^ i;

    for (unsigned i = 0; i < RSP_STARTUP_BYTES / 4; ++i)
        next[i] = ROLL_NEXT ^ i;
    data_cache_hit_writeback_invalidate(first, ROLL_PRIMARY_BYTES);
    data_cache_hit_writeback_invalidate(next, RSP_STARTUP_BYTES);
    dma_barrier();

    uint32_t failed = 0;
    for (unsigned v = 0; v < ROLL_VISITS; ++v) {
        struct roll_visit *const t = &roll_trace[v];
        roll_visits = v + 1;
        const bool calibrated = roll_calibrate(&t->anchor);
        failed |= t->anchor.failed;
        if (!calibrated)
            break;
        const uint32_t center = (t->anchor.promotion.lo + t->anchor.promotion.hi) / 2;

        if (center <= ROLL_EARLY || center > ROLL_LIMIT - ROLL_SETTLED) {
            failed |= ROLL_REFERENCE;
            break;
        }
        for (unsigned i = 0; i < ROLL_PHASES; ++i) {
            const unsigned phase = v & 1 ? ROLL_PHASES - 1 - i : i;
            const uint32_t target = (int32_t)center + roll_phases[phase];
            for (unsigned j = 0; j < 2; ++j) {
                const bool load = (j ^ v) != 0;
                struct roll_run *const r = load ? &t->load[phase] : &t->reference[phase];
                const bool complete = roll_measure(r, ROLL_QUEUE, target, load);
                failed |= r->failed << 8;
                if (!complete)
                    goto done;
            }
        }

        for (unsigned i = 0; i < 4; ++i) {
            const unsigned j = v & 1 ? 3 - i : i;
            struct roll_run *const r = &t->control[j / 2][j % 2];
            const bool complete = roll_measure(r, j / 2, center + roll_phases[j % 2 ? ROLL_PHASES - 1 : 0], true);
            failed |= r->failed << 16;
            if (!complete)
                goto done;
        }

        /* Require a waited read of the primary with work still active.
         * Either exact pattern can occur within the overlapping seam. */
        const struct bracket idle_read = t->control[ROLL_IDLE][0].read;
        bool waited_for_primary = false;
        for (unsigned p = 0; p < ROLL_PHASES - 1; ++p) {
            const struct roll_run *const r = &t->load[p];
            if (r->returned == ROLL_FIRST && (r->pre.status & ROLL_DMA) == ROLL_DMA &&
                (r->post.status & SP_STATUS_DMA_BUSY) &&
                r->read.hi - r->read.lo > idle_read.hi - idle_read.lo)
                waited_for_primary = true;
        }

        if (!waited_for_primary || t->load[0].returned != ROLL_FIRST ||
            t->load[ROLL_PHASES - 1].returned != ROLL_NEXT)
            failed |= ROLL_ORDER << 8;
    }
done:
    accu_exact(result, failed, 0);
}

static void emit_roll_cursor(struct text_chunk *chunk, rdp_text_line emit, unsigned visit,
                             unsigned mode, unsigned phase, unsigned kind, const struct roll_cursor *c)
{
    if (!c->ticks.hi)
        return;
    emit(chunk, "ACCU64/1 DMAROLLCURSOR %u %u %u %u %u %u %03x %04x %06x %08x %06x %03x %u\n",
         visit, mode, phase, kind, c->ticks.lo, c->ticks.hi, c->status, c->mem, c->dram[0],
         c->length, c->dram[1], c->status_after, roll_owner(c));
}

static void emit_roll_run(struct text_chunk *chunk, rdp_text_line emit, unsigned visit, unsigned mode,
                          unsigned phase, bool load, const struct roll_run *r, const struct roll_anchor *a)
{
    if (!r->release.hi)
        return;
    emit(chunk, "ACCU64/1 DMAROLL %u %u %u %u %u %u %u %u %08x %u %u %02x\n",
         visit, mode, phase, load, r->release.lo, r->release.hi, r->read.lo, r->read.hi,
         r->returned, r->before_ip2, r->after_ip2, r->failed);
    emit(chunk, "ACCU64/1 DMAROLLSTATE %u %u %u %u %u %u %03x %u %u %03x %u %u %03x %02x %02x\n",
         visit, mode, phase, load, r->pre.ticks.lo, r->pre.ticks.hi, r->pre.status, r->post.ticks.lo,
         r->post.ticks.hi, r->post.status, r->irq.lo, r->irq.hi, r->status, r->raw, r->ack);
    emit(chunk, "ACCU64/1 DMAROLLEND %u %u %u %u %03x %04x %06x %08x %08x %08x\n",
         visit, mode, phase, load, r->pc, r->mem, r->dram, r->len[0], r->len[1], r->sentinel);
    emit_roll_cursor(chunk, emit, visit, mode, phase, load, &r->cursor);

    if (load)
        emit(chunk, "ACCU64/1 DMAROLLDELTA %u %u %u %+d %+d %+d %+d %+d\n", visit, mode, phase,
             (int32_t)(r->read.hi - r->read.lo),
             (int32_t)(r->read.lo - a->promotion.hi), (int32_t)(r->read.lo - a->promotion.lo),
             (int32_t)(r->read.hi - a->promotion.hi), (int32_t)(r->read.hi - a->promotion.lo));
}

__attribute__((cold)) void accu_dmem_rollover_emit(struct text_chunk *chunk, rdp_text_line emit)
{
    if (roll_visits)
        emit(chunk, "ACCU64/1 DMAROLLENV %u %06x %06x %03x %u %u\n",
             RSP_DMEM_ROLLOVER_ID, roll_source[0], roll_source[1], RSP_STARTUP_DATA, ROLL_PRIMARY_BYTES, RSP_STARTUP_BYTES);
    for (unsigned v = 0; v < roll_visits; ++v) {
        const struct roll_visit *const t = &roll_trace[v];
        const struct roll_anchor *const a = &t->anchor;
        emit(chunk, "ACCU64/1 DMAROLLPROMOTE %u %u %u %u %u %06x %06x %03x %03x %02x\n", v, a->release.lo,
             a->release.hi, a->promotion.lo, a->promotion.hi, a->dram[0], a->dram[1], a->status[0], a->status[1], a->failed);
        emit_roll_cursor(chunk, emit, v, ROLL_QUEUE, ROLL_PHASES, 3, &a->promoted);

        for (unsigned p = 0; p < ROLL_PHASES; ++p) {
            emit(chunk, "ACCU64/1 DMAROLLPHASE %u %u %+d\n", v, p, roll_phases[p]);
            emit_roll_run(chunk, emit, v, ROLL_QUEUE, p, false, &t->reference[p], a);
            emit_roll_run(chunk, emit, v, ROLL_QUEUE, p, true, &t->load[p], a);
        }
        for (unsigned mode = ROLL_IDLE; mode <= ROLL_SINGLE; ++mode)
            for (unsigned p = 0; p < 2; ++p)
                emit_roll_run(chunk, emit, v, mode, p ? ROLL_PHASES - 1 : 0, true, &t->control[mode][p], a);
    }
}

void accu_rsp_dmem_rollover_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

ACCU_TEST_TABLE(accu_dmem_rollover_tests) = {
    {RSP_DMEM_ROLLOVER_ID, "rsp.dma.cpu-dmem-read-at-rollover", dmem_rollover_case, .emit = accu_rsp_dmem_rollover_report, .flags = ACCU_TEST_QUIET},
    {0},
};

void accu_rsp_dmem_rollover_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    (void)id;
    accu_dmem_rollover_emit(chunk, line);
}
