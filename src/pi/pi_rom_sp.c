#include "pi_rom_sp_layout.h"

#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "report.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum { ID = 2510, MAGIC = 0x50525331, FULL = 1, MOVE_FORWARD, MOVE_REVERSE, VISITS = 2, OPENINGS = 2 };
enum { PARKED, TO_SP, FROM_SP };
enum { SHAM, CART, SP_ONLY, ARMS };
enum { EDGE_ALU = ARMS, EDGE_CART, EDGE_ARMS = 2 };
enum { BAD_SETUP = 1, BAD_PHASE = 2, BAD_WORD = 4, BAD_DMA = 8, BAD_RESTORE = 16, BAD_TIMING = 32 };
enum { BANK = 0x10000, REFRESH = 0x20000, IP2 = 0x400, FULL_PHASES = 2 };
#define CART_HEADER_WORD UINT32_C(0x80371240)
#define GUARD UINT32_C(0x27b39f61)
#define COUNT(a) (sizeof(a) / sizeof(*(a)))

static const uint16_t phases[] = {384, 1024};
static const uint16_t delays[] = {240, 280, 304, 320, 352, 376, 400, 420, 432, 448, 464, 488};
static const uint8_t compact[] = {0, 5, 8, 11};
enum { EDGE_STRETCH_DELAY = 441, EDGE_STRETCH_OPENING = 1 };
static const uint16_t edge_delays[] = {432, EDGE_STRETCH_DELAY, 444, 448, 452, 456, 460, 464, 472};
static const uint8_t compact_edge[] = {1, 3};
enum { MOVE_PHASES = 6, MOVE_LATS = 3, MOVE_ARMS = 4, MOVE_AGE = 384 };
static const uint16_t move_delays[] = {439, 440, 441, 442, 448};
enum { MOVE_CELLS = 1 + COUNT(move_delays) * MOVE_ARMS,
       MOVE_ROWS = MOVE_LATS * MOVE_PHASES * MOVE_CELLS };

struct time {
    uint32_t edge_lo, edge_hi, ri_lo, ri_hi, release_lo, release_hi;
    uint32_t access_lo, access_hi, value, cause_before, cause_after;
    uint32_t irq_lo, irq_hi, pre_cause_lo, post_cause_hi;
    uint32_t busy_lo, busy_hi, busy;
};
struct row {
    uint32_t visit, phase, delay, direction, arm, flags;
    uint32_t pi_before, pi_after, ri_after, mi_after, sp_regs[7], rsp[3], errors;
    uint32_t ram_guards[4], local_guards[4];
    uint32_t cart_before, cart_after, dma_bytes, opening_goal;
    struct time time;
};
struct move_row {
    struct row row;
    uint32_t phase, lat, lat_before, lat_after, completion, origin, release_half, release_sample;
};
struct gated_time {
    struct time time;
    uint32_t origin, phase, release_sample;
};
struct state {
    uint32_t vi_control, vi_h_start, vi_v_start, mask, pending, ri, busy, pi_regs[3], domain[8];
};
struct packet {
    uint32_t magic, version, profile, count, expected, stride, flags, elapsed;
    uint32_t code, access, entry, ram, local, cart, dma_bytes;
    struct accu_cart_identity identity;
    struct state saved, before, after, restored;
    struct row rows[];
};

#define PACKET (*(struct packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))
#define RAM ((volatile uint32_t *)UncachedAddr(ACCU_SCRATCH(dcr_source) + 8))
#define CODE ACCU_SCRATCH(paced_wrap_code)
static volatile uint32_t *const sp = (void *)0xa4040000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u;
static volatile uint32_t *const imem = (void *)0xa4001000u;
static volatile uint32_t *const sp_pc = (void *)0xa4080000u;
static volatile uint32_t *const pi = (void *)0xa4600000u;
static volatile uint32_t *const mi = (void *)0xa4300000u;
static volatile const uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ri = (void *)0xa4700000u;

