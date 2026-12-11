/* Keep the extra device snapshots from outlining a helper before the
 * qualified #1508 instruction bodies in the overlay. */
struct device_state;
__attribute__((always_inline)) static inline struct device_state device_state(void);

#include "sp_dma_response_internal.h"
#include "sp_dma_break.h"
#include "memory_map.h"

#define BREAK_LATE(name) __attribute__((noinline, section(".text.accu64.after_scopes.final.1.sp_break." #name)))
#define BREAK_DATA __attribute__((section(".rodata.accu64.after_scopes.final.1.sp_break")))

enum {
    BREAK_MAGIC = 0x53444231, BREAK_COMPACT_MAGIC = 0x53444233,
};
enum { DMA_BREAK, DMA_STORE_BREAK, DRY_BREAK, PROGRAMS };
enum { STATUS, BUSY, MI, DATA, PC, FIRST_BROKE, FIRST_IRQ };
enum {
    PHASES = 6, SINGLE_TAPS = FIRST_BROKE, DELAYS = 10, COMPACT_DELAYS = 3,
    PER_PHASE = SINGLE_TAPS * DELAYS + 2, PER_VISIT = PER_PHASE * PHASES * PROGRAMS,
    BREAK_OVERLAP_MISSING = 2048,
};

static const uint8_t delays[DELAYS] BREAK_DATA = {0, 4, 8, 12, 16, 24, 32, 48, 64, SP_BREAK_MAX_SLIDE};
static const uint8_t compact_delays[COMPACT_DELAYS] BREAK_DATA = {16, 32, 48};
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
struct break_header {
    uint32_t magic, version, ready, completed, planned, failed, source, destination, offer_pc, break_pc[2];
    struct device_state before, after;
};
struct break_report {
    struct break_header head;
    struct break_row rows[VISITS * PER_VISIT];
};

#define report (*(struct break_report *)ACCU_SCRATCH(probe_packet))
#define break_head (*(struct break_header *)ACCU_SCRATCH(probe_packet))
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
        /* A late CPU read can still see BUSY after BREAK. The separate
         * settled checkpoint requires both DMA latches to be clear. */
        if (!(value & intr) || (value & ~(intr | halt | active)) ||
            ((value & halt) && (value & halt) != halt) ||
            (dry && (value & active)) || (late && (value & ~busy) != (intr | halt)))
            return BAD_STOP;
        return r->observer == FIRST_BROKE && !(value & halt) ? BAD_STOP : 0;
    case BUSY:
        return value > 1 || (dry && value) ? BAD_BUSY : 0;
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
    const uint32_t break_pc = break_head.break_pc[marker];
    if (!prepare(dry ? 0 : 8))
        return BAD_SETUP;
    dmem[SP_BREAK_MARK_OFFSET / 4] = GUARD;
    imem[break_head.offer_pc / 4] = dry ? 0 : *sp_dma_break_offer;
    imem[break_head.break_pc[0] / 4] = marker ? 0xac0b0000u | SP_BREAK_MARK_OFFSET : *sp_dma_break_stop;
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

__attribute__((always_inline)) static inline void load_break_program(void)
{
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
}

