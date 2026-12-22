#include "probe_capture.h"
#include "probe_devices.h"
#include "probe_timing.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "sp_row_cadence_layout.h"
#include "test_policy.h"

#include <rdk.h>

enum {
    ID = 2534, MAGIC = 0x53524331, SWEEP = 1,
    SOURCE = 0x540000, PAGE = 2048, IMEM = 4096, GUARD_WORDS = 4,
    BANKS = 2, LENGTHS = 2, WIDTHS = 2, STRIDES = 3, OBSERVERS = 2, ORDERS = 2,
    SHAPES = LENGTHS * WIDTHS * STRIDES, CASES = BANKS * (SHAPES + 1),
    RI_ENABLE = 1 << 17, RI_BANK = 1 << 16, IP2 = 0x400, MI_SP = 1,
    SP_INTR_BREAK = 1 << 6,
    BAD_SETUP = 1, BAD_APERTURE = 2, BAD_CAUSE = 4, BAD_END = 8,
    BAD_LOCAL = 16, BAD_CURSOR = 32, BAD_TIMING = 64,
};

static const unsigned lengths[] = {33, 97};
static const unsigned widths[] = {8, 16};
static const unsigned ages[] = {384, 1024};
static const unsigned phases[] = {0, 1, 2, 3, 4, 5};
enum {
    MAX_ROWS = ORDERS * (sizeof ages / sizeof *ages) * (sizeof phases / sizeof *phases) *
               CASES * OBSERVERS,
    LOCAL_WORDS = 97 * 16 / 4,
    SOURCE_BYTES = (97 - 1) * PAGE + 16,
    TERMINAL_STATUS = SP_STATUS_HALTED | SP_STATUS_BROKE | SP_INTR_BREAK,
    DMA_STATUS = SP_STATUS_DMA_FULL | SP_STATUS_DMA_BUSY,
};

static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const local = (void *)0xa4000000u;
static volatile uint32_t *const pc = (void *)0xa4080000u;
static volatile uint32_t *const mi = (void *)0xa4300008u;
static volatile uint32_t *const ri = (void *)0xa4700010u;
static volatile uint32_t *const vi = (void *)0xa4400000u;

struct stamp {
    uint32_t lo, value, hi;
};
struct trace {
    uint32_t edge[2], refresh, release[2], opening[3], initial_cause;
    struct stamp cause, tap[SRC_TAPS];
    uint32_t taps, complete;
};
struct plan {
    uint32_t age, origin, phase, cursor, prime;
};
struct row {
    uint32_t order, age, phase, cursor, bank, rows, width, stride, failed;
    struct trace trace;
    uint32_t refresh_after, polls, done, pc, mi, ack, status, busy, full,
             mem, dram, rd_len, wr_len, mismatches;
};
struct packet {
    uint32_t magic, version, argument, failed, count, origin, h_sync, initial_ri;
    struct row row[MAX_ROWS];
};
struct geometry {
    unsigned bank, rows, width, stride;
};

enum {
    ACCU_src_trace_OFFSET = ACCU_grant_release_code_OFFSET + SRC_CODE_BYTES,
    ACCU_src_trace_BYTES = 128,
};
ACCU_SCRATCH_CHECK(src_trace, 128, 16);
_Static_assert(SRC_CODE_BYTES + ACCU_src_trace_BYTES <= ACCU_grant_release_code_BYTES,
               "Sampler and trace fit their shared reservation");
_Static_assert(sizeof(struct trace) == SRC_TRACE_BYTES &&
               offsetof(struct trace, tap) == SRC_TAP_TRACE &&
               offsetof(struct trace, complete) == SRC_COMPLETE, "Assembly trace layout");
_Static_assert(offsetof(struct plan, prime) == SRC_PLAN_PRIME, "Assembly plan layout");
_Static_assert(sizeof(struct row) == 208, "Packet row layout");
_Static_assert(sizeof(struct packet) <= ACCU_probe_packet_BYTES, "Packet scratch capacity");

#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define TRACE ((struct trace *)ACCU_SCRATCH(src_trace))

