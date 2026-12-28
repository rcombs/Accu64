/* SLR1 keeps the parent worker's instruction locations and samples
   both sides of the parcel seam in each DPC-relative physical phase.
   The CPU and RSP tags stay the same when the address assignment moves. */
enum { SLR_ID = 4050, SLR_MAGIC = 0x534c5231 }; /* SLR1 */
enum { SLR_FINE = COUNT(cuts), SLR_MAX_SHOTS = 768, SLR_BAD_ORDER = 64 };
static const struct cut slr_fine[] = {
    {40, 50}, {40, 51}, {40, 52}, {40, 53}, {40, 54}, {40, 55}, {40, 56},
    {40, 57}, {40, 58}, {40, 59}, {40, 60}, {40, 61}, {40, 62},
};
enum {
    SLR_XBUS = SLR_FINE + COUNT(slr_fine),
    SLR_XBUS_EARLY = SLR_XBUS + 1, SLR_XBUS_LATE = SLR_XBUS + 2, SLR_XBUS_MIDDLE = SLR_XBUS + 12,
};
static const struct cut slr_xbus[] = {
    {24, 0}, {24, 4}, {24, 8}, {24, 12}, {24, 16}, {24, 20},
    {24, 24}, {24, 28}, {24, 32}, {24, 36}, {24, 40}, {24, 44},
    {24, 5}, {24, 6}, {24, 7},
};
enum { SLR_QUIET_BRIDGE = SLR_XBUS + COUNT(slr_xbus) };
_Static_assert((unsigned)SLR_MAX_SHOTS <= ROWS, "SLR1 fits the shared SLP1 packet");

extern const uint32_t accu_slp_warm_limit[], accu_slp_status_base[];
extern const uint32_t accu_slr_bank_wait[], accu_slr_cpu_end[], accu_slr_warm_limit[];

struct slr_shot {
    uint8_t mode, cut, cpu, rsp, placement, phase;
};

struct slr_schedule {
    unsigned count, placement, phase;
    struct slr_shot shots[SLR_MAX_SHOTS];
};

static void slr_add(struct slr_schedule *s, unsigned mode, unsigned cut, unsigned cpu, unsigned rsp)
{
    if (s->count < COUNT(s->shots))
        s->shots[s->count] = (struct slr_shot){mode, cut, cpu, rsp, s->placement, s->phase};
    ++s->count;
}

static void slr_cross(struct slr_schedule *s, unsigned mode, unsigned cut)
{
    slr_add(s, mode, cut, CPU_WRITE, RSP_READ);
    slr_add(s, mode, cut, CPU_READ, RSP_WRITE);
}

static struct cut slr_timing(unsigned cut)
{
    if (cut == SLR_QUIET_BRIDGE)
        return cuts[3];
    return cut < SLR_FINE ? cuts[cut] : cut < SLR_XBUS ? slr_fine[cut - SLR_FINE] : slr_xbus[cut - SLR_XBUS];
}

static void slr_trial(struct packet *p, const struct slr_shot *shot)
{
    if (p->flags & (BAD_SETUP | BAD_SP | BAD_DP))
        return;
    struct row *const r = &p->rows[p->count++];
    memset(r, 0, sizeof *r);
    r->mode = shot->mode;
    r->placement = shot->placement;
    r->cut = shot->cut;
    r->cpu = shot->cpu;
    r->rsp = shot->rsp;
    r->phase = shot->phase;
    /* XBUS reads a command whose SetFillColor word is at the same
       DMEM address as the scalar word. The mapped twin is immutable. */
    r->local = is_fetch(r->mode) ? 0x1000 + SLP_FETCH : LOCAL + PARCEL + (r->placement ? 4 : -4);
    const struct actors_config config = {
        .timing = slr_timing(r->cut), .cpu_color = GREEN, .rsp_color = BLUE,
        .opposite = is_fetch(r->mode) ? OPPOSITE : r->local ^ 0x1000,
        .bank_wait = r->cut == SLR_QUIET_BRIDGE,
    };
    const uint32_t wait = 0x10000000u | (accu_slr_bank_wait - accu_slp_status_base - 1); /* B */
    accu_install_code((void *)(uintptr_t)pc(accu_slp_status_base), config.bank_wait ? &wait : accu_slp_status_base, 4);
    observe_row(p, r, &config);
    if (!(r->flags & (BAD_SETUP | BAD_SP | BAD_DP)) &&
        (dmem[DISJOINT / 4] != GUARD || dmem[config.opposite / 4] != GUARD))
        p->flags |= r->flags |= BAD_WORD;
}

