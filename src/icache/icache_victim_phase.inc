enum {
    IVG_MAGIC = 0x49564731, /* IVG1 */
    IVG_STATES = 2, IVG_CELLS = PRIMES * IVG_GAPS * PHASES * IVG_STATES,
    IVG_ROWS = VISITS * IVG_CELLS,
    IVG_BAD_REFERENCE = 64, IVG_IDLE_MASK = 0x77f,
};

extern const uint32_t ivg_image[], ivg_offer[], ivg_return[], ivg_runway[];
extern const uint32_t ivg_reference[], ivg_reference_open[], ivg_reference_load[], ivg_reference_close[];

struct ivg_reference {
    uint32_t stamp[6], value, used, prime, clocks, phase;
};
struct ivg_row {
    struct row ivp;
    uint32_t gap, opening, relative;
};
struct ivg_packet {
    uint32_t magic, version, stride, complete, expected, flags, elapsed;
    uint32_t origin, anchor, end_anchor;
    uint32_t runner, offer, close, entry, runway, primes[PRIMES];
    uint32_t witness_open, witness_load, witness_close;
    struct video video[2];
    struct ivg_reference references[2][PHASES];
    struct ivg_row rows[IVG_ROWS];
};
#define IVG_PACKET (*(struct ivg_packet *)ACCU_SCRATCH(probe_packet))
#define IVG_WORK_PC (*(uint32_t *)(uintptr_t)(IVP_LIVE + IVG_RUNWAY_PC))

_Static_assert(sizeof(struct ivg_row) == 124 && sizeof(struct ivg_reference) == 44 &&
               offsetof(struct ivg_packet, references) == 168 && offsetof(struct ivg_packet, rows) == 696 &&
               sizeof IVG_PACKET <= ACCU_probe_packet_BYTES &&
               IVG_REFERENCE_BYTES <= IVP_CODE_BYTES &&
               IVG_RUNWAY_PC + sizeof IVG_WORK_PC <= ACCU_cop1_zero_live_BYTES,
               "IVG1 phase witness and packet layout");

static uintptr_t ivg_pc(const uint32_t *image, const uint32_t *label)
{
    return IVP_CODE + (uintptr_t)label - (uintptr_t)image;
}

static unsigned ivg_opening(const uint32_t stamp[6])
{
    return 2 * (stamp[2] % 3u) + (stamp[1] - stamp[0] - 1u);
}

static unsigned ivg_residue(unsigned phase, uint32_t stamp, uint32_t origin)
{
    return accu_count_phase_unwrap(phase, stamp, origin) % 3;
}

/* The primer sets up the replacement. Check that starting state before
 * interpreting a difference as a consequence of the victim. */
static unsigned ivg_witness(struct ivg_packet *p, unsigned order, uint32_t status)
{
    accu_install_code((void *)IVP_CODE, ivg_reference, IVG_REFERENCE_BYTES);
    unsigned counts[3][2] = {{0}};
    typedef void (*runner)(struct ivg_reference *, uintptr_t, unsigned, unsigned);
    for (unsigned i = 0; i < PHASES; ++i) {
        const unsigned phase = order ? PHASES - 1 - i : i;
        struct ivg_reference *const r = &p->references[order][phase];
        ((runner)IVP_CODE)(r, p->primes[0], 0, phase);
        r->phase = ivg_opening(r->stamp);

        if (!accu_count_phase_cycles(r->stamp, &r->clocks) || r->phase != phase ||
            r->value != status || r->used != status || r->prime != SEED ||
            (r->clocks != 27 && r->clocks != 28)) {
            p->flags |= IVG_BAD_REFERENCE;
            continue;
        }
        const unsigned residue = ivg_residue(phase, r->stamp[2], p->origin);
        ++counts[residue][r->clocks - 27];
    }

    for (unsigned residue = 0; residue < 3; ++residue)
        if (counts[residue][1] == 2 && counts[(residue + 1) % 3][0] == 2 &&
            counts[(residue + 2) % 3][0] == 2)
            return residue;
    p->flags |= IVG_BAD_REFERENCE;
    return 3;
}

static void ivg_capture(struct accu_result *result)
{
    (void)result;
    IVG_PACKET.elapsed = TICKS_READ() - IVG_PACKET.elapsed;
    accu_probe_capture(ID, &IVG_PACKET,
                       offsetof(struct ivg_packet, rows) + IVG_PACKET.complete * sizeof(struct ivg_row));
}

static void ivg_measure(struct ivg_packet *p, unsigned visit, unsigned cell)
{
    struct ivg_row *const r = &p->rows[p->complete++];
    r->gap = cell / (IVG_STATES * PHASES) % IVG_GAPS;
    struct row *const ivp = &r->ivp;
    ivp->visit = visit;
    ivp->prime = cell / (IVG_STATES * PHASES * IVG_GAPS);
    ivp->phase = cell / IVG_STATES % PHASES;
    ivp->state = cell % IVG_STATES ? INVALID : RESIDENT;
    LIVE.sample.prime_addr = p->primes[ivp->prime];
    IVG_WORK_PC = p->runway + 4 * (IVG_GAPS - 1 - r->gap);
    typedef unsigned (*runner)(uintptr_t, uintptr_t, struct live *, unsigned);

    if (((runner)IVP_CODE)(p->entry, prepared[ivp->state], &LIVE, ivp->phase)) {
        ivp->flags = BAD_BEAM;
    } else {
        ivp->sample = LIVE.sample;
        ivp->flags = inspect(ivp);
        r->opening = ivg_opening(ivp->sample.stamp);
        if (!ivp->flags && p->anchor < 3)
            r->relative = (ivg_residue(r->opening, ivp->sample.stamp[2], p->origin) + 3 - p->anchor) % 3;
    }
    p->flags |= ivp->flags;
}

