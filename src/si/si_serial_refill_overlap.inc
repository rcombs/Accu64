/* Reuse the SSF1 idle body to measure whether an adjacent load-use
   interlock delays the second miss while a dirty victim is draining.
   VR4300 UM §§4.6.5 and 4.9 predict one exposed clock at the first
   cut and permit independent execution during buffered writeback. */

enum {
    SFO_MAGIC = 0x53464f31, /* SFO1 */
    SFO_FORWARD = 1, SFO_REVERSE, SFO_COMPACT,
    SFO_SHAPES = 3, SFO_PHASES = 6, SFO_CONSUMERS = 2,
    SFO_HOT_FIRST = 2, SFO_INDEPENDENT = 1,
};
enum {
    SFO_VICTIM, SFO_WARM_END, SFO_CONSUMER, SFO_RESUME,
    SFO_HOT_LOAD, SFO_WARM_LIMIT, SFO_ALT_OR,
};
enum {
    SFO_SWEEP_GAPS = 13, SFO_COMPACT_GAPS = 4,
    SFO_ROWS = SFO_SHAPES * SFO_PHASES * SFO_CONSUMERS * (1 + SFO_SWEEP_GAPS),
};
static const uint8_t sfo_gaps[][SFO_SWEEP_GAPS] = {
    {0, 16, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 32},
    {0, 22, 23, 32},
};

struct sfo_row {
    struct ssf_row base;
    uint32_t gap, second_backing, cached_first;
};
struct sfo_packet {
    uint32_t magic, version, profile, expected, count, flags, origin, stride;
    uint32_t code, first_pc, second_pc, target, victim, prime, elapsed, initial_status;
    struct sfo_row rows[SFO_ROWS];
};

enum { SFO_COMPACT_OFFSET = (sizeof(struct ssf_packet) + 15u) & ~15u };
_Static_assert(sizeof(struct sfo_row) == 172 && offsetof(struct sfo_packet, rows) == 64 &&
               SFO_COMPACT_OFFSET + sizeof(struct sfo_packet) <= ACCU_probe_packet_BYTES,
               "SFO1 packet layout and scratch capacity");

extern const uint32_t ssf_overlap_end[], ssf_overlap_slots[];

static void sfo_measure(volatile struct sfo_row *row, uint32_t original, uint32_t error)
{
    volatile struct ssf_row *const r = &row->base;
    volatile struct ssf_sample *const s = &r->sample;
    const bool hot = r->shape == SFO_HOT_FIRST;
    const uint32_t *const slot = ssf_overlap_slots;
    const unsigned branch = ssf_sites[SSF_FIRST_BRANCH];

    s->setup = hot ? SSF_HOT : r->shape == SSF_DIRTY_CROSS ? SSF_DIRTY : 0;
    s->prime = 0x20000000u | SSF_ALTERNATE;
    s->port = (uintptr_t)pif_ram;
    s->payload = SSF_WORD_A;
    s->dirty_word = SSF_NEW;
    ssf_seed();
    ssf_patch(slot[SFO_VICTIM], hot ? slot[SFO_HOT_LOAD] : ssf_image[slot[SFO_VICTIM] / 4]);
    const unsigned consumer = slot[SFO_CONSUMER];
    ssf_patch(consumer, r->arm == SFO_INDEPENDENT ? slot[SFO_ALT_OR] : ssf_image[consumer / 4]);
    const unsigned gap = row->gap;
    uint32_t jump = ssf_image[branch / 4];
    if (r->cut == SSF_FIRST)
        jump = ssf_branch(branch, ssf_sites[SSF_CLOSE_SITE]);
    else if (gap)
        jump = ssf_branch(branch, slot[SFO_RESUME] - 4 * (gap - 2));
    ssf_patch(branch, jump);

    /* The original offer and status slots are NOPs. The sampler has
       no memory access between the uncached row prime and either cut,
       except for the two LWs being measured. */
    fence();
    ((ssf_worker *)ACCU_SCRATCH(ssf_code))(s, r->phase);
    volatile const uint32_t *const victim = UncachedAddr((void *)SSF_VICTIM);
    r->backing = victim[0];
    row->second_backing = victim[4];
    r->pif_word = pif_ram[0];
    r->settled = si[SI_STATUS];
    ssf_inspect(r, SSF_IDLE, error);
    if (row->second_backing != ~SSF_OLD || r->pif_word != original)
        r->flags |= SSF_BAD_WORDS;
    if ((r->settled & (SI_BUSY | SI_ERROR | SI_INTERRUPT)) != error || (*mi_irq & MI_SI))
        r->flags |= SSF_BAD_SETTLE;

    /* The independent OR overwrites the LW's destination. Check the
       filled line afterward, once the sampler has saved both tags. */
    row->cached_first = *(volatile const uint32_t *)SSF_TARGET;
    if (row->cached_first != SSF_WORD_A)
        r->flags |= SSF_BAD_WORDS;
}

