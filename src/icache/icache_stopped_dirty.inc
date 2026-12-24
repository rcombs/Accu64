#include "icache_stopped_dirty_layout.h"
#include "report.h"

enum { SDO_SCOPE = 2, SDO_RELOCATED = 3, SDO_PHASE_SCOPE = 5,
       SDO_RESULT_BANK = 0x420000, SDO_MAGIC = 0x53444f31, SDO_PHASE_VERSION = 2 };
enum { SDO_IDLE, SDO_HIT, SDO_LOCAL, SDO_OTHER, SDO_STATES };
enum { SDO_TIMING = 64, SDO_TREATMENTS = 8, SDO_GAPS = 4, SDO_LEADS = 2,
       SDO_COHORT = SDO_TREATMENTS * SDO_GAPS * SDO_STATES, SDO_COUNT = VISITS * SDO_LEADS * SDO_COHORT };
enum { SDO_PHASE_STATES = SDO_STATES - 1, SDO_DEVICE_ARMS = SDO_PHASE_STATES * 2 * 2,
       SDO_PHASE_COHORT = 2 * SDO_DEVICE_ARMS, SDO_PHASE_COUNT = VISITS * 2 * 6 * SDO_PHASE_COHORT };

struct sdo_plan {
    uint32_t victim, dirty, cold, prime, witness, lead, phase;
    uint32_t incoming, origin;
};
struct sdo_trace {
    uint32_t edge[2], ri[2], gate, prime[3], dpre, ipre, count[6];
    uint32_t head, near, use_close, row_close, alloc_close, value, row_value, alloc_value, marker;
    uint32_t ipost, dpost;
};
struct sdo_row {
    uint32_t visit, lead, phase, gap, state, cold;
    union { uint32_t prime, device; };
    uint32_t witness, flags, cycles, ri_after, errors;
    struct sdo_trace trace;
    uint32_t backing[3];
};
struct sdo_phase_meta {
    uint32_t origin, sibling;
};
struct sdo_packet {
    uint32_t magic, version, count, expected, stride, flags, elapsed;
    uint32_t code, body, follower, local, remote, incoming;
    uint32_t prime[4], witness[2], entry_ri, exit_ri;
    struct video saved, quiet, settled, restored;
    struct sdo_row rows[SDO_PHASE_COUNT];
    struct sdo_phase_meta phase;
};

