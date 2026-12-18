#include "test_policy.h"
#include "imem_short_write.h"

#include "device_overlap.h"
#include "rdp_startup.h"
#include "refresh_hw.h"

#include <libdragon.h>
#include <string.h>

enum {
    TRIALS = 3, ARMS = 2, WIDTH = 4096, STRIDE = WIDTH + 4088,
    DMA_FLAGS = SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL,
    SP_IRQ = 1, DRAIN_HOLD = 128,
    SETUP = 1, OWNER = 2, QUEUE = 4, DATA = 8, TERMINAL = 16, IRQ = 32, REFRESH = 64,
    OWNER_UNOBSERVED = 128,
    RI_REFRESH = 0xa4700010u, RI_ENABLE = 1u << 17, RI_BANK = 1u << 16,
    VI_CONTROL = 0xa4400000u, VI_H_TOTAL = 0xa440001cu, VI_LEAP = 0xa4400020u,
    VI_H_START = 0xa4400024u, VI_V_START = 0xa4400028u,
    PHASE_PAIRS = 4, PHASE_SETTLE = 128,
};
static const uint32_t guard[] = {0xe014a6c3, 0x159dee83, 0x056f2372, 0xa4cad091};
static const uint32_t sentinel[] = {0xc4376e81, 0x90f5a62b};
static const uint32_t patterns[ARMS][2] = {{0xea4b1d28, 0x59398c00}, {0x64a91f30, 0xb5d2e077}};
static const unsigned rows[] = {4, 128, 250};
static const unsigned offsets[] = {256, 1536};
enum { ROWS = sizeof rows / sizeof *rows };
static const uintptr_t vi_registers[] = {VI_CONTROL, VI_H_TOTAL, VI_LEAP, VI_H_START, VI_V_START};
static volatile uint32_t *const ai = (void *)0xa4500000;
static volatile uint32_t *const regs = (void *)0xa4040000;
static volatile uint32_t *const dmem = (void *)0xa4000000;
static volatile uint32_t *const imem = (void *)0xa4001000;
static volatile uint32_t *const pc = (void *)0xa4080000;
extern const uint32_t accu_imem_short_write_begin[], accu_imem_short_write_end[];

struct bracket { uint32_t lo, hi; };

struct sample {
    struct bracket ticks;
    uint32_t status, dram[2], mem, end_status, mi, word[2];
};

struct trial {
    struct bracket launch, busy, full, successor, visible, complete, drain, request, irq, short_busy;
    struct sample rows[sizeof rows / sizeof *rows];
    uint32_t mailbox[4], status, mem, dram, length[2], word[2], final_source[2], guards[4];
    uint32_t first_word[2], complete_word[2], successor_status, successor_dram;
    uint32_t early_mi, drain_mi, irq_status, irq_pc, irq_mi, ack_mi, failed, imem_ok;
};

struct trace {
    struct imem_short_write_geometry g;
    struct trial trial[TRIALS][ARMS];
};
static struct trace trace
    __attribute__((section(".gnu.linkonce.b.accu64_imem_short_write")));

struct phase_run {
    struct trial transfer;
    struct bracket edge, check;
    uint32_t initial_ri, edge_ri, check_ri, origin;
};

struct phase_trace {
    struct imem_short_write_geometry g;
    uint32_t vi_before[sizeof vi_registers / sizeof *vi_registers];
    uint32_t vi_after[sizeof vi_registers / sizeof *vi_registers];
    struct phase_run runs[PHASE_PAIRS][ARMS];
    unsigned attempts;
};
static struct phase_trace *phases;
_Static_assert(sizeof(struct phase_trace) == ACCU_IMEM_REFRESH_TRACE_BYTES,
               "The refresh trace size must match the caller reservation");

void accu_imem_refresh_set_storage(void *storage)
{
    phases = storage;
    phases->attempts = 0;
}


static int position(uint32_t base, uint32_t address)
{
    const unsigned offset = address - base, row = offset / STRIDE, local = offset % STRIDE;
    if (row >= 256 || local > WIDTH || offset % 8)
        return -1;
    return row * WIDTH + local;
}

