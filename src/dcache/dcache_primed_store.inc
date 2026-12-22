#include "dcache_primed_store_layout.h"

#define ISP_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.131.primed_store")))
#define ISP_DATA __attribute__((section(".rodata.accu64.after_scopes.final.131.primed_store")))

enum { ISP_WARM, ISP_NEAR_CLEAN, ISP_FAR_CLEAN, ISP_NEAR_DIRTY, ISP_FAR_DIRTY, ISP_STATES };
enum { ISP_SOON, ISP_AGED, ISP_TRAIN };
enum {
    ISP_MAGIC = 0x49535031, /* ISP1 */
    ISP_WORDS = 4 * ISP_TRAIN_LINES, ISP_REGIONS = 7,
    ISP_CELLS = ISP_STATES * 2 * 2 * 2, ISP_TRAIN_CELLS = 4,
    ISP_ROWS = 2 * (ISP_CELLS + ISP_TRAIN_CELLS),
    ISP_TAG_ERROR = 32, ISP_RI_ERROR = 64, ISP_PAIR_ERROR = 128,
};

enum { ISP_TARGET_DATA, ISP_NEAR_DATA, ISP_FAR_DATA, ISP_NEXT_DATA, ISP_SAME_DATA, ISP_ADJACENT_DATA, ISP_COMMON_DATA };
static const uint32_t isp_addresses[ISP_REGIONS] ISP_DATA = {
    ISP_TARGET, ISP_NEAR, ISP_FAR, ISP_NEXT, ISP_SAME, ISP_ADJACENT, ISP_COMMON,
};

#define ISP_CELL(state, byte, adjacent, aged) (((((state) * 2 + (byte)) * 2) + (adjacent)) * 2 + (aged))
static const uint8_t isp_default[] ISP_DATA = {
    ISP_CELL(ISP_WARM, 0, 0, 0), ISP_CELL(ISP_NEAR_CLEAN, 0, 0, 0),
    ISP_CELL(ISP_NEAR_DIRTY, 0, 0, 0), ISP_CELL(ISP_NEAR_DIRTY, 0, 1, 0),
    ISP_CELL(ISP_NEAR_DIRTY, 0, 0, 1), ISP_CELL(ISP_NEAR_DIRTY, 0, 1, 1),
    ISP_CELL(ISP_FAR_DIRTY, 0, 0, 0), ISP_CELL(ISP_FAR_DIRTY, 0, 1, 0),
    ISP_CELL(ISP_FAR_DIRTY, 0, 0, 1), ISP_CELL(ISP_FAR_DIRTY, 0, 1, 1),
    ISP_CELL(ISP_NEAR_DIRTY, 1, 0, 0), ISP_CELL(ISP_FAR_DIRTY, 1, 0, 0),
};
#undef ISP_CELL

struct isp_sample {
    uint32_t beam_lo, beam_hi, previous, beam;
    uint32_t ri_before_lo, ri_before_hi, ri_before, ri_after_hi;
    uint32_t common_open, common_close, common_word;
    uint32_t prime_open, prime_close, prime_word;
    uint32_t store_open, store_close, next_open, next_close, next_word;
    uint32_t sync, ri_after, beam_end;
    uint32_t pre[3], post[3], backing_before, backing_after[ISP_TRAIN_LINES];
};
struct isp_live {
    uint32_t resident, prime, continuation, dirty, anchor, reserved[3];
    struct isp_sample sample;
};
struct isp_row {
    uint32_t visit, cell, state, byte, adjacent, gap, flags;
    uint32_t mi_before, mi_after, h_before, h_after;
    uint32_t target_backing, data_errors;
    struct isp_sample sample;
};
struct isp_packet {
    uint32_t magic, version, stride, full, expected, complete, flags, elapsed;
    uint32_t addresses[ISP_REGIONS], code, store_pc, demand_pc, stack, origin, scan_hash;
    uint32_t vi[VI_REGS];
    struct accu_result grade;
    struct isp_row rows[ISP_ROWS];
};

