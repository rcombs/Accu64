enum {
    DSC_ID = 2452, DSC_MAGIC = 0x44534331, /* DSC1 */
    DSC_FULL = 1, DSC_ENTRIES = 3, DSC_WINDOWS = 2, DSC_FOLLOWERS = 2,
    DSC_EMPTY = 0x03ff0000, DSC_LINE_BYTES = 32, DSC_BODY_BYTES = 64,
    DSC_DISJOINT = IVP_NEAR + DSC_BODY_BYTES,
};

#include "icache_stopped_dirty.inc"

enum { DSC_HIT, DSC_INVALID, DSC_CONFLICT, DSC_DEMANDS };
enum { DSC_WARM, DSC_COLD };
enum { DSC_CELLS = DSC_DEMANDS * DSC_FOLLOWERS,
       DSC_MAX_ROWS = VISITS * DSC_WINDOWS * DSC_ENTRIES * PHASES * PRIMES * DSC_CELLS };

struct dsc_live {
    struct live ivp;
    uint32_t follower_fill, follower_tags[2], origin;
};

struct dsc_row {
    uint32_t visit, window, entry, prime, phase, demand, follower, cycles, flags;
    struct sample sample;
    uint32_t follower_tags[2];
};

struct dsc_packet {
    uint32_t magic, version, stride, complete, flags, elapsed;
    uint32_t runner, offer, close, target, conflict, disjoint, windows[DSC_WINDOWS], full;
    struct video video[VISITS][DSC_WINDOWS];
    uint32_t phase_origin;
    struct dsc_row rows[DSC_MAX_ROWS];
};

extern const uint32_t dsc_image[], dsc_offer[], dsc_return[];
extern const uint32_t dsc_phase_image[], dsc_phase_offer[], dsc_phase_return[], dsc_gate_image[];
extern const uint32_t dsc_low[], dsc_late24[], dsc_late28[];
static const uint32_t *const dsc_images[DSC_ENTRIES] = {dsc_low, dsc_late24, dsc_late28};
static const unsigned dsc_offsets[DSC_ENTRIES] = {0, 24, 28};
static const unsigned dsc_compact_phases[] = {0, 2, 5};
static const uintptr_t dsc_prepared[DSC_DEMANDS] = {IVP_TARGET, DSC_DISJOINT, IVP_NEAR};
static const uint32_t dsc_windows[DSC_WINDOWS] = {DSC_EMPTY, WINDOW_V};

#define DSC_LIVE (*(struct dsc_live *)ACCU_SCRATCH(ivp_live))
#define DSC_PACKET (*(struct dsc_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(offsetof(struct dsc_live, follower_fill) == DSC_PREP_FOLLOWER &&
               offsetof(struct dsc_live, follower_tags) == DSC_FOLLOWER_TAGS &&
               offsetof(struct dsc_live, origin) == DSC_ORIGIN &&
               sizeof(struct dsc_live) <= ACCU_cop1_zero_live_BYTES &&
               sizeof(struct dsc_row) == 128 && offsetof(struct dsc_packet, rows) == 240 &&
               sizeof(struct dsc_packet) <= ACCU_probe_packet_BYTES,
               "Sequential crossing runner and packet layout");
_Static_assert((IVP_CODE & INDEX_MASK) + DSC_CODE_BYTES <= (IVP_TARGET & INDEX_MASK) &&
               IVP_CODE + DSC_CODE_BYTES <= IVP_LIVE &&
               (DSC_GATE_CODE & INDEX_MASK) >= (DSC_DISJOINT & INDEX_MASK) + DSC_LINE_BYTES &&
               (DSC_GATE_CODE & INDEX_MASK) + DSC_GATE_BYTES <= (DSC_PHASE_CODE & INDEX_MASK) &&
               (DSC_PHASE_CODE & INDEX_MASK) + DSC_PHASE_BYTES <= INDEX_MASK + 1 &&
               DSC_PHASE_CODE + DSC_PHASE_BYTES <= IVP_LIVE &&
               DSC_DISJOINT + DSC_LINE_BYTES <= ACCU_SCRATCH_BASE + ACCU_timed_scanout_OFFSET &&
               ((IVP_NEAR ^ IVP_TARGET) & INDEX_MASK) == 0 &&
               (DSC_DISJOINT & INDEX_MASK) == (IVP_TARGET & INDEX_MASK) + DSC_BODY_BYTES &&
               (IVP_TARGET & 0x7ff) + DSC_BODY_BYTES <= 0x800,
               "Same-page adjacent lines and separate disjoint index");