enum {
    ACCU_sdo_code_OFFSET = SDO_CODE - ACCU_SCRATCH_BASE, ACCU_sdo_code_BYTES = SDO_CODE_BYTES,
    ACCU_sdo_body_OFFSET = SDO_BODY - ACCU_SCRATCH_BASE, ACCU_sdo_body_BYTES = SDO_BODY_BYTES,
};
ACCU_SCRATCH_CHECK(sdo_code, SDO_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(sdo_body, SDO_BODY_BYTES, 32);
ACCU_SCRATCH_BEFORE(sdo_body, sdo_code);

_Static_assert(offsetof(struct sdo_plan, incoming) == SDO_PLAN_INCOMING &&
               offsetof(struct sdo_plan, origin) == SDO_PLAN_ORIGIN &&
               sizeof(struct sdo_plan) == SDO_PLAN_ORIGIN + 4 &&
               sizeof(struct sdo_trace) == SDO_TRACE_BYTES &&
               offsetof(struct sdo_trace, count) == SDO_STAMPS &&
               offsetof(struct sdo_trace, alloc_close) == SDO_ALLOC_CLOSE &&
               sizeof(struct sdo_packet) <= ACCU_probe_packet_BYTES &&
               sizeof(struct sdo_row) == 168 && offsetof(struct sdo_packet, rows) == 260 &&
               (unsigned)SDO_COUNT <= (unsigned)SDO_PHASE_COUNT,
               "SDO1 sampler and raw packet");
_Static_assert((SDO_BODY & INDEX_MASK) + SDO_BODY_BYTES <= (SDO_CODE & INDEX_MASK) &&
               ((SDO_BODY ^ (SDO_BODY + SDO_BODY_BYTES - 1)) >> 11) == 0 &&
               ((SDO_VICTIM ^ IVP_TARGET) >> 20) == 0 &&
               ((SDO_VICTIM ^ IVP_TARGET) >> 11) != 0 &&
               ((SDO_VICTIM ^ SDO_REMOTE) >> 20) != 0 && ((SDO_REMOTE ^ SDO_INCOMING) >> 20) != 0 &&
               ((SDO_INCOMING ^ IVP_TARGET) >> 20) != 0 &&
               ((SDO_VICTIM ^ SDO_REMOTE) & 0x1fff) == 0 &&
               ((SDO_VICTIM ^ SDO_INCOMING) & 0x1fff) == 0 &&
               SDO_REMOTE + 32 < ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET,
               "SDO1 keeps the follower and D-cache index fixed across the three RDRAM banks");
_Static_assert((SDO_SIBLING & 0x1fff) == (SDO_INCOMING & 0x1fff) &&
               ((SDO_SIBLING ^ SDO_SEPARATE) & 0xfffff) == 0 &&
               (SDO_SIBLING >> 21) == (SDO_BODY >> 21) &&
               (SDO_SIBLING >> 20) != (SDO_BODY >> 20) &&
               (SDO_SEPARATE >> 21) != (SDO_BODY >> 21) &&
               (SDO_SEPARATE >> 21) != (SDO_REMOTE >> 21) &&
               SDO_SIBLING - 0x90 >= ACCU_ORIGINAL_OPAQUE_BASE &&
               SDO_SIBLING + 32 <= ACCU_ORIGINAL_OPAQUE_BASE + ACCU_ORIGINAL_OPAQUE_BYTES,
               "SDO1 moves the incoming line within reserved storage and preserves its D-cache index");

extern const uint32_t sdo_image[], sdo_end[], sdo_body[], sdo_store[];
extern const uint32_t sdo_phase_image[], sdo_phase_end[];
static const uint8_t sdo_gaps[SDO_GAPS] = {1, 2, 3, 65};
static volatile const uint32_t *const sdo_ri = (void *)0xa4700010u;
static struct sdo_packet *sdo_active;
_Static_assert(SDO_RESULT_BANK >= ACCU_EXPANSION_FIXTURE_BASE &&
               SDO_RESULT_BANK + sizeof(struct sdo_packet) < ACCU_EXPANSION_FIXTURE_END &&
               (SDO_RESULT_BANK >> 20) != ((ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET) & 0x7fffff) >> 20,
               "The relocated SDO1 packet occupies an independent fixture bank");

static volatile uint32_t *sdo_ram(uintptr_t a)
{
    return (void *)(a | 0x20000000u);
}

static uint32_t sdo_seed(uintptr_t a)
{
    return 0x93c4ed72u ^ ((uint32_t)a * 17u);
}

static uint32_t sdo_dtag(uintptr_t address)
{
    return ((address & 0x1ffff000u) >> 4) | 0xc0u;
}

static bool sdo_quiet(const struct video *v)
{
    return !v->control && !v->h_start && v->v_start == DSC_EMPTY &&
           v->h_sync == 3093 && v->v_sync == 525 && v->leap == 0x0c150c15 && !v->busy;
}

static void sdo_stage(const struct sdo_row *r, const uintptr_t lines[3])
{
    uint32_t image[SDO_BODY_BYTES / 4];
    memcpy(image, sdo_body, sizeof image);
    if (r->state != SDO_IDLE)
        image[SDO_COLD_OFF / 4 - r->gap] = sdo_store[0];
    accu_install_code((void *)SDO_BODY, image, sizeof image);
    for (unsigned i = 0; i < 3; ++i) {
        const uintptr_t line = lines[i];
        data_cache_hit_writeback_invalidate((void *)(line - 16), 48);
        for (int word = -4; word < 8; ++word)
            sdo_ram(line)[word] = sdo_seed(line + word * 4);
    }
}

static void sdo_measure(const struct sdo_packet *p, struct sdo_row *r)
{
    const bool phased = p->version == SDO_PHASE_VERSION;
    const uintptr_t incoming = phased && !r->device ? p->phase.sibling : p->incoming;
    const uintptr_t lines[] = {SDO_VICTIM, SDO_REMOTE, incoming};
    const uintptr_t victim = r->state == SDO_OTHER ? SDO_REMOTE : SDO_VICTIM;
    const bool dirty = r->state >= SDO_LOCAL;
    const uint32_t prime = p->prime[phased ? 0 : r->prime];
    const uint32_t witness = p->witness[r->witness];
    const uint32_t origin = phased ? p->phase.origin : 0;
    const struct sdo_plan plan = {victim, dirty, r->cold, prime | 0x20000000u, witness | 0x20000000u,
                                  r->lead, r->phase, incoming, origin};
    sdo_stage(r, lines);
    ((void (*)(struct sdo_trace *, const struct sdo_plan *))SDO_CODE)(&r->trace, &plan);
    r->ri_after = *sdo_ri;
    const struct sdo_trace *const t = &r->trace;
    const uint32_t age = t->count[2] - t->edge[1];
    const uint32_t half = t->count[1] - t->count[0] - 1;
    if (!accu_count_phase_cycles(t->count, &r->cycles) || half > 1 ||
        (2 * ((t->count[2] - origin) % 3) + half) % 6 != r->phase ||
        (t->ri[0] ^ t->ri[1]) != RI_BANK || !(t->ri[1] & RI_BANK) ||
        ((t->ri[1] ^ p->entry_ri) & ~RI_BANK) || ((t->ri[1] ^ r->ri_after) & ~RI_BANK) ||
        !(t->edge[1] - t->edge[0]) || t->edge[1] - t->edge[0] > 96 ||
        t->gate != t->edge[1] + r->lead || age < r->lead || age > r->lead + 64 ||
        t->head - t->count[2] > 12 || t->near - t->head > 160 ||
        t->use_close - t->count[3] > 96 || t->row_close - t->use_close > 128 ||
        t->alloc_close - t->row_close > 192 ||
        (phased && (t->alloc_close - t->edge[0] >= 1536 || ((r->ri_after ^ t->ri[1]) & RI_BANK))))
        r->flags |= BAD_PHASE;
    const uintptr_t follower = SDO_BODY + SDO_COLD_OFF;
    const uint32_t mask = 0xffffffc0u;
    if ((t->dpre & mask) != sdo_dtag(dirty ? victim : incoming) ||
        (t->dpost & mask) != sdo_dtag(victim) ||
        (r->cold ? (t->ipre & 0xc0) != 0 : (t->ipre & mask) != tag(follower)) ||
        (t->ipost & mask) != tag(follower))
        r->flags |= BAD_TAG;
    if (t->marker != SDO_MARK || t->prime[0] != sdo_seed(SDO_REMOTE_PRIME) ||
        t->prime[1] != sdo_seed(incoming - 0x80) || t->prime[2] != sdo_seed(prime) ||
        t->value != (r->state != SDO_IDLE ? SDO_STORE : sdo_seed(incoming)) ||
        t->alloc_value != (dirty ? SDO_DIRTY : sdo_seed(victim)) || t->row_value != sdo_seed(witness))
        r->flags |= BAD_RESULT;
    for (unsigned i = 0; i < 3; ++i) {
        const uintptr_t line = lines[i];
        r->backing[i] = sdo_ram(line)[0];
        for (int word = -4; word < 8; ++word) {
            uint32_t expected = sdo_seed(line + word * 4);
            if (!word && dirty && line == victim)
                expected = SDO_DIRTY;
            if (!word && r->state != SDO_IDLE && line == incoming)
                expected = SDO_STORE;
            r->errors += sdo_ram(line)[word] != expected;
        }
    }
    if (r->errors)
        r->flags |= BAD_RESULT;
}

static bool sdo_match(const struct sdo_row *a, const struct sdo_row *b)
{
    const struct sdo_trace *const x = &a->trace, *const y = &b->trace;
    return a->phase == b->phase && x->ri[1] == y->ri[1] &&
           x->count[2] - x->edge[1] <= y->count[2] - y->edge[0] &&
           y->count[2] - y->edge[1] <= x->count[2] - x->edge[0];
}

static int32_t sdo_row_count(const struct sdo_row *r)
{
    return (int32_t)(r->trace.row_close - r->trace.use_close);
}

static void sdo_count_timing(struct accu_result *result, int32_t count, int32_t low, int32_t high)
{
    /* Keep the verdict in CPU clocks, including Count-only brackets. */
    accu_timing_check(result, 2 * count, 2 * low, 2 * high);
}

static void sdo_score_witness(struct accu_result *result, const struct sdo_row *r)
{
    const int32_t observed = sdo_row_count(r);
    if (r->state != SDO_LOCAL || (r->cold && r->gap != 1)) {
        const unsigned open = r->cold ? 0 : r->prime;
        const bool hit = r->witness == open;
        sdo_count_timing(result, observed, hit ? 17 : 21, hit ? 19 : 23);
    } else if ((r->cold || !r->prime) && r->gap != 65) {
        /* A read of either page can still see the outgoing service. */
        sdo_count_timing(result, observed, r->witness ? 21 : 26, r->witness ? 24 : 29);
    } else {
        sdo_count_timing(result, observed, r->witness ? 17 : 22, r->witness ? 20 : 25);
    }
}

static void sdo_score(struct accu_result *result, struct sdo_packet *p)
{
    /* The manual specifies the ordered refill and writeback on the D
       miss. Page service and I-versus-D scheduling are hardware cuts
       calibrated with the ordinary refresh and parked VI controls. */
    static const uint8_t warm[SDO_GAPS] = {112, 113, 112, 113};
    static const uint8_t cold[2][SDO_GAPS][2] = {
        {{155, 163}, {188, 181}, {187, 179}, {167, 167}},
        {{155, 163}, {170, 178}, {169, 176}, {157, 164}},
    };
    for (unsigned i = 0; i < p->count; ++i) {
        const struct sdo_row *const r = &p->rows[i];
        const struct sdo_trace *const t = &r->trace;
        const unsigned gap = r->gap == 65 ? SDO_GAPS - 1 : r->gap - 1;
        int32_t nominal = r->cold ? (r->prime ? 125 : 118) : 75;
        if (r->state >= SDO_LOCAL)
            nominal = r->cold ? cold[r->state - SDO_LOCAL][gap][r->prime] : warm[gap];
        const int32_t rounding = r->cold || r->state >= SDO_LOCAL;
        accu_timing_check(result, r->cycles, nominal - rounding, nominal + rounding);
        const bool early_store = r->gap == 65 && r->state >= SDO_LOCAL;
        sdo_count_timing(result, t->near - t->head, early_store ? 50 : 32, early_store ? 52 : 32);
        sdo_count_timing(result, t->use_close - t->count[3], 5, 6);
        const bool warm_allocation = r->witness || r->state == SDO_OTHER;
        sdo_count_timing(result, t->alloc_close - t->row_close, warm_allocation ? 18 : 22,
                         warm_allocation ? 19 : 23);
        sdo_score_witness(result, r);
        if (r->state == SDO_LOCAL) {
            const struct sdo_row *const other = r + (r->visit ? -SDO_TREATMENTS : SDO_TREATMENTS);
            const int32_t expected = r->cold ? cold[0][gap][r->prime] - cold[1][gap][r->prime] : 0;
            if (sdo_match(r, other))
                accu_timing_check(result, (int32_t)r->cycles - (int32_t)other->cycles, expected - 1, expected + 1);
            else
                p->flags |= BAD_PHASE;
        }
        if (!r->witness) {
            const struct sdo_row *const victim = r + (r->visit ? -1 : 1);
            int32_t low = -5, high = -2;
            if (r->state == SDO_LOCAL && (!r->cold || r->gap == 1)) {
                low = 4;
                high = 7;
            } else if (!r->cold && r->prime) {
                low = 2;
                high = 5;
            }
            if (sdo_match(r, victim))
                sdo_count_timing(result, sdo_row_count(r) - sdo_row_count(victim), low, high);
            else
                p->flags |= BAD_PHASE;
        }
    }
}

static void sdo_score_phase_row(struct accu_result *result, const struct sdo_row *r)
{
    const bool hit = r->state == SDO_HIT;
    const bool local = r->state == SDO_LOCAL;
    const bool two = r->gap == 2;
    const unsigned residue = r->phase % 3;
    unsigned cycles = r->cold ? 118 + (residue == 2) : 75;
    if (!hit) {
        /* The same exact timing applies to both incoming-device
           placements. A local victim adds 18 clocks on the cold path. */
        if (r->cold)
            cycles = 186 + two + (residue != (two ? 1u : 2u)) - 18 * !local;
        else
            cycles = 112 + (residue == (two ? 0u : 1u));
    }
    accu_timing_check(result, r->cycles, cycles, cycles);

    /* Head and near are 3 and 67 clocks from the opening. The
       dependent read closes 11 clocks after the follower stamp.
       The reciprocal Count halves resolve the subsequent brackets
       at the same RCP phase before projection back to Count. */
    const unsigned use = cycles + 11;
    const unsigned witness_phase = (residue + use) % 3;
    const bool warm_dirty = !hit && !r->cold;
    unsigned row;
    if (r->witness)
        row = 43 + (warm_dirty && two ? witness_phase : (unsigned)(witness_phase == 0));
    else if (warm_dirty)
        row = 36 + two + 18 * local;
    else
        row = 36 - (witness_phase == 1);
    const unsigned alloc_phase = (witness_phase + row) % 3;
    const bool warm_allocation = r->witness || r->state == SDO_OTHER;
    const unsigned alloc = warm_allocation ? 37 + (alloc_phase == 0) : 45;

    const struct sdo_trace *const t = &r->trace;
    const uint32_t stamps[] = {t->head, t->near, t->count[3], t->use_close, t->row_close, t->alloc_close};
    const unsigned clocks[] = {3, 67, cycles, use, use + row, use + row + alloc};
    const unsigned half = r->phase & 1;
    for (unsigned i = 0; i < sizeof stamps / sizeof *stamps; ++i) {
        const unsigned expected = (clocks[i] + half) / 2;
        sdo_count_timing(result, stamps[i] - t->count[2], expected, expected);
    }
}

static void sdo_score_phase(struct accu_result *result, struct sdo_packet *p)
{
    for (unsigned base = 0; base < p->count; base += SDO_PHASE_COHORT) {
        uint32_t youngest = 0, oldest = UINT32_MAX;
        for (unsigned i = 0; i < SDO_PHASE_COHORT; ++i) {
            const struct sdo_trace *const t = &p->rows[base + i].trace;
            const uint32_t lo = t->count[2] - t->edge[1], hi = t->count[2] - t->edge[0];
            if (lo > youngest)
                youngest = lo;
            if (hi < oldest)
                oldest = hi;
            sdo_score_phase_row(result, &p->rows[base + i]);
        }
        if (youngest > oldest)
            p->flags |= BAD_PHASE;
    }
}

static void sdo_capture(struct accu_result *result)
{
    struct sdo_packet *const p = sdo_active;
    p->elapsed = TICKS_READ() - p->elapsed;
    snapshot(&p->restored);
    if (p->count != p->expected ||
        memcmp(&p->saved, &p->restored, offsetof(struct video, busy)) || p->restored.busy ||
        ((p->entry_ri ^ p->exit_ri) & ~RI_BANK))
        p->flags |= BAD_DEVICE;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags) {
            if (p->version == SDO_PHASE_VERSION)
                sdo_score_phase(result, p);
            else
                sdo_score(result, p);
            if (p->flags)
                accu_exact(result, p->flags, 0);
            else if (accu_has_timing(result) && accu_outside(result))
                p->flags |= SDO_TIMING;
        }
    }
    size_t bytes = offsetof(struct sdo_packet, rows) + p->count * sizeof(struct sdo_row);
    if (p->version == SDO_PHASE_VERSION) {
        if (p->count < SDO_PHASE_COUNT)
            memcpy((uint8_t *)p + bytes, &p->phase, sizeof p->phase);
        bytes += sizeof p->phase;
    }
    accu_probe_capture(DSC_ID, p, bytes);
}

