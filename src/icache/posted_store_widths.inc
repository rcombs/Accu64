#include "posted_store_widths_layout.h"

enum {
    PSW_ID = 2470, PSW_MAGIC = 0x50535731, /* PSW1 */
    PSW_FULL = 1, PSW_PHASES = 6, PSW_COMPACT_PHASES = 2,
    PSW_GUARDS = 2, PSW_DATA_WORDS = PSW_SLOTS * PSW_STRIDE / 4,
    PSW_WORDS = PSW_DATA_WORDS + 2 * PSW_GUARDS,
};
enum { PSW_RDRAM, PSW_SP };
enum { PSW_SB, PSW_SH, PSW_SW, PSW_SD, PSW_WIDTHS };
enum { PSW_ISSUE, PSW_READ, PSW_TOTAL, PSW_WINDOWS };

struct psw_plan { uint32_t sink, width, first, count, nop; };

#define PSW_WIDTH_MATRIX(sink, count) \
    {sink, PSW_SB, PSW_SB, count, 0}, {sink, PSW_SH, PSW_SH, count, 0}, \
    {sink, PSW_SW, PSW_SW, count, 0}, {sink, PSW_SD, PSW_SD, count, 0}
#define PSW_SWAP(sink, count) \
    {sink, PSW_SW, PSW_SD, count, 0}, {sink, PSW_SD, PSW_SW, count, 0}
#define PSW_NO_SYNC(sink, count) \
    {sink, PSW_SW, PSW_SW, count, 1}, {sink, PSW_SD, PSW_SD, count, 1}

static const struct psw_plan psw_plans[] = {
    {PSW_RDRAM},
    PSW_WIDTH_MATRIX(PSW_RDRAM, 1), PSW_WIDTH_MATRIX(PSW_RDRAM, 3), PSW_WIDTH_MATRIX(PSW_RDRAM, 4),
    PSW_WIDTH_MATRIX(PSW_RDRAM, 5), PSW_WIDTH_MATRIX(PSW_RDRAM, 6), PSW_WIDTH_MATRIX(PSW_RDRAM, 7),
    PSW_WIDTH_MATRIX(PSW_RDRAM, 16),
    PSW_SWAP(PSW_RDRAM, 5), PSW_SWAP(PSW_RDRAM, 7), PSW_SWAP(PSW_RDRAM, 16),
    {PSW_SP},
    PSW_WIDTH_MATRIX(PSW_SP, 1), PSW_WIDTH_MATRIX(PSW_SP, 4), PSW_WIDTH_MATRIX(PSW_SP, 5),
    PSW_WIDTH_MATRIX(PSW_SP, 7), PSW_WIDTH_MATRIX(PSW_SP, 16),
    {PSW_RDRAM, .nop = 1}, PSW_NO_SYNC(PSW_RDRAM, 5), PSW_NO_SYNC(PSW_RDRAM, 16),
    {PSW_SP, .nop = 1}, PSW_NO_SYNC(PSW_SP, 5), PSW_NO_SYNC(PSW_SP, 16),
};
#undef PSW_WIDTH_MATRIX
#undef PSW_SWAP
#undef PSW_NO_SYNC

enum { PSW_ARMS = sizeof psw_plans / sizeof *psw_plans, PSW_ROWS = PASSES * PSW_PHASES * PSW_ARMS };

struct psw_work {
    uint32_t phase, address, ri[4], beam[2], stamp[12], value, tag[3];
};
struct psw_row {
    uint32_t visit, arm, flags, mi_before, mi_after;
    struct psw_plan plan;
    struct psw_work work;
    uint32_t settled[PSW_WORDS];
};
struct psw_packet {
    uint32_t magic, version, stride, expected, complete, flags, elapsed, full;
    uint32_t code, body, issue, sync, read, ram, dmem, age;
    uint32_t video_saved[14], video_live[14], video_restored[14];
    struct mpt_state before, after;
    uint32_t dmem_saved[PSW_WORDS], dmem_restored[PSW_WORDS];
    struct psw_row rows[PSW_ROWS];
};

#define PSW_LIVE (*(struct psw_work *)ACCU_SCRATCH(cop1_zero_live))
#define PSW_REPORT (*(struct psw_packet *)ACCU_SCRATCH(probe_packet))
#define PSW_TEXT __attribute__((section(".text.accu64.after_scopes.final.7.posted_widths")))