static void dsc_capture(struct accu_result *result)
{
    (void)result;
    DSC_PACKET.elapsed = TICKS_READ() - DSC_PACKET.elapsed;
    accu_probe_capture(DSC_ID, &DSC_PACKET,
                       offsetof(struct dsc_packet, rows) + DSC_PACKET.complete * sizeof(struct dsc_row));
}

static unsigned dsc_sample_flags(const struct sample *s, uint32_t origin, unsigned phase,
                                 unsigned max_gap, uint32_t *cycles)
{
    unsigned flags = 0;
    const uint32_t half = s->prime_stamp[1] - s->prime_stamp[0] - 1;
    if (!accu_count_phase_cycles(s->stamp, cycles) || half > 1 ||
        s->prime_stamp[2] - s->prime_stamp[0] != 4 ||
        2 * ((s->prime_stamp[2] - origin) % 3) + half != phase ||
        s->prime_return - s->prime_stamp[2] > 128 ||
        s->stamp[2] - s->prime_return > max_gap)
        flags |= BAD_PHASE;

    if (s->beam[0] < IVP_FIRST_LINE || s->beam[0] > IVP_LAST_LINE || s->beam[0] != s->beam[1] ||
        s->edge[1] - s->edge[0] > 128 ||
        s->prime_stamp[2] - s->edge[1] < IVP_AGE || s->prime_stamp[2] - s->edge[0] > IVP_AGE + 192)
        flags |= BAD_BEAM;
    if (!(s->ri[0] & RI_ENABLE) || ((s->ri[0] ^ s->ri[1]) & ~RI_BANK))
        flags |= BAD_DEVICE;
    return flags;
}

static unsigned dsc_inspect(struct dsc_row *r)
{
    const struct sample *s = &r->sample;
    const uint32_t follower_tag = tag((r->follower == DSC_WARM ? IVP_TARGET : IVP_NEAR) + DSC_LINE_BYTES);
    const uint32_t target_follower = tag(IVP_TARGET + DSC_LINE_BYTES);
    const uint32_t post_follower = r->entry ? target_follower : follower_tag;
    unsigned flags = 0;
    if ((r->demand == DSC_INVALID ? (s->tags[0] & 0xc0) != 0 :
         (s->tags[0] & 0xffffffc0u) != tag(dsc_prepared[r->demand])) ||
        (s->tags[1] & 0xffffffc0u) != tag(IVP_TARGET) ||
        (r->follower_tags[0] & 0xffffffc0u) != follower_tag ||
        (r->follower_tags[1] & 0xffffffc0u) != post_follower)
        flags |= BAD_TAG;

    if (s->marker != 0x2d03u + dsc_offsets[r->entry] || s->prime_data != SEED)
        flags |= BAD_RESULT;
    return flags | dsc_sample_flags(s, DSC_PACKET.phase_origin, r->phase,
                                    DSC_PACKET.full ? 64 : 16, &r->cycles);
}

static bool dsc_video_ok(const struct video *v, unsigned window, uint32_t origin)
{
    struct video common = *v;
    common.v_start = WINDOW_V;
    return v->v_start == dsc_windows[window] && video_ok(&common, origin);
}

static bool dsc_select_window(unsigned *active, unsigned window)
{
    /* The initial window and adjacent cohorts can share settled VI
       state. Use the full empty-field transition for real changes. */
    if (window == *active)
        return true;
    if (!accu_vi_start_scanout(VISIBLE, 0, dsc_windows[window]))
        return false;
    *active = window;
    return true;
}

static unsigned dsc_phase_count(bool full, unsigned window, unsigned prime)
{
    /* The same-page prime in an empty window has distinct return
       apertures for warm and conflicting follower setup. Cover all six
       prime openings there so either return class can supply a common
       demand phase regardless of the inherited Count and RI alignment. */
    return full || (dsc_windows[window] == DSC_EMPTY && prime == 0) ? PHASES :
           sizeof dsc_compact_phases / sizeof *dsc_compact_phases;
}

