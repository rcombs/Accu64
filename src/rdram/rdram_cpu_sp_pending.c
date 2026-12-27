#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_cpu_sp_pending.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>

enum {
    ID = 4023, MAGIC = 0x43535031, /* CSP1 */
    OWNER = 0x1d1000, PAGE_A = 0x1d0000, PAGE_B = 0x1d0800, PRIME = 0x1d2040,
    CPU_OFFSET = 0x280, SP_OFFSET = 0x2c0, OLD = 0x69784219, PRIME_TAG = 0x37fd549b,
    CPU_TAG = 0xab421cd3, SP_TAG = 0xb921af64, SP_SECOND = 0x392ed5c8,
    NEW_TAG = 0x49c07e15, NEW_SECOND = 0x5c26a61f,
    OWNER_TAG = 0x573f1000, RI_BANK = 0x10000, REFRESH_ENABLED = 0x20000,
    DPC_BUSY = 0x740, PEER_IRQ = 0x21, ROWS = 1296, COMPACT_ROWS = 36, WAIT_LIMIT = 4096, EARLY = 1, LATE = 96,
};
enum { EMPTY, ACTIVE, COMPLETED };
enum { DEMAND, SOLO, DRY, MARKER, DONOR };
enum { BAD_SETUP = 1, BAD_CLOCK = 2, BAD_SP = 4, BAD_TAG = 8, BAD_ORDER = 16 };

struct plan {
    uint32_t target, age, owner, prime, origin, phase, probe, probe_age, order, settle;
};
struct clock {
    uint32_t epoch, owner_lo, owner_hi, release_lo, release_hi, issue, returned, value, prime;
    uint32_t drain_lo, drain_hi, drain_status, probe_lo, probe_hi, probe_value;
    uint32_t order_lo, order_hi, order_status, open_second, open_third;
};
struct schedule {
    uint32_t mode, owner, geometry, swap, phase, order, write;
    uint32_t offer_wait, tap_wait, cpu_age, probe_page, probe_age;
};
struct visit {
    struct schedule key;
    uint32_t cpu, source, probe;
    struct clock clock;
    uint32_t full, tail, follower, tap_status;
    uint32_t ri_before, ri_after, beam, status, cursor, length, dpc, mi, data0, data1, flags;
};
struct packet {
    uint32_t magic, version, profile, count, flags, stride, origin, h, v, control;
    uint32_t cpu_pc, release_pc, rsp_offer_pc, rsp_tap_pc, owner, prime, elapsed;
    struct visit visits[ROWS];
};

#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define ARRAY_COUNT(array) (sizeof(array) / sizeof *(array))
#define REG(addr) (*(volatile uint32_t *)(uintptr_t)(addr))
#define UNCACHED(physical) (0xa0000000u | (physical))
#define CODE ACCU_SCRATCH_ARRAY(grant_inc_code, uint32_t)

_Static_assert(offsetof(struct clock, open_third) == CSP_OPEN_THIRD &&
               offsetof(struct plan, settle) == CSP_PLAN_SETTLE &&
               sizeof(struct visit) == 200 && sizeof PACKET <= ACCU_probe_packet_BYTES &&
               CSP_RSP_OWNER + CSP_OWNER_BYTES < CSP_RSP_FOLLOW, "CSP1 worker and packet layout");

extern const uint32_t accu_csp_cpu[], accu_csp_cpu_end[], accu_csp_cpu_open[], accu_csp_cpu_load[];
extern const uint32_t accu_csp_rsp[], accu_csp_rsp_end[], accu_csp_rsp_offer[], accu_csp_rsp_tap[];
extern const uint32_t accu_csp_rsp_offer_gate[], accu_csp_rsp_tap_gate[];

static volatile uint32_t *const dmem = (void *)0xa4000000u, *const imem = (void *)0xa4001000u;
static volatile uint32_t *const sp = (void *)0xa4040000u, *const dpc = (void *)0xa4100000u;
static volatile uint32_t *const vi = (void *)0xa4400000u;

