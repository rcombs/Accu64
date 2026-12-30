#include "ifetch_ri_bus_layout.h"

enum {
    RBS_MAGIC = 0x52425331, RBS_FORWARD = 0x134, RBS_REVERSE,
    RBS_PI_BUSY = 3, RBS_PI_PENDING = 8, RBS_MI_PI = 16,
    RBS_WORDS = 16, RBS_LENGTH_BYTES = 4 * RBS_WORDS,
    RBS_EMPTY = 0xafe9267d, RBS_GUARD = 0x154c10be,
    RBS_SHIFT = 1200, RBS_HORIZONTAL = 3093,
    RBS_CROSS_LEAD = 414, RBS_QUIET_LEAD = 530, RBS_BAD_BANK = 0x20000,
};
enum { RBS_FETCH, RBS_BANK_BEFORE, RBS_BANK_EDGE, RBS_BANK_AFTER,
       RBS_RAM_BEFORE, RBS_RAM_EDGE, RBS_RAM_AFTER, RBS_RAM_LATE, RBS_ARMS };
static const uint16_t rbs_leads[] = {315, 360, 395, 405, RBS_CROSS_LEAD, 423, 450, RBS_QUIET_LEAD};
static const uint16_t rbs_taps[] = {0, 199, 209, 219, 187, 206, 218, 285};
enum {
    RBS_LEADS = sizeof rbs_leads / sizeof rbs_leads[0],
    RBS_COMBINATIONS = RBS_LEADS * RBS_ARMS * 2,
    RBS_ROWS = RBS_COMBINATIONS * 4,
};

struct rbs_live {
    uint32_t lead, tap, address, length, offer, offer_close, value;
};
struct rbs_row {
    struct spp_row common;
    uint32_t active, no_cross, lead, arm, sample, offer[2], pi, mi;
    uint32_t drain_open, drain_close, pi_first, pi_last;
};
struct rbs_packet {
    struct spa_header header;
    struct spa_clock clock;
    struct scs_cart_timing cart;
    uint32_t destination, saved_pi[2], pi_owned, saved_ram[RBS_WORDS + 2];
    uint32_t failed_witness;
    struct dsr_clock_marker failed_marker;
    uint32_t payload_fail_row, payload_fail_mask, payload_fail_at, payload_fail_value;
    struct rbs_row rows[RBS_ROWS];
};

#define RBS_PACKET (*(struct rbs_packet *)ACCU_SCRATCH(probe_packet))
#define RBS_FIT (*(struct local_fit *)(&RBS_PACKET + 1))
#define RBS_WORK (*(struct spa_visit *)(&RBS_FIT + 1))
#define RBS_LIVE (*(struct rbs_live *)((uintptr_t)&SCR_LIVE + SCR_LIVE_BYTES))
#define RBS_DEST (ACCU_SCRATCH_BASE + ACCU_semantic_data_OFFSET + 0x800)
static volatile uint32_t *const rbs_pi = (void *)0xa4600000;
static volatile uint32_t *const rbs_dest = (void *)(RBS_DEST | 0x20000000);
extern const uint32_t rbs_hook[], rbs_pi_store[], rbs_to_gate[], rbs_commit[], rbs_to_restore[], rbs_observer[];
extern const uint32_t scr_absolute_ri[], scr_absolute_prime[], scr_done_store[], scr_restore_regs[];
extern const uint32_t scr_after_close[], scr_spill[], scr_post_ri[], scr_post_vi[];
extern const uint32_t rbs_wait[], rbs_to_spill[], rbs_zero_t1[];

