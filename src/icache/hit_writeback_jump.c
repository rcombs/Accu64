#include "cpu/count_phase.h"
#include "hit_writeback_jump_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <stddef.h>

enum {
    ID = 2533, MAGIC = 0x48574a31, /* HWJ1 */
    RI_BANK = 0x10000, RI_ENABLE = 0x20000, HSYNC = 2047, LEAP = 0x07ff07ff,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_TAG = 4, BAD_DATA = 8, BAD_MATCH = 16,
    I_VALID = 0x80, D_VALID = 0xc0, TAG_MASK = 0xffffffc0u,
    VISITS = 2, BANKS = 2, PAGES = 2, TEMPS = 2, OPS = 3, GAPS = 7,
    ARMS = BANKS * PAGES * TEMPS * OPS * GAPS, PHASES = 3, AGES = 2,
    ROWS = VISITS * AGES * PHASES * ARMS,
};
enum { NOP, CLEAN, DIRTY };
struct arm { unsigned bank, page, gap, op, cold; };
struct plan { uint32_t data, prime, cold, dirty, age, origin, phase; };
struct trace {
    uint32_t counts[6], launch, edge[2], ri[2], pre[4], post[4], old, prime, backing, done;
};
struct row {
    uint32_t arm, age, phase, visit, flags, cycles;
    struct trace trace;
};
struct packet {
    uint32_t magic, version, profile, count, expected, stride, flags, elapsed;
    uint32_t runner, helper, ret, target, data[BANKS], prime[PAGES], origin;
    uint32_t initial_ri, final_ri, hsync, leap, control, h_start, v_start;
    struct row rows[];
};

extern const uint32_t hwj_image[], hwj_end[], hwj_hop[], hwj_near[], hwj_return[], hwj_target[], hwj_cache[];
static const unsigned gaps[GAPS] = {2, 4, 8, 12, 16, 24, HWJ_SETTLED};
static const unsigned ages[AGES] = {384, 1024};
static const uint32_t operands[BANKS] = {HWJ_DATA_REMOTE, HWJ_DATA_SHARED};
static const uint32_t primers[PAGES] = {HWJ_PRIME_CODE, HWJ_PRIME_OTHER};
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;

#define PACKET ((volatile struct packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))
#define PHYS(address) ((address) & 0x1fffffffu)
#define PAGE(address) (PHYS(address) >> 11)
#define BANK(address) (PHYS(address) >> 20)

_Static_assert(sizeof(struct plan) == 28 && offsetof(struct plan, phase) == HWJ_PLAN_PHASE &&
               sizeof(struct trace) == HWJ_TRACE_SIZE && offsetof(struct trace, edge) == HWJ_EDGE &&
               offsetof(struct trace, pre) == HWJ_PRE && offsetof(struct trace, post) == HWJ_POST &&
               offsetof(struct trace, done) == HWJ_DONE && sizeof(struct row) == 116 &&
               offsetof(struct packet, rows) == 96 &&
               sizeof(struct packet) + ROWS * sizeof(struct row) <= ACCU_probe_packet_BYTES,
               "HWJ1 trace and scratch packet layout");
_Static_assert(HWJ_CODE >= ACCU_SCRATCH_BASE && HWJ_PRIME_OTHER - 0x20000000u + 32 <
               ACCU_SCRATCH_BASE + ACCU_SCRATCH_BYTES &&
               (HWJ_TARGET & 0x3fff) + 64 <= (HWJ_CODE & 0x3fff) &&
               (HWJ_CODE & 0x3fff) + HWJ_LIMIT <= 0x4000 &&
               (HWJ_TARGET & 31) == 0 && (HWJ_DATA_REMOTE & 0x7ff) == (HWJ_DATA_SHARED & 0x7ff) &&
               BANK(HWJ_DATA_REMOTE) != BANK(HWJ_TARGET) && BANK(HWJ_DATA_SHARED) == BANK(HWJ_TARGET) &&
               BANK(HWJ_PRIME_OTHER) == BANK(HWJ_TARGET) && PAGE(HWJ_PRIME_OTHER) != PAGE(HWJ_TARGET) &&
               PAGE(HWJ_DATA_SHARED) != PAGE(HWJ_PRIME_OTHER) && PAGE(HWJ_DATA_SHARED) != PAGE(HWJ_TARGET) &&
               PAGE(HWJ_PRIME_CODE) == PAGE(HWJ_TARGET),
               "HWJ1 trampoline indices and code/data pages");

typedef void worker(volatile struct trace *, const struct plan *);

static uint32_t pc(const uint32_t *label)
{
    return HWJ_CODE + ((uintptr_t)label - (uintptr_t)hwj_image);
}

