enum {
    PEP_ID = 2507, PEP_MAGIC = 0x50455031, /* PEP1 */
    PEP_BASE_SLOTS = 32,
};

struct pep_case {
    unsigned port, slots, early;
};
enum { PEP_CAUSE, PEP_PI, PEP_MI_SHORT, PEP_MI_EQUAL, PEP_MI_LONG, PEP_MI_EARLY };
static const struct pep_case pep_cases[] = {
    [PEP_CAUSE] = {PBR_CAUSE_ONLY, 32, 0},
    [PEP_PI] = {PBR_PI_STATUS, 32, 0},
    [PEP_MI_SHORT] = {PBR_MI_INTR, 42, 0},
    [PEP_MI_EQUAL] = {PBR_MI_INTR, 44, 0},
    [PEP_MI_LONG] = {PBR_MI_INTR, 46, 0},
    [PEP_MI_EARLY] = {PBR_MI_INTR, 44, 2},
};
static const unsigned pep_compact[] = {PEP_CAUSE, PEP_PI, PEP_MI_EQUAL, PEP_MI_EARLY};

struct pep_row {
    struct pbr_row sample;
    uint32_t read_pc;
};
struct pep_report {
    struct pbd_header header;
    uint32_t read_pc, cause_pc, ref_hash[LEN(pbp_sizes)];
    struct pep_row rows[2 * LEN(pep_cases)];
};
#define PEP_PACKET (*(struct pep_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(PEP_CODE_BYTES <= ACCU_cache_pressure_code_BYTES && !(PEP_CODE_BYTES & 31) &&
               offsetof(struct pep_report, rows) == 144 && sizeof(struct pep_row) == 180 &&
               sizeof PEP_PACKET <= ACCU_probe_packet_BYTES, "PEP1 sampler, packet and scratch placement");

extern const uint32_t pbr_entry[], pep_return[];

static uint32_t pep_install(const struct pep_case *arm)
{
    uint32_t image[PEP_CODE_BYTES / 4];
    pbr_image(image, sizeof image, arm->port != PBR_CAUSE_ONLY);
    const unsigned poll = PBR_OFFSET(pbr_poll);
    const unsigned opening = poll - arm->early;
    const unsigned entry = PBR_OFFSET(pbr_entry);
    const unsigned resume = PBR_OFFSET(pep_return);
    const unsigned extra = arm->slots - PEP_BASE_SLOTS;

    if (arm->early) {
        /* Advance the complete Count/LW/Count bracket across two
           reserved NOPs. Cause, the main JR and both delay slots keep
           their addresses. Remove those slots from the landing pad. */
        memmove(image + opening, image + poll, 3 * sizeof image[0]);
        memset(image + opening + 3, 0, arm->early * sizeof image[0]);
        image[entry] = 0x10000000u | ((opening - entry - 1) & 0xffffu);
    }
    image[resume] = 0x10000000u | ((opening - resume - 1) & 0xffffu);
    accu_install_code(CODE, image, sizeof image);
    return extra ? PBR_PC(pep_return) - 4 * (extra - arm->early - 2) : PBR_PC(pbr_poll);
}

static void pep_capture(struct accu_result *result)
{
    (void)result;
    struct pep_report *const p = &PEP_PACKET;
    p->header.elapsed = TICKS_READ() - p->header.elapsed;
    accu_probe_capture(PEP_ID, p, offsetof(struct pep_report, rows) + p->header.complete * sizeof(struct pep_row));
}

/* Matching the polling periods keeps the two observers on comparable schedules.
 * The returned bits distinguish PI state from the interrupt visible through MI. */
static void pep_grade_period(const struct pbr_row *row, struct band period)
{
    const struct pbd_clock *const c = &row->base.clock.base.base;
    const uint32_t span = c->tap_lo - row->base.clock.last_value, intervals = c->tapped - 1;
    /* The dispatch Count stamp precedes the first opening by three CPU
       clocks. Count is half-rate (VR4300 User's Manual §6.3.3). Convert
       the per-interval period bounds to the elapsed Count domain. */
    const int32_t lo = ((uint64_t)intervals * period.lo + 999) / 1000;
    const int32_t hi = (uint64_t)intervals * period.hi / 1000;
    accu_timing_overlaps(span - 2, span - 1, lo, hi);
}

static unsigned pep_case_index(unsigned profile, unsigned cells, unsigned i)
{
    const unsigned slot = i % cells;
    const bool reverse = (i >= cells) ^ (profile == 2);
    return profile ? (reverse ? cells - slot - 1 : slot) : pep_compact[slot];
}

