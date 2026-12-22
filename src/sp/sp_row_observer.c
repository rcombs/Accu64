#include "accu64.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "scratch_code.h"
#include "sp_row_observer_layout.h"
#include "test_policy.h"

#include <string.h>

enum {
    SOC_ID = 2537, SOC_MAGIC = 0x534f4331, /* SOC1 */
    SOC_ROWS = 97, SOC_ROW_BYTES = 8, SOC_PAYLOAD = SOC_ROWS * SOC_ROW_BYTES,
    SOC_DESC = (SOC_ROWS - 1) << 12 | (SOC_ROW_BYTES - 1),
    SOC_SOURCE = 0x540000, SOC_PAGE = 2048, SOC_BANK_BYTES = 4096,
    SOC_BANKS = 2, SOC_SPACINGS = 2, SOC_ORDERS = 2, SOC_OFFSETS = 3, SOC_PHASES = 2,
    SOC_GUARD_WORDS = 2, SOC_GUARD = 0x2bac2846,
    SOC_RI_ENABLE = 1u << 17, SOC_RI_BANK = 1u << 16, SOC_IP2 = 0x400, SOC_MI_SP = 1,
    SOC_STOPPED = SP_STATUS_HALTED | SP_STATUS_BROKE | (1 << 6),
    SOC_DMA = SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL,
    SOC_BAD_SETUP = 1, SOC_BAD_PHASE = 2, SOC_BAD_OBSERVER = 4, SOC_BAD_IRQ = 8,
    SOC_BAD_FINAL = 16, SOC_BAD_DATA = 32, SOC_BAD_TIMING = 64,
    SOC_BAD_MATCH = 128, SOC_BAD_POLLS = 256,
};
enum { SOC_CAUSE_ONLY, SOC_STATUS, SOC_CURSOR, SOC_MI, SOC_OBSERVERS };
enum { SOC_MEM, SOC_DRAM, SOC_RD_LEN, SOC_WR_LEN, SOC_SP_STATUS, SOC_FULL, SOC_BUSY };

struct soc_stamp { uint32_t lo, value, hi; };
struct soc_slot { struct soc_stamp tap, cause; };
struct soc_work {
    uint32_t edge[2], ri, opening[3], initial, prime, release[2], count, ri_close;
    struct soc_slot slot[SOC_SLOTS];
};
struct soc_plan { uint32_t phase, offset, reg, prime; };
struct soc_row {
    uint32_t order, phase, bank, padding, offset, observer, flags, ri_after;
    uint32_t mi, ack, pc, polls, done, terminal[7], errors, hash;
    struct soc_work work;
};
struct soc_packet {
    uint32_t magic, version, argument, stride, count, expected, flags, elapsed;
    uint32_t origin, source, local, descriptor, saved_mask, initial_ri, video[4];
    uint32_t release_pc, tap_pc, cause_pc, rsp_offer, rsp_poll, first_slot;
    struct soc_row rows[SOC_ORDERS * SOC_PHASES * SOC_BANKS * SOC_SPACINGS * SOC_OFFSETS * SOC_OBSERVERS];
};

enum {
    ACCU_soc_work_OFFSET = ACCU_grant_release_code_OFFSET + SOC_CODE_BYTES,
    ACCU_soc_work_BYTES = SOC_WORK_BYTES,
};
ACCU_SCRATCH_CHECK(soc_work, SOC_WORK_BYTES, 16);
_Static_assert(SOC_CODE_BYTES + SOC_WORK_BYTES <= ACCU_grant_release_code_BYTES,
               "SOC1 code and warm trace fit the existing scratch reservation");
_Static_assert(sizeof(struct soc_work) == SOC_WORK_BYTES &&
               sizeof(struct soc_slot) == SOC_SLOT_BYTES &&
               offsetof(struct soc_work, slot) == SOC_TRACE &&
               offsetof(struct soc_work, release) == SOC_RELEASE &&
               offsetof(struct soc_work, ri_close) == SOC_RI_CLOSE &&
               offsetof(struct soc_plan, prime) == SOC_PLAN_PRIME &&
               sizeof(struct soc_row) == 712 && offsetof(struct soc_packet, rows) == 96 &&
               sizeof(struct soc_packet) <= ACCU_probe_packet_BYTES, "SOC1 wire layout");