static unsigned slr_check_bridge(const struct row *r)
{
    const uint32_t width = r->trace.tap.hi - r->trace.tap.lo;
    const uint32_t value = r->trace.value ^ SLP_COOKIE;
    if (r->cpu == CPU_STATUS) {
        const unsigned expected = r->mode == DRY ? 0 : is_queue(r->mode) ? FIFO : SP_STATUS_DMA_BUSY;
        if ((value & FIFO) != expected)
            return BAD_SP;
        return width < 13 || width > 15 ? BAD_BRIDGE : 0;
    }
    if (r->cpu != CPU_READ && r->cpu != CPU_DISJOINT && r->cpu != CPU_OPPOSITE)
        return 0;

    /* Delay at the dependent CPU reply. The distinct SP_STATUS tap
       and the tags give an independent check of the device state. */
    if (r->mode == DRY)
        return width < 15 || width > 18 ? BAD_BRIDGE : 0;
    /* Isolated outgoing phase-2 replies can close at 47 Count at
       both BANK ages. Keep the queued-outgoing floor independent. */
    const unsigned minimum = is_out(r->mode) ? 48 : r->mode == IN_QUEUE ? 59 : 58;
    const unsigned lower = r->mode == OUT && r->phase == 2 ? 47 : minimum;
    return width < lower || width > minimum + 2 ? BAD_BRIDGE : 0;
}

static unsigned slr_check_witness(const struct row *r)
{
    const uint32_t cpu = r->trace.value ^ SLP_COOKIE;
    if (is_dp(r->mode)) {
        if (r->cpu == CPU_DPC) {
            const uint32_t start = dp_start(r), end = start + LIST_BYTES;
            if ((cpu & 7) || cpu < start || cpu > end)
                return BAD_DP;
            if (r->mode == XBUS || r->cut == 6)
                return cpu == end ? 0 : SLR_BAD_ORDER;
            /* The mapped cursor can advance during its middle read.
               The early and settled visits bracket that progress. */
            return r->cut == CPU_FIRST_CUT && cpu == end ? SLR_BAD_ORDER : 0;
        }
        if (r->mode == XBUS &&
            (r->cut == SLR_XBUS_EARLY || r->cut == SLR_XBUS_LATE || r->cut == SLR_XBUS_MIDDLE)) {
            const uint32_t expected = r->cut == SLR_XBUS_EARLY ? BLUE : RED;
            return r->pixel == expected ? 0 : SLR_BAD_ORDER;
        }
        return 0;
    }
    if (is_fetch(r->mode))
        return r->mode == FETCH_SAME && r->cut == 2 && r->value != FETCH_NEW ? SLR_BAD_ORDER : 0;
    if (r->cut == 3 || r->cut == SLR_QUIET_BRIDGE)
        return slr_check_bridge(r);
    const struct cut timing = slr_timing(r->cut);
    if (timing.age != 40)
        return 0;

    /* A late CPU reply is compatible with either local service
       order. Grade what the named consumer actually read. */
    const unsigned word = (r->local - LOCAL) / 4;
    if (r->cpu == CPU_WRITE) {
        const unsigned first_new = r->phase == 0 ? 56 : 57;
        const uint32_t expected = r->mode == DRY && timing.nops >= first_new ? GREEN :
                                  (is_dma(r->mode) && !is_out(r->mode) ? FIRST : OLD) ^ word;
        return r->value == expected ? 0 : SLR_BAD_ORDER;
    }
    const uint32_t expected = r->mode == DRY && timing.nops >= 56 ? OLD ^ word : BLUE;
    return cpu == expected ? 0 : SLR_BAD_ORDER;
}

