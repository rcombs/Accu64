#include "si_bank_layout.h"

#define SBA_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.15.si_bank_aperture")))
#define SBA_DATA __attribute__((section(".rodata.accu64.after_scopes.final.15.si_bank_aperture")))

enum {
    SBA_ID = 2517, SBA_MAGIC = 0x53424131, /* SBA1 */
    SBA_PLACES = 3, SBA_ORDERS = 2, SBA_PHASES = 8, SBA_COMPACT_PHASES = 4,
    SBA_MARKS = 2, SBA_TAPS = 5, SBA_INTERIOR = 3, SBA_WINDOWS = SBA_MARKS * SBA_TAPS + SBA_INTERIOR + 2,
    SBA_ROWS = SBA_PLACES * SBA_ORDERS * (SBA_PHASES + SBA_WINDOWS) * 2,
    SBA_WATCHES = SBA_PLACES * SBA_ORDERS * 3, SBA_SAMPLES = 32,
    SBA_RING_NODES = 64, SBA_RING_STRIDE = 16, SBA_GUARDS = 4,
    SBA_SAME_PAGE = 0x206480, SBA_NEAR_PAGE = 0x246480, SBA_OTHER_REGION = 0x3b6480,
    SBA_CODE_ADDR = 0x801c8000, SBA_REFRESH = 1 << 17, SBA_REFRESH_BANK = 1 << 16,
    SBA_SETUP_ERROR = 1, SBA_PHASE_ERROR = 2, SBA_RING_ERROR = 4, SBA_PAYLOAD_ERROR = 8,
    SBA_GUARD_ERROR = 16, SBA_TERMINAL_ERROR = 32, SBA_WATCH_ERROR = 64,
};

struct sba_cut {
    uint32_t ring, phase, age, kind, offer_lo, offer_hi, open, close, final, ri;
};
struct sba_row {
    uint32_t order, place, index, active, flags;
    struct sba_cut cut;
    struct si_bus_sample final, ack;
};
struct sba_watch {
    uint32_t order, place, kind, flags, count;
    struct sba_cut cut;
    uint32_t old_lo, new_lo, new_hi, old_hi, word0, word1;
    struct si_bus_sample state[SBA_SAMPLES], final, ack;
};
struct sba_report {
    uint32_t magic, version, argument, count, watches, flags, stride, watch_stride;
    uint32_t ring, destinations[SBA_PLACES], code, offer_pc, full_pc, short_pc;
    uint32_t vi_control, h_start, v_start, ri_start, ri_end, initial_status;
    struct sba_watch watch[SBA_WATCHES];
    struct sba_row row[SBA_ROWS];
};
_Static_assert(sizeof(struct sba_cut) == SBA_CUT_BYTES && offsetof(struct sba_cut, ri) == SBA_RI &&
               sizeof(struct sba_row) == 100 && sizeof(struct sba_watch) == 764 &&
               offsetof(struct sba_report, row) == 88 + SBA_WATCHES * 764 &&
               sizeof(struct sba_report) <= ACCU_probe_packet_BYTES, "SI bank packet and sampler ABI");
