/* CST1 selectors 1/2 run the same phase matrix in reciprocal order. */
#define TRAIN_TAIL __attribute__((noinline, section(".text.accu64.after_scopes.tail.cache_index_train")))

enum {
    TRAIN_PHASES = 6, TRAIN_ROWS = 2 * CACHES * 2 * 2 * TRAIN_PHASES,
    TRAIN_PI_BUSY = 1, TRAIN_PI_ERROR = 4, TRAIN_PI_IRQ = 8,
    TRAIN_BAD_EDGE = 64, TRAIN_BAD_PI = 128, TRAIN_BAD_PAYLOAD = 256,
    TRAIN_RI_BANK = 0x10000, TRAIN_RI_PROGRAM = 0x7e3634,
    TRAIN_SHORT_LINES = 32, TRAIN_SHORT_CLOSE_AGE = 1600,
    TRAIN_DEST_GUARD = 0xa54276b9,
};
enum {
    ACCU_cst_train_code_OFFSET = CST_TRAIN_CODE_OFFSET,
    ACCU_cst_train_code_BYTES = CST_TRAIN_CODE_BYTES,
    ACCU_cst_train_saved_OFFSET = CST_TRAIN_CODE_OFFSET + CST_TRAIN_CODE_BYTES,
    ACCU_cst_train_saved_BYTES = CST_TRAIN_BODY_BYTES,
    ACCU_cst_train_dma_OFFSET = CST_TRAIN_DEST - ACCU_SCRATCH_BASE - 8,
    ACCU_cst_train_dma_BYTES = CST_TRAIN_PI_BYTES + 16,
    ACCU_cst_train_ref_OFFSET = ACCU_cst_train_dma_OFFSET + ACCU_cst_train_dma_BYTES,
    ACCU_cst_train_ref_BYTES = CST_TRAIN_PI_BYTES,
};
ACCU_SCRATCH_CHECK(cst_train_code, CST_TRAIN_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(cst_train_saved, CST_TRAIN_BODY_BYTES, 16);
ACCU_SCRATCH_CHECK(cst_train_dma, CST_TRAIN_PI_BYTES + 16, 16);
ACCU_SCRATCH_CHECK(cst_train_ref, CST_TRAIN_PI_BYTES, 8);
ACCU_SCRATCH_BEFORE(cst_saved, cst_train_code);
ACCU_SCRATCH_BEFORE(cst_train_code, cst_train_saved);
ACCU_SCRATCH_BEFORE(cst_train_saved, cst_train_dma);
ACCU_SCRATCH_BEFORE(cst_train_dma, cst_train_ref);
ACCU_SCRATCH_BEFORE(cst_train_ref, probe_packet);
_Static_assert(((ACCU_SCRATCH_BASE + CST_TRAIN_CODE_OFFSET) & 0x3fff) +
                   CST_TRAIN_CODE_BYTES <= CST_I_INDEX - 32 &&
               ((CST_TRAIN_DEST ^ 0x807ff698) & 0xffff) == 0,
               "CST1 train issuer and DMA destination");

struct train_sample {
    uint32_t origin, phase, first, end, step, edge[2], edge_found;
    uint32_t setup_launch[6], open[3], close[3], returned[3], status, cursor;
    uint32_t cell, flags, drained, dram_end, cart_end;
    uint32_t before[MAX_LINES + 2], after[MAX_LINES + 2];
};

struct train_packet {
    uint32_t magic, version, bytes, complete, flags, selector, runner, dmem;
    uint32_t dram, cart, length, domain[4], saved_tag[2], saved_pi[3];
    struct bus before, after;
    struct train_sample samples[TRAIN_ROWS];
};

_Static_assert(offsetof(struct train_sample, origin) == CST_TRAIN_ORIGIN &&
               offsetof(struct train_sample, phase) == CST_TRAIN_PHASE &&
               offsetof(struct train_sample, first) == CST_TRAIN_FIRST &&
               offsetof(struct train_sample, end) == CST_TRAIN_END &&
               offsetof(struct train_sample, step) == CST_TRAIN_STEP &&
               offsetof(struct train_sample, edge) == CST_TRAIN_EDGE &&
               offsetof(struct train_sample, edge_found) == CST_TRAIN_EDGE_FOUND &&
               offsetof(struct train_sample, setup_launch[0]) == CST_TRAIN_SETUP &&
               offsetof(struct train_sample, setup_launch[3]) == CST_TRAIN_LAUNCH &&
               offsetof(struct train_sample, open) == CST_TRAIN_OPEN &&
               offsetof(struct train_sample, close) == CST_TRAIN_CLOSE &&
               offsetof(struct train_sample, returned) == CST_TRAIN_RETURN &&
               offsetof(struct train_sample, status) == CST_TRAIN_STATUS &&
               offsetof(struct train_sample, cursor) == CST_TRAIN_CURSOR &&
               sizeof(struct train_packet) <= ACCU_probe_packet_BYTES,
               "CST1 train observation ABI");

extern const uint32_t cst_train_body[], cst_train_wrapper[], cst_train_offers[];
extern const uint32_t cst_train_pi_stores[3], cst_train_ops[CACHES][4];

#define TRAIN_REPORT ((volatile struct train_packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))
#define TRAIN_PI ((volatile uint32_t *)0xa4600000)
#define TRAIN_DEST ((volatile uint32_t *)UncachedAddr(ACCU_SCRATCH(cst_train_dma) + 8))
#define TRAIN_REF ((volatile uint32_t *)UncachedAddr(ACCU_SCRATCH(cst_train_ref)))
#define TRAIN_WORDS (CST_TRAIN_PI_BYTES / 4)

static TRAIN_TAIL uint32_t train_wait_pi(uint32_t budget)
{
    const uint32_t start = TICKS_READ();
    uint32_t status;
    do {
        status = TRAIN_PI[4];
    } while ((status & 3) && TICKS_READ() - start < budget);
    return status;
}

static TRAIN_TAIL void train_restore(void)
{
    volatile const struct train_packet *const p = TRAIN_REPORT;
    const uint32_t status = train_wait_pi(TICKS_FROM_MS(2));
    if (status & (3 | TRAIN_PI_ERROR))
        TRAIN_PI[4] = 3;
    else if (!(p->saved_pi[2] & TRAIN_PI_IRQ))
        TRAIN_PI[4] = 2;
    TRAIN_PI[0] = p->saved_pi[0];
    TRAIN_PI[1] = p->saved_pi[1];
    volatile const uint32_t *const saved = UncachedAddr(ACCU_SCRATCH(cst_train_saved));
    for (unsigned i = 0; i < CST_TRAIN_BODY_BYTES / 4; ++i)
        dmem[i] = saved[i];
    __asm__ volatile("sync" ::: "memory");
    accu_probe_restore_video();
    set_cop0_tag(p->saved_tag[0], p->saved_tag[1]);
}

static TRAIN_TAIL void train_install(bool active)
{
    uint32_t image[CST_TRAIN_CODE_BYTES / 4];
    memcpy(image, cst_train_wrapper, sizeof image);
    if (active) {
        const unsigned offer = cst_train_offers - cst_train_wrapper;
        memcpy(image + offer, cst_train_pi_stores, sizeof cst_train_pi_stores);
    }
    accu_install_code(ACCU_SCRATCH(cst_train_code), image, sizeof image);
}

static TRAIN_TAIL uint32_t train_arm(volatile struct train_sample *s, unsigned cell, uint32_t origin,
                                     uint32_t drain_budget)
{
    const bool store = cell / TRAIN_PHASES % 2;
    const bool active = cell / (2 * TRAIN_PHASES) % 2;
    const bool data = cell / (4 * TRAIN_PHASES) % 2;
    const unsigned lines = cell / (8 * TRAIN_PHASES) ? MAX_LINES : TRAIN_SHORT_LINES;
    const unsigned step = data ? 16 : 32;
    const uintptr_t first = 0x80000000u + (data ? CST_D_INDEX : CST_I_INDEX);
    uint32_t image[CST_TRAIN_BODY_BYTES / 4];
    uint32_t flags = 0;
    memcpy(image, cst_train_body, sizeof image);
    if (store)
        memcpy(image + CST_TRAIN_OPCODES / 4, cst_train_ops[data], sizeof cst_train_ops[data]);
    for (unsigned i = 0; i < CST_TRAIN_BODY_BYTES / 4; ++i)
        dmem[i] = image[i];
    train_install(active);

    for (int i = -2; i < TRAIN_WORDS + 2; ++i)
        TRAIN_DEST[i] = i < 0 || i >= TRAIN_WORDS ? TRAIN_DEST_GUARD : ~TRAIN_REF[i];
    s->cell = cell;
    s->origin = origin;
    s->phase = cell % TRAIN_PHASES;
    s->first = first;
    s->end = first + lines * step;
    s->step = 4 * step;
    for (unsigned i = 0; i < lines + 2; ++i) {
        const uint32_t tag = i == 0 || i == lines + 1 ? GUARD_TAG : SEED_TAG;
        seed_tag(first - step + i * step, tag, data);
    }
    for (unsigned i = 0; i < lines + 2; ++i) {
        const uint32_t tag = i == 0 || i == lines + 1 ? GUARD_TAG : SEED_TAG;
        s->before[i] = read_tag(first - step + i * step, data);
        if ((s->before[i] & TAG_MASK) != tag)
            flags |= BAD_INITIAL;
    }
    __asm__ volatile("sync" ::: "memory");
    set_cop0_tag(STORE_TAG, 0);
    void (*const run)(volatile struct train_sample *) =
        (void *)UncachedAddr(ACCU_SCRATCH(cst_train_code));
    run(s);

    s->drained = train_wait_pi(drain_budget);
    if ((s->status & 7) != (active ? TRAIN_PI_BUSY : 0) || (s->drained & 7))
        flags |= TRAIN_BAD_PI;
    if (!(s->drained & 3)) {
        s->dram_end = TRAIN_PI[0];
        s->cart_end = TRAIN_PI[1];
        if (active && (s->dram_end != PhysicalAddr((void *)CST_TRAIN_DEST) + CST_TRAIN_PI_BYTES ||
                       s->cart_end != CST_TRAIN_CART + CST_TRAIN_PI_BYTES))
            flags |= TRAIN_BAD_PI;
        for (int i = -2; i < TRAIN_WORDS + 2; ++i) {
            const uint32_t expected = i < 0 || i >= TRAIN_WORDS ? TRAIN_DEST_GUARD :
                                      active ? TRAIN_REF[i] : ~TRAIN_REF[i];
            if (TRAIN_DEST[i] != expected)
                flags |= TRAIN_BAD_PAYLOAD;
        }
        if (!(TRAIN_REPORT->saved_pi[2] & TRAIN_PI_IRQ))
            TRAIN_PI[4] = 2;
    }
    for (unsigned i = 0; i < lines + 2; ++i) {
        const uint32_t tag = i == 0 || i == lines + 1 ? GUARD_TAG : store ? STORE_TAG : SEED_TAG;
        s->after[i] = read_tag(first - step + i * step, data);
        if ((s->after[i] & TAG_MASK) != tag)
            flags |= BAD_TAG;
    }
    for (unsigned i = 0; i < CST_TRAIN_BODY_BYTES / 4; ++i)
        if (dmem[i] != image[i])
            flags |= BAD_BODY;
    if (s->cursor != s->end)
        flags |= BAD_BODY;

    /* The cached taps have a documented spacing. The uncached taps can
       stall on SP fetches so keep each raw Count and its possible halves. */
    uint32_t setup_cycles;
    const volatile uint32_t *const tap = s->setup_launch;
    if (!accu_count_phase_cycles(tap, &setup_cycles) ||
        (2 * ((tap[2] - origin) % 3) + tap[1] - tap[0] - 1) != s->phase ||
        s->returned[1] - s->returned[0] < 1 || s->returned[1] - s->returned[0] > 2 ||
        s->returned[2] - s->returned[0] != 3 ||
        s->open[2] - tap[5] >= s->returned[0] - tap[5] ||
        s->close[0] - s->open[2] >= s->returned[0] - s->open[2] ||
        s->close[2] - s->close[0] > s->returned[0] - s->close[0])
        flags |= BAD_TIMING;
    if (!s->edge_found || s->edge[1] - s->edge[0] > 96 ||
        tap[2] - s->edge[1] < 192 || tap[2] - s->edge[0] > 320 ||
        (lines == TRAIN_SHORT_LINES && s->returned[2] - s->edge[0] > TRAIN_SHORT_CLOSE_AGE))
        flags |= TRAIN_BAD_EDGE;
    s->flags = flags;
    return flags;
}

static TRAIN_TAIL void train_grade_short(volatile struct train_packet *p, struct accu_result *result)
{
    /* Eight groups fit entirely within the initial quiet BANK interval
       under the NTSC VI timing. The absolute SP bracket and the matched
       excess both allow Count's endpoint ambiguity. Long arms can span a
       refresh opportunity and keep their individual timings in the packet. */
    enum { SHAM_COUNT = 870 };
    for (unsigned data = 0; data < CACHES; ++data)
        for (unsigned active = 0; active < 2; ++active)
            for (unsigned phase = 0; phase < TRAIN_PHASES; ++phase) {
                const unsigned cell = (4 * data + 2 * active) * TRAIN_PHASES + phase;
                const unsigned sham_index = p->selector == ACCU_RECIPROCAL_FORWARD ? cell : TRAIN_ROWS - 1 - cell;
                volatile struct train_sample *const sham = &p->samples[sham_index];
                volatile struct train_sample *const store = sham +
                    (p->selector == ACCU_RECIPROCAL_FORWARD ? TRAIN_PHASES : -TRAIN_PHASES);
                const int32_t sham_count = sham->close[0] - sham->open[2];
                const int32_t store_count = store->close[0] - store->open[2];
                const int32_t excess = data ? 72 : 96;
                if (!accu_timing_in_range(sham_count, SHAM_COUNT - 1, SHAM_COUNT + 1))
                    sham->flags |= BAD_TIMING;
                const bool span_ok = accu_timing_in_range(store_count, SHAM_COUNT + excess - 1,
                                                          SHAM_COUNT + excess + 1);
                const bool contrast_ok = accu_timing_in_range(store_count - sham_count, excess - 1, excess + 1);
                if (!span_ok || !contrast_ok)
                    store->flags |= BAD_TIMING;
                p->flags |= sham->flags | store->flags;
            }
    accu_exact_scored(result, p->flags, BAD_TIMING);
}

static TRAIN_TAIL void cst_train_test(struct accu_result *result, unsigned selector)
{
    volatile struct train_packet *const p = TRAIN_REPORT;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof *p);
    memset((void *)p, 0, sizeof *p);
    p->magic = CST_MAGIC;
    p->version = 2;
    p->bytes = sizeof(struct train_sample);
    p->selector = selector;
    p->runner = (uintptr_t)ACCU_SCRATCH(cst_train_code);
    p->dmem = CST_DMEM;
    p->dram = CST_TRAIN_DEST;
    p->cart = CST_TRAIN_CART;
    p->length = CST_TRAIN_PI_BYTES;
    accu_probe_capture(CST_ID, (const void *)p, sizeof *p);

    if ((sp[4] & 0xd) != 1 || sp[5] || sp[6] || (TRAIN_PI[4] & 7)) {
        p->flags = BAD_DEVICE;
    } else {
        uint32_t lo, hi;
        __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29; nop; nop" : "=r"(lo), "=r"(hi));
        p->saved_tag[0] = lo;
        p->saved_tag[1] = hi;
        p->saved_pi[0] = TRAIN_PI[0];
        p->saved_pi[1] = TRAIN_PI[1];
        p->saved_pi[2] = TRAIN_PI[4];
        for (unsigned i = 0; i < 4; ++i)
            p->domain[i] = TRAIN_PI[5 + i];
        data_cache_hit_writeback_invalidate(ACCU_SCRATCH(cst_train_saved), CST_TRAIN_BODY_BYTES);
        volatile uint32_t *const saved = UncachedAddr(ACCU_SCRATCH(cst_train_saved));
        for (unsigned i = 0; i < CST_TRAIN_BODY_BYTES / 4; ++i)
            saved[i] = dmem[i];
        accu_probe_save_video();
        accu_on_cleanup(train_restore);
        uint32_t origin;
        if (!accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&origin)) {
            p->flags = BAD_DEVICE;
        } else {
            p->before = observe_bus();
            if (!quiet(p->before) || (p->before.ri & ~TRAIN_RI_BANK) != TRAIN_RI_PROGRAM) {
                p->flags = BAD_DEVICE;
            } else {
                C0_WRITE_STATUS(C0_STATUS() & ~1u);
                data_cache_hit_writeback_invalidate(ACCU_SCRATCH(cst_train_dma), ACCU_cst_train_dma_BYTES);
                data_cache_hit_writeback_invalidate(ACCU_SCRATCH(cst_train_ref), ACCU_cst_train_ref_BYTES);
                volatile const uint32_t *const rom = (void *)(0xa0000000u | CST_TRAIN_CART);
                for (unsigned i = 0; i < TRAIN_WORDS; ++i)
                    TRAIN_REF[i] = rom[i];
                /* TICKS_FROM_MS reads the SDK console type in cached RAM.
                   Resolve it before the train owns the D-cache indices. */
                const uint32_t drain_budget = TICKS_FROM_MS(2);
                for (unsigned i = 0; i < TRAIN_ROWS; ++i) {
                    const unsigned cell = selector == ACCU_RECIPROCAL_FORWARD ? i : TRAIN_ROWS - 1 - i;
                    p->flags |= train_arm(&p->samples[i], cell, origin, drain_budget);
                    ++p->complete;
                    if (p->samples[i].drained & 7)
                        break;
                }
                p->after = observe_bus();
                if (!quiet(p->after) || ((p->before.ri ^ p->after.ri) & ~TRAIN_RI_BANK))
                    p->flags |= BAD_DEVICE;
            }
        }
    }
    accu_exact(result, p->flags, 0);
    if (!p->flags && p->complete == TRAIN_ROWS)
        train_grade_short(p, result);
    else if (!p->flags)
        accu_exact(result, p->complete, TRAIN_ROWS);
}
