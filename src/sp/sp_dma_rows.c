#define producer accu_sp_dma_rows_producer
#define producer_end accu_sp_dma_rows_producer_end
#define offer_mem accu_sp_dma_rows_offer_mem
#define offer_dram accu_sp_dma_rows_offer_dram
#define offer_len accu_sp_dma_rows_offer_len
#define after_break accu_sp_dma_rows_after_break
#define PROBE_ID ACCU_SP_DMA_ROWS
#define PROBE_WORKSPACE sp_dma_rows
#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <stdint.h>

#include "../../tests/sp_dma_rows/layout.h"

enum {
    MAGIC = 0x53445231, VISITS = 4, SHAPES = 4, SAMPLERS = 2, QUEUE_MODES = 2,
    BYTES = 2048, WORDS = BYTES / 4, TARGET = 2, LIMIT = 5000000,
    SAMPLE_STEP = 64, CAUSE_OFFSET = 44,
    MI_SP = 1, IP2 = 0x400, BAD_SETUP = 1, BAD_IRQ_TIMEOUT = 2,
    BAD_DRAIN_TIMEOUT = 4, BAD_INITIAL_IP2 = 8,
    BAD_DELIVERY = 16, BAD_OWNER = 32, BAD_PAYLOAD = 64, BAD_TIMING = 128,
};
#define FIFO (SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)
#define GUARD UINT32_C(0x92d5bb07)

static volatile uint32_t *const sp = (void *)0xa4040000u, *const pc = (void *)0xa4080000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u, *const imem = (void *)0xa4001000u;
static volatile uint32_t *const mi = (void *)0xa4300008u;
static volatile uint32_t *const dpc = (void *)0xa410000cu;
static volatile uint32_t *const ai = (void *)0xa4500000u;
static volatile uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
extern const uint32_t producer[], producer_end[], offer_mem[], offer_dram[], offer_len[], after_break[];

static const uint32_t lengths[SHAPES] = {0x000ff000, 0x0001f038, 0x000031f8, 0x000007f8};
static const uint32_t tag[2] = {0xd0234567, 0xd089abcd};

struct dma_row_arena {
    uint32_t dest[2][WORDS], source[WORDS];
};
#define arena (*(struct dma_row_arena *)0x80221000u)

struct owner {
    uint32_t status, mem, dram, rd_len, wr_len;
};
struct read_stamp {
    uint32_t lo, value, hi;
};
struct status_edges {
    struct read_stamp last_idle, first_busy, first_full, last_busy, clear;
};
struct trial {
    uint32_t failed, release, cause_initial, retired_pc, mi_post, ack, polls, done;
    struct read_stamp ip2;
    struct status_edges edges;
    struct owner rsp[2], at_irq, terminal;
    uint32_t readback[2][2], dest_errors, imem_errors, local_errors;
};
_Static_assert(sizeof(struct trial) == 212, "Trial layout");

struct sp_dma_rows_report {
    uint32_t magic, version, ready, failed, tv, completed, source, destination[2],
             retired_pc, initial_sp, initial_dp, initial_ai, initial_ai_len, initial_pi,
             initial_si, lengths[SHAPES];
    struct trial trials[VISITS][SHAPES][SAMPLERS][QUEUE_MODES];
};
#define report (*(struct sp_dma_rows_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof report == 13648, "USB layout");

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t seed(unsigned side, unsigned index)
{
    return 0x371ec488u ^ (side << 24) ^ (index * 0x00010421u);
}

static struct owner owner_read(void)
{
    const uint32_t status = sp[4];
    return (struct owner){status, sp[0], sp[1], sp[2], sp[3]};
}

static void stage(unsigned shape, bool queued)
{
    for (unsigned side = 0; side < 2; ++side) {
        volatile uint32_t *const dst = UncachedAddr(arena.dest[side]);
        for (unsigned i = 0; i < WORDS; ++i)
            dst[i] = seed(side, i);
    }

    for (unsigned i = 0; i < producer_end - producer; ++i) {
        const uint32_t *const insn = producer + i;
        const bool offer = insn == offer_mem || insn == offer_dram || insn == offer_len;
        imem[ENTRY / 4 + i] = offer && !queued ? 0 : *insn;
    }
    imem[0xff0 / 4] = GUARD;
    dmem[2] = GUARD;
    for (unsigned i = 0; i < 2; ++i)
        dmem[i] = tag[i];
    dmem[IN_PRIMARY / 4] = report.source;
    dmem[IN_LENGTH / 4] = lengths[shape];
    dmem[IN_DESTINATION / 4] = report.destination[0];

    for (unsigned i = OUT_BEFORE / 4; i <= OUT_DONE / 4; ++i)
        dmem[i] = 0;

    *pc = ENTRY;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    sync_bus();
}

