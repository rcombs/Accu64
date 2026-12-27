#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdram_cpu_sp_calibrated.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum {
    ID = 4039, MAGIC = 0x43534331, /* CSC1 */
    OWNER = 0x1d1000, PAGE_A = 0x1d0000, PAGE_B = 0x1d0800, PRIME = 0x1d2040,
    CPU_OFFSET = 0x280, SP_OFFSET = 0x2c0, OLD = 0x69784219, PRIME_TAG = 0x37fd549b,
    CPU_TAG = 0xab421cd3, SP_TAG = 0xb921af64, SP_SECOND = 0x392ed5c8, OWNER_TAG = 0x573f1000,
    RI_BANK = 0x10000, REFRESH_ENABLED = 0x20000, MI_SP = 1, DMA = 0xc,
    MAX_CASES = 370, COHORTS = 4, WAIT_LIMIT = 4096,
    CPU_EARLY = 36, SP_EARLY = 87, EARLY_TAP = 2, QUEUED_TAP = 12, LATE_TAP = 60,
};
enum { PARKED, OWNER_ONLY, SOLO, LIVE, CPU_FIRST, SP_FIRST };
enum { FULL, TAIL, TAG, RETIRE, OFFER };
enum { MARK_NONE, MARK_BEFORE, MARK_AFTER };
enum { NO_PROBE, CPU_PROBE, SP_PROBE };
enum { BAD_SETUP = 1, BAD_CLOCK = 2, BAD_SP = 4, BAD_TAG = 8, BAD_ORDER = 16, BAD_ACK = 32 };

struct plan {
    uint32_t target, age, owner, prime, origin, phase, probe, probe_age, poll;
};
struct clock {
    uint32_t epoch[3], primed;
    uint32_t owner_lo, owner_hi, release_lo, release_hi;
    uint32_t pre_lo, pre_cause, issue, returned, value, post_lo, post_cause, post_hi;
    uint32_t neg_lo, neg_hi, pos_lo, pos_hi, probe_lo, probe_hi, probe_value;
    uint32_t ri_lo, ri_hi, ri;
};
struct key {
    uint16_t cpu_age, probe_age;
    uint8_t geometry, swap, phase, mode, offer_wait, tap_wait, sample, marker, probe;
};
struct visit {
    struct key k;
    uint32_t cpu, source, witness;
    struct clock c;
    uint32_t sample, beam, ri_after, status, cursor, length, mi, ack, flags;
};
struct packet {
    uint32_t magic, version, profile, count, expected, flags, stride, origin, elapsed;
    uint32_t code, release_pc, load_pc, probe_pc, rsp_offer, rsp_slots, rsp_retire;
    uint32_t owner, owner_bytes, prime, h, v, control, mask;
    struct visit visits[MAX_CASES * COHORTS];
};

#define ARRAY_COUNT(a) (sizeof(a) / sizeof(*(a)))
#define REG(addr) (*(volatile uint32_t *)(uintptr_t)(addr))
#define UNCACHED(address) (0xa0000000u | (address))
#define CODE ACCU_SCRATCH_ARRAY(grant_inc_code, uint32_t)
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct key) == 14 && offsetof(struct plan, poll) == CSC_POLL &&
               offsetof(struct clock, probe_value) == CSC_PROBE_VALUE &&
               sizeof(struct clock) == CSC_CLOCK_BYTES && sizeof(struct visit) == 168 &&
               sizeof PACKET <= ACCU_probe_packet_BYTES &&
               CSC_RSP_TAIL == CSC_RSP_OWNER + CSC_OWNER_BYTES - 4,
               "CSC1 worker and capture layout");

extern const uint32_t accu_csc_cpu[], accu_csc_cpu_end[], accu_csc_cpu_release[], accu_csc_cpu_load[], accu_csc_cpu_probe[];
extern const uint32_t accu_csc_rsp[], accu_csc_rsp_end[], accu_csc_rsp_offer[], accu_csc_rsp_offer_gate[];
extern const uint32_t accu_csc_rsp_tap_gate[], accu_csc_rsp_slots[], accu_csc_rsp_taps[];
extern const uint32_t accu_csc_rsp_drain[], accu_csc_rsp_drain_mark[];