_Static_assert(SOC_LOCAL + SOC_PAYLOAD + SOC_GUARD_WORDS * 4 <= SOC_BANK_BYTES &&
               SOC_PRIME_LOCAL + (2 + SOC_GUARD_WORDS) * 4 < SOC_LOCAL - SOC_GUARD_WORDS * 4 &&
               SOC_SOURCE % SOC_PAGE == 0 && SOC_PRIME_LOCAL + 8 < SOC_PAGE &&
               SOC_PAYLOAD < SOC_PRIME_LOCAL, "SOC1 distinct local and source-page regions");

#define SOC_WORK (*(struct soc_work *)ACCU_SCRATCH(soc_work))
#define SOC_PACKET (*(struct soc_packet *)ACCU_SCRATCH(probe_packet))

extern const uint32_t accu_soc_cpu[], accu_soc_tap[], accu_soc_cause[], accu_soc_release[], accu_soc_sham[];
extern const uint32_t accu_soc_rsp[], accu_soc_rsp_end[], accu_soc_offer[], accu_soc_poll[], accu_soc_loop[];
static volatile uint32_t *const soc_sp = (void *)0xa4040000u;
static volatile uint32_t *const soc_local = (void *)0xa4000000u;
static volatile uint32_t *const soc_pc = (void *)0xa4080000u;
static volatile uint32_t *const soc_mi = (void *)0xa4300008u;
static volatile const uint32_t *const soc_ri = (void *)0xa4700010u;
static volatile const uint32_t *const soc_vi = (void *)0xa4400000u;

static uint32_t soc_word(unsigned word)
{
    return 0x68da2103u ^ (0x0010210fu * word);
}

static unsigned sp_pc(const uint32_t *word)
{
    return SOC_RSP_PC + ((uintptr_t)word - (uintptr_t)accu_soc_rsp);
}

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static bool soc_drain(void)
{
    const uint32_t start = TICKS_READ();
    while (soc_sp[SOC_SP_STATUS] & SOC_DMA)
        if (TICKS_READ() - start >= TICKS_FROM_MS(10))
            return false;
    return true;
}

static void soc_restore_devices(uint32_t mask)
{
    accu_probe_restore_sp_video();
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= ((mask & (1u << i)) ? 2u : 1u) << (2 * i);
    soc_mi[1] = command;
    sync_bus();
}

static void soc_restore(void)
{
    soc_restore_devices(SOC_PACKET.saved_mask);
}

static void soc_capture(struct accu_result *r)
{
    (void)r;
    struct soc_packet *const p = &SOC_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(SOC_ID, p, offsetof(struct soc_packet, rows) + p->count * sizeof p->rows[0]);
}

static uint32_t soc_instruction(const uint32_t *word, unsigned padding)
{
    const uint32_t instruction = *word;
    if (word == accu_soc_loop)
        return (instruction & 0xffff0000u) | ((instruction - padding) & 0xffff);
    return instruction;
}

static bool soc_stage(const struct soc_row *r)
{
    soc_sp[SOC_SP_STATUS] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                           SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    for (const uint32_t *insn = accu_soc_rsp; insn < accu_soc_rsp_end; ++insn)
        soc_local[(SOC_BANK_BYTES + sp_pc(insn)) / 4] = soc_instruction(insn, r->padding);
    for (unsigned bank = 0; bank < SOC_BANKS; ++bank) {
        const unsigned start = (bank * SOC_BANK_BYTES + SOC_LOCAL) / 4 - SOC_GUARD_WORDS;
        for (unsigned i = 0; i < SOC_PAYLOAD / 4 + 2 * SOC_GUARD_WORDS; ++i)
            soc_local[start + i] = SOC_GUARD;
    }
    soc_local[SOC_PRIME_LOCAL / 4 - 1] = soc_local[SOC_PRIME_LOCAL / 4 + 2] = SOC_GUARD;
    soc_local[SOC_IN_DRAM / 4] = SOC_SOURCE;
    soc_local[SOC_IN_LOCAL / 4] = SOC_LOCAL + r->bank * SOC_BANK_BYTES;
    soc_local[SOC_IN_LENGTH / 4] = SOC_DESC;
    soc_local[SOC_OUT_POLLS / 4] = 0;
    soc_local[SOC_OUT_DONE / 4] = 0;
    *soc_pc = SOC_RSP_PC;

    /* Start from the same published cursors and prime the source page.
       The uncached load in the CPU sampler opens it again after refresh. */
    soc_sp[SOC_MEM] = SOC_PRIME_LOCAL;
    soc_sp[SOC_DRAM] = SOC_SOURCE + SOC_PRIME_LOCAL;
    soc_sp[SOC_RD_LEN] = 7;
    sync_bus();
    return soc_drain() && !(*soc_mi & SOC_MI_SP);
}