_Static_assert(SCR_LIVE_BYTES + sizeof(struct rbs_live) <= ACCU_cache_pressure_live_BYTES &&
               SCR_LIVE_BYTES + offsetof(struct rbs_live, offer) == RBS_OFFER &&
               sizeof RBS_PACKET + sizeof RBS_FIT + sizeof RBS_WORK <= ACCU_probe_packet_BYTES - 64 &&
               sizeof(struct rbs_row) == 424 && RBS_DEST % 128 == 0 &&
               (RBH_PRIME & 0x1fffffffu) < (RBS_DEST & 0x1fffffffu) - 4 &&
               RBH_DATA < RBS_DEST - 4 &&
               RBS_DEST + RBS_LENGTH_BYTES + 4 <=
                   ACCU_SCRATCH_BASE + ACCU_semantic_data_OFFSET + ACCU_semantic_data_BYTES,
               "RBS1 working record, published cart parcel and full edge evidence");

static uintptr_t rbs_pc(const uint32_t *symbol)
{
    return RBS_HOOK + 4 * (symbol - rbs_hook);
}

static uintptr_t rbs_runner_pc(const uint32_t *symbol)
{
    return SCR_RUNNER + 4 * (symbol - scr_runner);
}

static void rbs_branch(uintptr_t from, uintptr_t to)
{
    const uint32_t branch[] = {0x10000000u | (uint16_t)(((intptr_t)to - (intptr_t)from) / 4 - 1), 0};
    accu_install_code((void *)from, branch, sizeof branch);
}

static void rbs_install(void)
{
    const uint32_t nop[] = {0, 0};
    const uint32_t limit = (*scr_warm_limit & 0xffff0000u) | (SCR_BODY - SCR_RUNNER);
    accu_install_code((void *)RBS_HOOK, rbs_hook, RBS_HOOK_BYTES);
    accu_install_code((void *)SCR_BODY, rbs_observer, SCR_BODY_BYTES);
    accu_install_code((void *)rbs_runner_pc(scr_warm_limit), &limit, sizeof limit);
    rbs_branch(rbs_runner_pc(scr_bank_poll), RBS_HOOK);
    rbs_branch(rbs_pc(rbs_to_gate), rbs_runner_pc(scr_absolute_gate));
    rbs_branch(rbs_runner_pc(scr_done_store), rbs_pc(rbs_commit));
    rbs_branch(rbs_pc(rbs_to_restore), rbs_runner_pc(scr_restore_regs));
    rbs_branch(rbs_runner_pc(scr_after_close), rbs_pc(rbs_wait));
    rbs_branch(rbs_pc(rbs_to_spill), rbs_runner_pc(scr_spill));
    accu_install_code((void *)rbs_runner_pc(scr_absolute_ri), nop, sizeof nop[0]);
    accu_install_code((void *)rbs_runner_pc(scr_absolute_prime), nop, sizeof nop);
    accu_install_code((void *)rbs_runner_pc(scr_post_ri), rbs_zero_t1, sizeof(uint32_t));
    accu_install_code((void *)rbs_runner_pc(scr_post_vi), rbs_zero_t1, sizeof(uint32_t));
    volatile uint32_t *const imem = (void *)SCR_IMEM;
    for (unsigned i = 0; i < SPA_WORDS; ++i)
        imem[i] = spa_body[i];
    __asm__ volatile("sync" ::: "memory");
}

static bool rbs_drain(void)
{
    const uint32_t start = TICKS_READ();
    while (rbs_pi[4] & RBS_PI_BUSY)
        if (TICKS_READ() - start > TICKS_FROM_MS(10))
            return false;
    return true;
}

static bool rbs_observe_drain(struct rbs_row *row)
{
    row->drain_open = TICKS_READ();
    row->pi_first = rbs_pi[4];
    row->pi_last = row->pi_first;
    while ((row->pi_last & RBS_PI_BUSY) && TICKS_READ() - row->drain_open < TICKS_FROM_MS(25))
        row->pi_last = rbs_pi[4];
    row->drain_close = TICKS_READ();
    row->pi = rbs_pi[4];
    row->mi = refresh_read(0xa4300008u);
    return !(row->pi & RBS_PI_BUSY);
}