static bool same_row(const struct sample *s, uint32_t base, unsigned row)
{
    return (s->status & s->end_status & DMA_FLAGS) == DMA_FLAGS &&
           (s->dram[0] - base) / STRIDE == row && (s->dram[1] - base) / STRIDE == row;
}

static bool pending_primary(const struct sample *s, uint32_t base)
{
    const int lo = position(base, s->dram[0]), hi = position(base, s->dram[1]);
    if (lo < 0 || hi < lo || (s->mem & ~0xff8u) != 0x1000)
        return false;
    const unsigned local = (s->mem - ISW_LOCAL - (unsigned)lo) & 0xfffu;
    return (unsigned)lo + local <= (unsigned)hi && !(s->mi & SP_IRQ) &&
           s->word[0] == sentinel[0] && s->word[1] == sentinel[1];
}

static void setup(const struct imem_short_write_geometry *g, volatile uint32_t *out, unsigned arm)
{
    const unsigned words = accu_imem_short_write_end - accu_imem_short_write_begin;
    for (unsigned i = 0; i < words; ++i)
        imem[RSP_STARTUP_IMEM / 4 + i] = accu_imem_short_write_begin[i];
    dmem[0] = patterns[0][0];
    dmem[1] = patterns[0][1];
    dmem[ISW_SOURCE / 4] = g->source;
    dmem[ISW_DESTINATION / 4] = g->destination;
    dmem[0xfc0 / 4] = 0;
    dmem[ISW_REPLACEMENT / 4] = patterns[arm][0];
    dmem[ISW_REPLACEMENT / 4 + 1] = patterns[arm][1];
    for (unsigned i = ISW_BEFORE / 4; i < ISW_MAILBOX_BYTES / 4; ++i)
        dmem[i] = UINT32_MAX;
    out[-2] = guard[0];
    out[-1] = guard[1];
    out[0] = sentinel[0];
    out[1] = sentinel[1];
    out[2] = guard[2];
    out[3] = guard[3];
    *pc = RSP_STARTUP_IMEM;
    dma_barrier();
}

static void observe_transfer(struct trial *t, const struct imem_short_write_geometry *g,
                             volatile const uint32_t *output, uint32_t origin)
{
    uint32_t last_not_busy = 0, last_not_full = 0, last_active = 0, last_primary = 0;
    uint32_t unchanged = 0, partial = 0, early_mi = 0;
    unsigned row = 0;
    do {
        const uint32_t lo = TICKS_READ() - origin;
        const uint32_t status = *sp_status;
        const uint32_t dram = regs[1];
        const bool primary = (status & DMA_FLAGS) == DMA_FLAGS && position(g->source, dram) >= 0;
        const unsigned cursor_row = (dram - g->source) / STRIDE;
        while (primary && row < sizeof rows / sizeof *rows && rows[row] < cursor_row)
            ++row;
        const bool sample_row = primary && row < sizeof rows / sizeof *rows && rows[row] == cursor_row;
        const uint32_t mem = sample_row ? regs[0] : 0;
        const uint32_t mi = *mi_interrupt;
        const uint32_t w0 = output[0], w1 = output[1];
        if (sample_row) {
            /* Keep the opening and closing observations contiguous.
             * Storing the sample into the trace can refill a cache line. */
            const uint32_t last_dram = regs[1];
            const uint32_t end_status = *sp_status;
            const uint32_t close = TICKS_READ() - origin;
            const struct sample s = {
                .ticks = {lo, close}, .status = status, .dram = {dram, last_dram},
                .mem = mem, .mi = mi, .word = {w0, w1},
                .end_status = end_status,
            };
            if (same_row(&s, g->source, rows[row]))
                t->rows[row++] = s;
        }
        early_mi |= mi;
        const uint32_t hi = TICKS_READ() - origin;

        if (status & SP_STATUS_DMA_BUSY) {
            last_active = lo;
            if (!t->busy.hi && position(g->source, dram) >= 0)
                t->busy = (struct bracket){last_not_busy, hi};
        } else if (!t->busy.hi) {
            last_not_busy = lo;
        }
        if (primary) {
            last_primary = lo;
            if (!t->full.hi)
                t->full = (struct bracket){last_not_full, hi};
        } else if (!t->full.hi) {
            last_not_full = lo;
        }
        const bool short_cursor = t->full.hi && (dram == g->destination || dram == g->destination + 8);
        if (short_cursor && !t->successor.hi && !(status & SP_STATUS_DMA_FULL)) {
            t->successor = (struct bracket){last_primary, hi};
            t->successor_status = status;
            t->successor_dram = dram;
        }
        if (short_cursor && !t->short_busy.hi && (status & DMA_FLAGS) == SP_STATUS_DMA_BUSY)
            t->short_busy = (struct bracket){lo, hi};

        if (!t->visible.hi && (w0 != sentinel[0] || w1 != sentinel[1])) {
            t->visible = (struct bracket){unchanged, hi};
            t->first_word[0] = w0;
            t->first_word[1] = w1;
        } else if (!t->visible.hi) {
            unchanged = lo;
        }
        if (!t->complete.hi && w0 != sentinel[0] && w1 != sentinel[1]) {
            t->complete = (struct bracket){partial, hi};
            t->complete_word[0] = w0;
            t->complete_word[1] = w1;
        } else if (!t->complete.hi) {
            partial = lo;
        }
        if (short_cursor && dram == g->destination + 8 && !(status & DMA_FLAGS)) {
            if (!t->drain.hi)
                t->drain = (struct bracket){last_active, hi};
            if (t->complete.hi)
                break;
        }
    } while (TICKS_READ() - origin < TICKS_FROM_MS(20));
    t->early_mi |= early_mi;
}