static void ivg_score(struct accu_result *result, struct ivg_packet *p)
{
    /* Relative to the independent 28-clock DPC_STATUS opening.
       Parameter zero keeps its original four-residue bands. */
    static const uint8_t refill[PRIMES][3] = {{43, 44, 43}, {51, 51, 50}};
    unsigned seen[VISITS][PRIMES][IVG_GAPS][IVG_STATES] = {{{{0}}}};
    if (!p->flags) {
        for (unsigned i = 0; i < p->complete; ++i) {
            const struct ivg_row *const r = &p->rows[i];
            const struct row *const ivp = &r->ivp;
            seen[ivp->visit][ivp->prime][r->gap][ivp->state == INVALID] |= 1u << r->opening;
        }
        for (unsigned order = 0; order < VISITS; ++order) {
            for (unsigned prime = 0; prime < PRIMES; ++prime) {
                unsigned coverage = 0;
                for (unsigned gap = 0; gap < IVG_GAPS; ++gap) {
                    const unsigned *const pair = seen[order][prime][gap];
                    if (pair[0] != pair[1])
                        p->flags |= BAD_PHASE;
                    coverage |= pair[0];
                }
                if (coverage != 0x3f)
                    p->flags |= BAD_PHASE;
            }
        }
    }

    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct ivg_row *const row = &p->rows[i];
        const struct row *const r = &row->ivp;
        const unsigned expected = 6 + (r->state == RESIDENT ? 0 : refill[r->prime][row->relative]);
        accu_timing_check(result, r->cycles, expected, expected);
        accu_timing_check(result, r->sample.prime_return - r->sample.prime_stamp[2], 21, 22);
    }
}

static void ivg_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct ivg_packet *const p = &IVG_PACKET;
    memset(p, 0, sizeof *p);
    p->magic = IVG_MAGIC;
    p->version = 1;
    p->stride = sizeof(struct ivg_row);
    p->expected = IVG_ROWS;
    p->elapsed = TICKS_READ();
    p->anchor = p->end_anchor = 3;
    p->runner = IVP_CODE;
    p->offer = ivg_pc(ivg_image, ivg_offer);
    p->close = ivg_pc(ivg_image, ivg_return);
    p->entry = IVP_TARGET;
    p->runway = ivg_pc(ivg_image, ivg_runway);
    p->witness_open = ivg_pc(ivg_reference, ivg_reference_open);
    p->witness_load = ivg_pc(ivg_reference, ivg_reference_load);
    p->witness_close = ivg_pc(ivg_reference, ivg_reference_close);

    for (unsigned i = 0; i < PRIMES; ++i)
        p->primes[i] = (uintptr_t)UncachedAddr((void *)prime_addresses[i]);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(ivg_capture);
    const uint32_t origin = PhysicalAddr(ACCU_SCRATCH(timed_scanout));
    if (!prepare_video(origin, WINDOW_V)) {
        accu_exact(result, p->flags = BAD_DEVICE, 0);
        return;
    }
    snapshot(&p->video[0]);

    const volatile uint32_t *const dpc_status = (void *)0xa410000cu;
    const volatile uint32_t *const mi = (void *)0xa4300008u;
    const uint32_t status = *dpc_status;
    if (!video_ok(&p->video[0], origin) || (status & IVG_IDLE_MASK) || (*mi & 0x20)) {
        accu_exact(result, p->flags = BAD_DEVICE, 0);
        return;
    }
    const size_t helper_bytes = (uintptr_t)ivp_target_end - (uintptr_t)ivp_target;
    accu_install_code((void *)IVP_TARGET, ivp_target, helper_bytes);

    for (unsigned i = 0; i < PRIMES; ++i)
        set_prime(prime_addresses[i]);
    /* Keep absolute modulo-three labels continuous over both bookends. */
    while (TICKS_READ() >= UINT32_MAX - (1u << 22)) {}
    p->origin = TICKS_READ();
    p->anchor = ivg_witness(p, 0, status);
    accu_install_code((void *)IVP_CODE, ivg_image, IVP_CODE_BYTES);
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < IVG_CELLS; ++i)
            ivg_measure(p, visit, visit ? IVG_CELLS - 1 - i : i);

    if (!image_intact(IVP_CODE, ivg_image, IVP_CODE_BYTES) ||
        !image_intact(IVP_TARGET, ivp_target, helper_bytes))
        p->flags |= BAD_CODE;
    for (unsigned i = 0; i < PRIMES; ++i)
        if (!prime_intact(prime_addresses[i]))
            p->flags |= BAD_CODE;
    p->end_anchor = ivg_witness(p, 1, status);
    if (p->anchor != p->end_anchor)
        p->flags |= IVG_BAD_REFERENCE;
    snapshot(&p->video[1]);

    if (!video_ok(&p->video[1], origin) || *dpc_status != status || (*mi & 0x20))
        p->flags |= BAD_DEVICE;
    ivg_score(result, p);
}

static const struct accu_parameter_range ivg_ranges[] = {{1, 1, 1, "DPC-anchored refill phase"}};
static const struct accu_parameters ivg_parameters = {.ranges = ivg_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2420 = {.parameters = &ivg_parameters};

static void ivp_dispatch(struct accu_result *result)
{
    if (accu_test_argument())
        ivg_test(result);
    else
        test(result);
}