static void rbs_cleanup(void)
{
    struct rbs_packet *const p = &RBS_PACKET;
    if (p->pi_owned) {
        if (!rbs_drain()) {
            rbs_pi[4] = 1;
            p->header.flags |= SCR_BAD_RESTORE;
        }
        rbs_pi[4] = 2;
        rbs_pi[0] = p->saved_pi[0];
        rbs_pi[1] = p->saved_pi[1];
        for (int i = -1; i <= RBS_WORDS; ++i)
            rbs_dest[i] = p->saved_ram[i + 1];
        scs_restore_pi(&p->cart);
        __asm__ volatile("sync" ::: "memory");
        if (rbs_pi[0] != p->saved_pi[0] || rbs_pi[1] != p->saved_pi[1] ||
            !scs_check_pi_restore(&p->cart) || (rbs_pi[4] & 15))
            p->header.flags |= SCR_BAD_RESTORE;
    }
    spa_cleanup();
}

static unsigned rbs_fetch_bias(unsigned phase)
{
    const unsigned bias[] = {0, 2, 1};
    return bias[phase % 3];
}

static bool rbs_offer_inside(const struct rbs_row *row, const struct spa_visit *r, int lo, int hi)
{
    const int first = 2 * (int32_t)(row->offer[0] - r->target) - (int)r->half;
    const int last = 2 * (int32_t)(row->offer[1] - r->target) - (int)r->half;
    return lo <= first && last <= hi;
}

static unsigned rbs_grade_live(const struct rbs_row *row, const struct spa_visit *r)
{
    /* Keep the edge enclosure in half-CPU clocks. This is the qualified
       first-phase crossing, with the second phase retained as a control. */
    const bool crossing = r->phase == 1 && !row->no_cross && row->lead == RBS_CROSS_LEAD &&
                          r->edge[0] >= 840 && r->edge[1] <= 848;
    if (row->arm == RBS_FETCH) {
        const int quiet = 392 + 30 * SPA_TERMINAL_SLOT + rbs_fetch_bias(r->phase);
        const int excess = (int)r->clocks - quiet;
        /* Select one of two service steps, even where the offer and BANK
           brackets do not distinguish which step original hardware takes. */
        int step = excess <= 1 ? 0 : 3;
        if (r->phase == 1 && row->no_cross && row->lead == RBS_QUIET_LEAD) {
            if (rbs_offer_inside(row, r, -1055, -1051))
                step = 3;
            else if (rbs_offer_inside(row, r, -1059, -1055))
                step = 0;
        } else if (crossing && rbs_offer_inside(row, r, -827, -817)) {
            step = 0;
        }
        return accu_timing_in_range(excess, step, step) ? 0 : SPA_BAD_APERTURE;
    }
    if (crossing && row->arm == RBS_BANK_EDGE && rbs_offer_inside(row, r, -823, -819)) {
        const int open = 2 * (int32_t)(r->s.seed - r->target) - (int)r->half;
        if (open == 425) {
            const bool new_bank = !((r->line - r->guard_line) & 1u);
            const bool read_new = !!(row->sample & RI_BANK) == new_bank;
            const int width = 2 * (int32_t)(r->s.early - r->s.seed);
            const bool valid_width = accu_timing_in_range(width, 30, 32);
            /* This grades the sampled bit and its aperture. The interval
               between the two stamps does not locate the BANK latch. */
            return (read_new ? RBS_BAD_BANK : 0) | (valid_width ? 0 : SPA_BAD_APERTURE);
        }
    }
    return 0;
}

