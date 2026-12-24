enum { SPACING_FIRST = PRESSURE_ARMS, SPACING_PHASES = 3 };
enum { SPACING_SP, SPACING_MI, SPACING_RESIDENT };
enum { SPACING_BACK, SPACING_NEAR, SPACING_AHEAD, SPACING_SLOW };

static const struct spacing_arm {
    uint32_t port, nops;
} spacing_arms[] = {
    [SPACING_BACK]  = {SPACING_SP, 42},
    [SPACING_NEAR]  = {SPACING_SP, 43},
    [SPACING_AHEAD] = {SPACING_SP, 44},
    [SPACING_SLOW]  = {SPACING_SP, WPS_PAD_MAX},
    {SPACING_MI, 43},
    {SPACING_RESIDENT, 43},
};

enum {
    SPACING_ARMS = sizeof spacing_arms / sizeof *spacing_arms,
    SPACING_GROUP = PRESSURE_ARMS + SPACING_ARMS * SPACING_PHASES,
    SPACING_WARMUPS = 2, SPACING_VISITS = SPACING_WARMUPS + 2 * SPACING_GROUP,
};

struct spacing_row {
    struct pressure_visit visit;
    uint32_t phase, nops;
    struct spacing_stamps stamps[2];
};

struct spacing_packet {
    uint32_t magic, version, order, count, errors;
    struct dma_pair_geometry geometry;
    uint32_t origin;
    struct spacing_row rows[SPACING_VISITS];
};

_Static_assert(sizeof(struct spacing_packet) <= ACCU_probe_packet_BYTES &&
               sizeof(struct spacing_row) == 360 && offsetof(struct spacing_packet, rows) == 40,
               "WPP2 packet layout");

extern const uint32_t wpp_spacing_image[], wpp_spacing_port[], wpp_spacing_access[], wpp_spacing_back[], wpp_spacing_end[];

static void install_spacing(const struct spacing_arm *arm)
{
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_spacing_code);
    const size_t words = wpp_spacing_end - wpp_spacing_image;
    const size_t port = wpp_spacing_port - wpp_spacing_image, access = wpp_spacing_access - wpp_spacing_image;
    const size_t back = wpp_spacing_back - wpp_spacing_image;
    accu_install_code(code, wpp_spacing_image, words * sizeof *code);
    if (arm->port != SPACING_SP) {
        const uint32_t mi_base = 0x3c0aa430; /* lui t2,0xa430 */
        const uint32_t read = arm->port == SPACING_MI ? 0x8d4d0008 : 0; /* lw t5,8(t2) or nop */
        accu_install_code(code + port, &mi_base, sizeof mi_base);
        accu_install_code(code + access, &read, sizeof read);
    }
    const uint32_t branch = (wpp_spacing_back[0] & 0xffff0000u) | ((wpp_spacing_back[0] - arm->nops) & 0xffffu);
    accu_install_code(code + back, &branch, sizeof branch);
    for (size_t i = 0; i < words; i += 8)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"(code + i) : "memory");
}

/* Phase labels repeat every three CPU clocks. Both stamps come before
 * the first access; subsequent phase drift and stalls are part of the
 * physical result. Count subtraction also covers a wrap after the origin. */
static bool spacing_gap_valid(const struct spacing_row *r, unsigned leg, uint32_t origin)
{
    const struct spacing_stamps *s = &r->stamps[leg];
    const struct pressure_gap *g = &r->visit.gaps[leg];
    const uint32_t release = r->visit.phase.release;
    const uint32_t age = leg ? 242000 : 120000;
    const uint32_t half = s->open_next - s->open;
    const uint32_t open = s->open - release, stop = s->stop - release;
    return (half == 1 || half == 2) && (2 * ((s->open - origin) % 3u) + half - 1) == r->phase &&
           g->enter <= open && open - g->enter <= 128 && stop > open &&
           stop >= age - WPS_TAIL_COUNT && stop <= age &&
           g->leave >= age && g->leave - age <= 128 &&
           g->slots >= 2 && g->slots <= 240000 &&
           (g->slots - 1) * (r->nops + 7) <= 2 * (stop - open) + 1;
}

static unsigned spacing_visit_errors(const struct pressure_visit *v)
{
    const struct dma_pair_admission_trial *t = &v->trial;
    const struct pressure_phase *phase = &v->phase;
    const uint32_t active_flags = SP_STATUS_SIG1 | SP_STATUS_DMA_BUSY;
    unsigned errors = t->failed ? 1u : 0u;
    if (phase->vi_current != phase->vi_end || !(phase->ri_end & PRESSURE_ENABLE))
        errors |= 2u;
    if (!t->event[ADMIT_ACTIVE].lo ||
        (v->last_unaccepted_status & active_flags) == active_flags ||
        !(v->last_busy_status & SP_STATUS_DMA_BUSY) ||
        (v->arm != PRESSURE_SP &&
         (!v->gaps[0].slots || !v->gaps[1].slots ||
          t->event[ADMIT_ACTIVE].lo <= v->gaps[0].leave ||
          t->event[ADMIT_DRAIN].lo <= v->gaps[1].leave)))
        errors |= 4u;
    return errors;
}

/* Cross the NOP step and first-access phase independently. Reciprocal
 * groups keep the original continuous, resident and MI WPP1 controls.
 * Default keeps those same scored controls plus one spaced SP arm.
 * Its original controls share the warm spaced observer's release and
 * endpoint code. Each replacement wait slot is primed before staging. */