static struct arm decode(unsigned index)
{
    return (struct arm){index / (PAGES * GAPS * OPS * TEMPS),
                        index / (GAPS * OPS * TEMPS) % PAGES,
                        index / (OPS * TEMPS) % GAPS, index / TEMPS % OPS, index % TEMPS};
}

static volatile uint32_t *word(uint32_t address)
{
    return (void *)(uintptr_t)(address | 0x20000000u);
}

static uint32_t seed(uint32_t address)
{
    return 0x31b0d42eu ^ (PHYS(address) * 13u);
}

static bool data_words(uint32_t data, bool initialize, bool publish)
{
    const uint32_t first = data - 16;
    bool valid = true;
    if (initialize)
        data_cache_hit_writeback_invalidate((void *)(uintptr_t)first, 48);
    for (unsigned i = 0; i < 12; ++i) {
        const uint32_t address = first + 4 * i;
        if (initialize)
            *word(address) = seed(address);
        else if (*word(address) != (publish && address == data ? HWJ_DIRTY_WORD : seed(address)))
            valid = false;
    }
    return valid;
}

static uint32_t tag(uint32_t address, unsigned state)
{
    return ((PHYS(address) & ~0xfffu) >> 4) | state;
}

static bool tags_valid(const volatile struct trace *t, struct arm arm)
{
    const uint32_t code[] = {HWJ_TARGET, pc(hwj_near), pc(hwj_return)};
    for (unsigned i = 0; i < sizeof code / sizeof *code; ++i) {
        const uint32_t expected = tag(code[i], I_VALID);
        const uint32_t pre = t->pre[i] & TAG_MASK;
        if ((i == 0 && arm.cold ? (pre & I_VALID) != 0 : pre != expected) ||
            (t->post[i] & TAG_MASK) != expected)
            return false;
    }
    const uint32_t expected = tag(operands[arm.bank], D_VALID);
    return (t->pre[3] & TAG_MASK) == expected && (t->post[3] & TAG_MASK) == expected;
}

static void measure(volatile struct row *r, uint32_t *patched)
{
    static const uint32_t nop = 0;
    const struct arm arm = decode(r->arm);
    const uint32_t data = operands[arm.bank], prime = primers[arm.page];
    const unsigned gap = gaps[arm.gap];
    const bool published = arm.op == DIRTY;
    const struct plan plan = {data, prime, arm.cold, arm.op != CLEAN, r->age, PACKET->origin, r->phase};

    if (*patched) {
        accu_install_code((void *)(uintptr_t)*patched, &nop, sizeof nop);
        *patched = 0;
    }
    if (arm.op != NOP) {
        *patched = gap <= HWJ_NEAR + 1 ? pc(hwj_near) + 4 * (HWJ_NEAR + 1 - gap) :
                   pc(hwj_hop) - 4 * (gap - HWJ_NEAR - 4);
        accu_install_code((void *)(uintptr_t)*patched, hwj_cache, sizeof nop);
    }
    data_words(data, true, false);
    ((worker *)HWJ_CODE)(&r->trace, &plan);

    const volatile struct trace *const t = &r->trace;
    uint32_t cycles;
    const uint32_t age = t->counts[2] - t->edge[1];
    const uint32_t half = t->counts[1] - t->counts[0] - 1;
    if (!t->done || !(t->edge[1] - t->edge[0]) || t->edge[1] - t->edge[0] > 96 ||
        age < r->age || age > r->age + 112 || t->counts[5] - t->edge[0] >= 1800 ||
        (t->ri[0] & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) ||
        t->ri[0] != t->ri[1] || ((t->ri[0] ^ PACKET->initial_ri) & ~RI_BANK) ||
        !accu_count_phase_cycles(t->counts, &cycles) || cycles > 512 ||
        (2 * ((t->counts[2] - plan.origin) % 3) + half) % 6 != r->phase ||
        t->launch - t->counts[2] > t->counts[3] - t->counts[2]) {
        r->flags |= BAD_PHASE;
    } else {
        r->cycles = cycles;
    }
    if (!tags_valid(t, arm))
        r->flags |= BAD_TAG;
    if (t->old != seed(data) || t->prime != seed(prime) ||
        t->backing != (published ? HWJ_DIRTY_WORD : seed(data)) || !data_words(data, false, published))
        r->flags |= BAD_DATA;
}