static void rbs_capture(struct accu_result *result)
{
    struct rbs_packet *const p = &RBS_PACKET;
    if (result->kind != ACCU_FAULT && !p->header.flags && p->clock.visits == RBS_ROWS) {
        struct spa_visit *const r = &RBS_WORK;
        for (unsigned i = 0; i < p->clock.visits; ++i) {
            struct rbs_row *const row = &p->rows[i];
            if (!row->active)
                continue;
            memcpy(r, row->common.visit, sizeof row->common.visit);
            r->flags = rbs_grade_live(row, r);
            p->header.flags |= r->flags;
            p->clock.flags |= r->flags;
            memcpy(row->common.visit, r, sizeof row->common.visit);
        }
    }
    spa_finish(&p->header, result);
    accu_probe_capture(PROBE_ID, p, offsetof(struct rbs_packet, rows) + p->clock.visits * sizeof p->rows[0]);
}

static void rbs_witness(struct local_bound *edge, const struct spa_clock *g,
                        struct spa_visit *r, unsigned i, unsigned j, int64_t rate)
{
    if (spa_witness(edge, g, &r->witness[j], i * SPA_WITNESSES + j, rate))
        return;
    if (!RBS_PACKET.failed_witness) {
        RBS_PACKET.failed_witness = 1 + i * SPA_WITNESSES + j;
        RBS_PACKET.failed_marker = r->witness[j];
    }
    r->flags |= SPA_BAD_WITNESS;
}

static uint32_t rbs_word(const struct rbs_packet *p, unsigned word)
{
    return SCS_CART_FIRST + (p->cart.first + word) * SCS_CART_STEP;
}

static void rbs_measure(struct rbs_row *row, struct spa_visit *r, const struct spa_clock *g,
                        const struct spa_launch *plan)
{
    const uint32_t target = plan->target;
    const uint32_t guard_time = target - TICKS_FROM_US(500);
    while ((int32_t)(TICKS_READ() - guard_time) < 0) {}
    const uint32_t sp = *cbi_sp_status;
    if (!cbi_halted(sp) || accu_refresh_devices_busy() || (rbs_pi[4] & 15) ||
        !refresh_pause_guard(&spa_armed, &r->guard, true, true)) {
        r->flags |= SPA_BAD_GUARD;
        return;
    }
    r->ri_before = refresh_read(0xa4700010u);
    r->target = target;
    r->line = plan->line;
    r->planned[0] = plan->lower;
    r->planned[1] = plan->upper;
    if (target - TICKS_READ() < row->lead + 128) {
        r->flags |= SCR_BAD_PHASE;
        return;
    }
    SCR_LIVE.sample.done = 0;
    SCR_LIVE.sample.seed = target;
    scs_launch(row->arm == RBS_FETCH ? SCR_IMEM : SCR_BODY, g->origin, r->phase);
    r->s = SCR_LIVE.sample;
    r->terminal = SCR_LIVE.early_copy;
    row->offer[0] = RBS_LIVE.offer;
    row->offer[1] = RBS_LIVE.offer_close;
    row->sample = RBS_LIVE.value;
    if (!rbs_observe_drain(row)) {
        r->flags |= SCR_BAD_SETUP;
        return;
    }
    if (row->pi != (row->active ? RBS_PI_PENDING : 0) ||
        !!(row->mi & RBS_MI_PI) != row->active || *cbi_sp_status != sp)
        r->flags |= STROBE_CONTEXT_BAD;
    rbs_pi[4] = 2;
    r->resume_lo = TICKS_READ();
    r->ri_restored = refresh_read(0xa4700010u);
    r->resume_hi = TICKS_READ();
    if (((r->ri_restored ^ g->ri) & ~RI_BANK) || (rbs_pi[4] & 15) ||
        refresh_read(0xa4400000u) ||
        (refresh_read(0xa4300008u) & RBS_MI_PI))
        r->flags |= SCR_BAD_RESTORE;
    for (int i = -1; i <= RBS_WORDS; ++i) {
        const uint32_t expected = i < 0 || i == RBS_WORDS ? RBS_GUARD :
                                  row->active ? rbs_word(&RBS_PACKET, i) : RBS_EMPTY;
        const uint32_t raw = rbs_dest[i];
        if (raw != expected) {
            if (!RBS_PACKET.payload_fail_mask) {
                RBS_PACKET.payload_fail_row = g->visits - 1;
                RBS_PACKET.payload_fail_at = (uintptr_t)(rbs_dest + i);
                RBS_PACKET.payload_fail_value = raw;
            }
            RBS_PACKET.payload_fail_mask |= 1u << (i + 1);
            r->flags |= SCR_BAD_WORD;
        }
    }
}

