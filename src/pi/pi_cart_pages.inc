enum {
    PCS_ID = 2463, PCS_MAGIC = 0x50435331, /* PCS1 */
    PCS_FULL = 1, PCS_REPEATS = 2, PCS_BAD_RI = 64, PCS_BAD_CURSOR = 128,
};

static const uint16_t pcs_lengths[] = {128, 256, 512, 1168, 4096};
static const uint16_t pcs_offsets[] = {0, 0x80, 0x180};
static const uint16_t pcs_ages[] = {512, 1536, 2880};
/* Center on the quiet PBD1 timing for the prefix ending at the first
   512-byte boundary. The CART_ADDR reads are independent observers. */
static const uint16_t pcs_cursor_center[] = {4560, 3436, 1188};
static const int16_t pcs_cursor_shifts[] = {-48, -16, 0, 16, 48, 80, 112};
enum {
    PCS_LENGTHS = LEN(pcs_lengths), PCS_OFFSETS = LEN(pcs_offsets), PCS_AGES = LEN(pcs_ages),
    PCS_TAPS = LEN(pcs_cursor_shifts), PCS_COMPACT = PCS_OFFSETS * (PCS_LENGTHS + 1),
    PCS_POLLS = PCS_LENGTHS * PCS_OFFSETS * PCS_AGES * PCS_REPEATS,
    PCS_FULL_VISIT = PCS_POLLS + PCS_OFFSETS * PCS_TAPS,
    PCS_ROWS = PBD_VISITS * PCS_FULL_VISIT,
};
struct pcs_live {
    struct pbd_clock base;
    uint32_t age, edge[2];
};
struct pcs_row {
    struct pbd_row base;
    uint32_t offset, launch, repeat, edge[2];
};
struct pcs_packet {
    struct pbd_header header;
    uint32_t ages[PCS_AGES], tap_center[PCS_OFFSETS];
    struct pcs_row rows[PCS_ROWS];
};

#define PCS_LIVE (*(struct pcs_live *)(ACCU_SCRATCH(isolated_fill_live) + 0x100))
#define PCS_PACKET (*(struct pcs_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(offsetof(struct pcs_live, age) == PCS_RI_AGE && offsetof(struct pcs_live, edge) == PCS_RI_EDGE &&
               sizeof PCS_LIVE <= PBD_STACK_TOP - 80 && sizeof(struct pcs_row) == 208 &&
               offsetof(struct pcs_packet, rows) == 148 && sizeof PCS_PACKET <= ACCU_probe_packet_BYTES,
               "PCS1 worker, packet and stack placement");
_Static_assert(PCS_CODE_BYTES <= ACCU_cache_pressure_code_BYTES && !(PCS_CODE_BYTES & 31) &&
               LEN(pcs_cursor_center) == PCS_OFFSETS, "PCS1 image size and cursor ages");

extern const uint32_t pcs_warm_end[], pcs_before_prime[], pcs_anchor[];

static void pcs_install_image(unsigned bytes, const uint32_t *anchor)
{
    uint32_t image[PBV_CODE_BYTES / 4];
    memcpy(image, pbd_runner, bytes);
    /* Warm the selected pre-prime gate along with the exact PBD1 sampler. */
    image[pcs_warm_end - pbd_runner] = (*pcs_warm_end & 0xffff0000u) | bytes;
    image[pcs_before_prime - pbd_runner] =
        0x10000000u | ((anchor - pcs_before_prime - 1) & 0xffffu);
    image[pcs_before_prime - pbd_runner + 1] = 0;
    accu_install_code(CODE, image, bytes);
}

static bool pcs_visit(struct pcs_packet *p, unsigned visit, unsigned cell)
{
    const bool full = p->header.full;
    const bool cursor = full && cell >= PCS_POLLS;
    const unsigned poll_cell = full ? cell / PCS_REPEATS : cell;
    const unsigned offset = cursor ? (cell - PCS_POLLS) / PCS_TAPS : poll_cell % PCS_OFFSETS;
    const unsigned timing = poll_cell / PCS_OFFSETS;
    const unsigned launch = cursor ? 0 : full ? timing % PCS_AGES : timing >= PCS_LENGTHS ? PCS_AGES - 1 : 0;
    const unsigned length = cursor || (!full && timing >= PCS_LENGTHS) ? PCS_LENGTHS - 1 :
                            full ? timing / PCS_AGES : timing;

    const unsigned tap = cursor ? (cell - PCS_POLLS) % PCS_TAPS : 0;
    const unsigned age = cursor ? pcs_cursor_center[offset] + pcs_cursor_shifts[tap] : 0;
    const uint32_t source = p->header.source + pcs_offsets[offset];
    struct pcs_row *const row = &p->rows[p->header.complete++];
    *row = (struct pcs_row){
        .base = {.visit = visit, .bytes = pcs_lengths[length], .probe = cursor ? PBD_CART_SAMPLE : PBD_POLL},
        .offset = offset, .launch = launch, .repeat = cursor ? tap : full ? cell % PCS_REPEATS : 0,
    };
    PCS_LIVE.age = pcs_ages[launch];
    PCS_LIVE.edge[0] = PCS_LIVE.edge[1] = 0;

    const bool ran = pbd_transfer(&p->header, &row->base, source, age);
    memcpy(row->edge, PCS_LIVE.edge, sizeof row->edge);
    if (!ran)
        return false;
    const struct pbd_clock *const c = &row->base.time;
    const uint32_t opening = c->phase[2] - row->edge[1];
    if ((!row->edge[0] && !row->edge[1]) || row->edge[1] - row->edge[0] > 128 ||
        !(c->ri_before & 0x10000) || opening < pcs_ages[launch] || opening > pcs_ages[launch] + 128u)
        row->base.flags |= PCS_BAD_RI;

    if (cursor && (c->tapped < source || c->tapped > source + row->base.bytes || (c->tapped & 1)))
        row->base.flags |= PCS_BAD_CURSOR;
    p->header.flags |= row->base.flags;
    return true;
}