extern const uint32_t prs_image[], prs_access[], prs_end[];
extern const uint32_t prs_phase_image[], prs_phase_access[], prs_phase_end[];
extern const uint32_t prs_rsp[], prs_length[], prs_delay[], prs_offer[];
extern const uint32_t prs_marker_jump[], prs_marker[], prs_rsp_end[];
extern const uint32_t prs_marker_irq[];
typedef void sampler(struct time *, void *, uint32_t, uint32_t);

_Static_assert(sizeof(struct time) == PRS_BUSY + 4 &&
               offsetof(struct time, access_lo) == PRS_ACCESS_LO &&
               offsetof(struct time, irq_lo) == PRS_IRQ_LO &&
               sizeof(struct row) == 204 && offsetof(struct packet, rows) == 368,
               "PRS1 worker and wire layout");
_Static_assert(offsetof(struct gated_time, origin) == PRS_GATE_ORIGIN &&
               offsetof(struct gated_time, phase) == PRS_GATE_PHASE &&
               offsetof(struct gated_time, release_sample) == PRS_GATE_RELEASE &&
               sizeof(struct move_row) == 236 && sizeof(struct packet) + MOVE_ROWS * sizeof(struct move_row) <=
                   ACCU_probe_packet_BYTES, "PRS1 phase sampler and packet capacity");
_Static_assert(PRS_RSP_SAVE + 5 * 4 < PRS_RSP_RESULT && PRS_RSP_RESULT + 12 < PRS_RSP_DATA - 8 &&
               (ACCU_dcr_source_OFFSET + 8) % 8 == 0 && PRS_RSP_DATA % 8 == 0 &&
               PRS_EDGE_WRITE + 16 <= ACCU_dcr_source_BYTES &&
               ((ACCU_dcr_source_OFFSET + 8) >> 11) ==
                   ((ACCU_dcr_source_OFFSET + 8 + PRS_EDGE_WRITE - 1) >> 11) &&
               sizeof(struct packet) + VISITS * FULL_PHASES * OPENINGS *
                   (2 + COUNT(delays) * 2 * ARMS + COUNT(edge_delays) * 2 * EDGE_ARMS) *
                   sizeof(struct row) <= ACCU_probe_packet_BYTES,
               "PRS1 scratch and packet capacity");

static struct state snapshot(void)
{
    struct state s = {vi[0], vi[9], vi[10], mi[3], mi[2], ri[4], accu_refresh_devices_busy(),
                      {pi[0], pi[1], pi[4]}, {0}};
    for (unsigned i = 0; i < COUNT(s.domain); ++i)
        s.domain[i] = pi[5 + i];
    return s;
}

static void restore(void)
{
    if (!(pi[4] & 3)) {
        pi[1] = PACKET.saved.pi_regs[1];
        if (PACKET.profile >= MOVE_FORWARD)
            pi[5] = PACKET.saved.domain[0];
    }
    accu_probe_restore_sp_video();
    uint32_t mask = 0;
    for (unsigned i = 0; i < 6; ++i)
        mask |= (PACKET.saved.mask & (1u << i) ? 2u : 1u) << (2 * i);
    mi[3] = mask;
}

static uint32_t seed(unsigned i, bool local)
{
    return (local ? 0x356ab972u : 0x84d17c8bu) ^ (i * 0x93eb471bu);
}

