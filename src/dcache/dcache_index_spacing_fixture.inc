/* Keep the publication and legacy helpers in separate translation units.
 * Adding observer call sites must leave the compiler free to generate
 * the original pre-issue and return paths in the legacy probe. */

#ifndef INDEX_SPACING_FIXTURE_ATTR
#define INDEX_SPACING_FIXTURE_ATTR
#endif

enum {
    VISITS = 2, VARIANTS = 2,
    LINE_WORDS = INDEX_SPACING_LINE_BYTES / 4, DATA_WORD = INDEX_SPACING_DATA_OFFSET / 4,
    CODE_WORD = INDEX_SPACING_CODE_OFFSET / 4, DISTINCT_WORD = INDEX_SPACING_READ_OFFSET / 4,
    BODY_WORDS = INDEX_SPACING_BODY_WORDS,
    PHASES = 5, PHASE_STEP = 12,
    BEFORE = DATA_WORD - 1, AFTER = DATA_WORD + (INDEX_SPACING_LINES + 1) * LINE_WORDS,
    VI_MODE = 0x13016, H_VISIBLE = 0x006c02ec, MI_VI = 8,
    BAD_DEVICE = 1, BAD_VIDEO = 2, BAD_EDGE = 4, BAD_ISSUE_PHASE = 8, BAD_DATA = 16, BAD_ORDER_PHASE = 32,
    BAD_COUNTS = 64, BAD_PAIR_PHASE = 128, BAD_TIMING = 256, BAD_COMPLETE = 512,
    BODY_I_INDEX = (ACCU_SCRATCH_BASE + ACCU_dcache_scratch_OFFSET + INDEX_SPACING_CODE_OFFSET) %
                   INDEX_SPACING_I_BYTES,
    RUNNER_I_INDEX = (ACCU_SCRATCH_BASE + ACCU_index_spacing_runner_OFFSET) % INDEX_SPACING_I_BYTES,
};

static volatile uint32_t *const vi = (void *)0xa4400000u;
#define SCANOUT ACCU_SCRATCH_ARRAY(beam_counter_scanout, uint16_t)
#define DISTINCT_TAG UINT32_C(0x4b852c3d)
#define GUARD_TAG UINT32_C(0xcbd38764)
ACCU_SCRATCH_CHECK(dcache_scratch, 8192, 8192);
ACCU_SCRATCH_CHECK(index_spacing_runner, INDEX_SPACING_RUNNER_BYTES, INDEX_SPACING_I_LINE);
ACCU_SCRATCH_BEFORE(dcache_scratch, index_spacing_runner);
ACCU_SCRATCH_BEFORE(index_spacing_runner, beam_counter_scanout);
_Static_assert(INDEX_SPACING_CODE_OFFSET % INDEX_SPACING_I_LINE == 0 &&
               RUNNER_I_INDEX + INDEX_SPACING_RUNNER_BYTES <= BODY_I_INDEX &&
               BODY_I_INDEX + INDEX_SPACING_CODE_BYTES <= INDEX_SPACING_I_BYTES,
               "Runner and CACHE body must occupy disjoint instruction-cache indices");
_Static_assert(INDEX_SPACING_READ_FLAG > INDEX_SPACING_LINES, "Dirty count must fit below read flag");
ACCU_SCRATCH_BEFORE(beam_counter_scanout, probe_packet);
_Static_assert((DISTINCT_WORD + 1) * sizeof(uint32_t) <= ACCU_dcache_scratch_BYTES, "Index work area");
ACCU_SCRATCH_CHECK(beam_counter_scanout, 320 * 240 * sizeof(uint16_t), 64);
_Static_assert(INDEX_SPACING_ORIGIN_SHIFT % 64 == 0 &&
               ACCU_beam_counter_scanout_OFFSET + ACCU_beam_counter_scanout_BYTES +
               INDEX_SPACING_ORIGIN_SHIFT <= ACCU_beam_counter_source_OFFSET,
               "The shifted scanout must fit in the gap before the next scratch view");
_Static_assert(CODE_WORD + BODY_WORDS + 2 < DISTINCT_WORD && AFTER < CODE_WORD, "Disjoint working sets");

struct timing {
    uint32_t edge_before, edge_after, line_at_arm, line_after_order;
    uint32_t issue_begin, issue_end, order_begin, order_end, sync_end, value, line_end;
    uint32_t prime_errors, writeback_errors, invalid_errors;
};

struct devices {
    uint32_t sp, dp, mi, ai, length, pi, si, vi, horizontal;
};

struct sample {
    uint32_t sequence, visible, spacing, burst, read, dirty, errors;
    struct timing time;
    struct devices before, after;
};

extern const uint32_t accu_index_spacing_runner[INDEX_SPACING_RUNNER_BYTES / sizeof(uint32_t)];
extern const uint32_t accu_index_spacing_fourth_runner[INDEX_SPACING_RUNNER_BYTES / sizeof(uint32_t)];
extern const uint32_t accu_index_spacing_count_runner[INDEX_SPACING_RUNNER_BYTES / sizeof(uint32_t)];

typedef unsigned spacing_runner(const uint32_t *, volatile struct timing *, const uint32_t *, unsigned);