static void pcs_capture(struct accu_result *result)
{
    (void)result;
    struct pcs_packet *const p = &PCS_PACKET;
    p->header.elapsed = TICKS_READ() - p->header.elapsed;
    accu_probe_capture(PCS_ID, p, offsetof(struct pcs_packet, rows) + p->header.complete * sizeof(struct pcs_row));
}

static unsigned pcs_length_index(uint32_t bytes)
{
    for (unsigned i = 0; i < PCS_LENGTHS; ++i)
        if (pcs_lengths[i] == bytes)
            return i;
    return PCS_LENGTHS;
}

static struct band pcs_elapsed(const struct pcs_row *r)
{
    const struct pbd_clock *const c = &r->base.time;
    return (struct band){(int32_t)(c->raw.lo - c->issue_hi), (int32_t)(c->raw.hi - c->phase[2])};
}

static bool pcs_matched(const struct pcs_row *a, const struct pcs_row *b)
{
    if (!a || !b || a->base.time.ri_before != b->base.time.ri_before)
        return false;
    const uint32_t x = a->base.time.phase[2], y = b->base.time.phase[2];
    /* pbd_transfer already checks the recovered Count phase. */
    return x - a->edge[1] <= y - b->edge[0] && y - b->edge[1] <= x - a->edge[0];
}

static unsigned pcs_spread(unsigned length, unsigned launch, unsigned offset)
{
    /* Isolated four- and eight-Count extensions were observed in the
       earliest 4 KiB +0x180 repeats. Retain them in the same cohort. */
    return length == PCS_LENGTHS - 1 && launch == 0 && offset == PCS_OFFSETS - 1 ? 8 : 0;
}

/* Check the cartridge and DRAM endpoints before comparing page costs. A transfer
 * that advanced a shorter distance could also finish earlier. */
static void pcs_score_cursors(struct pcs_packet *p, struct accu_result *result)
{
    static const struct band page_end[] = {{4516, 4562}, {3393, 3437}, {1143, 1189}};
    static const struct band next_word[] = {{4613, 4657}, {3488, 3535}, {1241, 1287}};
    struct band reached[PBD_VISITS][PCS_OFFSETS] = {0};
    struct band crossed[PBD_VISITS][PCS_OFFSETS] = {0};
    for (unsigned i = 0; i < p->header.complete; ++i) {
        const struct pcs_row *const r = &p->rows[i];
        if (r->base.probe != PBD_CART_SAMPLE)
            continue;

        const uint32_t boundary = p->header.source + PAGE_BYTES;
        const struct pbd_clock *const c = &r->base.time;
        const int32_t lo = c->tap_lo - c->issue_hi, hi = c->tap_hi - c->phase[2];
        struct band *const a = &reached[r->base.visit][r->offset];
        struct band *const b = &crossed[r->base.visit][r->offset];
        if (c->tapped < boundary && lo > a->lo)
            a->lo = lo;
        if (c->tapped >= boundary && (!a->hi || hi < a->hi))
            a->hi = hi;

        if (c->tapped <= boundary && lo > b->lo)
            b->lo = lo;
        if (c->tapped > boundary && (!b->hi || hi < b->hi))
            b->hi = hi;
    }
    for (unsigned v = 0; v < PBD_VISITS; ++v)
        for (unsigned offset = 0; offset < PCS_OFFSETS; ++offset) {
            const struct band a = reached[v][offset], b = crossed[v][offset];
            if (!a.lo || !a.hi || !b.lo || !b.hi || a.lo > a.hi || b.lo > b.hi) {
                p->header.flags |= PCS_BAD_CURSOR;
                continue;
            }
            accu_timing_overlaps(a.lo, a.hi, page_end[offset].lo, page_end[offset].hi);
            accu_timing_overlaps(b.lo, b.hi, next_word[offset].lo, next_word[offset].hi);
        }
}

