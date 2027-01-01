enum {
    PBP_ID = 2499, PBP_MAGIC = 0x50425031, /* PBP1 */
    /* Cartridge mapping of the Makefile's 1 MiB overlay bundle offset. */
    PBP_SOURCE = 0x10100000, PBP_DEST = 0x480000, PBP_REF = 0x4a4000,
    PBP_MAX = 128 * 1024, PBP_PRIME = PBP_DEST + 0x7f0,
};
enum { PBP_CAUSE_ONLY, PBP_DENSE, PBP_SPARSE, PBP_OBSERVERS };
static const uint32_t pbp_sizes[] = {4096, 32768, PBP_MAX};
static const uint16_t pbp_ages[] = {512, 2880};
enum { PBP_ROWS = 2 * LEN(pbp_sizes) * LEN(pbp_ages) * PBP_OBSERVERS };

struct pbp_live {
    struct pcs_live base;
    uint32_t last_value, cause_open, cause_close, end_cause;
};
struct pbp_row {
    uint32_t visit, bytes, age, observer, flags;
    struct pbp_live clock;
    uint32_t start_pi, start_mi, end_pi, end_mi, end_dram, end_cart, ack_pi, ack_mi, ri_after;
    uint32_t mismatches, guards, hash;
};
struct pbp_report {
    struct pbd_header header;
    uint32_t observer_pc[PBP_OBSERVERS], ref_hash[LEN(pbp_sizes)];
    struct pbp_row rows[PBP_ROWS];
};
#define PBP_LIVE (*(struct pbp_live *)&PCS_LIVE)
#define PBP_PACKET (*(struct pbp_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct pbp_live, last_value) == PBP_LAST_VALUE &&
               offsetof(struct pbp_live, cause_open) == PBP_CAUSE_OPEN &&
               offsetof(struct pbp_live, cause_close) == PBP_CAUSE_CLOSE &&
               offsetof(struct pbp_live, end_cause) == PBP_END_CAUSE &&
               sizeof(struct pbp_row) == 168 && offsetof(struct pbp_report, rows) == 148 &&
               sizeof PBP_PACKET <= ACCU_probe_packet_BYTES, "PBP1 sampler and capture layout");
_Static_assert(PBP_CODE_BYTES <= ACCU_cache_pressure_code_BYTES && !(PBP_CODE_BYTES & 31) &&
               !(PBP_SOURCE & 511) && !(PBP_DEST & 2047) && PBP_DEST - PBD_GUARD >= ACCU_EXPANSION_FIXTURE_BASE &&
               PBP_DEST + PBP_MAX + PBD_GUARD <= PBP_REF && PBP_REF + PBP_MAX <= ACCU_EXPANSION_FIXTURE_END,
               "PBP1 uses reserved Expansion Pak memory and a page-aligned ROM source");

extern const uint32_t pbp_after_offer[], pbp_dispatch[], pbp_cause_poll[], pbp_dense_poll[], pbp_sparse_poll[];
static uint32_t *const pbp_buffer = (void *)(uintptr_t)((PBP_DEST - PBD_GUARD) | 0x80000000u);
static uint32_t *const pbp_reference = (void *)(uintptr_t)(PBP_REF | 0x80000000u);

static void pbp_install(void)
{
    uint32_t image[PBP_CODE_BYTES / 4];
    memcpy(image, pbd_runner, sizeof image);
    image[pcs_warm_end - pbd_runner] = (*pcs_warm_end & 0xffff0000u) | PBP_CODE_BYTES;
    image[pcs_before_prime - pbd_runner] = 0x10000000u | ((pcs_anchor - pcs_before_prime - 1) & 0xffffu);
    image[pcs_before_prime - pbd_runner + 1] = 0;
    image[pbp_after_offer - pbd_runner] = 0x10000000u | ((pbp_dispatch - pbp_after_offer - 1) & 0xffffu);
    accu_install_code(CODE, image, sizeof image);
}