static BREAK_LATE(run) void sp_dma_break(struct accu_result *result, bool compact)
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

    const unsigned cuts = compact ? COMPACT_DELAYS : SINGLE_TAPS * DELAYS;
    const unsigned points = cuts + 2;
    const unsigned per_visit = points * PHASES * PROGRAMS;
    const size_t bytes = offsetof(struct break_report, rows) + VISITS * per_visit * sizeof(struct break_row);
    memset(&report, 0, bytes);
    break_head.magic = compact ? BREAK_COMPACT_MAGIC : BREAK_MAGIC;
    break_head.version = compact ? 3 : 1;
    break_head.planned = VISITS * per_visit;
    break_head.source = SOURCE;
    break_head.destination = RESPONSE_DESTINATION;
    break_head.offer_pc = (sp_dma_break_offer - sp_dma_break_rsp) * 4;
    break_head.break_pc[0] = (sp_dma_break_stop - sp_dma_break_rsp) * 4;
    break_head.break_pc[1] = break_head.break_pc[0] + 4;
    break_head.before = device_state();
    if (!break_quiet(break_head.before)) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }

    load_break_program();

    unsigned overlap[VISITS] = {0};
    for (unsigned i = 0; i < break_head.planned; ++i) {
        const unsigned arm = i < per_visit ? i : VISITS * per_visit - 1 - i;
        const unsigned point = arm / PHASES % points;
        struct break_row *const r = &report.rows[i];
        r->visit = i / per_visit;
        r->program = arm / (PHASES * points);
        r->phase = arm % PHASES;
        if (point >= cuts) {
            r->observer = FIRST_BROKE + point - cuts;
        } else if (compact) {
            r->observer = STATUS;
            r->gap = compact_delays[point];
        } else {
            r->observer = point % SINGLE_TAPS;
            r->gap = delays[point / SINGLE_TAPS];
        }
        r->failed = run_break_arm(r);
        if (r->program != DRY_BREAK && (r->observer == STATUS || r->observer == FIRST_BROKE) &&
            (r->sample.value & 7) == 7)
            overlap[r->visit] |= 1u << r->program;
        break_head.failed |= r->failed;
        ++break_head.completed;
        if (r->failed & BAD_SETUP)
            break;
    }

    if (break_head.completed == break_head.planned)
        for (unsigned i = 0; i < VISITS; ++i)
            if (overlap[i] != ((1u << DMA_BREAK) | (1u << DMA_STORE_BREAK)))
                break_head.failed |= BREAK_OVERLAP_MISSING;
    break_head.after = device_state();
    if (!break_quiet(break_head.after))
        break_head.failed |= BAD_SETUP;
    break_head.ready = 1;
    data_cache_hit_writeback(&report, bytes);
    accu_probe_capture(compact ? ACCU_SP_DMA_SHORT_BREAK : ACCU_SP_DMA_RESPONSE, &report, bytes);
    accu_exact(result, break_head.failed, 0);
}

BREAK_LATE(compact) void accu_sp_dma_break_compact(struct accu_result *result)
{
    sp_dma_break(result, true);
}

BREAK_LATE(dispatch) void accu_sp_dma_break_dispatch(struct accu_result *result)
{
    if (accu_memory_map_argument() == RESPONSE_BREAK_SCOPE)
        sp_dma_break(result, false);
    else
        accu_sp_dma_response_dispatch(result);
}

#define WIDTH_LATE(name) __attribute__((noinline, section(".text.accu64.after_scopes.final.2.sp_break_width." #name)))

/* Dense at the first BROKE and raw MI transitions. The distant anchors
 * use the same sampler and terminal checks as the original scope. */
enum {
    WIDTH_GROUPS = 4, WIDTH_CUTS = 23, WIDTH_POINTS = WIDTH_CUTS * 2 + 2,
    WIDTH_ROWS = 2 * PHASES * WIDTH_POINTS,
    WIDTH_BEFORE = 0, WIDTH_AFTER = 1, VI_WIDTH = 2, VI_BEAM = 4, VI_WORDS = 14,
};
struct width_group {
    uint32_t width, visit, completed, failed;
    uint32_t vi[2][VI_WORDS];
};
struct break_width_capture {
    struct break_header head;
    struct width_group groups[WIDTH_GROUPS];
    struct break_row rows[WIDTH_GROUPS * WIDTH_ROWS];
};
#define width_report (*(struct break_width_capture *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct width_group) == 128 && offsetof(struct break_width_capture, rows) == 636 &&
               sizeof width_report <= ACCU_probe_packet_BYTES, "BREAK width wire and scratch layout");