static void pep_grade(struct pep_report *p, unsigned cells)
{
    /* Measured periods in thousandths of a Count. Score each complete
       train at its own poll count. Both 44-slot MI visitors share the
       dense PI visitor's period band. The bracketing arms resolve
       smaller and larger periods on original hardware. */
    static const struct band period[] = {
        [PEP_CAUSE] = {16000, 16000}, [PEP_PI] = {26960, 27060},
        [PEP_MI_SHORT] = {26170, 26330}, [PEP_MI_EQUAL] = {26960, 27060},
        [PEP_MI_LONG] = {28420, 28580}, [PEP_MI_EARLY] = {26960, 27060},
    };
    for (unsigned i = 0; i < p->header.complete; i += cells) {
        const struct pbp_row *control = NULL, *status = NULL;
        for (unsigned j = 0; j < cells; ++j) {
            const struct pbp_row *const row = &p->rows[i + j].sample.base;
            if (row->observer == PBR_CAUSE_ONLY)
                control = row;
            if (row->observer == PBR_PI_STATUS)
                status = row;
        }

        if (!control || !status) {
            p->header.flags |= BAD_SETUP;
            continue;
        }
        const bool long_transfer = control->bytes == PBP_MAX;
        const struct band quiet = pbp_completion(control);
        const struct band status_irq = pbp_completion(status);
        struct band opening = pbp_opening(control);
        const struct band reference = long_transfer ? (struct band){1166310, 1166610} : (struct band){72840, 73000};

        accu_timing_overlaps(quiet.lo, quiet.hi, reference.lo, reference.hi);
        for (unsigned j = 0; j < cells; ++j) {
            const struct pep_row *const row = &p->rows[i + j];
            const struct pbp_row *const arm = &row->sample.base;
            const struct band other = pbp_opening(arm);
            if (opening.lo < other.lo)
                opening.lo = other.lo;
            if (opening.hi > other.hi)
                opening.hi = other.hi;
            if (opening.lo > opening.hi ||
                control->clock.base.base.ri_before != arm->clock.base.base.ri_before) {
                p->header.flags |= BAD_PHASE;
                break;
            }
        }

        if (p->header.flags)
            continue;
        for (unsigned j = 0; j < cells; ++j) {
            const struct pep_row *const row = &p->rows[i + j];
            const struct pbp_row *const arm = &row->sample.base;
            const unsigned kind = pep_case_index(p->header.full, cells, i + j);
            pep_grade_period(&row->sample, period[kind]);
            if (kind == PEP_CAUSE)
                continue;
            const struct band complete = pbp_completion(arm);
            const struct band delta = difference(complete, quiet);
            const struct band expected = long_transfer && kind == PEP_PI ?
                (struct band){128, 896} : (struct band){-128, 128};
            accu_timing_overlaps(delta.lo, delta.hi, expected.lo, expected.hi);
            if (long_transfer && (kind == PEP_MI_EQUAL || kind == PEP_MI_EARLY)) {
                const struct band contrast = difference(status_irq, complete);
                accu_timing_overlaps(contrast.lo, contrast.hi, 96, 896);
            }
        }
    }
}

static void pep_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct pep_report *const p = &PEP_PACKET;
    const unsigned profile = accu_test_argument();
    const unsigned cells = profile ? LEN(pep_cases) : LEN(pep_compact);

    const unsigned visits = profile ? 2 : 1;
    const uint32_t *const sizes = profile ? pbp_sizes : pbr_compact_sizes;
    const unsigned length = profile ? LEN(pbp_sizes) - 1 : 0;
    const bool ready = pbd_setup(&p->header, TICKS_READ(), profile, PEP_MAGIC, 1,
                                 sizeof(struct pep_row), visits * cells, 0);
    p->header.full = profile;
    p->header.source = PBP_SOURCE;
    p->header.dest = PBP_DEST;
    p->header.primes[0] = PBP_PRIME;
    p->header.primes[1] = 0;
    p->header.poll = PBR_PC(pbr_poll);
    p->read_pc = PBR_PC(pbr_read);
    p->cause_pc = PBR_PC(pbr_cause);

    memset(p->ref_hash, 0, sizeof p->ref_hash);
    accu_after_cleanup(pep_capture);
    if (!ready || !pbp_reference_read(p->ref_hash, sizes, length + 1)) {
        p->header.flags |= BAD_SETUP;
        goto done;
    }
    for (unsigned i = 0; i < visits * cells; ++i) {
        const struct pep_case *const arm = &pep_cases[pep_case_index(profile, cells, i)];
        struct pep_row *const row = &p->rows[p->header.complete++];
        *row = (struct pep_row){
            .sample = {
                .base = {.visit = i / cells, .bytes = sizes[length], .age = pbp_ages[0], .observer = arm->port},
                .slots = arm->slots,
            },
            .read_pc = PBR_PC(pbr_read) - 4 * arm->early,
        };

        const uint32_t backedge = pep_install(arm);
        row->sample.base.flags = pbr_transfer(&row->sample, p->ref_hash[length], backedge);
        p->header.flags |= row->sample.base.flags;
        if (row->sample.base.flags & (BAD_SETUP | BAD_IRQ | BAD_ACK))
            break;
    }
    pbd_final_checks(&p->header);
done:
    if (p->header.complete != p->header.expected)
        p->header.flags |= BAD_SETUP;

    if (!p->header.flags)
        pep_grade(p, cells);
    accu_exact(result, p->header.flags, 0);
}

static const struct accu_parameter_range pep_ranges[] = {{1, 2, 1, "128 KiB matched PI/MI periods in reciprocal order"}};
static const struct accu_parameters pep_parameters = {.ranges = pep_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2507 = {.parameters = &pep_parameters};
