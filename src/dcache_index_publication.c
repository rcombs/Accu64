#include "cache_victim.h"
#include "dcache_index_spacing.h"
#include "dcache_index.h"
#include "memory_map.h"
#include "probe_devices.h"
#include "rdp_startup.h"
#include "rdp_vi.h"

#include <libdragon.h>
#include <string.h>

#define INDEX_SPACING_FIXTURE_ATTR __attribute__((section(".text.accu64.after_timing.index_publication_fixture")))
#include "dcache_index_spacing_fixture.inc"
#undef INDEX_SPACING_FIXTURE_ATTR

#define PUBLICATION_CODE __attribute__((noinline, section(".text.accu64.after_timing.index_publication")))
enum publication_mode { PUB_DRY, PUB_DMA, PUB_BEFORE, PUB_AFTER };
enum {
    PUB_BLANK, PUB_VISIBLE, PUB_H_SHIFT, PUB_VIDEO_MODES,
    PUB_H_DELTA = 32, PUB_GAP = 4, PUB_FIRST = INDEX_SPACING_LINES - 4, PUB_EARLY = 94, PUB_LATE = 152,
    PUB_SP_HALTED = SP_STATUS_HALTED | SP_STATUS_BROKE,
    PUB_SP_LOW = PUB_SP_HALTED | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL,
    PUB_SIGNALS = SP_STATUS_SIG0 | SP_STATUS_SIG1, PUB_MI_SP = 1,
    BAD_PUBLICATION = 0x400, BAD_SP_CLOCK = 0x800,
};
#define PUB_MAGIC UINT32_C(0x49585031)
#define PUB_SENTINEL UINT32_C(0x6485f0e3)
__attribute__((section(".rodata.accu64.after_timing.index_publication_delays")))
static const unsigned publication_delays[] = {PUB_EARLY, 114, 121, 124, 128, 132, 137, PUB_LATE};
enum {
    PUB_DELAYS = sizeof publication_delays / sizeof *publication_delays,
    PUB_BODY_ROWS = PHASES * PUB_DELAYS * 2 * VARIANTS,
    PUB_CLOCK_ROWS = 2 * PUB_DELAYS,
    PUB_MODE_ROWS = PUB_BODY_ROWS + PUB_CLOCK_ROWS,
    PUB_ROWS = VISITS * PUB_VIDEO_MODES * PUB_MODE_ROWS,
};

struct publication_timing {
    struct timing cpu;
    uint32_t release_lo, release_hi, clock, last_clear, first_set, cause;
};
struct publication_row {
    uint32_t sequence, errors, visit, video, delay, mode, dirty;
    int32_t offset;
    struct publication_timing timing;
    struct devices before, after;
    uint32_t origin, tag, sp_before[3], sp_after[3], terminal_pc, mi_ack, word[2], local_guard[2];
};
struct publication_report {
    uint32_t magic, version, count, failures, target, distinct, code, origin, source, loops, shift_dots;
    struct publication_row row[PUB_ROWS];
};

_Static_assert(offsetof(struct publication_timing, release_lo) == IX_PUB_RELEASE_LO &&
               offsetof(struct publication_timing, cause) == IX_PUB_CAUSE &&
               sizeof(struct publication_row) == 240 &&
               offsetof(struct publication_report, row) == 44 &&
               sizeof(struct publication_report) <= ACCU_probe_packet_BYTES, "Publication packet and timing ABI");
_Static_assert(INDEX_PUBLICATION_HOOK_OFFSET + INDEX_PUBLICATION_HOOK_BYTES + ACCU_index_spacing_runner_OFFSET <=
                   ACCU_dcache_index_sample_OFFSET &&
               RUNNER_I_INDEX + INDEX_PUBLICATION_HOOK_OFFSET + INDEX_PUBLICATION_HOOK_BYTES <= BODY_I_INDEX,
               "Publication hook fits disjoint warmed I-cache indices");

