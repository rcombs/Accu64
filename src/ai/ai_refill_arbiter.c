#include "contention/device_overlap.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "ai_refill_arbiter.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>

enum {
    ID = 4028, MAGIC = 0x41465231, /* AFR1 */
    PAGE = 0x1d0000, PAGE_BYTES = 0x800, PRIMARY = 0x680, SUCCESSOR = 0x720,
    CPU_OFFSET = 0x280, SP_OFFSET = 0x2c0, PRIME = 0x1d3040, DMEM = 0xd00,
    RATE = 1520, PRECISION = 15, GUARD = 0x69784219, CPU_TAG = 0xab421cd3,
    SP_TAG = 0xb921af64, SP_SECOND = 0x392ed5c8, PRIME_TAG = 0x37fd549b,
    RI = 0xa4700010, BANK = 0x10000, REFRESH = 0x20000, MI_AI = 4,
    LIMIT = 45000, ROWS = 978,
};
enum { EMPTY, DELAY, PREFILL, STEADY_SAME, STEADY_SEAM, LOW_SINGLE, PROMOTE, STATES };
enum { DONOR, LEN, STATUS, IRQ, ROW, SOFT_CPU, LOCAL, CPU_HISTORY, SP_HISTORY, FOCUSED_ROW, FOCUSED_DONOR, SP_BUSY };
enum { BAD_SETUP = 1, BAD_CLOCK = 2, BAD_AI = 4, BAD_SP = 8, BAD_TAG = 16 };
#define FIFO UINT32_C(0xc0000000)

