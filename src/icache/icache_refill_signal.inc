#include "icache_refill_signal_layout.h"
#include "rsp/rsp_posted_signal_layout.h"

/* ISW1 extends the resident predecessor in IBW1 with one SP_STATUS
 * command. The RSP independently records visibility, while the two CPU
 * Count triplets enclose the same path with and without a follower miss.
 * VR4300 UM §§4.6.3 and 11.3.3 describe full-line refill before restart.
 * A sampled status transition cannot date store issue or identify a latch. */
enum {
    ISW_ID = 2687, ISW_MAGIC = 0x49535731,
    ISW_SWEEP = 1, ISW_CALIBRATE = 2,
};
enum { ISW_REGISTER, ISW_SIGNAL, ISW_INERT, ISW_PRESET, ISW_ACTIONS };
enum { ISW_PLAIN, ISW_INDEPENDENT, ISW_DEPENDENT };
enum {
    ISW_SAMPLES = PSO_SAMPLE_COUNT, ISW_SAMPLE_CLOCKS = 6, ISW_LAUNCH_CLOCKS = 161,
    ISW_GUARD = 0x97c3b64a, ISW_XOR = 0x65b1,
    ISW_DRY = 1u << 6, ISW_COMPLETION = 1u << 7, ISW_OBSERVER = 1u << 8,
    ISW_STOP = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_SSTEP |
               SP_WSTATUS_CLEAR_INTR_BREAK | SP_WSTATUS_CLEAR_SIG0,
    ISW_SIGNALS = 0xffu << 7,
    ISW_STATUS = 0x7fu | ISW_SIGNALS,
};
static const uint8_t isw_offsets[] = {12, 16, 20, 24, 28, 32};
static const uint8_t isw_transition[] = {20, 24};
static const uint8_t isw_delays[] = {0, 18, 36};
static const uint8_t isw_calibration_actions[] = {ISW_REGISTER, ISW_SIGNAL, ISW_PRESET};
enum {
    ISW_CAL_CELLS = PHASES * PRIMES,
    ISW_CAL_ACTIONS = sizeof isw_calibration_actions,
    ISW_SWEEP_ARMS = sizeof isw_offsets * ISW_ACTIONS + sizeof isw_transition * 2 * ISW_PRESET,
    ISW_MAX_ROWS = ISW_SWEEP_ARMS * PRIMES * PHASES * 2 * VISITS,
};

struct isw_live {
    struct dsc_live dsc;
    uint32_t warm_word, release[2];
};

struct isw_row {
    uint8_t visit, offset, dependency, action, prime, phase, cold, nops;
    uint16_t flags;
    uint8_t first_set, first_bad;
    struct sample outer;
    uint32_t follower_tags[2], release[2], seen[ISW_SAMPLES / 32];
    uint32_t final_sp, bad_status, cycles;
};

struct isw_packet {
    uint32_t magic, version, stride, count, expected, flags, elapsed, profile;
    uint32_t origin, calibrated, offer, close;
    struct isw_row rows[ISW_MAX_ROWS];
};

#define ISW_LIVE (*(struct isw_live *)ACCU_SCRATCH(ivp_live))
#define ISW_PACKET (*(struct isw_packet *)ACCU_SCRATCH(probe_packet))

extern const uint32_t isw_image[], isw_offer[], isw_return[], isw_runway_branch[], isw_runway[];
extern const uint32_t isw_store[], isw_inert[], isw_sham[], isw_marker[], pso_rsp[], pso_rsp_end[];

static volatile uint32_t *const isw_sp = (void *)0xa4040000u, *const isw_pc = (void *)0xa4080000u;
static volatile uint32_t *const isw_imem = (void *)0xa4001000u, *const isw_dmem = (void *)0xa4000000u;