static void retain_status(struct status_edges *edges, struct read_stamp current)
{
    if (current.value & SP_STATUS_DMA_BUSY) {
        if (!edges->first_busy.hi)
            edges->first_busy = current;
        edges->last_busy = current;
        edges->clear.hi = 0;
    } else if (!edges->first_busy.hi) {
        edges->last_idle = current;
    } else if (!edges->clear.hi) {
        edges->clear = current;
    }

    if ((current.value & FIFO) == FIFO && !edges->first_full.hi)
        edges->first_full = current;
}

static bool wait_for_ip2(struct trial *t, uint32_t origin, bool poll_status)
{
    uint32_t last_lo = 0;
    for (unsigned slot = SAMPLE_STEP; slot < LIMIT; slot += SAMPLE_STEP) {
        while (TICKS_READ() - origin < slot) {}
        struct read_stamp status;
        if (poll_status) {
            status.lo = TICKS_READ() - origin;
            status.value = sp[4];
            status.hi = TICKS_READ() - origin;
        }
        /* Both observers read Cause on the same schedule. Allow time
         * for the optional STATUS read before sampling IP2. */
        while (TICKS_READ() - origin < slot + CAUSE_OFFSET) {}
        const uint32_t before = TICKS_READ() - origin;
        const uint32_t cause = C0_CAUSE();
        const uint32_t after = TICKS_READ() - origin;
        if (poll_status)
            retain_status(&t->edges, status);
        if (cause & IP2) {
            t->ip2 = (struct read_stamp){last_lo, cause, after};
            return true;
        }
        last_lo = before;
    }
    return false;
}

/* Follow the pattern row by row. The local cursor wraps within its bank while the
 * RDRAM cursor also advances over the programmed skip. */
static void verify_payload(struct trial *t, bool queued)
{
    for (unsigned side = 0; side < 2; ++side) {
        volatile const uint32_t *const dst = UncachedAddr(arena.dest[side]);
        for (unsigned i = 0; i < WORDS; ++i) {
            const uint32_t actual = dst[i];
            const bool target = i >= TARGET && i < TARGET + 2;
            if (target)
                t->readback[side][i - TARGET] = actual;
            if (!target || side || !queued)
                t->dest_errors += actual != seed(side, i);
        }
    }

    for (unsigned i = 0; i < WORDS; ++i)
        t->imem_errors += imem[i] != arena.source[i];
    for (unsigned i = 0; i < producer_end - producer; ++i) {
        const uint32_t *const insn = producer + i;
        const bool offer = insn == offer_mem || insn == offer_dram || insn == offer_len;
        t->local_errors += imem[ENTRY / 4 + i] != (offer && !queued ? 0 : *insn);
    }
    t->local_errors += imem[0xff0 / 4] != GUARD || dmem[2] != GUARD;
    for (unsigned i = 0; i < 2; ++i)
        t->local_errors += dmem[i] != tag[i];

    for (unsigned i = 0; i < 2; ++i) {
        const unsigned at = (OUT_BEFORE + i * 20) / 4;
        t->rsp[i] = (struct owner){dmem[at], dmem[at + 1], dmem[at + 2],
                                   dmem[at + 3], dmem[at + 4]};
    }
    t->polls = dmem[OUT_POLLS / 4];
    t->done = dmem[OUT_DONE / 4];
}

static void measure(struct trial *t, unsigned shape, bool poll_status, bool queued)
{
    stage(shape, queued);
    t->edges = (struct status_edges){0};
    t->cause_initial = C0_CAUSE();
    if (t->cause_initial & IP2) {
        t->failed = BAD_INITIAL_IP2;
        return;
    }

    const uint32_t origin = TICKS_READ();
    sp[4] = SP_WSTATUS_CLEAR_HALT;
    sync_bus();
    t->release = TICKS_READ() - origin;
    if (!wait_for_ip2(t, origin, poll_status)) {
        t->failed = BAD_IRQ_TIMEOUT;
        return;
    }

    t->mi_post = mi[0];
    t->at_irq = owner_read();
    t->retired_pc = *pc;
    const uint32_t drain_start = TICKS_READ();
    while (sp[4] & FIFO) {
        if (TICKS_READ() - drain_start >= LIMIT) {
            t->failed = BAD_DRAIN_TIMEOUT;
            return;
        }
    }
    t->terminal = owner_read();
    verify_payload(t, queued);
    sp[4] = SP_WSTATUS_CLEAR_INTR;
    sync_bus();
    t->ack = mi[0];
}