static volatile uint32_t *const dmem = (void *)0xa4000000u, *const imem = (void *)0xa4001000u;
static volatile uint32_t *const sp = (void *)0xa4040000u, *const mi = (void *)0xa4300000u;
static volatile const uint32_t *const vi = (void *)0xa4400000u;

static bool has_owner(unsigned mode)
{
    return mode != PARKED;
}

static bool has_follower(unsigned mode)
{
    return mode == LIVE || mode == CPU_FIRST || mode == SP_FIRST;
}

static bool has_cpu(unsigned mode)
{
    return mode != PARKED && mode != OWNER_ONLY;
}

static void seed(void)
{
    for (unsigned i = 0; i < CSC_OWNER_BYTES / 4; ++i)
        REG(UNCACHED(OWNER + 4 * i)) = OWNER_TAG + i;
    REG(UNCACHED(OWNER - 4)) = OLD;
    REG(UNCACHED(OWNER + CSC_OWNER_BYTES)) = OLD;
    REG(UNCACHED(PRIME)) = PRIME_TAG;
    const unsigned pages[] = {PAGE_A, PAGE_B};
    for (unsigned i = 0; i < ARRAY_COUNT(pages); ++i) {
        const unsigned cpu = pages[i] + CPU_OFFSET;
        const unsigned sp_word = pages[i] + SP_OFFSET;
        REG(UNCACHED(cpu - 4)) = OLD;
        REG(UNCACHED(cpu)) = CPU_TAG;
        REG(UNCACHED(cpu + 4)) = OLD;
        REG(UNCACHED(sp_word - 4)) = OLD;
        REG(UNCACHED(sp_word)) = SP_TAG;
        REG(UNCACHED(sp_word + 4)) = SP_SECOND;
        REG(UNCACHED(sp_word + 8)) = OLD;
    }
    dma_barrier();
}

static void stage(const struct visit *r)
{
    const struct key *const k = &r->k;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_INTR_BREAK | SP_WSTATUS_CLEAR_SSTEP;
    REG(0xa4080000u) = 0;
    const unsigned offer = accu_csc_rsp_offer_gate - accu_csc_rsp;
    for (unsigned i = 0; i < 3; ++i)
        imem[offer + i] = has_follower(k->mode) ? accu_csc_rsp_offer_gate[i] : 0;
    imem[offer - 1] = k->sample == OFFER && k->marker == MARK_BEFORE ? accu_csc_rsp_taps[3] : 0;
    imem[offer + 4] = k->sample == OFFER && k->marker == MARK_AFTER ? accu_csc_rsp_taps[3] : 0;
    unsigned slot = accu_csc_rsp_slots - accu_csc_rsp;
    for (unsigned i = 0; i < 5; ++i)
        imem[slot + i] = 0;
    if (k->sample <= TAG) {
        slot += 1 + k->sample;
        imem[slot] = accu_csc_rsp_taps[k->sample];
        if (k->marker == MARK_BEFORE)
            imem[slot - 1] = accu_csc_rsp_taps[3];
        if (k->marker == MARK_AFTER)
            imem[slot + 1] = accu_csc_rsp_taps[3];
    } else if (k->sample == OFFER)
        imem[slot + 2] = 0x00004825u; /* OR r9,$zero,$zero. */
    imem[accu_csc_rsp_drain_mark - accu_csc_rsp] =
        k->marker == MARK_NONE ? 0 : *accu_csc_rsp_drain_mark;
    dmem[CSC_RSP_SOURCE / 4] = r->source;
    dmem[CSC_RSP_OFFER_ENTRY / 4] = 4 * (offer - 3 * k->offer_wait);
    const unsigned tap = accu_csc_rsp_tap_gate - accu_csc_rsp;
    const unsigned drain = accu_csc_rsp_drain - accu_csc_rsp;
    dmem[CSC_RSP_TAP_ENTRY / 4] = 4 * (k->sample == RETIRE ? drain : tap - 3 * k->tap_wait);
    for (unsigned i = CSC_RSP_OWNER / 4 - 1; i <= (CSC_RSP_OWNER + CSC_OWNER_BYTES) / 4; ++i)
        dmem[i] = OLD;
    for (unsigned i = CSC_RSP_FOLLOW / 4 - 1; i <= CSC_RSP_FOLLOW / 4 + 2; ++i)
        dmem[i] = OLD;
    dmem[CSC_RSP_RECORD / 4] = OLD;
    sp[0] = CSC_RSP_OWNER;
    sp[1] = OWNER;
    uint32_t *const load = CODE + (accu_csc_cpu_load - accu_csc_cpu);
    *(volatile uint32_t *)UncachedAddr(load) = has_cpu(k->mode) ? *accu_csc_cpu_load : 0x00001825u;
    dma_barrier();
    inst_cache_hit_invalidate(load, sizeof *load);
}