static inline void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static void seed(void)
{
    for (unsigned i = 0; i < CSP_OWNER_BYTES / 4; ++i)
        REG(UNCACHED(OWNER + i * 4)) = OWNER_TAG + i;
    REG(UNCACHED(OWNER - 4)) = OLD;
    REG(UNCACHED(OWNER + CSP_OWNER_BYTES)) = OLD;
    REG(UNCACHED(PRIME)) = PRIME_TAG;
    const unsigned pages[] = {PAGE_A, PAGE_B};
    for (unsigned i = 0; i < ARRAY_COUNT(pages); ++i) {
        const unsigned c = pages[i] + CPU_OFFSET;
        const unsigned s = pages[i] + SP_OFFSET;
        REG(UNCACHED(c - 4)) = OLD;
        REG(UNCACHED(c)) = CPU_TAG;
        REG(UNCACHED(c + 4)) = OLD;
        REG(UNCACHED(s - 4)) = OLD;
        REG(UNCACHED(s)) = SP_TAG;
        REG(UNCACHED(s + 4)) = SP_SECOND;
        REG(UNCACHED(s + 8)) = OLD;
    }
    fence();
}

static bool stage(const struct visit *r)
{
    const struct schedule *const k = &r->key;
    const unsigned halt = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                          SP_WSTATUS_CLEAR_INTR_BREAK | SP_WSTATUS_CLEAR_SIG0 |
                          SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SIG2;
    sp[4] = halt;
    REG(0xa4080000u) = 0;
    unsigned offer = accu_csp_rsp_offer - accu_csp_rsp;
    imem[offer] = k->mode == SOLO ? 0 : k->write ? 0x40851800u : *accu_csp_rsp_offer; /* MTC0 r5,WR_LEN. */
    unsigned tap = accu_csp_rsp_tap - accu_csp_rsp;
    for (unsigned i = 0; i < 4; ++i)
        imem[tap + i] = k->mode == DONOR ? (9 + i) << 11 | 0x25u : accu_csp_rsp_tap[i];
    uint32_t *const load = CODE + (accu_csp_cpu_load - accu_csp_cpu);
    *(volatile uint32_t *)UncachedAddr(load) = k->mode == DRY ? 0x00001825u : *accu_csp_cpu_load;
    fence();
    inst_cache_hit_invalidate(load, sizeof *load);

    dmem[CSP_RSP_SOURCE / 4] = r->source;
    /* Each delay unit enters the same IMEM slide three instructions
       earlier. The offer and observation PCs never move. */
    dmem[CSP_RSP_OFFER_ENTRY / 4] = 4 * (accu_csp_rsp_offer_gate - accu_csp_rsp - 3 * k->offer_wait);
    dmem[CSP_RSP_TAP_ENTRY / 4] = 4 * (accu_csp_rsp_tap_gate - accu_csp_rsp - 3 * k->tap_wait);
    dmem[CSP_RSP_QWORD / 4] = CSP_RSP_FOLLOW;
    for (unsigned i = CSP_RSP_OWNER / 4 - 1; i <= (CSP_RSP_OWNER + CSP_OWNER_BYTES) / 4; ++i)
        dmem[i] = OLD;
    for (unsigned i = CSP_RSP_FOLLOW / 4 - 1; i <= CSP_RSP_FOLLOW / 4 + 2; ++i)
        dmem[i] = OLD;
    if (k->write) {
        REG(UNCACHED(r->source)) = SP_TAG;
        REG(UNCACHED(r->source + 4)) = SP_SECOND;
        dmem[CSP_RSP_FOLLOW / 4] = NEW_TAG;
        dmem[CSP_RSP_FOLLOW / 4 + 1] = NEW_SECOND;
    }
    for (unsigned i = 0; i < 4; ++i)
        dmem[CSP_RSP_RECORD / 4 + i] = OLD;
    sp[0] = CSP_RSP_OWNER;
    sp[1] = OWNER;
    fence();
    if (k->owner == COMPLETED) {
        sp[2] = CSP_OWNER_BYTES - 1;
        fence();
        const uint32_t start = TICKS_READ();
        while (sp[6] && TICKS_READ() - start < WAIT_LIMIT) {}
        if (sp[6])
            return false;
    }
    return !(sp[4] & (SP_STATUS_DMA_FULL | SP_STATUS_DMA_BUSY));
}

