#include "pi_address_return_layout.h"

#include "accu64.h"
#include "ai_setup.h"
#include "count_phase.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_test.h"
#include "rdp_vi.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"

#include <libdragon.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { TARGET_DRY, TARGET_PI_DRAM, TARGET_PI_CART, TARGET_PI_STATUS, TARGET_MI_INTR, TARGET_TRIPLE, TARGETS };

enum {
    ID = 2438, MAGIC = 0x50415231, /* PAR1 */
    PHASES = 6, PASSES = 4, AGED = 192, AGES = 2, USES = 2,
    COHORT = AGES * USES * TARGETS * PHASES, VISITS = PASSES * COHORT,
    REG_STATUS = 4, DOM1_LAT = 5, MI_PI = 0x10,
    PI_ACK = 2, PI_BUSY = 3, GUARD = 0x6152c3d7,
};
enum {
    PRP_ID = 2442, PRP_MAGIC = 0x50525031, /* PRP1 */
    PRP_GAPS = 4, PRP_REGS = TARGET_TRIPLE - TARGET_PI_DRAM, PRP_ORDERS = 5,
    PRP_DRY = 0, PRP_TRIPLE = 1, PRP_HEAD = 2, PRP_TAIL = PRP_HEAD + PRP_REGS,
    PRP_PAIR = PRP_TAIL + PRP_REGS * PRP_GAPS, PRP_CASES = PRP_PAIR + PRP_ORDERS * PRP_GAPS,
    PRP_VISITS = PRP_CASES * PHASES * PASSES,
};
enum { BAD_SETUP = 1, BAD_IRQ = 2, BAD_STAMP = 4, BAD_DATA = 8, BAD_VALUE = 16, BAD_RESTORE = 32 };

static volatile uint32_t *const pi = (void *)0xa4600000;
static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile const uint32_t *const mi = (void *)0xa4300008;
static volatile const uint32_t *const sp = (void *)0xa4040010;
static volatile const uint32_t *const dp = (void *)0xa410000c;
static volatile const uint32_t *const ai = (void *)0xa4500000;
static volatile const uint32_t *const si = (void *)0xa4800018;
static volatile const uint32_t *const ri = (void *)0xa4700010;

static const uint32_t target_addr[TARGETS] = {
    [TARGET_PI_DRAM] = 0xa4600000, [TARGET_PI_CART] = 0xa4600004, [TARGET_PI_STATUS] = 0xa4600010,
    [TARGET_MI_INTR] = 0xa4300008, [TARGET_TRIPLE] = 0xa4600010,
};
static const uint32_t domain[] = {0x40, 0x12, 0x07, 0x03};

static struct {
    uint32_t sr, dram, cart, domain[4];
    bool armed;
} saved;

struct bracket { uint32_t lo, hi; };
struct work {
    uint32_t source, age, address, phase;
    uint32_t stamp[6];
    struct bracket offer, raw, ack;
    uint32_t value[3], used, raw_mi, refresh_edge, refresh_phase;
};

struct row {
    uint32_t pass, kind, use, phase, flags, cycles;
    uint32_t beam_before, beam_after, ri_before, ri_after;
    uint32_t status_after, mi_after, dram_after, cart_after;
    struct work work;
};

struct packet {
    uint32_t magic, version, done, expected, flags, stride;
    uint32_t runner, offer, ack, body, source, dest, bytes;
    uint32_t control, h_start, v_start, width;
    uint32_t domain[4], elapsed, beam_after, h_after;
    struct row rows[PRP_VISITS];
};

extern const uint32_t par_image[], par_end[], par_body[], par_offer[], par_ack[];
#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define WORK (*(struct work *)PAR_LIVE)
#define PC(label) (PAR_CODE + 4 * ((label) - par_image))