__attribute__((cold, noinline)) static unsigned score_trials(void)
{
    unsigned failed = 0;
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned p = 0; p < SAMPLERS; ++p)
            for (unsigned q = 0; q < QUEUE_MODES; ++q) {
                const struct trial *const many = &report.trials[v][0][p][q];
                const struct trial *const single = &report.trials[v][SHAPES - 1][p][q];
                const int32_t lo = many->ip2.lo > many->release ? many->ip2.lo - many->release : 0;
                const int32_t single_lo = single->ip2.lo > single->release ? single->ip2.lo - single->release : 0;
                const int32_t hi = many->ip2.hi;
                if (!accu_timing_overlaps(lo, hi, p ? 2380 : 2300, p ? 2700 : 2550) |
                    !accu_timing_overlaps(lo - (int32_t)single->ip2.hi, hi - single_lo, 1950, 2400))
                    failed |= BAD_TIMING;
                for (unsigned s = 0; s < SHAPES; ++s) {
                    const struct trial *const t = &report.trials[v][s][p][q];
                    if (!(t->release && t->release < t->ip2.hi && t->ip2.lo < t->ip2.hi) ||
                        !(t->ip2.value & IP2) || !(t->mi_post & MI_SP) || (t->ack & MI_SP) ||
                        t->retired_pc != report.retired_pc || (t->at_irq.status & (FIFO | 3)) != 3 ||
                        t->done != DONE_TAG || !!t->edges.first_busy.hi != !!p)
                        failed |= BAD_DELIVERY;
                    for (unsigned i = 0; i < 2; ++i) {
                        const struct owner *const owner = &t->rsp[i];
                        const uint32_t flags = i && q ? FIFO : SP_STATUS_DMA_BUSY;
                        if ((owner->status & FIFO) != flags || owner->mem < 0x1000 || owner->mem >= 0x1800 ||
                            owner->dram < report.source || owner->dram >= report.source + BYTES ||
                            ((owner->mem | owner->dram) & 7))
                            failed |= BAD_OWNER;
                    }
                    if ((t->terminal.status & FIFO) || t->terminal.mem != (q ? 8 : 0x1800) ||
                        t->terminal.dram != (q ? report.destination[0] + 8 : report.source + BYTES) ||
                        t->terminal.rd_len != 0xff8 || t->terminal.wr_len != 0xff8)
                        failed |= BAD_OWNER;
                    if (t->dest_errors || t->imem_errors || t->local_errors ||
                        (q && (t->readback[0][0] != tag[0] || t->readback[0][1] != tag[1])))
                        failed |= BAD_PAYLOAD;
                }
            }
    return failed;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    accu_probe_clear_buffers(&arena, sizeof arena);

    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 2;
    report.tv = get_tv_type();
    report.source = PhysicalAddr(arena.source);
    for (unsigned i = 0; i < 2; ++i)
        report.destination[i] = PhysicalAddr(arena.dest[i] + TARGET);
    report.retired_pc = ENTRY + (after_break - producer) * 4;
    memcpy(report.lengths, lengths, sizeof lengths);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const uint32_t saved_mask = mi[1];
    const bool quiet = accu_probe_quiet_ntsc_video();
    report.initial_sp = sp[4];
    report.initial_dp = *dpc;
    report.initial_ai = ai[3];
    report.initial_ai_len = ai[1];
    report.initial_pi = *pi;
    report.initial_si = *si;

    if (!quiet || (report.initial_sp & (SP_STATUS_HALTED | FIFO)) != SP_STATUS_HALTED ||
        report.initial_dp & 0x740 || report.initial_ai & 0x80000000u ||
        report.initial_ai_len || (report.initial_pi | report.initial_si) & 3 ||
        producer_end - producer >= (0xff0 - ENTRY) / 4 ||
        report.source != 0x222000 ||
        report.destination[0] + 0xff8 != report.source ||
        report.destination[1] + 0x7f8 != report.source) {
        report.failed = BAD_SETUP;
    } else {
        mi[1] = 0x555; /* Mask every RCP source, then enable only SP. */
        mi[1] = 2;
        for (unsigned i = 0; i < WORDS; ++i)
            arena.source[i] = 0x35394c89u + 0x0109750du * i;
        arena.source[0] = 0x10234567;
        arena.source[1] = 0x1089abcd;
        arena.source[0x7f8 / 4] = GUARD;
        data_cache_hit_writeback(arena.source, sizeof arena.source);

        for (unsigned visit = 0; visit < VISITS && !report.failed; ++visit) {
            const bool reverse = visit & 1;
            for (unsigned i = 0; i < SHAPES && !report.failed; ++i)
                for (unsigned j = 0; j < SAMPLERS && !report.failed; ++j)
                    for (unsigned k = 0; k < QUEUE_MODES && !report.failed; ++k) {
                        const unsigned shape = reverse ? SHAPES - 1 - i : i;
                        const unsigned sampler = j ^ (reverse ^ (visit >> 1));
                        const unsigned queued = k ^ reverse;
                        struct trial *const t = &report.trials[visit][shape][sampler][queued];
                        measure(t, shape, sampler, queued);
                        report.failed = t->failed;
                        if (!t->failed)
                            ++report.completed;
                    }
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
    sync_bus();

    if (!report.failed)
        report.failed = score_trials();
    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(PROBE_ID, &report, sizeof report);
    accu_exact_scored(result, report.failed, BAD_TIMING);
}

ACCU_TEST_TABLE(accu_sp_dma_rows_tests) = {
    {ACCU_SP_DMA_ROWS, "sp.dma-row-geometry", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