extern const uint32_t accu_index_publication_warm_limit[], accu_index_publication_branch[];
extern const uint32_t accu_index_publication_epoch[];
extern const uint32_t accu_index_publication_hook[], accu_index_publication_hook_end[];
extern const uint32_t accu_index_publication_resume[];
extern const uint32_t accu_index_publication_rsp[], accu_index_publication_rsp_offer[], accu_index_publication_rsp_end[];

static volatile uint32_t *const publication_sp = (void *)0xa4040000u;
static volatile uint32_t *const publication_pc = (void *)0xa4080000u;
static volatile uint32_t *const publication_imem = (void *)0xa4001000u;
static volatile uint32_t *const publication_dmem = (void *)0xa4000000u;
static volatile uint32_t *const publication_mask = (void *)0xa430000cu;

PUBLICATION_CODE static void install_publication_runner(void)
{
    uint32_t *const code = (void *)ACCU_SCRATCH(index_spacing_runner);
    const size_t bytes = INDEX_PUBLICATION_HOOK_OFFSET + INDEX_PUBLICATION_HOOK_BYTES;
    data_cache_hit_writeback_invalidate(code, bytes);
    volatile uint32_t *const runner = UncachedAddr(code);
    volatile uint32_t *const hook = runner + INDEX_PUBLICATION_HOOK_OFFSET / 4;
    for (unsigned i = 0; i < INDEX_SPACING_RUNNER_BYTES / 4; ++i)
        runner[i] = accu_index_spacing_fourth_runner[i];
    for (unsigned i = 0; i < accu_index_publication_hook_end - accu_index_publication_hook; ++i)
        hook[i] = accu_index_publication_hook[i];

    const unsigned warm = accu_index_publication_warm_limit - accu_index_spacing_fourth_runner;
    runner[warm] = (runner[warm] & 0xffff0000u) | (bytes - INDEX_SPACING_I_LINE);
    const unsigned branch = accu_index_publication_branch - accu_index_spacing_fourth_runner;
    const uint32_t hook_address = (uint32_t)(uintptr_t)(code + INDEX_PUBLICATION_HOOK_OFFSET / 4);
    const uint32_t epoch_address = (uint32_t)(uintptr_t)(code +
        (accu_index_publication_epoch - accu_index_spacing_fourth_runner));
    runner[branch] = 0x08000000u | ((hook_address >> 2) & 0x03ffffffu);
    hook[accu_index_publication_resume - accu_index_publication_hook] =
        0x08000000u | ((epoch_address >> 2) & 0x03ffffffu);
    barrier();
    inst_cache_hit_invalidate(code, bytes);
}

PUBLICATION_CODE static bool publication_quiet(struct devices d, uint32_t horizontal)
{
    if (d.horizontal != horizontal)
        return false;
    d.horizontal = H_VISIBLE;
    return quiet(d, true);
}

static uint32_t publication_horizontal(unsigned video)
{
    return video == PUB_BLANK ? 0 : H_VISIBLE + (video == PUB_H_SHIFT ? PUB_H_DELTA * 0x10001u : 0);
}

static void stage_publication_rsp(volatile struct publication_row *r, uint32_t source)
{
    volatile uint32_t *const conf = publication_dmem + RSP_STARTUP_INPUT / 4;
    volatile uint32_t *const payload = publication_dmem + RSP_STARTUP_DATA / 4;
    publication_sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                        SP_WSTATUS_CLEAR_INTR_BREAK | SP_WSTATUS_CLEAR_SSTEP |
                        SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1;
    *publication_pc = RSP_STARTUP_IMEM;
    conf[0] = source;
    conf[1] = r->delay;
    conf[2] = SP_WSTATUS_SET_SIG0 | (r->mode == PUB_BEFORE ? SP_WSTATUS_SET_INTR : 0);
    conf[3] = SP_WSTATUS_SET_SIG1 | (r->mode == PUB_AFTER ? SP_WSTATUS_SET_INTR : 0);
    payload[-1] = PUB_SENTINEL;
    payload[0] = PUB_SENTINEL;
    payload[1] = ~PUB_SENTINEL;
    payload[2] = ~PUB_SENTINEL;
    const unsigned offer = accu_index_publication_rsp_offer - accu_index_publication_rsp;
    publication_imem[RSP_STARTUP_IMEM / 4 + offer] =
        r->mode == PUB_DMA ? *accu_index_publication_rsp_offer : 0;
    barrier();
    for (unsigned i = 0; i < 3; ++i)
        r->sp_before[i] = publication_sp[i];
}