_Static_assert(offsetof(struct work, stamp) == PAR_STAMPS && offsetof(struct work, offer) == PAR_OFFER &&
    offsetof(struct work, raw_mi) == PAR_RAW_MI && offsetof(struct work, refresh_edge) == PAR_RI_EDGE &&
    offsetof(struct work, refresh_phase) == PAR_RI_PHASE && sizeof(struct work) == PAR_LIVE_BYTES &&
    sizeof(struct row) == 148 && offsetof(struct packet, rows) == 96 &&
    sizeof REPORT <= ACCU_probe_packet_BYTES, "PAR1 wire layout");
_Static_assert((PAR_CODE & 0x3fff) == 0x2000 && (PAR_LIVE & 0x1fff) == 0x1c00 &&
    (PAR_DMA & 0x1fff) == 0x0800 && PAR_CODE >= ACCU_SCRATCH_BASE &&
    (PAR_DMA | 0x80000000) + PAR_BYTES + 32 < ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET,
    "disjoint hot code, work record and PI payload");

static uint32_t status(void)
{
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr) :: "memory");
    return sr;
}

static void set_status(uint32_t sr)
{
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr) : "memory");
}

static bool wait_idle(void)
{
    const uint32_t start = TICKS_READ();
    do {
        if (!(pi[REG_STATUS] & PI_BUSY))
            return true;
    } while (TICKS_READ() - start < PAR_LIMIT);
    return false;
}

static void restore(void)
{
    if (!saved.armed)
        return;
    if (!wait_idle())
        pi[REG_STATUS] = 1;
    pi[REG_STATUS] = PI_ACK;
    pi[0] = saved.dram;
    pi[1] = saved.cart;
    for (unsigned i = 0; i < 4; ++i)
        pi[DOM1_LAT + i] = saved.domain[i];
    dma_barrier();
    accu_probe_restore_video();
    saved.armed = false;
    set_status(saved.sr);
}

static bool prepare(void)
{
    if (!wait_idle() || (pi[REG_STATUS] & 15) || (*mi & MI_PI) ||
        (*sp & 0xd) != 1 || (*dp & 0x742) || (*si & 3) || ai[1] || (ai[3] & 0x80000000))
        return false;
    saved.sr = status();
    saved.dram = pi[0];
    saved.cart = pi[1];
    for (unsigned i = 0; i < 4; ++i)
        saved.domain[i] = pi[DOM1_LAT + i];
    set_status(saved.sr & ~1u);
    accu_probe_save_video();
    saved.armed = true;
    accu_on_cleanup(restore);

    if ((ai[3] & 0x40000000) && !accu_ai_finish_empty())
        return false;
    if (dfs_init(DFS_DEFAULT_LOCATION) != DFS_ESUCCESS || dfs_rom_size("/payload.bin") < 1024)
        return false;
    const uint32_t asset = dfs_rom_addr("/payload.bin") & 0x1fffffffu;
    if (asset < 0x10001000 || asset > 0x103fff00 || !wait_idle())
        return false;
    REPORT.source = (asset + 511u) & ~511u;
    pi[REG_STATUS] = PI_ACK;
    for (unsigned i = 0; i < 4; ++i)
        pi[DOM1_LAT + i] = domain[i];
    dma_barrier();
    for (unsigned i = 0; i < 4; ++i) {
        REPORT.domain[i] = pi[DOM1_LAT + i];
        if (REPORT.domain[i] != domain[i])
            return false;
    }

    vi[0] = 0;
    vi[1] = 0;
    vi[2] = 320;
    vi[3] = 1023;
    vi[5] = 0x03e52239;
    vi[6] = 525;
    vi[7] = 3093;
    vi[8] = 0x0c150c15;
    vi[11] = 0x000e0204;
    vi[12] = 512;
    vi[13] = 1024;
    vi[4] = 0;
    dma_barrier();
    if (!accu_vi_start_scanout(0x13016, 0, 0x002501ff))
        return false;
    REPORT.control = vi[0];
    REPORT.h_start = vi[9];
    REPORT.v_start = vi[10];
    REPORT.width = vi[2];
    return !REPORT.h_start && !(pi[REG_STATUS] & 15) && !(*mi & MI_PI);
}