_Static_assert(offsetof(struct isp_live, sample) == ISP_SAMPLE && sizeof(struct isp_live) == ISP_LIVE_BYTES &&
               offsetof(struct isp_live, sample.store_open) == ISP_STORE_OPEN &&
               offsetof(struct isp_live, sample.pre) == ISP_PRE_TAGS &&
               offsetof(struct isp_live, sample.backing_after) == ISP_BACKING_AFTER &&
               sizeof(struct isp_live) <= ACCU_cache_triples_live_BYTES &&
               sizeof(struct isp_row) == 184 && offsetof(struct isp_packet, rows) == 156 &&
               ACCU_probe_packet_OFFSET + sizeof(struct isp_packet) <= ACCU_cache_triples_live_OFFSET,
               "Primed store wire and scratch layout");
_Static_assert((ISP_TARGET ^ ISP_NEAR) % CACHE_BYTES == 0 && (ISP_TARGET ^ ISP_FAR) % CACHE_BYTES == 0 &&
               (ISP_NEXT % CACHE_BYTES) >= 16 * ISP_TRAIN_LINES && (ISP_TARGET % CACHE_BYTES) == 0 &&
               ISP_SAME / 2048 == ISP_TARGET / 2048 && (ISP_ADJACENT ^ ISP_SAME) == 0x800 &&
               ISP_COMMON / 2048 != ISP_ADJACENT / 2048 && ISP_COMMON / 2048 != ISP_SAME / 2048 &&
               (ISP_NEAR >> 20) == (ISP_TARGET >> 20) && (ISP_FAR >> 20) != (ISP_TARGET >> 20) &&
               ISP_NEXT < ACCU_EXPANSION_FIXTURE_END && (ISP_NEXT >> 20) > (ISP_FAR >> 20) &&
               ISP_IMAGE_BYTES + 128 <= ISP_STACK_TOP && ISP_STACK_TOP <= ACCU_cache_probe_arena_BYTES,
               "Matched tags and disjoint prime, demand and stack addresses");

extern const uint32_t isp_image[], isp_store[], isp_sb[], isp_aged[], isp_load[], isp_train[];

static inline uintptr_t isp_offset(const uint32_t *label)
{
    return (uintptr_t)label - (uintptr_t)isp_image;
}

static ISP_CODE void isp_prepare(void)
{
    for (unsigned role = 0; role < ISP_REGIONS; ++role) {
        uint32_t *const address = (void *)(0x80000000u | isp_addresses[role]);
        const int words = role <= ISP_FAR_DATA ? ISP_WORDS : 4;
        data_cache_hit_writeback_invalidate(address - GUARDS, (words + 2 * GUARDS) * sizeof *address);
        volatile uint32_t *const ram = UncachedAddr(address);
        for (int i = -GUARDS; i < words + GUARDS; ++i)
            ram[i] = wvs_seed(role, i);
    }
    fence();
}

static ISP_CODE unsigned isp_check_data(struct isp_row *r, unsigned resident)
{
    const bool train = r->gap == ISP_TRAIN;
    const bool dirty = r->state >= ISP_NEAR_DIRTY;
    const unsigned written = train ? ISP_TRAIN_LINES : 1;
    const struct isp_sample *const s = &r->sample;
    unsigned tags = 0;
    const unsigned last = 16 * (ISP_TRAIN_LINES - 1);
    tags += (s->pre[0] & 0xffffffc0u) != wvs_valid_tag(isp_addresses[resident]);
    tags += (s->pre[1] & 0xffffffc0u) != wvs_valid_tag(isp_addresses[resident] + last);
    tags += !!(s->pre[2] & 0x80);
    tags += (s->post[0] & 0xffffffc0u) != wvs_valid_tag(ISP_TARGET);
    tags += (s->post[1] & 0xffffffc0u) != wvs_valid_tag((train ? ISP_TARGET : isp_addresses[resident]) + last);
    tags += train ? !!(s->post[2] & 0x80) : (s->post[2] & 0xffffffc0u) != wvs_valid_tag(ISP_NEXT);

    r->data_errors = (s->backing_before != wvs_seed(resident, 3)) +
                     (s->common_word != wvs_seed(ISP_COMMON_DATA, 0)) +
                     (s->prime_word != wvs_seed(ISP_SAME_DATA + r->adjacent, 0)) +
                     (s->next_word != (train ? 0 : wvs_seed(ISP_NEXT_DATA, 0)));
    for (unsigned line = 0; line < ISP_TRAIN_LINES; ++line)
        r->data_errors += s->backing_after[line] !=
                          (dirty && line < written ? ISP_VICTIM_WORD : wvs_seed(resident, 4 * line + 3));
    data_cache_hit_writeback_invalidate((void *)(0x80000000u | ISP_TARGET), ISP_WORDS * sizeof(uint32_t));
    if (dirty)
        data_cache_hit_writeback_invalidate((void *)(0x80000000u | isp_addresses[resident]),
                                            ISP_WORDS * sizeof(uint32_t));
    r->target_backing = *(volatile const uint32_t *)(0xa0000000u | ISP_TARGET);

    for (unsigned role = 0; role < ISP_REGIONS; ++role) {
        const volatile uint32_t *const ram = (void *)(0xa0000000u | isp_addresses[role]);
        const int words = role <= ISP_FAR_DATA ? ISP_WORDS : 4;
        for (int i = -GUARDS; i < words + GUARDS; ++i) {
            uint32_t want = wvs_seed(role, i);
            if (i >= 0 && i < (int)(4 * written)) {
                if (role == ISP_TARGET_DATA && !(i & 3))
                    want = r->byte ? (want & 0xffffff) | (ISP_TARGET_WORD & 0xff) << 24 : ISP_TARGET_WORD;
            }
            if (dirty && role == resident && i >= 0 && i < ISP_WORDS && (i & 3) == 3)
                want = ISP_VICTIM_WORD;
            r->data_errors += ram[i] != want;
        }
    }
    return (tags ? ISP_TAG_ERROR : 0) | (r->data_errors ? BAD_DATA : 0);
}