_Static_assert(offsetof(struct isw_live, warm_word) == IBW_WARM_WORD &&
               offsetof(struct isw_live, release) == ISW_RELEASE &&
               sizeof(struct isw_live) <= ACCU_cop1_zero_live_BYTES &&
               offsetof(struct isw_packet, rows) == 48 && sizeof(struct isw_row) == 140 &&
               sizeof(struct isw_packet) <= ACCU_probe_packet_BYTES,
               "ISW1 scratch and packet layout");
_Static_assert((DSC_GATE_CODE & INDEX_MASK) + DSC_GATE_BYTES <= (DSC_PHASE_CODE & INDEX_MASK) &&
               (DSC_PHASE_CODE & INDEX_MASK) + ISW_CODE_BYTES <= INDEX_MASK + 1 &&
               DSC_PHASE_CODE + ISW_CODE_BYTES <= IVP_LIVE &&
               (IVP_TARGET & INDEX_MASK) + DSC_BODY_BYTES <= (DSC_GATE_CODE & INDEX_MASK),
               "ISW1 resident gate, runner and target have disjoint indices");

static void isw_sync(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static void isw_stage(bool preset)
{
    *sp_status = ISW_STOP;
    if (preset)
        *sp_status = SP_WSTATUS_SET_SIG0;
    *isw_pc = PSO_IMEM;
    isw_dmem[PSO_BEGIN / 4] = ISW_GUARD;
    isw_dmem[PSO_END / 4] = ISW_GUARD;
    for (unsigned i = 0; i < ISW_SAMPLES; ++i)
        isw_dmem[PSO_SAMPLES / 4 + i] = ISW_GUARD;
    isw_dmem[PSO_SAMPLES / 4 - 1] = ISW_GUARD;
    isw_dmem[PSO_SAMPLES / 4 + ISW_SAMPLES] = ~ISW_GUARD;
    isw_sync();
}

static unsigned isw_observer(struct isw_row *r, uint32_t mi)
{
    const bool preset = r->action == ISW_PRESET;
    const bool active = r->action == ISW_SIGNAL;
    const uint32_t set = (preset || active) ? SP_STATUS_SIG0 : 0;
    const uint32_t terminated = SP_STATUS_HALTED | SP_STATUS_BROKE | set;
    unsigned flags = 0;
    r->final_sp = *sp_status;
    if ((r->final_sp & ISW_STATUS) != terminated ||
        isw_dmem[PSO_BEGIN / 4] != PSO_BEGIN_WORD || isw_dmem[PSO_END / 4] != PSO_END_WORD ||
        isw_dmem[PSO_SAMPLES / 4 - 1] != ISW_GUARD ||
        isw_dmem[PSO_SAMPLES / 4 + ISW_SAMPLES] != ~ISW_GUARD)
        flags |= ISW_COMPLETION;
    if (*mi_interrupt != mi || accu_refresh_devices_busy())
        flags |= BAD_DEVICE;

    r->first_set = r->first_bad = ISW_SAMPLES;
    for (unsigned i = 0; i < ISW_SAMPLES; ++i) {
        const uint32_t status = isw_dmem[PSO_SAMPLES / 4 + i];
        const bool seen = status & SP_STATUS_SIG0;
        if (seen) {
            r->seen[i / 32] |= 1u << (i % 32);
            if (r->first_set == ISW_SAMPLES)
                r->first_set = i;
        }
        if ((status & (ISW_STATUS & ~SP_STATUS_SIG0)) ||
                (seen && !set) || (!seen && (preset || r->first_set < i))) {
            if (r->first_bad == ISW_SAMPLES) {
                r->first_bad = i;
                r->bad_status = status;
            }
            flags |= ISW_OBSERVER;
        }
    }
    if (active && (!r->first_set || r->first_set == ISW_SAMPLES))
        flags |= ISW_OBSERVER;
    if (!(r->final_sp & SP_STATUS_HALTED)) {
        *sp_status = ISW_STOP;
        isw_sync();
    }
    return flags;
}

static unsigned isw_launch_gap(const struct isw_row *r)
{
    const uint32_t *s = r->outer.stamp;
    return 2 * (s[2] - r->release[0]) + (s[1] - s[0]) - (r->release[1] - r->release[0]);
}

static unsigned isw_cpu(struct isw_row *r, uint32_t origin)
{
    const struct sample *s = &r->outer;
    const uint32_t prime_half = s->prime_stamp[1] - s->prime_stamp[0] - 1;
    const uint32_t release_half = r->release[1] - r->release[0];
    unsigned flags = 0;
    if (!accu_count_phase_cycles(s->stamp, &r->cycles) ||
        prime_half > 1 || s->prime_stamp[2] - s->prime_stamp[0] != 4 ||
        2 * ((s->prime_stamp[2] - origin) % 3) + prime_half != r->phase ||
        s->prime_return - s->prime_stamp[2] > 128 || r->release[0] - s->prime_return > 64 ||
        release_half < 1 || release_half > 2 || s->stamp[2] - r->release[0] > 160 ||
        dsc_fetch_phase_at(s, origin) != (r->phase + 5) % PHASES ||
        isw_launch_gap(r) != ISW_LAUNCH_CLOCKS + r->nops)
        flags |= BAD_PHASE;
    if ((s->ri[0] & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) ||
        ((s->ri[0] ^ s->ri[1]) & ~RI_BANK) ||
        s->edge[1] - s->edge[0] > 128 ||
        s->prime_stamp[2] - s->edge[1] < IVP_AGE ||
        s->prime_stamp[2] - s->edge[0] > IVP_AGE + 192)
        flags |= BAD_BEAM;

    const uint32_t follower = (r->cold ? IVP_NEAR : IVP_TARGET) + DSC_LINE_BYTES;
    if ((s->tags[0] & 0xffffffc0u) != tag(IVP_TARGET) || (s->tags[1] & 0xffffffc0u) != tag(IVP_TARGET) ||
        (r->follower_tags[0] & 0xffffffc0u) != tag(follower) ||
        (r->follower_tags[1] & 0xffffffc0u) != tag(IVP_TARGET + DSC_LINE_BYTES))
        flags |= BAD_TAG;
    if (s->marker != (SEED ^ ISW_XOR) || s->prime_data != SEED)
        flags |= BAD_RESULT;
    return flags;
}

static void isw_take(struct isw_row *r, uint32_t origin)
{
    const bool preset = r->action == ISW_PRESET;
    isw_stage(preset);
    const uint32_t initial = *sp_status;
    const uint32_t mi = *mi_interrupt;
    if ((initial & ISW_STATUS) != (SP_STATUS_HALTED | (preset ? SP_STATUS_SIG0 : 0)) ||
        *isw_pc != PSO_IMEM ||
        isw_sp[5] || isw_sp[6] || (mi & 1) || accu_refresh_devices_busy() || vi[0] || vi[9]) {
        r->flags = ISW_DRY;
        return;
    }

    ISW_LIVE.dsc.ivp.sample.prime_addr = (uintptr_t)UncachedAddr((void *)prime_addresses[r->prime]);
    ISW_LIVE.dsc.follower_fill = (r->cold ? IVP_NEAR : IVP_TARGET) + DSC_LINE_BYTES;
    typedef unsigned isw_runner(uintptr_t, uintptr_t, struct isw_live *, unsigned);
    if (((isw_runner *)DSC_PHASE_CODE)(IVP_TARGET, IVP_TARGET, &ISW_LIVE, r->phase)) {
        r->flags = BAD_BEAM;
        r->outer.ri[0] = ISW_LIVE.dsc.ivp.sample.ri[0];
        memcpy(r->outer.edge, ISW_LIVE.dsc.ivp.sample.edge, sizeof r->outer.edge);
        return;
    }

    r->outer = ISW_LIVE.dsc.ivp.sample;
    memcpy(r->release, ISW_LIVE.release, sizeof r->release);
    memcpy(r->follower_tags, ISW_LIVE.dsc.follower_tags, sizeof r->follower_tags);
    r->flags = isw_cpu(r, origin) | isw_observer(r, mi);
}

static void isw_cohort(struct isw_packet *p, unsigned visit, unsigned offset, unsigned dep, unsigned action,
                       unsigned nops)
{
    const bool compact = p->profile == 0;
    const unsigned phases = compact ? 2 : PHASES;
    const unsigned states = p->profile == ISW_CALIBRATE ? 1 : 2;
    const unsigned cells = phases * PRIMES * states;
    const uint32_t *const operations[] = {isw_sham, isw_store, isw_inert, isw_store};
    uint32_t target[DSC_BODY_BYTES / 4] = {*ibw_seed};
    target[offset / 4] = *operations[action];
    if (dep) {
        target[offset / 4 - 2] = *ibw_load;
        target[offset / 4 - 1] = dep == ISW_DEPENDENT ? *ibw_dep : *ibw_seed;
    }
    target[9] = *isw_marker;
    target[10] = *ibw_jump;
    accu_install_code((void *)IVP_TARGET, target, sizeof target);
    target[9] ^= 1;
    accu_install_code((void *)IVP_NEAR, target, sizeof target);
    for (unsigned i = 0; i < cells; ++i) {
        const unsigned cell = visit ? cells - 1 - i : i;
        struct isw_row *r = &p->rows[p->count++];
        *r = (struct isw_row){
            .visit = visit, .offset = offset, .dependency = dep, .action = action, .nops = nops,
            .prime = cell / (phases * states), .phase = cell / states % phases, .cold = cell % states,
        };
        isw_take(r, p->origin);
        p->flags |= r->flags;
    }
    if (!image_intact(IVP_NEAR, target, sizeof target))
        p->flags |= BAD_CODE;
    target[9] = *isw_marker;
    if (!image_intact(IVP_TARGET, target, sizeof target))
        p->flags |= BAD_CODE;
}

static struct dsc_aperture isw_opening(const struct isw_row *r, uint32_t origin)
{
    const struct sample *s = &r->outer;
    return (struct dsc_aperture){
        dsc_fetch_phase_at(s, origin), s->stamp[2] - s->edge[1], s->stamp[2] - s->edge[0],
    };
}

static struct isw_row *isw_arm(struct isw_row *first, unsigned actions, unsigned cells,
                               unsigned action, unsigned cell)
{
    if (first->visit) {
        action = actions - 1 - action;
        cell = cells - 1 - cell;
    }
    return &first[action * cells + cell];
}

static void isw_match(struct isw_packet *p, struct isw_row *r, unsigned gap, struct dsc_aperture *opening)
{
    if (gap != isw_launch_gap(r) || !dsc_intersect(opening, isw_opening(r, p->origin))) {
        r->flags |= BAD_PHASE;
        p->flags |= BAD_PHASE;
    }
}

static void isw_grade_store(struct accu_result *result, const struct isw_row *hot, const struct isw_row *cold,
                            unsigned phase, bool reference, int sham_delta)
{
    /* Either SP_STATUS write adds the same cost to the cold return
       through +20. The extra cost has three RCP phase classes. */
    static const uint8_t posted_extra[3][PRIMES][3] = {
        {{3, 3, 1}, {3, 3, 2}}, /* +12 */
        {{4, 3, 3}, {5, 3, 3}}, /* +16 */
        {{4, 5, 4}, {5, 4, 5}}, /* +20 */
    };
    const bool early = hot->offset <= 20;
    const bool dependent = hot->dependency == ISW_DEPENDENT;
    const int resident = 16 + dependent;
    const int delta = (int)cold->cycles - (int)hot->cycles;
    int added_lo = 0, added_hi = 0;
    if (early) {
        const uint8_t *costs = posted_extra[(hot->offset - 12) / 4][hot->prime];
        added_lo = added_hi = costs[(phase + dependent) % 3];
        if (!reference)
            for (unsigned i = 0; i < 3; ++i) {
                if (costs[i] < added_lo)
                    added_lo = costs[i];
                if (costs[i] > added_hi)
                    added_hi = costs[i];
            }
    }
    accu_timing_check(result, hot->cycles, resident, resident);
    accu_timing_check(result, delta - sham_delta, added_lo, added_hi);
    if (hot->action != ISW_SIGNAL)
        return;

    int hot_lo = hot->offset == 12 ? 26 : 27, hot_hi = hot_lo;
    if (hot->offset == 16 && (!reference || phase % 3 != 0))
        hot_lo = 26;
    if (hot->offset == 16 && reference)
        hot_hi = hot_lo;
    accu_timing_check(result, ISW_SAMPLE_CLOCKS * hot->first_set,
                      ISW_SAMPLE_CLOCKS * hot_lo, ISW_SAMPLE_CLOCKS * hot_hi);

    const int shift = (int)cold->first_set - (int)hot->first_set;
    int sample_lo = 0, sample_hi = 0;
    if (!early) {
        sample_lo = sample_hi = 7 + hot->prime;
        if (hot->prime && hot->offset == 32)
            sample_lo = sample_hi = 9;
        if (hot->prime && hot->offset == 24 && dependent) {
            sample_lo = 8 + (reference && phase % 3 == 0);
            sample_hi = reference ? sample_lo : 9;
        }
        /* Opposite endpoints of two status brackets leave one sample
           of quantization in their difference. */
        accu_timing_check(result, ISW_SAMPLE_CLOCKS * shift - delta, -ISW_SAMPLE_CLOCKS, ISW_SAMPLE_CLOCKS);
    }
    accu_timing_check(result, ISW_SAMPLE_CLOCKS * shift,
                      ISW_SAMPLE_CLOCKS * sample_lo, ISW_SAMPLE_CLOCKS * sample_hi);
}

static void isw_grade_pairs(struct accu_result *result, struct isw_packet *p)
{
    const unsigned phases = p->profile ? PHASES : 2;
    const unsigned cells = PRIMES * phases * 2;
    for (unsigned start = 0; start < p->count;) {
        struct isw_row *first = &p->rows[start];
        const unsigned actions = first->dependency ? ISW_PRESET : ISW_ACTIONS;
        unsigned halves = 0;
        for (unsigned cell = 0; cell < cells; cell += 2) {
            const struct isw_row *hot = isw_arm(first, actions, cells, ISW_REGISTER, cell);
            const struct isw_row *cold = isw_arm(first, actions, cells, ISW_REGISTER, cell + 1);
            struct dsc_aperture opening = isw_opening(hot, p->origin);
            const unsigned gap = isw_launch_gap(hot);
            halves |= 1u << (opening.phase & 1);
            /* Match every offer to its register-only sham before taking
               differences. The launch gap fixes the RSP sampling grid. */
            for (unsigned action = 0; action < actions; ++action)
                for (unsigned state = 0; state < 2; ++state) {
                    struct isw_row *r = isw_arm(first, actions, cells, action, cell + state);
                    isw_match(p, r, gap, &opening);
                }
            const unsigned base = 16 + (hot->dependency == ISW_DEPENDENT);
            const unsigned refill_phase = opening.phase + 12 + (hot->dependency == ISW_DEPENDENT);
            const unsigned lo = p->calibrated ? dsc_fill(refill_phase, hot->prime) : hot->prime ? 50 : 43;
            const unsigned hi = lo + !p->calibrated;
            const int sham_delta = (int)cold->cycles - (int)hot->cycles;
            accu_timing_check(result, hot->cycles, base, base);
            accu_timing_check(result, sham_delta, lo, hi);
            const struct isw_row *signal = isw_arm(first, actions, cells, ISW_SIGNAL, cell + 1);
            for (unsigned action = ISW_SIGNAL; action < actions; ++action) {
                const struct isw_row *warm = isw_arm(first, actions, cells, action, cell);
                const struct isw_row *miss = isw_arm(first, actions, cells, action, cell + 1);
                isw_grade_store(result, warm, miss, opening.phase, p->calibrated, sham_delta);
                accu_timing_check(result, (int)miss->cycles - (int)signal->cycles, 0, 0);
            }
        }
        if (halves != 3)
            p->flags |= BAD_PHASE;
        start += actions * cells;
    }
}

static void isw_grade_calibration(struct accu_result *result, struct isw_packet *p)
{
    const unsigned visit_rows = ISW_CAL_ACTIONS * ISW_CAL_CELLS;
    for (unsigned delay = 0; delay < sizeof isw_delays; ++delay)
        for (unsigned visit = 0; visit < VISITS; ++visit)
            for (unsigned cell = 0; cell < ISW_CAL_CELLS; ++cell) {
                struct isw_row *first = &p->rows[visit_rows * (delay * VISITS + visit)];
                struct isw_row *reference = &p->rows[visit_rows * visit];
                const struct isw_row *base = isw_arm(reference, ISW_CAL_ACTIONS, ISW_CAL_CELLS, ISW_SIGNAL, cell);
                const struct isw_row *active = isw_arm(first, ISW_CAL_ACTIONS, ISW_CAL_CELLS, ISW_SIGNAL, cell);
                const unsigned gap = isw_launch_gap(active);
                struct dsc_aperture opening = isw_opening(active, p->origin);
                for (unsigned action = 0; action < ISW_CAL_ACTIONS; ++action) {
                    struct isw_row *r = isw_arm(first, ISW_CAL_ACTIONS, ISW_CAL_CELLS, action, cell);
                    isw_match(p, r, gap, &opening);
                    accu_timing_check(result, r->cycles, 16, 16);
                }
                const int nops = isw_delays[delay];
                const int measured = (int)gap - (int)isw_launch_gap(base);
                accu_timing_check(result, measured, nops, nops);
                accu_timing_check(result, ISW_SAMPLE_CLOCKS * base->first_set,
                                  ISW_SAMPLE_CLOCKS * 26, ISW_SAMPLE_CLOCKS * 26);
                const int observed = ISW_SAMPLE_CLOCKS * ((int)active->first_set - (int)base->first_set);
                accu_timing_check(result, observed, nops, nops);
            }
}

static void isw_capture(struct accu_result *result)
{
    (void)result;
    struct isw_packet *p = &ISW_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(ISW_ID, p, offsetof(struct isw_packet, rows) + p->count * sizeof(*p->rows));
}

static void isw_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_after_cleanup(isw_capture);

    struct isw_packet *p = &ISW_PACKET;
    const unsigned profile = accu_test_argument();
    const bool sweep = profile == ISW_SWEEP, calibrate = profile == ISW_CALIBRATE;
    const unsigned visits = profile ? VISITS : 1;
    const uint8_t *offsets = sweep ? isw_offsets : isw_transition;
    const unsigned positions = sweep ? sizeof isw_offsets : sizeof isw_transition;
    memset(p, 0, offsetof(struct isw_packet, rows));
    p->magic = ISW_MAGIC;
    p->version = 1;
    p->stride = sizeof(*p->rows);
    p->profile = profile;
    p->elapsed = TICKS_READ();
    p->expected = sweep ? ISW_MAX_ROWS : calibrate ?
        visits * sizeof isw_delays * ISW_CAL_ACTIONS * ISW_CAL_CELLS :
        positions * ISW_ACTIONS * PRIMES * 2 * 2;
    p->offer = DSC_PHASE_CODE + 4 * (isw_offer - isw_image);
    p->close = DSC_PHASE_CODE + 4 * (isw_return - isw_image);
    const size_t rsp_words = pso_rsp_end - pso_rsp;
    if (!accu_probe_quiet_ntsc_video() || PSO_IMEM + rsp_words * 4 > 4096) {
        p->flags = BAD_DEVICE;
        goto finish;
    }

    p->calibrated = accu_rdp_entry_phase(&p->origin);
    if (!p->calibrated)
        p->origin = TICKS_READ();
    ISW_LIVE.dsc.origin = p->origin;
    ISW_LIVE.warm_word = SEED;
    for (unsigned i = 0; i < PRIMES; ++i)
        set_prime(prime_addresses[i]);
    for (unsigned i = 0; i < rsp_words; ++i)
        isw_imem[PSO_IMEM / 4 + i] = pso_rsp[i];
    isw_sync();
    for (unsigned i = 0; i < rsp_words; ++i)
        if (isw_imem[PSO_IMEM / 4 + i] != pso_rsp[i])
            p->flags |= BAD_CODE;

    accu_install_code((void *)DSC_GATE_CODE, dsc_gate_image, DSC_GATE_BYTES);
    const unsigned delays = calibrate ? sizeof isw_delays : 1;
    uint32_t image[ISW_CODE_BYTES / 4];
    memcpy(image, isw_image, sizeof image);
    const size_t branch = isw_runway_branch - isw_image;
    for (unsigned i = 0; i < delays; ++i) {
        const unsigned nops = isw_delays[i];
        image[branch] = 0x10000000u | ((isw_runway - isw_runway_branch - 1 - nops) & 0xffffu);
        accu_install_code((void *)DSC_PHASE_CODE, image, sizeof image);
        for (unsigned visit = 0; visit < visits; ++visit) {
            if (calibrate) {
                for (unsigned j = 0; j < ISW_CAL_ACTIONS; ++j) {
                    const unsigned action = isw_calibration_actions[visit ? ISW_CAL_ACTIONS - 1 - j : j];
                    isw_cohort(p, visit, 12, ISW_PLAIN, action, nops);
                }
                continue;
            }
            for (unsigned j = 0; j < positions; ++j) {
                const unsigned offset = offsets[visit ? positions - 1 - j : j];
                const unsigned arms = sweep && (offset == 20 || offset == 24) ?
                                      ISW_ACTIONS + 2 * ISW_PRESET : ISW_ACTIONS;
                for (unsigned a = 0; a < arms; ++a) {
                    const unsigned arm = visit ? arms - 1 - a : a;
                    const unsigned extra = arm < ISW_ACTIONS ? 0 : arm - ISW_ACTIONS;
                    const unsigned dep = arm < ISW_ACTIONS ? ISW_PLAIN : ISW_INDEPENDENT + extra / ISW_PRESET;
                    const unsigned action = arm < ISW_ACTIONS ? arm : extra % ISW_PRESET;
                    isw_cohort(p, visit, offset, dep, action, nops);
                }
            }
        }
        if (!image_intact(DSC_PHASE_CODE, image, sizeof image))
            p->flags |= BAD_CODE;
    }
    if (!image_intact(DSC_GATE_CODE, dsc_gate_image, DSC_GATE_BYTES))
        p->flags |= BAD_CODE;
    for (unsigned i = 0; i < PRIMES; ++i)
        if (!prime_intact(prime_addresses[i]))
            p->flags |= BAD_CODE;
finish:
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    if (p->count != p->expected) {
        accu_exact(result, p->count, p->expected);
        return;
    }
    if (calibrate)
        isw_grade_calibration(result, p);
    else
        isw_grade_pairs(result, p);
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static const struct accu_parameter_range isw_ranges[] = {
    {ISW_SWEEP, ISW_SWEEP, 1, "Sweep store positions, dependencies and cache states"},
    {ISW_CALIBRATE, ISW_CALIBRATE, 1, "Calibrate RSP sample spacing against a CPU delay"},
};
static const struct accu_parameters isw_parameters = {
    .ranges = isw_ranges, .range_count = sizeof isw_ranges / sizeof *isw_ranges,
};
const struct accu_test_meta accu_meta_2687 = {.parameters = &isw_parameters};