static void slr_matrix(struct packet *p, bool compact)
{
    if ((accu_slr_cpu_end - accu_slp_cpu) * 4 > ACCU_grant_inc_code_BYTES) {
        p->flags |= BAD_SETUP;
        return;
    }
    accu_install_code((void *)(uintptr_t)pc(accu_slp_cpu_end), accu_slp_cpu_end,
                      (accu_slr_cpu_end - accu_slp_cpu_end) * 4);
    accu_install_code((void *)(uintptr_t)pc(accu_slp_warm_limit), accu_slr_warm_limit, 4);

    struct slr_schedule s = {.count = 0};
    for (unsigned phase = 0; phase <= 2; phase += 2) {
        s.phase = phase;
        for (unsigned address = 0; address < 2; ++address) {
            s.placement = address;
            slr_cross(&s, DRY, CPU_FIRST_CUT);
            slr_cross(&s, DRY, CPU_LAST_CUT);
            slr_cross(&s, DRY, 4);
            for (unsigned n = 0; n < COUNT(slr_fine); ++n) {
                const unsigned nops = slr_fine[n].nops;
                if (nops != 56 && (!compact || nops == 55 || nops == 57))
                    slr_cross(&s, DRY, SLR_FINE + n);
            }

            for (unsigned mode = DRY; mode <= OUT_QUEUE; ++mode) {
                slr_add(&s, mode, 3, CPU_READ, RSP_DONOR);
                slr_add(&s, mode, 3, CPU_DISJOINT, RSP_DONOR);
                slr_add(&s, mode, 3, CPU_OPPOSITE, RSP_DONOR);
                slr_add(&s, mode, 3, CPU_STATUS, RSP_DONOR);
                if (!compact || mode == IN_QUEUE) {
                    slr_add(&s, mode, SLR_QUIET_BRIDGE, CPU_READ, RSP_DONOR);
                    slr_add(&s, mode, SLR_QUIET_BRIDGE, CPU_DISJOINT, RSP_DONOR);
                    slr_add(&s, mode, SLR_QUIET_BRIDGE, CPU_OPPOSITE, RSP_DONOR);
                    slr_add(&s, mode, SLR_QUIET_BRIDGE, CPU_STATUS, RSP_DONOR);
                }
                if (mode == DRY)
                    continue;
                slr_cross(&s, mode, 4);
                if (!compact) {
                    slr_add(&s, mode, 3, CPU_CURSOR, RSP_DONOR);
                    slr_add(&s, mode, 3, CPU_DONOR, RSP_CURSOR);
                    slr_add(&s, mode, SLR_QUIET_BRIDGE, CPU_CURSOR, RSP_DONOR);
                    slr_add(&s, mode, SLR_QUIET_BRIDGE, CPU_DONOR, RSP_CURSOR);
                    if (is_out(mode)) {
                        slr_add(&s, mode, RSP_FIRST_CUT, CPU_DONOR, RSP_WRITE);
                        slr_add(&s, mode, RSP_LAST_CUT, CPU_DONOR, RSP_WRITE);
                    } else {
                        slr_add(&s, mode, RSP_FIRST_CUT, CPU_DONOR, RSP_READ);
                        slr_add(&s, mode, CPU_FIRST_CUT, CPU_DONOR, RSP_READ);
                        slr_add(&s, mode, 5, CPU_DONOR, RSP_READ);
                    }
                }
            }

            for (unsigned mode = XBUS; mode <= MAPPED; ++mode) {
                slr_add(&s, mode, RSP_FIRST_CUT, CPU_DONOR, RSP_WRITE);
                slr_add(&s, mode, RSP_LAST_CUT, CPU_DONOR, RSP_WRITE);
                slr_add(&s, mode, 2, CPU_DPC, RSP_DONOR);
                if (mode == MAPPED) {
                    slr_add(&s, mode, CPU_FIRST_CUT, CPU_DPC, RSP_DONOR);
                    slr_add(&s, mode, 6, CPU_DPC, RSP_DONOR);
                }
                slr_add(&s, mode, SLR_XBUS_EARLY, CPU_DONOR, RSP_WRITE);
                slr_add(&s, mode, SLR_XBUS_LATE, CPU_DONOR, RSP_WRITE);
                if (!compact && phase == 2)
                    for (unsigned n = SLR_XBUS_MIDDLE; n < SLR_XBUS + COUNT(slr_xbus); ++n)
                        slr_add(&s, mode, n, CPU_DONOR, RSP_WRITE);
            }
        }
        s.placement = 0;
        for (unsigned mode = FETCH_DRY; mode <= FETCH_OTHER; ++mode) {
            slr_add(&s, mode, CPU_FIRST_CUT, CPU_DONOR, RSP_FETCH);
            slr_add(&s, mode, RSP_FIRST_CUT, CPU_DONOR, RSP_FETCH);
            if (!compact)
                slr_add(&s, mode, 2, CPU_DONOR, RSP_FETCH);
        }
    }
    if (s.count > COUNT(s.shots)) {
        p->flags |= BAD_SETUP;
        return;
    }
    const bool reverse = p->profile == ACCU_RECIPROCAL_REVERSE;
    for (unsigned i = 0; i < s.count; ++i)
        slr_trial(p, &s.shots[order(i, s.count, reverse)]);
    if (p->count != s.count)
        p->flags |= BAD_SETUP;
    if (!p->flags) {
        for (unsigned i = 0; i < p->count; ++i) {
            struct row *const r = &p->rows[i];
            r->flags |= slr_check_witness(r);
            p->flags |= r->flags;
        }
    }
}

static void local_race(struct accu_result *result)
{
    sample_scope(result, SLR_ID, SLR_MAGIC, 1, slr_matrix);
}

ACCU_TEST_TABLE(accu_sp_local_race_tests) = {
    ACCU_EXPANSION_TEST(SLR_ID, "sp.fixed-phase-local-race", local_race,
                       .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI,
                       .meta = &accu_meta_reciprocal_scope),
    {0},
};