PUBLICATION_CODE static uint32_t finish_publication_rsp(volatile struct publication_row *r, uint32_t source)
{
    const bool clock = r->timing.clock;
    const bool dma = r->mode == PUB_DMA;
    const uint32_t start = TICKS_READ();
    do {
        if ((publication_sp[4] & PUB_SP_LOW) == PUB_SP_HALTED)
            break;
        if (TICKS_READ() - start > TICKS_FROM_MS(20))
            return BAD_PUBLICATION;
    } while (true);
    r->after = devices();
    r->terminal_pc = *publication_pc;
    for (unsigned i = 0; i < 3; ++i)
        r->sp_after[i] = publication_sp[i];
    volatile const uint32_t *const payload = publication_dmem + RSP_STARTUP_DATA / 4;
    r->word[0] = payload[0];
    r->word[1] = payload[1];
    r->local_guard[0] = payload[-1];
    r->local_guard[1] = payload[2];
    publication_sp[4] = SP_WSTATUS_CLEAR_INTR;
    *publication_mask = 0x595;
    barrier();
    r->mi_ack = reg(0xa4300008);
    const uint32_t end_pc = RSP_STARTUP_IMEM + 4 * (accu_index_publication_rsp_end - accu_index_publication_rsp);
    const uint32_t old = INDEX_SPACING_INITIAL | PUB_FIRST, new = INDEX_SPACING_DIRTY | PUB_FIRST;
    if ((r->after.sp & (PUB_SP_LOW | PUB_SIGNALS)) != (PUB_SP_HALTED | PUB_SIGNALS) ||
        r->terminal_pc != end_pc || !!(r->after.mi & PUB_MI_SP) != clock || (r->mi_ack & PUB_MI_SP) ||
        r->local_guard[0] != PUB_SENTINEL || r->local_guard[1] != ~PUB_SENTINEL)
        return BAD_PUBLICATION;
    if (dma) {
        const bool endpoint = (r->delay != PUB_EARLY || r->word[0] == old) &&
                              (r->delay != PUB_LATE || r->word[0] == new);
        return endpoint && (r->word[0] == old || r->word[0] == new) && r->word[1] == neighbor(PUB_FIRST, 1) &&
               r->sp_after[0] == RSP_STARTUP_DATA + 8 && r->sp_after[1] == source + 8 &&
               r->sp_after[2] == 0xff8 ? 0 : BAD_PUBLICATION;
    }
    return r->word[0] == PUB_SENTINEL && r->word[1] == ~PUB_SENTINEL &&
           r->sp_after[0] == r->sp_before[0] && r->sp_after[1] == r->sp_before[1] &&
           r->sp_after[2] == r->sp_before[2] ? 0 : BAD_PUBLICATION;
}