static ISP_CODE unsigned isp_check_phase(const struct isp_row *r, bool full)
{
    const struct isp_sample *const s = &r->sample;
    const uint32_t age = s->common_open - s->beam_hi, span = s->ri_after_hi - s->beam_hi;
    const uint32_t next_gap = s->next_open - s->store_close;
    const uint32_t delay = r->gap == ISP_AGED ? ISP_WAIT_SLOTS / 2 : 0;
    if (s->ri_after != s->ri_before || !(s->ri_before & WVS_REFRESH_ENABLED) ||
        s->ri_before_hi - s->ri_before_lo > 128 || s->ri_before_lo - s->beam_hi < ISP_RI_AGE ||
        s->ri_before_lo - s->beam_hi > ISP_RI_AGE + 16)
        return ISP_RI_ERROR;
    return
           (s->previous + 2 != s->beam || s->beam < 128 || s->beam > 400 ||
            (full && s->beam != ISP_BEAM) || s->beam_end != s->beam ||
            s->beam_hi - s->beam_lo > 128 ||
            age < ISP_LAUNCH_AGE || age > ISP_LAUNCH_AGE + 16 || span > 1024 ||
            s->common_close - s->common_open > 256 || s->prime_open - s->common_close < 16 ||
            s->prime_open - s->common_close > 17 || s->prime_close - s->prime_open > 256 ||
            s->store_open - s->prime_close > 1 || s->store_close - s->store_open > 256 ||
            next_gap < delay + 1 || next_gap > delay + 2 || s->next_close - s->next_open > 256 ||
            s->sync - s->next_close > 128) ? BAD_EDGE : 0;
}

static ISP_CODE void isp_measure(struct isp_packet *p, struct isp_row *r)
{
    const unsigned resident = r->state == ISP_WARM ? ISP_TARGET_DATA :
        r->state == ISP_NEAR_CLEAN || r->state == ISP_NEAR_DIRTY ? ISP_NEAR_DATA : ISP_FAR_DATA;
    uint32_t *const code = (void *)p->code;
    accu_install_code(code, isp_image, ISP_IMAGE_BYTES);
    if (r->byte)
        accu_install_code((void *)(p->code + isp_offset(isp_store)), isp_sb, sizeof(uint32_t));
    isp_prepare();

    struct devices before, after;
    sample_devices(&before);
    r->mi_before = before.mi;
    r->h_before = vi[9];
    if (!quiet(&before) || ai[2] || r->h_before) {
        r->flags = BAD_DEVICE;
        return;
    }
    const uint32_t *const next = r->gap == ISP_SOON ? isp_load : r->gap == ISP_AGED ? isp_aged : isp_train;

    volatile struct isp_live *const live = UncachedAddr(ACCU_SCRATCH(cache_triples_live));
    live->resident = 0x80000000u | isp_addresses[resident];
    live->prime = 0xa0000000u | isp_addresses[ISP_SAME_DATA + r->adjacent];
    live->continuation = p->code + isp_offset(next);
    live->dirty = r->state >= ISP_NEAR_DIRTY;
    live->anchor = p->full ? ISP_BEAM : 0;
    typedef unsigned (*worker)(volatile struct isp_live *, uintptr_t);
    memset((void *)&live->sample, 0, sizeof live->sample);
    const unsigned stop = ((worker)code)(live, p->stack);
    r->sample = live->sample;

    if (stop) {
        r->flags = BAD_EDGE;
        return;
    }
    sample_devices(&after);
    r->mi_after = after.mi;
    r->h_after = vi[9];
    if (!quiet(&after) || ai[2] || before.start != after.start || before.end != after.end ||
        before.current != after.current)
        r->flags |= BAD_DEVICE;

    if (r->h_after || vi[0] != VI_CONTROL || vi[1] != p->origin || vi[2] != 320 ||
        vi[10] != 0x002501ff || vi[12] != 512 || vi[13] != 1024)
        r->flags |= BAD_VIDEO;
    r->flags |= isp_check_phase(r, p->full) | isp_check_data(r, resident);
}