static unsigned dsc_fetch_phase_at(const struct sample *s, uint32_t origin)
{
    return 2 * ((s->stamp[2] - origin) % 3) + s->stamp[1] - s->stamp[0] - 1;
}

static unsigned dsc_fetch_phase(const struct sample *s)
{
    return dsc_fetch_phase_at(s, DSC_PACKET.phase_origin);
}

static bool dsc_body(unsigned visit, unsigned window, unsigned entry, bool full)
{
    const uint32_t *image = dsc_images[entry];
    accu_install_code((void *)IVP_TARGET, image, DSC_BODY_BYTES);
    accu_install_code((void *)IVP_NEAR, image, DSC_BODY_BYTES);
    for (unsigned slot = 0; slot < PRIMES; ++slot) {
        const unsigned prime = visit ? PRIMES - 1 - slot : slot;
        const unsigned phase_count = dsc_phase_count(full, window, prime);
        const unsigned cells = phase_count * DSC_CELLS;

        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = visit ? cells - 1 - i : i;
            struct dsc_row *r = &DSC_PACKET.rows[DSC_PACKET.complete];
            r->visit = visit;
            r->window = window;
            r->entry = entry;
            r->prime = prime;
            const unsigned phase = cell / DSC_CELLS % phase_count;
            r->phase = phase_count == PHASES ? phase : dsc_compact_phases[phase];
            r->demand = cell % DSC_CELLS / DSC_FOLLOWERS;
            r->follower = cell % DSC_FOLLOWERS;
            r->cycles = 0;
            DSC_LIVE.ivp.sample.prime_addr = (uintptr_t)UncachedAddr((void *)prime_addresses[r->prime]);
            DSC_LIVE.follower_fill = (r->follower == DSC_WARM ? IVP_TARGET : IVP_NEAR) + DSC_LINE_BYTES;
            typedef unsigned (*runner)(uintptr_t, uintptr_t, struct dsc_live *, unsigned);
            if (((runner)(uintptr_t)DSC_PACKET.runner)(IVP_TARGET + dsc_offsets[entry], dsc_prepared[r->demand],
                                                       &DSC_LIVE, r->phase)) {
                DSC_PACKET.flags |= BAD_BEAM;
                return false;
            }
            r->sample = DSC_LIVE.ivp.sample;
            r->follower_tags[0] = DSC_LIVE.follower_tags[0];
            r->follower_tags[1] = DSC_LIVE.follower_tags[1];
            r->flags = dsc_inspect(r);
            if (full && !r->flags && dsc_fetch_phase(&r->sample) != r->phase)
                r->flags |= BAD_PHASE;
            DSC_PACKET.flags |= r->flags;
            ++DSC_PACKET.complete;
        }
    }

    if (!image_intact(IVP_TARGET, image, DSC_BODY_BYTES) || !image_intact(IVP_NEAR, image, DSC_BODY_BYTES))
        DSC_PACKET.flags |= BAD_CODE;
    return true;
}

struct dsc_aperture { uint32_t phase, lo, hi; };

static struct dsc_aperture dsc_opening(const struct dsc_row *r)
{
    const struct sample *s = &r->sample;
    return (struct dsc_aperture){
        dsc_fetch_phase(s),
        s->stamp[2] - s->edge[1], s->stamp[2] - s->edge[0],
    };
}

static bool dsc_intersect(struct dsc_aperture *a, struct dsc_aperture b)
{
    if (a->phase != b.phase || a->lo > b.hi || b.lo > a->hi)
        return false;
    if (a->lo < b.lo)
        a->lo = b.lo;
    if (a->hi > b.hi)
        a->hi = b.hi;
    return true;
}

struct dsc_difference { int cycles; struct dsc_aperture aperture; };

/* Use the following instruction stream to locate delayed refill work. A crossing
 * can affect a later sample even when the first demand returns on time. */
static unsigned dsc_follower_deltas(const struct dsc_row *const states[DSC_FOLLOWERS][PHASES],
                                    unsigned phases, struct dsc_difference deltas[PHASES * PHASES])
{
    unsigned count = 0;
    for (unsigned a = 0; a < phases; ++a) {
        const struct dsc_row *warm = states[DSC_WARM][a];
        for (unsigned b = 0; b < phases; ++b) {
            const struct dsc_row *cold = states[DSC_COLD][b];
            struct dsc_aperture aperture = dsc_opening(warm);
            if (dsc_intersect(&aperture, dsc_opening(cold)))
                deltas[count++] = (struct dsc_difference){(int)cold->cycles - (int)warm->cycles, aperture};
        }
    }
    return count;
}