PUBLICATION_CODE static uint32_t measure_publication(volatile struct publication_row *r, uint32_t source)
{
    const uint32_t horizontal = publication_horizontal(r->video);
    const bool clock = r->mode >= PUB_BEFORE;
    volatile uint32_t *const ram = UncachedAddr(accu_dcache_scratch);
    prepare_data(4, true);
    ram[DATA_WORD + (INDEX_SPACING_LINES - 1) * LINE_WORDS] = INDEX_SPACING_DIRTY | (INDEX_SPACING_LINES - 1);
    barrier();
    const uint32_t *const entry = prepare_code(PUB_GAP);
    stage_publication_rsp(r, source);
    r->before = devices();
    if (!publication_quiet(r->before, horizontal) || reg(0xa430000cu) != MI_VI)
        return BAD_DEVICE;
    r->origin = vi[1];
    r->timing.clock = clock;
    spacing_runner *const run = (void *)ACCU_SCRATCH(index_spacing_runner);
    uint32_t saved_tag, tag;
    __asm__ volatile("mfc0 %0,$28" : "=r"(saved_tag));
    const unsigned result = run(accu_dcache_scratch + DATA_WORD, &r->timing.cpu, entry,
                                4 | (r->dirty ? INDEX_SPACING_DIRTY_FLAG : 0));
    __asm__ volatile("mfc0 %0,$28" : "=r"(tag));
    __asm__ volatile("mtc0 %0,$28; nop; nop; nop" :: "r"(saved_tag) : "memory");
    r->tag = tag;
    if (result)
        return BAD_EDGE;

    uint32_t failed = finish_publication_rsp(r, source);
    struct devices quiet_after = r->after;
    quiet_after.mi = r->mi_ack;
    if (!publication_quiet(quiet_after, horizontal))
        failed |= BAD_DEVICE;
    volatile const struct timing *const t = &r->timing.cpu;
    const uint32_t edge_width = t->edge_after - t->edge_before;
    const uint32_t release_age = r->timing.release_lo - t->edge_after;
    if (!edge_width || edge_width > 10 || release_age > 16 ||
        r->timing.release_hi - r->timing.release_lo > 64)
        failed |= BAD_COUNTS;
    const uint32_t fourth = PhysicalAddr(accu_dcache_scratch + DATA_WORD +
                           (INDEX_SPACING_LINES - 1) * LINE_WORDS);
    const uint32_t expected = ((fourth & 0x1ffff000u) >> 4) | 0xc0u;
    if (t->prime_errors || (tag & 0xffffffc0u) != expected || ram[BEFORE] != GUARD_TAG ||
        ram[AFTER] != ~GUARD_TAG || ram[DISTINCT_WORD] != DISTINCT_TAG)
        failed |= BAD_DATA;
    if (clock) {
        if (!(r->timing.cause & INDEX_SPACING_CAUSE_IP2) ||
            r->timing.first_set - r->timing.release_lo > 1600 ||
            r->timing.first_set - r->timing.last_clear > 20 ||
            ram[DATA_WORD + PUB_FIRST * LINE_WORDS] != (INDEX_SPACING_INITIAL | PUB_FIRST))
            failed |= BAD_SP_CLOCK;
        /* Clock visits leave the original primed lines resident. */
        data_cache_hit_writeback_invalidate(accu_dcache_scratch + DATA_WORD, (INDEX_SPACING_LINES + 1) * INDEX_SPACING_LINE_BYTES);
    } else {
        if (!(r->after.mi & MI_VI) || (t->line_after_order & 0x3fe) != INDEX_SPACING_BEAM ||
            (t->line_end & 0x3fe) != INDEX_SPACING_BEAM)
            failed |= BAD_VIDEO;
        const uint32_t epoch = t->edge_after + r->offset;
        const uint32_t issue_age = t->issue_begin - epoch;
        if (!ordered_counts(t) || issue_age < 326 || issue_age > 329)
            failed |= BAD_ISSUE_PHASE;
        if (t->order_begin - epoch < 838 || t->order_begin - epoch > 844)
            failed |= BAD_ORDER_PHASE;
        if (t->writeback_errors || t->invalid_errors || t->value)
            failed |= BAD_DATA;
    }
    for (unsigned i = 0; i <= INDEX_SPACING_LINES; ++i)
        for (unsigned w = 1; w < LINE_WORDS; ++w)
            if (ram[DATA_WORD + i * LINE_WORDS + w] != neighbor(i, w))
                failed |= BAD_DATA;
    return failed;
}