static unsigned grade(const struct packet *p, const struct visit *r)
{
    const struct key *const k = &r->k;
    const struct clock *const c = &r->c;
    const bool marker = k->marker != MARK_NONE;
    unsigned flags = 0;
    const unsigned half = c->epoch[1] - c->epoch[0] - 1;
    if (half > 1 || c->epoch[2] - c->epoch[0] != 4 ||
        2 * ((c->epoch[2] - p->origin) % 3) + half != k->phase ||
        c->issue - c->release_hi - k->cpu_age > 12 || c->returned - c->issue >= WAIT_LIMIT ||
        c->primed != (PRIME_TAG ^ CSC_CONSUME) || r->beam != 0 ||
        (c->ri & (RI_BANK | REFRESH_ENABLED)) != (RI_BANK | REFRESH_ENABLED) ||
        ((c->ri ^ r->ri_after) & ~RI_BANK) ||
        c->ri_hi - c->ri_lo > 110 || c->release_lo - c->ri_hi < 250 || c->release_lo - c->ri_hi > 380)
        flags |= BAD_CLOCK;
    if ((r->status & (DMA | SP_STATUS_HALTED | SP_STATUS_BROKE)) != (SP_STATUS_HALTED | SP_STATUS_BROKE) ||
        (r->mi & MI_SP) != (marker ? MI_SP : 0) ||
        (has_follower(k->mode) && r->cursor != r->source + 8))
        flags |= BAD_SP;
    if ((marker && !c->pos_hi) || (!marker && ((c->pre_cause | c->post_cause) & CSC_IP2)))
        flags |= BAD_SP;
    if ((c->value ^ CSC_CONSUME) != (has_cpu(k->mode) ? CPU_TAG : 0))
        flags |= BAD_TAG;
    if (k->probe && (c->probe_lo - c->release_hi - k->probe_age > 8 ||
        (c->probe_value ^ CSC_CONSUME) != (k->probe == CPU_PROBE ? CPU_TAG : SP_TAG)))
        flags |= BAD_TAG;

    /* The SGI RSP guide, pp. 26 and 39, gives a 3:2 CPU-to-RSP clock
       ratio and separate scalar and vector issue. Three scalar NOPs
       take 9/4 Count. The slide alone bounds the earliest RSP offer. */
    if (k->mode == CPU_FIRST && c->returned - c->release_lo >= 9 * k->offer_wait / 4)
        flags |= BAD_ORDER;
    if (k->mode == SP_FIRST && k->sample == RETIRE && !(c->pre_cause & CSC_IP2))
        flags |= BAD_ORDER;

    const uint32_t tail = has_owner(k->mode) ? OWNER_TAG + CSC_OWNER_BYTES / 4 - 1 : OLD;
    if ((k->sample == FULL && (r->sample > 1 || (!has_follower(k->mode) && r->sample))) ||
        (k->sample == TAIL && r->sample != OLD && r->sample != tail) ||
        (k->sample == TAG && r->sample != OLD && (!has_follower(k->mode) || r->sample != SP_TAG)) ||
        (k->sample == RETIRE && r->sample != SP_TAG) ||
        dmem[CSC_RSP_TAIL / 4] != tail ||
        dmem[CSC_RSP_OWNER / 4 - 1] != OLD || dmem[(CSC_RSP_TAIL + 4) / 4] != OLD ||
        dmem[CSC_RSP_FOLLOW / 4 - 1] != OLD || dmem[CSC_RSP_FOLLOW / 4 + 2] != OLD ||
        dmem[CSC_RSP_FOLLOW / 4] != (has_follower(k->mode) ? SP_TAG : OLD) ||
        dmem[CSC_RSP_FOLLOW / 4 + 1] != (has_follower(k->mode) ? SP_SECOND : OLD))
        flags |= BAD_TAG;
    if (k->mode == LIVE) {
        const bool early = k->cpu_age == CPU_EARLY || k->cpu_age == SP_EARLY;
        if (early && (k->tap_wait == EARLY_TAP || k->tap_wait == QUEUED_TAP) &&
            ((k->sample == FULL && r->sample != 1) ||
             ((k->sample == TAIL || k->sample == TAG) && r->sample != OLD)))
            flags |= BAD_ORDER;
        if (k->tap_wait == LATE_TAP &&
            ((k->sample == FULL && r->sample) ||
             (k->sample == TAIL && r->sample != tail) ||
             (k->sample == TAG && r->sample != SP_TAG)))
            flags |= BAD_ORDER;

        /* The early-SP marker follows the occupied-slot read and
           reaches Cause before the CPU load. With early CPU, the
           dependent result precedes even the earliest FULL slot. */
        if (k->sample == FULL && k->marker == MARK_AFTER) {
            if (k->cpu_age == SP_EARLY && k->tap_wait == EARLY_TAP && !(c->pre_cause & CSC_IP2))
                flags |= BAD_ORDER;
            if (k->cpu_age == CPU_EARLY && k->tap_wait == QUEUED_TAP &&
                c->returned - c->release_lo >= 3 * (14 + 3 * (k->offer_wait + k->tap_wait)) / 4)
                flags |= BAD_ORDER;
        }
    }
    for (unsigned i = 0; i < CSC_OWNER_BYTES / 4; ++i)
        if (dmem[CSC_RSP_OWNER / 4 + i] != (has_owner(k->mode) ? OWNER_TAG + i : OLD))
            flags |= BAD_TAG;
    if (REG(UNCACHED(r->cpu - 4)) != OLD || REG(UNCACHED(r->cpu + 4)) != OLD ||
        REG(UNCACHED(r->source - 4)) != OLD || REG(UNCACHED(r->source + 8)) != OLD ||
        REG(UNCACHED(OWNER - 4)) != OLD || REG(UNCACHED(OWNER + CSC_OWNER_BYTES)) != OLD)
        flags |= BAD_TAG;
    if (r->ack & MI_SP)
        flags |= BAD_ACK;
    return flags;
}