static void sdo_run(struct accu_result *result, unsigned profile)
{
    const bool phased = profile == SDO_PHASE_SCOPE;
    const uintptr_t incoming = phased ? SDO_SEPARATE : SDO_INCOMING;
    if (!accu_expansion_workspace((incoming & 0x1fffffffu) - 0x90, 0xc0)) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    void *const backing = profile == SDO_RELOCATED ? accu_expansion_workspace(SDO_RESULT_BANK, sizeof(struct sdo_packet))
                                                   : ACCU_SCRATCH(probe_packet);
    if (!backing) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const uint32_t *const image = phased ? sdo_phase_image : sdo_image;
    const size_t bytes = (uintptr_t)(phased ? sdo_phase_end : sdo_end) - (uintptr_t)image;
    data_cache_hit_writeback_invalidate(backing, sizeof(struct sdo_packet));
    struct sdo_packet *const p = UncachedAddr(backing);
    sdo_active = p;
    *p = (struct sdo_packet){
        .magic = SDO_MAGIC, .version = phased ? SDO_PHASE_VERSION : 1, .stride = sizeof(struct sdo_row),
        .expected = phased ? SDO_PHASE_COUNT : SDO_COUNT, .elapsed = TICKS_READ(), .code = SDO_CODE, .body = SDO_BODY,
        .follower = SDO_BODY + SDO_COLD_OFF, .local = SDO_VICTIM, .remote = SDO_REMOTE, .incoming = incoming,
        .prime = {IVP_PAGE_PRIME, SDO_VICTIM_PRIME, SDO_REMOTE_PRIME, incoming - 0x80},
        .witness = {IVP_PAGE_PRIME, SDO_VICTIM_PRIME}, .entry_ri = *sdo_ri,
        .phase.sibling = SDO_SIBLING,
    };
    snapshot(&p->saved);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(sdo_capture);
    if (p->saved.busy || bytes > SDO_CODE_BYTES ||
        !(p->entry_ri & RI_ENABLE) || !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_DEVICE;
        return;
    }
    snapshot(&p->quiet);
    if (!sdo_quiet(&p->quiet)) {
        p->flags = BAD_DEVICE;
        return;
    }
    /* Sample the DPC before installing and warming the timed fixture. */
    if (phased && !accu_rdp_entry_phase(&p->phase.origin)) {
        p->flags = BAD_PHASE;
        return;
    }
    accu_install_code((void *)SDO_CODE, image, bytes);
    for (unsigned i = 0; i < sizeof p->prime / sizeof *p->prime; ++i) {
        const uintptr_t addr = p->prime[i];
        data_cache_hit_writeback_invalidate((void *)addr, 16);
        *sdo_ram(addr) = sdo_seed(addr);
    }
    if (phased) {
        data_cache_hit_writeback_invalidate((void *)(SDO_SIBLING - 0x80), 16);
        *sdo_ram(SDO_SIBLING - 0x80) = sdo_seed(SDO_SIBLING - 0x80);
    }
    const unsigned cells = p->expected / VISITS;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned slot = 0; slot < cells; ++slot) {
            const unsigned cell = visit ? cells - 1 - slot : slot;
            const unsigned age = cell / SDO_COHORT;
            struct sdo_row *const r = &p->rows[p->count++];
            if (phased) {
                *r = (struct sdo_row){.visit = visit, .lead = 384, .phase = cell / SDO_PHASE_COHORT % 6,
                    .gap = 2 + cell / (6 * SDO_PHASE_COHORT),
                    .state = SDO_HIT + cell / 4 % SDO_PHASE_STATES, .cold = cell / 2 % 2,
                    .device = cell / SDO_DEVICE_ARMS % 2, .witness = cell % 2};
            } else {
                *r = (struct sdo_row){.visit = visit, .lead = age ? 1024 : 384, .phase = age ? 3 : 0,
                    .gap = sdo_gaps[cell / (SDO_TREATMENTS * SDO_STATES) % SDO_GAPS],
                    .state = cell / SDO_TREATMENTS % SDO_STATES, .cold = cell / 4 % 2,
                    .prime = cell / 2 % 2, .witness = cell % 2};
            }
            sdo_measure(p, r);
            p->flags |= r->flags;
        }
    p->exit_ri = *sdo_ri;
    snapshot(&p->settled);
    if (!sdo_quiet(&p->settled))
        p->flags |= BAD_DEVICE;
    accu_exact(result, p->flags, 0);
}