static unsigned dsc_fill(unsigned phase, bool other_page)
{
    return other_page ? 50 + (phase % 3 != 0) : 43 + (phase % 3 == 2);
}

static void dsc_absolute(struct accu_result *result, const struct dsc_row *r)
{
    /* Full-line restart fixes the nine-cycle resident scaffold. The
       independently captured SC64 response costs supply the RDRAM part
       left open by VR4300 User's Manual Table 11-2. */
    const bool sequential = r->entry && r->follower == DSC_COLD;
    const bool demand = r->demand != DSC_HIT;
    if (DSC_PACKET.full) {
        const unsigned opening = dsc_fetch_phase(&r->sample);
        /* JALR and its slot place the demand four clocks after
           the opening stamp. The follower is one or two words later. */
        const unsigned first = demand ? dsc_fill(opening + 4, r->prime) : 0;
        const unsigned follower_at = r->entry == 1 ? 6 : 5;
        const unsigned follower = sequential ? dsc_fill(opening + follower_at + first, r->prime && !demand) : 0;
        const unsigned expected = 9 + first + follower;
        accu_timing_check(result, r->cycles, expected, expected);
        return;
    }
    const int first = r->prime ? 50 : 43;
    int low = 9, high = 9;

    if (demand) {
        low += first;
        high += first + r->prime;
    }
    if (sequential) {
        if (demand) {
            low += 43;
            high += 43 + (r->entry == 2);
        } else {
            low += first + (r->prime && r->entry == 2);
            high += first + 1;
        }
    }

    accu_timing_check(result, r->cycles, low, high);
}

static bool dsc_score_group(struct accu_result *result, const struct dsc_row *group, unsigned phases)
{
    const struct dsc_row *states[DSC_DEMANDS][DSC_FOLLOWERS][PHASES];
    unsigned used[DSC_DEMANDS][DSC_FOLLOWERS] = {0};
    for (unsigned i = 0; i < phases * DSC_CELLS; ++i) {
        const struct dsc_row *r = &group[i];
        states[r->demand][r->follower][used[r->demand][r->follower]++] = r;
        dsc_absolute(result, r);
    }

    struct dsc_difference resident[PHASES * PHASES], missed[PHASES * PHASES];
    const unsigned hits = dsc_follower_deltas(states[DSC_HIT], phases, resident);
    int lo = 0, hi = 0;
    if (group->entry) {
        lo = group->prime ? -8 : -1;
        hi = group->prime ? -7 : (group->entry == 2);
    }
    bool complete = true;
    for (unsigned d = DSC_INVALID; d < DSC_DEMANDS; ++d) {
        const unsigned misses = dsc_follower_deltas(states[d], phases, missed);

        bool matched = false;
        for (unsigned a = 0; a < hits; ++a)
            for (unsigned b = 0; b < misses; ++b) {
                struct dsc_aperture aperture = resident[a].aperture;
                if (dsc_intersect(&aperture, missed[b].aperture)) {
                    matched = true;
                    accu_timing_check(result, missed[b].cycles - resident[a].cycles, lo, hi);
                }
            }
        complete &= matched;
    }
    return complete;
}

static void dsc_score(struct accu_result *result, struct dsc_packet *p)
{
    for (unsigned i = 0; i < p->complete;) {
        const struct dsc_row *group = &p->rows[i];
        const unsigned phases = dsc_phase_count(p->full, group->window, group->prime);
        if (!dsc_score_group(result, group, phases))
            p->flags |= BAD_PHASE;
        i += phases * DSC_CELLS;
    }

    if (p->flags)
        accu_exact(result, p->flags, 0);
}

#include "icache_refill_boundary.inc"