static ISP_CODE void isp_describe(struct isp_row *r, unsigned visit, unsigned cell)
{
    r->visit = visit;
    r->cell = cell;
    if (cell >= ISP_CELLS) {
        r->state = ISP_NEAR_DIRTY + (cell - ISP_CELLS) / 2;
        r->adjacent = cell & 1;
        r->gap = ISP_TRAIN;
        return;
    }
    r->state = cell / 8;
    r->byte = cell / 4 % 2;
    r->adjacent = cell / 2 % 2;
    r->gap = cell % 2;
}

struct isp_limits {
    int16_t lo, hi;
};

/* The primer establishes the initial state for the store. Check the possible
 * launch times before attributing a difference to that state. */
static inline bool isp_overlap(const struct isp_sample *a, const struct isp_sample *b, uint32_t x, uint32_t y)
{
    return x - a->beam_hi <= y - b->beam_lo && y - b->beam_hi <= x - a->beam_lo;
}

static ISP_CODE void isp_compare(struct accu_result *result, struct isp_packet *p,
                                 struct isp_row *a, const struct isp_row *b,
                                 struct isp_limits stores, struct isp_limits successors)
{
    if (!b)
        return;
    const struct isp_sample *const x = &a->sample, *const y = &b->sample;
    if ((p->full && x->beam != y->beam) || !isp_overlap(x, y, x->prime_open, y->prime_open) ||
        !isp_overlap(x, y, x->store_open, y->store_open)) {
        a->flags |= ISP_PAIR_ERROR;
        p->flags |= ISP_PAIR_ERROR;
        return;
    }

    const int32_t store = (y->store_close - y->store_open) - (x->store_close - x->store_open);
    const int32_t next = (y->next_close - y->next_open) - (x->next_close - x->next_open);
    accu_timing_check(result, store, stores.lo, stores.hi);
    accu_timing_check(result, next, successors.lo, successors.hi);
}