static INDEX_SPACING_FIXTURE_ATTR void barrier(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static INDEX_SPACING_FIXTURE_ATTR uint32_t reg(uint32_t address)
{
    return *(volatile const uint32_t *)(uintptr_t)address;
}

static INDEX_SPACING_FIXTURE_ATTR struct devices devices(void)
{
    return (struct devices){reg(0xa4040010), reg(0xa410000c), reg(0xa4300008),
                            reg(0xa450000c), reg(0xa4500004), reg(0xa4600010),
                            reg(0xa4800018), vi[0], vi[9]};
}

static INDEX_SPACING_FIXTURE_ATTR bool quiet(struct devices d, bool visible)
{
    /* VI and the idle overlay-load PI interrupt may already be pending. */
    return (d.sp & 0xd) == 1 && !(d.dp & 0x742) && !(d.mi & 0x27) &&
           !(d.ai & 0xc0000000) && !d.length && !((d.pi | d.si) & 3) &&
           d.vi == VI_MODE && d.horizontal == (visible ? H_VISIBLE : 0);
}

static INDEX_SPACING_FIXTURE_ATTR bool wait_line(unsigned line)
{
    uint32_t start = TICKS_READ();
    do {
        if ((vi[4] & 0x3fe) == line)
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static INDEX_SPACING_FIXTURE_ATTR bool setup_video(bool visible, unsigned origin_shift)
{
    accu_vi_stop_scanout();
    const uint32_t geometry[] = {
        0, PhysicalAddr(SCANOUT) + origin_shift, 320, INDEX_SPACING_BEAM, 0, 0x03e52239,
        525, 3093, 0x0c150c15, 0, 0x03ff0000, 0x000e0204, 512, 1024,
    };
    for (unsigned i = 1; i < sizeof geometry / sizeof *geometry; ++i)
        if (i != 4)
            vi[i] = geometry[i];
    vi[0] = VI_MODE;
    barrier();
    if (!wait_line(0) || !wait_line(522))
        return false;
    vi[9] = visible ? H_VISIBLE : 0;
    vi[10] = 0x002501ff;
    barrier();
    return wait_line(0);
}

static INDEX_SPACING_FIXTURE_ATTR uint32_t neighbor(unsigned index, unsigned word)
{
    return GUARD_TAG ^ (index << 8) ^ word;
}

static INDEX_SPACING_FIXTURE_ATTR void prepare_data(unsigned burst, bool dirty)
{
    data_cache_hit_writeback_invalidate(accu_dcache_scratch + BEFORE,
                                        (AFTER - BEFORE + 1) * sizeof(uint32_t));
    data_cache_hit_writeback_invalidate(accu_dcache_scratch + DISTINCT_WORD, sizeof(uint32_t));
    volatile uint32_t *ram = UncachedAddr(accu_dcache_scratch);
    ram[BEFORE] = GUARD_TAG;
    ram[AFTER] = ~GUARD_TAG;
    ram[DISTINCT_WORD] = DISTINCT_TAG;
    for (unsigned i = 0; i <= INDEX_SPACING_LINES; ++i) {
        const bool matched_clean = !dirty && i >= INDEX_SPACING_LINES - burst && i < INDEX_SPACING_LINES;
        ram[DATA_WORD + i * LINE_WORDS] = (matched_clean ? INDEX_SPACING_DIRTY : INDEX_SPACING_INITIAL) | i;
        for (unsigned w = 1; w < LINE_WORDS; ++w)
            ram[DATA_WORD + i * LINE_WORDS + w] = neighbor(i, w);
    }
    barrier();
}

static INDEX_SPACING_FIXTURE_ATTR const uint32_t *prepare_code(unsigned spacing)
{
    uint32_t *code = accu_dcache_scratch + CODE_WORD;
    data_cache_hit_writeback_invalidate(code, (BODY_WORDS + 2) * sizeof(*code));
    volatile uint32_t *ram = UncachedAddr(code);
    for (unsigned i = 0; i < BODY_WORDS; ++i)
        ram[i] = 0;  /* NOP */
    for (unsigned i = 0; i < INDEX_SPACING_LINES; ++i) {
        unsigned word = BODY_WORDS - 1 - (INDEX_SPACING_LINES - 1 - i) * (1 + spacing);
        ram[word] = 0xbc810000u | (i * INDEX_SPACING_LINE_BYTES);  /* CACHE 0x01, offset(a0) */
    }
    ram[BODY_WORDS] = 0x00600008u;  /* JR v1 */
    ram[BODY_WORDS + 1] = 0;
    barrier();
    inst_cache_hit_invalidate(code, (BODY_WORDS + 2) * sizeof(*code));
    /* Start at the first CACHE at every gap. The final CACHE remains
       at the same PC, and every clean/dirty pair runs identical code. */
    return code + BODY_WORDS - 1 - (INDEX_SPACING_LINES - 1) * (1 + spacing);
}

static INDEX_SPACING_FIXTURE_ATTR bool ordered_counts(volatile const struct timing *t)
{
    /* Signed differences preserve ordering across a Count wrap. */
    return (int32_t)(t->issue_end - t->issue_begin) > 0 &&
           (int32_t)(t->order_begin - t->issue_end) > 0 &&
           (int32_t)(t->order_end - t->order_begin) > 0 &&
           (int32_t)(t->sync_end - t->order_end) > 0;
}

static INDEX_SPACING_FIXTURE_ATTR bool phases_overlap(volatile const struct timing *clean, volatile const struct timing *dirty,
                           uint32_t clean_phase, uint32_t dirty_phase)
{
    return clean_phase - clean->edge_after <= dirty_phase - dirty->edge_before &&
           dirty_phase - dirty->edge_after <= clean_phase - clean->edge_before;
}

/* Only the first instruction's immediate changes between phase visits.
 * The Cause poll, CACHE body and both Count gates retain their addresses. */
static INDEX_SPACING_FIXTURE_ATTR void set_launch_phase(volatile uint32_t *runner, int32_t offset)
{
    runner[0] = (accu_index_spacing_runner[0] & 0xffff0000) | (INDEX_SPACING_BEAM_DELAY + offset);
    barrier();
    inst_cache_hit_invalidate(CachedAddr(runner), INDEX_SPACING_I_LINE);
}