static void stage(const struct row *r)
{
    volatile uint32_t *const local = dmem + PRS_RSP_DATA / 4;
    const int words = r->dma_bytes / 4;
    for (int i = -2; i < words + 2; ++i) {
        const bool payload = i >= 0 && i < words;
        RAM[i] = payload ? seed(i, false) : GUARD;
        local[i] = payload ? seed(i, true) : ~GUARD;
    }

    for (unsigned i = 0; i < 3; ++i)
        dmem[PRS_RSP_RESULT / 4 + i] = GUARD;

    const unsigned jump = prs_delay - prs_rsp;
    const unsigned offer = prs_offer - prs_rsp;
    const unsigned marker_jump = prs_marker_jump - prs_rsp;
    const unsigned offset = PRS_RSP_ENTRY + (offer - r->delay) * 4;
    const unsigned marker = PRS_RSP_ENTRY + (prs_marker - prs_rsp) * 4;
    const unsigned length = prs_length - prs_rsp;
    imem[PRS_RSP_ENTRY / 4 + length] = prs_rsp[length] | (r->dma_bytes - 1);
    imem[PRS_RSP_ENTRY / 4 + jump] = prs_rsp[jump] | offset;
    imem[PRS_RSP_ENTRY / 4 + offer] = prs_rsp[offer] | (r->direction == FROM_SP ? 0x800 : 0);
    imem[PRS_RSP_ENTRY / 4 + marker_jump] = r->arm >= EDGE_ALU ? 0x08000000u | (marker >> 2) : 0;
    *sp_pc = PRS_RSP_ENTRY;
    sp[0] = PRS_RSP_DATA;
    sp[1] = PACKET.ram;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    dma_barrier();
}

static unsigned inspect_payload(struct row *r)
{
    const volatile uint32_t *const local = dmem + PRS_RSP_DATA / 4;
    const int words = r->dma_bytes / 4;
    unsigned errors = 0;
    for (unsigned i = 0; i < COUNT(r->ram_guards); ++i) {
        const int offset = i < 2 ? (int)i - 2 : words + (int)i - 2;
        r->ram_guards[i] = RAM[offset];
        r->local_guards[i] = local[offset];
        errors += r->ram_guards[i] != GUARD;
        errors += r->local_guards[i] != ~GUARD;
    }

    for (int i = 0; i < words; ++i) {
        errors += RAM[i] != seed(i, r->direction == FROM_SP);
        errors += local[i] != seed(i, r->direction != TO_SP);
    }
    return errors;
}