static int expected_cycles(struct arm arm, unsigned phase)
{
    static const uint8_t hot[OPS] = {129, 133, 139};
    static const uint8_t nop[PAGES][PHASES] = {{172, 173, 172}, {179, 180, 180}};
    static const uint8_t clean[PAGES][PHASES] = {{176, 176, 177}, {184, 183, 184}};
    static const uint8_t remote[PAGES][GAPS][PHASES] = {
        {{193, 194, 193}, {191, 191, 192}, {188, 188, 189}, {184, 185, 184},
         {182, 182, 183}, {182, 182, 183}, {182, 182, 183}},
        {{200, 201, 201}, {199, 198, 199}, {196, 195, 196}, {191, 192, 192},
         {190, 189, 190}, {190, 189, 190}, {190, 189, 190}},
    };
    static const uint8_t shared[GAPS][PHASES] = {
        {211, 212, 211}, {209, 209, 210}, {206, 206, 207}, {202, 203, 202},
        {199, 198, 198}, {193, 192, 193}, {193, 192, 193},
    };

    if (!arm.cold)
        return hot[arm.op];
    if (arm.op == NOP)
        return nop[arm.page][phase];
    if (arm.op == CLEAN)
        return clean[arm.page][phase];
    return arm.bank ? shared[arm.gap][phase] : remote[arm.page][arm.gap][phase];
}

static unsigned arm_index(unsigned bank, unsigned page, unsigned gap, unsigned op)
{
    return (((bank * PAGES + page) * GAPS + gap) * OPS + op) * TEMPS;
}

static unsigned witnessed_phase(const volatile struct row *const cells[ARMS])
{
    /* The two settled NOP cold jumps identify the clock residue with
       independent page histories. Count itself can have a different
       origin across boots and after other tests write it. */
    for (unsigned phase = 0; phase < PHASES; ++phase) {
        const unsigned primed = arm_index(0, 0, GAPS - 1, NOP) + 1;
        const unsigned displaced = arm_index(0, 1, GAPS - 1, NOP) + 1;
        if ((int)cells[primed]->cycles == expected_cycles(decode(primed), phase) &&
            (int)cells[displaced]->cycles == expected_cycles(decode(displaced), phase))
            return phase;
    }
    return PHASES;
}