_Static_assert((SBA_CODE_ADDR & 31) == 0 && SBA_CODE_ADDR >= ACCU_SCRATCH_BASE &&
               SBA_CODE_ADDR + SBA_CODE_BYTES <= ACCU_SCRATCH_BASE + ACCU_memory_pool_OFFSET &&
               ACCU_SCRATCH_BASE + ACCU_memory_pool_OFFSET == 0x80206000 &&
               0x206000 + SBA_RING_NODES * SBA_RING_STRIDE <= SBA_SAME_PAGE - SBA_GUARDS * 4 &&
               SBA_NEAR_PAGE + (WORDS + SBA_GUARDS) * 4 <=
                    (ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_memory_dma_OFFSET + ACCU_memory_dma_BYTES &&
               SBA_OTHER_REGION - SBA_GUARDS * 4 >= ACCU_EXPANSION_FIXTURE_BASE &&
               SBA_OTHER_REGION + (WORDS + SBA_GUARDS) * 4 <= ACCU_BASE_RAM_BYTES &&
               ((SBA_SAME_PAGE | SBA_NEAR_PAGE | SBA_OTHER_REGION) & 7) == 0,
               "SI ring, runner, guarded destinations and reserved tail");
ACCU_SCRATCH_BEFORE(si_scratch, probe_packet);

static const uint32_t sba_places[SBA_PLACES] SBA_DATA = {SBA_SAME_PAGE, SBA_NEAR_PAGE, SBA_OTHER_REGION};
static const int16_t sba_offsets[SBA_TAPS] SBA_DATA = {-128, -64, 0, 64, 128};
extern const uint32_t accu_sba_code[], accu_sba_code_end[], accu_sba_offer[];
extern const uint32_t accu_sba_full[], accu_sba_short[], accu_sba_nop[];
typedef void (*sba_runner)(struct sba_cut *);

static SBA_CODE void sba_seed(volatile uint32_t *destination)
{
    volatile uint32_t *const first = destination - SBA_GUARDS;
    data_cache_hit_writeback_invalidate(CachedAddr(first), (WORDS + 2 * SBA_GUARDS) * 4);
    for (unsigned i = 0; i < WORDS + 2 * SBA_GUARDS; ++i)
        first[i] = burst_sentinel(i);
    fence();
}

static SBA_CODE unsigned sba_start(struct sba_cut *cut, volatile uint32_t *dest, bool active)
{
    if (cut->age >= WINDOW_COUNT)
        return SBA_SETUP_ERROR | SBA_PHASE_ERROR;
    if (!wait_idle() || (*mi_irq & MI_SI))
        return SBA_SETUP_ERROR;
    const size_t offset = (uintptr_t)accu_sba_offer - (uintptr_t)accu_sba_code;
    void *const code = (void *)SBA_CODE_ADDR;
    accu_install_code((uint8_t *)code + offset, active ? accu_sba_offer : accu_sba_nop, 4);
    sba_seed(dest);
    si[SI_DRAM] = physical(dest);
    fence();
    ((sba_runner)code)(cut);

    if (cut->offer_hi - cut->offer_lo > 128 || cut->open - cut->offer_hi < cut->age ||
        cut->open - cut->offer_hi > cut->age + 17 || !(cut->ri & SBA_REFRESH))
        return SBA_PHASE_ERROR;
    return 0;
}

static SBA_CODE unsigned sba_finish(volatile uint32_t *dest, bool active, uint32_t origin,
                                    uint32_t initial_status, struct si_bus_sample *final,
                                    struct si_bus_sample *ack)
{
    unsigned flags = 0;
    if (active && !wait_completion())
        flags |= SBA_TERMINAL_ERROR;
    *final = sample_si_bus(origin);
    /* A previous SI busy-write test can leave the sticky DMA error set. */
    const uint32_t error = initial_status & SI_ERROR;
    const uint32_t status = error | (active ? SI_INTERRUPT : 0);
    if ((final->status & (SI_BUSY | SI_ERROR | SI_INTERRUPT)) != status ||
        (final->mi & MI_SI) != (active ? MI_SI : 0) ||
        final->cursor != physical(dest) + (active ? 56 : 0))
        flags |= SBA_TERMINAL_ERROR;
    for (unsigned i = 0; i < WORDS; ++i) {
        const uint32_t word = active ? (i ? 0 : 0xfe000000u) : burst_sentinel(i + SBA_GUARDS);
        if (dest[i] != word)
            flags |= SBA_PAYLOAD_ERROR;
    }

    volatile const uint32_t *const before = dest - SBA_GUARDS;
    for (unsigned i = 0; i < SBA_GUARDS; ++i)
        if (before[i] != burst_sentinel(i) ||
            dest[WORDS + i] != burst_sentinel(WORDS + SBA_GUARDS + i))
            flags |= SBA_GUARD_ERROR;
    acknowledge();
    *ack = sample_si_bus(origin);
    if ((ack->mi & MI_SI) || (ack->status & (SI_INTERRUPT | SI_BUSY | SI_ERROR)) != error ||
        ack->cursor != final->cursor)
        flags |= SBA_TERMINAL_ERROR;
    return flags;
}

static SBA_CODE unsigned sba_data_edge(struct sba_watch *w, volatile uint32_t *dest)
{
    const unsigned word = w->kind == 0 ? 0 : WORDS - 2;
    const uint64_t old = (uint64_t)burst_sentinel(word + SBA_GUARDS) << 32 |
                         burst_sentinel(word + SBA_GUARDS + 1);
    const uint64_t next = word ? 0 : UINT64_C(0xfe00000000000000);
    const uint32_t origin = w->cut.offer_lo;
    do {
        const uint32_t lo = count_now() - origin;

        const uint64_t value = read_burst(dest, word / 2);
        const uint32_t hi = count_now() - origin;
        if (value == old) {
            w->old_lo = lo;
            w->old_hi = hi;
        } else {
            w->new_lo = lo;
            w->new_hi = hi;
            w->word0 = value >> 32;
            w->word1 = value;
            return value == next && w->old_hi ? 0 : SBA_WATCH_ERROR;
        }
    } while (count_now() - origin < WINDOW_COUNT);
    return SBA_WATCH_ERROR;
}

static SBA_CODE unsigned sba_state_edges(struct sba_watch *w)
{
    const uint32_t origin = w->cut.offer_lo;
    bool busy = false;
    do {
        const struct si_bus_sample s = sample_si_bus(origin);
        const struct si_bus_sample *last = w->count ? &w->state[w->count - 1] : NULL;
        if (!last || s.status != last->status || s.mi != last->mi || s.cursor != last->cursor) {
            if (w->count == SBA_SAMPLES)
                return SBA_WATCH_ERROR;
            w->state[w->count++] = s;
        }
        busy |= (s.status & SI_BUSY) != 0;

        if (!(s.status & SI_BUSY) && (s.mi & MI_SI))
            return busy ? 0 : SBA_WATCH_ERROR;
    } while (count_now() - origin < WINDOW_COUNT);
    return SBA_WATCH_ERROR;
}

static SBA_CODE volatile uint32_t *sba_destination(unsigned place)
{
    return (void *)(uintptr_t)(0xa0000000u | sba_places[place]);
}

static SBA_CODE unsigned sba_witness(struct sba_report *p, unsigned order, unsigned place,
                                     unsigned kind)
{
    struct sba_watch *const w = &p->watch[p->watches++];
    w->order = order;
    w->place = place;
    w->kind = kind;
    w->cut.phase = 4 * order;
    w->cut.kind = SBA_WATCH;

    volatile uint32_t *const dest = sba_destination(place);
    unsigned failed = sba_start(&w->cut, dest, true);
    if (!(failed & SBA_SETUP_ERROR)) {
        failed |= kind < SBA_MARKS ? sba_data_edge(w, dest) : sba_state_edges(w);
        failed |= sba_finish(dest, true, w->cut.offer_lo, p->initial_status, &w->final, &w->ack);
    }
    w->flags = failed;
    return failed;
}

static SBA_CODE unsigned sba_trial(struct sba_report *p, unsigned order, unsigned place,
                                   unsigned index, bool active, unsigned age, bool short_run)
{
    struct sba_row *const r = &p->row[p->count++];
    r->order = order;
    r->place = place;
    r->index = index;
    r->active = active;
    r->cut = (struct sba_cut){.ring = 0xa0206000, .phase = short_run ? 4 * order : index,
                              .age = age, .kind = short_run ? SBA_SHORT : SBA_FULL};

    volatile uint32_t *const dest = sba_destination(place);
    unsigned failed = sba_start(&r->cut, dest, active);
    if (!(failed & SBA_SETUP_ERROR)) {
        if (r->cut.final != r->cut.ring + (short_run ? 4 * SBA_RING_STRIDE : 0))
            failed |= SBA_RING_ERROR;
        if (r->cut.close - r->cut.open > WINDOW_COUNT || r->cut.open == r->cut.close)
            failed |= SBA_PHASE_ERROR;
        failed |= sba_finish(dest, active, r->cut.offer_lo, p->initial_status, &r->final, &r->ack);
    }
    r->flags = failed;
    return failed;
}

/* A dependent RAM load exposes when the CPU can use the SI result. Locate that
 * observation relative to the bank transition. */
static int32_t sba_publication_center(const struct sba_watch *w)
{
    return (int32_t)((w->old_lo + w->new_hi) / 2) - (int32_t)(w->cut.offer_hi - w->cut.offer_lo);
}

static SBA_CODE unsigned sba_window_age(const struct sba_watch *edges, unsigned index)
{
    if (!index)
        return 256;
    const int32_t first = sba_publication_center(&edges[0]);
    const int32_t last = sba_publication_center(&edges[1]);
    int32_t age;
    if (index == SBA_WINDOWS - 1)
        return last > 0 ? last + 512 : 512;

    if (index <= SBA_TAPS)
        age = first + sba_offsets[index - 1];
    else if (index <= SBA_TAPS + SBA_INTERIOR)
        /* Independent observations can appear reversed for atomic publication. */
        age = first + (last - first) * (int32_t)(index - SBA_TAPS) / (int32_t)(SBA_INTERIOR + 1);
    else
        age = last + sba_offsets[index - SBA_TAPS - SBA_INTERIOR - 1];
    age -= 32; /* Center the four-load bracket on the selected cut. */
    return age > 0 ? (unsigned)age : 0;
}

static int32_t sba_edge_lower(const struct sba_watch *w)
{
    return (int32_t)(w->old_lo - (w->cut.offer_hi - w->cut.offer_lo));
}

static SBA_CODE void sba_score(struct accu_result *result, const struct sba_report *p)
{
    /* The stopped-VI scout brackets the no-wire first publication around
       5.3k Count and the last around 6.7k. Score the two independently
       acquired brackets and their separation. No per-beat rate enters. */
    for (unsigned i = 0; i < p->watches; i += 3) {
        const struct sba_watch *const first = &p->watch[i];
        const struct sba_watch *const last = first + 1;
        const int32_t first_lo = sba_edge_lower(first), first_hi = first->new_hi;
        const int32_t last_lo = sba_edge_lower(last), last_hi = last->new_hi;
        accu_timing_check(result, first_lo, 5000, 5550);
        accu_timing_check(result, first_hi, 5000, 5550);
        accu_timing_check(result, last_lo, 6300, 7000);
        accu_timing_check(result, last_hi, 6300, 7000);

        accu_timing_check(result, last_lo - first_hi, 1150, 1575);
        accu_timing_check(result, last_hi - first_lo, 1150, 1575);
    }
    for (unsigned i = 0; i < p->count; ++i) {
        const struct sba_row *const r = &p->row[i];
        if (!r->active && r->cut.kind == SBA_FULL)
            accu_timing_check(result, r->cut.close - r->cut.open, 68640, 69024);
    }
}

static SBA_CODE void sba_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    accu_probe_save_video();
    if (!claim_si_at(result, uncached_scratch(), release_si_and_restore_video))
        return;

    const uint32_t sr = C0_STATUS();
    C0_WRITE_STATUS(sr & ~1u);
    struct sba_report *const p = (void *)ACCU_SCRATCH(probe_packet);
    memset(p, 0, sizeof *p);
    p->magic = SBA_MAGIC;
    p->version = 2;
    p->argument = accu_test_argument();
    p->stride = sizeof(struct sba_row);
    p->watch_stride = sizeof(struct sba_watch);
    p->ring = 0x206000;

    for (unsigned i = 0; i < SBA_PLACES; ++i)
        p->destinations[i] = sba_places[i];
    p->code = SBA_CODE_ADDR;
    p->offer_pc = p->code + ((uintptr_t)accu_sba_offer - (uintptr_t)accu_sba_code);
    p->full_pc = p->code + ((uintptr_t)accu_sba_full - (uintptr_t)accu_sba_code);
    p->short_pc = p->code + ((uintptr_t)accu_sba_short - (uintptr_t)accu_sba_code);
    volatile const uint32_t *const vi_regs = (void *)0xa4400000u;
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags |= SBA_SETUP_ERROR;
        goto done;
    }
    p->vi_control = vi_regs[0];
    p->h_start = vi_regs[9];
    p->v_start = vi_regs[10];
    p->ri_start = *ri;
    p->initial_status = si[SI_STATUS];

    if ((p->vi_control & 3) || p->h_start || !(p->ri_start & SBA_REFRESH) ||
        (*(volatile const uint32_t *)0xa4040010u & 0xd) != 1 ||
        (*(volatile const uint32_t *)0xa410000cu & 0x740) ||
        (*(volatile const uint32_t *)0xa450000cu & 0xc0000000u) ||
        (*(volatile const uint32_t *)0xa4600010u & 3)) {
        p->flags |= SBA_SETUP_ERROR;
        goto done;
    }
    volatile struct si_scratch *const work = uncached_scratch();

    for (unsigned i = 0; i < WORDS; ++i)
        work->packet[i] = 0;
    work->packet[0] = 0xfe000000u;
    work->packet[WORDS - 1] = 1;
    changed_packet = true;
    if (!write_packet(work->packet)) {
        p->flags |= SBA_SETUP_ERROR;
        goto done;
    }
    /* Use the repeated-read path after a separate first read. */
    start_dma(SI_READ, physical(work->left), true);
    if (!wait_completion() || work->left[0] != 0xfe000000u) {
        p->flags |= SBA_SETUP_ERROR;
        goto done;
    }
    acknowledge();
    uint8_t *const cached_ring = ACCU_SCRATCH(memory_pool);
    data_cache_hit_writeback_invalidate(cached_ring, SBA_RING_NODES * SBA_RING_STRIDE);
    volatile uint8_t *const ring = UncachedAddr(cached_ring);

    for (unsigned i = 0; i < SBA_RING_NODES; ++i)
        *(volatile uint32_t *)(ring + i * SBA_RING_STRIDE) =
            (uintptr_t)ring + ((i + 1) % SBA_RING_NODES) * SBA_RING_STRIDE;
    fence();
    accu_install_code((void *)SBA_CODE_ADDR, accu_sba_code,
                      (uintptr_t)accu_sba_code_end - (uintptr_t)accu_sba_code);

    const unsigned phases = p->argument ? SBA_PHASES : SBA_COMPACT_PHASES;
    for (unsigned pass = 0; pass < SBA_ORDERS; ++pass) {
        const unsigned order = pass ^ (p->argument == 2);
        for (unsigned slot = 0; slot < SBA_PLACES; ++slot) {
            const unsigned place = order ? SBA_PLACES - 1 - slot : slot;
            const struct sba_watch *const first = &p->watch[p->watches];
            for (unsigned kind = 0; kind < 3; ++kind)
                p->flags |= sba_witness(p, order, place, kind);
            for (unsigned i = 0; i < phases; ++i)
                for (unsigned arm = 0; arm < 2; ++arm)
                    p->flags |= sba_trial(p, order, place, i, arm ^ order, 0, false);
            if (p->argument && !p->flags)
                for (unsigned i = 0; i < SBA_WINDOWS; ++i) {
                    const unsigned age = sba_window_age(first, i);
                    for (unsigned arm = 0; arm < 2; ++arm)
                        p->flags |= sba_trial(p, order, place, i, arm ^ order, age, true);
                }
        }
    }

    for (unsigned i = 0; i < SBA_RING_NODES; ++i)
        if (*(volatile const uint32_t *)(ring + i * SBA_RING_STRIDE) !=
            (uintptr_t)ring + ((i + 1) % SBA_RING_NODES) * SBA_RING_STRIDE)
            p->flags |= SBA_RING_ERROR;
    p->ri_end = *ri;
    if ((p->ri_start ^ p->ri_end) & ~SBA_REFRESH_BANK)
        p->flags |= SBA_SETUP_ERROR;
done:
    C0_WRITE_STATUS(sr);

    const size_t size = offsetof(struct sba_report, row) + p->count * sizeof p->row[0];
    data_cache_hit_writeback(p, size);
    accu_probe_capture(SBA_ID, p, size);
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        sba_score(result, p);
}

static const struct accu_parameter_range sba_ranges[] SBA_DATA = {
    {1, 1, 1, "Publication windows"},
    {2, 2, 1, "Publication windows, reverse first"},
};
static const struct accu_parameters sba_parameters SBA_DATA = {
    .ranges = sba_ranges,
    .range_count = sizeof sba_ranges / sizeof sba_ranges[0],
};
const struct accu_test_meta accu_meta_2517 SBA_DATA = {.parameters = &sba_parameters};

#undef SBA_DATA
#undef SBA_CODE