extern const uint32_t src_sampler[], src_rsp[], src_offer[], src_rsp_end[];
static uint32_t saved_mask;

static void restore(void)
{
    accu_probe_restore_sp_video();
    uint32_t mask = 0;
    for (unsigned bit = 0; bit < 6; ++bit)
        mask |= ((saved_mask & (1u << bit)) ? 2u : 1u) << (2 * bit);
    mi[1] = mask;
}

static uint32_t source_word(unsigned index)
{
    return 0xc7440691u + index * 0xd2c52917u;
}

static uint32_t local_word(unsigned index)
{
    return 0x5d916230u ^ (index * 0x0001012du);
}

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static struct geometry geometry(unsigned index)
{
    const unsigned bank = index / (SHAPES + 1);
    const unsigned shape = index % (SHAPES + 1);
    if (shape == SHAPES)
        return (struct geometry){.bank = bank};
    const unsigned width = widths[shape / STRIDES % WIDTHS];
    const unsigned strides[] = {width, 0x438, PAGE};
    return (struct geometry){bank, lengths[shape / (STRIDES * WIDTHS)], width, strides[shape % STRIDES]};
}

static uint32_t request_length(struct geometry g)
{
    if (!g.rows)
        return 0;
    return (g.stride - g.width) << 20 | (g.rows - 1) << 12 | (g.width - 1);
}

static bool drain(void)
{
    const uint32_t start = TICKS_READ();
    while (sp[4] & DMA_STATUS)
        if (TICKS_READ() - start >= TICKS_FROM_MS(20))
            return false;
    return true;
}

static bool stage(struct geometry g)
{
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    for (unsigned i = 0; i < src_rsp_end - src_rsp; ++i)
        local[(IMEM + SRC_RSP_PC) / 4 + i] = !g.rows && src_rsp + i == src_offer ? 0 : src_rsp[i];

    for (unsigned bank = 0; bank < BANKS; ++bank) {
        const unsigned start = (bank * IMEM + SRC_LOCAL) / 4 - GUARD_WORDS;
        for (unsigned i = start; i < start + LOCAL_WORDS + 2 * GUARD_WORDS; ++i)
            local[i] = local_word(i);
    }
    for (unsigned i = SRC_PRIMER_LOCAL / 4 - GUARD_WORDS; i < SRC_PRIMER_LOCAL / 4 + 2 + GUARD_WORDS; ++i)
        local[i] = local_word(i);
    local[SRC_IN_DRAM / 4] = SOURCE;
    local[SRC_IN_LOCAL / 4] = g.bank * IMEM + SRC_LOCAL;
    local[SRC_IN_LENGTH / 4] = request_length(g);
    local[SRC_OUT_POLLS / 4] = 0;
    local[SRC_OUT_DONE / 4] = 0;
    *pc = SRC_RSP_PC;

    sp[0] = SRC_PRIMER_LOCAL;
    sp[1] = SOURCE + SRC_PRIMER_LOCAL;
    sp[2] = 7;
    sync_bus();
    return drain();
}

static unsigned verify_local(struct geometry g)
{
    unsigned bad = 0;
    for (unsigned bank = 0; bank < BANKS; ++bank) {
        const unsigned dst = (bank * IMEM + SRC_LOCAL) / 4;
        for (unsigned i = dst - GUARD_WORDS; i < dst + LOCAL_WORDS + GUARD_WORDS; ++i) {
            uint32_t want = local_word(i);
            if (bank == g.bank && i >= dst && i - dst < g.rows * g.width / 4) {
                const unsigned offset = (i - dst) * 4;
                want = source_word((offset / g.width * g.stride + offset % g.width) / 4);
            }
            bad += local[i] != want;
        }
    }
    for (unsigned i = SRC_PRIMER_LOCAL / 4 - GUARD_WORDS; i < SRC_PRIMER_LOCAL / 4 + 2 + GUARD_WORDS; ++i)
        bad += local[i] != ((i == SRC_PRIMER_LOCAL / 4 || i == SRC_PRIMER_LOCAL / 4 + 1) ?
                           source_word(i) : local_word(i));
    for (unsigned i = 0; i < src_rsp_end - src_rsp; ++i)
        bad += local[(IMEM + SRC_RSP_PC) / 4 + i] !=
               (!g.rows && src_rsp + i == src_offer ? 0 : src_rsp[i]);
    bad += local[SRC_IN_DRAM / 4] != SOURCE;
    bad += local[SRC_IN_LOCAL / 4] != g.bank * IMEM + SRC_LOCAL;
    bad += local[SRC_IN_LENGTH / 4] != request_length(g);
    return bad;
}