_Static_assert(sizeof PSW_LIVE == PSW_WORK_BYTES && sizeof PSW_LIVE <= ACCU_cop1_zero_live_BYTES &&
               offsetof(struct psw_work, stamp) == PSW_STAMPS && offsetof(struct psw_work, tag) == PSW_TAGS &&
               offsetof(struct psw_work, value) == PSW_VALUE && sizeof(struct psw_row) == 280 &&
               offsetof(struct psw_packet, rows) == 616 && sizeof PSW_REPORT <= ACCU_probe_packet_BYTES,
               "PSW1 packet and register trace layout");
_Static_assert(PSW_CODE == ACCU_SCRATCH_BASE + ACCU_cop1_zero_code_OFFSET &&
               (PSW_RAM & 7) == 0 && (PSW_DMEM & 7) == 0 && PSW_RAM - 0x20000000 >= ACCU_SCRATCH_BASE &&
               PSW_RAM - 0x20000000 + PSW_WORDS * 4 < ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET &&
               (PSW_DMEM & 0xfff) + PSW_WORDS * 4 < 0x1000, "PSW1 guarded memory placement");

extern const uint32_t psw_image[], psw_end[], psw_body[], psw_issue[], psw_sync[], psw_read[], psw_opcodes[];

static volatile uint32_t *psw_sink(unsigned sink)
{
    return (void *)(uintptr_t)(sink == PSW_SP ? PSW_DMEM : PSW_RAM);
}

static void psw_install(const struct psw_plan *plan, unsigned bytes)
{
    uint32_t image[ACCU_cop1_zero_code_BYTES / 4];
    memcpy(image, psw_image, bytes);
    uint32_t *const slots = image + (psw_body - psw_image);
    const unsigned start = PSW_SLOTS - plan->count;
    for (unsigned i = start; i < PSW_SLOTS; ++i)
        slots[i] = psw_opcodes[i == start ? plan->first : plan->width] | (i * PSW_STRIDE);
    if (plan->nop)
        image[psw_sync - psw_image] = 0;
    accu_install_code((void *)PSW_CODE, image, bytes);
}

static uint32_t psw_seed(unsigned i)
{
    return 0x91a2b3c4u ^ (0x101u * i);
}

static uint32_t psw_expected(const struct psw_plan *plan, unsigned i)
{
    const uint32_t seed = psw_seed(i);
    const unsigned start = PSW_SLOTS - plan->count;
    if (i < PSW_GUARDS + start * 2 || i >= PSW_GUARDS + PSW_DATA_WORDS)
        return seed;
    const unsigned cell = (i - PSW_GUARDS) / 2;
    const unsigned width = cell == start ? plan->first : plan->width;
    if ((i - PSW_GUARDS) % 2)
        return width == PSW_SD && plan->sink == PSW_RDRAM ? PSW_LOW : seed;
    /* #1262 independently checks the SP full-word write and SD's high
       word. All offsets in this test have the same 8-byte alignment. */
    static const uint32_t masks[PSW_WIDTHS] = {0xff000000u, 0xffff0000u, UINT32_MAX, UINT32_MAX};
    static const uint32_t values[PSW_WIDTHS] = {(uint32_t)PSW_LOW << 24, (uint32_t)PSW_LOW << 16, PSW_LOW, PSW_HIGH};
    return values[width] | (plan->sink == PSW_RDRAM ? seed & ~masks[width] : 0);
}

static unsigned psw_half(const uint32_t *stamp)
{
    return stamp[1] - stamp[0] - 1;
}

static int32_t psw_cycles(const uint32_t *start, const uint32_t *end)
{
    return (int32_t)(2 * (end[0] - start[2]) + psw_half(end) - psw_half(start));
}