PUBLICATION_CODE void accu_index_publication(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, 1);
        return;
    }
    if (!accu_cache_probe_claim_vi_irq(result) || !accu_probe_claim_sp_video(result))
        return;
    const unsigned words = accu_index_publication_rsp_end - accu_index_publication_rsp;
    if (!accu_rsp_dma_work_prepare(accu_index_publication_rsp, words)) {
        accu_exact(result, BAD_DEVICE, 0);
        return;
    }
    install_publication_runner();
    struct publication_report *const packet = (void *)ACCU_SCRATCH(probe_packet);
    accu_probe_clear_buffers(packet, sizeof *packet);
    volatile struct publication_report *const p = UncachedAddr(packet);
    p->magic = PUB_MAGIC;
    p->version = 1;
    p->target = PhysicalAddr(accu_dcache_scratch + DATA_WORD);
    p->distinct = PhysicalAddr(accu_dcache_scratch + DISTINCT_WORD);
    p->code = PhysicalAddr(accu_dcache_scratch + CODE_WORD);
    p->origin = PhysicalAddr(SCANOUT);
    p->source = p->target + PUB_FIRST * INDEX_SPACING_LINE_BYTES;
    p->loops = PUB_DELAYS;
    p->shift_dots = PUB_H_DELTA;
    data_cache_hit_writeback_invalidate(SCANOUT, sizeof SCANOUT);
    volatile uint16_t *const pixels = UncachedAddr(SCANOUT);
    for (unsigned i = 0; i < sizeof SCANOUT / sizeof *pixels; ++i)
        pixels[i] = 0x296b;
    barrier();
    volatile uint32_t *const runner = UncachedAddr(ACCU_SCRATCH(index_spacing_runner));
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned display = 0; display < PUB_VIDEO_MODES; ++display) {
            const unsigned video = visit ? PUB_VIDEO_MODES - 1 - display : display;
            if (!setup_video(video != PUB_BLANK, 0)) {
                p->failures |= BAD_VIDEO;
                goto done;
            }
            vi[9] = publication_horizontal(video);
            barrier();
            for (unsigned i = 0; i < PUB_MODE_ROWS; ++i) {
                const unsigned arm = visit ? PUB_MODE_ROWS - 1 - i : i;
                const bool clock = arm >= PUB_BODY_ROWS;
                const unsigned cell = clock ? arm - PUB_BODY_ROWS : arm;
                volatile struct publication_row *const r = &p->row[p->count];
                r->sequence = ++p->count;
                r->visit = visit;
                r->video = video;
                r->mode = clock ? PUB_BEFORE + cell % 2 : cell % 2;
                r->dirty = clock ? 0 : cell / 2 % VARIANTS;
                r->offset = clock ? 0 : ((int)(cell / (4 * PUB_DELAYS)) - (PHASES / 2)) * PHASE_STEP;
                r->delay = publication_delays[clock ? cell / 2 : cell / 4 % PUB_DELAYS];
                set_launch_phase(runner, r->offset);
                r->errors = measure_publication(r, p->source);
                if (r->origin != p->origin || vi[1] != p->origin || vi[2] != 320)
                    r->errors |= BAD_VIDEO;
                if (!clock && (i & 1) && !r->errors && !r[-1].errors) {
                    volatile const struct timing *const a = &r[-1].timing.cpu;
                    volatile const struct timing *const b = &r->timing.cpu;
                    if (!phases_overlap(a, b, a->issue_begin, b->issue_begin))
                        r->errors |= BAD_PAIR_PHASE;
                }
                p->failures |= r->errors;
                if (r->errors & (BAD_DEVICE | BAD_EDGE | BAD_VIDEO))
                    goto done;
            }
        }
    }

done:
    if (p->count != PUB_ROWS)
        p->failures |= BAD_COMPLETE;
    barrier();
    accu_probe_capture(ACCU_INDEX_SPACING_ID, packet,
                       offsetof(struct publication_report, row) + p->count * sizeof p->row[0]);
    accu_exact(result, p->failures, 0);
}

#undef PUBLICATION_CODE
