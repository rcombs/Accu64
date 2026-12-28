#include "pi/cart_sp_stack_reload_layout.h"

/* SOR1 holds the cart LW at site + 0x30 while moving the nearest
   DMEM store or integer consumer. Odd LAT steps can land on
   opposite sides of the SP instruction-fetch service boundary. */
enum {
    SOR_ID = CSJ_ID, SOR_MAGIC = 0x534f5231, /* SOR1 */
    SOR_USE_NOW = SAC_DMEM_1 + 1, SOR_USE_GAP,
    SOR_TUPLES = 4, SOR_ARMS = 2 * 4 + 2 * 5 + 2 * 2,
    SOR_OTHER_PHASES = 2, SOR_TRIPS = 2,
    SOR_BLOCK = SOR_ARMS * SOR_TRIPS * (SCR_PHASES + SOR_OTHER_PHASES),
    SOR_ROWS = SOR_TUPLES * SOR_BLOCK,
};

static const struct {
    uint8_t geometry, arms;
    uintptr_t site;
} sor_geometry[] = {
    {SAC_IMEM_0, SCS_COPY, SCR_IMEM}, {SAC_BRANCH, SCS_COPY, SCR_IMEM},
    {SAC_DMEM_0, SCS_ARMS, SCR_DMEM}, {SAC_DMEM_1, SCS_ARMS, SCR_DMEM},
    {SOR_USE_NOW, 2, SCR_DMEM}, {SOR_USE_GAP, 2, SCR_DMEM},
};

struct sor_packet {
    uint32_t magic, version, profile, expected, complete, flags, stride;
    uint32_t runner, origin, hsync, ri, status[2], compare[2], busy[2];
    struct scs_cart_timing pi;
    struct accu_cart_identity identity;
    uint32_t cart_scored, observed[SOR_TUPLES][4];
    struct sac_row rows[SOR_ROWS];
};

#define SOR_PACKET (*(struct sor_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof SOR_PACKET <= ACCU_probe_packet_BYTES &&
               offsetof(struct sor_packet, rows) == 220, "SOR1 packet layout");

static bool sor_compact(unsigned profile)
{
    return profile == 0 || profile == ACCU_RECIPROCAL_COMPACT;
}

static unsigned sor_block(unsigned profile)
{
    return sor_compact(profile) ? SOR_ARMS : SOR_BLOCK;
}

static struct sac_row sor_case(unsigned profile, unsigned visit, uintptr_t cart)
{
    const bool compact = sor_compact(profile);
    unsigned slot = visit % sor_block(profile);
    const bool other = slot >= SOR_ARMS * SOR_TRIPS * SCR_PHASES;
    if (other)
        slot -= SOR_ARMS * SOR_TRIPS * SCR_PHASES;
    const unsigned phases = compact ? 1 : other ? SOR_OTHER_PHASES : SCR_PHASES;
    const unsigned trips = compact ? 1 : SOR_TRIPS;
    for (unsigned i = 0; i < sizeof sor_geometry / sizeof *sor_geometry; ++i) {
        const unsigned arms = sor_geometry[i].arms;
        const unsigned cells = arms * phases * trips;
        if (slot < cells) {
            const uintptr_t pc = sor_geometry[i].site;
            return (struct sac_row){
                .geometry = sor_geometry[i].geometry,
                .run = {.pc = other ? pc ^ 0x1000u : pc, .source = cart,
                        .phase = slot / arms % phases, .count = slot / (arms * phases) ? 4 : 1,
                        .arm = slot % arms},
            };
        }
        slot -= cells;
    }
    __builtin_unreachable();
}

static void sor_measure(const struct sor_packet *p, struct sac_row *r)
{
    uint32_t code[SCR_BODY_BYTES / sizeof(uint32_t)];
    sac_prepare_code(r, code);
    if (r->geometry >= SOR_USE_NOW) {
        /* The dependent ADDU and an independent ALU instruction trade
           slots. The later tap and the count of instructions are fixed. */
        const unsigned use = r->geometry == SOR_USE_NOW ? SAC_AFTER_0_OFF : SAC_AFTER_1_OFF;
        code[use / 4] = code[SAC_ACCUM_OFF / 4];
        code[SAC_ACCUM_OFF / 4] = sac_body[SAC_AFTER_0_OFF / 4];
    }
    sac_measure_body(r, code, p->origin, p->pi.first, p->hsync, p->ri);
}