static uint32_t load(unsigned base, unsigned dest, unsigned offset)
{
    return 0x8c000000u | base << 21 | dest << 16 | offset;
}

static void install(unsigned kind, bool use)
{
    uint32_t image[PAR_CODE_MAX / sizeof(uint32_t)];
    const size_t bytes = 4 * (par_end - par_image);
    memcpy(image, par_image, bytes);
    uint32_t *body = image + (par_body - par_image);
    if (kind == TARGET_TRIPLE) {
        body[0] = load(8, 2, 0);  /* lw v0,PI_DRAM_ADDR(t0) */
        body[1] = load(8, 3, 4);  /* lw v1,PI_CART_ADDR(t0) */
    }
    if (kind != TARGET_DRY)
        body[2] = load(5, 10, 0); /* lw t2,0(a1) across all single targets */
    if (use)
        body[3] |= 10u << 21;    /* xor t6,t2,t1, at the same consumer PC */
    accu_install_code((void *)PAR_CODE, image, bytes);
}

static bool values(const struct row *r)
{
    uint32_t first = PAR_SEED, second = PAR_SEED, final = PAR_SEED;
    switch (r->kind) {
    case TARGET_PI_DRAM:
        final = PAR_DMA + PAR_BYTES;
        break;
    case TARGET_PI_CART:
        final = REPORT.source + PAR_BYTES;
        break;
    case TARGET_TRIPLE:
        first = PAR_DMA + PAR_BYTES;
        second = REPORT.source + PAR_BYTES;
        /* Fall through to the common PI_STATUS readback. */
    case TARGET_PI_STATUS:
        final = r->status_after;
        break;
    case TARGET_MI_INTR:
        /* Preserve the full echo. Only the PI bit has an ordered transition. */
        final = r->work.value[2] & ~MI_PI;
        break;
    }
    return r->work.value[0] == first && r->work.value[1] == second &&
        r->work.value[2] == final && r->work.used == (PAR_XOR ^ (r->use ? final : 0));
}

static void sample(struct row *r, unsigned age, uint32_t address, const uint32_t *expected)
{
    volatile uint32_t *const data = (void *)(PAR_DMA | 0xa0000000);
    data_cache_hit_writeback_invalidate((void *)((PAR_DMA | 0x80000000) - 16), PAR_BYTES + 32);
    for (int i = -4; i < PAR_BYTES / 4 + 4; ++i)
        data[i] = GUARD;
    WORK = (struct work){.source = REPORT.source, .age = age, .address = address, .phase = r->phase};

    r->beam_before = vi[4];
    r->ri_before = *ri;
    if (((unsigned (*)(struct work *))PAR_CODE)(&WORK)) {
        r->flags = BAD_IRQ;
        return;
    }
    r->work = WORK;
    r->beam_after = vi[4];
    r->ri_after = *ri;
    r->status_after = pi[REG_STATUS];
    r->mi_after = *mi;
    r->dram_after = pi[0];
    r->cart_after = pi[1];

    if (r->status_after & 15 || r->mi_after & MI_PI || !(r->work.raw_mi & MI_PI))
        r->flags |= BAD_IRQ;
    if (r->dram_after != PAR_DMA + PAR_BYTES || r->cart_after != REPORT.source + PAR_BYTES)
        r->flags |= BAD_VALUE;
    if (!accu_count_phase_cycles(r->work.stamp, &r->cycles) ||
        2 * (r->work.stamp[2] % 3u) + (r->work.stamp[1] - r->work.stamp[0]) - 1 != r->phase ||
        r->work.stamp[0] - r->work.ack.hi < age || r->work.stamp[0] - r->work.ack.hi > age + 96 ||
        r->work.raw.hi - r->work.offer.lo > PAR_LIMIT ||
        r->work.ack.lo - r->work.raw.hi > 32)
        r->flags |= BAD_STAMP;
    for (int i = -4; i < PAR_BYTES / 4 + 4; ++i)
        if (data[i] != (i >= 0 && i < PAR_BYTES / 4 ? expected[i] : GUARD))
            r->flags |= BAD_DATA;
}