static void rbs_check(struct rbs_row *row, struct spa_visit *r, const struct spa_clock *g,
                      const struct local_bound *edge, int64_t rate)
{
    const struct scr_sample *const s = &r->s;
    if (!s->done || s->open[2] != r->target || s->vi ||
        s->prime != SCR_PRIME_WORD || s->marker != SCR_TAG ||
        row->offer[0] - (r->target - row->lead) > 4 ||
        row->offer[1] - row->offer[0] > 12) {
        r->flags |= SCR_BAD_PHASE;
        return;
    }
    const uint32_t stamps[] = {s->open[0], s->open[1], s->open[2], s->close[0], s->close[1], s->close[2]};
    r->half = s->open[1] - s->open[0] - 1;
    if (2 * ((s->open[2] - g->origin) % 3) + r->half != r->phase ||
        !accu_count_phase_cycles(stamps, &r->clocks) || !spa_enclose(r, g, edge, rate, 1)) {
        r->flags |= SCR_BAD_PHASE;
        return;
    }
    if (row->no_cross) {
        if (r->edge[0] <= 2 * (int32_t)r->clocks + 8)
            r->flags |= LOCAL_BAD_FIT;
    } else if (r->edge[0] < 600 || r->edge[1] > 1150) {
        r->flags |= LOCAL_BAD_FIT;
    }
    r->classification = row->no_cross ? SPA_QUIET_CLASS : SPA_CROSSING_CLASS;
    if (row->arm == RBS_FETCH) {
        const unsigned phase_bias = rbs_fetch_bias(r->phase);
        const unsigned quiet = 392 + 30 * SPA_TERMINAL_SLOT + phase_bias;
        const int predicted = row->no_cross ? 0 : spa_crossing_excess(r->edge[0], r->edge[1], phase_bias);
        if ((!row->active && predicted >= 0 && r->clocks != quiet + (unsigned)predicted) ||
            (s->seed - s->late < 15 * SPA_TAP_FIRST) || (s->gpr - r->terminal != 150))
            r->flags |= CBI_BAD_TIMING;
    } else if (row->arm < RBS_RAM_BEFORE) {
        if ((row->sample ^ g->ri) & ~RI_BANK)
            r->flags |= SCR_BAD_WORD;
        const bool new_bank = !((r->line - r->guard_line) & 1u);
        const int32_t open = 4 * (int32_t)(s->seed - s->open[2]) - 2 * (int32_t)r->half;
        const int32_t close = 4 * (int32_t)(s->early - s->open[2]) - 2 * (int32_t)r->half + 2;
        if (!row->active && ((close < r->edge[0] && !!(row->sample & RI_BANK) == new_bank) ||
                             (open > r->edge[1] && !!(row->sample & RI_BANK) != new_bank)))
            r->flags |= CBI_BAD_TIMING;
    } else {
        const uint32_t expected = rbs_word(&RBS_PACKET, RBS_WORDS - 1);
        if (row->sample != RBS_EMPTY && (!row->active || row->sample != expected))
            r->flags |= SCR_BAD_WORD;
    }
}

