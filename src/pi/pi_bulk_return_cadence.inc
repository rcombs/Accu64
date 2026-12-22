enum {
    PBR_ID = 2505, PBR_MAGIC = 0x50425231, /* PBR1 */
    PBR_PORTS = 4, PBR_CADENCES = 2, PBR_CELLS = PBR_PORTS * PBR_CADENCES,
};
enum { PBR_CAUSE_ONLY, PBR_PI_STATUS, PBR_PI_LAT, PBR_MI_INTR };
/* N64 Programming Manual §27.1 and rcp.h. PI domain LAT and MI_INTR
   reads leave the configured timing and pending interrupt intact. */
static const uint32_t pbr_ports[PBR_PORTS] = {
    [PBR_CAUSE_ONLY] = 0, [PBR_PI_STATUS] = 0xa4600010, [PBR_PI_LAT] = 0xa4600014,
    [PBR_MI_INTR] = 0xa4300008,
};
static const uint32_t pbr_slots[PBR_CADENCES] = {32, 34};
/* The first 4 KiB of the cartridge range is zero padding before the
   overlay bundle. Cross into the bundle so Default verifies real data. */
static const uint32_t pbr_compact_sizes[] = {8192};

struct pbr_live {
    struct pbp_live base;
    uint32_t prev_cause;
};
struct pbr_row {
    struct pbp_row base;
    uint32_t slots, prev_cause;
};
struct pbr_report {
    struct pbd_header header;
    uint32_t read_pc, cause_pc, ref_hash[LEN(pbp_sizes)];
    struct pbr_row rows[2 * PBR_CELLS];
};
#define PBR_LIVE (*(struct pbr_live *)&PCS_LIVE)
#define PBR_PACKET (*(struct pbr_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(PBR_CODE_BYTES <= ACCU_cache_pressure_code_BYTES && !(PBR_CODE_BYTES & 31) &&
               sizeof(struct pbr_live) <= PBD_STACK_TOP - 80 &&
               offsetof(struct pbr_live, prev_cause) == PBR_PREV_CAUSE &&
               offsetof(struct pbr_report, rows) == 144 && sizeof(struct pbr_row) == 176 &&
               sizeof PBR_PACKET <= ACCU_probe_packet_BYTES, "PBR1 scratch placement and packet layout");

extern const uint32_t pbr_dispatch[], pbr_poll[], pbr_read[], pbr_cause[], pbr_save_jump[], pbd_save[];
#define PBR_OFFSET(symbol) (PCS_CODE_BYTES / 4 + ((symbol) - pbr_dispatch))
#define PBR_PC(symbol) ((uintptr_t)CODE + 4 * PBR_OFFSET(symbol))

static void pbr_image(uint32_t *image, unsigned bytes, bool read_port)
{
    memcpy(image, pbd_runner, PCS_CODE_BYTES);
    memcpy(image + PCS_CODE_BYTES / 4, pbr_dispatch, bytes - PCS_CODE_BYTES);
    image[pcs_warm_end - pbd_runner] = (*pcs_warm_end & 0xffff0000u) | bytes;
    image[pcs_before_prime - pbd_runner] = 0x10000000u | ((pcs_anchor - pcs_before_prime - 1) & 0xffffu);
    image[pcs_before_prime - pbd_runner + 1] = 0;
    image[pbp_after_offer - pbd_runner] =
        0x10000000u | ((PBR_OFFSET(pbr_dispatch) - (pbp_after_offer - pbd_runner) - 1) & 0xffffu);
    image[PBR_OFFSET(pbr_save_jump)] = 0x10000000u | ((pbd_save - pbd_runner - PBR_OFFSET(pbr_save_jump) - 1) & 0xffffu);

    if (!read_port)
        image[PBR_OFFSET(pbr_read)] = 0; /* NOP at the same PC as the discarded LW. */
}

static unsigned pbr_transfer(struct pbr_row *row, uint32_t expected_hash, uint32_t backedge)
{
    struct pbp_row *const r = &row->base;
    if (!pbp_prepare(r))
        return BAD_SETUP;
    /* The common prologue loads tap_age into the loop's backedge register. */
    PBR_LIVE = (struct pbr_live){.base.base = {
        .base = {.length = r->bytes - 1, .prime = PBP_PRIME | 0xa0000000u,
                 .tap_age = backedge, .tap_address = pbr_ports[r->observer]}, .age = r->age}};
    ((void (*)(struct pbr_live *, void *))CODE)(&PBR_LIVE, CODE);
    r->clock = PBR_LIVE.base;
    row->prev_cause = PBR_LIVE.prev_cause;
    const struct pbd_clock *const c = &r->clock.base.base;
    if (!pbp_launch_valid(r))
        r->flags |= BAD_PHASE;

    if (c->raw.hi - c->issue_hi > (PBP_TIMEOUT_HI << 16) || c->tapped < 2 ||
        c->tap_hi - c->issue_hi >= c->raw.lo - c->issue_hi ||
        c->tap_lo - c->raw.lo > 128 || r->clock.cause_open - c->tap_lo > 128 ||
        c->raw.hi - r->clock.cause_open > 16)
        r->flags |= BAD_ISSUE;
    if (!(c->cause & IP2) || (row->prev_cause & IP2))
        r->flags |= BAD_IRQ;
    return pbp_finish(r, expected_hash);
}

static unsigned pbr_visit(struct pbr_row *row, uint32_t expected_hash)
{
    uint32_t image[PBR_CODE_BYTES / 4];
    pbr_image(image, sizeof image, row->base.observer != PBR_CAUSE_ONLY);
    accu_install_code(CODE, image, sizeof image);
    return pbr_transfer(row, expected_hash, PBR_PC(pbr_poll) - 4 * (row->slots - pbr_slots[0]));
}