static unsigned psw_inspect(const struct psw_row *r)
{
    const struct psw_work *const w = &r->work;
    const uint32_t *const c = w->stamp;
    unsigned flags = 0;
    if (psw_half(c) > 1 || c[2] - c[0] != 4 || (2 * (c[2] % 3) + psw_half(c)) % 6 != w->phase ||
        c[9] - c[2] > 2048 || w->beam[0] > 524 || w->beam[1] > 524 || ((w->beam[0] | w->beam[1]) & 1))
        flags |= BAD_SAMPLE;
    for (unsigned i = 3; i < 12; i += 3)
        if (psw_half(c + i) > 1 || c[i + 2] - c[i] != 3)
            flags |= BAD_SAMPLE;

    const uint32_t age = c[2] - w->ri[1];
    if ((!w->ri[0] && !w->ri[1]) || (w->ri[2] & 0x30000) != 0x30000 ||
        w->ri[1] - w->ri[0] > 128 || age < VWT_AGE || age > VWT_AGE + 96 || w->ri[2] != w->ri[3])
        flags |= MPT_BAD_RI;
    const uint32_t code_tag = ((PSW_CODE & 0x1ffff000) >> 4) | 0x80;
    for (unsigned i = 0; i < 3; ++i)
        if ((w->tag[i] & 0x0fffff80u) != code_tag)
            flags |= MPT_BAD_TAG;
    if (r->mi_before != r->mi_after)
        flags |= BAD_IRQ;

    if (w->value != psw_expected(&r->plan, PSW_GUARDS + (PSW_SLOTS - 1) * 2))
        flags |= BAD_SAMPLE;
    for (unsigned i = 0; i < PSW_WORDS; ++i)
        if (r->settled[i] != psw_expected(&r->plan, i))
            flags |= BAD_SAMPLE;
    return flags;
}

static void psw_visit(struct psw_row *r, unsigned phase)
{
    volatile uint32_t *const sink = psw_sink(r->plan.sink);
    for (unsigned i = 0; i < PSW_WORDS; ++i)
        (sink - PSW_GUARDS)[i] = psw_seed(i);
    r->mi_before = *pending;
    PSW_LIVE = (struct psw_work){.phase = phase, .address = (uintptr_t)sink};
    ((void (*)(struct psw_work *))PSW_CODE)(&PSW_LIVE);
    r->work = PSW_LIVE;
    r->mi_after = *pending;

    for (unsigned i = 0; i < PSW_WORDS; ++i)
        r->settled[i] = (sink - PSW_GUARDS)[i];
    r->flags = psw_inspect(r);
}

static bool psw_match(const struct psw_row *a, const struct psw_row *b)
{
    const struct psw_work *const x = &a->work, *const y = &b->work;
    return x->phase == y->phase && x->ri[2] == y->ri[2] &&
           x->stamp[2] - x->ri[1] <= y->stamp[2] - y->ri[0] &&
           y->stamp[2] - y->ri[1] <= x->stamp[2] - x->ri[0];
}

struct psw_band { int16_t lo, hi; };
struct psw_grade {
    struct psw_band issue, read, read_excess, total_excess;
};

/* Calibrated on both direct NTSC scans with phase-matched NOP controls. */
static const struct psw_grade psw_rdram[PSW_SLOTS + 1][2] = {
    [0] = {{{17, 17}, {43, 44}, {0, 0}, {0, 0}}, {{17, 17}, {43, 44}, {0, 0}, {0, 0}}},
    [1] = {{{17, 17}, {39, 40}, {-5, -3}, {-5, -3}}, {{17, 17}, {41, 42}, {-3, -1}, {-3, -1}}},
    [3] = {{{17, 17}, {70, 71}, {27, 28}, {27, 28}}, {{17, 17}, {75, 76}, {31, 33}, {31, 33}}},
    [4] = {{{17, 17}, {86, 87}, {42, 44}, {42, 44}}, {{17, 17}, {92, 93}, {48, 50}, {48, 50}}},
    [5] = {{{18, 19}, {100, 100}, {56, 57}, {58, 59}}, {{20, 21}, {106, 106}, {62, 63}, {66, 66}}},
    [6] = {{{41, 42}, {92, 93}, {48, 50}, {73, 75}}, {{44, 45}, {98, 99}, {54, 56}, {82, 84}}},
    [7] = {{{57, 58}, {92, 93}, {48, 50}, {88, 90}}, {{61, 62}, {98, 99}, {55, 56}, {99, 101}}},
    [16] = {{{196, 197}, {92, 93}, {49, 50}, {228, 230}}, {{214, 215}, {98, 99}, {55, 56}, {252, 254}}},
};