static bool valid_cursor(uint32_t addr, struct geometry g)
{
    if (addr == SOURCE)
        return true;
    if (!g.rows || addr < SOURCE || (addr & 7))
        return false;
    const unsigned offset = addr - SOURCE;
    return offset <= (g.rows - 1) * g.stride + g.width && offset % g.stride <= g.width;
}

/* Count is a quarter of the master clock. The three source layouts turn
 * zero, about half, or every 2 KiB page. No individual row straddles a page. */
static unsigned page_turns(struct geometry g)
{
    return g.rows ? (g.rows - 1) * g.stride / PAGE : 0;
}

static unsigned page_ticks(unsigned pages)
{
    return (15 * pages + 2) / 4;
}

static struct signed_window irq(const struct row *r)
{
    const struct trace *const t = &r->trace;
    return (struct signed_window){t->cause.lo - t->release[1], t->cause.hi - t->release[0]};
}

static bool timing(const struct row *r, struct geometry g)
{
    const struct signed_window interval = irq(r);
    if (interval.lo < 0 || interval.hi < interval.lo || interval.hi - interval.lo > 24)
        return false;
    if (!g.rows)
        return accu_timing_overlaps(interval.lo, interval.hi, 17, 32);

    const int nominal = 9 * (g.rows - 1) + page_ticks(page_turns(g));
    const int observer = r->cursor ? 3 : 0;
    return accu_timing_overlaps(interval.lo, interval.hi, nominal + 34 + observer, nominal + 50 + observer);
}

static bool cursor_progress(const struct row *r, struct geometry g)
{
    static const unsigned expect[STRIDES][SRC_TAPS] = {
        {8, 14, 28, 57, 113}, {7, 13, 24, 48, 94}, {6, 11, 21, 41, 81},
    };
    const struct trace *const t = &r->trace;
    const unsigned stride = g.stride == PAGE ? 2 : g.stride == 0x438 ? 1 : 0;
    const unsigned taps = g.rows == 33 ? 3 : g.rows == 97 ? (stride ? 5 : 4) : 0;
    if (t->taps != taps)
        return false;

    bool valid = true;
    uint32_t last = SOURCE;
    for (unsigned i = 0; i < taps; ++i) {
        const struct stamp *const s = &t->tap[i];
        const unsigned gate = SRC_TAP_START << i;
        const unsigned delta = s->lo - t->release[1];
        valid &= delta >= gate && delta <= gate + 18 && s->hi - s->lo <= (r->cursor ? 20 : 3);
        if (r->cursor) {
            if (s->value < last || !valid_cursor(s->value, g))
                return false;
            const int rows = (s->value - SOURCE) / g.stride +
                             ((s->value - SOURCE) % g.stride == g.width);
            valid &= rows >= (int)expect[stride][i] - 1 && rows <= (int)expect[stride][i] + 1;
            last = s->value;
        }
    }
    return valid;
}