struct plan {
    int32_t sp_age;
    uint32_t tap_addr, tap_age, length, next, origin, phase, prime, dac_gate;
};
struct clock {
    uint32_t bank_lo, bank_hi, bank_ok, open[3], offer_lo, offer_hi, sp_lo, sp_hi;
    uint32_t tap_lo, tap_hi, value, dac, prime;
    uint32_t queue_lo, queue_hi, queue_status, queue_mi, dac_lo, dac_hi;
};
struct schedule {
    uint32_t state, pair, mode, probe, last, age;
    int32_t sp_age;
};
struct row {
    struct schedule key;
    uint32_t pcm, next, probe, sp, prime;
    struct clock clock;
    uint32_t ri_before, ri_after, beam, idle_len, idle_status, mi_before, sp_before;
    uint32_t drained, last_status, last_len, raw_mi, ack;
    uint32_t sp_status, sp_cursor, sample0, sample1;
    uint32_t delay_lo, delay_hi, flags;
    uint32_t first_drain_status, first_drain_len, first_drain_mi;
};
struct packet {
    uint32_t magic, version, profile, count, flags, stride, origin, h, v, vi_status;
    uint32_t rate, precision, entry, open_pc, offer_pc, sp_early_pc, sp_late_pc, tap_pc, elapsed;
    struct row rows[ROWS];
};
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define REG(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define KSEG1(a) (0xa0000000u | (a))
#define CODE ACCU_SCRATCH_ARRAY(grant_inc_code, uint32_t)
#define COUNT(x) (sizeof (x) / sizeof *(x))

_Static_assert(offsetof(struct clock, dac_hi) == AFR_DAC_HI && offsetof(struct plan, dac_gate) == AFR_DAC_GATE &&
               sizeof(struct row) == 220 && sizeof PACKET <= ACCU_probe_packet_BYTES,
               "AFR1 worker and packet layout");

extern const uint32_t accu_afr_image[], accu_afr_end[], accu_afr_open[], accu_afr_offer[];
extern const uint32_t accu_afr_sp_early[], accu_afr_sp_late[], accu_afr_tap[];

static volatile uint32_t *const ai = (void *)0xa4500000u, *const sp = (void *)0xa4040000u;
static volatile uint32_t *const vi = (void *)0xa4400000u, *const dmem = (void *)0xa4000000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;

static inline void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static void cleanup(void)
{
    accu_overlap_ai_restore();
    accu_probe_restore_sp_video();
}

/* The short PCM sources contain non-musical bipolar test words. Their
   values are private to AI. The CPU row probe reads a separate word. */
static uint32_t pcm_word(unsigned word, unsigned color)
{
    const unsigned mark = 0x120 + 0x20 * ((word * 5 + 3 * color) & 15);
    return word & 1 ? mark << 16 | (0x10000 - mark) : (0x10000 - mark) << 16 | mark;
}

static void seed_pcm(uint32_t address, unsigned length, unsigned color)
{
    volatile uint32_t *const p = (void *)(uintptr_t)KSEG1(address);
    for (unsigned i = 0; i < length / 4; ++i)
        p[i] = pcm_word(i, color);
    p[-2] = p[-1] = p[length / 4] = p[length / 4 + 1] = GUARD;
}

static bool intact_pcm(uint32_t address, unsigned length, unsigned color)
{
    const volatile uint32_t *const p = (void *)(uintptr_t)KSEG1(address);
    if (p[-2] != GUARD || p[-1] != GUARD || p[length / 4] != GUARD || p[length / 4 + 1] != GUARD)
        return false;
    for (unsigned i = 0; i < length / 4; ++i)
        if (p[i] != pcm_word(i, color))
            return false;
    return true;
}

static void seed_endpoints(const struct row *r, uint32_t first, uint32_t last)
{
    seed_pcm(r->pcm, AFR_PRIMARY_BYTES, r->key.state);
    seed_pcm(r->next, AFR_NEXT_BYTES, r->key.state + 3);
    REG(KSEG1(first + CPU_OFFSET)) = CPU_TAG;
    REG(KSEG1(last + CPU_OFFSET)) = CPU_TAG;
    REG(KSEG1(r->sp - 4)) = GUARD;
    REG(KSEG1(r->sp)) = SP_TAG;
    REG(KSEG1(r->sp + 4)) = SP_SECOND;
    REG(KSEG1(r->sp + 8)) = GUARD;
    REG(KSEG1(PRIME)) = PRIME_TAG;
    REG(KSEG1(PRIME + 4)) = CPU_TAG;
    dmem[DMEM / 4 - 1] = GUARD;
    dmem[DMEM / 4] = dmem[DMEM / 4 + 1] = GUARD;
    dmem[DMEM / 4 + 2] = GUARD;
    sp[0] = DMEM;
    sp[1] = r->sp;
    ai[0] = r->pcm;
    fence();
}

static bool drain_ai(struct row *r, bool expected)
{
    static const uint16_t cuts[] = {24000, 32000, 50000};
    const uint32_t anchor = r->key.state == DELAY ? r->delay_hi : r->clock.offer_hi;
    /* Leave the final fetches and serialization undisturbed before the
       first poll. Take separate checkpoints if the FIFO is still busy. */
    for (unsigned i = 0; i < COUNT(cuts); ++i) {
        if (expected)
            while (TICKS_READ() - anchor < cuts[i]) {}
        r->last_status = ai[3];
        r->last_len = ai[1];
        r->raw_mi = *mi;
        r->drained = TICKS_READ();
        if (!i) {
            r->first_drain_status = r->last_status;
            r->first_drain_len = r->last_len;
            r->first_drain_mi = r->raw_mi;
        }
        if (!expected || (!(r->last_status & FIFO) && !r->last_len))
            break;
    }
    ai[3] = 0;
    fence();
    r->ack = *mi;
    return !(r->last_status & FIFO) && !r->last_len &&
           !!(r->raw_mi & MI_AI) == expected && !(r->ack & MI_AI);
}

static unsigned divider_target(const struct packet *p, const struct schedule *k)
{
    if (k->mode != FOCUSED_ROW && k->mode != FOCUSED_DONOR)
        return p->profile == ACCU_RECIPROCAL_FORWARD || p->profile == ACCU_RECIPROCAL_REVERSE
            ? (k->pair ? 0x80380 : 0x002a0) : 0;
    if (k->state == STEADY_SAME)
        return 0x802d4;
    if (k->state == STEADY_SEAM)
        return 0x8019c;
    return k->pair ? 0x00258 : 0x90418;
}

static unsigned score(struct row *r, uint32_t origin, unsigned bank_open_max)
{
    const struct schedule *const k = &r->key;
    const struct clock *const c = &r->clock;
    const uint32_t half = c->open[1] - c->open[0] - 1;
    const uint32_t val = c->value ^ AFR_XOR;
    const bool active = k->state >= PREFILL;
    const bool use_sp = k->sp_age != AFR_SP_OFF;
    const bool history_prime = k->mode == CPU_HISTORY || k->mode == SP_HISTORY;
    const bool early_sp_tap = k->mode == LOCAL && k->sp_age >= 0 && (uint32_t)k->sp_age == k->age;
    const uint32_t tap_delay = early_sp_tap ? c->tap_lo - c->sp_hi : c->tap_lo - c->offer_hi - k->age;
    unsigned error = 0;
    if (!c->bank_ok || c->bank_hi - c->bank_lo > 128 || c->open[2] - c->bank_hi > bank_open_max ||
        c->dac_hi - c->dac_lo > 96 || c->open[0] - c->dac_hi > 96 ||
        half > 1 || c->open[2] - c->open[0] != 4 ||
        2 * ((c->open[2] - origin) % 3) + half != k->pair * 2 ||
        (r->ri_before & ~BANK) != (r->ri_after & ~BANK) || !(r->ri_before & REFRESH) ||
        tap_delay > 24 || c->tap_hi - c->tap_lo > 180)
        error |= BAD_CLOCK;
    if ((r->idle_status & FIFO) || r->idle_len || (r->mi_before & MI_AI))
        error |= BAD_SETUP;
    if (k->state == PROMOTE && ((c->queue_status & FIFO) != FIFO || !(c->queue_mi & MI_AI) ||
        c->queue_lo - c->offer_hi - AFR_QUEUE_AGE > 96))
        error |= BAD_AI;
    const bool settled_prefill = k->state == PREFILL && k->age >= 112;
    if ((k->mode == LEN && ((val & 7) || val > AFR_PRIMARY_BYTES || (!active && val) ||
        (settled_prefill && val != AFR_PRIMARY_BYTES - 16))) ||
        (k->mode == IRQ && !active && (val & MI_AI)) ||
        (k->mode == STATUS && ((!active && (val & FIFO)) || (k->state != PROMOTE && (val & 0x80000000u)))))
        error |= BAD_AI;
    if (c->prime != ((history_prime ? CPU_TAG : PRIME_TAG) ^ AFR_XOR) ||
        !intact_pcm(r->pcm, AFR_PRIMARY_BYTES, k->state) ||
        !intact_pcm(r->next, AFR_NEXT_BYTES, k->state + 3))
        error |= BAD_TAG;
    if ((k->mode == ROW || k->mode == SOFT_CPU || k->mode == FOCUSED_ROW || history_prime) && val != CPU_TAG)
        error |= BAD_TAG;
    if (((k->mode == DONOR || k->mode == FOCUSED_DONOR) && val) || (k->mode == LOCAL && val != GUARD && val != SP_TAG) ||
        (k->mode == SP_BUSY && val > 1))
        error |= BAD_TAG;
    if ((r->sp_status & 0xd) != 1 || r->sp_cursor != (use_sp ? r->sp + 8 : r->sp_before) ||
        r->sample0 != (use_sp ? SP_TAG : GUARD) || r->sample1 != (use_sp ? SP_SECOND : GUARD) ||
        dmem[DMEM / 4 - 1] != GUARD || dmem[DMEM / 4 + 2] != GUARD ||
        REG(KSEG1(r->sp - 4)) != GUARD || REG(KSEG1(r->sp + 8)) != GUARD)
        error |= BAD_SP;
    return error;
}

static unsigned collect(const struct packet *p, struct row *r, unsigned first, unsigned last,
                        unsigned dac_gate, unsigned bank_open_max)
{
    const struct schedule k = r->key;
    seed_endpoints(r, first, last);
    r->idle_status = ai[3];
    r->idle_len = ai[1];
    r->mi_before = *mi;
    r->sp_before = sp[1];

    uint32_t *const slot = CODE + (accu_afr_tap - accu_afr_image);
    *(volatile uint32_t *)UncachedAddr(slot) = (k.mode == DONOR || k.mode == FOCUSED_DONOR) ? 0x0000c825u : *accu_afr_tap; /* OR t9,zero,zero. */
    fence();
    inst_cache_hit_invalidate(slot, sizeof *slot);
    const uint32_t addr = k.mode == LEN ? 0xa4500004 : k.mode == STATUS ? 0xa450000c :
                          k.mode == IRQ ? 0xa4300008 : k.mode == LOCAL ? 0xa4000000 + DMEM :
                          k.mode == SP_BUSY ? 0xa4040018 :
                          KSEG1(k.mode == SOFT_CPU ? PRIME + 4 : r->probe);
    const struct plan plan = {
        .sp_age = k.sp_age, .tap_addr = addr, .tap_age = k.age,
        .length = k.state >= PREFILL ? AFR_PRIMARY_BYTES : 0,
        .next = k.state == PROMOTE ? r->next : 0,
        .origin = p->origin, .phase = k.pair * 2, .prime = KSEG1(r->prime),
        .dac_gate = dac_gate,
    };
    r->beam = vi[4];
    r->ri_before = REG(RI);
    typedef void (*worker)(const struct plan *, struct clock *, const void *);
    ((worker)(uintptr_t)CODE)(&plan, &r->clock, CODE);

    const uint32_t start = TICKS_READ();
    while (sp[6] && TICKS_READ() - start < LIMIT) {}
    r->sp_status = sp[4];
    r->sp_cursor = sp[1];
    r->sample0 = dmem[DMEM / 4];
    r->sample1 = dmem[DMEM / 4 + 1];
    if (k.state == DELAY) {
        /* Same-rate control, with a real descriptor offered only after
           the observer and SP access have completed. */
        r->delay_lo = TICKS_READ();
        ai[1] = AFR_PRIMARY_BYTES;
        fence();
        r->delay_hi = TICKS_READ();
    }
    if (!drain_ai(r, k.state != EMPTY))
        r->flags |= BAD_AI;
    /* A read of RI shares an interface with the outstanding DMA. Keep
       the endpoint read after the descriptor, as well as after SP. */
    r->ri_after = REG(RI);
    r->flags |= score(r, p->origin, bank_open_max);
    return r->flags;
}

static void visit(struct packet *p, struct schedule k)
{
    if (p->count == ROWS)
        p->flags |= BAD_SETUP;
    if (p->flags & (BAD_SETUP | BAD_AI | BAD_SP))
        return;
    struct row *const r = &p->rows[p->count++];
    memset(r, 0, sizeof *r);
    r->key = k;
    /* Match the idle separation of the sequential address-carry fixture. */
    if (p->count > 1) {
        const uint32_t idle = r[-1].drained;
        while (TICKS_READ() - idle < TICKS_FROM_MS(1)) {}
    }
    /* Each pair adjoins a 2 KiB boundary. The seam arm starts exactly
       two qwords before it, whereas the same-page control stays below
       it. The short successor is wholly on the other page. */
    const uint32_t first = PAGE + PAGE_BYTES * k.pair, last = first + PAGE_BYTES;
    const bool first_upper = (k.mode == CPU_HISTORY || k.mode == SP_HISTORY ||
                              k.state == PREFILL || k.state == LOW_SINGLE ||
                              k.state == PROMOTE || k.state == DELAY) && k.last;
    const bool audio_upper = k.state == PROMOTE ? !first_upper :
                             k.state == STEADY_SEAM ? true : first_upper;
    r->pcm = k.state == STEADY_SEAM ? last - 16 : (first_upper ? last : first) + PRIMARY;
    r->next = (first_upper ? first : last) + SUCCESSOR;
    r->sp = ((k.mode == SP_HISTORY ? k.last : !audio_upper) ? last : first) + SP_OFFSET;
    r->probe = (k.probe ? last : first) + CPU_OFFSET;
    /* The SP-only calibration deliberately starts from the other
       calibrated row. Its tagged transfer is the last external access
       before the probe. */
    const bool prime_upper = k.mode == SP_HISTORY ? !k.last : k.last;
    r->prime = k.mode == CPU_HISTORY || k.mode == SP_HISTORY ? (prime_upper ? last : first) + CPU_OFFSET : PRIME;
    p->flags |= collect(p, r, first, last, divider_target(p, &k), 150);
}

static unsigned order(unsigned i, unsigned count, bool reverse)
{
    return reverse ? count - 1 - i : i;
}

static void histories(struct packet *p, bool compact)
{
    const bool reverse = p->profile == ACCU_RECIPROCAL_REVERSE;
    for (unsigned n = 0; n < (compact ? 1u : 2u); ++n)
        for (unsigned w = 0; w < 2; ++w)
            for (unsigned q = 0; q < 2; ++q)
                for (unsigned a = 0; a < (compact ? 1u : 2u); ++a)
                    for (unsigned t = 0; t < 2; ++t) {
                        const unsigned mode = CPU_HISTORY + order(t, 2, reverse);
                        visit(p, (struct schedule){
                            .state = EMPTY, .pair = order(n, 2, reverse), .mode = mode,
                            .last = order(w, 2, reverse), .probe = order(q, 2, reverse),
                            .age = order(a, 2, reverse) ? 160 : 92,
                            .sp_age = mode == SP_HISTORY ? 0 : AFR_SP_OFF,
                        });
                    }
    static const uint16_t late[] = {2570, 6280, 9000};
    if (!compact)
        for (unsigned n = 0; n < 2; ++n)
            for (unsigned w = 0; w < 2; ++w)
                for (unsigned q = 0; q < 2; ++q)
                    for (unsigned a = 0; a < COUNT(late); ++a) {
                        const unsigned age = late[order(a, COUNT(late), reverse)];
                        visit(p, (struct schedule){
                            .state = EMPTY, .pair = order(n, 2, reverse), .mode = SP_HISTORY,
                            .last = order(w, 2, reverse), .probe = order(q, 2, reverse),
                            .age = age, .sp_age = (int32_t)age - 64,
                        });
                    }
}

static void sweep(struct packet *p, bool compact)
{
    static const uint16_t early[] = {28, 48, 72, 112, 180};
    static const int16_t early_sp[] = {-64, -16, 0, 28, 66};
    static const uint16_t later[] = {2200, 2420, 2570, 2780, 3100};
    static const uint16_t promote[] = {4800, 5300, 5800, 6280, 6860, 7400, 8240, 9000, 10100, 11600};
    const bool reverse = p->profile == ACCU_RECIPROCAL_REVERSE;
    for (unsigned n = 0; n < STATES; ++n) {
        const unsigned state = order(n, STATES, reverse);
        const bool opening = state <= PREFILL, low = state >= LOW_SINGLE;
        const uint16_t *const ages = opening ? early : low ? promote : later;
        const unsigned cuts = low ? COUNT(promote) : COUNT(early);
        for (unsigned s = 0; s < (compact ? 1u : 2u); ++s)
            for (unsigned a = 0; a < (compact ? 1u : cuts); ++a) {
                const unsigned placement = order(s, 2, reverse);
                const unsigned cut = compact ? 3 : order(a, cuts, reverse);
                const int32_t turn = opening ? early_sp[cut] : ages[cut] - 64;
                struct schedule k = {
                    .state = state, .pair = placement, .last = placement,
                    .age = ages[cut], .sp_age = AFR_SP_OFF,
                };
                for (unsigned m = LEN; m <= IRQ; ++m) {
                    k.mode = m;
                    visit(p, k);
                }
                for (unsigned j = 0; j < 2; ++j) {
                    k.probe = order(j, 2, reverse);
                    k.mode = ROW;
                    visit(p, k);
                }
                k.probe = 0;
                if (cut == 3) {
                    k.mode = SOFT_CPU;
                    visit(p, k);
                }
                k.sp_age = turn;
                k.mode = DONOR;
                visit(p, k);
                k.mode = LOCAL;
                visit(p, k);
                if (turn >= 0) {
                    const unsigned late = k.age;
                    k.age = (unsigned)turn;
                    visit(p, k);
                    k.age = late;
                }
                for (unsigned j = 0; j < 2; ++j) {
                    k.probe = order(j, 2, reverse);
                    k.mode = ROW;
                    visit(p, k);
                }
            }
    }
    /* The mirrored AI-only prefill calibrates the row witness on both
       sides even when the main reciprocal schedule uses just one of
       those sides for its live SP comparison. */
    if (!compact) {
        for (unsigned n = 0; n < 2; ++n)
            for (unsigned a = 0; a < 2; ++a)
                for (unsigned r = 0; r < 2; ++r) {
                    const unsigned pair = order(n, 2, reverse);
                    visit(p, (struct schedule){
                        .state = PREFILL, .pair = pair, .mode = ROW,
                        .probe = order(r, 2, reverse), .last = !pair,
                        .age = order(a, 2, reverse) ? 180 : 112, .sp_age = AFR_SP_OFF,
                    });
                }
    }
}

static void focused_tails(struct packet *p)
{
    static const struct schedule cases[] = {
        {.state = PROMOTE, .pair = 0, .last = 0, .age = 11600, .sp_age = 11536},
        {.state = PROMOTE, .pair = 1, .last = 1, .age = 4800, .sp_age = AFR_SP_OFF},
        {.state = STEADY_SAME, .pair = 1, .last = 1, .age = 2200, .sp_age = 2136},
        {.state = STEADY_SEAM, .pair = 1, .last = 1, .age = 2780, .sp_age = 2716},
    };
    const bool reverse = p->profile == ACCU_RECIPROCAL_REVERSE;
    for (unsigned n = 0; n < COUNT(cases); ++n)
        for (unsigned r = 0; r < 3; ++r) {
            struct schedule k = cases[order(n, COUNT(cases), reverse)];
            const unsigned i = order(r, 3, reverse);
            k.mode = i ? FOCUSED_ROW : FOCUSED_DONOR;
            k.probe = i == 2;
            visit(p, k);
        }
}

static void refill_arbiter(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_overlap_ai_claim(result) || !accu_probe_claim_sp_video(result))
        return;
    accu_on_cleanup(cleanup);
    const uint32_t saved = C0_STATUS(), start = TICKS_READ();
    C0_WRITE_STATUS(saved & ~1u);
    struct packet *const p = &PACKET;
    memset(p, 0, offsetof(struct packet, rows));
    p->magic = MAGIC;
    p->version = 3;
    p->profile = accu_test_argument();
    p->stride = sizeof *p->rows;
    p->rate = RATE;
    p->precision = PRECISION;
    p->entry = (uintptr_t)CODE;
    p->open_pc = (uintptr_t)(CODE + (accu_afr_open - accu_afr_image));
    p->offer_pc = (uintptr_t)(CODE + (accu_afr_offer - accu_afr_image));
    p->sp_early_pc = (uintptr_t)(CODE + (accu_afr_sp_early - accu_afr_image));
    p->sp_late_pc = (uintptr_t)(CODE + (accu_afr_sp_late - accu_afr_image));
    p->tap_pc = (uintptr_t)(CODE + (accu_afr_tap - accu_afr_image));
    const size_t bytes = (accu_afr_end - accu_afr_image) * 4;
    if (!accu_guard_rcp_origin(&p->origin) || !accu_probe_quiet_ntsc_video() ||
        bytes > ACCU_grant_inc_code_BYTES || (*mi & (MI_AI | 1 | 0x20)) ||
        (sp[4] & 0xd) != 1 || (REG(0xa410000cu) & 0x740) ||
        (REG(0xa4600010u) | REG(0xa4800018u)) & 3 || !(REG(RI) & REFRESH)) {
        p->flags = BAD_SETUP;
    } else {
        p->h = vi[9];
        p->v = vi[10];
        p->vi_status = vi[0];
        ai[4] = RATE;
        ai[5] = PRECISION;
        ai[2] = 1;
        fence();
        accu_install_code(CODE, accu_afr_image, bytes);
        const bool compact = !p->profile || p->profile == ACCU_RECIPROCAL_COMPACT;
        histories(p, compact);
        if (!compact)
            focused_tails(p);
        sweep(p, compact);
        if (!p->flags && p->count != (compact ? 85u : ROWS))
            p->flags |= BAD_SETUP;
    }
    p->elapsed = TICKS_READ() - start;
    C0_WRITE_STATUS(saved);
    accu_exact(result, p->flags, 0);
    if (p->profile || p->flags) {
        const size_t size = offsetof(struct packet, rows) + p->count * sizeof *p->rows;
        data_cache_hit_writeback(p, size);
        accu_probe_capture(ID, p, size);
    }
}

ACCU_TEST_TABLE(accu_ai_refill_arbiter_tests) = {
    {ID, "ai.rdram-refill-arbitration", refill_arbiter, .expansion = true,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_reciprocal_scope},
    {0},
};

#include "ai_refill_seam.inc"