static const struct psw_grade psw_dmem[PSW_SLOTS + 1][2] = {
    [0] = {{{17, 17}, {31, 32}, {0, 0}, {0, 0}}, {{17, 17}, {31, 32}, {0, 0}, {0, 0}}},
    [1] = {{{17, 17}, {31, 32}, {0, 0}, {0, 0}}, {{17, 17}, {31, 32}, {0, 0}, {0, 0}}},
    [4] = {{{17, 17}, {50, 51}, {18, 20}, {18, 20}}, {{17, 17}, {50, 51}, {18, 20}, {18, 20}}},
    [5] = {{{18, 19}, {58, 58}, {26, 27}, {28, 29}}, {{20, 21}, {56, 57}, {24, 26}, {28, 29}}},
    [7] = {{{37, 38}, {58, 58}, {26, 27}, {46, 48}}, {{39, 40}, {56, 57}, {24, 26}, {46, 48}}},
    [16] = {{{123, 124}, {58, 58}, {26, 27}, {132, 134}}, {{124, 125}, {56, 57}, {25, 26}, {132, 134}}},
};

static const struct psw_grade psw_mixed[PSW_SLOTS + 1][2] = {
    [5] = {{{20, 21}, {100, 100}, {56, 57}, {60, 60}}, {{18, 19}, {106, 106}, {62, 63}, {64, 65}}},
    [7] = {{{58, 59}, {92, 93}, {49, 50}, {90, 92}}, {{60, 61}, {98, 99}, {54, 56}, {97, 99}}},
    [16] = {{{198, 199}, {92, 93}, {48, 50}, {229, 231}}, {{213, 214}, {98, 99}, {54, 56}, {250, 252}}},
};

static void psw_intervals(const struct psw_row *r, int32_t sample[PSW_WINDOWS])
{
    const uint32_t *const c = r->work.stamp;
    sample[PSW_ISSUE] = psw_cycles(c, c + 3);
    sample[PSW_READ] = psw_cycles(c + 6, c + 9);
    sample[PSW_TOTAL] = sample[PSW_ISSUE] + 12 + psw_cycles(c + 3, c + 6) + sample[PSW_READ];
}

static void psw_band_check(struct accu_result *result, int32_t sample, struct psw_band b)
{
    accu_timing_check(result, sample, b.lo, b.hi);
}

static const struct psw_row *psw_find(const struct psw_row *const cells[], struct psw_plan plan)
{
    for (unsigned i = 0; i < PSW_ARMS; ++i)
        if (!memcmp(&psw_plans[i], &plan, sizeof plan))
            return cells[i];
    return NULL;
}

/* Pair stores at the same point in the instruction stream. The width changes
 * which byte lanes reach memory and can also change how long the next access
 * waits. */
static void psw_pair(struct accu_result *result, struct psw_packet *p, const struct psw_row *r,
                     const struct psw_row *control, const struct psw_band bands[PSW_WINDOWS])
{
    if (!control || !psw_match(r, control)) {
        p->flags |= BAD_FIT;
        return;
    }
    int32_t measured[PSW_WINDOWS], baseline[PSW_WINDOWS];
    psw_intervals(r, measured);
    psw_intervals(control, baseline);

    for (unsigned i = 0; i < PSW_WINDOWS; ++i)
        psw_band_check(result, measured[i] - baseline[i], bands[i]);
}