static unsigned finish(struct visit *r, uint32_t origin)
{
    const struct schedule *const k = &r->key;
    const struct clock *const c = &r->clock;
    const unsigned status_mask = SP_STATUS_HALTED | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL;
    const bool released = (r->status & status_mask) == SP_STATUS_HALTED;
    const bool read_follower = k->mode != SOLO && !k->write;
    const uint32_t owner_tail = k->owner == EMPTY ? OLD : OWNER_TAG + CSP_OWNER_BYTES / 4 - 1;
    const unsigned follow = CSP_RSP_FOLLOW / 4;
    unsigned flags = 0;
    if (!released || (c->drain_status & status_mask) != SP_STATUS_HALTED || (r->mi & PEER_IRQ) ||
        (r->dpc & DPC_BUSY) || (k->mode != SOLO && r->cursor != r->source + 8))
        flags |= BAD_SP;
    const uint32_t half = c->open_second - c->epoch - 1;
    if (half > 1 || c->open_third - c->epoch != 4 ||
        2 * ((c->open_third - origin) % 3) + half != k->phase ||
        c->prime != (PRIME_TAG ^ CSP_CONSUME) ||
        (r->ri_before & ~RI_BANK) != (r->ri_after & ~RI_BANK) || !(r->ri_before & REFRESH_ENABLED) ||
        c->issue - c->release_hi - k->cpu_age > 8 || c->returned - c->issue > WAIT_LIMIT)
        flags |= BAD_CLOCK;

    if (k->mode == DRY && c->value != CSP_CONSUME)
        flags |= BAD_TAG;
    if (k->mode != MARKER && k->mode != DRY) {
        const uint32_t value = c->value ^ CSP_CONSUME;
        if ((!k->write && value != CPU_TAG) || (k->write && value != SP_TAG && value != NEW_TAG))
            flags |= BAD_TAG;
        if (k->write && ((k->order == CSP_CPU_FIRST && value != SP_TAG) ||
                         (k->order == CSP_SP_FIRST && value != NEW_TAG)))
            flags |= BAD_ORDER;
    }
    if (k->order == CSP_CPU_FIRST &&
        (c->order_lo - c->returned > 8 || (c->order_status & SP_STATUS_SIG0)))
        flags |= BAD_ORDER;
    if (k->order == CSP_SP_FIRST &&
        (c->issue - c->order_hi > 70 || (c->order_status & status_mask) != SP_STATUS_HALTED ||
         !(c->order_status & SP_STATUS_SIG2)))
        flags |= BAD_ORDER;
    if (r->probe && (c->probe_lo - c->release_hi - k->probe_age > 8 ||
        c->probe_hi - c->probe_lo > WAIT_LIMIT ||
        (c->probe_value ^ CSP_CONSUME) != (k->probe_page ? SP_TAG : CPU_TAG)))
        flags |= BAD_TAG;
    if (!released)
        return flags;

    r->full = dmem[CSP_RSP_RECORD / 4];
    r->tail = dmem[CSP_RSP_RECORD / 4 + 1];
    r->follower = dmem[CSP_RSP_RECORD / 4 + 2];
    r->tap_status = dmem[CSP_RSP_RECORD / 4 + 3];
    r->data0 = dmem[follow];
    r->data1 = dmem[follow + 1];
    if (k->mode != DONOR &&
        (r->full > 1 || (r->tail != OLD && r->tail != owner_tail) ||
         (r->follower != (k->write ? NEW_TAG : OLD) && !(read_follower && r->follower == SP_TAG)) ||
         (r->tap_status & (SP_STATUS_SIG0 | SP_STATUS_SIG1 | SP_STATUS_SIG2)) !=
             (SP_STATUS_SIG0 | SP_STATUS_SIG1)))
        flags |= BAD_TAG;
    if (k->owner == COMPLETED && k->mode != DONOR && r->tail != owner_tail)
        flags |= BAD_TAG;
    if (k->owner == ACTIVE && k->mode == DEMAND && !k->write && !k->probe_age) {
        /* These deliberate checkpoints score the old DMA's queued
           follower and its eventual first word as separate facts.
           CPU load return does not determine either verdict. */
        if ((k->tap_wait == EARLY && (!r->full || r->tail != OLD || r->follower != OLD)) ||
            (k->tap_wait == LATE && (r->full || r->tail != owner_tail || r->follower != SP_TAG)))
            flags |= BAD_ORDER;
    }
    if (r->data0 != (k->write ? NEW_TAG : read_follower ? SP_TAG : OLD) ||
        r->data1 != (k->write ? NEW_SECOND : read_follower ? SP_SECOND : OLD) ||
        dmem[follow - 1] != OLD || dmem[follow + 2] != OLD ||
        dmem[CSP_RSP_OWNER / 4 - 1] != OLD ||
        dmem[(CSP_RSP_OWNER + CSP_OWNER_BYTES) / 4] != OLD)
        flags |= BAD_TAG;
    for (unsigned i = 0; i < CSP_OWNER_BYTES / 4; ++i)
        if (dmem[CSP_RSP_OWNER / 4 + i] != (k->owner == EMPTY ? OLD : OWNER_TAG + i))
            flags |= BAD_TAG;
    if (REG(UNCACHED(r->source - 4)) != OLD || REG(UNCACHED(r->source + 8)) != OLD ||
        REG(UNCACHED(r->source)) != (k->write ? NEW_TAG : SP_TAG) ||
        REG(UNCACHED(r->source + 4)) != (k->write ? NEW_SECOND : SP_SECOND) ||
        REG(UNCACHED(OWNER - 4)) != OLD || REG(UNCACHED(OWNER + CSP_OWNER_BYTES)) != OLD)
        flags |= BAD_TAG;
    if (!k->write && (REG(UNCACHED(r->cpu - 4)) != OLD || REG(UNCACHED(r->cpu + 4)) != OLD))
        flags |= BAD_TAG;
    return flags;
}