static void dsc_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t profile = accu_test_argument();
    if (profile == IBW_SCOPE) {
        ibw_run(result, true);
        return;
    }
    if (profile == SDO_SCOPE || profile == SDO_RELOCATED) {
        sdo_run(result, profile == SDO_RELOCATED);
        return;
    }

    const uint32_t start = TICKS_READ();
    const bool full = profile == DSC_FULL;
    const uint32_t *const worker = full ? dsc_phase_image : dsc_image;
    const unsigned worker_bytes = full ? DSC_PHASE_BYTES : DSC_CODE_BYTES;
    struct dsc_packet *p = &DSC_PACKET;
    memset(p, 0, offsetof(struct dsc_packet, rows));
    p->magic = DSC_MAGIC;
    p->version = 4;
    p->stride = sizeof(struct dsc_row);
    p->elapsed = start;
    p->runner = full ? DSC_PHASE_CODE : IVP_CODE;
    void *const runner = (void *)(uintptr_t)p->runner;
    p->offer = p->runner + (uintptr_t)(full ? dsc_phase_offer : dsc_offer) - (uintptr_t)worker;
    p->close = p->runner + (uintptr_t)(full ? dsc_phase_return : dsc_return) - (uintptr_t)worker;
    p->target = IVP_TARGET;
    p->conflict = IVP_NEAR;
    p->disjoint = DSC_DISJOINT;
    p->full = full;

    memcpy(p->windows, dsc_windows, sizeof p->windows);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(dsc_capture);
    if (full && !accu_rdp_entry_phase(&p->phase_origin)) {
        p->flags = BAD_PHASE;
        goto finish;
    }
    DSC_LIVE.origin = p->phase_origin;

    const uint32_t origin = PhysicalAddr(ACCU_SCRATCH(timed_scanout));
    if (!prepare_video(origin, DSC_EMPTY)) {
        p->flags = BAD_DEVICE;
        goto finish;
    }
    accu_install_code(runner, worker, worker_bytes);
    if (full)
        accu_install_code((void *)DSC_GATE_CODE, dsc_gate_image, DSC_GATE_BYTES);
    accu_install_code((void *)DSC_DISJOINT, dsc_low, DSC_LINE_BYTES);

    for (unsigned i = 0; i < PRIMES; ++i)
        set_prime(prime_addresses[i]);

    unsigned active_window = 0;
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned w = 0; w < DSC_WINDOWS; ++w) {
            const unsigned window = visit ? DSC_WINDOWS - 1 - w : w;
            if (!dsc_select_window(&active_window, window)) {
                p->flags |= BAD_DEVICE;
                goto finish;
            }
            snapshot(&p->video[visit][window]);
            if (!dsc_video_ok(&p->video[visit][window], window, origin)) {
                p->flags |= BAD_DEVICE;
                goto finish;
            }
            for (unsigned e = 0; e < DSC_ENTRIES; ++e) {
                const unsigned entry = visit ? DSC_ENTRIES - 1 - e : e;
                if (!dsc_body(visit, window, entry, full))
                    goto finish;
            }
            struct video after;
            snapshot(&after);
            if (!dsc_video_ok(&after, window, origin))
                p->flags |= BAD_DEVICE;
        }
    }

    if (!image_intact(p->runner, worker, worker_bytes) || !image_intact(DSC_DISJOINT, dsc_low, DSC_LINE_BYTES))
        p->flags |= BAD_CODE;
    if (full && !image_intact(DSC_GATE_CODE, dsc_gate_image, DSC_GATE_BYTES))
        p->flags |= BAD_CODE;
    for (unsigned i = 0; i < PRIMES; ++i)
        if (!prime_intact(prime_addresses[i]))
            p->flags |= BAD_CODE;
finish:
    accu_exact(result, p->flags, 0);

    if (!p->flags)
        dsc_score(result, p);
}

static const struct accu_parameter_range dsc_ranges[] = {
    {DSC_FULL, DSC_FULL, 1, "Sweep all six issue phases"},
    {SDO_SCOPE, SDO_SCOPE, 1, "Stopped-VI dirty stores before a sequential refill"},
    {SDO_RELOCATED, SDO_RELOCATED, 1, "Stopped-VI dirty stores with results in another bank"},
    {IBW_SCOPE, IBW_SCOPE, 1, "Count probes at the I-cache refill boundary"},
};
static const struct accu_parameters dsc_parameters = {
    .ranges = dsc_ranges, .range_count = sizeof dsc_ranges / sizeof *dsc_ranges,
};
const struct accu_test_meta accu_meta_2452 = {.parameters = &dsc_parameters};