static void psw_score_arm(struct accu_result *result, struct psw_packet *p, const struct psw_row *r,
                          const struct psw_row *const cells[])
{
    static const struct psw_band sd_ram[PSW_SLOTS + 1][PSW_WINDOWS] = {
        [1] = {{0, 0}, {1, 2}, {1, 2}}, [3] = {{0, 0}, {4, 5}, {4, 5}}, [4] = {{0, 0}, {6, 6}, {6, 6}},
        [5] = {{1, 2}, {6, 6}, {7, 8}}, [6] = {{3, 3}, {6, 6}, {9, 9}}, [7] = {{4, 5}, {5, 7}, {10, 11}},
        [16] = {{18, 18}, {6, 6}, {24, 24}},
    };
    static const struct psw_band sd_dmem[PSW_WINDOWS] = {{1, 2}, {-2, -1}, {0, 0}};
    static const struct psw_band identical[PSW_WINDOWS] = {{0, 0}, {0, 0}, {0, 0}};
    static const struct psw_band growth[3][PSW_WINDOWS] = {
        {{139, 140}, {-1, 1}, {139, 140}}, {{153, 153}, {0, 0}, {153, 153}}, {{85, 86}, {-1, 1}, {85, 86}},
    };

    const struct psw_plan plan = r->plan;
    const bool wide = plan.width == PSW_SD, mixed = plan.width != plan.first;
    const struct psw_grade (*const grades)[2] = mixed ? psw_mixed : plan.sink == PSW_SP ? psw_dmem : psw_rdram;
    const struct psw_grade *const limit = &grades[plan.count][wide];
    int32_t measured[PSW_WINDOWS];
    psw_intervals(r, measured);
    accu_timing_check(result, psw_cycles(r->work.stamp + 3, r->work.stamp + 6), 2, 2);
    psw_band_check(result, measured[PSW_ISSUE], limit->issue);
    psw_band_check(result, measured[PSW_READ], limit->read);

    if (plan.count) {
        const struct psw_band excess[] = {
            {limit->issue.lo - 17, limit->issue.hi - 17}, limit->read_excess, limit->total_excess,
        };
        psw_pair(result, p, r, psw_find(cells, (struct psw_plan){plan.sink, .nop = plan.nop}), excess);
    }
    if (mixed) {
        const struct psw_band swap[] = {
            wide ? (struct psw_band){-2, -1} : (struct psw_band){1, 2},
            plan.count == 5 ? (struct psw_band){0, 0} : (struct psw_band){-1, 1},
            wide ? (struct psw_band){-2, -1} : (struct psw_band){1, 2},
        };
        psw_pair(result, p, r, psw_find(cells, (struct psw_plan){plan.sink, plan.width, plan.width, plan.count, 0}), swap);
    } else if (plan.count && plan.width != PSW_SW) {
        const struct psw_band *const bands = !wide ? identical :
            plan.sink == PSW_RDRAM ? sd_ram[plan.count] : plan.count >= 5 ? sd_dmem : identical;
        psw_pair(result, p, r, psw_find(cells, (struct psw_plan){plan.sink, PSW_SW, PSW_SW, plan.count, plan.nop}), bands);
    }

    if (plan.nop) {
        psw_pair(result, p, r, psw_find(cells, (struct psw_plan){plan.sink, plan.width, plan.first, plan.count, 0}),
                 identical);
    } else if (!mixed && plan.count == 16) {
        const struct psw_band *const rate = growth[plan.sink == PSW_SP ? 2 : wide];
        psw_pair(result, p, r, psw_find(cells, (struct psw_plan){plan.sink, plan.width, plan.width, 7, 0}), rate);
    }
}

static void psw_score(struct accu_result *result, struct psw_packet *p)
{
    const struct psw_row *cells[PASSES][PSW_PHASES][PSW_ARMS] = {0};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct psw_row *const r = &p->rows[i];
        cells[r->visit][r->work.phase][r->arm] = r;
    }
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct psw_row *const r = &p->rows[i];
        psw_score_arm(result, p, r, cells[r->visit][r->work.phase]);
    }

    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void psw_restore(void)
{
    const struct psw_packet *const p = &PSW_REPORT;
    volatile uint32_t *const dm = psw_sink(PSW_SP) - PSW_GUARDS;
    for (unsigned i = 0; i < PSW_WORDS; ++i)
        dm[i] = p->dmem_saved[i];
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < 14; ++i)
        if (i != 4 && vi[i] != p->video_saved[i])
            vi[i] = p->video_saved[i];
    vi[0] = p->video_saved[0];
    __asm__ volatile("sync" ::: "memory");
}