static bool pbp_reference_read(uint32_t hashes[], const uint32_t sizes[], unsigned lengths)
{
    /* Read the already packaged Accu64 overlay bytes directly through
       the cartridge CPU window once. DMA never supplies the reference. */
    volatile const uint32_t *const rom = (void *)(uintptr_t)(PBP_SOURCE | 0xa0000000u);
    uint32_t hash = 2166136261u, any = 0;
    for (unsigned length = 0, i = 0; length < lengths; ++length) {
        for (; i < sizes[length] / 4; ++i) {
            const uint32_t word = rom[i];
            pbp_reference[i] = word;
            hash = (hash ^ word) * 16777619u;
            any |= word;
        }
        hashes[length] = hash;
    }
    return any && idle();
}

static unsigned pbp_buffer_span(unsigned bytes)
{
    /* The clipped buffer may end inside an owned cache line. */
    return (bytes + 2 * PBD_GUARD + 15) & ~15u;
}

static void pbp_payload(struct pbp_row *r, uint32_t expected_hash)
{
    data_cache_hit_invalidate(pbp_buffer, pbp_buffer_span(r->bytes));
    const unsigned pad = PBD_GUARD / 4, words = r->bytes / 4;
    r->hash = 2166136261u;
    for (unsigned i = 0; i < pad; ++i) {
        r->guards += pbp_buffer[i] != SENTINEL_WORD;
        r->guards += pbp_buffer[pad + words + i] != SENTINEL_WORD;
    }

    for (unsigned i = 0; i < words; ++i) {
        const uint32_t value = pbp_buffer[pad + i];
        r->mismatches += value != pbp_reference[i];
        r->hash = (r->hash ^ value) * 16777619u;
    }
    if (r->guards || r->mismatches || r->hash != expected_hash)
        r->flags |= BAD_DATA;
}

static bool pbp_prepare_source(struct pbp_row *r, uint32_t source)
{
    const unsigned span = pbp_buffer_span(r->bytes);
    for (unsigned i = 0; i < span / 4; ++i)
        pbp_buffer[i] = SENTINEL_WORD;
    data_cache_hit_writeback_invalidate(pbp_buffer, span);
    r->start_pi = pi[REG_STATUS];
    r->start_mi = *mi;
    pi[REG_DRAM] = PBP_DEST;
    pi[REG_CART] = source;
    return !(r->start_pi & 15) && !(r->start_mi & MI_PI) &&
           pi[REG_DRAM] == PBP_DEST && pi[REG_CART] == source;
}

static bool pbp_prepare(struct pbp_row *r)
{
    return pbp_prepare_source(r, PBP_SOURCE);
}

static bool pbp_launch_valid_at_phase(const struct pbp_row *r, unsigned phase)
{
    const struct pbd_clock *const c = &r->clock.base.base;
    const uint32_t half = c->phase[1] - c->phase[0] - 1;
    const uint32_t *const edge = r->clock.base.edge;
    return half <= 1 && c->phase[2] - c->phase[0] == 4 &&
           (2 * (c->phase[2] % 3) + half) % 6 == phase && c->issue_hi - c->phase[2] <= 32 &&
           c->prime_data == SENTINEL_WORD && c->phase[2] - edge[1] - r->age <= 128 &&
           edge[1] - edge[0] <= 128 && (c->ri_before & 0x10000);
}

static bool pbp_launch_valid(const struct pbp_row *r)
{
    return pbp_launch_valid_at_phase(r, 0);
}

static unsigned pbp_finish_source(struct pbp_row *r, uint32_t source, uint32_t expected_hash, bool paused)
{
    const struct pbd_clock *const c = &r->clock.base.base;
    r->end_pi = pi[REG_STATUS];
    r->end_mi = *mi;
    r->end_dram = pi[REG_DRAM];
    r->end_cart = pi[REG_CART];
    r->ri_after = *ri;
    if ((r->end_pi & 15) != PI_IRQ || !(r->end_mi & MI_PI) ||
        r->end_dram != PBP_DEST + r->bytes || r->end_cart != source + r->bytes)
        return r->flags | BAD_IRQ;

    if (!!(c->ri_before & RI_ENABLE) == paused || (((c->ri_before | RI_ENABLE) ^ r->ri_after) & ~RI_BANK))
        r->flags |= BAD_SETUP;
    pi[REG_STATUS] = 2;
    __asm__ volatile("sync" ::: "memory");
    r->ack_pi = pi[REG_STATUS];
    r->ack_mi = *mi;
    if ((r->ack_pi & 15) || (r->ack_mi & MI_PI))
        r->flags |= BAD_ACK;
    pbp_payload(r, expected_hash);
    return r->flags;
}