static unsigned sfo_first(unsigned shape, unsigned phase, unsigned arm)
{
    const unsigned dependent = shape == SFO_HOT_FIRST ? 10 : phase % 3 ? 51 : 50;
    return dependent - arm;
}

static unsigned sfo_total(unsigned shape, unsigned phase, unsigned arm, unsigned gap)
{
    /* The quiet return service repeats every three CPU clocks. Shifting
       the successor one clock earlier moves its phase with it. The dirty
       total also has a floor while the outgoing victim blocks the refill. */
    static const struct {
        uint8_t edge_phase[3], service;
        int8_t adjustment;
    } demands[SFO_SHAPES] = {
        {{0, 1, 0}, 49, -1}, {{2, 0, 2}, 38, 1}, {{1, 0, 2}, 46, -1},
    };
    const unsigned residue = phase % 3;
    const bool edge = (gap + 3 - arm) % 3 == demands[shape].edge_phase[residue];
    const unsigned total = sfo_first(shape, phase, arm) + gap + demands[shape].service +
                           (edge ? demands[shape].adjustment : 0);
    const unsigned drain_floor = 121 + (residue == 2);
    return shape == SSF_DIRTY_CROSS && total < drain_floor ? drain_floor : total;
}

static void sfo_score(struct accu_result *result, volatile struct sfo_packet *p,
                      unsigned cuts)
{
    const unsigned cohort_size = SFO_CONSUMERS * cuts;
    if (p->count != p->expected)
        p->flags |= SSF_BAD_SETUP;
    if (p->flags) {
        accu_exact(result, p->flags, 0);
        return;
    }
    for (unsigned i = 0; i < p->count; i += cohort_size) {
        const volatile struct sfo_row *const group = &p->rows[i];
        uint32_t lo = 0, hi = UINT32_MAX;
        for (unsigned j = 0; j < cohort_size; ++j) {
            const volatile struct ssf_sample *const s = &group[j].base.sample;
            const uint32_t young = s->stamps[2] - s->edge[1];
            const uint32_t old = s->stamps[2] - s->edge[0];
            if (young > lo)
                lo = young;
            if (old < hi)
                hi = old;
        }
        if (lo > hi)
            p->flags |= SSF_BAD_MATCH;
        const bool reverse = p->profile == SFO_REVERSE;
        const volatile struct sfo_row *const first = group + (reverse ? cohort_size - 1 : 0);
        const int step = reverse ? -1 : 1;
        const volatile struct sfo_row *const independent = first + step * (int)cuts;
        const unsigned shape = first->base.shape, phase = first->base.phase;
        const int32_t first_dependent = first->base.clocks, first_independent = independent->base.clocks;
        const int32_t first_a = sfo_first(shape, phase, 0), first_b = sfo_first(shape, phase, 1);
        accu_timing_check(result, first_dependent, first_a, first_a);
        accu_timing_check(result, first_independent, first_b, first_b);
        accu_timing_check(result, first_dependent - first_independent, 1, 1);
        for (unsigned cut = 1; cut < cuts; ++cut) {
            const int offset = step * (int)cut;
            const uint32_t gap = first[offset].gap;
            const int32_t a = sfo_total(shape, phase, 0, gap), b = sfo_total(shape, phase, 1, gap);
            const int32_t dependent_clocks = first[offset].base.clocks;
            const int32_t independent_clocks = independent[offset].base.clocks;
            accu_timing_check(result, dependent_clocks - first_dependent, a - first_a, a - first_a);
            accu_timing_check(result, independent_clocks - first_independent, b - first_b, b - first_b);
            accu_timing_check(result, dependent_clocks - independent_clocks, a - b, a - b);
        }
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static void sfo_run(struct accu_result *result, volatile struct sfo_packet *p,
                    unsigned profile, uint32_t origin, uint32_t original,
                    uint32_t status)
{
    const uint32_t start = count_now();
    const bool compact = profile == SFO_COMPACT;
    const uint8_t *const gaps = sfo_gaps[compact];
    const unsigned gap_count = compact ? SFO_COMPACT_GAPS : SFO_SWEEP_GAPS;
    const unsigned phases = compact ? SFO_PHASES / 2 : SFO_PHASES;
    const unsigned cuts = 1 + gap_count;
    const unsigned visits = SFO_SHAPES * phases * SFO_CONSUMERS * cuts;
    p->magic = SFO_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->expected = visits;
    p->count = 0;
    p->flags = 0;
    p->origin = origin;
    p->stride = sizeof *p->rows;
    p->code = SSF_CODE;
    p->first_pc = SSF_CODE + ssf_sites[SSF_FIRST_SITE];
    p->second_pc = SSF_CODE + ssf_sites[SSF_SECOND_SITE];
    p->target = SSF_TARGET;
    p->victim = SSF_VICTIM;
    p->prime = SSF_ALTERNATE;
    p->elapsed = 0;
    p->initial_status = status;
    if (ssf_overlap_end - ssf_image != SSF_OVERLAP_CODE_BYTES / 4) {
        p->flags = SSF_BAD_SETUP;
        accu_exact(result, p->flags, 0);
        return;
    }
    accu_install_code(ACCU_SCRATCH(ssf_code), ssf_image, SSF_OVERLAP_CODE_BYTES);
    ssf_patch(ssf_sites[SSF_OFFER_SITE], 0);
    ssf_patch(ssf_overlap_slots[SFO_WARM_END], ssf_overlap_slots[SFO_WARM_LIMIT]);
    const bool reverse = profile == SFO_REVERSE;
    for (unsigned i = 0; i < visits; ++i) {
        const unsigned cell = reverse ? visits - i - 1 : i;
        const unsigned cut = cell % cuts;
        const unsigned arm = cell / cuts % SFO_CONSUMERS;
        const unsigned group = cell / (cuts * SFO_CONSUMERS);
        volatile struct sfo_row *const r = &p->rows[i];
        *r = (struct sfo_row){
            .base = {.order = reverse, .phase = group % phases,
                     .shape = group / phases, .arm = arm,
                     .cut = cut ? SSF_PAIR : SSF_FIRST, .sample.origin = origin},
            .gap = cut ? gaps[cut - 1] : 0,
        };
        sfo_measure(r, original, status & SI_ERROR);
        p->flags |= r->base.flags;
        ++p->count;
    }
    p->elapsed = count_now() - start;
    sfo_score(result, p, cuts);
}

static void sfo_capture(struct accu_result *result)
{
    (void)result;
    const struct sfo_packet *const p = (const struct sfo_packet *)ACCU_SCRATCH(probe_packet);
    accu_probe_capture(SSF_ID, p, offsetof(struct sfo_packet, rows) + p->count * sizeof *p->rows);
}

static const struct accu_parameter_range sfo_ranges[] = {
    {SFO_FORWARD, SFO_COMPACT, 1, "Idle refill dependency timing"},
};
static const struct accu_parameters sfo_parameters = {
    .ranges = sfo_ranges, .range_count = sizeof sfo_ranges / sizeof *sfo_ranges,
};
const struct accu_test_meta accu_meta_2871 = {.parameters = &sfo_parameters};
