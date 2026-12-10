#include "sp_dma_response_internal.h"
#include "sp_dma_break.h"
#include "memory_map.h"

#define BREAK_LATE(name) __attribute__((noinline, section(".text.accu64.after_scopes.final.1.sp_break." #name)))
#define BREAK_DATA __attribute__((section(".rodata.accu64.after_scopes.final.1.sp_break")))

enum {
    BREAK_MAGIC = 0x53444231,
};
enum { DMA_BREAK, DMA_STORE_BREAK, DRY_BREAK, PROGRAMS };
enum { STATUS, BUSY, MI, DATA, PC, FIRST_BROKE, FIRST_IRQ };
enum {
    PHASES = 6, SINGLE_TAPS = FIRST_BROKE, DELAYS = 10,
    PER_PHASE = SINGLE_TAPS * DELAYS + 2, PER_VISIT = PER_PHASE * PHASES * PROGRAMS,
    BREAK_OVERLAP_MISSING = 2048,
};

static const uint8_t delays[DELAYS] BREAK_DATA = {0, 4, 8, 12, 16, 24, 32, 48, 64, SP_BREAK_MAX_SLIDE};
static const uint32_t addresses[] BREAK_DATA = {
    [STATUS] = 0xa4040010, [BUSY] = 0xa4040018, [MI] = 0xa4300008,
    [DATA] = 0xa4000000 + RESPONSE_DESTINATION, [PC] = 0xa4080000,
    [FIRST_BROKE] = 0xa4040010, [FIRST_IRQ] = 0xa4300008,
};

struct break_plan { uint32_t address, phase, gap, mask; };
struct break_sample {
    uint32_t early, issue_lo, issue_hi, read_lo, read_hi, next, value, prior_lo, prior_hi;
};
struct break_row {
    uint32_t visit, program, observer, phase, gap, failed;
    struct break_sample sample;
    uint32_t settled_status, settled_busy, settled_pc, raw_mi, mem, dram, rd_len, wr_len;
    uint32_t data[2], marker, guard, ack_mi;
};
struct break_report {
    uint32_t magic, version, ready, completed, planned, failed, source, destination, offer_pc, break_pc[2];
    struct device_state before, after;
    struct break_row rows[VISITS * PER_VISIT];
};

#define report (*(struct break_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct break_plan) == 16 && sizeof(struct break_sample) == SP_BREAK_STAMP_BYTES &&
               offsetof(struct break_sample, value) == SP_BREAK_VALUE &&
               offsetof(struct break_sample, prior_hi) == SP_BREAK_PRIOR_HI &&
               sizeof(struct break_row) == 112 && offsetof(struct break_report, rows) == 124 &&
               sizeof report <= ACCU_probe_packet_BYTES, "BREAK scope wire and scratch layout");
ACCU_SCRATCH_CHECK(sp_dma_response_source, PRIME_SOURCE + 8 - SOURCE, 16);

extern const uint32_t sp_dma_break_rsp[], sp_dma_break_offer[], sp_dma_break_stop[], sp_dma_break_end[];
extern void accu_sp_dma_break_sample(struct break_sample *, const struct break_plan *);
extern void accu_sp_dma_response_dispatch(struct accu_result *result);

static BREAK_LATE(quiet) bool break_quiet(struct device_state d)
{
    return !d.vi_control && !d.h_start && d.v_start == 0x03ff0000 &&
           !d.ai_len && !(d.ai_status & 0xc0000000) && !(d.dpc & 0x742) &&
           !((d.pi | d.si) & 3) && !(d.mi & 1);
}