static void trial(struct row *r, struct move_row *move)
{
    const bool active = r->direction != PARKED;
    const bool marker = r->arm >= EDGE_ALU;
    const bool lw = r->arm == CART || r->arm == EDGE_CART;
    stage(r);
    if (move) {
        /* The completion visitor retains the same post-offer scalar
           path, with the early MI write replaced by NOP. */
        imem[PRS_RSP_ENTRY / 4 + (prs_marker_irq - prs_rsp)] = move->completion ? 0 : *prs_marker_irq;
        dma_barrier();
        move->lat_before = pi[5];
    }
    r->pi_before = pi[4];
    r->cart_before = pi[1];
    void *const code = CODE;

    const uint32_t mode = active | (lw ? 2 : r->arm == SP_ONLY ? 4 : 0) | (marker ? 8 : 0) | r->opening_goal * 16;
    if (move) {
        struct gated_time gated = {.origin = move->origin, .phase = move->phase};
        ((sampler *)code)(&gated.time, code, mode, r->phase);
        r->time = gated.time;
        move->release_sample = gated.release_sample;
        move->release_half = gated.release_sample - r->time.release_lo - 1;
        move->lat_after = pi[5];
    } else {
        ((sampler *)code)(&r->time, code, mode, r->phase);
    }
    const struct time *const t = &r->time;
    if (marker) {
        /* The CPU already recorded its BUSY sample. Let the worker
           save its local results and halt before inspecting DMEM. */
        const uint32_t start = TICKS_READ();
        while (!(sp[4] & SP_STATUS_HALTED) && TICKS_READ() - start < 4096) {}
    }
    for (unsigned i = 0; i < COUNT(r->sp_regs); ++i)
        r->sp_regs[i] = sp[i];
    r->mi_after = mi[2];
    r->pi_after = pi[4];
    r->cart_after = pi[1];
    for (unsigned i = 0; i < COUNT(r->rsp); ++i)
        r->rsp[i] = dmem[PRS_RSP_RESULT / 4 + i];

    if (!(r->sp_regs[5] | r->sp_regs[6]))
        r->ri_after = ri[4];

    const uint32_t age = t->release_lo - t->edge_hi;
    const uint32_t release = t->release_hi - t->release_lo;
    const uint32_t opening = t->access_lo - t->release_lo;
    const uint32_t pre_cause = t->access_lo - t->pre_cause_lo;
    const uint32_t post_cause = t->post_cause_hi - t->access_hi;
    if ((t->ri_lo ^ t->ri_hi) != BANK || !(t->ri_hi & BANK) ||
        ((t->ri_hi ^ PACKET.before.ri) & ~BANK) || ((r->ri_after ^ t->ri_hi) & ~BANK) ||
        !(t->edge_hi - t->edge_lo) || t->edge_hi - t->edge_lo > 112 ||
        age < r->phase || age > r->phase + (move ? 12 : 4) || release > 16 ||
        opening != PRS_CPU_OPEN + r->opening_goal ||
        pre_cause < 1 || pre_cause > 2 || post_cause < 1 || post_cause > 2 ||
        t->access_hi - t->access_lo > 2048 ||
        (marker && (t->busy > 1 || t->busy_lo - t->access_hi > 12 || t->busy_hi - t->busy_lo > 80)))
        r->flags |= BAD_PHASE;
    if (move && (move->release_half > 1 ||
        2 * ((t->release_lo - move->origin) % 3) + move->release_half != (move->phase + 1) % MOVE_PHASES ||
        2 * ((t->access_lo - move->origin) % 3) + 2 - pre_cause != (move->phase + 3) % MOVE_PHASES ||
        move->lat_before != move->lat || move->lat_after != move->lat))
        r->flags |= BAD_PHASE;

    if (r->pi_before != r->pi_after || (r->pi_before & 7) ||
        r->cart_after != (lw ? 0x10000004u : r->cart_before) ||
        t->value != (lw ? CART_HEADER_WORD : 0))
        r->flags |= BAD_WORD;
    r->errors = inspect_payload(r);
    const unsigned status = SP_STATUS_HALTED | (active ? SP_STATUS_BROKE : 0);
    if ((r->sp_regs[4] & (SP_STATUS_HALTED | SP_STATUS_BROKE)) != status ||
        (r->sp_regs[5] | r->sp_regs[6]) || (r->mi_after & 1) != active ||
        (active && (r->sp_regs[0] != PRS_RSP_DATA + r->dma_bytes ||
                    r->sp_regs[1] != PACKET.ram + r->dma_bytes)) || r->errors)
        r->flags |= BAD_DMA;

    if (active) {
        if (!r->rsp[0] || r->rsp[0] >= PRS_POLL_LIMIT || (!marker && r->rsp[1] != 1) || r->rsp[2] ||
            t->irq_hi - t->release_lo > 4096 || t->irq_hi - t->irq_lo > 2048)
            r->flags |= BAD_DMA;
    } else if (r->rsp[0] != GUARD || r->rsp[1] != GUARD || r->rsp[2] != GUARD ||
               ((t->cause_before | t->cause_after) & IP2)) {
        r->flags |= BAD_DMA;
    }
}

static bool qualified_cart(const struct packet *p)
{
    static const uint32_t domain[] = {0x40, 0x12, 7, 3};
    return p->identity.signature == 0x53437632u && p->identity.firmware_version == 0x00020014u &&
           p->identity.firmware_revision == 2 && !memcmp(p->before.domain, domain, sizeof domain);
}

/* A cartridge access can meet different parts of the SP transfer. Compare the
 * access times only at corresponding launch phases. */
static bool phase_matched(const struct time *a, const struct time *b)
{
    return a->ri_hi == b->ri_hi &&
           a->release_lo - a->edge_hi <= b->release_lo - b->edge_lo &&
           b->release_lo - b->edge_hi <= a->release_lo - a->edge_lo;
}

