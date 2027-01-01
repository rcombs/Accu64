#define LATCH_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.30.medium_latch")))
#define LATCH_DATA __attribute__((section(".rodata.accu64.after_scopes.final.30.medium_latch")))

enum { LATCH_MAGIC = 0x4d525134, LATCH_MAX_BYTES = 48 }; /* MRQ4 */
enum { LATCH_SHAM, LATCH_ADDRESS, LATCH_OFFER };
enum { LATCH_OBSERVE, LATCH_BEFORE, LATCH_AFTER, LATCH_LEGACY_TAIL };
enum { LATCH_BASELINE, LATCH_MEM_EARLY, LATCH_BOTH_EARLY, LATCH_PLACEMENTS };
static const uint8_t latch_slots_72[] LATCH_DATA = {11, 12, 13, 14, SETTLED_SLOT};
static const uint8_t latch_slots_200[] LATCH_DATA = {27, 28, 29, 30, 31, SETTLED_SLOT};
static const uint8_t latch_sizes[] LATCH_DATA = {16, 32, 48};
enum {
    LATCH_PLANS = LATCH_PLACEMENTS * sizeof latch_sizes,
    LATCH_VISIT = 1 + LATCH_PLACEMENTS + LATCH_PLANS,
    LATCH_BRACKET = 2 * LATCH_PLANS + sizeof latch_sizes,
    LATCH_200_ROWS = LATCH_VISIT * sizeof latch_slots_200 + 3 * LATCH_BRACKET,
    LATCH_PER_VISIT = LATCH_200_ROWS + LATCH_VISIT * sizeof latch_slots_72 + 3 * LATCH_BRACKET,
    LATCH_ROWS = VISITS * LATCH_PER_VISIT,
};

struct latch_row {
    struct queue_row dma;
    uint32_t source, bytes, placement, marker, ram_hash, local_hash;
    struct third_taps taps;
    uint32_t second_words[MAX_BYTES / 4 + 2], third_words[LATCH_MAX_BYTES / 4 + 2];
};

_Static_assert(THIRD_SOURCE + LATCH_MAX_BYTES + 4 <= ACCU_medium_rows_BYTES &&
               MEDIUM_THIRD_LOCAL + LATCH_MAX_BYTES + 4 <= 4096, "Disjoint MRQ4 source and destination");
_Static_assert(sizeof(struct latch_row) == 468 &&
               sizeof report + LATCH_ROWS * sizeof(struct latch_row) <= ACCU_probe_packet_BYTES,
               "MRQ4 wire record and capacity");

static LATCH_CODE void latch_key(struct latch_row *r, unsigned cell)
{
    struct queue_row *const q = &r->dma;
    const bool long_first = cell < LATCH_200_ROWS;
    q->first_bytes = sizes[long_first ? READ_200 : READ_72];
    cell -= long_first ? 0 : LATCH_200_ROWS;
    const uint8_t *slots = long_first ? latch_slots_200 : latch_slots_72;
    const unsigned first_edge = long_first ? 28 : 11;
    for (;; ++slots) {
        const unsigned rows = LATCH_VISIT + (*slots - first_edge < 3 ? LATCH_BRACKET : 0);
        if (cell < rows)
            break;
        cell -= rows;
    }
    q->slot = *slots;
    r->bytes = THIRD_BYTES;
    if (!cell)
        return;
    if (cell <= LATCH_PLACEMENTS) {
        q->kind = LATCH_ADDRESS;
        r->placement = cell - 1;
        return;
    }
    q->kind = LATCH_OFFER;
    cell -= 1 + LATCH_PLACEMENTS;
    r->marker = cell / LATCH_PLANS;
    cell %= LATCH_PLANS;
    r->placement = cell / sizeof latch_sizes;
    r->bytes = latch_sizes[cell % sizeof latch_sizes];
}