static void measure(struct row *r, struct geometry g)
{
    if (!stage(g)) {
        r->failed |= BAD_SETUP;
        return;
    }

    const struct plan plan = {r->age, REPORT.origin, r->phase, r->cursor,
                              0xa0000000u | (SOURCE + SRC_PRIMER_LOCAL)};
    void *const entry = ACCU_SCRATCH(grant_release_code);
    void (*const sampler)(struct trace *, const struct plan *, void *) = entry;
    memset(TRACE, 0, sizeof *TRACE);
    sampler(TRACE, &plan, entry);

    r->trace = *TRACE;
    if (!r->trace.complete)
        sp[4] = SP_WSTATUS_SET_HALT;
    if (!drain()) {
        r->failed |= BAD_END;
        return;
    }
    r->refresh_after = *ri;
    r->pc = *pc;
    r->mi = mi[0];
    sp[4] = SP_WSTATUS_CLEAR_INTR;
    sync_bus();
    r->ack = mi[0];
    r->status = sp[4];
    r->busy = sp[6];
    r->full = sp[5];
    r->mem = sp[0];
    r->dram = sp[1];
    r->rd_len = sp[2];
    r->wr_len = sp[3];
    r->polls = local[SRC_OUT_POLLS / 4];
    r->done = local[SRC_OUT_DONE / 4];
    r->mismatches = verify_local(g);

    const struct trace *const t = &r->trace;
    const uint32_t age = t->release[0] - t->edge[1];
    const uint32_t half = t->opening[1] - t->opening[0] - 1;
    const uint32_t phase = 2 * ((t->opening[2] - REPORT.origin) % 3) + half;
    if ((t->refresh & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) ||
        r->refresh_after != t->refresh || t->edge[1] - t->edge[0] > 52 ||
        age < r->age + 44 || age > r->age + 66 || half > 1 || phase != r->phase ||
        t->opening[2] - t->opening[0] != 4 || t->release[1] - t->release[0] > 4 ||
        t->cause.hi - t->edge[0] >= 2800)
        r->failed |= BAD_APERTURE;
    if (!t->complete || (t->initial_cause & IP2) || !(t->cause.value & IP2) ||
        !(r->mi & MI_SP) || r->ack & MI_SP)
        r->failed |= BAD_CAUSE;

    /* The RSP address writes stage the offer. Without RD_LEN the published
       addresses still show the completed CPU primer. */
    const uint32_t end_mem = g.rows ? g.bank * IMEM + SRC_LOCAL + g.rows * g.width : SRC_PRIMER_LOCAL + 8;
    const uint32_t end_dram = SOURCE + (g.rows ? (g.rows - 1) * g.stride + g.width : SRC_PRIMER_LOCAL + 8);
    const uint32_t end_len = (request_length(g) & 0xfff00000u) | 0xff8;
    if ((r->status & (TERMINAL_STATUS | DMA_STATUS)) != TERMINAL_STATUS ||
        r->busy || r->full || r->pc != SRC_RSP_PC + (src_rsp_end - src_rsp - 1) * 4 ||
        (g.rows ? r->polls <= 1 : r->polls != 1) || r->polls > SRC_MAX_POLLS ||
        r->done != SRC_MARKER || r->mem != end_mem || r->dram != end_dram ||
        r->rd_len != end_len || r->wr_len != end_len)
        r->failed |= BAD_END;
    if (r->mismatches)
        r->failed |= BAD_LOCAL;

    if (!cursor_progress(r, g))
        r->failed |= BAD_CURSOR;
    if (t->complete && !timing(r, g))
        r->failed |= BAD_TIMING;
}

static struct row *case_row(struct row *group, unsigned index)
{
    return &group[group->order ? CASES * OBSERVERS - 1 - index : index];
}

static bool contrast(struct row *a, const struct row *b, int low, int high)
{
    if (!a->trace.complete || !b->trace.complete)
        return false;
    const struct signed_window left = irq(a), right = irq(b);
    const bool pass = accu_timing_overlaps(left.lo - right.hi, left.hi - right.lo, low, high);
    if (!pass)
        a->failed |= BAD_TIMING;
    return pass;
}