static void rbs_run(struct accu_result *result, unsigned profile)
{
    if (!spa_selected(profile)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct rbs_packet *const p = &RBS_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    p->header = (struct spa_header){.magic = RBS_MAGIC, .version = 4, .profile = profile, .groups = 1};
    if (!spa_prepare(result, &p->header, rbs_capture))
        return;
    accu_on_cleanup(rbs_cleanup);
    p->saved_pi[0] = rbs_pi[0];
    p->saved_pi[1] = rbs_pi[1];
    for (int i = -1; i <= RBS_WORDS; ++i)
        p->saved_ram[i + 1] = rbs_dest[i];
    p->pi_owned = 1;
    p->destination = RBS_DEST & 0x1fffffff;
    if (!scs_prepare_cart(&p->cart)) {
        p->header.flags |= SCR_BAD_SETUP;
        return;
    }
    struct refresh_vi_horizontal saved;
    struct spa_clock *const g = &p->clock;
    if (!spa_train_waveform(g, &RBS_FIT, &saved, RBS_HORIZONTAL)) {
        p->header.flags |= g->flags;
        refresh_vi_restore_horizontal(&saved);
        return;
    }
    rbs_install();
    const int64_t rate = spa_rate(g);
    struct local_bound edge = local_project(&RBS_FIT, spa_line(g, TICKS_READ(), rate));
    const uint32_t nop = 0;
    for (unsigned i = 0; i < RBS_ROWS; ++i) {
        const unsigned index = profile == RBS_REVERSE ? RBS_ROWS - i - 1 : i;
        struct rbs_row *const row = &p->rows[g->visits++];
        struct spa_visit *const r = &RBS_WORK;
        const unsigned slot = index / (2 * RBS_COMBINATIONS);
        row->active = index & 1;
        row->arm = index / 2 % RBS_ARMS;
        row->lead = rbs_leads[index / (2 * RBS_ARMS) % RBS_LEADS];
        row->no_cross = (index / RBS_COMBINATIONS) & 1;
        *r = (struct spa_visit){.slot = slot, .automatic = 1, .phase = slot ? 4 : 1};
        const unsigned age = SPA_EDGE_CLOCK + (slot ? 12 : 2) + row->no_cross * RBS_SHIFT;
        accu_install_code((void *)rbs_pc(rbs_pi_store), row->active ? rbs_pi_store : &nop, sizeof nop);
        rbs_dest[-1] = rbs_dest[RBS_WORDS] = RBS_GUARD;
        for (unsigned j = 0; j < RBS_WORDS; ++j)
            rbs_dest[j] = RBS_EMPTY;
        rbs_pi[0] = p->destination;
        rbs_pi[1] = p->cart.cart & 0x1fffffff;
        RBS_LIVE = (struct rbs_live){
            .lead = row->lead, .tap = rbs_taps[row->arm],
            .address = row->arm < RBS_RAM_BEFORE ? 0xa4700010u : (uintptr_t)(rbs_dest + RBS_WORDS - 1),
            .length = RBS_LENGTH_BYTES - 1,
        };
        __asm__ volatile("sync" ::: "memory");
        for (unsigned j = 0; j < 2; ++j)
            rbs_witness(&edge, g, r, i, j, rate);
        if (!r->flags) {
            struct spa_launch plan;
            if (spa_schedule(&plan, g, r, &edge, rate, age) ||
                spa_schedule(&plan, g, r, &edge, rate, age + 1))
                rbs_measure(row, r, g, &plan);
            else
                r->flags |= SCR_BAD_PHASE;
        }
        if (!r->flags) {
            for (unsigned j = 2; j < SPA_WITNESSES; ++j)
                rbs_witness(&edge, g, r, i, j, rate);
            if (!r->flags)
                rbs_check(row, r, g, &edge, rate);
        }
        spp_record(&row->common, r);
        g->flags |= r->flags;
        if (r->flags & ~CBI_BAD_TIMING)
            break;
    }
    for (unsigned i = 0; i < SPA_WORDS; ++i)
        if (((volatile const uint32_t *)SCR_IMEM)[i] != spa_body[i])
            g->flags |= SCR_BAD_CODE;
    p->header.flags |= g->flags;
    refresh_vi_restore_horizontal(&saved);
}