static bool sor_wait_pi(void)
{
    const uint32_t start = TICKS_READ();
    while (*PI_STATUS & 3) {
        if (TICKS_READ() - start >= TICKS_FROM_MS(4))
            return false;
    }
    return true;
}

static bool sor_set_latency(struct sor_packet *p, unsigned tuple)
{
    if (!sor_wait_pi() || (*PI_STATUS & 15))
        return false;

    /* N64 Programming Manual §27.1 defines the Domain 1 tuple.
       Only its latency field changes between measurements. */
    scs_pi[0] = scs_dom1[0] + tuple;
    __asm__ volatile("sync" ::: "memory");
    bool match = true;
    for (unsigned i = 0; i < 4; ++i) {
        p->observed[tuple][i] = scs_pi[i];
        match &= p->observed[tuple][i] == scs_dom1[i] + (i == 0 ? tuple : 0);
    }
    return match && !(*PI_STATUS & 15);
}

static void sor_restore(void)
{
    struct sor_packet *const p = &SOR_PACKET;
    if (p->pi.set) {
        if (sor_wait_pi())
            scs_restore_pi(&p->pi);
        else
            p->flags |= SCR_BAD_RESTORE;
    }
    accu_probe_restore_rdp_sp_video();
}

static void sor_capture(struct accu_result *result)
{
    struct sor_packet *const p = &SOR_PACKET;
    p->status[1] = C0_STATUS();
    p->compare[1] = C0_COMPARE();
    const bool restored = scs_check_pi_restore(&p->pi);
    if (p->status[1] != p->status[0] || p->compare[1] != p->compare[0] || !restored)
        p->flags |= SCR_BAD_RESTORE;
    if ((p->flags & ~CBI_BAD_TIMING) && result->kind != ACCU_FAULT)
        accu_exact(result, p->flags & ~CBI_BAD_TIMING, 0);
    accu_probe_capture(SOR_ID, p, offsetof(struct sor_packet, rows) + p->complete * sizeof *p->rows);
}

static bool sor_matched(const struct sor_packet *p)
{
    /* Match all tuples and shams at each site and realized DPC phase
       to a common rising refresh BANK age. */
    uint32_t lo[2][SCR_PHASES] = {{0}}, hi[2][SCR_PHASES] = {{0}}, ri[2][SCR_PHASES] = {{0}};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct scs_row *const r = &p->rows[i].run;
        const struct scr_sample *const s = &r->s;
        const unsigned site = r->pc == SCR_IMEM, phase = r->phase;
        const uint32_t lower = s->open[2] - s->edge[1], upper = s->open[2] - s->edge[0];
        if (!hi[site][phase] || upper < hi[site][phase])
            hi[site][phase] = upper;
        if (lower > lo[site][phase])
            lo[site][phase] = lower;
        if (!ri[site][phase])
            ri[site][phase] = s->ri[0];
        if (lo[site][phase] > hi[site][phase] || ri[site][phase] != s->ri[0])
            return false;
    }
    return true;
}

static void sor_grade(struct sor_packet *p, struct accu_result *result)
{
    const unsigned block = sor_block(p->profile);
    const bool reverse = p->profile == ACCU_RECIPROCAL_REVERSE;
    for (unsigned i = 0; i < p->complete; ++i) {
        const unsigned visit = reverse ? p->expected - 1 - i : i;
        const unsigned tuple = visit / block;
        struct sac_row *const r = &p->rows[i];
        const bool immediate = r->geometry == SOR_USE_NOW ||
                               (r->geometry == SAC_DMEM_0 && r->run.arm == SCS_COPY);
        /* Each pair of LAT steps adds one three-CPU-clock RCP cycle.
           On SC64 2.20.2 an immediate dependent use rounds each odd
           step up. All other arms round down at the same phase. */
        const unsigned extra = 3 * (tuple / 2 + (immediate && (tuple & 1)));
        bool good = sac_timing(r, p->cart_scored, extra, result);
        if (tuple & 1 && (!scs_loads(r->run.arm) || p->cart_scored)) {
            const struct sac_row *const even = &p->rows[reverse ? i + block : i - block];
            const int32_t delta = (int32_t)r->run.clocks - (int32_t)even->run.clocks;
            const int32_t expected = scs_loads(r->run.arm) && immediate ? 3 * r->run.count : 0;
            accu_timing_check(result, delta, expected, expected);
            good &= delta == expected;
        }
        if (!good) {
            r->run.flags |= CBI_BAD_TIMING;
            p->flags |= CBI_BAD_TIMING;
        }
    }
}