static void soc_payload(struct soc_row *r)
{
    uint32_t hash = 2166136261u;
    for (unsigned bank = 0; bank < SOC_BANKS; ++bank) {
        const unsigned dst = (bank * SOC_BANK_BYTES + SOC_LOCAL) / 4;
        for (int i = -SOC_GUARD_WORDS; i < SOC_PAYLOAD / 4 + SOC_GUARD_WORDS; ++i) {
            const bool written = bank == r->bank && i >= 0 && i < SOC_PAYLOAD / 4;
            const uint32_t actual = soc_local[dst + i];
            r->errors += actual != (written ? soc_word(i) : SOC_GUARD);
            hash = (hash ^ actual) * 16777619u;
        }
    }
    r->hash = hash;
    for (const uint32_t *insn = accu_soc_rsp; insn < accu_soc_rsp_end; ++insn)
        r->errors += soc_local[(SOC_BANK_BYTES + sp_pc(insn)) / 4] != soc_instruction(insn, r->padding);
    r->errors += soc_local[SOC_IN_DRAM / 4] != SOC_SOURCE;
    r->errors += soc_local[SOC_IN_LOCAL / 4] != SOC_LOCAL + r->bank * SOC_BANK_BYTES;
    r->errors += soc_local[SOC_IN_LENGTH / 4] != SOC_DESC;
    r->errors += soc_local[SOC_PRIME_LOCAL / 4] != soc_word(SOC_PRIME_LOCAL / 4);
    r->errors += soc_local[SOC_PRIME_LOCAL / 4 + 1] != soc_word(SOC_PRIME_LOCAL / 4 + 1);
    r->errors += soc_local[SOC_PRIME_LOCAL / 4 - 1] != SOC_GUARD;
    r->errors += soc_local[SOC_PRIME_LOCAL / 4 + 2] != SOC_GUARD;
    if (r->errors)
        r->flags |= SOC_BAD_DATA;
}

static void soc_observations(struct soc_row *r)
{
    const struct soc_work *const w = &r->work;
    const unsigned release_age = w->release[0] - w->edge[1];
    const unsigned half = w->opening[1] - w->opening[0] - 1;
    const unsigned phase = 2 * (w->opening[2] % 3) + half;
    if ((w->ri & (SOC_RI_ENABLE | SOC_RI_BANK)) != (SOC_RI_ENABLE | SOC_RI_BANK) ||
        w->ri != r->ri_after || w->edge[1] - w->edge[0] > 60 ||
        release_age < SOC_AGE + 44 || release_age > SOC_AGE + 70 ||
        half > 1 || phase != r->phase || w->opening[2] - w->opening[0] != 4 ||
        w->release[1] - w->release[0] > 12 || w->prime != soc_word(SOC_PRIME_LOCAL / 4))
        r->flags |= SOC_BAD_PHASE;

    unsigned progress = SOC_SOURCE;
    bool active = false;
    for (unsigned i = 0; i < w->count; ++i) {
        const struct soc_slot *const s = &w->slot[i];
        const unsigned step = SOC_FIRST + i * SOC_PERIOD;
        const unsigned tap_age = s->tap.lo - w->release[0] - step;
        const unsigned cause_age = s->cause.lo - w->release[0] - step;
        if (tap_age < r->offset || tap_age > r->offset + 10 ||
            s->tap.hi - s->tap.lo > 24 || s->cause.hi - s->tap.hi >= SOC_PERIOD ||
            cause_age < SOC_CAUSE_OFFSET || cause_age > SOC_CAUSE_OFFSET + 10 ||
            s->cause.hi - s->cause.lo > 6 ||
            ((s->cause.value & SOC_IP2) && i + 1 != w->count))
            r->flags |= SOC_BAD_OBSERVER;

        if (r->observer == SOC_STATUS) {
            active |= (s->tap.value & SOC_DMA) == SP_STATUS_DMA_BUSY;
            if (s->tap.value & SP_STATUS_DMA_FULL)
                r->flags |= SOC_BAD_OBSERVER;
        } else if (r->observer == SOC_CURSOR) {
            const unsigned word = s->tap.value;
            if (!i && word == SOC_SOURCE + SOC_PRIME_LOCAL + 8)
                continue;
            if (word < progress || word > SOC_SOURCE + SOC_PAYLOAD || (word & 7))
                r->flags |= SOC_BAD_OBSERVER;
            active |= word >= SOC_SOURCE && word < SOC_SOURCE + SOC_PAYLOAD;
            progress = word;
        } else if (r->observer == SOC_CAUSE_ONLY && s->tap.value) {
            r->flags |= SOC_BAD_OBSERVER;
        }
    }
    if ((r->observer == SOC_STATUS || r->observer == SOC_CURSOR) && !active)
        r->flags |= SOC_BAD_OBSERVER;
    if (w->count < 2 || (w->initial & SOC_IP2) || !(w->slot[w->count - 1].cause.value & SOC_IP2) ||
        w->slot[w->count - 1].cause.hi - w->edge[0] >= 2400 ||
        !(r->mi & SOC_MI_SP) || (r->ack & SOC_MI_SP))
        r->flags |= SOC_BAD_IRQ;
}