static void visit(struct packet *p, struct schedule k)
{
    if (p->count == ROWS)
        p->flags |= BAD_SETUP;
    if (p->flags)
        return;
    struct visit *const r = &p->visits[p->count++];
    r->key = k;
    const unsigned first = k.swap ? PAGE_B : PAGE_A;
    const unsigned second = !k.geometry ? first : k.swap ? PAGE_A : PAGE_B;
    r->source = second + SP_OFFSET;
    r->cpu = k.write ? r->source : first + CPU_OFFSET;
    r->probe = k.probe_age ? k.probe_page ? r->source : r->cpu : 0;
    if (!stage(r)) {
        p->flags |= r->flags = BAD_SETUP;
        return;
    }
    r->beam = vi[4];
    r->ri_before = REG(0xa4700010u);
    const struct plan plan = {
        .target = k.mode == MARKER ? 0xa4040010u : UNCACHED(r->cpu),
        .age = k.cpu_age, .owner = k.owner == ACTIVE, .prime = UNCACHED(PRIME),
        .origin = p->origin, .phase = k.phase, .probe = r->probe ? UNCACHED(r->probe) : 0,
        .probe_age = k.probe_age, .order = k.order,
        .settle = k.probe_age ? k.probe_age - 35 : 540,
    };
    typedef void (*worker)(const struct plan *, struct clock *, const void *);
    ((worker)(uintptr_t)CODE)(&plan, &r->clock, CODE);
    r->ri_after = REG(0xa4700010u);
    r->status = sp[4];
    r->cursor = sp[1];
    r->length = sp[k.write ? 3 : 2];
    r->dpc = dpc[3];
    r->mi = REG(0xa4300008u);
    r->flags = finish(r, p->origin);
    p->flags |= r->flags;
    if (k.write) {
        REG(UNCACHED(r->source)) = SP_TAG;
        REG(UNCACHED(r->source + 4)) = SP_SECOND;
        fence();
    }
}