static bool measure(struct packet *p, struct key key)
{
    struct visit *const r = &p->visits[p->count++];
    const unsigned cpu_page = key.swap ? PAGE_B : PAGE_A;
    const unsigned sp_page = key.geometry ? (key.swap ? PAGE_A : PAGE_B) : cpu_page;
    *r = (struct visit){
        .k = key, .cpu = cpu_page + CPU_OFFSET, .source = sp_page + SP_OFFSET,
    };
    r->witness = key.probe ? (key.probe == CPU_PROBE ? r->cpu : r->source) : 0;
    stage(r);
    r->beam = vi[4];
    const struct plan plan = {
        .target = UNCACHED(r->cpu), .age = key.cpu_age, .owner = has_owner(key.mode),
        .prime = UNCACHED(PRIME), .origin = p->origin, .phase = key.phase,
        .probe = r->witness ? UNCACHED(r->witness) : 0, .probe_age = key.probe_age,
        .poll = key.marker != MARK_NONE,
    };
    typedef void (*worker)(const struct plan *, struct clock *, const void *);
    ((worker)(uintptr_t)CODE)(&plan, &r->c, CODE);

    const uint32_t start = TICKS_READ();
    while (((sp[4] & (DMA | SP_STATUS_HALTED)) != SP_STATUS_HALTED) &&
           TICKS_READ() - start < WAIT_LIMIT) {}
    r->ri_after = REG(0xa4700010u);
    r->status = sp[4];
    r->cursor = sp[1];
    r->length = sp[2];
    r->mi = mi[2];
    r->sample = dmem[CSC_RSP_RECORD / 4];
    sp[4] = SP_WSTATUS_CLEAR_INTR;
    dma_barrier();
    r->ack = mi[2];
    r->flags = grade(p, r);
    p->flags |= r->flags;
    return (r->status & (DMA | SP_STATUS_HALTED)) == SP_STATUS_HALTED;
}