void accu_cart_sp_stack_reload(struct accu_result *result);

static void sor_test(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    if (profile >= CSJ_FORWARD && profile <= CSJ_COMPACT) {
        accu_cart_sp_stack_reload(result);
        return;
    }
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct sor_packet *const p = &SOR_PACKET;
    memset(p, 0, offsetof(struct sor_packet, rows));
    p->magic = SOR_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->expected = SOR_TUPLES * sor_block(p->profile);
    p->stride = sizeof *p->rows;
    p->runner = SCR_RUNNER;
    p->pi.page = SCS_PI_PAGE;
    p->status[0] = C0_STATUS();
    p->compare[0] = C0_COMPARE();
    accu_after_cleanup(sor_capture);
    if (!accu_probe_claim_rdp_sp_video(result)) {
        p->flags = SCR_BAD_SETUP;
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_on_cleanup(sor_restore);
    if (!accu_probe_quiet_ntsc_video() || !sor_wait_pi() ||
        !scs_prepare_cart(&p->pi) || (p->busy[0] = accu_refresh_devices_busy()) ||
        !accu_rdp_entry_phase(&p->origin)) {
        p->flags = SCR_BAD_SETUP;
        return;
    }
    p->hsync = refresh_read(0xa440001cu);
    p->ri = refresh_read(0xa4700010u);
    if (p->hsync != REFRESH_NTSC_TOTAL || !(p->ri & RI_ENABLE)) {
        p->flags = SCR_BAD_SETUP;
        return;
    }
    p->identity = *accu_boot_cart_identity();
    p->cart_scored = scs_known_cart(p->identity);
    accu_install_code((void *)SCR_RUNNER, scr_runner, SCR_RUN_BYTES);
    accu_install_code((void *)(SCR_RUNNER + (scr_ledger_capture - scr_runner) * sizeof(uint32_t)),
                      sac_taps, 2 * sizeof *sac_taps);
    const unsigned block = sor_block(p->profile);
    const bool reverse = p->profile == ACCU_RECIPROCAL_REVERSE;
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned visit = reverse ? p->expected - 1 - i : i;
        if (!(i % block) && !sor_set_latency(p, visit / block)) {
            p->flags |= SCR_BAD_SETUP;
            break;
        }
        struct sac_row *const r = &p->rows[p->complete++];
        *r = sor_case(p->profile, visit, p->pi.cart);
        sor_measure(p, r);
        p->flags |= r->run.flags;
    }
    p->busy[1] = accu_refresh_devices_busy();
    if (p->busy[1] || p->complete != p->expected)
        p->flags |= SCR_BAD_SETUP;
    if (!p->flags && !sor_matched(p))
        p->flags |= SCR_BAD_MATCH;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        sor_grade(p, result);
}

static const struct accu_parameter_range sor_ranges[] = {
    {ACCU_RECIPROCAL_FORWARD, ACCU_RECIPROCAL_COMPACT, 1, "Forward, reverse, compact"},
    {CSJ_FORWARD, CSJ_COMPACT, 1, "Cartridge SP reload and redirect, forward, reverse, compact"},
};
static const struct accu_parameters sor_parameters = {
    .ranges = sor_ranges, .range_count = sizeof sor_ranges / sizeof *sor_ranges,
};
const struct accu_test_meta accu_meta_4055 = {.parameters = &sor_parameters};
