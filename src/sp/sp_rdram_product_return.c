#include "accu64.h"
#include "cpu/count_phase.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "report.h"
#include "scratch_code.h"
#include "sp_rdram_product_return_layout.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum {
    RPT_CACHED_ID = 4172, RPT_UNCACHED_ID = 4173, RPT_MAGIC = 0x52505431, /* RPT1 */
    SHORT = 0, REG_NONE = 1, MUL_NONE = 5, FORMS = 9, STORE_HI = 1, STORE_LO = 2,
    PHASES = 6, ROWS = 2 * FORMS * PHASES,
    LEAF_WORDS = RPT_LEAF_BYTES / 4,
    BANK = 0x10000, RI_CONFIG = 0x007e3634, BANK_LIMIT = 2400,
    POISON_HI = 0x936b742e, POISON_LO = 0xbd50c793,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_DATA = 4, BAD_RESTORE = 8,
};
static const unsigned ages[] = {320, 512};

struct rpt_sample {
    uint32_t bank[2], stamp[6], call, returned_at, link, returned;
    uint32_t product[2], hilo[2], ri_open, ri_close, ri_end, done;
};
struct rpt_live {
    uint64_t save[9];
    uint32_t wrapper, phase, origin, age;
    struct rpt_sample sample;
};
struct rpt_row {
    uint32_t form, phase, age, flags, clocks;
    struct rpt_sample sample;
    uint32_t data[4], code_guard[2], sp_status;
};
struct rpt_state {
    uint32_t sp_status, sp_pc, sp_dram, sp_mem, sp_full, sp_busy, sp_irq, mi_mask;
    uint32_t ri, watch_lo, watch_hi, vi[14];
};
struct rpt_packet {
    uint32_t magic, version, id, profile, expected, count, stride, flags, origin;
    uint32_t wrapper, target, output, restored;
    struct rpt_state before, after;
    struct rpt_row rows[ROWS];
};
static volatile uint32_t *const sp_regs = (void *)0xa4040000u;
static volatile uint32_t *const sp_pc = (void *)0xa4080000u;
static volatile uint32_t *const sp_image = (void *)RPT_LEAF;
static volatile uint32_t *const output = (void *)RPT_OUTPUT;
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const mi = (void *)0xa4300000u;
static volatile uint32_t *const ri = (void *)0xa4700010u;
static uint32_t old_image[LEAF_WORDS + 2], old_output[4];
extern const uint32_t rpt_runner[RPT_CODE_BYTES / 4];
extern const uint32_t rpt_leaf[LEAF_WORDS], rpt_short[LEAF_WORDS], rpt_precomputed[4];

#define LIVE (*(struct rpt_live *)(accu_scratch + RPT_LIVE_OFFSET))
#define REPORT (*(struct rpt_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof LIVE == RPT_LIVE_BYTES &&
               offsetof(struct rpt_live, sample) == RPT_BANK &&
               offsetof(struct rpt_live, sample.done) == RPT_DONE &&
               offsetof(struct rpt_packet, rows) == 252 && sizeof(struct rpt_row) == 128 &&
               RPT_CODE % 0x800 == 0 && RPT_CODE_BYTES <= RPT_DATA_OFFSET - 4 &&
               RPT_DATA_OFFSET + 12 <= 0x800 && RPT_LIVE_OFFSET % 16 == 0 &&
               RPT_LIVE_OFFSET + sizeof LIVE <= ACCU_PROBE_PACKET_OFFSET && sizeof REPORT <= ACCU_probe_packet_BYTES,
               "Fixed caller row, separate live cache lines and capture layout");

static struct rpt_state observe(void)
{
    struct rpt_state s = {
        .sp_status = sp_regs[4], .sp_pc = *sp_pc, .sp_dram = sp_regs[1], .sp_mem = sp_regs[0],
        .sp_full = sp_regs[5], .sp_busy = sp_regs[6], .sp_irq = mi[2] & 1,
        .mi_mask = mi[3], .ri = *ri & ~BANK,
    };
    __asm__ volatile("mfc0 %0,$18; mfc0 %1,$19" : "=r"(s.watch_lo), "=r"(s.watch_hi));
    for (unsigned i = 0; i < 14; ++i)
        if (i != 4)
            s.vi[i] = vi[i];
    return s;
}

static unsigned stores(unsigned form)
{
    return form == SHORT ? 0 : (form - REG_NONE) & 3;
}

static struct rpt_row *cell(struct rpt_packet *p, unsigned index)
{
    return &p->rows[p->profile == 2 ? p->expected - 1 - index : index];
}

static bool match_openings(struct rpt_packet *p)
{
    for (unsigned base = 0; base < p->count; base += FORMS * PHASES) {
        for (unsigned phase = 0; phase < PHASES; ++phase) {
            uint32_t low = 0, high = UINT32_MAX;
            for (unsigned form = 0; form < FORMS; ++form) {
                const struct rpt_sample *const m = &cell(p, base + form * PHASES + phase)->sample;
                const uint32_t a = m->stamp[2] - m->bank[1], b = m->stamp[2] - m->bank[0];
                if (a > low)
                    low = a;
                if (b < high)
                    high = b;
            }
            if (low > high)
                return false;
        }
    }
    return true;
}