static ISP_CODE void isp_grade(struct accu_result *result, struct isp_packet *p)
{
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    const struct isp_limits same = {-2, 2};
    for (unsigned visit = 0; visit < 2; ++visit) {
        struct isp_row *by_cell[ISP_CELLS + ISP_TRAIN_CELLS] = {0};
        const unsigned count = p->complete / 2;

        for (unsigned i = visit * count; i < (visit + 1) * count; ++i)
            by_cell[p->rows[i].cell] = &p->rows[i];
        for (unsigned cell = 0; cell < sizeof by_cell / sizeof *by_cell; ++cell) {
            struct isp_row *const r = by_cell[cell];
            if (!r)
                continue;
            const struct isp_sample *const s = &r->sample;
            const bool warm = r->state == ISP_WARM, dirty = r->state >= ISP_NEAR_DIRTY;
            const bool near = r->state == ISP_NEAR_DIRTY;
            const bool train = r->gap == ISP_TRAIN;

            /* Two original-console reciprocal surveys. A warm store
               occupies one slot (VR4300 UM §§4.6.7 and 6.3.3).
               Allow one Count outside the cold sampled bands. */
            struct isp_limits store = warm ? (struct isp_limits){1, 1} :
                r->adjacent ? (struct isp_limits){22, 24} : (struct isp_limits){18, 21};
            struct isp_limits next = {17, 20};
            if (train)
                next = near ? (struct isp_limits){103, 106} : (struct isp_limits){76, 79};
            else if (dirty && r->gap == ISP_SOON)
                next = near ? (struct isp_limits){26, 29} : (struct isp_limits){22, 25};
            accu_timing_check(result, s->common_close - s->common_open, 20, 23);
            accu_timing_check(result, s->prime_close - s->prime_open, 20, 23);
            accu_timing_check(result, s->store_close - s->store_open, store.lo, store.hi);
            accu_timing_check(result, s->next_close - s->next_open, next.lo, next.hi);
            accu_timing_check(result, s->sync - s->next_close, 1, 3);

            if (!r->adjacent)
                isp_compare(result, p, r, by_cell[cell + (train ? 1 : 2)],
                            warm ? same : (struct isp_limits){2, 5}, same);
            if (train) {
                if (near)
                    isp_compare(result, p, r, by_cell[cell + 2], same, (struct isp_limits){-30, -24});
                continue;
            }
            if (!r->byte)
                isp_compare(result, p, r, by_cell[cell + 4], same, same);
            if (r->gap == ISP_SOON)
                isp_compare(result, p, r, by_cell[cell + 1], same,
                            !dirty ? same : near ? (struct isp_limits){-11, -7} : (struct isp_limits){-7, -3});
            if (r->state == ISP_NEAR_CLEAN || near)
                isp_compare(result, p, r, by_cell[cell + 8], same,
                            near && r->gap == ISP_SOON ? (struct isp_limits){-6, -2} : same);
        }
    }

    if (p->flags)
        accu_exact(result, p->flags, 0);
}

static ISP_CODE void isp_run(struct accu_result *result, bool full)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() < 2 * ACCU_BASE_RAM_BYTES) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    struct isp_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    uint32_t *const screen = (void *)video_buffer(0);
    const uint32_t start = TICKS_READ();
    const unsigned cells = full ? ISP_CELLS + ISP_TRAIN_CELLS : sizeof isp_default;
    memset(p, 0, sizeof *p);
    p->magic = ISP_MAGIC;
    p->version = 2;
    p->stride = sizeof(struct isp_row);
    p->full = full;
    p->expected = 2 * cells;

    for (unsigned i = 0; i < ISP_REGIONS; ++i)
        p->addresses[i] = isp_addresses[i];
    p->code = (uintptr_t)ACCU_SCRATCH(cache_probe_arena);
    p->store_pc = p->code + isp_offset(isp_store);
    p->demand_pc = p->code + isp_offset(isp_load) + 4;
    p->stack = (p->code + ISP_STACK_TOP) | 0x20000000u;
    p->origin = PhysicalAddr(screen);
    p->scan_hash = dws_fill_scanout(screen);
    if (!drain_empty_ai() || !accu_probe_quiet_ntsc_video() || !configure_vi_at(p->vi, p->origin)) {
        p->flags = BAD_DEVICE;
        goto finish;
    }

    for (unsigned visit = 0; visit < 2; ++visit)
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned slot = visit ? cells - 1 - i : i;
            struct isp_row *const r = &p->rows[p->complete++];
            isp_describe(r, visit, full ? slot : isp_default[slot]);
            isp_measure(p, r);
            p->flags |= r->flags;
            if (r->flags & (BAD_EDGE | BAD_DEVICE | BAD_VIDEO | ISP_RI_ERROR))
                goto finish;
        }

    if (dws_scanout_hash(screen) != p->scan_hash)
        p->flags |= BAD_DATA;
finish:
    if (p->complete != p->expected)
        p->flags |= BAD_EDGE;
    isp_grade(result, p);
    p->grade = *result;
    p->elapsed = TICKS_READ() - start;
    const size_t bytes = offsetof(struct isp_packet, rows) + p->complete * sizeof(struct isp_row);

    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(full ? PROBE_ID : ISP_ID, p, bytes);
}

static ISP_CODE void primed_store_full(struct accu_result *result)
{
    isp_run(result, true);
}

static ISP_CODE void primed_store_default(struct accu_result *result)
{
    isp_run(result, false);
}

#undef ISP_CODE
#undef ISP_DATA