static int32_t access_clocks(const struct time *t)
{
    /* The Count pairs straddling each Cause read are three CPU
       clocks apart. Recover the half at both access stamps. */
    const int32_t open_half = 2 - (int32_t)(t->access_lo - t->pre_cause_lo);
    const int32_t close_half = (int32_t)(t->post_cause_hi - t->access_hi) - 1;
    return 2 * (int32_t)(t->access_hi - t->access_lo) + close_half - open_half;
}

/* SGI RSP Programmer's Guide, chapter 2. These are minimum delays
   at one scalar instruction per RSP clock and 3/4 Count per clock.
   A late release, fetch or local register access can only move the
   offer later. BREAK trails the first clear BUSY tap by at least
   the fixed scalar tail. */
static void score(struct accu_result *result, struct packet *p)
{
    const bool known = qualified_cart(p);
    const unsigned cells = p->expected / (VISITS * OPENINGS * (p->profile ? COUNT(phases) : 1));
    for (unsigned start = 0; start < p->count; start += cells) {
        const struct row *const group = &p->rows[start];
        const struct time *const idle = &group[group->visit ? cells - 2 : 1].time;
        for (unsigned i = 0; i < cells; ++i) {
            const struct row *const r = &group[i];
            const struct time *const t = &r->time;
            const int32_t span = t->access_hi - t->access_lo;
            const int32_t clocks = access_clocks(t);
            if (r->arm == SP_ONLY) {
                accu_timing_check(result, clocks, 6, 6);
            } else if (r->arm == SHAM || r->arm == EDGE_ALU) {
                accu_timing_check(result, clocks, 219, 219);
            } else if (known) {
                if (!phase_matched(t, idle)) {
                    p->flags |= BAD_PHASE;
                    continue;
                }
                /* One extra RSP slot and one extra Count of CPU runway
                   center the write cut across the measured launch phases. */
                const bool stretch_cut = r->arm == EDGE_CART && r->direction == FROM_SP &&
                                         r->delay == EDGE_STRETCH_DELAY && r->opening_goal == EDGE_STRETCH_OPENING;
                accu_timing_check(result, clocks, stretch_cut ? 221 : 218, stretch_cut ? 222 : 220);
                accu_timing_check(result, clocks - access_clocks(idle), stretch_cut ? 2 : -2, stretch_cut ? 4 : 2);
            }
            if (r->arm >= EDGE_ALU) {
                /* The marker runs at least five RSP scalar slots after
                   the offer. A marker sampled one Count after close and
                   BUSY still set at the subsequent read straddle close. */
                if (r->delay == 448 && (known || r->arm == EDGE_ALU)) {
                    accu_timing_check(result, (t->cause_before & IP2) != 0, 0, 0);
                    accu_timing_check(result, (t->cause_after & IP2) != 0, 1, 1);
                    accu_timing_check(result, t->post_cause_hi - t->access_hi, 1, 2);
                    accu_timing_check(result, t->busy, 1, 1);
                }
                continue;
            }
            if (r->direction == PARKED || (r->arm == CART && !known))
                continue;
            const unsigned samples = PRS_POLL_LIMIT - r->rsp[0];
            const unsigned nominal = r->direction == TO_SP ? 4 : 3;
            accu_timing_check(result, samples, nominal - 1, nominal + 1);
            if (r->arm == CART) {
                const struct row *const sham = r + (r->visit ? 1 : -1);
                if (!phase_matched(t, &sham->time)) {
                    p->flags |= BAD_PHASE;
                    continue;
                }
                accu_timing_check(result, (int32_t)sham->rsp[0] - (int32_t)r->rsp[0], -1, 1);
            }
            const int32_t offer_min = (int32_t)(t->release_lo - t->access_lo) +
                                      (int32_t)((PRS_RSP_PREFIX + r->delay) * 3 / 4);
            const int32_t done_max = (int32_t)(t->irq_hi - t->access_lo) - PRS_IRQ_TAIL * 3 / 4;
            if (r->arm == SP_ONLY && r->delay == 240)
                accu_timing_check(result, done_max <= -4, 1, 1);
            if (r->arm == CART && known && r->delay == 376) {
                accu_timing_check(result, offer_min >= 4, 1, 1);
                accu_timing_check(result, done_max <= span - 4, 1, 1);
            }
            if (r->arm == CART && known && r->delay == 488)
                accu_timing_check(result, offer_min >= span + 2, 1, 1);
        }
    }
}