static unsigned order_index(unsigned i, unsigned n, bool reverse)
{
    return reverse ? n - i - 1 : i;
}

static void controls(struct packet *p, struct schedule k, bool compact)
{
    /* Permit the second requester only after status demonstrates that
       the first is already finished. Place the later offer near age 250
       in each direction, then probe both exact physical words. */
    const bool reverse = p->profile == 2;
    for (unsigned i = 0; i < 2; ++i) {
        const bool sp_first = order_index(i, 2, reverse);
        k.owner = EMPTY;
        k.mode = DEMAND;
        k.order = sp_first ? CSP_SP_FIRST : CSP_CPU_FIRST;
        k.offer_wait = sp_first ? 8 : 104;
        k.tap_wait = 1;
        k.cpu_age = sp_first ? 258 : 36;
        for (unsigned q = 0; q < (compact ? 1u : 2u); ++q) {
            k.probe_page = order_index(q, 2, reverse);
            k.probe_age = 430;
            visit(p, k);
            if (!compact) {
                k.probe_age = 470;
                visit(p, k);
            }
        }
        if (!compact) {
            k.probe_age = 0;
            k.probe_page = 0;
            k.tap_wait = 7;
            visit(p, k);
            k.tap_wait = 19;
            visit(p, k);
        }
        if (!k.geometry) {
            k.write = true;
            k.probe_age = 0;
            k.probe_page = 0;
            visit(p, k);
            k.write = false;
        }
    }
}

static void compare(struct packet *p, struct schedule k, bool compact)
{
    static const uint8_t waits[] = {EARLY, 7, 19, 33, 57};
    static const unsigned centers[] = {138, 169, 200};
    const bool reverse = p->profile == 2;
    for (unsigned way = 0; way < 2; ++way) {
        const bool sp_first = order_index(way, 2, reverse);
        for (unsigned cut = 0; cut < (compact ? 1u : ARRAY_COUNT(centers)); ++cut) {
            const unsigned center = centers[compact ? 1 : order_index(cut, ARRAY_COUNT(centers), reverse)];
            k.cpu_age = sp_first ? center + 10 : center - 14;
            k.offer_wait = ((center - 13) * 4 / 9) + (sp_first ? -5 : 5);
            k.tap_wait = 19;
            k.owner = ACTIVE;
            k.mode = DONOR;
            visit(p, k);
            k.mode = DEMAND;
            for (unsigned t = 0; t < (compact ? 1u : ARRAY_COUNT(waits)); ++t) {
                k.tap_wait = waits[compact ? 0 : order_index(t, ARRAY_COUNT(waits), reverse)];
                visit(p, k);
            }
            k.tap_wait = LATE;
            visit(p, k);
            if (compact)
                continue;
            k.tap_wait = EARLY;
            for (unsigned q = 0; q < 2; ++q) {
                k.probe_page = order_index(q, 2, reverse);
                k.probe_age = 430;
                visit(p, k);
                k.probe_age = 470;
                visit(p, k);
            }
            k.probe_age = 0;
            k.probe_page = 0;
            k.tap_wait = 19;
            k.owner = EMPTY;
            visit(p, k);
            k.owner = COMPLETED;
            visit(p, k);
            k.owner = ACTIVE;
            k.mode = SOLO;
            visit(p, k);
            k.owner = EMPTY;
            visit(p, k);
            k.owner = ACTIVE;
            k.mode = DRY;
            visit(p, k);
            if (!k.geometry) {
                k.mode = DEMAND;
                k.write = true;
                visit(p, k);
                k.write = false;
            }

            /* Find Count apertures for SIG0 (before RD_LEN), SIG1
               (before the four local reads) and SIG2 (after them).
               This observer replaces the same CPU load with an SP MMIO
               read. Retain its local tuple too. */
            if (center != centers[1])
                continue;
            k.mode = MARKER;
            for (unsigned t = 0; t < ARRAY_COUNT(waits); ++t) {
                k.tap_wait = waits[order_index(t, ARRAY_COUNT(waits), reverse)];
                const unsigned estimate = (k.offer_wait + k.tap_wait) * 9 / 4 + 14;
                for (unsigned d = 0; d < 5; ++d) {
                    k.cpu_age = estimate - 12 + 6 * order_index(d, 5, reverse);
                    visit(p, k);
                }
            }
        }
    }
}