static unsigned pbp_finish_refresh(struct pbp_row *r, uint32_t expected_hash, bool paused)
{
    return pbp_finish_source(r, PBP_SOURCE, expected_hash, paused);
}

static unsigned pbp_finish(struct pbp_row *r, uint32_t expected_hash)
{
    return pbp_finish_refresh(r, expected_hash, false);
}

static unsigned pbp_visit(struct pbp_row *r, uint32_t expected_hash)
{
    if (!pbp_prepare(r))
        return BAD_SETUP;
    PBP_LIVE = (struct pbp_live){.base = {
        .base = {.length = r->bytes - 1, .prime = PBP_PRIME | 0xa0000000u,
                 .tap_age = r->observer, .tap_address = 0xa4600010u}, .age = r->age}};
    ((void (*)(struct pbp_live *, void *))CODE)(&PBP_LIVE, CODE);
    r->clock = PBP_LIVE;

    const struct pbd_clock *const c = &r->clock.base.base;
    if (!pbp_launch_valid(r))
        r->flags |= BAD_PHASE;
    if (c->raw.hi - c->issue_hi > (PBP_TIMEOUT_HI << 16) || c->tapped < 2 ||
        c->tap_hi - c->raw.lo > 128 || c->tap_lo - c->tap_hi > 384 ||
        c->raw.hi - c->tap_lo > 128)
        r->flags |= BAD_ISSUE;
    if (r->observer == PBP_CAUSE_ONLY ? !(c->cause & IP2) :
        !(r->clock.last_value & PI_DMA_BUSY) || (c->cause & (PI_DMA_BUSY | PI_ERROR)))
        r->flags |= BAD_IRQ;
    return pbp_finish(r, expected_hash);
}

static void pbp_capture(struct accu_result *result)
{
    (void)result;
    struct pbp_report *const p = &PBP_PACKET;
    p->header.elapsed = TICKS_READ() - p->header.elapsed;
    accu_probe_capture(PBP_ID, p, offsetof(struct pbp_report, rows) + p->header.complete * sizeof(struct pbp_row));
}

/* PI can finish between polls. Use the last busy and first idle observations to
 * bound completion. */
static struct band pbp_completion(const struct pbp_row *row)
{
    const struct pbd_clock *const c = &row->clock.base.base;
    return (struct band){c->raw.lo - c->issue_hi, c->raw.hi - c->phase[2]};
}

static struct band pbp_opening(const struct pbp_row *row)
{
    const struct pcs_live *const clock = &row->clock.base;
    return (struct band){clock->base.phase[2] - clock->edge[1], clock->base.issue_hi - clock->edge[0]};
}