static void score_move(struct accu_result *result, struct packet *p)
{
    /* The major coordinate is programmed LAT minus the parked 0x40
       baseline. The minor phase comes from the actual LW opening.
       Clock differences are relative to that cohort's parked word. */
    static const uint8_t parked[MOVE_LATS][3] = {
        {218, 218, 219}, {219, 220, 220}, {221, 221, 222},
    };
    static const uint8_t collision[MOVE_LATS][3][COUNT(move_delays)] = {
        {{3, 0, 0, 0, 0}, {2, 3, 0, 0, 0}, {1, 3, 0, 0, 0}},
        {{2, 3, 0, 0, 0}, {0, 1, 3, 0, 0}, {0, 2, 3, 0, 0}},
        {{0, 1, 3, 0, 0}, {0, 0, 2, 3, 0}, {0, 0, 1, 3, 0}},
    };
    const bool known = qualified_cart(p);
    const struct move_row *const rows = (const void *)p->rows;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct move_row *const m = &rows[i];
        const struct row *const r = &m->row;
        const struct time *const t = &r->time;
        const unsigned lat = m->lat - p->before.domain[0];
        const unsigned phase = (t->access_lo - m->origin) % 3;
        const unsigned half = 2 - (t->access_lo - t->pre_cause_lo);
        const unsigned residue = (2 * phase + half) % 3;
        const int32_t clocks = access_clocks(t);
        if (r->direction == PARKED) {
            if (known)
                accu_timing_check(result, clocks, parked[lat][residue], parked[lat][residue]);
            continue;
        }
        if (r->arm == EDGE_ALU) {
            accu_timing_check(result, clocks, 219, 219);
            accu_timing_check(result, t->busy, 1, 1);
        } else if (known) {
            const unsigned cell = i % MOVE_CELLS;
            const unsigned index = p->profile == MOVE_REVERSE ? MOVE_CELLS - 1 - cell : cell;
            const unsigned parked_cell = p->profile == MOVE_REVERSE ? MOVE_CELLS - 1 : 0;
            const struct row *const idle = &rows[i - cell + parked_cell].row;
            if (!phase_matched(t, &idle->time)) {
                p->flags |= BAD_PHASE;
                continue;
            }
            const int32_t want = collision[lat][residue][(index - 1) / MOVE_ARMS];
            const unsigned busy = r->delay > move_delays[0] + lat + (residue != 0);
            accu_timing_check(result, clocks - access_clocks(&idle->time), want, want);
            accu_timing_check(result, t->busy, busy, busy);
        } else {
            continue;
        }
        accu_timing_check(result, (t->cause_before & IP2) != 0, 0, 0);
        accu_timing_check(result, (t->cause_after & IP2) != 0, !m->completion, !m->completion);
        accu_timing_check(result, PRS_POLL_LIMIT - r->rsp[0], 4, 4);
        if (m->completion)
            accu_timing_check(result, (int32_t)(t->irq_lo - t->busy_hi) >= 0, 1, 1);
    }
}