/* All RI polling finishes before the cached settling wait and SP release.
 * In particular the shared transfer observer never reads RI. */
static bool align_refresh(struct phase_run *p, uint32_t bank, unsigned offset)
{
    const uint32_t start = TICKS_READ();
    p->initial_ri = refresh_read(RI_REFRESH);
    if (!(p->initial_ri & RI_ENABLE))
        return false;
    uint32_t previous = p->initial_ri, previous_lo = start;
    do {
        const uint32_t lo = TICKS_READ();
        const uint32_t current = refresh_read(RI_REFRESH);
        if ((current ^ p->initial_ri) & ~RI_BANK)
            return false;
        if (((previous ^ current) & RI_BANK) && (current & RI_BANK) == bank) {
            p->edge = (struct bracket){previous_lo, TICKS_READ()};
            p->edge_ri = current;
            while (TICKS_READ() - p->edge.hi < offset - PHASE_SETTLE) {}
            p->check.lo = TICKS_READ();
            p->check_ri = refresh_read(RI_REFRESH);
            p->check.hi = TICKS_READ();
            while (TICKS_READ() - p->edge.hi < offset) {}
            return p->check_ri == current;
        }
        previous = current;
        previous_lo = lo;
    } while (TICKS_READ() - start < TICKS_FROM_US(750));
    return false;
}

__attribute__((noinline, noclone)) static bool measure(struct trial *t,
        const struct imem_short_write_geometry *g, unsigned arm,
        struct phase_run *phase, uint32_t bank, unsigned offset)
{
    volatile uint32_t *const out = (void *)(uintptr_t)(0xa0000000u | g->destination);
    setup(g, out, arm);
    if (phase && !align_refresh(phase, bank, offset)) {
        t->failed = REFRESH;
        return false;
    }
    const uint32_t origin = TICKS_READ();
    t->launch.lo = TICKS_READ() - origin;
    *sp_status = SP_WSTATUS_CLEAR_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_SSTEP |
                 SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_SET_INTR_BREAK;
    dma_barrier();
    t->launch.hi = TICKS_READ() - origin;
    observe_transfer(t, g, out, origin);
    if (phase)
        phase->origin = origin;

    t->status = *sp_status;
    t->drain_mi = *mi_interrupt;
    t->mem = regs[0];
    t->dram = regs[1];
    t->length[0] = regs[2];
    t->length[1] = regs[3];
    if (!t->drain.hi || t->mem != 8 || t->dram != g->destination + 8 ||
        t->length[0] != 0xff8 || t->length[1] != 0xff8 || (t->status & 15u))
        t->failed |= TERMINAL;
    if (!t->drain.hi || (t->status & DMA_FLAGS))
        return false;