static void soc_measure(struct soc_row *r)
{
    static const uint32_t regs[SOC_OBSERVERS] = {0, 0xa4040010, 0xa4040004, 0xa4300008};
    if (!soc_stage(r)) {
        r->flags |= SOC_BAD_SETUP;
        return;
    }

    const struct soc_plan plan = {
        r->phase, r->offset, regs[r->observer],
        0xa0000000u | (SOC_SOURCE + SOC_PRIME_LOCAL),
    };
    accu_install_code((void *)(uintptr_t)SOC_PACKET.tap_pc,
                      r->observer == SOC_CAUSE_ONLY ? accu_soc_sham : accu_soc_tap, 4);
    memset(&SOC_WORK, 0, sizeof SOC_WORK);
    void *const entry = ACCU_SCRATCH(grant_release_code);
    ((void (*)(struct soc_work *, const struct soc_plan *, void *))entry)(&SOC_WORK, &plan, entry);
    r->work = SOC_WORK;

    /* Leave the timed cadence behind before reading any further MMIO.
       The normal completion is the RSP's BREAK, followed by an SP ACK. */
    r->ri_after = r->work.ri_close;
    const unsigned n = r->work.count;
    if (!n || n > SOC_SLOTS || !(r->work.slot[n - 1].cause.value & SOC_IP2))
        soc_sp[SOC_SP_STATUS] = SP_WSTATUS_SET_HALT;
    if (n > SOC_SLOTS || !soc_drain()) {
        r->flags |= SOC_BAD_FINAL;
        return;
    }
    r->pc = *soc_pc;
    r->mi = *soc_mi;
    for (unsigned i = 0; i < sizeof r->terminal / sizeof *r->terminal; ++i)
        r->terminal[i] = soc_sp[i];
    soc_sp[SOC_SP_STATUS] = SP_WSTATUS_CLEAR_INTR;
    sync_bus();
    r->ack = *soc_mi;
    r->polls = soc_local[SOC_OUT_POLLS / 4];
    r->done = soc_local[SOC_OUT_DONE / 4];
    soc_observations(r);
    soc_payload(r);
    if ((r->terminal[SOC_SP_STATUS] & (SOC_STOPPED | SOC_DMA)) != SOC_STOPPED ||
        r->pc != sp_pc(accu_soc_rsp_end) - 4 || r->polls <= 1 || r->polls > SOC_MAX_POLLS ||
        r->done != SOC_DONE || r->terminal[SOC_MEM] != SOC_LOCAL + r->bank * SOC_BANK_BYTES + SOC_PAYLOAD ||
        r->terminal[SOC_DRAM] != SOC_SOURCE + SOC_PAYLOAD || r->terminal[SOC_BUSY] || r->terminal[SOC_FULL] ||
        r->terminal[SOC_RD_LEN] != 0xff8 || r->terminal[SOC_WR_LEN] != 0xff8)
        r->flags |= SOC_BAD_FINAL;
}