static __attribute__((cold, noinline)) void dma_pair_spacing(
    struct accu_result *result, struct dma_pair_admission_capture *capture, unsigned order)
{
    static const uint8_t compact_slots[] = {
        PRESSURE_SP, PRESSURE_RESIDENT, PRESSURE_MI,
        SPACING_FIRST + SPACING_NEAR * SPACING_PHASES + 2,
    };
    struct spacing_packet *p = (void *)ACCU_SCRATCH(probe_packet);
    struct pressure_visit *v = (void *)(ACCU_SCRATCH(cache_probe_code) + PRESSURE_VISIT_OFFSET);
    struct spacing_live *live = (void *)(ACCU_SCRATCH(cache_probe_code) + SPACING_LIVE_OFFSET);
    struct dma_pair_admission_trial *t = &capture->visits[0][1];
    const bool compact = order == SPACING_DEFAULT;
    const bool reverse_first = order == SPACING_REVERSE;
    const unsigned groups = compact ? 1 : 2;
    const unsigned width = compact ? sizeof compact_slots : SPACING_GROUP;
    int32_t latest[2][PRESSURE_ARMS - 1] = {{0}};

    memset(p, 0, offsetof(struct spacing_packet, rows));
    p->magic = 0x57505032; /* WPP2 */
    p->version = 1;
    p->order = order - SPACING_FORWARD + 1;
    p->geometry = capture->geometry;
    if ((si_regs[6] & 3u) || (*(volatile uint32_t *)0xa4600010 & 3u) ||
        !accu_rdp_entry_phase(&p->origin)) {
        p->errors = 16u;
        goto spacing_done;
    }

    for (unsigned group = 0; group <= groups; ++group) {
        const bool reverse = reverse_first ^ (group == 2);
        const unsigned count = group ? width : compact ? 1 : SPACING_WARMUPS;
        uint32_t phase_lo = 0, phase_hi = UINT32_MAX;
        uint32_t control_lower = 0, control_upper[PRESSURE_ARMS - 1] = {0};
        for (unsigned i = 0; i < count; ++i) {
            unsigned slot = reverse ? width - 1 - i : i;
            /* Exercise both complete observer paths before collecting
             * contrasts. Preserve the cold release in the warm-up rows. */
            slot = !group ? (i || compact ? SPACING_FIRST + SPACING_NEAR * SPACING_PHASES : PRESSURE_RESIDENT) :
                compact ? compact_slots[slot] : slot;
            const unsigned arm = slot < SPACING_FIRST ? slot :
                SPACING_FIRST + (slot - SPACING_FIRST) / SPACING_PHASES;
            struct spacing_row *r = &p->rows[p->count++];
            memset(v, 0, sizeof *v);
            memset(t, 0, sizeof *t);
            memset(r, 0, sizeof *r);
            v->round = group;
            v->arm = arm;

            bool complete;
            if (arm < SPACING_FIRST) {
                install_pair_wait(arm);
                if (compact) {
                    if (arm != PRESSURE_SP) {
                        pair_gap(&v->gaps[0], TICKS_READ(), 512);
                        memset(v->gaps, 0, sizeof v->gaps);
                    }
                    complete = pair_spacing_run(&capture->geometry, t, v, NULL);
                } else {
                    complete = pair_admission_run(&capture->geometry, t, true, v);
                }
            } else {
                const struct spacing_arm *config = &spacing_arms[arm - SPACING_FIRST];
                r->phase = (slot - SPACING_FIRST) % SPACING_PHASES;
                r->nops = config->nops;
                *live = (struct spacing_live){.origin = p->origin, .phase = r->phase};
                install_spacing(config);
                /* Prime both call paths and stamp cache lines while idle.
                 * The original release is gated later from a new RI edge. */
                pair_spacing_gap(&v->gaps[0], TICKS_READ(), 512, live, 0);
                pair_spacing_gap(&v->gaps[1], TICKS_READ(), 512, live, 1);
                memset(v->gaps, 0, sizeof v->gaps);
                memset(live->stamps, 0, sizeof live->stamps);
                complete = pair_spacing_run(&capture->geometry, t, v, live);
                memcpy(r->stamps, live->stamps, sizeof r->stamps);
            }
            v->trial = *t;
            r->visit = *v;
            p->errors |= spacing_visit_errors(v);
            if (!complete)
                goto spacing_done;

            const struct pressure_phase *phase = &v->phase;
            const uint32_t lo = phase->release - phase->ri_upper;
            const uint32_t hi = phase->release + t->release_hi - phase->ri_lower;
            if (lo > phase_lo)
                phase_lo = lo;
            if (hi < phase_hi)
                phase_hi = hi;
            if (arm >= SPACING_FIRST &&
                (!spacing_gap_valid(r, 0, p->origin) || !spacing_gap_valid(r, 1, p->origin)))
                p->errors |= 32u;
            if (arm == PRESSURE_SP)
                control_lower = t->event[ADMIT_DRAIN].lo - t->release_hi;
            else if (arm < SPACING_FIRST)
                control_upper[arm - 1] = t->event[ADMIT_DRAIN].hi;
        }
        if (phase_lo > phase_hi)
            p->errors |= 8u;
        if (group)
            for (unsigned i = 0; i < PRESSURE_ARMS - 1; ++i)
                latest[group - 1][i] = (int32_t)control_upper[i] - (int32_t)control_lower;
    }
spacing_done:
    accu_exact(result, p->errors, 0);
    if (result->kind == ACCU_EQUAL)
        for (unsigned group = 0; group < groups; ++group)
            for (unsigned i = 0; i < PRESSURE_ARMS - 1; ++i)
                (void)accu_timing_at_most(latest[group][i], PRESSURE_DRAIN_APERTURE);
    accu_probe_capture(compact ? DMA_PAIR_PRESSURE_ID : DMA_PAIR_ADMISSION_SHORT_ID, p,
                       offsetof(struct spacing_packet, rows) + p->count * sizeof p->rows[0]);
}