static LATCH_CODE void latch_stage(const struct latch_row *r, unsigned second_bytes)
{
    const struct queue_row *const q = &r->dma;
    const unsigned probe = accu_medium_queue_probe - accu_medium_queue_rsp;
    const unsigned offer = accu_medium_third_offer - accu_medium_third_rsp;
    const uint32_t tail = MEDIUM_LOCAL + q->first_bytes - 4;
    const uint32_t pre = 0x8c100000u | tail, post = 0x8c110000u | tail;
    const uint32_t mem = q->kind == LATCH_SHAM ? 0 : accu_medium_third_rsp[offer - 2];
    const uint32_t dram = q->kind == LATCH_SHAM ? 0 : accu_medium_third_rsp[offer - 1];
    const uint32_t full_read = accu_medium_third_rsp[offer + 1];
    const uint32_t dram_read = accu_medium_third_rsp[offer + 2];
    third_inputs(q, second_bytes, r->source, r->bytes);

    /* Leave the two pre-offer register reads and RD_LEN at the MRQ3 PCs.
       The old predecessor-tail slot is available for the earlier MEM_ADDR. */
    const bool legacy_tail = r->marker == LATCH_LEGACY_TAIL;
    imem[probe] = legacy_tail ? 0 : r->marker == LATCH_BEFORE ? QUEUE_MARKER : pre;
    imem[probe + offer - 3] = legacy_tail ? pre : r->placement == LATCH_BASELINE ? 0 : mem;
    imem[probe + offer - 2] = r->placement == LATCH_BOTH_EARLY ? dram :
                             r->placement == LATCH_BASELINE ? mem : 0;
    imem[probe + offer - 1] = r->placement == LATCH_BOTH_EARLY ? 0 : dram;
    imem[probe + offer] = q->kind == LATCH_OFFER ? accu_medium_third_rsp[offer] : 0;
    const bool early_marker = r->marker == LATCH_AFTER;
    imem[probe + offer + 1] = early_marker ? QUEUE_MARKER : full_read;
    imem[probe + offer + 2] = early_marker ? full_read : dram_read;
    imem[probe + offer + 3] = early_marker ? dram_read : post;
    imem[probe + offer + 4] = early_marker ? post : r->marker == LATCH_BEFORE ? 0 : QUEUE_MARKER;
    *sp_pc = MEDIUM_RSP_ENTRY;
    fence();
}

static LATCH_CODE void latch_seed(struct latch_row *r)
{
    volatile uint32_t *const ram = (void *)(uintptr_t)(0xa0000000u | r->source);
    volatile uint32_t *const local = dmem + MEDIUM_THIRD_LOCAL / 4;
    for (int i = -1; i <= LATCH_MAX_BYTES / 4; ++i) {
        ram[i] = tag(THIRD_SEED_RAM, i);
        local[i] = tag(THIRD_SEED_LOCAL, i);
    }
}

static LATCH_CODE unsigned latch_words(struct latch_row *r, unsigned second_bytes, bool second, unsigned *third_count)
{
    struct queue_row *const q = &r->dma;
    volatile const uint32_t *const ram = (void *)(uintptr_t)(0xa0000000u | (second ? q->source[1] : r->source));
    volatile const uint32_t *const local = dmem + (second ? MEDIUM_QUEUE_LOCAL : MEDIUM_THIRD_LOCAL) / 4;
    uint32_t *const words = second ? r->second_words : r->third_words;
    const uint32_t ram_seed = second ? QUEUE_SEED_RAM : THIRD_SEED_RAM;
    const uint32_t local_seed = second ? QUEUE_SEED_LOCAL : THIRD_SEED_LOCAL;
    const int limit = (second ? MAX_BYTES : LATCH_MAX_BYTES) / 4;
    const int second_count = second_bytes / 4;
    const bool settled = q->slot == SETTLED_SLOT;
    uint32_t a = 2166136261u, b = a;
    unsigned prefix = 0;
    bool valid = true, intact = true;
    for (int i = -1; i <= limit; ++i) {
        const uint32_t ram_word = ram[i], local_word = local[i];
        const uint32_t old = tag(local_seed, i);
        const uint32_t second_word = tag(QUEUE_SEED_RAM, i), third_word = tag(THIRD_SEED_RAM, i);
        const bool second_inside = i >= 0 && i < second_count;
        const bool third_inside = i >= 0 && i < LATCH_MAX_BYTES / 4;
        uint32_t expected = second && second_inside ? second_word : old;
        if (!second && settled && q->kind == LATCH_OFFER && i >= 0 && i < r->bytes / 4)
            expected = third_word;
        intact &= local_word == expected;
        valid &= ram_word == tag(ram_seed, i);
        if (third_inside && local_word == third_word)
            prefix += 4;
        if (q->kind != LATCH_OFFER || settled)
            valid &= local_word == expected;
        else if (second ? second_inside : third_inside)
            valid &= local_word == old || (second_inside && local_word == second_word) ||
                     (third_inside && local_word == third_word);
        else
            valid &= local_word == old;
        words[i + 1] = local_word;
        a = (a ^ ram_word) * 16777619u;
        b = (b ^ local_word) * 16777619u;
    }
    if (second) {
        q->ram_hash[1] = a;
        q->local_hash[1] = b;
        q->sample |= intact ? 2 : 0;
    } else {
        r->ram_hash = a;
        r->local_hash = b;
        q->sample |= intact ? 4 : 0;
    }
    *third_count = prefix;
    return valid ? 0 : BAD_PAYLOAD;
}

static LATCH_CODE bool latch_cursor(const struct latch_row *r, unsigned second_bytes, uint32_t cursor)
{
    return !(cursor & 7) && (cursor - r->dma.source[0] <= r->dma.first_bytes ||
                            cursor - r->dma.source[1] <= second_bytes || cursor - r->source <= LATCH_MAX_BYTES);
}