static WIDTH_LATE(group) void break_width_group(unsigned group)
{
    struct width_group *const state = &width_report.groups[group];
    state->visit = group / 2;
    state->width = group == 1 || group == 2 ? 320 : 0;
    vi[VI_WIDTH] = state->width;
    sync_bus();
    for (unsigned i = 0; i < VI_WORDS; ++i)
        state->vi[WIDTH_BEFORE][i] = vi[i];

    unsigned overlap = 0;
    for (unsigned i = 0; i < WIDTH_ROWS; ++i) {
        const unsigned arm = state->visit ? WIDTH_ROWS - 1 - i : i;
        const unsigned point = arm / PHASES % WIDTH_POINTS;
        struct break_row *const r = &width_report.rows[group * WIDTH_ROWS + i];
        r->visit = state->visit;
        r->program = arm / (PHASES * WIDTH_POINTS);
        r->phase = arm % PHASES;
        if (point >= WIDTH_CUTS * 2) {
            r->observer = point == WIDTH_CUTS * 2 ? FIRST_BROKE : FIRST_IRQ;
        } else {
            static const uint8_t cuts[WIDTH_CUTS]
                __attribute__((section(".rodata.accu64.after_scopes.final.2.sp_break_width"))) = {
                    0, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25,
                    32, 40, 48, SP_BREAK_MAX_SLIDE,
                };
            r->observer = point & 1 ? MI : STATUS;
            r->gap = cuts[point / 2];
        }
        r->failed = run_break_arm(r);
        if ((r->observer == STATUS || r->observer == FIRST_BROKE) && (r->sample.value & 7) == 7)
            overlap |= 1u << r->program;
        state->failed |= r->failed;
        ++state->completed;
        if (r->failed & BAD_SETUP)
            break;
    }
    for (unsigned i = 0; i < VI_WORDS; ++i) {
        state->vi[WIDTH_AFTER][i] = vi[i];
        if ((i != VI_BEAM && state->vi[WIDTH_AFTER][i] != state->vi[WIDTH_BEFORE][i]) ||
            (i != VI_WIDTH && i != VI_BEAM && state->vi[WIDTH_BEFORE][i] != width_report.groups[0].vi[WIDTH_BEFORE][i]))
            state->failed |= BAD_SETUP;
    }
    if (state->vi[WIDTH_BEFORE][VI_WIDTH] != state->width || !break_quiet(device_state()))
        state->failed |= BAD_SETUP;
    if (state->completed == WIDTH_ROWS && overlap != ((1u << DMA_BREAK) | (1u << DMA_STORE_BREAK)))
        state->failed |= BREAK_OVERLAP_MISSING;
    break_head.completed += state->completed;
    break_head.failed |= state->failed;
}

static WIDTH_LATE(run) void sp_dma_break_width(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    vi[0] = 0;
    vi[VI_WIDTH] = 320;
    if (!accu_probe_quiet_ntsc_video()) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    /* Keep scanout stopped in both arms. The WIDTH write is the only
       VI programming that changes between the measured groups. */
    vi[1] = 0;
    sync_bus();
    memset(&width_report, 0, sizeof width_report);
    break_head.magic = 0x53444232; /* SDB2 */
    break_head.version = 2;
    break_head.planned = WIDTH_GROUPS * WIDTH_ROWS;
    break_head.source = SOURCE;
    break_head.destination = RESPONSE_DESTINATION;
    break_head.offer_pc = (sp_dma_break_offer - sp_dma_break_rsp) * 4;
    break_head.break_pc[0] = (sp_dma_break_stop - sp_dma_break_rsp) * 4;
    break_head.break_pc[1] = break_head.break_pc[0] + 4;
    break_head.before = device_state();
    if (!break_quiet(break_head.before)) {
        break_head.failed = BAD_SETUP;
    } else {
        load_break_program();
        for (unsigned group = 0; group < WIDTH_GROUPS; ++group) {
            break_width_group(group);
            if (break_head.failed & BAD_SETUP)
                break;
        }
    }
    break_head.after = device_state();
    break_head.ready = 1;
    data_cache_hit_writeback(&width_report, sizeof width_report);
    accu_probe_capture(ACCU_SP_DMA_RESPONSE, &width_report, sizeof width_report);
    accu_exact(result, break_head.failed, 0);
}

WIDTH_LATE(dispatch) void accu_sp_dma_break_width_dispatch(struct accu_result *result)
{
    if (accu_memory_map_argument() == RESPONSE_BREAK_WIDTH_SCOPE)
        sp_dma_break_width(result);
    else
        accu_sp_dma_break_dispatch(result);
}