static void capture(struct accu_result *result)
{
    struct packet *const p = &PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    p->restored = snapshot();
    const struct state *const a = &p->saved, *const b = &p->restored;
    if (p->count != p->expected || a->mask != b->mask || ((a->pending ^ b->pending) & ~8u) ||
        a->vi_control != b->vi_control || a->vi_h_start != b->vi_h_start || a->vi_v_start != b->vi_v_start ||
        ((a->ri ^ b->ri) & ~BANK) || b->busy || memcmp(a->pi_regs, b->pi_regs, sizeof a->pi_regs) ||
        memcmp(a->domain, b->domain, sizeof a->domain))
        p->flags |= BAD_RESTORE;

    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags) {
            if (p->profile >= MOVE_FORWARD)
                score_move(result, p);
            else
                score(result, p);
            if (p->flags)
                accu_exact(result, p->flags, 0);
            else if (accu_has_timing(result) && accu_outside(result))
                p->flags |= BAD_TIMING;
        }
    }

    accu_probe_capture(ID, p, sizeof *p + p->count * p->stride);
}

static void measure_move(struct packet *p, uint32_t origin)
{
    struct move_row *const rows = (void *)p->rows;
    /* Each boot visits the same LAT/phase/cut cells in reciprocal order.
       The cart-only arm, ALU marker, LW marker and independent BREAK
       bracket all use the same physical opening and CPU runway. */
    for (unsigned ordinal = 0; ordinal < MOVE_ROWS; ++ordinal) {
        const unsigned i = p->profile == MOVE_REVERSE ? MOVE_ROWS - 1 - ordinal : ordinal;
        const unsigned cell = i % MOVE_CELLS;
        const unsigned phase = i / MOVE_CELLS % MOVE_PHASES;
        const unsigned lat = p->before.domain[0] + i / (MOVE_CELLS * MOVE_PHASES);
        const unsigned arm = cell ? (cell - 1) % MOVE_ARMS : 0;
        if (ordinal % (MOVE_CELLS * MOVE_PHASES) == 0) {
            pi[5] = lat;
            dma_barrier();
        }
        struct move_row *const m = &rows[p->count++];
        *m = (struct move_row){.phase = phase, .origin = origin, .lat = lat, .completion = cell && arm >= 2,
            .row = {.visit = p->profile == MOVE_REVERSE, .phase = MOVE_AGE, .dma_bytes = PRS_EDGE_WRITE,
                    .delay = cell ? move_delays[(cell - 1) / MOVE_ARMS] : 0,
                    .direction = cell ? FROM_SP : PARKED,
                    .arm = cell ? EDGE_ALU + arm % 2 : CART}};
        trial(&m->row, m);
        p->flags |= m->row.flags;
        if ((m->row.sp_regs[5] | m->row.sp_regs[6]) || !(m->row.sp_regs[4] & SP_STATUS_HALTED))
            return;
    }
    pi[5] = p->before.domain[0];
}