    for (unsigned i = 0; i < 4; ++i)
        t->mailbox[i] = dmem[ISW_BEFORE / 4 + i];
    if ((t->mailbox[0] & DMA_FLAGS) != SP_STATUS_DMA_BUSY || position(g->source, t->mailbox[1]) < 0 ||
        (t->mailbox[3] & DMA_FLAGS) != DMA_FLAGS || !t->busy.hi || !t->full.hi)
        t->failed |= QUEUE;
    for (unsigned i = 0; i < ROWS; ++i)
        if (!t->rows[i].ticks.hi)
            t->failed |= OWNER_UNOBSERVED;
        else if (!pending_primary(&t->rows[i], g->source))
            t->failed |= OWNER;
    if (!t->successor.hi || !t->visible.hi || !t->complete.hi ||
        t->visible.hi < t->rows[2].ticks.lo || t->complete.hi >= TICKS_FROM_MS(20))
        t->failed |= TERMINAL;

    t->guards[0] = out[-2];
    t->guards[1] = out[-1];
    t->guards[2] = out[2];
    t->guards[3] = out[3];
    for (unsigned i = 0; i < 2; ++i) {
        t->word[i] = out[i];
        t->final_source[i] = dmem[i];
    }
    for (unsigned i = 0; i < 2; ++i)
        if (t->first_word[i] != sentinel[i] && t->first_word[i] != patterns[arm][i])
            t->failed |= DATA;
    if (memcmp(t->word, patterns[arm], sizeof t->word) ||
        memcmp(t->complete_word, patterns[arm], sizeof t->complete_word) ||
        memcmp(t->guards, guard, sizeof guard) ||
        memcmp(t->final_source, patterns[arm], sizeof t->final_source))
        t->failed |= DATA;

    while (TICKS_READ() - origin < t->drain.hi + DRAIN_HOLD)
        t->early_mi |= *mi_interrupt;
    t->request.lo = TICKS_READ() - origin;
    t->early_mi |= *mi_interrupt;
    *sp_status = SP_WSTATUS_SET_SIG0;
    dma_barrier();
    t->request.hi = TICKS_READ() - origin;
    uint32_t last = t->request.lo;
    do {
        const uint32_t lo = TICKS_READ() - origin;
        t->irq_mi = *mi_interrupt;
        if (t->irq_mi & SP_IRQ) {
            t->irq = (struct bracket){last, TICKS_READ() - origin};
            break;
        }
        last = lo;
    } while (last - t->request.lo < TICKS_FROM_MS(20));
    t->irq_status = *sp_status;
    t->irq_pc = *pc;
    *sp_status = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    dma_barrier();
    t->ack_mi = *mi_interrupt;
    if (((t->early_mi | t->drain_mi | t->ack_mi) & SP_IRQ) || !t->irq.hi || (t->irq_status & 15u) != 3u ||
        t->irq_pc != RSP_STARTUP_IMEM + 4 * (accu_imem_short_write_end - accu_imem_short_write_begin))
        t->failed |= IRQ;
    t->imem_ok = accu_imem_short_write_payload();
    if (!t->imem_ok)
        t->failed |= DATA;
    return t->irq.hi != 0;
}

__attribute__((noipa, section(".text.accu64.after_timing.imem_refresh_observe")))
static bool measure_refresh(struct trial *t, const struct imem_short_write_geometry *g,
                            unsigned arm, struct phase_run *phase, uint32_t bank, unsigned offset)
{
    /* A cursor poll can miss a row when its aperture straddles the
       advance. Repeat the same bank/offset once for absent observations
       only. A sampled contradiction or a failed end guard still fails. */
    bool done = measure(t, g, arm, phase, bank, offset);
    if (done && phase && t->failed == OWNER_UNOBSERVED) {
        memset(phase, 0, sizeof *phase);
        done = measure(t, g, arm, phase, bank, offset);
    }
    if (t->failed & OWNER_UNOBSERVED)
        t->failed = (t->failed & ~OWNER_UNOBSERVED) | OWNER;
    return done;
}