static void pbp_grade(struct pbp_report *p)
{
    /* Count bands retain the observed refresh dependence. The signed
       checks include both endpoint apertures, including the wait until
       the first poll that sees completion. */
    static const struct band held[][LEN(pbp_ages)] = {
        {{36420, 36480}, {36420, 36480}},
        {{291590, 291760}, {291520, 291760}},
        {{1166310, 1166610}, {1166310, 1166610}},
    };
    static const struct band signed_count[][PBP_OBSERVERS - 1] = {
        {{-96, 96}, {-128, 160}},
        {{-64, 192}, {-188, 188}},
        {{320, 768}, {-256, 320}},
    };

    for (unsigned i = 0; i < p->header.complete; i += PBP_OBSERVERS) {
        const struct pbp_row *rows[PBP_OBSERVERS];
        for (unsigned j = 0; j < PBP_OBSERVERS; ++j) {
            const struct pbp_row *const row = &p->rows[i + j];
            rows[row->observer] = row;
        }
        const struct pbp_row *const control = rows[PBP_CAUSE_ONLY];
        unsigned size = 0;
        while (pbp_sizes[size] != control->bytes)
            ++size;

        const struct band quiet = pbp_completion(control), open = pbp_opening(control);
        const struct band reference = held[size][control->age == pbp_ages[1]];
        accu_timing_overlaps(quiet.lo, quiet.hi, reference.lo, reference.hi);
        for (unsigned mode = PBP_DENSE; mode < PBP_OBSERVERS; ++mode) {
            const struct pbp_row *const treatment = rows[mode];
            const struct band other = pbp_opening(treatment);
            if (open.lo > other.hi || other.lo > open.hi ||
                control->clock.base.base.ri_before != treatment->clock.base.base.ri_before) {
                p->header.flags |= BAD_PHASE;
                continue;
            }
            const struct band measured = difference(pbp_completion(treatment), quiet);
            const struct band signed_reference = signed_count[size][mode - PBP_DENSE];
            accu_timing_overlaps(measured.lo, measured.hi, signed_reference.lo, signed_reference.hi);
        }
    }
}

static void pbp_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct pbp_report *const p = &PBP_PACKET;
    const unsigned profile = accu_test_argument();
    const unsigned lengths = profile ? LEN(pbp_sizes) : 2;

    const unsigned ages = profile ? LEN(pbp_ages) : 1;
    const unsigned cells = lengths * ages * PBP_OBSERVERS;
    const unsigned visits = profile ? 2 * cells : cells;
    const bool ready = pbd_setup(&p->header, TICKS_READ(), profile, PBP_MAGIC, 1,
                                 sizeof(struct pbp_row), visits, 0);
    p->header.full = profile;
    p->header.source = PBP_SOURCE;
    p->header.dest = PBP_DEST;
    p->header.primes[0] = PBP_PRIME;
    p->header.primes[1] = 0;
    p->observer_pc[PBP_CAUSE_ONLY] = PBD_PC(pbp_cause_poll) + 4;
    p->observer_pc[PBP_DENSE] = PBD_PC(pbp_dense_poll) + 4;
    p->observer_pc[PBP_SPARSE] = PBD_PC(pbp_sparse_poll) + 4;

    memset(p->ref_hash, 0, sizeof p->ref_hash);
    accu_after_cleanup(pbp_capture);
    if (!ready || !pbp_reference_read(p->ref_hash, pbp_sizes, lengths)) {
        p->header.flags |= BAD_SETUP;
        goto done;
    }
    pbp_install();
    for (unsigned i = 0; i < visits; ++i) {
        const bool reverse = (i >= cells) ^ (profile == 2);

        const unsigned cell = reverse ? cells - i % cells - 1 : i % cells;
        const unsigned length = cell / (ages * PBP_OBSERVERS);
        struct pbp_row *const r = &p->rows[p->header.complete++];
        *r = (struct pbp_row){
            .visit = i / cells, .bytes = pbp_sizes[length], .age = pbp_ages[cell / PBP_OBSERVERS % ages],
            .observer = cell % PBP_OBSERVERS,
        };
        r->flags = pbp_visit(r, p->ref_hash[length]);
        p->header.flags |= r->flags;

        if (r->flags & (BAD_SETUP | BAD_IRQ | BAD_ACK))
            break;
    }
    pbd_final_checks(&p->header);
done:
    if (p->header.complete != p->header.expected)
        p->header.flags |= BAD_SETUP;
    if (!p->header.flags)
        pbp_grade(p);

    accu_exact(result, p->header.flags, 0);
}

static const struct accu_parameter_range pbp_ranges[] = {{1, 2, 1, "Full length and cadence sweep, forward or reverse"}};
static const struct accu_parameters pbp_parameters = {.ranges = pbp_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2499 = {.parameters = &pbp_parameters};