static void grade_timing(struct accu_result *result, struct rpt_packet *p)
{
    static const uint8_t phase_clocks[] = {0, 2, 1};
    static const uint8_t cached_short_ticks[] = {31, 32, 32, 31, 32, 31};
    static const uint8_t hi_ticks[] = {5, 4, 4, 4, 5, 5};
    const bool uncached = p->id == RPT_UNCACHED_ID;
    /* The fixed alias costs 226 clocks across the whole bracket.
       This includes entry and return fetches outside the inner taps.
       Each store's contribution is measured against its own producer
       sham at the same physical opening. */
    for (unsigned i = 0; i < p->count; ++i) {
        const struct rpt_row *const r = &p->rows[i];
        const unsigned mask = stores(r->form);
        const int hi = mask & STORE_HI ? 9 : 0;
        const int lo = uncached && (mask & STORE_LO) ? 12 : 0;
        const int total = 68 + phase_clocks[r->phase % 3] + 226 * uncached +
                          150 * (r->form != SHORT) + hi + lo;
        const int ticks = (uncached ? 96 : cached_short_ticks[r->phase]) +
                          75 * (r->form != SHORT) + (hi ? hi_ticks[r->phase] : 0) + lo / 2;
        accu_timing_check(result, r->clocks, total, total);
        /* Count taps are still quantized to pairs of CPU clocks. */
        const uint32_t inner = 2 * (r->sample.returned_at - r->sample.call);
        accu_timing_check(result, inner, 2 * ticks, 2 * ticks);
        if (mask) {
            const unsigned base = r->age == ages[0] ? 0 : FORMS * PHASES;
            const unsigned producer = r->form >= MUL_NONE ? MUL_NONE : REG_NONE;
            const struct rpt_row *const sham = cell(p, base + producer * PHASES + r->phase);
            accu_timing_check(result, (int)r->clocks - (int)sham->clocks, hi + lo, hi + lo);
        }
    }
}

static void capture(struct accu_result *result)
{
    struct rpt_packet *const p = &REPORT;
    p->after = observe();
    bool restored = !memcmp(&p->before, &p->after, sizeof p->before);
    for (unsigned i = 0; i < LEAF_WORDS + 2; ++i)
        restored &= sp_image[(int)i - 1] == old_image[i];
    for (unsigned i = 0; i < 4; ++i)
        output[(int)i - 1] = old_output[i];
    __asm__ volatile("sync" ::: "memory");
    for (unsigned i = 0; i < 4; ++i)
        restored &= output[(int)i - 1] == old_output[i];
    p->restored = restored;
    if (!restored)
        p->flags |= BAD_RESTORE;
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    if (!p->flags && !match_openings(p))
        p->flags |= BAD_PHASE;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags)
            grade_timing(result, p);
    }
    accu_probe_capture(p->id, p, offsetof(struct rpt_packet, rows) + p->count * sizeof p->rows[0]);
}

static void install_leaf(unsigned form)
{
    uint32_t image[LEAF_WORDS];
    memcpy(image, form == SHORT ? rpt_short : rpt_leaf, sizeof image);
    if (form >= REG_NONE && form < MUL_NONE) {
        image[0] = rpt_precomputed[0];
        image[1] = rpt_precomputed[1];
        image[3] = rpt_precomputed[3];
    }
    if (form != SHORT) {
        const unsigned mask = stores(form);
        if (!(mask & STORE_HI))
            image[2] = 0;
        if (!(mask & STORE_LO))
            image[4] = 0;
    }
    sp_image[-1] = RPT_GUARD;
    sp_image[LEAF_WORDS] = ~RPT_GUARD;
    for (unsigned i = 0; i < LEAF_WORDS; ++i)
        sp_image[i] = image[i];
    __asm__ volatile("sync" ::: "memory");
}