static void score_matched(struct row *group)
{
    bool pass = true;
    for (unsigned i = 0; i < CASES; ++i) {
        const struct geometry g = geometry(i);
        struct row *const current = case_row(group, i * OBSERVERS);
        pass &= contrast(case_row(group, i * OBSERVERS + 1), current, -12, 12);
        if (!g.rows)
            continue;
        const unsigned stride = i % (SHAPES + 1) % STRIDES;
        if (stride) {
            const int nominal = page_ticks(page_turns(g));
            pass &= contrast(current, case_row(group, (i - stride) * OBSERVERS), nominal - 10, nominal + 10);
        }
        if (g.rows == lengths[1]) {
            const unsigned other = i - WIDTHS * STRIDES;
            const int nominal = 64 * 9 + page_ticks(page_turns(g) - page_turns(geometry(other)));
            pass &= contrast(current, case_row(group, other * OBSERVERS), nominal - 10, nominal + 10);
        }
        if (g.bank)
            pass &= contrast(current, case_row(group, (i - SHAPES - 1) * OBSERVERS), -10, 10);
        if (g.width == widths[1])
            pass &= contrast(current, case_row(group, (i - STRIDES) * OBSERVERS), -10, 10);
    }
    if (!pass)
        REPORT.failed |= BAD_TIMING;
}

static void run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    uint32_t *const source = accu_expansion_workspace(SOURCE, SOURCE_BYTES);
    if (!source) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    saved_mask = mi[1];
    accu_on_cleanup(restore);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    memset(&REPORT, 0, offsetof(struct packet, row));
    REPORT.magic = MAGIC;
    REPORT.version = 1;
    REPORT.argument = accu_test_argument();
    if (!accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy()) {
        REPORT.failed = BAD_SETUP;
        goto done;
    }
    REPORT.h_sync = vi[7];
    REPORT.initial_ri = *ri;
    if (vi[0] || vi[9] || REPORT.h_sync != REFRESH_NTSC_TOTAL || !(REPORT.initial_ri & RI_ENABLE)) {
        REPORT.failed = BAD_SETUP;
        goto done;
    }
    mi[1] = 0x555;
    mi[1] = 2;
    for (unsigned i = 0; i < SOURCE_BYTES / 4; ++i)
        source[i] = source_word(i);
    data_cache_hit_writeback(source, SOURCE_BYTES);
    accu_install_code(ACCU_SCRATCH(grant_release_code), src_sampler, SRC_CODE_BYTES);
    REPORT.origin = TICKS_READ();

    const bool sweep = REPORT.argument == SWEEP;
    const unsigned age_count = sweep ? sizeof ages / sizeof *ages : 1;
    const unsigned phase_count = sweep ? sizeof phases / sizeof *phases : 1;
    for (unsigned a = 0; a < age_count; ++a)
        for (unsigned p = 0; p < phase_count; ++p)
            for (unsigned order = 0; order < ORDERS; ++order) {
                struct row *const group = &REPORT.row[REPORT.count];
                for (unsigned slot = 0; slot < CASES * OBSERVERS; ++slot) {
                    const unsigned visit = order ? CASES * OBSERVERS - 1 - slot : slot;
                    const struct geometry g = geometry(visit / OBSERVERS);
                    struct row *const r = &REPORT.row[REPORT.count++];
                    *r = (struct row){.order = order, .age = ages[a], .phase = phases[p],
                        .cursor = visit % OBSERVERS, .bank = g.bank, .rows = g.rows,
                        .width = g.width, .stride = g.stride};
                    measure(r, g);
                    REPORT.failed |= r->failed;
                    if (r->failed & BAD_SETUP || (r->failed & BAD_END && !r->trace.complete))
                        goto done;
                }
                score_matched(group);
            }

done:
    data_cache_hit_writeback(&REPORT, offsetof(struct packet, row) + REPORT.count * sizeof(struct row));
    accu_probe_capture(ID, &REPORT, offsetof(struct packet, row) + REPORT.count * sizeof(struct row));
    accu_exact_scored(result, REPORT.failed, BAD_TIMING);
}

static const struct accu_parameter_range profiles[] = {{SWEEP, SWEEP, 1, "Refresh ages and launch phases"}};
static const struct accu_parameters parameters = {.ranges = profiles, .range_count = 1};
const struct accu_test_meta accu_meta_2534 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_sp_row_cadence_tests) = {
    ACCU_EXPANSION_TEST(ID, "sp.dma-incoming-row-cadence", run,
                       .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2534),
    {0},
};