static bool pi_seed(uint32_t expected[PAR_BYTES / 4])
{
    const volatile uint32_t *const source = (void *)(REPORT.source | 0xa0000000);
    for (unsigned i = 0; i < PAR_BYTES / 4; ++i)
        expected[i] = source[i];
    if (wait_idle())
        return true;
    REPORT.flags = BAD_SETUP;
    return false;
}

static void measure(void)
{
    uint32_t expected[PAR_BYTES / 4];
    if (!pi_seed(expected))
        return;
    for (unsigned pass = 0; pass < PASSES && !(REPORT.flags & BAD_IRQ); ++pass)
        for (unsigned arm = 0; arm < TARGETS * USES && !(REPORT.flags & BAD_IRQ); ++arm) {
            const unsigned choice = pass & 1 ? TARGETS * USES - 1 - arm : arm;
            const unsigned kind = choice / USES, use = choice % USES;
            install(kind, use);
            for (unsigned i = 0; i < PHASES * AGES && !(REPORT.flags & BAD_IRQ); ++i) {
                const unsigned slot = pass & 1 ? PHASES * AGES - 1 - i : i;
                struct row *const r = &REPORT.rows[REPORT.done++];
                *r = (struct row){.pass = pass, .kind = kind, .use = use, .phase = slot / AGES};
                sample(r, slot % AGES ? AGED : 0, target_addr[kind], expected);
                if (!(r->flags & BAD_IRQ) && !values(r))
                    r->flags |= BAD_VALUE;
                REPORT.flags |= r->flags;
            }
        }
}

static int32_t cycles(unsigned pass, unsigned kind, unsigned use, unsigned phase, unsigned age)
{
    const unsigned pos = ((kind * USES + use) * PHASES + phase) * AGES + age;
    return REPORT.rows[pass * COHORT + (pass & 1 ? COHORT - 1 - pos : pos)].cycles;
}

static bool refresh_aligned(const struct row *r)
{
    const uint32_t opener = r->work.offer.lo - r->work.refresh_edge;
    return (r->work.refresh_phase & 0x20000) &&
           opener >= PAR_RI_AGE && opener <= PAR_RI_AGE + 32 &&
           r->ri_after == r->work.refresh_phase;
}

static __attribute__((noinline)) void score(struct accu_result *result)
{
    static const struct { int32_t lo, hi, use; } physical[TARGETS] = {
        [TARGET_DRY] = {5, 5, 0}, [TARGET_PI_DRAM] = {26, 27, 1},
        [TARGET_PI_CART] = {26, 27, 1}, [TARGET_PI_STATUS] = {26, 27, 1},
        [TARGET_MI_INTR] = {15, 16, 1}, [TARGET_TRIPLE] = {69, 70, 1},
    };
    for (unsigned i = 0; i < REPORT.done; ++i)
        accu_timing_in_range(refresh_aligned(&REPORT.rows[i]) ? 0 : -1, 0, 0);
    for (unsigned kind = 0; kind < TARGETS; ++kind)
        for (unsigned phase = 0; phase < PHASES; ++phase) {
            struct accu_result age_delta[USES][PASSES];
            for (unsigned age = 0; age < AGES; ++age) {
                struct accu_result absolute[USES][PASSES], use_delta[PASSES], paired[USES][PASSES];
                for (unsigned pass = 0; pass < PASSES; ++pass) {
                    const int32_t independent = cycles(pass, kind, 0, phase, age);
                    const int32_t dependent = cycles(pass, kind, 1, phase, age);
                    accu_timing(&use_delta[pass], dependent - independent,
                                physical[kind].use, physical[kind].use);
                    for (unsigned use = 0; use < USES; ++use) {
                        const int32_t value = use ? dependent : independent;
                        const int32_t cost = use ? physical[kind].use : 0;
                        accu_timing(&absolute[use][pass], value, physical[kind].lo + cost, physical[kind].hi + cost);
                        if (kind == TARGET_PI_CART || kind == TARGET_PI_DRAM) {
                            const unsigned other = kind == TARGET_PI_CART ? TARGET_PI_DRAM : TARGET_PI_STATUS;
                            accu_timing(&paired[use][pass], value - cycles(pass, other, use, phase, age), 0, 0);
                        } else if (kind == TARGET_TRIPLE) {
                            const int32_t singles = cycles(pass, TARGET_PI_DRAM, 0, phase, age) +
                                cycles(pass, TARGET_PI_CART, 0, phase, age) + cycles(pass, TARGET_PI_STATUS, use, phase, age)
                                - 2 * cycles(pass, TARGET_DRY, 0, phase, age);
                            accu_timing(&paired[use][pass], value - singles, -2, 2);
                        }
                        if (!age)
                            accu_timing(&age_delta[use][pass], value - cycles(pass, kind, use, phase, 1), 0, 0);
                    }
                }
                /* Four reciprocal visits keep the phase-specific pass
                   band and the isolated longer physical sample visible. */
                accu_timing_require(use_delta, PASSES, 3);
                for (unsigned use = 0; use < USES; ++use) {
                    accu_timing_require(absolute[use], PASSES, 3);
                    if (kind == TARGET_PI_CART || kind == TARGET_PI_DRAM || kind == TARGET_TRIPLE)
                        accu_timing_require(paired[use], PASSES, 3);
                }
            }
            for (unsigned use = 0; use < USES; ++use)
                accu_timing_require(age_delta[use], PASSES, 3);
        }
    accu_exact(result, REPORT.done, VISITS);
}