struct soc_band { int lo, hi; };

static struct soc_band soc_irq(const struct soc_row *r)
{
    const struct soc_work *const w = &r->work;
    return (struct soc_band){w->slot[w->count - 2].cause.lo - w->release[1],
                             w->slot[w->count - 1].cause.hi - w->release[0]};
}

static bool soc_match(const struct soc_row *a, const struct soc_row *b)
{
    const struct soc_work *const x = &a->work, *const y = &b->work;
    if (a->flags || b->flags || x->ri != y->ri ||
        x->release[0] - x->edge[1] > y->release[1] - y->edge[0] ||
        y->release[0] - y->edge[1] > x->release[1] - x->edge[0])
        return false;
    const unsigned n = x->count < y->count ? x->count : y->count;
    for (unsigned i = 0; i < n; ++i) {
        const int cause = (int)(x->slot[i].cause.lo - x->release[0]) -
                          (int)(y->slot[i].cause.lo - y->release[0]);
        const int tap = (int)(x->slot[i].tap.lo - x->release[0]) -
                        (int)(y->slot[i].tap.lo - y->release[0]);
        if (cause < -4 || cause > 4 || tap < -4 || tap > 4)
            return false;
    }
    return true;
}

static void soc_grade(struct soc_packet *p)
{
    /* Use each visit once. Poll counts are exact behavior witnesses.
       CPU IRQ times are Count intervals from separate Cause reads. */
    static const struct { unsigned base; int max_added; } polls[SOC_BANKS][SOC_SPACINGS] = {
        {{131, 1}, {90, 2}}, {{126, 3}, {86, 3}},
    };
    const unsigned arms = p->expected / (SOC_PHASES * SOC_ORDERS);
    for (unsigned start = 0; start < p->count; start += arms) {
        const struct soc_row *const group = &p->rows[start];
        for (unsigned cell = 0; cell < arms; cell += SOC_OBSERVERS) {
            const unsigned anchor = group->order ? arms - 1 - cell : cell;
            const struct soc_row *const baseline = &group[anchor];
            const unsigned spacing = baseline->padding / SOC_PAD_SLOTS;
            if (baseline->polls != polls[baseline->bank][spacing].base)
                p->flags |= SOC_BAD_POLLS;

            for (unsigned i = 0; i < SOC_OBSERVERS; ++i) {
                const struct soc_row *const row = &group[group->order ? anchor - i : anchor + i];
                if (row->flags)
                    continue;
                const struct soc_band irq = soc_irq(row);
                if (!accu_timing_overlaps(irq.lo, irq.hi, 888, 929))
                    p->flags |= SOC_BAD_TIMING;
                if (!row->observer)
                    continue;
                if (!soc_match(row, baseline)) {
                    p->flags |= SOC_BAD_MATCH;
                    continue;
                }
                const struct soc_band sham = soc_irq(baseline);
                if (!accu_timing_overlaps(irq.lo - sham.hi, irq.hi - sham.lo, -16, 20))
                    p->flags |= SOC_BAD_TIMING;

                /* A non-SP read reproduces the sham poll count. The two
                   SP register reads can delay retirement by more polls
                   in IMEM. Preserve the measured offset-dependent range. */
                const int delta = (int)row->polls - (int)baseline->polls;
                const bool sp_read = row->observer == SOC_STATUS || row->observer == SOC_CURSOR;
                const int max_polls = polls[row->bank][spacing].max_added;
                if (sp_read ? delta < 1 || delta > max_polls : delta != 0)
                    p->flags |= SOC_BAD_POLLS;
            }
        }
    }
}