static unsigned cases(struct key *out, struct key seed_key, bool compact)
{
    static const struct {
        uint16_t cpu;
        uint8_t offer;
    } live[] = {{CPU_EARLY, 22}, {SP_EARLY, 14}, {155, 74}, {185, 62}};
    static const unsigned cuts[] = {EARLY_TAP, 7, QUEUED_TAP, 19, 30, 48, LATE_TAP};
    static const unsigned compact_cuts[] = {EARLY_TAP, QUEUED_TAP, LATE_TAP};
    static const unsigned probes[] = {246, 270, 312};
    static const struct { uint8_t cpu_first_sp, sp_first_cpu; } order_cuts[] = {{57, 155}, {73, 183}};
    _Static_assert(ARRAY_COUNT(live) * (18 + 6 * ARRAY_COUNT(cuts) + 7 + 2 * ARRAY_COUNT(probes)) +
                   ARRAY_COUNT(order_cuts) * (4 * ARRAY_COUNT(probes) + 4) <= MAX_CASES,
                   "CSC1 schedule fits the capture");
    unsigned n = 0;
    struct key k = seed_key;
    const unsigned count = compact ? 2 : ARRAY_COUNT(live);
    for (unsigned i = 0; i < count; ++i) {
        k.offer_wait = live[i].offer;
        k.tap_wait = 7;
        k.cpu_age = 8;
        k.probe = NO_PROBE;
        k.probe_age = 0;
        for (unsigned mode = PARKED; mode <= OWNER_ONLY; ++mode) {
            k.mode = mode;
            for (unsigned sample = FULL; sample <= TAG; ++sample) {
                k.sample = sample;
                for (unsigned m = compact ? MARK_AFTER : MARK_NONE; m <= MARK_AFTER; ++m) {
                    k.marker = m;
                    out[n++] = k;
                }
            }
        }
        k.cpu_age = live[i].cpu;
        k.mode = LIVE;
        for (unsigned cut = 0; cut < (compact ? ARRAY_COUNT(compact_cuts) : ARRAY_COUNT(cuts)); ++cut) {
            k.tap_wait = compact ? compact_cuts[cut] : cuts[cut];
            for (unsigned sample = FULL; sample <= TAG; ++sample) {
                k.sample = sample;
                for (unsigned m = compact ? MARK_AFTER : MARK_NONE; m <= MARK_AFTER; m += 2) {
                    k.marker = m;
                    out[n++] = k;
                }
            }
        }
        k.sample = RETIRE;
        k.marker = MARK_AFTER;
        if (!compact) {
            k.mode = SOLO;
            k.sample = TAG;
            k.tap_wait = 30;
            out[n++] = k;
            k.sample = RETIRE;
            k.mode = LIVE;
        }
        k.tap_wait = 0;
        out[n++] = k;
        if (!compact) {
            k.marker = MARK_NONE;
            out[n++] = k;
            k.marker = MARK_AFTER;
            for (unsigned a = 0; a < ARRAY_COUNT(probes); ++a) {
                k.probe_age = probes[a];
                for (unsigned w = CPU_PROBE; w <= SP_PROBE; ++w) {
                    k.probe = w;
                    out[n++] = k;
                }
            }
            k.marker = MARK_NONE;
            k.probe_age = probes[0];
            for (unsigned w = CPU_PROBE; w <= SP_PROBE; ++w) {
                k.probe = w;
                out[n++] = k;
            }
            k.probe = NO_PROBE;
            k.probe_age = 0;
            k.sample = OFFER;
            for (unsigned m = MARK_BEFORE; m <= MARK_AFTER; ++m) {
                k.marker = m;
                out[n++] = k;
            }
        }
    }
    k.sample = RETIRE;
    k.tap_wait = 0;
    k.marker = MARK_AFTER;
    for (unsigned i = compact ? 1 : 0; i < ARRAY_COUNT(order_cuts); ++i) {
        for (unsigned mode = CPU_FIRST; mode <= SP_FIRST; ++mode) {
            k.mode = mode;
            k.offer_wait = mode == CPU_FIRST ? order_cuts[i].cpu_first_sp : 12;
            k.cpu_age = mode == CPU_FIRST ? 66 : order_cuts[i].sp_first_cpu;
            if (!compact) {
                k.sample = OFFER;
                k.probe = NO_PROBE;
                k.probe_age = 0;
                for (unsigned m = MARK_BEFORE; m <= MARK_AFTER; ++m) {
                    k.marker = m;
                    out[n++] = k;
                }
            }
            k.sample = RETIRE;
            k.marker = MARK_AFTER;
            for (unsigned a = 0; a < (compact ? 1u : ARRAY_COUNT(probes)); ++a) {
                k.probe_age = probes[a];
                for (unsigned w = CPU_PROBE; w <= SP_PROBE; ++w) {
                    k.probe = w;
                    out[n++] = k;
                }
            }
        }
    }
    return n;
}