static LATCH_CODE bool latch_prepare(struct latch_row *r, unsigned second_bytes)
{
    struct queue_row *const q = &r->dma;
    r->source = PhysicalAddr(ACCU_SCRATCH(medium_rows)) + THIRD_SOURCE;
    if (!third_prepare(q, second_bytes))
        return false;
    latch_seed(r);
    latch_stage(r, second_bytes);
    return third_quiet(q);
}

static LATCH_CODE unsigned latch_observe(struct latch_row *r, unsigned second_bytes, unsigned word)
{
    struct queue_row *const q = &r->dma;
    unsigned failure = third_observe(q, &r->taps);
    if (!latch_cursor(r, second_bytes, q->sp_dram) || (q->sp_mem & 7u) ||
        (q->sp_mem - MEDIUM_LOCAL > q->first_bytes && q->sp_mem - MEDIUM_QUEUE_LOCAL > second_bytes &&
         q->sp_mem - MEDIUM_THIRD_LOCAL > LATCH_MAX_BYTES))
        failure |= BAD_SP;
    const uint32_t old = tag(SEED_LOCAL, word), next = tag(SEED_RAM, word);
    if (r->marker == LATCH_BEFORE)
        r->taps.tail_before = 0; /* Its slot raises the marker in this visit. */
    else if (r->taps.tail_before != old && r->taps.tail_before != next)
        failure |= BAD_WORD;
    if (r->taps.tail_after != old && r->taps.tail_after != next)
        failure |= BAD_WORD;
    if (queue_data(q, 0, q->first_bytes, false))
        q->sample |= 1;
    else
        failure |= BAD_PAYLOAD;
    return failure;
}

static LATCH_CODE unsigned latch_finish(struct latch_row *r, unsigned second_bytes)
{
    struct queue_row *const q = &r->dma;
    unsigned failure = latch_observe(r, second_bytes, q->first_bytes / 4 - 1);
    if (r->taps.full_before > 1 || r->taps.full_after > 1 ||
        !latch_cursor(r, second_bytes, r->taps.dram_before) || !latch_cursor(r, second_bytes, r->taps.dram_after))
        failure |= BAD_SP;
    unsigned at_second, at_third;
    failure |= latch_words(r, second_bytes, true, &at_second);
    failure |= latch_words(r, second_bytes, false, &at_third);
    /* The route can change at the edge. A copied third source follows the
       offered count at a single target, including when it takes the old target. */
    if ((at_second && at_second != r->bytes) || (at_third && at_third != r->bytes) ||
        (at_second && at_third))
        failure |= BAD_PAYLOAD;
    if ((q->kind == LATCH_SHAM && (q->sp_mem != MEDIUM_QUEUE_LOCAL + second_bytes ||
                                   q->sp_dram != q->source[1] + second_bytes)) ||
        (q->slot == SETTLED_SLOT && q->kind == LATCH_OFFER &&
         (q->sp_mem != MEDIUM_THIRD_LOCAL + r->bytes || q->sp_dram != r->source + r->bytes)) ||
        (q->slot == SETTLED_SLOT && (q->sp_rd != 0xff8 || q->sp_wr != 0xff8)))
        failure |= BAD_SP;
    return third_finish(q, failure);
}

static LATCH_CODE unsigned latch_visit(struct latch_row *r)
{
    const unsigned second_bytes = sizes[READ_72] + sizes[READ_200] - r->dma.first_bytes;
    if (!latch_prepare(r, second_bytes))
        return BAD_SETUP;
    third_run();
    return latch_finish(r, second_bytes);
}

LATCH_CODE void accu_rdp_medium_latch(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const size_t bytes = sizeof report + LATCH_ROWS * sizeof(struct latch_row);
    memset(&report, 0, bytes);
    struct latch_row *const rows = (void *)report.row;
    report.magic = LATCH_MAGIC;
    report.version = 4;
    report.count = LATCH_ROWS;
    report.stride = sizeof *rows;
    if (!third_install()) {
        report.flags = BAD_SETUP;
        goto done;
    }
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < LATCH_PER_VISIT; ++i) {
            struct latch_row *const r = &rows[report.complete++];
            struct queue_row *const q = &r->dma;
            q->sequence = report.complete;
            q->visit = visit;
            latch_key(r, visit ? LATCH_PER_VISIT - i - 1 : i);
            q->flags = latch_visit(r);
            report.flags |= q->flags;
            if (q->flags & BAD_SETUP)
                goto done;
        }
done:
    if (report.complete != report.count)
        report.flags |= BAD_SETUP;
    data_cache_hit_writeback(&report, bytes);
    accu_probe_capture(RDP_SHORT_ROWS_ID, &report, bytes);
    accu_exact(result, report.flags, 0);
}