static BREAK_LATE(early) unsigned check_early(const struct break_row *r, uint32_t stop_pc)
{
    const uint32_t value = r->sample.value;
    const bool dry = r->program == DRY_BREAK;
    const bool late = r->gap == SP_BREAK_MAX_SLIDE;
    const unsigned halt = SP_STATUS_HALTED | SP_STATUS_BROKE;
    const unsigned intr = SP_STATUS_INTERRUPT_ON_BREAK;
    const unsigned busy = SP_STATUS_DMA_BUSY;
    const unsigned active = busy | SP_STATUS_DMA_FULL;
    switch (r->observer) {
    case STATUS:
    case FIRST_BROKE:
        if (!(value & intr) || (value & ~(intr | halt | active)) ||
            ((value & halt) && (value & halt) != halt) ||
            (dry && (value & active)) || (late && value != (intr | halt)))
            return BAD_STOP;
        return r->observer == FIRST_BROKE && !(value & halt) ? BAD_STOP : 0;
    case BUSY:
        return value > 1 || ((late || dry) && value) ? BAD_BUSY : 0;
    case FIRST_IRQ:
        return !(value & 1) ? BAD_IRQ : 0;
    case MI:
        return late && !(value & 1) ? BAD_IRQ : 0;
    case PC:
        /* The hardware can expose other aligned PC words during
           execution. Once settled, grade the actual continuation PC. */
        return (value & ~0xffcu) || (late && value != stop_pc) ? BAD_STOP : 0;
    default:
        return value == (dry ? GUARD : tag(0)) || (!dry && !late && value == GUARD) ? 0 : BAD_SAMPLE_DATA;
    }
}

static BREAK_LATE(arm) unsigned run_break_arm(struct break_row *r)
{
    const bool dry = r->program == DRY_BREAK;
    const bool marker = r->program == DMA_STORE_BREAK;
    const uint32_t break_pc = report.break_pc[marker];
    if (!prepare(dry ? 0 : 8))
        return BAD_SETUP;
    dmem[SP_BREAK_MARK_OFFSET / 4] = GUARD;
    imem[report.offer_pc / 4] = dry ? 0 : *sp_dma_break_offer;
    imem[report.break_pc[0] / 4] = marker ? 0xac0b0000u | SP_BREAK_MARK_OFFSET : *sp_dma_break_stop;
    sp[4] = SP_BREAK_CLEAR_SIGNALS;
    sync_bus();

    /* The release SW is 40 nominal CPU clocks after the zero-slide basis. */
    const struct break_plan plan = {
        addresses[r->observer], (r->phase + 2) % PHASES, r->gap,
        r->observer == FIRST_BROKE ? 3 : r->observer == FIRST_IRQ ? 1 : 0,
    };
    accu_sp_dma_break_sample(&r->sample, &plan);
    const uint32_t sampled = r->sample.read_hi;
    while (TICKS_READ() - sampled < FINISH_WAIT) {}

    r->settled_status = sp[4];
    r->settled_busy = sp[6];
    r->settled_pc = *pc;
    r->raw_mi = *mi;
    r->mem = sp[0];
    r->dram = sp[1];
    r->rd_len = sp[2];
    r->wr_len = sp[3];
    r->data[0] = dmem[RESPONSE_DESTINATION / 4];
    r->data[1] = dmem[RESPONSE_DESTINATION / 4 + 1];
    r->marker = dmem[SP_BREAK_MARK_OFFSET / 4];
    r->guard = (dmem[RESPONSE_DESTINATION / 4 - 1] != GUARD) |
               (dmem[RESPONSE_DESTINATION / 4 + 2] != GUARD) << 1;

    unsigned failed = check_early(r, break_pc + 4);
    const unsigned stopped = SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_INTERRUPT_ON_BREAK;
    if (r->settled_status != stopped || r->settled_busy || r->settled_pc != break_pc + 4)
        failed |= BAD_STOP;
    if (r->mem != (dry ? PRIME_LOCAL : RESPONSE_DESTINATION) + 8 ||
        r->dram != (dry ? PRIME_SOURCE : SOURCE) + 8 || r->rd_len != 0xff8 || r->wr_len != 0xff8)
        failed |= BAD_CURSOR;
    if (r->data[0] != (dry ? GUARD : tag(0)) || r->data[1] != (dry ? GUARD : tag(1)) ||
        r->marker != (marker ? SP_BREAK_MARK : GUARD) || r->guard)
        failed |= BAD_PAYLOAD;
    if (!(r->raw_mi & 1))
        failed |= BAD_IRQ;
    const struct break_sample *const s = &r->sample;
    if (s->issue_lo - s->early < 2 || s->issue_lo - s->early > 3 ||
        s->issue_hi - s->issue_lo >= 128 || s->read_lo - s->issue_hi >= 2048 ||
        s->read_hi - s->read_lo >= 512 || s->next - s->read_hi > 1)
        failed |= BAD_STAMP;

    sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    sync_bus();
    r->ack_mi = *mi;
    return failed | ((r->ack_mi & 1) ? BAD_IRQ : 0);
}