static void pbr_capture(struct accu_result *result)
{
    (void)result;
    struct pbr_report *const p = &PBR_PACKET;
    p->header.elapsed = TICKS_READ() - p->header.elapsed;
    accu_probe_capture(PBR_ID, p, offsetof(struct pbr_report, rows) + p->header.complete * sizeof(struct pbr_row));
}

/* The spacing between returns can change while the overall transfer time stays
 * the same. Preserve the individual intervals as well as the final image. */
static void pbr_grade(struct pbr_report *p)
{
    /* Keep PBP1's +512 quiet completion band for 128 KiB. Dense PI reads during a
       128 KiB transfer resolve a delay at both register addresses. The
       detuned and MI controls include the endpoint poll uncertainty. */
    static const struct band short_quiet = {72840, 73000}, long_quiet = {1166310, 1166610};
    static const struct band long_dense[PBR_PORTS] = {
        [PBR_PI_STATUS] = {128, 896}, [PBR_PI_LAT] = {64, 896}, [PBR_MI_INTR] = {-128, 128},
    };
    for (unsigned i = 0; i < p->header.complete; i += PBR_PORTS) {
        const struct pbp_row *rows[PBR_PORTS];
        for (unsigned j = 0; j < PBR_PORTS; ++j) {
            const struct pbp_row *const row = &p->rows[i + j].base;
            rows[row->observer] = row;
        }

        const struct pbp_row *const control = rows[PBR_CAUSE_ONLY];
        const struct band open = pbp_opening(control);
        const bool long_transfer = control->bytes == PBP_MAX;
        const unsigned slots = p->rows[i].slots;
        const struct band quiet = pbp_completion(control);
        const struct band reference = long_transfer ? long_quiet : short_quiet;
        accu_timing_overlaps(quiet.lo, quiet.hi, reference.lo, reference.hi);
        /* VR4300 Count increments once per two clocks. Both no-load
           backedges span an even number of instruction slots. */
        const struct pbd_clock *const clock = &control->clock.base.base;
        accu_timing_in_range(clock->tap_lo - clock->tap_hi, slots / 2, slots / 2);
        for (unsigned port = PBR_PI_STATUS; port < PBR_PORTS; ++port) {
            const struct pbp_row *const treatment = rows[port];
            const struct band other = pbp_opening(treatment);
            if (open.lo > other.hi || other.lo > open.hi ||
                control->clock.base.base.ri_before != treatment->clock.base.base.ri_before) {
                p->header.flags |= BAD_PHASE;
                continue;
            }
            const struct band measured = difference(pbp_completion(treatment), quiet);
            const struct band signed_reference = !long_transfer ? (struct band){-128, 128} :
                slots == pbr_slots[0] ? long_dense[port] : (struct band){-128, 128};
            accu_timing_overlaps(measured.lo, measured.hi, signed_reference.lo, signed_reference.hi);
        }
    }
}

static void pbr_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct pbr_report *const p = &PBR_PACKET;
    const unsigned profile = accu_test_argument();
    const unsigned visits = profile ? 2 * PBR_CELLS : PBR_CELLS;

    const unsigned length = profile ? 2 : 0;
    const uint32_t *const sizes = profile ? pbp_sizes : pbr_compact_sizes;
    const bool ready = pbd_setup(&p->header, TICKS_READ(), profile, PBR_MAGIC, 4,
                                 sizeof(struct pbr_row), visits, 0);
    p->header.full = profile;
    p->header.source = PBP_SOURCE;
    p->header.dest = PBP_DEST;
    p->header.primes[0] = PBP_PRIME;
    p->header.primes[1] = 0;
    p->header.poll = PBR_PC(pbr_poll);
    p->read_pc = PBR_PC(pbr_read);
    p->cause_pc = PBR_PC(pbr_cause);

    memset(p->ref_hash, 0, sizeof p->ref_hash);
    accu_after_cleanup(pbr_capture);
    if (!ready || !pbp_reference_read(p->ref_hash, sizes, length + 1)) {
        p->header.flags |= BAD_SETUP;
        goto done;
    }
    for (unsigned i = 0; i < visits; ++i) {
        const bool reverse = (i >= PBR_CELLS) ^ (profile == 2);
        const unsigned cell = reverse ? PBR_CELLS - i % PBR_CELLS - 1 : i % PBR_CELLS;

        const unsigned cadence = cell / PBR_PORTS;
        struct pbr_row *const row = &p->rows[p->header.complete++];
        *row = (struct pbr_row){
            .base = {.visit = i / PBR_CELLS, .bytes = sizes[length], .age = pbp_ages[0],
                     .observer = cell % PBR_PORTS},
            .slots = pbr_slots[cadence],
        };
        row->base.flags = pbr_visit(row, p->ref_hash[length]);
        p->header.flags |= row->base.flags;

        if (row->base.flags & (BAD_SETUP | BAD_IRQ | BAD_ACK))
            break;
    }
    pbd_final_checks(&p->header);
done:
    if (p->header.complete != p->header.expected)
        p->header.flags |= BAD_SETUP;
    if (!p->header.flags)
        pbr_grade(p);

    accu_exact(result, p->header.flags, 0);
}

static const struct accu_parameter_range pbr_ranges[] = {{1, 2, 1, "128 KiB cadence crossover, forward or reverse"}};
static const struct accu_parameters pbr_parameters = {.ranges = pbr_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2505 = {.parameters = &pbr_parameters};