static void soc_test(struct accu_result *r)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(r, ACCU_SKIP_TV_REGION);
        return;
    }
    uint32_t *const source = accu_expansion_workspace(SOC_SOURCE, SOC_PAGE);
    if (!source) {
        accu_skip(r, ACCU_SKIP_RUNTIME_CONFIG);
        return;
    }
    const uint32_t mask = soc_mi[1];
    if (!accu_probe_claim_sp_video(r))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    struct soc_packet *const p = &SOC_PACKET;
    memset(p, 0, offsetof(struct soc_packet, rows));
    p->magic = SOC_MAGIC;
    p->version = 2;
    p->argument = accu_test_argument();
    p->stride = sizeof(struct soc_row);
    p->source = SOC_SOURCE;
    p->local = SOC_LOCAL;
    p->descriptor = SOC_DESC;
    p->saved_mask = mask;
    p->elapsed = TICKS_READ();
    const unsigned phases = SOC_PHASES;
    const unsigned offsets = SOC_OFFSETS;
    const unsigned arms = SOC_BANKS * SOC_SPACINGS * offsets * SOC_OBSERVERS;
    p->expected = SOC_ORDERS * phases * arms;
    accu_on_cleanup(soc_restore);
    accu_after_cleanup(soc_capture);
    if (!accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy()) {
        p->flags = SOC_BAD_SETUP;
        goto done;
    }
    p->video[0] = soc_vi[0];
    p->video[1] = soc_vi[9];
    p->video[2] = soc_vi[10];
    p->video[3] = soc_vi[7];
    p->initial_ri = *soc_ri;
    if (p->video[0] || p->video[1] || p->video[2] != 0x03ff0000 ||
        p->video[3] != REFRESH_NTSC_TOTAL || !(p->initial_ri & SOC_RI_ENABLE)) {
        p->flags = SOC_BAD_SETUP;
        goto done;
    }
    soc_mi[1] = 0x555;
    soc_mi[1] = 2;
    for (unsigned i = 0; i < SOC_PAGE / 4; ++i)
        source[i] = soc_word(i);
    data_cache_hit_writeback_invalidate(source, SOC_PAGE);
    const uintptr_t entry = (uintptr_t)ACCU_SCRATCH(grant_release_code);
    accu_install_code((void *)entry, accu_soc_cpu, SOC_CODE_BYTES);
    p->release_pc = entry + ((uintptr_t)accu_soc_release - (uintptr_t)accu_soc_cpu);
    p->tap_pc = entry + ((uintptr_t)accu_soc_tap - (uintptr_t)accu_soc_cpu);
    p->cause_pc = entry + ((uintptr_t)accu_soc_cause - (uintptr_t)accu_soc_cpu);
    p->rsp_offer = sp_pc(accu_soc_offer);
    p->rsp_poll = sp_pc(accu_soc_poll);
    p->first_slot = SOC_FIRST;
    p->origin = TICKS_READ();
    for (unsigned phase = 0; phase < phases; ++phase) {
        for (unsigned pass = 0; pass < SOC_ORDERS; ++pass) {
            const unsigned order = pass ^ (p->argument == 2);
            for (unsigned visit = 0; visit < arms; ++visit) {
                const unsigned cell = order ? arms - 1 - visit : visit;
                struct soc_row *const row = &p->rows[p->count++];
                *row = (struct soc_row){
                    .order = order, .phase = 2 * (phase + 1),
                    .bank = cell / (SOC_OBSERVERS * offsets * SOC_SPACINGS),
                    .padding = cell / (SOC_OBSERVERS * offsets) % SOC_SPACINGS * SOC_PAD_SLOTS,
                    .offset = cell / SOC_OBSERVERS % offsets * 3, .observer = cell % SOC_OBSERVERS,
                };
                soc_measure(row);
                p->flags |= row->flags;
                if ((row->flags & SOC_BAD_SETUP) || (soc_sp[SOC_SP_STATUS] & SOC_DMA))
                    goto done;
            }
        }
    }
done:
    if (p->count != p->expected)
        p->flags |= SOC_BAD_SETUP;
    else
        soc_grade(p);
    accu_exact_scored(r, p->flags, SOC_BAD_TIMING);
}

static const struct accu_parameter_range soc_ranges[] = {
    {1, 1, 1, "Observer offsets and both launch phases"},
    {2, 2, 1, "Observer offsets and both launch phases, reverse first"},
};
static const struct accu_parameters soc_parameters = {
    .ranges = soc_ranges, .range_count = sizeof soc_ranges / sizeof *soc_ranges,
};
const struct accu_test_meta accu_meta_2537 = {.parameters = &soc_parameters};

ACCU_TEST_TABLE(accu_sp_row_observer_tests) = {
    ACCU_EXPANSION_TEST(SOC_ID, "sp.dma-row-observer-cadence (Count)", soc_test,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2537),
    {0},
};

#include "sp_imem_fetch_alignment.inc"
#include "sp_fixed_work_register.inc"