__attribute__((cold)) static bool prepare(struct accu_result *result, struct imem_short_write_geometry *g)
{
    if (ai[1] || (ai[3] & 0x80000000u) || (dpc[DPC_STATUS] & DPC_BUSY)) {
        accu_skip(result, SETUP);
        return false;
    }
    if (!accu_overlap_sp_claim(result))
        return false;
    accu_on_cleanup(accu_wrapping_imem_restore);
    if (!accu_imem_short_write_prepare(g, accu_imem_short_write_begin,
                                      accu_imem_short_write_end - accu_imem_short_write_begin)) {
        accu_skip(result, SETUP << 1);
        return false;
    }
    return true;
}

__attribute__((cold, noinline, noclone)) static void run_case(struct accu_result *result, bool phase_test)
{
    struct imem_short_write_geometry g;
    if (phase_test) {
        phases->attempts = 0;
    } else {
        memset(&trace, 0, sizeof trace);
    }
    if (!prepare(result, &g))
        return;
    if (phase_test) {
        phases->g = g;
        for (unsigned i = 0; i < sizeof vi_registers / sizeof *vi_registers; ++i)
            phases->vi_before[i] = refresh_read(vi_registers[i]);
    } else {
        trace.g = g;
    }
    uint32_t failed = 0;
    for (unsigned n = 0; n < (phase_test ? PHASE_PAIRS : TRIALS); ++n)
        for (unsigned i = 0; i < ARMS; ++i) {
            const unsigned arm = i ^ (n & 1u);
            struct phase_run *const p = phase_test ? &phases->runs[n][arm] : NULL;
            struct trial *t;
            if (p) {
                memset(p, 0, sizeof *p);
                ++phases->attempts;
                t = &p->transfer;
            } else {
                t = &trace.trial[n][arm];
            }
            const bool done = measure_refresh(t, &g, p ? 1 : arm, p,
                                              n < PHASE_PAIRS / 2 ? 0 : RI_BANK, offsets[arm]);
            failed |= t->failed << (8 * arm);
            if (!done)
                goto finish;
        }
finish:
    if (phase_test) {
        if (phases->vi_before[0])
            failed |= 1u << 16;
        for (unsigned i = 0; i < sizeof vi_registers / sizeof *vi_registers; ++i) {
            phases->vi_after[i] = refresh_read(vi_registers[i]);
            if (phases->vi_after[i] != phases->vi_before[i])
                failed |= 1u << 16;
        }
    }
    accu_exact(result, failed, 0);
}

static void imem_short_write(struct accu_result *result)
{
    run_case(result, false);
}

static void imem_refresh(struct accu_result *result)
{
    run_case(result, true);
}

__attribute__((cold)) static void emit_trial(const struct trial *t, const char *tag,
        unsigned n, unsigned arm, struct text_chunk *chunk, rdp_text_line emit)
{
    emit(chunk, "ACCU64/1 %s %u %u %02x %03x %06x %03x %03x %03x %06x %u\n",
         tag, n, arm, t->failed, t->mailbox[0], t->mailbox[1], t->mailbox[2], t->mailbox[3],
         t->successor_status, t->successor_dram, !!t->short_busy.hi);
    static const uint8_t edges[] = {
        offsetof(struct trial, launch), offsetof(struct trial, busy),
        offsetof(struct trial, full), offsetof(struct trial, successor),
        offsetof(struct trial, visible), offsetof(struct trial, complete),
        offsetof(struct trial, drain), offsetof(struct trial, request),
        offsetof(struct trial, irq), offsetof(struct trial, short_busy),
    };
    for (unsigned i = 0; i < sizeof edges / sizeof *edges; ++i) {
        const struct bracket *e = (const void *)((const char *)t + edges[i]);
        emit(chunk, "ACCU64/1 %sEDGE %u %u %u %u %u\n", tag, n, arm, i, e->lo, e->hi);
    }
    for (unsigned i = 0; i < sizeof rows / sizeof *rows; ++i) {
        const struct sample *const s = &t->rows[i];
        if (s->ticks.hi)
            emit(chunk, "ACCU64/1 %sROW %u %u %u %u %u %03x %06x %04x %06x %03x %02x %08x %08x\n",
                 tag, n, arm, rows[i], s->ticks.lo, s->ticks.hi, s->status, s->dram[0], s->mem, s->dram[1],
                 s->end_status, s->mi, s->word[0], s->word[1]);
    }
    emit(chunk, "ACCU64/1 %sWORD %u %u %08x %08x %08x %08x %08x %08x %08x %08x %u\n",
         tag, n, arm, t->first_word[0], t->first_word[1], t->complete_word[0], t->complete_word[1],
         t->word[0], t->word[1], t->final_source[0], t->final_source[1], t->imem_ok);
    emit(chunk, "ACCU64/1 %sGUARD %u %u %08x %08x %08x %08x\n", tag, n, arm,
         t->guards[0], t->guards[1], t->guards[2], t->guards[3]);
    emit(chunk, "ACCU64/1 %sEND %u %u %03x %04x %06x %08x %08x %02x %02x %03x %03x %02x %02x\n",
         tag, n, arm, t->status, t->mem, t->dram, t->length[0], t->length[1], t->early_mi, t->drain_mi,
         t->irq_status, t->irq_pc, t->irq_mi, t->ack_mi);
    if (t->drain.hi && t->visible.hi && t->irq.hi)
        emit(chunk, "ACCU64/1 %sDELTA %u %u %+d %+d %+d %+d\n", tag, n, arm,
             (int32_t)(t->visible.lo - t->drain.hi), (int32_t)(t->visible.hi - t->drain.lo),
             (int32_t)(t->irq.lo - t->drain.hi), (int32_t)(t->irq.hi - t->drain.lo));
}