static void pi_report_begin(uint32_t magic, unsigned expected, uintptr_t offer, uintptr_t ack, uintptr_t body)
{
    memset(&REPORT, 0, offsetof(struct packet, rows));
    REPORT.magic = magic;
    REPORT.version = 2;
    REPORT.expected = expected;
    REPORT.stride = sizeof(struct row);
    REPORT.runner = PAR_CODE;
    REPORT.offer = offer;
    REPORT.ack = ack;
    REPORT.body = body;
    REPORT.dest = PAR_DMA;
    REPORT.bytes = PAR_BYTES;
}

static bool pi_report_finish(unsigned id, uint32_t start, struct accu_result *result)
{
    REPORT.beam_after = vi[4];
    REPORT.h_after = vi[9];
    if (saved.armed) {
        restore();
        if ((pi[REG_STATUS] & 15) || (*mi & MI_PI) || pi[0] != saved.dram ||
            pi[1] != saved.cart || status() != saved.sr || REPORT.h_after)
            REPORT.flags |= BAD_RESTORE;
        for (unsigned i = 0; i < 4; ++i)
            if (pi[DOM1_LAT + i] != saved.domain[i])
                REPORT.flags |= BAD_RESTORE;
    }
    REPORT.elapsed = TICKS_READ() - start;
    accu_probe_capture(id, &REPORT, offsetof(struct packet, rows) + REPORT.done * sizeof(struct row));
    if (REPORT.flags) {
        accu_exact(result, REPORT.flags, 0);
        return false;
    }
    accu_exact(result, REPORT.done, REPORT.expected);
    return REPORT.done == REPORT.expected;
}

static void pi_address_return(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    pi_report_begin(MAGIC, VISITS, PC(par_offer), PC(par_ack), PC(par_body));
    if (par_end - par_image > PAR_CODE_MAX / 4 || !prepare())
        REPORT.flags |= BAD_SETUP;
    else
        measure();
    if (pi_report_finish(ID, start, result))
        score(result);
}

#include "pi_register_pairs.inc"
#include "pi_posted_store.inc"

ACCU_TEST_TABLE(accu_pi_address_return_tests) = {
    {ID, "pi.address-register-return (CPU clocks)", pi_address_return, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {PRP_ID, "pi.register-pair-phase (CPU clocks)", pi_register_pairs, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    ACCU_EXPANSION_TEST(PAS_ID, "pi.command-after-posted-ram-store (Count)", pi_posted_store,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2460),
    {0},
};