static void run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_claim_sp_video(result))
        return;

    const unsigned profile = accu_test_argument();
    const bool full = profile == FULL;
    const bool move = profile >= MOVE_FORWARD;
    const unsigned phase_count = full ? COUNT(phases) : 1;
    const unsigned delay_count = full ? COUNT(delays) : COUNT(compact);
    const unsigned sweep = delay_count * 2 * ARMS;
    const unsigned cells = 2 + sweep + (full ? COUNT(edge_delays) : COUNT(compact_edge)) * 2 * EDGE_ARMS;
    const uint32_t *const image = move ? prs_phase_image : prs_image;
    const uint32_t *const access = move ? prs_phase_access : prs_access;
    const unsigned bytes = 4 * ((move ? prs_phase_end : prs_end) - image);
    const unsigned expected = move ? MOVE_ROWS : VISITS * OPENINGS * phase_count * cells;
    const unsigned stride = move ? sizeof(struct move_row) : sizeof(struct row);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet),
                                        sizeof PACKET + expected * stride);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dcr_source), ACCU_dcr_source_BYTES);

    struct packet *const p = &PACKET;
    *p = (struct packet){
        .magic = MAGIC, .version = move ? 4 : 2, .profile = profile, .expected = expected,
        .stride = stride, .elapsed = TICKS_READ(), .code = (uintptr_t)CODE,
        .access = (uintptr_t)CODE + 4 * (access - image), .entry = PRS_RSP_ENTRY,
        .ram = (uintptr_t)RAM & 0x7fffff, .local = PRS_RSP_DATA, .cart = 0xb0000000u,
        .dma_bytes = PRS_DMA_BYTES, .identity = *accu_boot_cart_identity(), .saved = snapshot(),
    };
    accu_on_cleanup(restore);
    accu_after_cleanup(capture);

    if (bytes > ACCU_paced_wrap_code_BYTES || 4 * (prs_rsp_end - prs_rsp) > 4096 - PRS_RSP_ENTRY ||
        p->saved.busy || (p->saved.pi_regs[2] & 7) || !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    mi[3] = 0x556; /* Expose only SP to CP0 Cause. This leaves pending MI bits alone. */
    p->before = snapshot();
    if (p->before.vi_control || p->before.vi_h_start || p->before.vi_v_start != 0x03ff0000 ||
        p->before.busy || p->before.mask != 1 || !(p->before.ri & REFRESH)) {
        p->flags = BAD_SETUP;
        return;
    }
    uint32_t origin = 0;
    if (move && !accu_rdp_entry_phase(&origin)) {
        p->flags |= BAD_PHASE;
        return;
    }
    accu_install_code(CODE, image, bytes);
    for (unsigned i = 0; i < prs_rsp_end - prs_rsp; ++i)
        imem[PRS_RSP_ENTRY / 4 + i] = prs_rsp[i];

    const unsigned cohorts = phase_count * OPENINGS;
    if (move) {
        measure_move(p, origin);
    } else for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned cohort = 0; cohort < cohorts; ++cohort)
            for (unsigned slot = 0; slot < cells; ++slot) {
                const unsigned group = visit ? cohorts - 1 - cohort : cohort;
                const unsigned cell = visit ? cells - 1 - slot : slot;
                const bool marker = cell >= 2 + sweep;
                const unsigned index = marker ? cell - 2 - sweep : cell >= 2 ? cell - 2 : 0;
                const unsigned arms = marker ? EDGE_ARMS : ARMS;
                const unsigned distance = index / (2 * arms);
                const unsigned direction = cell < 2 ? PARKED : TO_SP + index / arms % 2;
                struct row *const r = &p->rows[p->count++];
                *r = (struct row){.visit = visit, .phase = phases[group / OPENINGS], .opening_goal = group % OPENINGS,
                    .direction = direction,
                    .arm = cell < 2 ? cell : (marker ? EDGE_ALU : 0) + index % arms,
                    .dma_bytes = marker ? (direction == TO_SP ? PRS_EDGE_READ : PRS_EDGE_WRITE) : PRS_DMA_BYTES,
                    .delay = cell < 2 ? 0 : marker ? edge_delays[full ? distance : compact_edge[distance]] :
                                                   delays[full ? distance : compact[distance]]};
                trial(r, NULL);
                p->flags |= r->flags;
                if ((r->sp_regs[5] | r->sp_regs[6]) || !(r->sp_regs[4] & SP_STATUS_HALTED))
                    return;
            }
    sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    p->after = snapshot();

    if (p->after.busy || p->after.pi_regs[2] != p->before.pi_regs[2] ||
        ((p->before.ri ^ p->after.ri) & ~BANK) || p->after.vi_control)
        p->flags |= BAD_SETUP;
}

static const struct accu_parameter_range ranges[] = {
    {FULL, FULL, 1, "Full cart read and SP DMA phase sweep"},
    {MOVE_FORWARD, MOVE_REVERSE, 1, "Move the PI return and SP offer across all launch phases"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = COUNT(ranges)};
const struct accu_test_meta accu_prs_meta = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_pi_rom_sp_tests) = {
    {ID, "pi.cart-word-sp-overlap (Count)", run, .flags = ACCU_TEST_QUIET, .meta = &accu_prs_meta},
    {0},
};