static void cpu_sp_pending(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t start = TICKS_READ();
    const uint32_t saved_status = C0_STATUS();
    C0_WRITE_STATUS(saved_status & ~1u);

    struct packet *const p = &PACKET;
    memset(p, 0, offsetof(struct packet, visits));
    p->magic = MAGIC;
    p->version = 1;
    p->profile = accu_test_argument();
    p->stride = sizeof *p->visits;
    p->cpu_pc = (uintptr_t)(CODE + (accu_csp_cpu_load - accu_csp_cpu));
    p->release_pc = (uintptr_t)(CODE + (accu_csp_cpu_open - accu_csp_cpu));
    p->rsp_offer_pc = 4 * (accu_csp_rsp_offer - accu_csp_rsp);
    p->rsp_tap_pc = 4 * (accu_csp_rsp_tap - accu_csp_rsp);
    p->owner = OWNER;
    p->prime = PRIME;

    const size_t bytes = (accu_csp_cpu_end - accu_csp_cpu) * sizeof(uint32_t);
    const unsigned rsp_words = accu_csp_rsp_end - accu_csp_rsp;
    if (!accu_guard_rcp_origin(&p->origin) || !accu_probe_quiet_ntsc_video() ||
        bytes > ACCU_grant_inc_code_BYTES || rsp_words * 4 > 4096 ||
        dpc[3] & DPC_BUSY || REG(0xa450000cu) & 0xc0000000u ||
        (REG(0xa4600010u) | REG(0xa4800018u)) & 3 || REG(0xa4300008u) & PEER_IRQ) {
        p->flags = BAD_SETUP;
    } else {
        p->h = vi[9];
        p->v = vi[10];
        p->control = vi[0];
        accu_install_code(CODE, accu_csp_cpu, bytes);
        for (unsigned i = 0; i < rsp_words; ++i)
            imem[i] = accu_csp_rsp[i];
        seed();
        const bool reverse = p->profile == 2;
        const bool compact = !p->profile || p->profile == 3;
        for (unsigned q = 0; q < 2; ++q)
            for (unsigned s = 0; s < 2; ++s)
                for (unsigned f = 0; f < (compact ? 1u : 2u); ++f) {
                    const unsigned swap = order_index(s, 2, reverse);
                    const struct schedule k = {
                        .geometry = order_index(q, 2, reverse), .swap = swap,
                        .phase = (order_index(f, 2, reverse) + swap) % 3 * 2,
                    };
                    controls(p, k, compact);
                    compare(p, k, compact);
                }
    }
    const bool compact = !p->profile || p->profile == 3;
    if (!p->flags && p->count != (compact ? COMPACT_ROWS : ROWS))
        p->flags |= BAD_SETUP;
    p->elapsed = TICKS_READ() - start;
    C0_WRITE_STATUS(saved_status);
    accu_exact(result, p->flags, 0);
    if (p->profile || p->flags) {
        const size_t size = offsetof(struct packet, visits) + p->count * sizeof *p->visits;
        data_cache_hit_writeback(p, size);
        accu_probe_capture(ID, p, size);
    }
}

static const struct accu_parameter_range ranges[] = {
    {1, 2, 1, "Reciprocal CPU and SP admission sweeps"},
    {3, 3, 1, "Capture the compact Default case"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = ARRAY_COUNT(ranges)};
const struct accu_test_meta accu_meta_4023 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_rdram_cpu_sp_pending_tests) = {
    {ID, "rdram.cpu-sp-pending", cpu_sp_pending, .expansion = true,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4023},
    {0},
};