__attribute__((cold)) void accu_imem_short_write_emit(unsigned id, struct text_chunk *chunk, rdp_text_line emit)
{
    if (id == SP_IMEM_SHORT_WRITE_ID && trace.g.source) {
        emit(chunk, "ACCU64/1 IMEMSWENV %u %06x %06x %06x %04x\n", id,
             trace.g.source, trace.g.end, trace.g.destination, ISW_LOCAL);
        for (unsigned n = 0; n < TRIALS; ++n)
            for (unsigned arm = 0; arm < ARMS; ++arm)
                if (trace.trial[n][arm].launch.hi)
                    emit_trial(&trace.trial[n][arm], "IMEMSW", n, arm, chunk, emit);
    }
    if (id != SP_IMEM_REFRESH_ID || !phases->attempts)
        return;
    emit(chunk, "ACCU64/1 IMEMRFENV %u %06x %06x %06x %04x\n", id,
         phases->g.source, phases->g.end, phases->g.destination, ISW_LOCAL);
    for (unsigned i = 0; i < sizeof vi_registers / sizeof *vi_registers; ++i)
        emit(chunk, "ACCU64/1 IMEMRFVI %u %08x %08x\n", i, phases->vi_before[i], phases->vi_after[i]);
    for (unsigned visit = 0; visit < phases->attempts; ++visit) {
        const unsigned n = visit / ARMS, arm = (visit % ARMS) ^ (n & 1u);
        const struct phase_run *const p = &phases->runs[n][arm];
        emit(chunk, "ACCU64/1 IMEMRFPHASE %u %u %u %u %08x %08x %08x %u %u %u %u %u\n",
             n, arm, n >= PHASE_PAIRS / 2, offsets[arm], p->initial_ri, p->edge_ri,
             p->check_ri, p->edge.lo, p->edge.hi, p->check.lo, p->check.hi, p->origin);
        emit_trial(&p->transfer, "IMEMRF", n, arm, chunk, emit);
    }
}

void accu_imem_short_write_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

const struct accu_test_meta accu_meta_1045 = {
    .stack_bytes = ACCU_IMEM_REFRESH_TRACE_BYTES,
    .stack_init = accu_imem_refresh_set_storage
};

ACCU_TEST_TABLE(accu_imem_short_write_tests) = {
    ACCU_EXPANSION_TEST(SP_IMEM_SHORT_WRITE_ID, "rsp.imem-queue-dmem-write-8", imem_short_write, .emit = accu_imem_short_write_report, .flags = ACCU_TEST_QUIET),
    ACCU_EXPANSION_TEST(SP_IMEM_REFRESH_ID, "rsp.imem-queue-refresh-phase", imem_refresh, .emit = accu_imem_short_write_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1045),
    {0},
};

void accu_imem_short_write_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    accu_imem_short_write_emit(id, chunk, line);
}