static BREAK_LATE(run) void sp_dma_break(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video()) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }

    memset(&report, 0, sizeof report);
    report.magic = BREAK_MAGIC;
    report.version = 1;
    report.planned = VISITS * PER_VISIT;
    report.source = SOURCE;
    report.destination = RESPONSE_DESTINATION;
    report.offer_pc = (sp_dma_break_offer - sp_dma_break_rsp) * 4;
    report.break_pc[0] = (sp_dma_break_stop - sp_dma_break_rsp) * 4;
    report.break_pc[1] = report.break_pc[0] + 4;
    report.before = device_state();
    if (!break_quiet(report.before)) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }

    uint32_t *const src = (void *)ACCU_SCRATCH(sp_dma_response_source);
    data_cache_hit_writeback_invalidate(src, ACCU_sp_dma_response_source_BYTES);
    volatile uint32_t *const bus = UncachedAddr(src);
    bus[0] = tag(0);
    bus[1] = tag(1);
    bus[(PRIME_SOURCE - SOURCE) / 4] = tag(PAYLOAD_WORDS);
    bus[(PRIME_SOURCE - SOURCE) / 4 + 1] = tag(PAYLOAD_WORDS + 1);
    for (unsigned i = 0; i < sp_dma_break_end - sp_dma_break_rsp; ++i)
        imem[i] = sp_dma_break_rsp[i];
    sync_bus();

    unsigned overlap[VISITS] = {0};
    for (unsigned i = 0; i < report.planned; ++i) {
        const unsigned arm = i < PER_VISIT ? i : VISITS * PER_VISIT - 1 - i;
        const unsigned point = arm / PHASES % PER_PHASE;
        struct break_row *const r = &report.rows[i];
        r->visit = i / PER_VISIT;
        r->program = arm / (PHASES * PER_PHASE);
        r->phase = arm % PHASES;
        r->observer = point < SINGLE_TAPS * DELAYS ? point % SINGLE_TAPS : point - SINGLE_TAPS * DELAYS + FIRST_BROKE;
        r->gap = point < SINGLE_TAPS * DELAYS ? delays[point / SINGLE_TAPS] : 0;
        r->failed = run_break_arm(r);
        if (r->program != DRY_BREAK && (r->observer == STATUS || r->observer == FIRST_BROKE) &&
            (r->sample.value & 7) == 7)
            overlap[r->visit] |= 1u << r->program;
        report.failed |= r->failed;
        ++report.completed;
        if (r->failed & BAD_SETUP)
            break;
    }

    if (report.completed == report.planned)
        for (unsigned i = 0; i < VISITS; ++i)
            if (overlap[i] != ((1u << DMA_BREAK) | (1u << DMA_STORE_BREAK)))
                report.failed |= BREAK_OVERLAP_MISSING;
    report.after = device_state();
    if (!break_quiet(report.after))
        report.failed |= BAD_SETUP;
    report.ready = 1;
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(ACCU_SP_DMA_RESPONSE, &report, sizeof report);
    accu_exact(result, report.failed, 0);
}

BREAK_LATE(dispatch) void accu_sp_dma_break_dispatch(struct accu_result *result)
{
    if (accu_memory_map_argument() == RESPONSE_BREAK_SCOPE)
        sp_dma_break(result);
    else
        accu_sp_dma_response_dispatch(result);
}