static void score(struct accu_result *result, volatile struct packet *p)
{
    unsigned witnessed = 0;
    for (unsigned base = 0; base < p->count; base += ARMS) {
        const volatile struct row *cells[ARMS];
        uint32_t youngest[GAPS] = {0}, oldest[GAPS];
        for (unsigned gap = 0; gap < GAPS; ++gap)
            oldest[gap] = UINT32_MAX;
        for (unsigned i = base; i < base + ARMS; ++i) {
            const volatile struct row *const r = &p->rows[i];
            const struct arm arm = decode(r->arm);
            cells[r->arm] = r;
            const uint32_t lo = r->trace.counts[2] - r->trace.edge[1];
            const uint32_t hi = r->trace.counts[2] - r->trace.edge[0];
            if (lo > youngest[arm.gap])
                youngest[arm.gap] = lo;
            if (hi < oldest[arm.gap])
                oldest[arm.gap] = hi;
        }

        const unsigned phase = witnessed_phase(cells);
        if (phase == PHASES) {
            p->flags |= BAD_MATCH;
            continue;
        }
        witnessed |= 1u << phase;
        if (p->profile && ((base / ARMS + 1) % PHASES == 0)) {
            if (witnessed != (1u << PHASES) - 1)
                p->flags |= BAD_MATCH;
            witnessed = 0;
        }
        for (unsigned i = base; i < base + ARMS; ++i) {
            const volatile struct row *const r = &p->rows[i];
            const int expected = expected_cycles(decode(r->arm), phase);
            accu_timing_check(result, r->cycles, expected, expected);
            /* The final delay-slot stamp already includes the stall.
               The target's first stamp follows by zero or one Count. */
            accu_timing_check(result, r->trace.counts[3] - r->trace.launch, 0, 1);
        }

        for (unsigned gap = 0; gap < GAPS; ++gap) {
            if (youngest[gap] > oldest[gap]) {
                p->flags |= BAD_MATCH;
                continue;
            }
            int missed[BANKS][PAGES][OPS], expected[BANKS][PAGES][OPS];
            for (unsigned bank = 0; bank < BANKS; ++bank)
                for (unsigned page = 0; page < PAGES; ++page)
                    for (unsigned op = 0; op < OPS; ++op) {
                        const unsigned i = arm_index(bank, page, gap, op);
                        missed[bank][page][op] = (int)cells[i + 1]->cycles - (int)cells[i]->cycles;
                        expected[bank][page][op] = expected_cycles(decode(i + 1), phase) -
                                                   expected_cycles(decode(i), phase);
                    }

            /* Subtract each warm control before comparing either the
               writeback or the code-page history across cold visits. */
            for (unsigned bank = 0; bank < BANKS; ++bank) {
                for (unsigned page = 0; page < PAGES; ++page) {
                    const int interaction = expected[bank][page][DIRTY] - expected[bank][page][CLEAN];
                    accu_timing_check(result, missed[bank][page][DIRTY] - missed[bank][page][CLEAN],
                                      interaction, interaction);
                }
                for (unsigned op = 0; op < OPS; ++op) {
                    const int page_cost = expected[bank][1][op] - expected[bank][0][op];
                    accu_timing_check(result, missed[bank][1][op] - missed[bank][0][op],
                                      page_cost, page_cost);
                }
            }
            for (unsigned page = 0; page < PAGES; ++page) {
                const int bank_cost = expected[1][page][DIRTY] - expected[0][page][DIRTY];
                accu_timing_check(result, missed[1][page][DIRTY] - missed[0][page][DIRTY], bank_cost, bank_cost);
            }
        }
    }
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    const uint32_t start = TICKS_READ();
    const unsigned profile = accu_test_argument();
    const unsigned expected = VISITS * ARMS * (profile ? AGES * PHASES : 1);
    volatile struct packet *const p = PACKET;
    accu_probe_clear_buffers(ACCU_SCRATCH(probe_packet), sizeof(*p) + expected * sizeof(struct row));
    p->magic = MAGIC;
    p->version = 1;
    p->profile = profile;
    p->stride = sizeof(struct row);
    p->expected = expected;
    p->runner = HWJ_CODE;
    p->helper = pc(hwj_near);
    p->ret = pc(hwj_return);
    p->target = HWJ_TARGET + 16;
    for (unsigned i = 0; i < BANKS; ++i)
        p->data[i] = operands[i];
    for (unsigned i = 0; i < PAGES; ++i)
        p->prime[i] = primers[i];
    p->origin = start;
    p->initial_ri = *ri;
    if (!(p->initial_ri & RI_ENABLE) || accu_refresh_devices_busy() || !accu_probe_quiet_ntsc_video()) {
        p->flags |= BAD_SETUP;
        goto done;
    }
    /* Scanout has crossed the empty field and stopped. Shorten the
       horizontal period with ordinary refresh running. */
    vi[7] = HSYNC;
    vi[8] = LEAP;
    __asm__ volatile("sync" ::: "memory");
    p->control = vi[0];
    p->h_start = vi[9];
    p->v_start = vi[10];
    p->hsync = vi[7];
    p->leap = vi[8];
    const size_t bytes = (uintptr_t)hwj_end - (uintptr_t)hwj_image;
    if (bytes > HWJ_LIMIT || p->control || p->h_start || p->v_start != 0x03ff0000 ||
        p->hsync != HSYNC || p->leap != LEAP) {
        p->flags |= BAD_SETUP;
        goto done;
    }
    accu_install_code((void *)HWJ_CODE, hwj_image, bytes);
    accu_install_code((void *)HWJ_TARGET, hwj_target, 64);
    for (unsigned i = 0; i < PAGES; ++i) {
        data_cache_hit_writeback_invalidate(CachedAddr((void *)(uintptr_t)primers[i]), 4);
        *word(primers[i]) = seed(primers[i]);
    }

    uint32_t patched = 0;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned age = 0; age < (profile ? AGES : 1); ++age)
            for (unsigned phase = 0; phase < (profile ? PHASES : 1); ++phase)
                for (unsigned i = 0; i < ARMS; ++i) {
                    const unsigned index = visit ? ARMS - 1 - i : i;
                    volatile struct row *const r = &p->rows[p->count++];
                    r->arm = index;
                    r->age = ages[age];
                    r->phase = 2 * phase;
                    r->visit = visit;
                    measure(r, &patched);
                    p->flags |= r->flags;
                    if (!r->trace.done)
                        goto done;
                }
done:
    p->final_ri = *ri;
    if (p->count != expected || ((p->initial_ri ^ p->final_ri) & ~RI_BANK) ||
        vi[0] || accu_refresh_devices_busy())
        p->flags |= BAD_SETUP;
    p->elapsed = TICKS_READ() - start;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        score(result, p);
    if (p->flags)
        accu_exact(result, p->flags, 0);
    accu_probe_capture(ID, (const void *)p, sizeof(*p) + p->count * sizeof(struct row));
}

static const struct accu_parameter_range ranges[] = {{1, 1, 1, "All jump gaps, BANK ages and RCP phases"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2533 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_hit_writeback_jump_tests) = {
    {ID, "cpu.hit-writeback-before-cold-jump (CPU clocks)", test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2533},
    {0},
};