static void cpu_sp_calibrated(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    struct packet *const p = &PACKET;
    const uint32_t start = TICKS_READ(), saved_status = C0_STATUS();
    C0_WRITE_STATUS(saved_status & ~1u);
    memset(p, 0, offsetof(struct packet, visits));
    p->magic = MAGIC;
    p->version = 2;
    p->profile = accu_test_argument();
    p->stride = sizeof *p->visits;
    p->code = (uintptr_t)CODE;
    p->release_pc = (uintptr_t)(CODE + (accu_csc_cpu_release - accu_csc_cpu));
    p->load_pc = (uintptr_t)(CODE + (accu_csc_cpu_load - accu_csc_cpu));
    p->probe_pc = (uintptr_t)(CODE + (accu_csc_cpu_probe - accu_csc_cpu));
    p->rsp_offer = 4 * (accu_csc_rsp_offer - accu_csc_rsp);
    p->rsp_slots = 4 * (accu_csc_rsp_slots - accu_csc_rsp);
    p->rsp_retire = 4 * (accu_csc_rsp_drain_mark - accu_csc_rsp);
    p->owner = OWNER;
    p->owner_bytes = CSC_OWNER_BYTES;
    p->prime = PRIME;
    const size_t bytes = (accu_csc_cpu_end - accu_csc_cpu) * sizeof(uint32_t);
    const unsigned rsp_words = accu_csc_rsp_end - accu_csc_rsp;
    if (!accu_guard_rcp_origin(&p->origin) || !accu_probe_quiet_ntsc_video() ||
        bytes > ACCU_grant_inc_code_BYTES || rsp_words * 4 > 4096 ||
        (REG(0xa410000cu) & DPC_BUSY) || (REG(0xa450000cu) & 0xc0000000u) ||
        ((REG(0xa4600010u) | REG(0xa4800018u)) & 3) || (mi[2] & MI_SP)) {
        p->flags = BAD_SETUP;
    } else {
        mi[3] = 0x555;
        mi[3] = 2;
        dma_barrier();
        p->mask = mi[3];
        p->h = vi[9];
        p->v = vi[10];
        p->control = vi[0];
        if (p->mask != MI_SP || (C0_CAUSE() & CSC_IP2))
            p->flags = BAD_SETUP;
        accu_install_code(CODE, accu_csc_cpu, bytes);
        for (unsigned i = 0; i < rsp_words; ++i)
            imem[i] = accu_csc_rsp[i];
        seed();
        const bool reverse = p->profile == ACCU_RECIPROCAL_REVERSE;
        const bool compact = !p->profile || p->profile == ACCU_RECIPROCAL_COMPACT;
        struct key plan[MAX_CASES];
        bool running = !p->flags;
        for (unsigned q = 0; q < COHORTS && running; ++q) {
            const unsigned cell = reverse ? COHORTS - q - 1 : q;
            const struct key k = {.geometry = cell / 2, .swap = cell % 2, .phase = 2 * ((cell % 2) ^ reverse)};
            const unsigned n = cases(plan, k, compact);
            p->expected = COHORTS * n;
            for (unsigned i = 0; i < n && running; ++i)
                running = measure(p, plan[reverse ? n - 1 - i : i]);
        }
    }
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    p->elapsed = TICKS_READ() - start;
    C0_WRITE_STATUS(saved_status);
    accu_exact(result, p->flags, 0);
    if (p->profile || p->flags)
        accu_probe_capture(ID, p, offsetof(struct packet, visits) + p->count * sizeof *p->visits);
}

ACCU_TEST_TABLE(accu_rdram_cpu_sp_calibrated_tests) = {
    {ID, "rdram.cpu-sp-calibrated", cpu_sp_calibrated, .expansion = true,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_reciprocal_scope},
    {0},
};