static unsigned grade_visit(const struct rpt_packet *p, struct rpt_row *r)
{
    static const uint8_t call_age[2][PHASES] = {
        {1, 2, 1, 2, 1, 2}, {49, 51, 50, 50, 50, 50},
    };
    const struct rpt_sample *const m = &r->sample;
    const uint32_t *const stamp = m->stamp;
    unsigned flags = 0;
    if (!m->done || !accu_count_phase_cycles(stamp, &r->clocks) ||
        accu_count_phase_elapsed(stamp[2], p->origin, stamp[1] - stamp[0] - 1) != r->phase ||
        m->bank[1] - m->bank[0] > 96 || stamp[2] - m->bank[1] - r->age > 96 ||
        m->ri_end - m->bank[0] >= BANK_LIMIT || m->ri_open != (RI_CONFIG | BANK) || m->ri_close != m->ri_open ||
        m->call - stamp[2] != call_age[p->id == RPT_UNCACHED_ID][r->phase] ||
        m->call - stamp[2] >= m->returned_at - stamp[2] || m->returned_at - stamp[2] >= stamp[3] - stamp[2])
        flags |= BAD_PHASE;

    const unsigned mask = stores(r->form);
    if (m->link != p->wrapper + RPT_LINK_OFFSET || m->returned != 1 || r->sp_status != p->before.sp_status ||
        m->product[0] != (r->form == SHORT ? 0 : RPT_HI) || m->product[1] != (r->form == SHORT ? 0 : RPT_LO) ||
        m->hilo[0] != (r->form >= MUL_NONE ? RPT_HI : 0) || m->hilo[1] != (r->form >= MUL_NONE ? RPT_LO : 0) ||
        r->data[0] != RPT_GUARD || r->data[3] != ~RPT_GUARD ||
        r->data[1] != (mask & STORE_HI ? RPT_HI : POISON_HI) ||
        r->data[2] != (mask & STORE_LO ? RPT_LO : POISON_LO) ||
        r->code_guard[0] != RPT_GUARD || r->code_guard[1] != ~RPT_GUARD)
        flags |= BAD_DATA;
    return flags;
}

static void visit(const struct rpt_packet *p, struct rpt_row *r)
{
    output[-1] = RPT_GUARD;
    output[0] = POISON_HI;
    output[1] = POISON_LO;
    output[2] = ~RPT_GUARD;
    __asm__ volatile("sync" ::: "memory");
    LIVE.wrapper = p->wrapper;
    LIVE.origin = p->origin;
    LIVE.phase = r->phase;
    LIVE.age = r->age;
    LIVE.sample.done = 0;
    ((void (*)(struct rpt_live *))(uintptr_t)RPT_CODE)(&LIVE);
    r->sample = LIVE.sample;
    for (unsigned i = 0; i < 4; ++i)
        r->data[i] = output[(int)i - 1];
    r->code_guard[0] = sp_image[-1];
    r->code_guard[1] = sp_image[LEAF_WORDS];
    r->sp_status = sp_regs[4];
    r->flags = grade_visit(p, r);
}

static void scope(struct accu_result *result, bool uncached)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct rpt_packet *const p = &REPORT;
    const unsigned profile = accu_test_argument();
    *p = (struct rpt_packet){
        .magic = RPT_MAGIC, .version = 1, .id = uncached ? RPT_UNCACHED_ID : RPT_CACHED_ID,
        .profile = profile, .expected = profile ? ROWS : FORMS * PHASES, .stride = sizeof p->rows[0],
        .wrapper = (RPT_CODE + RPT_WRAPPER) | (uncached ? 0x20000000u : 0),
        .target = RPT_LEAF, .output = RPT_OUTPUT,
    };
    p->before = observe();

    if (!accu_probe_claim_sp_video(result))
        return;
    data_cache_hit_writeback_invalidate((void *)(uintptr_t)(RPT_CODE + RPT_DATA_OFFSET - 4), 16);
    for (unsigned i = 0; i < LEAF_WORDS + 2; ++i)
        old_image[i] = sp_image[(int)i - 1];
    for (unsigned i = 0; i < 4; ++i)
        old_output[i] = output[(int)i - 1];
    accu_after_cleanup(capture);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if ((p->before.watch_lo & 3) || !accu_guard_rcp_origin(&p->origin) || !accu_probe_quiet_ntsc_video() ||
        (*ri & ~BANK) != RI_CONFIG || (sp_regs[4] & 0xd) != 1 || sp_regs[5] || sp_regs[6]) {
        p->flags = BAD_SETUP;
        return;
    }
    accu_install_code((void *)(uintptr_t)RPT_CODE, rpt_runner, RPT_CODE_BYTES);
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned cell = profile == 2 ? p->expected - 1 - i : i;
        const unsigned form = cell / PHASES % FORMS;
        if (i % PHASES == 0)
            install_leaf(form);
        struct rpt_row *const r = &p->rows[p->count++];
        r->form = form;
        r->phase = cell % PHASES;
        r->age = ages[cell / (PHASES * FORMS)];
        visit(p, r);
        p->flags |= r->flags;
    }
}

static void cached(struct accu_result *result) { scope(result, false); }
static void uncached(struct accu_result *result) { scope(result, true); }

static const struct accu_parameter_range ranges[] = {{1, 2, 1, "Two BANK launch ages in reciprocal order"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4172 = {.parameters = &parameters};
const struct accu_test_meta accu_meta_4173 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_sp_rdram_product_return_tests) = {
    {RPT_CACHED_ID, "sp.product-return-cached-rdram (CPU clocks)", cached,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4172},
    {RPT_UNCACHED_ID, "sp.product-return-uncached-rdram (CPU clocks)", uncached,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4173},
    {0},
};