static void pcs_score(struct pcs_packet *p, struct accu_result *result)
{
    /* First original-console capture, with the same PBD1 timing fields.
       A page is an additional serialized transfer region, as selected
       by the separately programmed PGS (N64 Programming Manual §27.1).
       These Count bands include the CPU offer and Cause sampling. */
    static const struct band aligned[PCS_LENGTHS] = {
        {1188, 1194}, {2312, 2318}, {4560, 4566}, {10444, 10450}, {36448, 36454},
    };
    static const int32_t extra[PCS_LENGTHS] = {0, 60, 60, 64, 60};
    const struct pcs_row *cells[PBD_VISITS][PCS_LENGTHS][PCS_AGES][PCS_REPEATS][PCS_OFFSETS] = {0};
    for (unsigned i = 0; i < p->header.complete; ++i) {
        const struct pcs_row *const r = &p->rows[i];
        if (r->base.probe != PBD_POLL)
            continue;

        const unsigned length = pcs_length_index(r->base.bytes);
        if (length == PCS_LENGTHS) {
            p->header.flags |= BAD_SETUP;
            continue;
        }
        cells[r->base.visit][length][r->launch][r->repeat][r->offset] = r;
        const int32_t page = (pcs_offsets[r->offset] + r->base.bytes - 1) / PAGE_BYTES -
                             (r->base.bytes - 1) / PAGE_BYTES;
        const int32_t added = page * extra[length];

        const struct band b = pcs_elapsed(r);
        accu_timing_overlaps(b.lo, b.hi, aligned[length].lo + added,
                              aligned[length].hi + added + pcs_spread(length, r->launch, r->offset));
    }
    const unsigned repeats = p->header.full ? PCS_REPEATS : 1;
    for (unsigned visit = 0; visit < PBD_VISITS; ++visit)
        for (unsigned length = 0; length < PCS_LENGTHS; ++length)
            for (unsigned launch = 0; launch < PCS_AGES; ++launch) {
                if (!p->header.full && launch && (launch != PCS_AGES - 1 || length != PCS_LENGTHS - 1))
                    continue;
                for (unsigned repeat = 0; repeat < repeats; ++repeat) {
                    const struct pcs_row *const *const group = cells[visit][length][launch][repeat];
                    for (unsigned a = 0; a < PCS_OFFSETS; ++a)
                        for (unsigned b = a + 1; b < PCS_OFFSETS; ++b) {
                            if (!pcs_matched(group[a], group[b])) {
                                p->header.flags |= BAD_PHASE;
                                continue;
                            }
                            const uint32_t last = pcs_lengths[length] - 1;
                            const unsigned pages = (last + pcs_offsets[b]) / PAGE_BYTES -
                                                   (last + pcs_offsets[a]) / PAGE_BYTES;
                            const struct band delta = difference(pcs_elapsed(group[b]), pcs_elapsed(group[a]));
                            const int32_t added = pages * extra[length];
                            accu_timing_overlaps(delta.lo, delta.hi, added - pcs_spread(length, launch, a),
                                                  added + pcs_spread(length, launch, b));
                        }
                }
            }

    if (p->header.full)
        pcs_score_cursors(p, result);
    if (p->header.flags)
        accu_exact(result, p->header.flags, 0);
}

#include "pi_page_reopen.inc"

static void pcs_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (accu_test_argument() == PPR_SCOPE) {
        ppr_test(result);
        return;
    }
    const uint32_t started = TICKS_READ();
    const bool full = accu_test_argument() == PCS_FULL;
    const unsigned cells = full ? PCS_FULL_VISIT : PCS_COMPACT;

    struct pcs_packet *const p = &PCS_PACKET;
    const bool ready = pbd_setup(&p->header, started, full, PCS_MAGIC, 1, sizeof(struct pcs_row),
                                 PBD_VISITS * cells, pcs_offsets[PCS_OFFSETS - 1]);
    for (unsigned i = 0; i < PCS_AGES; ++i)
        p->ages[i] = pcs_ages[i];
    for (unsigned i = 0; i < PCS_OFFSETS; ++i)
        p->tap_center[i] = pcs_cursor_center[i];
    accu_after_cleanup(pcs_capture);
    if (!ready) {
        p->header.flags |= BAD_SETUP;
        goto finish;
    }

    pcs_install_image(PCS_CODE_BYTES, pcs_anchor);
    for (unsigned visit = 0; visit < PBD_VISITS; ++visit)
        for (unsigned i = 0; i < cells; ++i)
            if (!pcs_visit(p, visit, visit ? cells - 1 - i : i))
                goto finish;
    pbd_final_checks(&p->header);
finish:
    if (p->header.complete != p->header.expected)
        p->header.flags |= BAD_SETUP;

    accu_exact(result, p->header.flags, 0);
    if (!p->header.flags)
        pcs_score(p, result);
}

static const struct accu_parameter_range pcs_ranges[] = {
    {PCS_FULL, PCS_FULL, 1, "Repeated refresh openings and first cartridge page cursor"},
    {PPR_SCOPE, PPR_SCOPE, 1, "Repeated cartridge page opens with RDRAM refresh paused"},
};
static const struct accu_parameters pcs_parameters = {
    .ranges = pcs_ranges, .range_count = LEN(pcs_ranges),
};
const struct accu_test_meta accu_meta_2463 = {.parameters = &pcs_parameters};