static void psw_capture(struct accu_result *result)
{
    struct psw_packet *const p = &PSW_REPORT;
    p->elapsed = TICKS_READ() - p->elapsed;
    mpt_state(&p->after);
    const volatile uint32_t *const dm = psw_sink(PSW_SP) - PSW_GUARDS;
    for (unsigned i = 0; i < PSW_WORDS; ++i) {
        p->dmem_restored[i] = dm[i];
        if (p->dmem_restored[i] != p->dmem_saved[i])
            p->flags |= BAD_RESTORE;
    }

    for (unsigned i = 0; i < 14; ++i) {
        p->video_restored[i] = vi[i];
        if (i != 4 && p->video_restored[i] != p->video_saved[i])
            p->flags |= BAD_RESTORE;
    }
    if (p->before.mi != p->after.mi || p->before.mask != p->after.mask || p->before.cause != p->after.cause)
        p->flags |= BAD_RESTORE;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);

        if (!p->flags && p->complete == p->expected)
            psw_score(result, p);
    }
    accu_probe_capture(PSW_ID, p, offsetof(struct psw_packet, rows) + p->complete * sizeof(struct psw_row));
}

static void PSW_TEXT posted_store_widths(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~INTERRUPT_MASK);
    struct psw_packet *const p = &PSW_REPORT;
    const bool full = accu_test_argument() == PSW_FULL;

    const unsigned phases = full ? PSW_PHASES : PSW_COMPACT_PHASES;
    *p = (struct psw_packet){
        .magic = PSW_MAGIC, .version = 1, .stride = sizeof(struct psw_row), .elapsed = TICKS_READ(),
        .expected = PASSES * PSW_ARMS * phases, .full = full, .code = PSW_CODE, .age = VWT_AGE,
        .body = PSW_CODE + 4 * (psw_body - psw_image), .issue = PSW_CODE + 4 * (psw_issue - psw_image),
        .sync = PSW_CODE + 4 * (psw_sync - psw_image), .read = PSW_CODE + 4 * (psw_read - psw_image),
        .ram = PSW_RAM, .dmem = PSW_DMEM,
    };
    const unsigned bytes = 4 * (psw_end - psw_image);

    if (!quiet() || !(*vrc_refresh & VRC_REFRESH_ENABLE) || bytes > ACCU_cop1_zero_code_BYTES) {
        p->flags = BAD_SETUP;
        accu_exact(result, p->flags, 0);
        accu_probe_capture(PSW_ID, p, offsetof(struct psw_packet, rows));
        return;
    }
    mpt_state(&p->before);
    for (unsigned i = 0; i < 14; ++i)
        p->video_saved[i] = vi[i];

    const volatile uint32_t *const dm = psw_sink(PSW_SP) - PSW_GUARDS;
    for (unsigned i = 0; i < PSW_WORDS; ++i)
        p->dmem_saved[i] = dm[i];
    accu_on_cleanup(psw_restore);
    accu_after_cleanup(psw_capture);
    accu_vi_stop_scanout();
    for (unsigned i = 2; i < 14; ++i)
        if (i != 4)
            vi[i] = i == 10 ? EMPTY : vwt_video[i];

    if (!accu_vi_start_scanout(VWT_PREPARED, 0, EMPTY) || *pending != p->before.mi) {
        p->flags = BAD_SETUP;
        return;
    }
    for (unsigned i = 0; i < 14; ++i)
        p->video_live[i] = vi[i];
    data_cache_hit_writeback_invalidate((void *)(PSW_RAM - 0x20000000 - 16), PSW_DATA_WORDS * 4 + 32);

    for (unsigned visit = 0; visit < PASSES; ++visit)
        for (unsigned i = 0; i < PSW_ARMS; ++i) {
            const unsigned arm = visit ? PSW_ARMS - 1 - i : i;
            psw_install(&psw_plans[arm], bytes);
            for (unsigned j = 0; j < phases; ++j) {
                const unsigned phase = (visit ? phases - 1 - j : j) * (PSW_PHASES / phases);
                struct psw_row *const r = &p->rows[p->complete++];
                *r = (struct psw_row){.visit = visit, .arm = arm, .plan = psw_plans[arm]};
                psw_visit(r, phase);
                p->flags |= r->flags;
            }
        }

    if (!quiet())
        p->flags |= BAD_SETUP;
}

static const struct accu_parameter_range psw_ranges[] = {{PSW_FULL, PSW_FULL, 1, "All six CPU issue phases"}};
static const struct accu_parameters psw_parameters = {.ranges = psw_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2470 = {.parameters = &psw_parameters};

#undef PSW_TEXT
